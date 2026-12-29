"""Shared test harness for LiveWall integration tests (build/test tooling only).

Starts a private Xvfb display, optionally an Xfce window manager, and the real
C++ engine daemon, then drives it through the public CLI/IPC interface.
"""
from __future__ import annotations

import atexit
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
BIN = REPO / "build" / "livewall"
ARTIFACTS = REPO / "tests" / "artifacts"
HELPER = Path(__file__).resolve().parent / "helpers" / "window.py"

_XVFB_PROCS: dict[str, subprocess.Popen] = {}


def _cleanup_xvfb() -> None:
    for proc in list(_XVFB_PROCS.values()):
        try:
            proc.terminate()
            proc.wait(timeout=2)
        except Exception:
            try:
                proc.kill()
            except Exception:
                pass
    _XVFB_PROCS.clear()


atexit.register(_cleanup_xvfb)


def _ensure_xvfb(display: str, screen: str, env: dict) -> subprocess.Popen:
    """One Xvfb per display name per test process (keeps the Gdk connection valid)."""
    proc = _XVFB_PROCS.get(display)
    if proc is not None and proc.poll() is None:
        return proc
    num = display.lstrip(":")
    for p in (Path(f"/tmp/.X{num}-lock"), Path(f"/tmp/.X11-unix/X{num}")):
        try:
            if p.exists():
                p.unlink()
        except OSError:
            pass
    proc = subprocess.Popen(["Xvfb", display, "-screen", "0", screen, "-ac", "-nolisten", "tcp"], env=env,
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    _XVFB_PROCS[display] = proc
    # Wait until the X server actually answers requests (under load 0.9 s is not always enough).
    probe_env = dict(os.environ, DISPLAY=display)
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if proc.poll() is not None:
            raise RuntimeError(f"Xvfb {display} exited with code {proc.returncode}")
        r = subprocess.run(["xdotool", "getdisplaygeometry"], env=probe_env, capture_output=True, text=True)
        if r.returncode == 0:
            break
        time.sleep(0.1)
    else:
        raise RuntimeError(f"Xvfb {display} did not become ready")
    time.sleep(0.3)
    return proc


class Sandbox:
    """A private X display + window manager (optional) + LiveWall daemon."""

    def __init__(self, display: str = ":71", layout: list[dict] | None = None, with_wm: bool = False,
                 screen: str = "1280x720x24", autostart_engine: bool = True, spawn_engine_with_layout: bool = True):
        self.display = display
        self.tmp = Path(tempfile.mkdtemp(prefix="lw-test-"))
        self.with_wm = with_wm
        self.xvfb = None
        self.wm = None
        self.engine = None
        self.log = None
        self.layout_path = None
        self.layout = layout
        self.screen = screen
        ARTIFACTS.mkdir(parents=True, exist_ok=True)
        base = dict(os.environ)
        base.update({
            "DISPLAY": self.display,
            "LIVEWALL_BUILTIN_DIR": str(REPO / "data" / "wallpapers"),
            "LIVEWALL_CONFIG_DIR": str(self.tmp / "cfg"),
            "LIVEWALL_DATA_DIR": str(self.tmp / "data"),
            "LIVEWALL_CACHE_DIR": str(self.tmp / "cache"),
            "LIVEWALL_SOCKET": str(self.tmp / "s.sock"),
            "XDG_CONFIG_HOME": str(self.tmp / "xdg-config"),
            "XDG_DATA_HOME": str(self.tmp / "xdg-data"),
            "XDG_RUNTIME_DIR": str(self.tmp / "xdg-run"),
            "LIVEWALL_NO_AUTOSPAWN": "1",
            "WEBKIT_DISABLE_COMPOSITING_MODE": "1",
            "LIBGL_ALWAYS_SOFTWARE": "1",
            "WEBKIT_DISABLE_DMABUF_RENDERER": "1",
        })
        self.desktop = self.tmp / "Desktop"
        self.desktop.mkdir(parents=True, exist_ok=True)
        base["XDG_DESKTOP_DIR"] = str(self.desktop)
        self.base_env = base
        (self.tmp / "xdg-run").mkdir(parents=True, exist_ok=True)

    # -------------------------------------------------------------- lifecycle
    @property
    def env(self) -> dict:
        return self.base_env

    def start_display(self) -> None:
        # Xvfb lives for the whole test process (one display name per test script)
        # so the Python Gdk process keeps a valid root-window connection.
        xvfb_env = {"DISPLAY": self.display, "PATH": os.environ.get("PATH", "")}
        self.xvfb = _ensure_xvfb(self.display, self.screen, xvfb_env)
        if self.with_wm:
            self.wm = subprocess.Popen(["xfwm4", "--compositor=off"], env=self.env, stdout=subprocess.DEVNULL,
                                       stderr=subprocess.DEVNULL)
            time.sleep(0.7)

    def start_engine(self) -> None:
        self.layout_path = self.tmp / "layout.json"
        if self.layout is None:
            # Fullscreen Xvfb frame in logical pixels.
            self.layout = [{"id": "main", "x": 0, "y": 0, "width": 1280, "height": 720, "primary": True}]
        self.layout_path.write_text(json.dumps(self.layout))
        log_path = self.tmp / "engine.log"
        self.log = open(log_path, "a")
        args = [str(BIN), "run"]
        if self.layout is not None:
            args += ["--layout", str(self.layout_path)]
        self.engine = subprocess.Popen(args, env=self.env, stdout=self.log, stderr=self.log)
        deadline = time.time() + 12
        while time.time() < deadline:
            r = self.cli("ping", check=False)
            if r.returncode == 0:
                break
            time.sleep(0.15)
        else:
            raise RuntimeError("engine did not start; log:\n" + (self.tmp / "engine.log").read_text()[-2000:])
        self.cli("setting", "set", "hardware_acceleration", "false")
        time.sleep(0.8)

    def start(self) -> "Sandbox":
        self.start_display()
        self.start_engine()
        return self

    def __enter__(self) -> "Sandbox":
        return self.start()

    def stop_engine(self) -> None:
        if self.engine is None:
            return
        self.cli("quit", check=False, spawn=True)
        try:
            self.engine.wait(timeout=5)
        except Exception:
            self.engine.kill()
            self.engine.wait(timeout=3)
        self.engine = None
        if self.log:
            self.log.close()
            self.log = None
        time.sleep(0.25)

    def restart_engine(self) -> None:
        self.stop_engine()
        socket_file = self.tmp / "s.sock"
        try:
            socket_file.unlink()
        except OSError:
            pass
        self.start_engine()

    def stop(self) -> None:
        try:
            self.stop_engine()
        except Exception:
            pass
        if self.wm is not None:
            try:
                self.wm.terminate()
                self.wm.wait(timeout=3)
            except Exception:
                try:
                    self.wm.kill()
                except Exception:
                    pass
        self.wm = None
        # Xvfb is intentionally kept alive until the test process exits.
        log_file = self.tmp / "engine.log"
        if log_file.exists():
            try:
                shutil.copy(log_file, ARTIFACTS / "last_engine.log")
            except OSError:
                pass
        if not os.environ.get("LIVEWALL_KEEP_TMP"):
            shutil.rmtree(self.tmp, ignore_errors=True)

    def __exit__(self, exc_type, exc, tb) -> None:
        self.stop()

    # -------------------------------------------------------------- commands
    def cli(self, *args: str, check: bool = True, timeout: float = 40, spawn: bool = False) -> subprocess.CompletedProcess:
        env = dict(self.env)
        if spawn:
            env.pop("LIVEWALL_NO_AUTOSPAWN", None)
        proc = subprocess.run([str(BIN), *args], env=env, capture_output=True, text=True, timeout=timeout)
        if check and proc.returncode != 0:
            raise AssertionError(f"livewall {' '.join(args)} failed ({proc.returncode}): {proc.stderr}\n{proc.stdout}")
        return proc

    def cli_json(self, *args: str, **kw):
        return json.loads(self.cli(*args, **kw).stdout)

    def status(self) -> dict:
        return self.cli_json("status")

    def poll(self, predicate, timeout: float = 6.0, interval: float = 0.12, desc: str = "condition"):
        deadline = time.time() + timeout
        last = None
        while time.time() < deadline:
            last = self.status()
            if predicate(last):
                return last
            time.sleep(interval)
        raise AssertionError(f"timed out waiting for {desc}; last status: {json.dumps(last)[:1500]}")

    def apply(self, wallpaper: str, monitor: str | None = None) -> None:
        args = ["apply", wallpaper]
        if monitor:
            args += ["--monitor", monitor]
        self.cli(*args)

    def open_test_window(self, mode: str = "fullscreen") -> subprocess.Popen:
        return subprocess.Popen([sys.executable, str(HELPER), mode], env=self.env, stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL)

    @staticmethod
    def close_test_window(proc: subprocess.Popen) -> None:
        if proc is None:
            return
        try:
            proc.terminate()
            proc.wait(timeout=5)
        except Exception:
            try:
                proc.kill()
            except Exception:
                pass

    # -------------------------------------------------------------- screenshots
    def screenshot(self, width: int = 1280, height: int = 720):
        # Gdk binds to DISPLAY at import time; test processes use one display.
        os.environ["DISPLAY"] = self.display
        import gi
        gi.require_version("Gdk", "3.0")
        gi.require_version("GdkPixbuf", "2.0")
        from gi.repository import Gdk
        root = Gdk.get_default_root_window()
        return Gdk.pixbuf_get_from_window(root, 0, 0, width, height)

    def capture(self, name: str, width: int = 1280, height: int = 720) -> Path:
        pb = self.screenshot(width, height)
        if pb is None:
            raise AssertionError("failed to capture screenshot")
        path = ARTIFACTS / name
        pb.savev(str(path), "png", [], [])
        return path

    @staticmethod
    def diff_ratio(a, b, threshold: int = 24) -> float:
        pa, pb = a.get_pixels(), b.get_pixels()
        n = min(len(pa), len(pb))
        step = max(4, n // 80000)
        changed = total = 0
        for i in range(0, n - 3, step):
            total += 1
            if abs(pa[i] - pb[i]) + abs(pa[i + 1] - pb[i + 1]) + abs(pa[i + 2] - pb[i + 2]) > threshold:
                changed += 1
        return changed / max(1, total)

    def base_popen(self, args, **kw) -> subprocess.Popen:
        env = dict(self.env, **kw.pop("extra_env", {}))
        return subprocess.Popen(args, env=env, **kw)
