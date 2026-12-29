#!/usr/bin/env python3
"""Build-time helper: generate preview.png files for built-in wallpapers.

Scenes and web wallpapers get branded gradient cards; video/GIF previews are
extracted with ffmpeg. Run from the repository root: python3 scripts/gen_previews.py
This is a build script only; application source is C++.
"""
import subprocess
import sys
from pathlib import Path

import cairo

ROOT = Path(__file__).resolve().parents[1]
WALLS = ROOT / "data" / "wallpapers"
W, H = 480, 270

PALETTES = {
    "aurora-drift": ((0.02, 0.05, 0.16), (0.12, 0.45, 0.55), "Aurora Drift"),
    "starlight-clock": ((0.05, 0.03, 0.16), (0.42, 0.30, 0.78), "Starlight Clock"),
    "matrix-rain": ((0.01, 0.05, 0.04), (0.08, 0.50, 0.25), "Matrix Rain"),
    "nebula-shader": ((0.03, 0.02, 0.12), (0.46, 0.28, 0.86), "Nebula Shader"),
    "minimal-clock": ((0.09, 0.03, 0.13), (0.60, 0.25, 0.52), "Minimal Clock"),
    "chromatic-tide": ((0.03, 0.08, 0.22), (0.72, 0.22, 0.50), "Chromatic Tide"),
    "orbital-loop": ((0.07, 0.06, 0.24), (0.88, 0.50, 0.18), "Orbital Loop"),
}


def card(name: str, c0, c1, title: str, out: Path) -> None:
    surface = cairo.ImageSurface(cairo.FORMAT_ARGB32, W, H)
    cr = cairo.Context(surface)
    g = cairo.LinearGradient(0, 0, W, H)
    g.add_color_stop_rgb(0, *c0)
    g.add_color_stop_rgb(1, *c1)
    cr.set_source(g)
    cr.paint()
    for i in range(6):
        cr.set_source_rgba(1, 1, 1, 0.05 + i * 0.025)
        cr.arc(W * 0.8, H * 0.38, 30 + i * 26, 0, 6.2832)
        cr.set_line_width(3)
        cr.stroke()
    cr.set_source_rgba(1, 1, 1, 0.94)
    cr.select_font_face("Sans", cairo.FONT_SLANT_NORMAL, cairo.FONT_WEIGHT_BOLD)
    cr.set_font_size(30)
    cr.move_to(26, 52)
    cr.show_text(title)
    cr.set_font_size(13)
    cr.set_source_rgba(1, 1, 1, 0.72)
    cr.move_to(27, 74)
    cr.show_text("LIVEWALL  ·  " + name)
    cr.set_source_rgba(1, 1, 1, 0.85)
    cr.rectangle(26, H - 36, 72, 5)
    cr.fill()
    surface.write_to_png(str(out))


def main() -> int:
    for wdir in sorted(WALLS.iterdir()):
        if not wdir.is_dir():
            continue
        name = wdir.name
        project = (wdir / "project.json").read_text(encoding="utf-8")
        out = wdir / "preview.png"
        if name in ("chromatic-tide", "orbital-loop"):
            src = wdir / ("video.mp4" if name == "chromatic-tide" else "image.gif")
            proc = subprocess.run([
                "ffmpeg", "-y", "-loglevel", "error", "-ss", "1", "-i", str(src), "-frames:v", "1",
                "-vf", f"scale={W}:{H}:force_original_aspect_ratio=increase,crop={W}:{H}", str(out),
            ])
            if proc.returncode != 0 or not out.is_file():
                c0, c1, title = PALETTES.get(name, ((0.05, 0.05, 0.15), (0.4, 0.3, 0.7), name))
                card(name, c0, c1, title, out)
        elif name in PALETTES:
            c0, c1, title = PALETTES[name]
            card(name, c0, c1, title, out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
