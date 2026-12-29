#!/usr/bin/env python3
"""Test helper: opens a fullscreen or normal GTK window for auto-pause tests."""
import sys

import gi

gi.require_version("Gtk", "3.0")
from gi.repository import GLib, Gtk  # noqa: E402

mode = sys.argv[1] if len(sys.argv) > 1 else "fullscreen"
title = sys.argv[2] if len(sys.argv) > 2 else "LWTestWindow"
win = Gtk.Window(title=title)
if mode == "fullscreen":
    win.set_default_size(1280, 720)
    win.move(0, 0)
    win.add(Gtk.Label(label="Fullscreen test window"))
    win.show_all()
    win.fullscreen()
else:
    win.set_default_size(420, 260)
    win.move(200, 160)
    win.add(Gtk.Label(label="Normal test window"))
    win.show_all()
    win.present()
GLib.timeout_add(60000, Gtk.main_quit)
Gtk.main()
