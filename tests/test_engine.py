#!/usr/bin/env python3
"""Engine/CLI integration tests (Xvfb). Run via tests/run_all.sh or make test."""
import json
import os
import shutil
import subprocess
import sys
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from harness import ARTIFACTS, REPO, Sandbox  # noqa: E402

DISPLAY = ":71"
ONE = [{"id": "main", "x": 0, "y": 0, "width": 1280, "height": 720, "primary": True}]
TWO = [
    {"id": "left", "x": 0, "y": 0, "width": 640, "height": 720, "primary": True},
    {"id": "right", "x": 640, "y": 0, "width": 640, "height": 720, "primary": False},
]

BUILTINS = {
    "aurora-drift": {"kind": "scene", "renderer": None, "images": 3},
    "starlight-clock": {"kind": "scene", "renderer": None, "images": 1},
    "matrix-rain": {"kind": "web", "renderer": "canvas2d", "images": 0},
    "nebula-shader": {"kind": "web", "renderer": "webgl", "images": 0},
    "minimal-clock": {"kind": "web", "renderer": "dom", "images": 0},
    "simple-clock": {"kind": "web", "renderer": "dom", "images": 0},
    "solar-system": {"kind": "web", "renderer": "webgl", "images": 0},
    "chromatic-tide": {"kind": "video", "renderer": None, "images": 0},
    "orbital-loop": {"kind": "image", "renderer": None, "images": 0},
}


def poke_input(sb, x, y):
    """Inject real pointer movement + button click so XScreenSaver idle resets."""
    subprocess.run(["xdotool", "mousemove", str(x), str(y), "click", "1"], env=sb.env, check=True)


def debug_ready(st, monitor="main"):
    w = st.get("windows", {}).get(monitor)
    if not w or not w.get("loaded") or not w.get("debug"):
        return False
    d = w["debug"]
    if w.get("errors") or d.get("errors"):
        return True  # let the assertions report the errors
    t = d.get("type")
    if t == "video":
        return d.get("videoTime", 0) > 0.35 and d.get("frames", 0) > 0
    if t == "image":
        return bool(d.get("complete")) and d.get("frames", 0) >= 1 and d.get("width", 0) > 0
    return d.get("frames", 0) >= 2


class EngineTests(unittest.TestCase):
    maxDiff = None

    def test_01_builtins_render_and_animate(self):
        """c2: every built-in wallpaper type loads without JS errors and visibly animates."""
        with Sandbox(DISPLAY, layout=ONE) as sb:
            for wid, exp in BUILTINS.items():
                with self.subTest(wallpaper=wid):
                    sb.apply(wid)
                    st = sb.poll(lambda s: s["current"].get("main", {}).get("wallpaper") == wid and debug_ready(s),
                                 timeout=12, desc=f"{wid} ready")
                    w = st["windows"]["main"]
                    d = w["debug"]
                    self.assertEqual(w["errors"], [], f"{wid}: wrapper errors {w['errors']}")
                    self.assertEqual(d.get("errors"), [], f"{wid}: JS errors {d.get('errors')}")
                    self.assertEqual(w["mode"], "playing")
                    self.assertEqual(d["type"], exp["kind"])
                    if exp["kind"] == "scene":
                        self.assertEqual(d["imagesLoaded"], exp["images"])
                        self.assertEqual(d["imagesTotal"], exp["images"])
                        self.assertTrue(d["ready"])
                    elif exp["kind"] == "web":
                        self.assertEqual(d.get("renderer"), exp["renderer"], f"{wid}: debug={d}")
                    elif exp["kind"] == "video":
                        self.assertFalse(d.get("pausedMedia"))
                        self.assertGreaterEqual(d.get("readyState", 0), 2)
                        self.assertGreater(d.get("duration", 0), 1)
                        self.assertEqual(d.get("width"), 1280)
                    elif exp["kind"] == "image":
                        self.assertTrue(d.get("complete"))
                        self.assertGreater(d.get("width", 0), 0)
                    a = sb.screenshot()
                    time.sleep(1.15)  # long enough for once-per-second clocks to tick
                    b = sb.screenshot()
                    ratio = Sandbox.diff_ratio(a, b)
                    min_ratio = 0.0004 if wid == "simple-clock" else 0.0008
                    self.assertGreater(ratio, min_ratio, f"{wid} did not visibly animate (diff={ratio})")
                    if wid == "chromatic-tide":
                        st2 = sb.status()
                        d2 = st2["windows"]["main"]["debug"]
                        self.assertGreater(d2["videoTime"], d["videoTime"] + 0.15, "video time did not advance")
                    ARTIFACTS.mkdir(exist_ok=True)
                    b.savev(str(ARTIFACTS / f"builtin_{wid}.png"), "png", [], [])
                    print(f"  {wid}: kind={d['type']} renderer={d.get('renderer')} diff={ratio:.3f} errors=0")

    def test_02_pause_resume_and_auto_pause(self):
        """c4: manual pause + fullscreen/any/never auto pause with pause and stop actions."""
        with Sandbox(DISPLAY, layout=ONE, with_wm=True) as sb:
            sb.apply("aurora-drift")
            st = sb.poll(debug_ready, timeout=10, desc="aurora ready")
            self.assertEqual(st["windows"]["main"]["errors"], [])

            # Manual pause freezes frames and pixels; resume continues.
            sb.cli("pause")
            st = sb.poll(lambda s: s["paused"] and s["pause_reason"] == "manual" and
                         s["windows"]["main"]["mode"] == "paused" and
                         (s["windows"]["main"].get("debug") or {}).get("paused") is True,
                         timeout=4, desc="manual pause")
            f0 = st["windows"]["main"]["debug"]["frames"]
            a = sb.screenshot()
            time.sleep(0.6)
            b = sb.screenshot()
            st2 = sb.status()
            self.assertEqual(st2["windows"]["main"]["debug"]["frames"], f0, "frames advanced while paused")
            self.assertLess(Sandbox.diff_ratio(a, b), 0.002, "paused wallpaper changed pixels")
            sb.cli("resume")
            st = sb.poll(lambda s: not s["paused"] and s["windows"]["main"]["mode"] == "playing" and
                         (s["windows"]["main"].get("debug") or {}).get("frames", 0) > f0,
                         timeout=5, desc="manual resume")
            self.assertFalse(st["windows"]["main"]["debug"]["paused"])

            sb.cli("setting", "set", "pause_mode", "fullscreen")
            sb.cli("setting", "set", "pause_action", "pause")
            fw = sb.open_test_window("fullscreen")
            try:
                st = sb.poll(lambda s: s["paused"] and s["pause_reason"] == "fullscreen" and
                             s["windows"]["main"]["mode"] == "paused", timeout=12, desc="fullscreen auto-pause")
                self.assertTrue(st["active_window"]["valid"])
                self.assertTrue(st["active_window"]["fullscreen"])
                self.assertFalse(st["active_window"]["is_own"])
                time.sleep(0.3)
                s1 = sb.status()
                time.sleep(0.6)
                s2 = sb.status()
                self.assertEqual(s1["windows"]["main"]["debug"]["frames"], s2["windows"]["main"]["debug"]["frames"],
                                 "frames advanced while fullscreen paused")
                self.assertTrue(s2["windows"]["main"]["debug"]["paused"])
            finally:
                Sandbox.close_test_window(fw)
            st = sb.poll(lambda s: not s["paused"] and s["windows"]["main"]["mode"] == "playing", timeout=5,
                         desc="resume after fullscreen closed")
            f_resume = st["windows"]["main"]["debug"]["frames"]
            sb.poll(lambda s: (s["windows"]["main"].get("debug") or {}).get("frames", 0) > f_resume, timeout=4,
                    desc="frames resume after fullscreen")
            time.sleep(0.5)

            # Stop action destroys the renderer and shows the static preview; resume reloads it.
            sb.cli("setting", "set", "pause_action", "stop")
            fw = sb.open_test_window("fullscreen")
            try:
                st = sb.poll(lambda s: s["paused"] and s["windows"]["main"]["mode"] == "stopped", timeout=10,
                             desc="stop action stops views")
                self.assertEqual(st["pause_reason"], "fullscreen")
                self.assertEqual(st["windows"]["main"]["mode"], "stopped")
            finally:
                Sandbox.close_test_window(fw)
            st = sb.poll(lambda s: not s["paused"] and s["windows"]["main"]["mode"] == "playing" and
                         s["windows"]["main"].get("loaded") and debug_ready(s), timeout=8, desc="reload after stop")
            self.assertEqual(st["windows"]["main"]["errors"], [])
            self.assertGreater(st["windows"]["main"]["debug"]["frames"], 0)
            time.sleep(0.5)

            # Any-window pause mode with a normal window.
            sb.cli("setting", "set", "pause_action", "pause")
            sb.cli("setting", "set", "pause_mode", "any")
            nw = sb.open_test_window("normal")
            try:
                st = sb.poll(lambda s: s["paused"] and s["pause_reason"] == "any" and
                             s["windows"]["main"]["mode"] == "paused", timeout=14, desc="any-window auto-pause")
                self.assertTrue(st["active_window"]["valid"])
                self.assertFalse(st["active_window"]["is_own"])
            finally:
                Sandbox.close_test_window(nw)
            sb.poll(lambda s: not s["paused"], timeout=5, desc="resume after normal window closed")
            time.sleep(0.4)

            # Never mode ignores the active application window.
            sb.cli("setting", "set", "pause_mode", "never")
            nw = sb.open_test_window("normal")
            try:
                time.sleep(1.6)
                st = sb.status()
                self.assertFalse(st["paused"], "never mode must not pause")
                self.assertEqual(st["windows"]["main"]["mode"], "playing")
            finally:
                Sandbox.close_test_window(nw)

    def test_03_multimonitor_playlists_and_persistence(self):
        """c3 + c5: per-monitor geometry, independent wallpapers/settings, playlists, shuffle, persistence."""
        with Sandbox(DISPLAY, layout=TWO) as sb:
            st = sb.poll(lambda s: len(s["windows"]) == 2 and debug_ready(s, "left") and debug_ready(s, "right"),
                         timeout=12, desc="two monitor windows ready")
            self.assertEqual([m["id"] for m in st["monitors"]], ["left", "right"])
            self.assertEqual(st["windows"]["left"]["geometry"], {"x": 0, "y": 0, "width": 640, "height": 720})
            self.assertEqual(st["windows"]["right"]["geometry"], {"x": 640, "y": 0, "width": 640, "height": 720})
            self.assertTrue(st["simulated_layout"])

            sb.apply("aurora-drift", "left")
            sb.apply("matrix-rain", "right")
            st = sb.poll(lambda s: s["current"]["left"]["wallpaper"] == "aurora-drift" and
                         s["current"]["right"]["wallpaper"] == "matrix-rain" and debug_ready(s, "left") and
                         debug_ready(s, "right"), timeout=12, desc="independent wallpapers")
            self.assertEqual(st["windows"]["left"]["debug"]["type"], "scene")
            self.assertEqual(st["windows"]["right"]["debug"]["type"], "web")

            # Per-wallpaper settings are normalised, persisted and forwarded to the renderer.
            r = sb.cli("set-wallpaper-setting", "aurora-drift", "accent", "#ff3366")
            self.assertEqual(json.loads(r.stdout)["value"], "#ff3366")
            sb.cli("set-wallpaper-setting", "matrix-rain", "color", "#00aaff")
            st = sb.status()
            self.assertEqual(st["wallpaper_settings"]["aurora-drift"]["accent"], "#ff3366")
            self.assertEqual(st["wallpaper_settings"]["matrix-rain"]["color"], "#00aaff")
            # Invalid setting values fall back to defaults instead of breaking the wallpaper.
            sb.cli("set-wallpaper-setting", "aurora-drift", "speed", "999")
            st = sb.poll(lambda s: (s["windows"]["left"].get("debug") or {}).get("speed") == 2.5, timeout=8,
                         desc="clamped speed setting reaches runtime")
            self.assertEqual(st["windows"]["left"]["errors"], [])

            # next / prev without a playlist cycle through the library on the selected monitor only.
            before_l = sb.status()["current"]["left"]["wallpaper"]
            before_r = sb.status()["current"]["right"]["wallpaper"]
            sb.cli("next", "--monitor", "left")
            sb.poll(lambda s: s["current"]["left"]["wallpaper"] != before_l and debug_ready(s, "left"), timeout=25,
                    desc="next changed left wallpaper")
            self.assertEqual(sb.status()["current"]["right"]["wallpaper"], before_r)
            after_next = sb.status()["current"]["left"]["wallpaper"]
            sb.cli("prev", "--monitor", "left")
            sb.poll(lambda s: s["current"]["left"]["wallpaper"] == before_l and debug_ready(s, "left"), timeout=18,
                    desc="prev restored left wallpaper")
            self.assertNotEqual(after_next, before_l)

            # Timed playlist rotation on the left monitor.
            sb.cli("playlist", "create", "mix2", "Mix Two", "--interval", "1", "--items", "aurora-drift,matrix-rain")
            sb.cli("playlist", "play", "mix2", "--monitor", "left")
            st = sb.poll(lambda s: s["current"].get("left", {}).get("playlist") == "mix2", timeout=4,
                         desc="playlist assigned")
            seen = []
            deadline = time.time() + 4.6
            while time.time() < deadline:
                seen.append(sb.status()["current"]["left"]["wallpaper"])
                time.sleep(0.3)
            # compress consecutive duplicates
            changes = [x for i, x in enumerate(seen) if i == 0 or x != seen[i - 1]]
            self.assertIn("aurora-drift", changes)
            self.assertIn("matrix-rain", changes)
            self.assertGreaterEqual(len(changes), 3, f"playlist did not rotate often enough: {changes}")
            for a, b in zip(changes, changes[1:]):
                self.assertNotEqual(a, b)
            self.assertEqual(sb.status()["current"]["right"]["wallpaper"], "matrix-rain")
            self.assertIsNone(sb.status()["current"]["right"]["playlist"])

            # Shuffle playlist on the right monitor never repeats the current wallpaper immediately.
            sb.cli("playlist", "create", "shuf", "Shuffle Two", "--interval", "1", "--shuffle",
                   "--items", "starlight-clock,minimal-clock")
            sb.cli("playlist", "play", "shuf", "--monitor", "right")
            sb.poll(lambda s: s["current"].get("right", {}).get("playlist") == "shuf", timeout=4,
                    desc="shuffle playlist assigned")
            seen_r = []
            deadline = time.time() + 4.6
            while time.time() < deadline:
                seen_r.append(sb.status()["current"]["right"]["wallpaper"])
                time.sleep(0.28)
            ch_r = [x for i, x in enumerate(seen_r) if i == 0 or x != seen_r[i - 1]]
            self.assertGreaterEqual(len(ch_r), 3, f"shuffle playlist did not rotate: {ch_r}")
            for a, b in zip(ch_r, ch_r[1:]):
                self.assertNotEqual(a, b, f"shuffle repeated immediately: {ch_r}")
            self.assertIn("starlight-clock", ch_r)
            self.assertIn("minimal-clock", ch_r)
            # Left monitor playlist is independent and still running.
            self.assertEqual(sb.status()["current"]["left"]["playlist"], "mix2")

            # Persistence across an engine restart.
            sb.restart_engine()
            st = sb.poll(lambda s: len(s["windows"]) == 2 and
                         all(s["windows"][m].get("loaded") and s["windows"][m].get("debug") and
                             not s["windows"][m].get("errors") for m in ("left", "right")),
                         timeout=14, desc="windows after restart")
            self.assertEqual(st["runtime_errors"], [])
            self.assertEqual(st["current"]["left"]["playlist"], "mix2")
            self.assertEqual(st["current"]["right"]["playlist"], "shuf")
            self.assertIn(st["current"]["left"]["wallpaper"], ("aurora-drift", "matrix-rain"))
            self.assertIn(st["current"]["right"]["wallpaper"], ("starlight-clock", "minimal-clock"))
            self.assertEqual(st["wallpaper_settings"]["aurora-drift"]["accent"], "#ff3366")
            self.assertEqual(st["wallpaper_settings"]["aurora-drift"]["speed"], 2.5)
            pl_ids = {p["id"] for p in st["playlists"]}
            self.assertTrue({"default", "screensaver", "mix2", "shuf"}.issubset(pl_ids))
            self.assertEqual(st["assignments"]["left"]["wallpaper"] in ("aurora-drift", "matrix-rain"), True)

    def test_04_screensaver_manual_auto_cycle_and_disable(self):
        """c6: manual + idle-timeout screensaver, cycling playlist, exit on input, disabled setting."""
        with Sandbox(DISPLAY, layout=TWO, with_wm=True) as sb:
            sb.cli("playlist", "create", "savemix", "Saver Mix", "--interval", "1",
                   "--items", "aurora-drift,matrix-rain")
            sb.cli("setting", "set", "screensaver_playlist", "savemix")
            sb.cli("setting", "set", "screensaver_enabled", "false")

            # Manual entry. Playlist rotation waits for views to finish loading.
            sb.cli("screensaver", "on")
            st = sb.poll(lambda s: s["screensaver"]["active"] and len(s["screensaver"]["windows"]) == 2 and
                         all(w.get("loaded") for w in s["screensaver"]["windows"].values()),
                         timeout=18, desc="manual screensaver windows")
            sw = st["screensaver"]["windows"]
            self.assertEqual(sw["left"]["geometry"], {"x": 0, "y": 0, "width": 640, "height": 720})
            self.assertEqual(sw["right"]["geometry"], {"x": 640, "y": 0, "width": 640, "height": 720})
            self.assertIn(st["screensaver"]["wallpaper"], ("aurora-drift", "matrix-rain"))
            self.assertEqual(sw["left"]["mode"], "playing")
            self.assertTrue(all(not w["visible"] for w in st["windows"].values()), "normal windows still visible")
            self.assertTrue(st["paused"])
            self.assertEqual(st["pause_reason"], "screensaver")
            # Wait for both saver windows to render frames, then check rotation and animation.
            def saver_ready(s, m):
                w = s["screensaver"]["windows"].get(m)
                if not w or not w.get("loaded") or not w.get("debug"):
                    return False
                d = w["debug"]
                return not d.get("errors") and d.get("frames", 0) >= 2

            st = sb.poll(lambda s: saver_ready(s, "left") and saver_ready(s, "right"), timeout=22,
                         desc="saver windows rendering")
            for m in ("left", "right"):
                self.assertEqual(st["screensaver"]["windows"][m]["debug"].get("errors"), [])
                self.assertEqual(st["screensaver"]["windows"][m]["errors"], [])
            first = sb.status()["screensaver"]["wallpaper"]
            sb.poll(lambda s: s["screensaver"]["active"] and
                    s["screensaver"]["wallpaper"] != first and
                    all(w.get("loaded") for w in s["screensaver"]["windows"].values()), timeout=10,
                    desc="screensaver playlist rotation")
            first_shot = sb.screenshot()
            time.sleep(0.8)
            second_shot = sb.screenshot()
            self.assertGreater(Sandbox.diff_ratio(first_shot, second_shot), 0.0005, "screensaver did not animate")
            first_shot.savev(str(ARTIFACTS / "screensaver.png"), "png", [], [])

            # Any real X input exits the manual screensaver.
            poke_input(sb, 250, 250)
            st = sb.poll(lambda s: not s["screensaver"]["active"], timeout=5, desc="screensaver exit on input")
            self.assertFalse(st["paused"])
            self.assertEqual(st["pause_reason"], "")
            self.assertTrue(all(w["visible"] for w in st["windows"].values()), "normal windows restored")
            self.assertEqual(st["screensaver"]["windows"], {})
            sb.poll(lambda s: all(debug_ready(s, m) for m in ("left", "right")), timeout=22,
                    desc="normal wallpapers resume after screensaver")

            # Automatic entry after idle timeout.
            sb.cli("setting", "set", "screensaver_enabled", "true")
            sb.cli("setting", "set", "screensaver_timeout", "5")
            poke_input(sb, 500, 300)
            time.sleep(0.4)
            early = sb.status()
            self.assertFalse(early["screensaver"]["active"])
            self.assertLess(early["idle_ms"], 3000)
            st = sb.poll(lambda s: s["screensaver"]["active"], timeout=9, desc="screensaver auto entry by idle")
            self.assertGreaterEqual(st["idle_ms"], 4800)
            self.assertTrue(st["screensaver"]["manual"] is False)
            st = sb.poll(lambda s: s["screensaver"]["active"] and len(s["screensaver"]["windows"]) == 2, timeout=5,
                         desc="auto saver windows")
            poke_input(sb, 420, 360)
            sb.poll(lambda s: not s["screensaver"]["active"], timeout=5, desc="auto screensaver exit on input")

            # Disabled screensaver never enters automatically.
            sb.cli("setting", "set", "screensaver_enabled", "false")
            poke_input(sb, 460, 340)
            time.sleep(5.8)
            st = sb.status()
            self.assertFalse(st["screensaver"]["active"], "screensaver entered while disabled")
            self.assertGreaterEqual(st["idle_ms"], 5000)

    def test_05_cli_import_export_scene_autostart_and_autospawn(self):
        """c9 (and CLI paths for sharing/editor/autostart): import, export, remove, scene save, auto-spawn."""
        with Sandbox(DISPLAY, layout=ONE) as sb:
            src = sb.tmp / "imported.png"
            subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "lavfi", "-i", "testsrc2=size=240x135",
                            "-frames:v", "1", str(src)], check=True)
            out = json.loads(sb.cli("import", str(src), "--title", "My Imported PNG").stdout)
            wid = out["wallpaper"]["id"]
            self.assertEqual(wid, "my-imported-png")
            wall_dir = sb.tmp / "data" / "wallpapers" / wid
            self.assertTrue((wall_dir / "project.json").is_file())
            self.assertTrue((wall_dir / "preview.png").is_file())
            listing = json.loads(sb.cli("list").stdout)
            self.assertIn(wid, [w["id"] for w in listing])
            self.assertIn("My Imported PNG", [w["title"] for w in listing if w["id"] == wid])

            sb.apply(wid)
            st = sb.poll(lambda s: s["current"].get("main", {}).get("wallpaper") == wid and debug_ready(s),
                         timeout=10, desc="imported image renders")
            self.assertEqual(st["windows"]["main"]["debug"]["type"], "image")
            self.assertEqual(st["windows"]["main"]["debug"]["errors"], [])

            # Export -> re-import -> duplicate id; remove -> engine falls back cleanly.
            dest_dir = sb.tmp / "exports"
            out = json.loads(sb.cli("export", wid, str(dest_dir)).stdout)
            pkg = Path(out["path"])
            self.assertEqual(pkg.name, wid + ".livewall")
            self.assertTrue(pkg.is_file() and pkg.stat().st_size > 100)
            again = json.loads(sb.cli("import", str(pkg)).stdout)["wallpaper"]
            self.assertEqual(again["id"], "my-imported-png-2")
            sb.cli("remove", wid)
            ids = [w["id"] for w in json.loads(sb.cli("list").stdout)]
            self.assertNotIn(wid, ids)
            st = sb.poll(lambda s: s["current"]["main"]["wallpaper"] != wid and debug_ready(s), timeout=10,
                         desc="fallback after removing current wallpaper")
            self.assertEqual(st["windows"]["main"]["errors"], [])
            r = sb.cli("remove", "aurora-drift", check=False)
            self.assertNotEqual(r.returncode, 0, "built-in wallpapers must not be removable")
            self.assertIn("built-in", r.stdout + r.stderr)
            r = sb.cli("export", "does-not-exist", str(dest_dir), check=False)
            self.assertNotEqual(r.returncode, 0)

            # CLI scene save with all five layer types including a copied image asset.
            pic_scene = {
                "version": 1, "background": "#081226",
                "layers": [
                    {"id": "img", "type": "image", "src": "assets/pic.png", "x": 960, "y": 540,
                     "width": 640, "height": 360, "fit": "contain"},
                    {"id": "bg", "type": "shape", "shape": "rect", "x": 960, "y": 540, "width": 1920, "height": 1080,
                     "gradient": ["#050816", "#1e1b4b"], "gradientAngle": 140, "radius": 0},
                    {"id": "stars", "type": "particles", "x": 960, "y": 540, "width": 1920, "height": 1080,
                     "count": 60, "color": "#ffffff", "speed": 12, "twinkle": True, "seed": 5},
                    {"id": "txt", "type": "text", "text": "CLI Scene {hm}", "x": 960, "y": 140, "size": 64,
                     "color": "#ffffff", "weight": 700, "shadow": True},
                    {"id": "clk", "type": "clock", "x": 1560, "y": 760, "width": 220, "height": 220},
                ],
            }
            scene_file = sb.tmp / "cli-scene.json"
            scene_file.write_text(json.dumps(pic_scene))
            out = json.loads(sb.cli("scene", "save", "--title", "CLI Creation", "--author", "Tester",
                                    "--description", "made from CLI", "--scene", str(scene_file),
                                    "--asset", f"assets/pic.png={src}").stdout)
            scene_wid = out["wallpaper"]["id"]
            self.assertEqual(scene_wid, "cli-creation")
            sdir = sb.tmp / "data" / "wallpapers" / scene_wid
            self.assertTrue((sdir / "scene.json").is_file())
            self.assertTrue((sdir / "assets" / "pic.png").is_file())
            self.assertTrue((sdir / "preview.png").is_file())
            saved_scene = json.loads((sdir / "scene.json").read_text())
            self.assertEqual({l["type"] for l in saved_scene["layers"]}, {"image", "shape", "particles", "text", "clock"})
            sb.apply(scene_wid)
            st = sb.poll(lambda s: s["current"].get("main", {}).get("wallpaper") == scene_wid and debug_ready(s),
                         timeout=10, desc="CLI scene renders")
            d = st["windows"]["main"]["debug"]
            self.assertEqual(d["type"], "scene")
            self.assertEqual(d["errors"], [])
            self.assertEqual(d["imagesLoaded"], 1)
            self.assertEqual(d["imagesTotal"], 1)
            self.assertEqual(st["windows"]["main"]["errors"], [])

            # Autostart enable/disable writes/removes the XDG autostart entry and updates settings.
            AUTOSTART = sb.tmp / "xdg-config" / "autostart" / "livewall.desktop"
            out = json.loads(sb.cli("autostart", "enable").stdout)
            self.assertTrue(out["enabled"])
            self.assertTrue(AUTOSTART.is_file())
            text = AUTOSTART.read_text()
            self.assertIn("[Desktop Entry]", text)
            self.assertIn("_daemon", text)
            self.assertTrue(sb.status()["settings"]["autostart"])
            out = json.loads(sb.cli("autostart", "disable").stdout)
            self.assertFalse(out["enabled"])
            self.assertFalse(AUTOSTART.exists())
            self.assertFalse(sb.status()["settings"]["autostart"])
            self.assertTrue((sb.tmp / "data" / "wallpapers" / "my-imported-png-2").is_dir())

            # Engine auto-spawn: after stopping the daemon, `livewall status` starts it automatically.
            sb.stop_engine()
            r = sb.cli("status", spawn=True, timeout=20)
            st = json.loads(r.stdout)
            self.assertTrue(st["ok"])
            self.assertGreater(st["pid"], 0)
            self.assertTrue((sb.tmp / "s.sock").exists())
            sb.cli("quit", spawn=True)
            deadline = time.time() + 5
            while time.time() < deadline:
                if sb.cli("ping", check=False).returncode != 0:
                    break
                time.sleep(0.2)
            self.assertNotEqual(sb.cli("ping", check=False).returncode, 0, "auto-spawned engine did not quit")

    def test_06_nebula_shader_mouse_vortex_and_settings(self):
        """Nebula Shader: cursor-centred vortex uniforms, pointer tracking and adjustable settings."""
        with Sandbox(DISPLAY, layout=ONE) as sb:
            sb.apply("nebula-shader")

            def nebula_frame(s):
                w = s.get("windows", {}).get("main", {})
                d = w.get("debug") or {}
                return isinstance(d.get("settings"), dict) and d.get("frames", 0) > 0

            st = sb.poll(lambda s: s["current"].get("main", {}).get("wallpaper") == "nebula-shader" and
                         nebula_frame(s) and (s["windows"]["main"].get("debug") or {}).get("renderer") == "webgl",
                         timeout=14, desc="nebula shader ready")
            self.assertEqual(st["windows"]["main"]["errors"], [])
            d = st["windows"]["main"]["debug"]
            self.assertEqual(d["type"], "web")
            self.assertEqual(d["renderer"], "webgl")
            self.assertEqual(d["errors"], [])
            self.assertTrue(d["vortex"]["uniforms"], f"vortex uniforms missing: {d}")
            self.assertAlmostEqual(d["settings"]["swirl_strength"], 1.2, places=2)
            self.assertAlmostEqual(d["settings"]["swirl_radius"], 0.26, places=2)
            self.assertAlmostEqual(d["settings"]["swirl_spin"], 0.8, places=2)
            self.assertAlmostEqual(d["settings"]["parallax"], 0.5, places=2)

            # Moving the pointer updates the vortex centre (320,180 -> normalized 0.25, 0.75).
            subprocess.run(["xdotool", "mousemove", "320", "180"], env=sb.env, check=True)

            def pointer_near(s, nx, ny):
                dd = (s["windows"]["main"].get("debug") or {})
                p = dd.get("pointer") or {}
                return bool(p.get("seen")) and abs(p.get("x", -1) - nx) < 0.03 and abs(p.get("y", -1) - ny) < 0.03

            st = sb.poll(lambda s: pointer_near(s, 0.25, 0.75), timeout=5, desc="nebula pointer tracked at cursor")
            d = st["windows"]["main"]["debug"]
            self.assertAlmostEqual(d["swirl_center"]["x"], 320, delta=8)
            self.assertAlmostEqual(d["swirl_center"]["y"], 180, delta=8)
            self.assertAlmostEqual(d["swirl_center"]["radius"], 0.26 * 720, delta=8)

            updates = [
                ("swirl_strength", "2.4", "swirl_strength", 2.4),
                ("swirl_radius", "0.42", "swirl_radius", 0.42),
                ("swirl_spin", "1.6", "swirl_spin", 1.6),
                ("parallax", "0.05", "parallax", 0.05),
                ("speed", "1.8", "speed", 1.8),
                ("color", "#22d3ee", "color", "#22d3ee"),
            ]
            for key, val, field, expected in updates:
                with self.subTest(setting=key):
                    sb.cli("set-wallpaper-setting", "nebula-shader", key, val)

                    def applied(s, f=field, e=expected):
                        dd = (s["windows"]["main"].get("debug") or {})
                        sv = (dd.get("settings") or {})
                        if f not in sv or dd.get("frames", 0) <= 0:
                            return False
                        if isinstance(e, str):
                            return sv[f] == e
                        return abs(float(sv[f]) - e) < 0.02

                    st = sb.poll(applied, timeout=12, desc=f"nebula setting {key}={val} reaches shader")
                    self.assertEqual(st["windows"]["main"]["debug"]["errors"], [])
                    self.assertEqual(st["windows"]["main"]["errors"], [])

            # Out-of-range values are clamped to the setting's declared range.
            sb.cli("set-wallpaper-setting", "nebula-shader", "swirl_strength", "99")
            st = sb.poll(lambda s: abs((((s["windows"]["main"].get("debug") or {}).get("settings") or {})
                                         .get("swirl_strength", -1)) - 3.0) < 0.01 and nebula_frame(s),
                         timeout=12, desc="nebula swirl_strength clamped to max 3")
            self.assertEqual(st["wallpaper_settings"]["nebula-shader"]["swirl_strength"], 3.0)

            def pointer_near(s, nx, ny):
                dd = (s["windows"]["main"].get("debug") or {})
                p = dd.get("pointer") or {}
                return bool(p.get("seen")) and abs(p.get("x", -1) - nx) < 0.03 and abs(p.get("y", -1) - ny) < 0.03

            subprocess.run(["xdotool", "mousemove", "960", "540"], env=sb.env, check=True)
            st = sb.poll(lambda s: pointer_near(s, 0.75, 0.25), timeout=5, desc="nebula pointer moved to right")
            d = st["windows"]["main"]["debug"]
            self.assertAlmostEqual(d["swirl_center"]["x"], 960, delta=10)
            self.assertAlmostEqual(d["swirl_center"]["y"], 540, delta=10)
            a = sb.screenshot()
            time.sleep(0.7)
            b = sb.screenshot()
            self.assertGreater(Sandbox.diff_ratio(a, b), 0.001, "nebula with cursor vortex did not animate")
            ARTIFACTS.mkdir(exist_ok=True)
            b.savev(str(ARTIFACTS / "nebula_swirl_mouse.png"), "png", [], [])

            # With swirl disabled the shader still renders and tracks the pointer; screenshot kept for comparison.
            sb.cli("set-wallpaper-setting", "nebula-shader", "swirl_strength", "0")
            st = sb.poll(lambda s: abs((((s["windows"]["main"].get("debug") or {}).get("settings") or {})
                                         .get("swirl_strength", -1))) < 0.01 and nebula_frame(s),
                         timeout=12, desc="nebula swirl disabled")
            subprocess.run(["xdotool", "mousemove", "960", "540"], env=sb.env, check=True)
            st = sb.poll(lambda s: pointer_near(s, 0.75, 0.25), timeout=5, desc="nebula pointer tracked with swirl off")
            time.sleep(0.6)
            c = sb.screenshot()
            c.savev(str(ARTIFACTS / "nebula_swirl_off.png"), "png", [], [])
            self.assertEqual(st["windows"]["main"]["debug"]["errors"], [])


    def test_07_solar_system_3d_nbody_physics_and_settings(self):
        """Solar System 3D: WebGL shaders, instanced rendering, symplectic N-body physics, Kuiper belt and settings."""
        with Sandbox(DISPLAY, layout=ONE) as sb:
            sb.apply("solar-system")

            def solar_ready(s):
                w = s.get("windows", {}).get("main", {})
                d = w.get("debug") or {}
                return (w.get("loaded") and d.get("renderer") == "webgl" and d.get("frames", 0) >= 2 and
                        isinstance(d.get("physics"), dict))

            st = sb.poll(solar_ready, timeout=20, desc="3d solar system ready")
            self.assertEqual(st["windows"]["main"]["errors"], [])
            d = st["windows"]["main"]["debug"]
            self.assertEqual(d["type"], "web")
            self.assertEqual(d["errors"], [], f"webgl_note={d.get('webgl_note')}")
            self.assertEqual(d["physics"]["model"], "symplectic N-body")
            self.assertEqual(d["physics"]["bodies"], 10)     # Sun + 8 planets + Pluto
            self.assertEqual(d["physics"]["moons"], 14)
            self.assertEqual(d["physics"]["kuiper"], 3600)   # Kuiper belt particles
            self.assertEqual(d["physics"]["asteroids"], 2200)
            self.assertTrue(d["gl_info"]["instanced"], "instanced sphere rendering should be active")
            self.assertEqual(d["settings"]["spacing"], "compact")
            self.assertEqual(d["settings"]["show_moons"], True)
            self.assertEqual(d["settings"]["show_kuiper"], True)
            self.assertAlmostEqual(d["settings"]["kuiper_density"], 1.0, places=2)
            self.assertEqual(d["settings"]["auto_rotate"], True)
            cam0 = d["camera"]
            self.assertAlmostEqual(cam0["yaw"], 0.55, delta=0.05)
            self.assertAlmostEqual(cam0["distance"], 20.5, delta=0.2)
            t0 = d["simTime"]
            a = sb.screenshot()
            time.sleep(1.5)
            st = sb.poll(lambda s: (s["windows"]["main"].get("debug") or {}).get("simTime", 0) > t0 + 0.15,
                         timeout=6, desc="solar system time advances")
            b = sb.screenshot()
            self.assertGreater(Sandbox.diff_ratio(a, b), 0.0008, "solar system did not visibly animate")
            b.savev(str(ARTIFACTS / "builtin_solar-system.png"), "png", [], [])
            self.assertTrue(cam0["yaw"] != st["windows"]["main"]["debug"]["camera"]["yaw"], "camera did not auto-rotate")

            updates = [
                ("speed", "2.5", "speed", 2.5),
                ("gravity", "1.25", "gravity", 1.25),
                ("planet_scale", "1.6", "planet_scale", 1.6),
                ("spacing", "wide", "spacing", "wide"),
                ("show_moons", "false", "show_moons", False),
                ("show_orbits", "false", "show_orbits", False),
                ("show_labels", "false", "show_labels", False),
                ("show_belt", "false", "show_belt", False),
                ("kuiper_density", "0.5", "kuiper_density", 0.5),
                ("show_kuiper", "false", "show_kuiper", False),
                ("auto_rotate", "false", "auto_rotate", False),
            ]
            for key, val, field, expected in updates:
                with self.subTest(setting=key):
                    sb.cli("set-wallpaper-setting", "solar-system", key, val)

                    def applied(s, f=field, e=expected):
                        dd = s["windows"]["main"].get("debug") or {}
                        sv = dd.get("settings") or {}
                        if f not in sv or dd.get("frames", 0) <= 0:
                            return False
                        if isinstance(e, bool):
                            return sv[f] is e
                        if isinstance(e, str):
                            return sv[f] == e
                        return abs(float(sv[f]) - e) < 0.02

                    st = sb.poll(applied, timeout=14, desc=f"solar setting {key}={val}")
                    dd = st["windows"]["main"]["debug"]
                    self.assertEqual(dd["errors"], [], f"webgl_note={dd.get('webgl_note')}")
                    if key == "show_moons":
                        self.assertEqual(dd["physics"]["moons"], 0)
                    if key == "gravity":
                        self.assertAlmostEqual(dd["physics"]["gravity"], 1.25, places=2)
                    if key == "show_kuiper":
                        self.assertEqual(dd["physics"]["kuiper"], 0)
                    if key == "kuiper_density":
                        self.assertEqual(dd["physics"]["kuiper"], 1800)
                    self.assertEqual(dd["type"], "web")

            # Out-of-range settings clamp to the declared ranges.
            sb.cli("set-wallpaper-setting", "solar-system", "speed", "99")
            st = sb.poll(lambda s: abs((((s["windows"]["main"].get("debug") or {}).get("settings") or {})
                                         .get("speed", -1)) - 5.0) < 0.01 and
                         (s["windows"]["main"].get("debug") or {}).get("frames", 0) > 0,
                         timeout=14, desc="solar speed clamped to 5")
            self.assertEqual(st["wallpaper_settings"]["solar-system"]["speed"], 5.0)
            sb.cli("set-wallpaper-setting", "solar-system", "kuiper_density", "5")
            st = sb.poll(lambda s: abs((((s["windows"]["main"].get("debug") or {}).get("settings") or {})
                                         .get("kuiper_density", -1)) - 1.0) < 0.02 and
                         (s["windows"]["main"].get("debug") or {}).get("frames", 0) > 0,
                         timeout=14, desc="kuiper density clamped to 1")

            # Camera controls: drag to orbit, wheel to zoom, auto-rotate disabled.
            for k, v in (("speed", "0.1"), ("auto_rotate", "false"), ("show_kuiper", "true"),
                         ("show_labels", "true"), ("show_orbits", "true"), ("show_moons", "true"),
                         ("show_belt", "true"), ("spacing", "compact")):
                sb.cli("set-wallpaper-setting", "solar-system", k, v)
            st = sb.poll(lambda s: ((s["windows"]["main"].get("debug") or {}).get("settings") or {}).get("spacing") == "compact" and
                         ((s["windows"]["main"].get("debug") or {}).get("settings") or {}).get("speed") == 0.1 and
                         (s["windows"]["main"].get("debug") or {}).get("frames", 0) >= 4, timeout=16,
                         desc="solar system reset for camera controls")
            cam_before = st["windows"]["main"]["debug"]["camera"]
            subprocess.run(["xdotool", "mousemove", "700", "400", "mousedown", "1", "mousemove", "820", "440", "mouseup", "1"],
                           env=sb.env, check=True)
            st = sb.poll(lambda s: abs((s["windows"]["main"].get("debug") or {})["camera"]["yaw"] - cam_before["yaw"]) > 0.2 and
                         (s["windows"]["main"].get("debug") or {}).get("frames", 0) > 0, timeout=6,
                         desc="camera orbits on drag")
            cam_drag = st["windows"]["main"]["debug"]["camera"]
            self.assertGreater(cam_drag["pitch"], cam_before["pitch"], "vertical drag should change pitch")
            self.assertAlmostEqual(cam_drag["distance"], cam_before["distance"], delta=0.05,
                                   msg="dragging should not zoom")
            subprocess.run(["xdotool", "mousemove", "800", "360"], env=sb.env, check=True)
            for _ in range(3):
                subprocess.run(["xdotool", "click", "5"], env=sb.env, check=True)
                time.sleep(0.12)
            st = sb.poll(lambda s: abs((s["windows"]["main"].get("debug") or {})["camera"]["distance"] - cam_drag["distance"]) > 0.5 and
                         (s["windows"]["main"].get("debug") or {}).get("frames", 0) > 0, timeout=6,
                         desc="camera zooms with wheel")
            self.assertGreater(st["windows"]["main"]["debug"]["camera"]["distance"], cam_drag["distance"])
            self.assertEqual(st["windows"]["main"]["debug"]["errors"], [])
            self.assertEqual(st["windows"]["main"]["errors"], [])
            sb.capture("solar_system_tuned.png")


if __name__ == "__main__":
    ARTIFACTS.mkdir(exist_ok=True)
    unittest.main(verbosity=2)
