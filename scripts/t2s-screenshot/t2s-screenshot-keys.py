#!/usr/bin/python3
# t2s-screenshot-keys - Volume-Down + Power takes a screenshot (root OpenRC service)
#
# GNOME Mobile has no key chord for screenshots (only the Power menu button). The buttons are
# two evdev devices ("gpio_keys": volume keys, "sec-pmic-key": power). This daemon
# grabs both exclusively, so the compositor sees nothing from them, and passes every
# key event on through one uinput device ("t2s-keys-relay") - except while the chord
# Volume-Down + Power is pressed: that is swallowed (no volume step, no screen
# blank/power menu) and runs /usr/bin/t2s-screenshot as the desktop user.
#
# Cost: a lone Volume-Down or Power press is held back for CHORD_MS (120 ms) to see
# whether the other key follows; releases and repeats keep their order.
# Safety: the grabs end with the process (kernel), so if this daemon dies the buttons
# go straight back to the session. If the relay device cannot be created nothing is grabbed.
#
# Test hooks (not used by the service): T2S_KEYS_VOL / T2S_KEYS_PWR (device paths),
# T2S_KEYS_DRY=1 (log relayed events instead of injecting them), T2S_KEYS_SHOT,
# T2S_KEYS_USER="" (no privilege drop).
import os, select, signal, subprocess, sys, time
import libevdev
from libevdev import EV_KEY, EV_SYN

CHORD_S = float(os.environ.get("T2S_KEYS_CHORD_MS", "120")) / 1000.0
COOLDOWN_S = 1.5
USER = os.environ.get("T2S_KEYS_USER", "10000:10000")  # uid:gid of the desktop user ("" = no drop, tests)
SHOT = os.environ.get("T2S_KEYS_SHOT", "/usr/bin/t2s-screenshot")
DRY = os.environ.get("T2S_KEYS_DRY") == "1"
VOL_NAME, PWR_NAME = "gpio_keys", "sec-pmic-key"
OK_FLAG = os.environ.get("T2S_KEYS_FLAG", "/var/lib/t2s-screenshot/pending")
# the chord keys; everything else on these devices is passed straight through
K_A, K_B = EV_KEY.KEY_VOLUMEDOWN, EV_KEY.KEY_POWER


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


def find_dev(name):
    base = "/sys/class/input"
    for e in sorted(os.listdir(base)):
        if not e.startswith("event"):
            continue
        try:
            n = open(f"{base}/{e}/device/name").read().strip()
        except OSError:
            continue
        if n == name:
            return "/dev/input/" + e
    return None


class Src:
    def __init__(self, path):
        self.path = path
        self.fd = open(path, "rb", buffering=0)
        os.set_blocking(self.fd.fileno(), False)
        self.dev = libevdev.Device(self.fd)
        self.dev.grab()


def main():
    vpath = os.environ.get("T2S_KEYS_VOL") or find_dev(VOL_NAME)
    ppath = os.environ.get("T2S_KEYS_PWR") or find_dev(PWR_NAME)
    if not vpath or not ppath:
        log("input devices not found:", vpath, ppath)
        return 1

    # relay device: union of the keys of both sources
    keys = set()
    for p in (vpath, ppath):
        with open(p, "rb") as f:
            keys.update(libevdev.Device(f).evbits.get(EV_KEY, []))
    if K_A not in keys or K_B not in keys:
        log("expected keys missing on", vpath, ppath)
        return 1
    rd = libevdev.Device()
    rd.name = "t2s-keys-relay"
    rd.id = {"bustype": 0x19, "vendor": 0, "product": 0, "version": 1}
    for k in sorted(keys, key=lambda x: x.value):
        rd.enable(k)
    relay = None
    if not DRY:
        relay = rd.create_uinput_device()   # raises if /dev/uinput is unusable: nothing grabbed yet
        log("relay device", relay.devnode)

    def emit(code, val):
        if DRY:
            log("RELAY", code.name, val)
        else:
            relay.send_events([libevdev.InputEvent(code, val), libevdev.InputEvent(EV_SYN.SYN_REPORT, 0)])

    srcs = [Src(vpath), Src(ppath)]
    log("grabbed", vpath, ppath, "chord window", int(CHORD_S * 1000), "ms")

    # per chord key: down (physically), fwd (press was forwarded), t0 (press time while held back)
    st = {K_A: dict(down=False, fwd=False, t0=None), K_B: dict(down=False, fwd=False, t0=None)}
    chord = False
    last_shot = 0.0
    stop = []
    signal.signal(signal.SIGTERM, lambda *a: stop.append(1))
    signal.signal(signal.SIGINT, lambda *a: stop.append(1))
    healthy_at = time.monotonic() + 15

    def fire():
        """Run the screenshot helper; returns "wake" if the screen was off."""
        nonlocal last_shot
        now = time.monotonic()
        if now - last_shot < COOLDOWN_S:
            return None
        last_shot = now
        log("chord: screenshot")
        pre = None
        if USER:
            uid, gid = (int(x) for x in USER.split(":"))
            pre = lambda: (os.setgroups([]), os.setgid(gid), os.setuid(uid))
        try:
            r = subprocess.run([SHOT], preexec_fn=pre, timeout=10, stdout=subprocess.DEVNULL,
                               stderr=subprocess.PIPE, env={"HOME": "/home/user", "PATH": "/usr/bin:/bin"})
            log("screenshot rc", r.returncode, r.stderr.decode(errors="replace").strip()[:200])
            if r.returncode == 2:
                return "wake"    # screen was off: somebody only woke the phone
        except Exception as e:
            log("screenshot failed:", e)
        return None

    while not stop:
        now = time.monotonic()
        dl = [s["t0"] + CHORD_S for s in st.values() if s["t0"] is not None]
        timeout = max(0.0, min(dl) - now) if dl else 1.0
        r, _, _ = select.select([s.fd for s in srcs], [], [], timeout)
        now = time.monotonic()
        if healthy_at and now > healthy_at:
            healthy_at = 0
            try:
                os.unlink(OK_FLAG)
            except OSError:
                pass
        for k, s in st.items():      # held-back press timed out: forward it
            if s["t0"] is not None and now >= s["t0"] + CHORD_S:
                s["t0"] = None
                s["fwd"] = True
                emit(k, 1)
        batch = []
        for src in srcs:
            if src.fd not in r:
                continue
            try:
                evs = list(src.dev.events())
            except libevdev.EventsDroppedException:
                evs = list(src.dev.sync())
            batch += [e for e in evs if e.type == EV_KEY]
        batch.sort(key=lambda e: (e.sec, e.usec))    # keep the order across the two devices
        for e in batch:
            code, val = e.code, e.value
            if code not in st:
                emit(code, val)
                continue
            s = st[code]
            ocode = K_B if code == K_A else K_A
            other = st[ocode]
            if val == 1:
                s["down"] = True
                if chord and other["down"]:
                    s["t0"] = None            # 2nd tap of one key while the other is held: swallow
                    s["fwd"] = False
                    fire()
                elif other["down"] and other["t0"] is not None:
                    # other key still held back: this is the chord
                    if fire() == "wake":      # screen off: pass both presses through
                        for kk in (ocode, code):
                            st[kk]["t0"] = None
                            st[kk]["fwd"] = True
                            emit(kk, 1)
                    else:
                        chord = True
                        s["t0"] = other["t0"] = None
                        s["fwd"] = other["fwd"] = False
                else:
                    s["fwd"] = False
                    s["t0"] = now             # hold back, wait for the other key
            elif val == 0:
                was_down = s["down"]
                s["down"] = False
                if not was_down:
                    continue
                if s["t0"] is not None:       # released inside the window: send press + release
                    s["t0"] = None
                    emit(code, 1)
                    emit(code, 0)
                elif s["fwd"]:
                    emit(code, 0)
                s["fwd"] = False
                if chord and not st[K_A]["down"] and not st[K_B]["down"]:
                    chord = False
            else:                             # autorepeat
                if s["fwd"]:
                    emit(code, 2)
    log("stopping (ungrab)")
    try:
        os.unlink(OK_FLAG)
    except OSError:
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
