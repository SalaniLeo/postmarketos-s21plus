#!/usr/bin/python3
"""Start/stop the local extended desktop with the physical DP cable."""
from gi.repository import Gio, GLib
from pathlib import Path
import fcntl
import os
import signal
import subprocess
import sys
import time
from session_environment import ensure_graphical_bus

ROOT = Path(__file__).resolve().parent
RUNTIME = Path(os.environ.get('XDG_RUNTIME_DIR', f'/run/user/{os.getuid()}'))
SESSION_PID = RUNTIME / 't2s-dp-extended.pid'
WATCH_PID = RUNTIME / 't2s-dp-dock.pid'
DP_STATE = Path('/sys/class/extcon/extcon0/cable.0/state')


def session_pid():
    try:
        pid = int(SESSION_PID.read_text())
        if pid > 1 and b'/extended-session.py' in Path(f'/proc/{pid}/cmdline').read_bytes():
            return pid
    except (OSError, ValueError):
        pass
    return None


def connected():
    try:
        return DP_STATE.read_text().strip() == '1'
    except OSError:
        return False


class Dock:
    def __init__(self):
        self.child = None
        self.previous = None
        self.attempts = 0
        self.next_retry = 0
        self.bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)

    def unlocked(self):
        try:
            value = self.bus.call_sync('org.gnome.ScreenSaver', '/org/gnome/ScreenSaver',
                                      'org.gnome.ScreenSaver', 'GetActive', None, None,
                                      Gio.DBusCallFlags.NONE, 2000, None).unpack()[0]
            return not value
        except GLib.Error:
            return False

    def stop_session(self):
        pid = session_pid()
        if pid:
            print('Stopping external desktop; GNOME restores mobile layout', flush=True)
            try:
                os.kill(pid, signal.SIGTERM)
            except ProcessLookupError:
                pass
        if self.child is not None:
            try:
                self.child.wait(timeout=12)
            except subprocess.TimeoutExpired:
                # Leave the stuck process for inspection; never force-kill a
                # rendering process or start a competing display owner.
                print('Display session did not stop; manual review required', flush=True)
            self.child = None

    def tick(self):
        present = connected()
        if present != self.previous:
            print(f'Physical DisplayPort connected={present}', flush=True)
            self.previous = present
            self.attempts = 0
            self.next_retry = 0
        if not present:
            if session_pid():
                self.stop_session()
            return True
        if self.child is not None and self.child.poll() is not None:
            print(f'Display session exited ({self.child.returncode})', flush=True)
            self.child = None
            self.next_retry = time.monotonic() + 5
        if self.child is not None:
            return True
        if session_pid() or not self.unlocked():
            return True
        if self.attempts >= 3 or time.monotonic() < self.next_retry:
            return True
        env = dict(os.environ, T2S_DP_GPU_COPY='1')
        print('Starting GPU extended desktop', flush=True)
        self.attempts += 1
        self.next_retry = time.monotonic() + 5
        self.child = subprocess.Popen([sys.executable, str(ROOT / 'extended-session.py')], env=env)
        return True


def main():
    lock = open(RUNTIME / 't2s-dp-dock.lock', 'w')
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        sys.exit('Display hotplug controller already running')
    ensure_graphical_bus()
    logdir = Path.home() / '.local/state/t2s-displayport'
    logdir.mkdir(parents=True, exist_ok=True)
    logfile = open(logdir / 'dock.log', 'a', buffering=1)
    os.dup2(logfile.fileno(), 1)
    os.dup2(logfile.fileno(), 2)
    WATCH_PID.write_text(str(os.getpid()) + '\n')
    dock = Dock()
    loop = GLib.MainLoop()
    def stop(signum, frame):
        loop.quit()
    signal.signal(signal.SIGINT, stop)
    signal.signal(signal.SIGTERM, stop)
    try:
        dock.tick()
        GLib.timeout_add_seconds(1, dock.tick)
        loop.run()
    finally:
        dock.stop_session()
        WATCH_PID.unlink(missing_ok=True)


if __name__ == '__main__':
    main()
