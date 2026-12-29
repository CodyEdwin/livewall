#!/usr/bin/env python3
"""Build-time asset helper: capture real preview.png screenshots of built-ins.

Runs the actual engine on a private Xvfb display, applies every built-in on a
480x270 monitor layout and saves the rendered frame as data/wallpapers/<id>/preview.png.
Usage: python3 scripts/capture_builtin_previews.py
(This is a build/asset script only; application source is C++.)
"""
import json
import os
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
BIN = REPO / "build" / "livewall"
WALLS = REPO / "data" / "wallpapers"
DISPLAY = ":78"


def main() -> int:
    if not BIN.exists():
        print("build the project first (make compile)", file=sys.stderr)
        return 1
    tmp = Path(tempfile.mkdtemp(prefix="lw-previews-"))
    env = dict(os.environ, DISPLAY=DISPLAY, LIVEWALL_CONFIG_DIR=str(tmp / "cfg"), LIVEWALL_DATA_DIR=str(tmp / "data"),
               LIVEWALL_CACHE_DIR=str(tmp / "cache"), LIVEWALL_SOCKET=str(tmp / "s.sock"),
               LIVEWALL_BUILTIN_DIR=str(WALLS), XDG_CONFIG_HOME=str(tmp / "xc"), XDG_DATA_HOME=str(tmp / "xd"),
               XDG_RUNTIME_DIR=str(tmp), LIVEWALL_NO_AUTOSPAWN="1", WEBKIT_DISABLE_COMPOSITING_MODE="1",
               LIBGL_ALWAYS_SOFTWARE="1", WEBKIT_DISABLE_DMABUF_RENDERER="1")
    os.environ["DISPLAY"] = DISPLAY
    (tmp / "run").mkdir(exist_ok=True)
    layout = tmp / "layout.json"
    layout.write_text(json.dumps([{"id": "preview", "x": 0, "y": 0, "width": 480, "height": 270, "primary": True}]))
    xvfb = subprocess.Popen(["Xvfb", DISPLAY, "-screen", "0", "1280x720x24", "-ac"], env=env,
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(1.0)
    log = open(tmp / "engine.log", "w")
    eng = subprocess.Popen([str(BIN), "run", "--layout", str(layout)], env=env, stdout=log, stderr=log)
    try:
        for _ in range(100):
            if (tmp / "s.sock").exists():
                r = subprocess.run([str(BIN), "ping"], env=dict(env, LIVEWALL_NO_AUTOSPAWN="0"), capture_output=True)
                if r.returncode == 0:
                    break
            time.sleep(0.15)
        else:
            print("engine did not start", file=sys.stderr)
            return 1
        time.sleep(1.0)
        subprocess.run([str(BIN), "setting", "set", "hardware_acceleration", "false"], env=env, capture_output=True)
        import gi
        gi.require_version("Gdk", "3.0"); gi.require_version("GdkPixbuf", "2.0")
        from gi.repository import Gdk
        root = Gdk.get_default_root_window()
        ids = sorted(p.name for p in WALLS.iterdir() if p.is_dir() and (p / "project.json").is_file())
        for wid in ids:
            r = subprocess.run([str(BIN), "apply", wid], env=env, capture_output=True, text=True)
            if r.returncode != 0:
                print("skip", wid, r.stderr); continue
            time.sleep(4.5 if wid == "chromatic-tide" else 3.0)
            pb = Gdk.pixbuf_get_from_window(root, 0, 0, 480, 270)
            if pb is None:
                print("no pixbuf for", wid); continue
            pb.savev(str(WALLS / wid / "preview.png"), "png", [], [])
            print("captured", wid)
    finally:
        subprocess.run([str(BIN), "quit"], env=env, capture_output=True)
        try:
            eng.wait(timeout=4)
        except Exception:
            eng.kill()
        xvfb.terminate()
        log.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
