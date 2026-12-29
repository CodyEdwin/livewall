#!/usr/bin/env python3
"""Test helper: a small GTK drag-source window exposing file URIs via text/uri-list."""
import sys
from pathlib import Path

import gi

gi.require_version("Gtk", "3.0")
gi.require_version("Gdk", "3.0")
from gi.repository import Gdk, GLib, Gtk  # noqa: E402

files = sys.argv[1:]
win = Gtk.Window(title="LW Drag Source")
win.set_decorated(False)
win.set_default_size(170, 110)
win.move(40, 40)
box = Gtk.EventBox()
box.set_size_request(170, 110)
box.modify_bg(Gtk.StateType.NORMAL, Gdk.Color(0x33, 0x66, 0xCC))
box.add(Gtk.Label(label="DRAG FILES"))
win.add(box)

targets = [Gtk.TargetEntry.new("text/uri-list", 0, 0)]


def on_data_get(widget, context, selection, info, time):
    selection.set_uris([Path(f).resolve().as_uri() for f in files])


box.drag_source_set(Gdk.ModifierType.BUTTON1_MASK, targets, Gdk.DragAction.COPY)
box.connect("drag-data-get", on_data_get)
win.show_all()
GLib.timeout_add(60000, Gtk.main_quit)
Gtk.main()
