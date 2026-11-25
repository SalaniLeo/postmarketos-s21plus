#!/usr/bin/env python3
"""Stop benchmark clients on limits, but keep the panel off until explicitly stopped."""
import argparse
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import time

PANEL = Path('/sys/class/drm/card0-DSI-1')
CHROOT = '/home/user/steam-exp/debian'


def power_off():
    # Rediscover after a session/bus restart rather than retaining a stale address.
    os.environ.pop('DBUS_SESSION_BUS_ADDRESS', None)
    if '/usr/local/lib/t2s-displayport' not in sys.path:
        sys.path.insert(0, '/usr/local/lib/t2s-displayport')
    from session_environment import ensure_graphical_bus
    ensure_graphical_bus()
    os.environ['XDG_RUNTIME_DIR'] = '/run/user/10000'
    subprocess.run(['gdbus', 'call', '--session', '--dest', 'org.gnome.Mutter.DisplayConfig',
                    '--object-path', '/org/gnome/Mutter/DisplayConfig', '--method',
                    'org.freedesktop.DBus.Properties.Set', 'org.gnome.Mutter.DisplayConfig',
                    'PowerSaveMode', '<3>'], check=True, capture_output=True, timeout=5)


def stop_clients():
    signaled = []
    for proc in Path('/proc').iterdir():
        if not proc.name.isdigit():
            continue
        try:
            if proc.stat().st_uid != os.getuid() or os.readlink(proc / 'root') != CHROOT:
                continue
            state = (proc / 'stat').read_text().split(') ', 1)[1][0]
            if state == 'Z':
                continue
            os.kill(int(proc.name), signal.SIGTERM)
            if state in ('T', 't'):
                os.kill(int(proc.name), signal.SIGCONT)
            signaled.append(int(proc.name))
        except OSError:
            pass
    return signaled


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--max-runtime', type=float, default=14400)
    args = parser.parse_args()
    if args.max_runtime <= 0 or os.getuid() != 10000:
        parser.error('Run as the phone user (UID 10000), with a positive runtime limit')
    stopping = False

    def terminate(signum, frame):
        nonlocal stopping
        stopping = True

    signal.signal(signal.SIGTERM, terminate)
    signal.signal(signal.SIGINT, terminate)
    start = time.monotonic()
    stop_reason = None
    try:
        while not stopping:
            state = {'elapsed_s': round(time.monotonic() - start, 2),
                     'dpms': (PANEL / 'dpms').read_text().strip(),
                     'enabled': (PANEL / 'enabled').read_text().strip()}
            for zone in Path('/sys/class/thermal').glob('thermal_zone*'):
                try:
                    state[(zone / 'type').read_text().strip()] = int((zone / 'temp').read_text()) / 1000
                except OSError:
                    pass
            reason = None
            if state.get('G3D', 100) >= 75:
                reason = 'GPU temperature limit'
            elif max(state.get('BIG', 100), state.get('MID', 100)) >= 80:
                reason = 'CPU temperature limit'
            elif state.get('battery', 100) >= 42:
                reason = 'battery temperature limit'
            elif state['elapsed_s'] >= args.max_runtime:
                reason = 'runtime limit'
            if state['dpms'] != 'Off' or state['enabled'] != 'disabled':
                try:
                    power_off()
                except Exception as error:
                    reason = 'panel blanking failed'
                    print(json.dumps({'blanking_error': str(error)}), flush=True)
            if stop_reason and reason is None:
                reason = stop_reason
            if reason:
                signaled = stop_clients()
                if reason != stop_reason or signaled:
                    print(json.dumps({'stop': reason, 'elapsed_s': state['elapsed_s'],
                                      'signaled': signaled}), flush=True)
                stop_reason = reason
                # Do not exit on a work limit: blanking must survive a paused turn.
            print(json.dumps(state), flush=True)
            time.sleep(0.25)
    finally:
        power_off()


if __name__ == '__main__':
    main()
