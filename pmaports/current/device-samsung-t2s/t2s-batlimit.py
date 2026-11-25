#!/usr/bin/python3
# Root helper for the "Battery protection" quick setting. Watches the flag file
# /var/lib/t2s-batlimit/enabled (user-owned dir) and writes exactly one of two
# fixed values to the Samsung sec battery knob: 80 (flag present) or 0 (absent).
# Nothing from the flag's contents or the user is ever used.
import ctypes, os, select, struct, sys, time

DIR = "/var/lib/t2s-batlimit"
FLAG = DIR + "/enabled"
KNOB = "/sys/class/power_supply/battery/batt_full_capacity"
LIMIT = "80"

def apply():
    want = LIMIT if os.path.lexists(FLAG) else "0"
    try:
        cur = open(KNOB).read().strip()
        if cur != want and (want == LIMIT or cur == LIMIT):
            with open(KNOB, "w") as f:
                f.write(want)
    except OSError as e:
        print("batlimit:", e, file=sys.stderr, flush=True)

libc = ctypes.CDLL("libc.so.6", use_errno=True)
fd = libc.inotify_init1(os.O_NONBLOCK | os.O_CLOEXEC)
# IN_CREATE|IN_DELETE|IN_MOVED_FROM|IN_MOVED_TO|IN_ATTRIB|IN_CLOSE_WRITE
libc.inotify_add_watch(fd, DIR.encode(), 0x100 | 0x200 | 0x40 | 0x80 | 0x4 | 0x8)
apply()
while True:
    r, _, _ = select.select([fd], [], [], 30)  # also re-apply every 30 s
    if r:
        try:
            os.read(fd, 4096)
        except BlockingIOError:
            pass
        time.sleep(0.2)
    apply()
