#!/usr/bin/env python3
"""Close only a verified Deep Rock Galactic Message dialog, without screenshots."""
import argparse
import ctypes as C
import json
import os
from pathlib import Path
import re
import subprocess
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pid", type=int)
    parser.add_argument("--display-env", type=Path)
    parser.add_argument("--window-title", default="Message")
    args = parser.parse_args()
    proc = Path("/proc") / str(args.pid)
    if not proc.exists():
        print(json.dumps({"already_exited": True}))
        return
    if not (proc / "comm").read_text().startswith("FSD"):
        raise RuntimeError("target is not DRG")
    env = dict(s.split("=", 1) for s in (proc / "environ").read_bytes().decode().split("\0") if "=" in s)
    if env.get("SteamAppId") != "548430":
        raise RuntimeError("wrong application")
    if args.display_env:
        for entry in json.loads(args.display_env.read_text()):
            key, value = entry.split("=", 1)
            os.environ[key] = value
        if os.environ.get("DISPLAY") == ":0" or env.get("DISPLAY") != os.environ.get("DISPLAY"):
            raise RuntimeError("require the game's private display")
    else:
        for p in Path("/proc").iterdir():
            if not p.name.isdigit():
                continue
            try:
                if (p / "comm").read_text().strip() == "Xwayland":
                    argv = (p / "cmdline").read_bytes().decode().split("\0")
                    os.environ["XAUTHORITY"] = argv[argv.index("-auth") + 1]
                    break
            except OSError:
                pass
        os.environ["DISPLAY"] = ":0"
    clients = subprocess.check_output(["xprop", "-root", "_NET_CLIENT_LIST"], text=True)
    matches = []
    for wid in re.findall(r"0x[0-9a-f]+", clients):
        props = subprocess.check_output(["xprop", "-id", wid, "_NET_WM_PID", "_NET_WM_NAME", "WM_CLASS"], text=True)
        if (re.search(r"_NET_WM_PID\(CARDINAL\) = " + str(args.pid) + r"\s", props)
                and json.dumps(args.window_title) in props and "steam_app_548430" in props):
            matches.append(int(wid, 16))
    if len(matches) != 1:
        raise RuntimeError("require exactly one matching game dialog")

    class Data(C.Union):
        _fields_ = [("b", C.c_char * 20), ("s", C.c_short * 10), ("l", C.c_long * 5)]

    class ClientMessage(C.Structure):
        _fields_ = [("type", C.c_int), ("serial", C.c_ulong), ("send_event", C.c_int),
                    ("display", C.c_void_p), ("window", C.c_ulong), ("message_type", C.c_ulong),
                    ("format", C.c_int), ("data", Data)]

    class Event(C.Union):
        _fields_ = [("xclient", ClientMessage), ("pad", C.c_long * 24)]

    x = C.CDLL("libX11.so")
    x.XOpenDisplay.argtypes = [C.c_char_p]
    x.XOpenDisplay.restype = C.c_void_p
    x.XInternAtom.argtypes = [C.c_void_p, C.c_char_p, C.c_int]
    x.XInternAtom.restype = C.c_ulong
    x.XSendEvent.argtypes = [C.c_void_p, C.c_ulong, C.c_int, C.c_long, C.POINTER(Event)]
    x.XSendEvent.restype = C.c_int
    x.XFlush.argtypes = [C.c_void_p]
    x.XCloseDisplay.argtypes = [C.c_void_p]
    d = x.XOpenDisplay(None)
    if not d:
        raise RuntimeError("cannot open X11 display")
    try:
        event = Event()
        event.xclient.type = 33
        event.xclient.display = d
        event.xclient.window = matches[0]
        event.xclient.message_type = x.XInternAtom(d, b"WM_PROTOCOLS", 0)
        event.xclient.format = 32
        event.xclient.data.l[0] = x.XInternAtom(d, b"WM_DELETE_WINDOW", 0)
        if not x.XSendEvent(d, matches[0], 0, 0, C.byref(event)):
            raise RuntimeError("close request failed")
        x.XFlush(d)
    finally:
        x.XCloseDisplay(d)
    for _ in range(40):
        if not proc.exists():
            break
        time.sleep(.25)
    print(json.dumps({"dialog": hex(matches[0]), "game_exited": not proc.exists()}))


if __name__ == "__main__":
    main()
