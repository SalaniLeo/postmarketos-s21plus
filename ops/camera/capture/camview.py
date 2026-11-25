#!/usr/bin/env python3
# Phone (user session): show /dev/shm/t2s-cam.rgb (u32 w, u32 h, RGB24) written by iscap -P.
import os, struct, gi
gi.require_version("Gtk", "4.0")
from gi.repository import Gtk, Gdk, GLib

PATH = "/dev/shm/t2s-cam.rgb"


class App(Gtk.Application):
    def __init__(self):
        super().__init__(application_id="local.t2s.camview")
        self.mtime = 0

    def do_activate(self):
        win = Gtk.ApplicationWindow(application=self, title="Front camera")
        self.pic = Gtk.Picture(content_fit=Gtk.ContentFit.CONTAIN)
        win.set_child(self.pic)
        win.present()
        GLib.timeout_add(30, self.tick)

    def tick(self):
        try:
            st = os.stat(PATH)
            if st.st_mtime_ns != self.mtime:
                self.mtime = st.st_mtime_ns
                with open(PATH, "rb") as f:
                    d = f.read()
                w, h = struct.unpack("<II", d[:8])
                if len(d) >= 8 + w * h * 3:
                    tex = Gdk.MemoryTexture.new(w, h, Gdk.MemoryFormat.R8G8B8,
                                                GLib.Bytes.new(d[8:8 + w * h * 3]), w * 3)
                    self.pic.set_paintable(tex)
        except (OSError, struct.error):
            pass
        return True


App().run(None)
