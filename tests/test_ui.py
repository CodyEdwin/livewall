#!/usr/bin/env python3
"""UI + editor integration tests on Xvfb (GTK3 UI driven with xdotool)."""
import json
import os
import subprocess
import sys
import time
import unittest
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from harness import ARTIFACTS, BIN, REPO, Sandbox  # noqa: E402

DISPLAY = ":72"
ONE = [{"id": "main", "x": 0, "y": 0, "width": 1280, "height": 720, "primary": True}]


def ui_env(sb, tab, shot, ms, extra=None):
    env = dict(sb.env)
    env.update({
        "LIVEWALL_UI_TAB": tab,
        "LIVEWALL_UI_SHOT": str(shot),
        "LIVEWALL_UI_AUTOCLOSE_MS": str(ms),
        "LIVEWALL_WEBKIT_SOFTWARE": "1",
    })
    if extra:
        env.update(extra)
    return env


def start_ui(sb, tab, shot, ms, extra=None):
    return subprocess.Popen([str(BIN), "ui"], env=ui_env(sb, tab, shot, ms, extra), stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, text=True)


def finish_ui(proc, timeout=35):
    try:
        out, err = proc.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        proc.kill()
        out, err = proc.communicate()
        raise AssertionError("UI process did not exit in time")
    bad = [l for l in err.splitlines() if l.strip() and "[ALSOFT]" not in l and "PipeWire" not in l]
    return proc.returncode, out, "\n".join(bad)


def wait_ui_window(sb, timeout=15.0):
    """Wait until the GTK UI window is mapped before sending synthetic clicks."""
    deadline = time.time() + timeout
    while time.time() < deadline:
        r = subprocess.run(["xdotool", "search", "--name", "LiveWall - Live Desktop Wallpapers"], env=sb.env,
                           capture_output=True, text=True)
        if r.returncode == 0 and r.stdout.strip():
            return
        time.sleep(0.1)
    raise AssertionError("LiveWall UI window did not map in time")


def click(sb, x, y, button="1"):
    subprocess.run(["xdotool", "mousemove", str(x), str(y), "click", button], env=sb.env, check=True)


def type_keys(sb, *keys):
    subprocess.run(["xdotool", "key", *keys], env=sb.env, check=True)


def type_text(sb, text):
    subprocess.run(["xdotool", "type", "--delay", "55", text], env=sb.env, check=True)


def pixbuf_stats(path):
    import gi
    gi.require_version("GdkPixbuf", "2.0")
    from gi.repository import GdkPixbuf
    pb = GdkPixbuf.Pixbuf.new_from_file(str(path))
    w, h = pb.get_width(), pb.get_height()
    px = pb.get_pixels()
    rs = pb.get_rowstride()
    nch = pb.get_n_channels()
    colors = set()
    lum = 0
    count = 0
    for y in range(0, h, 24):
        for x in range(0, w, 24):
            i = y * rs + x * nch
            colors.add((px[i] // 16, px[i + 1] // 16, px[i + 2] // 16))
            lum += px[i] + px[i + 1] + px[i + 2]
            count += 1
    return w, h, len(colors), lum / max(1, count) / 3.0


def crop_diff_ratio(a, b, x, y, w, h, threshold=24):
    pa, pb = a.get_pixels(), b.get_pixels()
    na, nb = a.get_n_channels(), b.get_n_channels()
    sa, sb_ = a.get_rowstride(), b.get_rowstride()
    width, height = a.get_width(), a.get_height()
    x0, y0 = max(0, x), max(0, y)
    x1, y1 = min(width, x + w), min(height, y + h)
    changed = total = 0
    for yy in range(y0, y1):
        ra, rb = yy * sa, yy * sb_
        for xx in range(x0, x1):
            ia, ib = ra + xx * na, rb + xx * nb
            total += 1
            if abs(pa[ia] - pb[ib]) + abs(pa[ia + 1] - pb[ib + 1]) + abs(pa[ia + 2] - pb[ib + 2]) > threshold:
                changed += 1
    return changed / max(1, total)


def debug_ready(st, monitor="main"):
    w = st.get("windows", {}).get(monitor)
    if not w or not w.get("loaded") or not w.get("debug"):
        return False
    d = w["debug"]
    if w.get("errors") or d.get("errors"):
        return True
    if d.get("type") == "video":
        return d.get("frames", 0) > 0
    return d.get("frames", 0) >= 2


class UiTests(unittest.TestCase):
    maxDiff = None

    def test_01_all_tabs_open_and_render(self):
        """c8: Installed, Playlists, Editor, Share and Settings pages render on Xvfb."""
        with Sandbox(DISPLAY, layout=ONE) as sb:
            for tab, ms in (("library", 4300), ("playlists", 3800), ("editor", 5200), ("share", 3800), ("settings", 3800)):
                with self.subTest(tab=tab):
                    shot = ARTIFACTS / f"ui_{tab}.png"
                    if shot.exists():
                        shot.unlink()
                    proc = start_ui(sb, tab, shot, ms)
                    rc, out, err = finish_ui(proc)
                    self.assertEqual(rc, 0, f"{tab}: UI exited {rc}: {err}")
                    self.assertEqual(err, "", f"{tab}: unexpected stderr: {err}")
                    self.assertTrue(shot.is_file(), f"{tab}: screenshot missing")
                    self.assertGreater(shot.stat().st_size, 15000, f"{tab}: screenshot too small")
                    w, h, colors, lum = pixbuf_stats(shot)
                    self.assertEqual((w, h), (1280, 720))
                    self.assertGreater(colors, 25, f"{tab}: screenshot looks blank ({colors} colors)")
                    self.assertLess(lum, 150, f"{tab}: expected the dark LiveWall theme")
                    print(f"  tab {tab}: screenshot {shot.stat().st_size // 1024} KiB, {colors} sampled colors, mean luma {lum:.1f}")
            # The engine keeps running after the browser window closes.
            self.assertEqual(sb.cli("ping").returncode, 0)
            self.assertTrue(sb.status()["ok"])

    def test_02_library_select_apply_and_per_wallpaper_settings(self):
        """c8: select card, live preview, apply, edit colour + range settings through the UI."""
        with Sandbox(DISPLAY, layout=ONE) as sb:
            # --- Apply Chromatic Tide by clicking its card and the Apply button.
            shot1 = ARTIFACTS / "ui_library_apply.png"
            proc = start_ui(sb, "library", shot1, 9300)
            wait_ui_window(sb)
            time.sleep(1.8)                 # let the first frame + preview settle
            click(sb, 335, 220)             # Chromatic Tide card
            time.sleep(0.9)
            click(sb, 1044, 614)            # Apply Wallpaper
            time.sleep(1.2)
            rc, out, err = finish_ui(proc)
            self.assertEqual(rc, 0, err)
            self.assertEqual(err, "", err)
            st = sb.poll(lambda s: s["current"].get("main", {}).get("wallpaper") == "chromatic-tide" and debug_ready(s),
                         timeout=10, desc="UI apply -> chromatic-tide")
            self.assertEqual(st["windows"]["main"]["debug"]["type"], "video")
            self.assertEqual(st["windows"]["main"]["errors"], [])
            self.assertEqual(st["windows"]["main"]["debug"]["errors"], [])

            # --- Select Starlight Clock, type a new accent colour, drag the speed scale, then apply.
            shot2 = ARTIFACTS / "ui_library_settings.png"
            proc = start_ui(sb, "library", shot2, 12500)
            wait_ui_window(sb)
            time.sleep(1.8)
            click(sb, 560, 510)             # Starlight Clock card (third row, third column)
            time.sleep(1.8)
            # Scroll the detail panel so both settings are visible.
            subprocess.run(["xdotool", "mousemove", "1000", "500"], env=sb.env, check=True)
            for _ in range(6):
                subprocess.run(["xdotool", "click", "5"], env=sb.env, check=True)
                time.sleep(0.12)
            time.sleep(0.6)
            click(sb, 840, 479)             # hex entry next to the accent colour button
            time.sleep(0.3)
            type_keys(sb, "ctrl+a")
            type_text(sb, "#22dd88")
            type_keys(sb, "Return")
            time.sleep(1.4)
            click(sb, 1048, 555)            # near the right end of Star Drift Speed scale
            time.sleep(1.1)
            click(sb, 1044, 614)            # Apply Wallpaper
            time.sleep(1.2)
            rc, out, err = finish_ui(proc)
            self.assertEqual(rc, 0, err)
            self.assertEqual(err, "", err)
            st = sb.poll(lambda s: s["current"].get("main", {}).get("wallpaper") == "starlight-clock" and debug_ready(s),
                         timeout=10, desc="UI apply -> starlight-clock")
            ws = st["wallpaper_settings"].get("starlight-clock", {})
            self.assertEqual(ws.get("accent"), "#22dd88", f"colour setting not applied through UI: {ws}")
            self.assertGreater(ws.get("speed", 0), 1.5, f"speed range setting not applied through UI: {ws}")
            self.assertEqual(st["windows"]["main"]["debug"]["type"], "scene")
            self.assertEqual(st["windows"]["main"]["debug"]["errors"], [])
            self.assertEqual(st["windows"]["main"]["errors"], [])

    def test_03_ui_import_and_export_pipeline(self):
        """c8: import through the UI drag-drop/import pipeline and export via the UI export pipeline."""
        with Sandbox(DISPLAY, layout=ONE) as sb:
            png = sb.tmp / "ui-import.png"
            subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "lavfi", "-i", "testsrc2=size=320x180",
                            "-frames:v", "1", str(png)], check=True)
            export_dest = sb.tmp / "exports" / "ui-aurora.livewall"
            shot = ARTIFACTS / "ui_share_import_export.png"
            proc = start_ui(sb, "share", shot, 5200,
                            extra={"LIVEWALL_UI_IMPORT_PATH": str(png),
                                   "LIVEWALL_UI_EXPORT_SPEC": f"aurora-drift={export_dest}"})
            rc, out, err = finish_ui(proc)
            self.assertEqual(rc, 0, err)
            self.assertEqual(err, "", err)
            self.assertTrue(export_dest.is_file(), "UI export did not create a package")
            self.assertGreater(export_dest.stat().st_size, 1000)
            with zipfile.ZipFile(export_dest) as zf:
                self.assertIn("project.json", zf.namelist())
            listing = json.loads(sb.cli("list").stdout)
            ids = [w["id"] for w in listing]
            self.assertIn("ui-import", ids, f"UI import missing: {ids}")
            ui_wall = next(w for w in listing if w["id"] == "ui-import")
            self.assertEqual(ui_wall["type"], "image")
            self.assertTrue((sb.tmp / "data" / "wallpapers" / "ui-import" / "preview.png").is_file())
            self.assertTrue(shot.is_file() and shot.stat().st_size > 15000)

    def test_04_editor_create_and_edit_copy_with_images(self):
        """c7: editor previews live via runtime.js, saves scenes with all layer types + thumbnails + assets."""
        with Sandbox(DISPLAY, layout=ONE) as sb:
            # ---- Part A: new scene with text, shape, particles and clock layers.
            shot_a = ARTIFACTS / "ui_editor_save.png"
            proc = start_ui(sb, "editor", shot_a, 11800)
            wait_ui_window(sb)
            time.sleep(2.4)                 # editor init + preview compiled
            click(sb, 129, 618)             # Save Scene to Library
            time.sleep(3.2)
            rc, out, err = finish_ui(proc)
            self.assertEqual(rc, 0, err)
            self.assertEqual(err, "", err)
            self.assertTrue(shot_a.is_file() and shot_a.stat().st_size > 15000)
            listing = json.loads(sb.cli("list").stdout)
            ids = [w["id"] for w in listing]
            self.assertIn("my-scene", ids, f"editor save missing from library: {ids}")
            saved = next(w for w in listing if w["id"] == "my-scene")
            self.assertEqual(saved["type"], "scene")
            wdir = sb.tmp / "data" / "wallpapers" / "my-scene"
            self.assertTrue((wdir / "project.json").is_file())
            self.assertTrue((wdir / "scene.json").is_file())
            preview = wdir / "preview.png"
            self.assertTrue(preview.is_file() and preview.stat().st_size > 3000, "editor thumbnail missing/too small")
            scene = json.loads((wdir / "scene.json").read_text())
            layer_types = {l["type"] for l in scene["layers"]}
            self.assertTrue({"shape", "particles", "text", "clock"}.issubset(layer_types), layer_types)
            sb.apply("my-scene")
            st = sb.poll(lambda s: s["current"].get("main", {}).get("wallpaper") == "my-scene" and debug_ready(s),
                         timeout=10, desc="editor-created scene renders")
            d = st["windows"]["main"]["debug"]
            self.assertEqual(d["type"], "scene")
            self.assertEqual(d["errors"], [])
            self.assertEqual(st["windows"]["main"]["errors"], [])
            self.assertGreaterEqual(d["frames"], 2)

            # ---- Part B: Edit Scene on Starlight Clock (image, shape, particles, text, clock) -> Save copy.
            shot_b = ARTIFACTS / "ui_edit_copy.png"
            proc = start_ui(sb, "library", shot_b, 17000)
            wait_ui_window(sb)
            time.sleep(2.0)
            click(sb, 560, 510)             # Starlight Clock card
            time.sleep(1.6)
            click(sb, 813, 654)             # Edit Scene (loads a copy into the Editor tab)
            time.sleep(3.2)                 # editor loads assets + live preview
            click(sb, 129, 618)             # Save Scene to Library in the editor
            time.sleep(3.4)
            rc, out, err = finish_ui(proc)
            self.assertEqual(rc, 0, err)
            self.assertEqual(err, "", err)
            listing = json.loads(sb.cli("list").stdout)
            ids = [w["id"] for w in listing]
            self.assertIn("starlight-clock-copy", ids, f"edited scene copy missing from library: {ids}")
            copy_dir = sb.tmp / "data" / "wallpapers" / "starlight-clock-copy"
            self.assertTrue((copy_dir / "scene.json").is_file())
            self.assertTrue((copy_dir / "preview.png").is_file() and (copy_dir / "preview.png").stat().st_size > 3000)
            copy_scene = json.loads((copy_dir / "scene.json").read_text())
            types = {l["type"] for l in copy_scene["layers"]}
            self.assertEqual(types, {"image", "shape", "particles", "text", "clock"})
            image_layers = [l for l in copy_scene["layers"] if l["type"] == "image"]
            self.assertTrue(image_layers)
            for layer in image_layers:
                asset = copy_dir / layer["src"]
                self.assertTrue(asset.is_file(), f"image asset not copied into package: {layer['src']}")
                src_asset = REPO / "data" / "wallpapers" / "starlight-clock" / layer["src"]
                self.assertEqual(asset.read_bytes(), src_asset.read_bytes(), "copied image asset differs from source")
            # Apply the saved copy and verify it renders with the image loaded and zero errors.
            sb.apply("starlight-clock-copy")
            st = sb.poll(lambda s: s["current"].get("main", {}).get("wallpaper") == "starlight-clock-copy" and
                         debug_ready(s), timeout=12, desc="edited copy renders")
            d = st["windows"]["main"]["debug"]
            self.assertEqual(d["type"], "scene")
            self.assertEqual(d["errors"], [])
            self.assertEqual(st["windows"]["main"]["errors"], [])
            self.assertEqual(d["imagesTotal"], 1)
            self.assertEqual(d["imagesLoaded"], 1)
            self.assertGreaterEqual(d["frames"], 2)
            self.assertTrue(shot_b.is_file() and shot_b.stat().st_size > 15000)

    def test_04_settings_desktop_icons_switch(self):
        """c1: the Settings switch toggles desktop_icons and Save Settings persists it to the engine."""
        with Sandbox(DISPLAY, layout=ONE) as sb:
            sb.cli("setting", "set", "desktop_icons", "false")
            self.assertFalse(sb.status()["settings"]["desktop_icons"])
            self.assertFalse(sb.status()["desktop_icons"]["enabled"])
            shot = ARTIFACTS / "ui_settings_desktop_icons.png"
            proc = start_ui(sb, "settings", shot, 6500)
            wait_ui_window(sb)
            time.sleep(1.6)
            click(sb, 521, 540)             # Show desktop icons switch (off -> on)
            time.sleep(0.4)
            click(sb, 86, 603)              # Save Settings
            time.sleep(0.9)
            rc, out, err = finish_ui(proc)
            self.assertEqual(rc, 0, err)
            self.assertEqual(err, "", err)
            st = sb.poll(lambda s: s["settings"]["desktop_icons"] is True and s["desktop_icons"]["enabled"] is True,
                         timeout=6, desc="Settings UI saved desktop_icons=true")
            self.assertTrue(st["desktop_icons"]["enabled"])
            saved = json.loads((sb.tmp / "cfg" / "settings.json").read_text())
            self.assertTrue(saved.get("desktop_icons", False))
            self.assertTrue(shot.is_file() and shot.stat().st_size > 15000)


    def test_05_library_detail_scrolls_many_settings(self):
        """c10: wallpapers with many controls scroll inside the detail panel without growing the window."""
        with Sandbox(DISPLAY, layout=ONE) as sb:
            shot_a = ARTIFACTS / "ui_library_scroll_before.png"
            shot_b = ARTIFACTS / "ui_library_scroll_after.png"
            proc = start_ui(sb, "library", shot_a, 12000)
            wait_ui_window(sb)
            time.sleep(2.0)
            r = subprocess.run(["xdotool", "search", "--name", "LiveWall - Live Desktop Wallpapers"], env=sb.env,
                               capture_output=True, text=True, check=True)
            wid = r.stdout.strip().splitlines()[0]
            geom = subprocess.run(["xdotool", "getwindowgeometry", "--shell", wid], env=sb.env, capture_output=True,
                                  text=True, check=True).stdout
            vals = dict(line.split("=", 1) for line in geom.strip().splitlines() if "=" in line)
            self.assertLessEqual(int(vals["WIDTH"]), 1200, f"UI window too wide: {vals}")
            self.assertLessEqual(int(vals["HEIGHT"]), 720, f"UI window too tall: {vals}")
            click(sb, 335, 390)             # Nebula Shader card (6 adjustable settings)
            time.sleep(1.5)
            before = sb.screenshot()
            before.savev(str(ARTIFACTS / "ui_library_scroll_before.png"), "png", [], [])
            # Scroll down inside the detail panel; the pointer sits over the settings area.
            subprocess.run(["xdotool", "mousemove", "1000", "540"], env=sb.env, check=True)
            for _ in range(5):
                subprocess.run(["xdotool", "click", "5"], env=sb.env, check=True)
                time.sleep(0.12)
            time.sleep(0.6)
            after = sb.screenshot()
            after.savev(str(ARTIFACTS / "ui_library_scroll_after.png"), "png", [], [])
            # Settings area visibly scrolled; no slider value changed while wheeling.
            panel_diff = crop_diff_ratio(before, after, 845, 100, 330, 480)
            self.assertGreater(panel_diff, 0.01, "detail panel did not scroll")
            self.assertEqual(sb.status().get("wallpaper_settings", {}).get("nebula-shader", {}), {},
                             "scrolling over a settings slider changed a value")
            # Apply button stays pinned at the bottom of the panel and still works.
            apply_drop = crop_diff_ratio(before, after, 975, 580, 150, 40)
            self.assertLess(apply_drop, 0.02, "Apply button moved while scrolling the settings")
            click(sb, 1047, 600)            # Apply Wallpaper
            time.sleep(1.0)
            rc, out, err = finish_ui(proc)
            self.assertEqual(rc, 0, err)
            self.assertEqual(err, "", err)
            sb.poll(lambda s: s["current"].get("main", {}).get("wallpaper") == "nebula-shader", timeout=8,
                    desc="Nebula applied after scrolling settings panel")
            self.assertTrue(shot_a.is_file() and shot_a.stat().st_size > 15000)
            self.assertTrue(shot_b.is_file() and shot_b.stat().st_size > 15000)


if __name__ == "__main__":
    ARTIFACTS.mkdir(exist_ok=True)
    unittest.main(verbosity=2)
