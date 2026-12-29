#!/usr/bin/env python3
"""Desktop icons integration tests (Xvfb). Run via tests/run_all.sh or make test."""
import json
import os
import shutil
import signal
import subprocess
import sys
import time
import unittest
from contextlib import contextmanager
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from harness import ARTIFACTS, REPO, Sandbox  # noqa: E402

DISPLAY = ":75"
ONE = [{"id": "main", "x": 0, "y": 0, "width": 1280, "height": 720, "primary": True}]
DRAG_SOURCE = Path(__file__).resolve().parent / "helpers" / "drag_source.py"


def icons_debug(st):
    w = st.get("windows", {}).get("main", {})
    return (w.get("debug") or {}).get("desktopIcons")


def wait_icons(sb, predicate, timeout=14.0, desc="desktop icons"):
    def check(st):
        di = icons_debug(st)
        return bool(di) and bool(predicate(di, st))
    return sb.poll(check, timeout=timeout, desc=desc)


def item_by_name(di, name):
    for it in di.get("items", []):
        if it["name"] == name:
            return it
    return None


def center(item):
    return item["x"] + item["width"] // 2, item["y"] + item["height"] // 2


def xdo(sb, *args, check=True):
    r = subprocess.run(["xdotool", *map(str, args)], env=sb.env, capture_output=True, text=True)
    if check and r.returncode != 0:
        raise AssertionError(f"xdotool {' '.join(map(str, args))} failed: {r.stderr}")
    return r


def wait_window(sb, pattern, timeout=6.0):
    deadline = time.time() + timeout
    while time.time() < deadline:
        r = xdo(sb, "search", "--name", pattern, check=False)
        if r.returncode == 0 and r.stdout.strip():
            return r.stdout.strip().splitlines()[0]
        time.sleep(0.1)
    raise AssertionError(f"window matching {pattern!r} did not appear")


def focus_window(sb, wid):
    xdo(sb, "windowfocus", "--sync", wid)


def crop_diff_ratio(a, b, x, y, w, h, threshold=24):
    pa, pb = a.get_pixels(), b.get_pixels()
    na, nb = a.get_n_channels(), b.get_n_channels()
    sa, sb_ = a.get_rowstride(), b.get_rowstride()
    width, height = a.get_width(), a.get_height()
    x0, y0 = max(0, x), max(0, y)
    x1, y1 = min(width, x + w), min(height, y + h)
    changed = total = 0
    for yy in range(y0, y1):
        row_a = yy * sa
        row_b = yy * sb_
        for xx in range(x0, x1):
            ia = row_a + xx * na
            ib = row_b + xx * nb
            total += 1
            if abs(pa[ia] - pb[ib]) + abs(pa[ia + 1] - pb[ib + 1]) + abs(pa[ia + 2] - pb[ib + 2]) > threshold:
                changed += 1
    return changed / max(1, total)


def write_text(path: Path, text: str):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)


def create_custom_web(sb):
    root = sb.tmp / "data" / "wallpapers" / "custom-web"
    root.mkdir(parents=True, exist_ok=True)
    (root / "project.json").write_text(json.dumps({
        "id": "custom-web",
        "title": "Custom HTML",
        "type": "web",
        "entry": "index.html",
        "author": "Tests",
        "description": "Plain HTML wallpaper used to verify mouse interaction under the icon layer.",
        "version": 1,
    }))
    (root / "index.html").write_text("""<!doctype html><html><head><meta charset="utf-8"><style>
html,body{margin:0;padding:0;height:100%;overflow:hidden;background:#102030;}
#bg{position:fixed;inset:0;background:linear-gradient(120deg,#ff2d75,#22d3ee,#facc15,#22c55e);background-size:400% 400%;
animation:shift 2.5s linear infinite alternate;}
@keyframes shift{0%{background-position:0% 50%}100%{background-position:100% 50%}}
</style></head><body><div id="bg"></div><script>
var frames = 0; var clicks = 0;
function loop(){ frames++; requestAnimationFrame(loop); }
requestAnimationFrame(loop);
window.addEventListener('click', function(e){ clicks++; });
window.__livewallDebug = function(){
  return {type:'web', renderer:'dom', frames:frames, clicks:clicks, errors:[]};
};
</script></body></html>""")


@contextmanager
def started_sandbox(with_wm=False, setup=None):
    sb = Sandbox(DISPLAY, layout=ONE, with_wm=with_wm, autostart_engine=False)
    sb.start_display()
    try:
        if setup:
            setup(sb)
        sb.start_engine()
        yield sb
    finally:
        sb.stop()


def xfdesktop_pids_on_display(sb):
    out = []
    for p in Path("/proc").iterdir():
        if not p.name.isdigit():
            continue
        try:
            if (p / "comm").read_text().strip() != "xfdesktop":
                continue
            env = (p / "environ").read_bytes().split(b"\0")
            if f"DISPLAY={sb.display}".encode() in env:
                out.append(int(p.name))
        except (OSError, PermissionError):
            continue
    return sorted(out)


def xfdesktop_window_present(sb):
    r = subprocess.run(["xprop", "-root", "XFCE_DESKTOP_WINDOW"], env=sb.env, capture_output=True, text=True)
    marker = "window id # "
    if marker not in r.stdout:
        return False
    wid = r.stdout.split(marker, 1)[1].split()[0].strip()
    info = subprocess.run(["xwininfo", "-id", wid], env=sb.env, capture_output=True, text=True)
    return info.returncode == 0 and "Map State: IsViewable" in info.stdout


def wait_until(predicate, timeout=12.0, interval=0.12, desc="condition"):
    deadline = time.time() + timeout
    while time.time() < deadline:
        if predicate():
            return True
        time.sleep(interval)
    return False


class DesktopIconsTests(unittest.TestCase):
    maxDiff = None

    def test_01_icons_render_and_animate_on_every_wallpaper_kind(self):
        with started_sandbox(setup=lambda sb: (
            (sb.desktop / "Projects").mkdir(exist_ok=True),
            write_text(sb.desktop / "alpha.txt", "a"),
            write_text(sb.desktop / "notes.md", "n"),
            write_text(sb.desktop / 'quote"name.txt', "q"),
            create_custom_web(sb),
        )) as sb:
            expected = {"Projects", "alpha.txt", "notes.md", 'quote"name.txt', "Home", "Trash"}
            st = wait_icons(sb, lambda di, s: di["visible"] and expected.issubset({i["name"] for i in di["items"]}),
                            desc="initial icons over default wallpaper")
            self.assertEqual({i["name"] for i in _iter_items(st)}, expected)
            # Panels/docks reserve work area via _NET_WORKAREA; a top panel pushes the icon grid down.
            subprocess.run(["xprop", "-root", "-f", "_NET_WORKAREA", "32c", "-set", "_NET_WORKAREA",
                            "0, 27, 1280, 693"], env=sb.env, check=True)
            st = wait_icons(sb, lambda di, s: di.get("inset", {}).get("top") == 27 and
                            item_by_name(di, "Projects")["y"] == 14 + 27,
                            timeout=6, desc="icons padded below top panel")
            self.assertGreaterEqual(icons_debug(st)["inset"]["top"], 27)
            self.assertEqual(item_by_name(icons_debug(st), "Projects")["y"], 14 + 27)
            subprocess.run(["xprop", "-root", "-f", "_NET_WORKAREA", "32c", "-set", "_NET_WORKAREA",
                            "0, 0, 1280, 720"], env=sb.env, check=True)
            wait_icons(sb, lambda di, s: di.get("inset", {}).get("top") == 0 and
                       item_by_name(di, "Projects")["y"] == 14, timeout=6, desc="icons restored without panel")
            kinds = [
                ("aurora-drift", "scene"),
                ("chromatic-tide", "video"),
                ("orbital-loop", "image"),
                ("matrix-rain", "web"),
                ("nebula-shader", "web"),
                ("minimal-clock", "web"),
                ("custom-web", "web"),
            ]
            for wid, kind in kinds:
                with self.subTest(wallpaper=wid):
                    sb.apply(wid)
                    st = sb.poll(lambda s: s["current"].get("main", {}).get("wallpaper") == wid and
                                 s["windows"]["main"].get("loaded") and
                                 (s["windows"]["main"].get("debug") or {}).get("type") == kind and
                                 (icons_debug(s) or {}).get("visible") and
                                 expected.issubset({i["name"] for i in (icons_debug(s) or {}).get("items", [])}) and
                                 all(i["hasImage"] for i in (icons_debug(s) or {}).get("items", [])
                                     if i["name"] in expected),
                                 timeout=14, desc=f"{wid} icons + wallpaper loaded")
                    di = icons_debug(st)
                    for it in di["items"]:
                        self.assertTrue(it["hasImage"], f"{wid}: icon image missing for {it['name']}")
                        self.assertGreater(it["width"], 40)
                        self.assertGreater(it["height"], 40)
                        self.assertEqual(it["label"], it["name"])
                        self.assertGreaterEqual(it["x"], 0)
                        self.assertLess(it["x"] + it["width"], 1280)
                        self.assertGreaterEqual(it["y"], 0)
                        self.assertLess(it["y"] + it["height"], 720)
                    self.assertEqual(st["windows"]["main"]["errors"], [])
                    if kind == "web":
                        self.assertEqual((st["windows"]["main"].get("debug") or {}).get("errors"), [])
                    if wid == "custom-web":
                        # Icon layer sits above the page and wallpaper animation still runs.
                        self.assertEqual(st["windows"]["main"]["debug"].get("errors"), [])
                    a = sb.screenshot()
                    time.sleep(0.75)
                    b = sb.screenshot()
                    ratio = Sandbox.diff_ratio(a, b)
                    self.assertGreater(ratio, 0.0004, f"{wid} did not animate with icons visible (diff={ratio})")
                    st2 = wait_icons(sb, lambda d, s: d["visible"] and d["count"] == len(di["items"]),
                                     timeout=4, desc=f"{wid} icons still visible")
                    b.savev(str(ARTIFACTS / f"icons_{wid}.png"), "png", [], [])
                    print(f"  {wid}: {len(di['items'])} icons visible, animation diff={ratio:.3f}")

            # Icons are actually composited over the wallpaper pixels.
            sb.apply("aurora-drift")
            st = wait_icons(sb, lambda d, s: d["visible"] and d["count"] >= 6 and
                            s["current"].get("main", {}).get("wallpaper") == "aurora-drift", desc="aurora with icons")
            with_icons = sb.screenshot()
            sb.cli("setting", "set", "desktop_icons", "false")
            wait_icons(sb, lambda d, s: not d["enabled"] and not d["visible"], desc="icons hidden")
            without = sb.screenshot()
            ratio = Sandbox.diff_ratio(with_icons, without)
            self.assertGreater(ratio, 0.002, f"toggling icons off did not change visible pixels (diff={ratio})")
            sb.cli("setting", "set", "desktop_icons", "true")
            st = wait_icons(sb, lambda d, s: d["enabled"] and d["visible"], desc="icons shown again")

            # Hover and selection are visible and update DOM state.
            di = icons_debug(st)
            item = item_by_name(di, "Projects")
            cx, cy = center(item)
            xdo(sb, "mousemove", 900, 560)
            time.sleep(0.35)
            before = sb.screenshot()
            xdo(sb, "mousemove", cx, cy)
            time.sleep(0.35)
            hover = sb.screenshot()
            hover_diff = crop_diff_ratio(before, hover, item["x"], item["y"], item["width"], item["height"])
            self.assertGreater(hover_diff, 0.01, "hover did not change the icon appearance")
            xdo(sb, "mousemove", cx, cy, "click", "1")
            st = wait_icons(sb, lambda d, s: d["selectedId"] == item["id"], desc="click selects icon")
            di = icons_debug(st)
            self.assertTrue(next(i for i in di["items"] if i["id"] == item["id"])["selected"])
            selected = sb.screenshot()
            sel_diff = crop_diff_ratio(hover, selected, item["x"], item["y"], item["width"], item["height"])
            self.assertGreater(sel_diff, 0.01, "selection highlight was not visibly drawn")
            # Clicking empty desktop clears selection (and wallpaper still receives clicks).
            xdo(sb, "mousemove", 880, 520, "click", "1")
            wait_icons(sb, lambda d, s: d["selectedId"] is None, desc="empty click clears selection")

            # Custom HTML wallpaper still receives clicks on empty desktop, but not on icons.
            sb.apply("custom-web")
            st = sb.poll(lambda s: s["current"].get("main", {}).get("wallpaper") == "custom-web" and
                         (s["windows"]["main"].get("debug") or {}).get("type") == "web" and
                         (icons_debug(s) or {}).get("visible"), timeout=12, desc="custom html wallpaper")
            clicks0 = st["windows"]["main"]["debug"].get("clicks", 0)
            xdo(sb, "mousemove", 820, 480, "click", "1")
            st = sb.poll(lambda s: ((s["windows"]["main"].get("debug") or {}).get("clicks", 0) > clicks0),
                         timeout=4, desc="wallpaper received empty-desktop click")
            clicks1 = st["windows"]["main"]["debug"]["clicks"]
            di = icons_debug(st)
            item = item_by_name(di, "alpha.txt")
            cx, cy = center(item)
            xdo(sb, "mousemove", cx, cy, "click", "1")
            time.sleep(0.6)
            st = sb.status()
            self.assertEqual(st["windows"]["main"]["debug"]["clicks"], clicks1,
                             "icon click leaked to the wallpaper page")
            self.assertEqual(icons_debug(st)["selectedId"], item["id"])

    def test_02_interactions_context_menu_dialogs_keyboard_monitor(self):
        sb = Sandbox(DISPLAY, layout=ONE, with_wm=True, autostart_engine=False)
        # Isolate HOME so the Home pseudo item points at a controlled directory.
        home = sb.tmp / "home"
        home.mkdir(parents=True, exist_ok=True)
        sb.env["HOME"] = str(home)
        stub_dir = sb.tmp / "bin"
        stub_dir.mkdir()
        stub_out = sb.tmp / "xdg-open.out"
        stub = stub_dir / "xdg-open"
        stub.write_text('#!/bin/sh\nprintf \'%s\\n\' "$1" >> "$STUB_OUT"\n')
        stub.chmod(0o755)
        sb.env["PATH"] = f"{stub_dir}:{sb.env['PATH']}"
        sb.env["STUB_OUT"] = str(stub_out)
        sb.start_display()
        try:
            (sb.desktop / "Folder").mkdir()
            write_text(sb.desktop / "alpha.txt", "alpha")
            write_text(sb.desktop / "keyopen.txt", "key")
            write_text(sb.desktop / "menutrash.txt", "menu trash")
            write_text(sb.desktop / "trashme.txt", "trash")
            sb.start_engine()
            sb.apply("aurora-drift")
            st = wait_icons(sb, lambda di, s: di["visible"] and item_by_name(di, "alpha.txt") is not None and
                            item_by_name(di, "Home") is not None, desc="icons ready for interactions")
            xid = st["windows"]["main"]["xid"]
            names = {i["name"] for i in icons_debug(st)["items"]}
            self.assertTrue({"Folder", "alpha.txt", "keyopen.txt", "menutrash.txt", "trashme.txt", "Home", "Trash"}
                            <= names)

            def stub_lines():
                return stub_out.read_text().splitlines() if stub_out.exists() else []

            # Double-click a file, a folder, Home and Trash.
            for target_name, expected in [
                ("alpha.txt", str(sb.desktop / "alpha.txt")),
                ("Folder", str(sb.desktop / "Folder")),
                ("Home", str(home)),
                ("Trash", "trash:///"),
            ]:
                with self.subTest(open=target_name):
                    di = icons_debug(sb.status())
                    cx, cy = center(item_by_name(di, target_name))
                    before = len(stub_lines())
                    xdo(sb, "mousemove", cx, cy, "click", "--repeat", "2", "--delay", "130", "1")
                    ok = wait_until(lambda: len(stub_lines()) > before and stub_lines()[-1] == expected, timeout=4,
                                    desc=f"double-click {target_name}")
                    self.assertTrue(ok, f"xdg-open not called with {expected!r}: {stub_lines()}")

            # Selection via single click.
            di = icons_debug(sb.status())
            alpha = item_by_name(di, "alpha.txt")
            ax, ay = center(alpha)
            xdo(sb, "mousemove", ax, ay, "click", "1")
            wait_icons(sb, lambda d, s: d["selectedId"] == alpha["id"], desc="alpha selected")

            # Context menu on a file: Open, Rename, Move to Trash, New Folder, Refresh.
            xdo(sb, "mousemove", ax, ay, "click", "3")
            st = wait_icons(sb, lambda d, s: d["menuOpen"] and d["selectedId"] == alpha["id"],
                            desc="file context menu")
            di = icons_debug(st)
            labels = [m["label"] for m in di["menuItems"]]
            self.assertEqual(labels, ["Open", "Rename", "Move to Trash", "New Folder", "Refresh"])
            before = len(stub_lines())
            open_btn = next(m for m in di["menuItems"] if m["label"] == "Open")
            xdo(sb, "mousemove", open_btn["x"] + open_btn["width"] // 2, open_btn["y"] + open_btn["height"] // 2,
                "click", "1")
            ok = wait_until(lambda: len(stub_lines()) > before and stub_lines()[-1] == str(sb.desktop / "alpha.txt"),
                            timeout=4, desc="context menu Open")
            self.assertTrue(ok, "context menu Open did not launch xdg-open")
            wait_icons(sb, lambda d, s: not d["menuOpen"], desc="menu closed after Open")

            # Context menu on a special item hides Rename / Move to Trash.
            di = icons_debug(sb.status())
            hx, hy = center(item_by_name(di, "Home"))
            xdo(sb, "mousemove", hx, hy, "click", "3")
            st = wait_icons(sb, lambda d, s: d["menuOpen"] and item_by_name(d, "Home")["selected"],
                            desc="Home context menu")
            labels = [m["label"] for m in icons_debug(st)["menuItems"]]
            self.assertEqual(labels, ["Open", "New Folder", "Refresh"])
            focus_window(sb, xid)
            xdo(sb, "key", "Escape")
            wait_icons(sb, lambda d, s: not d["menuOpen"], desc="Escape closes context menu")

            # Empty desktop context menu: New Folder via native dialog.
            xdo(sb, "mousemove", 920, 520, "click", "3")
            st = wait_icons(sb, lambda d, s: d["menuOpen"] and [m["label"] for m in d["menuItems"]] ==
                            ["New Folder", "Refresh"], desc="empty context menu")
            di = icons_debug(st)
            nf = next(m for m in di["menuItems"] if m["label"] == "New Folder")
            xdo(sb, "mousemove", nf["x"] + nf["width"] // 2, nf["y"] + nf["height"] // 2, "click", "1")
            dlg = wait_window(sb, "^New Folder$")
            focus_window(sb, dlg)
            xdo(sb, "type", "--delay", "25", "Menu Made")
            xdo(sb, "key", "Return")
            ok = wait_until(lambda: (sb.desktop / "Menu Made").is_dir(), timeout=5, desc="new folder creation")
            self.assertTrue(ok, "New Folder dialog did not create the folder")
            wait_icons(sb, lambda d, s: item_by_name(d, "Menu Made") is not None, desc="new folder icon appears")

            # Rename via F2 + native dialog.
            di = icons_debug(sb.status())
            alpha = item_by_name(di, "alpha.txt")
            ax, ay = center(alpha)
            xdo(sb, "mousemove", ax, ay, "click", "1")
            wait_icons(sb, lambda d, s: d["selectedId"] == alpha["id"], desc="alpha selected for F2")
            focus_window(sb, xid)
            xdo(sb, "key", "F2")
            dlg = wait_window(sb, "^Rename$")
            focus_window(sb, dlg)
            xdo(sb, "type", "--delay", "25", "renamed.txt")
            xdo(sb, "key", "Return")
            ok = wait_until(lambda: not (sb.desktop / "alpha.txt").exists() and (sb.desktop / "renamed.txt").is_file(),
                            timeout=5, desc="rename via F2")
            self.assertTrue(ok, "Rename dialog did not rename the file")
            wait_icons(sb, lambda d, s: item_by_name(d, "renamed.txt") is not None and
                       item_by_name(d, "alpha.txt") is None, desc="renamed icon appears")

            # Rename via context menu action.
            di = icons_debug(sb.status())
            keyopen = item_by_name(di, "keyopen.txt")
            kx, ky = center(keyopen)
            xdo(sb, "mousemove", kx, ky, "click", "3")
            st = wait_icons(sb, lambda d, s: d["menuOpen"] and d["selectedId"] == keyopen["id"],
                            desc="keyopen context menu")
            rename_btn = next(m for m in icons_debug(st)["menuItems"] if m["label"] == "Rename")
            xdo(sb, "mousemove", rename_btn["x"] + rename_btn["width"] // 2,
                rename_btn["y"] + rename_btn["height"] // 2, "click", "1")
            dlg = wait_window(sb, "^Rename$")
            focus_window(sb, dlg)
            xdo(sb, "type", "--delay", "25", "keyopen2.txt")
            xdo(sb, "key", "Return")
            self.assertTrue(wait_until(lambda: (sb.desktop / "keyopen2.txt").is_file() and
                                       not (sb.desktop / "keyopen.txt").exists(), timeout=5,
                                       desc="rename via context menu"))
            wait_icons(sb, lambda d, s: item_by_name(d, "keyopen2.txt") is not None,
                       desc="keyopen2 icon appears")

            # Invalid rename (existing target) shows an error dialog and keeps the file.
            di = icons_debug(sb.status())
            alpha = item_by_name(di, "renamed.txt")
            ax, ay = center(alpha)
            xdo(sb, "mousemove", ax, ay, "click", "1")
            wait_icons(sb, lambda d, s: d["selectedId"] == alpha["id"], desc="renamed.txt selected")
            focus_window(sb, xid)
            xdo(sb, "key", "F2")
            dlg = wait_window(sb, "^Rename$")
            focus_window(sb, dlg)
            xdo(sb, "type", "--delay", "25", "keyopen2.txt")
            xdo(sb, "key", "Return")
            err_dlg = wait_window(sb, "^Rename failed$")
            focus_window(sb, err_dlg)
            xdo(sb, "key", "Return")
            self.assertTrue((sb.desktop / "renamed.txt").is_file())
            self.assertTrue((sb.desktop / "keyopen2.txt").is_file())
            wait_icons(sb, lambda d, s: item_by_name(d, "renamed.txt") is not None,
                       desc="renamed.txt still present after failed rename")

            # Delete key moves the selected file to Trash (removed from Desktop, kept in Trash).
            di = icons_debug(sb.status())
            trash_item = item_by_name(di, "trashme.txt")
            tx, ty = center(trash_item)
            xdo(sb, "mousemove", tx, ty, "click", "1")
            wait_icons(sb, lambda d, s: d["selectedId"] == trash_item["id"], desc="trashme selected")
            focus_window(sb, xid)
            xdo(sb, "key", "Delete")
            self.assertTrue(wait_until(lambda: not (sb.desktop / "trashme.txt").exists(), timeout=5,
                                       desc="Delete key moved file to Trash"))
            wait_icons(sb, lambda d, s: item_by_name(d, "trashme.txt") is None, desc="trashme icon removed")
            trashed = sb.tmp / "xdg-data" / "Trash" / "files" / "trashme.txt"
            self.assertTrue(trashed.is_file(), f"trashed file missing from {trashed}")

            # Enter opens the selected item via keyboard.
            di = icons_debug(sb.status())
            keyopen2 = item_by_name(di, "keyopen2.txt")
            k2x, k2y = center(keyopen2)
            xdo(sb, "mousemove", k2x, k2y, "click", "1")
            wait_icons(sb, lambda d, s: d["selectedId"] == keyopen2["id"], desc="keyopen2 selected")
            focus_window(sb, xid)
            before = len(stub_lines())
            xdo(sb, "key", "Return")
            ok = wait_until(lambda: len(stub_lines()) > before and
                            stub_lines()[-1] == str(sb.desktop / "keyopen2.txt"), timeout=4,
                            desc="Enter opens selected item")
            self.assertTrue(ok, "Enter key did not open the selected file")

            # Escape clears selection.
            focus_window(sb, xid)
            xdo(sb, "key", "Escape")
            wait_icons(sb, lambda d, s: d["selectedId"] is None, desc="Escape clears selection")

            # Context menu Move to Trash.
            di = icons_debug(sb.status())
            mt = item_by_name(di, "menutrash.txt")
            mx, my = center(mt)
            xdo(sb, "mousemove", mx, my, "click", "3")
            st = wait_icons(sb, lambda d, s: d["menuOpen"] and d["selectedId"] == mt["id"],
                            desc="menutrash context menu")
            trash_btn = next(m for m in icons_debug(st)["menuItems"] if m["label"] == "Move to Trash")
            xdo(sb, "mousemove", trash_btn["x"] + trash_btn["width"] // 2,
                trash_btn["y"] + trash_btn["height"] // 2, "click", "1")
            self.assertTrue(wait_until(lambda: not (sb.desktop / "menutrash.txt").exists(), timeout=5,
                                       desc="context menu Move to Trash"))
            wait_icons(sb, lambda d, s: item_by_name(d, "menutrash.txt") is None, desc="menutrash icon removed")

            # Live directory monitoring picks up external add/remove without Refresh.
            write_text(sb.desktop / "monitored.txt", "m")
            wait_icons(sb, lambda d, s: item_by_name(d, "monitored.txt") is not None,
                       timeout=6, desc="monitor added file")
            (sb.desktop / "monitored.txt").unlink()
            wait_icons(sb, lambda d, s: item_by_name(d, "monitored.txt") is None,
                       timeout=6, desc="monitor removed file")
            (sb.desktop / "Folder").rmdir()
            wait_icons(sb, lambda d, s: item_by_name(d, "Folder") is None, timeout=6, desc="monitor removed folder")

            # Refresh action through the empty-desktop context menu.
            write_text(sb.desktop / "refreshed.txt", "r")
            xdo(sb, "mousemove", 940, 540, "click", "3")
            st = wait_icons(sb, lambda d, s: d["menuOpen"] and [m["label"] for m in d["menuItems"]] ==
                            ["New Folder", "Refresh"], desc="refresh context menu")
            refresh_btn = next(m for m in icons_debug(st)["menuItems"] if m["label"] == "Refresh")
            xdo(sb, "mousemove", refresh_btn["x"] + refresh_btn["width"] // 2,
                refresh_btn["y"] + refresh_btn["height"] // 2, "click", "1")
            wait_icons(sb, lambda d, s: item_by_name(d, "refreshed.txt") is not None and not d["menuOpen"],
                       desc="refresh picks up new file")
            self.assertEqual(sb.status()["runtime_errors"], [])
            sb.capture("icons_interactions.png")
        finally:
            sb.stop()

    def test_03_drag_and_drop_copies_files_without_overwrite(self):
        sb = Sandbox(DISPLAY, layout=ONE, with_wm=True, autostart_engine=False)
        sb.start_display()
        helper = None
        try:
            write_text(sb.desktop / "report.txt", "original")
            incoming = sb.tmp / "incoming"
            write_text(incoming / "report.txt", "incoming copy")
            write_text(incoming / "dropped.txt", "dropped")
            write_text(incoming / "dropdir" / "nested.txt", "nested")
            sb.start_engine()
            sb.apply("aurora-drift")
            st = wait_icons(sb, lambda d, s: d["visible"] and item_by_name(d, "report.txt") is not None,
                            desc="icons before drop")
            helper = subprocess.Popen([sys.executable, str(DRAG_SOURCE), str(incoming / "report.txt"),
                                       str(incoming / "dropped.txt"), str(incoming / "dropdir")],
                                      env=sb.env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            wid = wait_window(sb, "^LW Drag Source$")
            geom = xdo(sb, "getwindowgeometry", "--shell", wid).stdout
            vals = dict(line.split("=", 1) for line in geom.strip().splitlines() if "=" in line)
            sx = int(vals["X"]) + int(vals["WIDTH"]) // 2
            sy = int(vals["Y"]) + int(vals["HEIGHT"]) // 2
            args = ["mousemove", sx, sy, "mousedown", "1", "sleep", "0.25"]
            for i in range(1, 8):
                px = int(sx + (780 - sx) * i / 7)
                py = int(sy + (380 - sy) * i / 7)
                args += ["mousemove", px, py, "sleep", "0.1"]
            args += ["sleep", "0.4", "mouseup", "1"]
            xdo(sb, *args)
            ok = wait_until(lambda: (sb.desktop / "dropped.txt").is_file() and
                             (sb.desktop / "dropdir" / "nested.txt").is_file() and
                             (sb.desktop / "report (2).txt").is_file(), timeout=8, desc="dropped files copied")
            self.assertTrue(ok, f"drop did not copy files: {sorted(p.name for p in sb.desktop.iterdir())}")
            self.assertEqual((sb.desktop / "report.txt").read_text(), "original")
            self.assertEqual((sb.desktop / "report (2).txt").read_text(), "incoming copy")
            self.assertEqual((sb.desktop / "dropped.txt").read_text(), "dropped")
            self.assertEqual((sb.desktop / "dropdir" / "nested.txt").read_text(), "nested")
            st = wait_icons(sb, lambda d, s: all(item_by_name(d, n) is not None for n in
                                                 ["report.txt", "report (2).txt", "dropped.txt", "dropdir"]),
                            timeout=6, desc="dropped icons appear")
            self.assertEqual(st["windows"]["main"]["errors"], [])
            self.assertTrue((st["windows"]["main"].get("debug") or {}).get("desktopIcons", {}).get("visible"))
            dumped = icons_debug(st)
            self.assertEqual(item_by_name(dumped, "dropdir")["kind"], "folder")
            self.assertEqual(item_by_name(dumped, "dropped.txt")["kind"], "file")
            sb.capture("icons_drag_drop.png")
        finally:
            if helper is not None:
                helper.terminate()
                try:
                    helper.wait(timeout=3)
                except Exception:
                    helper.kill()
            sb.stop()

    def test_04_xfdesktop_replaced_and_restored(self):
        sb = Sandbox(DISPLAY, layout=ONE, with_wm=True, autostart_engine=False)
        sb.start_display()
        proc = None
        try:
            write_text(sb.desktop / "visible.txt", "v")
            proc = subprocess.Popen(["xfdesktop"], env=sb.env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            if not wait_until(lambda: xfdesktop_window_present(sb) and len(xfdesktop_pids_on_display(sb)) == 1,
                              timeout=15, desc="xfdesktop startup"):
                self.fail(f"xfdesktop did not start on {DISPLAY} (pids={xfdesktop_pids_on_display(sb)})")
            self.assertEqual(len(xfdesktop_pids_on_display(sb)), 1)

            sb.start_engine()
            st = sb.poll(lambda s: s.get("desktop_icons", {}).get("replaced_xfdesktop") is True,
                         timeout=8, desc="engine replaced xfdesktop")
            self.assertEqual(st["desktop_icons"]["enabled"], True)
            self.assertEqual(st["desktop_icons"]["dir"], str(sb.desktop))
            self.assertEqual(st["desktop_dir"], str(sb.desktop))
            self.assertGreaterEqual(st["desktop_icons"]["count"], 3)  # visible.txt + Home + Trash
            self.assertEqual(st["desktop_item_count"], st["desktop_icons"]["count"])
            self.assertTrue(wait_until(lambda: not xfdesktop_window_present(sb) and
                                       len(xfdesktop_pids_on_display(sb)) == 0, timeout=6,
                                       desc="xfdesktop stopped after engine start"))
            st = wait_icons(sb, lambda d, s: d["visible"] and item_by_name(d, "visible.txt") is not None,
                            desc="icons shown after replacing xfdesktop")
            self.assertEqual(st["windows"]["main"]["errors"], [])

            # Disabling the setting restores xfdesktop and hides LiveWall icons.
            sb.cli("setting", "set", "desktop_icons", "false")
            self.assertTrue(wait_until(lambda: xfdesktop_window_present(sb) and
                                       len(xfdesktop_pids_on_display(sb)) == 1, timeout=8,
                                       desc="xfdesktop restored on disable"))
            st = sb.poll(lambda s: s["desktop_icons"]["enabled"] is False and
                         s["desktop_icons"]["replaced_xfdesktop"] is False, timeout=5, desc="status after disable")
            wait_icons(sb, lambda d, s: not d["enabled"] and not d["visible"], desc="LiveWall icons hidden")
            self.assertEqual(len(xfdesktop_pids_on_display(sb)), 1)

            # Re-enabling quits xfdesktop again and shows the icon layer.
            sb.cli("setting", "set", "desktop_icons", "true")
            self.assertTrue(wait_until(lambda: not xfdesktop_window_present(sb) and
                                       len(xfdesktop_pids_on_display(sb)) == 0, timeout=8,
                                       desc="xfdesktop stopped on re-enable"))
            st = sb.poll(lambda s: s["desktop_icons"]["enabled"] is True and
                         s["desktop_icons"]["replaced_xfdesktop"] is True, timeout=5, desc="status after enable")
            wait_icons(sb, lambda d, s: d["enabled"] and d["visible"], desc="LiveWall icons shown again")

            # Stopping the engine restores xfdesktop exactly once.
            sb.stop_engine()
            self.assertTrue(wait_until(lambda: xfdesktop_window_present(sb) and
                                       len(xfdesktop_pids_on_display(sb)) == 1, timeout=10,
                                       desc="xfdesktop restored on engine stop"))
            time.sleep(0.8)
            self.assertEqual(len(xfdesktop_pids_on_display(sb)), 1, "duplicate xfdesktop processes after restore")
            self.assertTrue(xfdesktop_window_present(sb))
            # The original xfdesktop process was quit by the engine.
            self.assertTrue(wait_until(lambda: proc.poll() is not None, timeout=3,
                                       desc="original xfdesktop exited"))
        finally:
            try:
                sb.stop_engine()
            except Exception:
                pass
            try:
                if proc is not None and proc.poll() is None:
                    proc.terminate()
            except Exception:
                pass
            subprocess.run(["xfdesktop", "--quit"], env=sb.env, capture_output=True, timeout=5)
            time.sleep(0.4)
            for pid in xfdesktop_pids_on_display(sb):
                try:
                    os.kill(pid, signal.SIGTERM)
                except OSError:
                    pass
            time.sleep(0.3)
            for pid in xfdesktop_pids_on_display(sb):
                try:
                    os.kill(pid, signal.SIGKILL)
                except OSError:
                    pass
            sb.stop()


def _iter_items(st):
    return (icons_debug(st) or {}).get("items", [])


if __name__ == "__main__":
    unittest.main(verbosity=2)
