#!/usr/bin/env python3
"""Phone-side private Mutter test session; never replaces the phone desktop."""
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import time

BASE = Path('/home/user/steam-exp/d3d11-lab/headless')
RUNTIME = Path('/run/user/10000/t2s-d3d11')


def child():
    keys = ['DISPLAY', 'XAUTHORITY', 'WAYLAND_DISPLAY', 'XDG_RUNTIME_DIR', 'DBUS_SESSION_BUS_ADDRESS']
    env = {key: os.environ[key] for key in keys}
    if env['DISPLAY'] == ':0' or Path(env['XDG_RUNTIME_DIR']) != RUNTIME:
        raise RuntimeError('refusing the physical display')
    if Path(env['XAUTHORITY']).parent != RUNTIME:
        raise RuntimeError('Xauthority is outside the private session')
    (BASE / 'extra-env.json').write_text(json.dumps([k + '=' + v for k, v in env.items()]))
    (BASE / 'session.json').write_text(json.dumps({'helper_pid': os.getpid(),
                                                 'mutter_pid': os.getppid(), 'environment': env}, indent=2))
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    while True:
        signal.pause()


def start():
    BASE.mkdir(parents=True, exist_ok=True)
    if (BASE / 'session.json').exists():
        raise RuntimeError('session state already exists; inspect before starting another')
    RUNTIME.mkdir(mode=0o700, exist_ok=True)
    if RUNTIME.stat().st_uid != os.getuid() or RUNTIME.stat().st_mode & 0o077:
        raise RuntimeError('private runtime directory has unexpected ownership/mode')
    env = os.environ.copy()
    for key in ['DISPLAY', 'XAUTHORITY', 'WAYLAND_DISPLAY', 'DBUS_SESSION_BUS_ADDRESS',
                'VK_DRIVER_FILES', 'VK_ICD_FILENAMES', 'LD_PRELOAD', 'LIBGL_ALWAYS_SOFTWARE', 'GALLIUM_DRIVER']:
        env.pop(key, None)
    env.update(XDG_RUNTIME_DIR=str(RUNTIME), GSK_RENDERER='gl')
    command = ['dbus-run-session', '--', 'mutter', '--headless', '--wayland',
               '--wayland-display=wayland-d3d11', '--virtual-monitor=1280x720@60',
               '--', sys.executable, str(Path(__file__).resolve()), 'child']
    with (BASE / 'mutter.log').open('w') as log:
        proc = subprocess.Popen(command, env=env, stdin=subprocess.DEVNULL,
                                stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
    (BASE / 'launcher.json').write_text(json.dumps({'pid': proc.pid, 'command': command}))
    for _ in range(60):
        if (BASE / 'session.json').exists():
            print((BASE / 'session.json').read_text())
            return
        if proc.poll() is not None:
            raise RuntimeError('private Mutter exited: ' + (BASE / 'mutter.log').read_text()[-2000:])
        time.sleep(.25)
    raise RuntimeError('private session did not publish its environment; inspect launcher.json and mutter.log')


def stop():
    state = json.loads((BASE / 'session.json').read_text())
    pid = state['mutter_pid']
    p = Path('/proc') / str(pid)
    if p.exists():
        cmd = (p / 'cmdline').read_bytes().decode(errors='replace')
        env = (p / 'environ').read_bytes().decode(errors='replace').split('\0')
        if '--headless' not in cmd or 'wayland-d3d11' not in cmd or 'XDG_RUNTIME_DIR=' + str(RUNTIME) not in env:
            raise RuntimeError('refusing to stop an unverified compositor')
        os.kill(pid, signal.SIGTERM)
        for _ in range(60):
            if not p.exists():
                break
            time.sleep(.25)
        if p.exists():
            raise RuntimeError('private compositor did not exit; no SIGKILL used')
    helper = Path('/proc') / str(state['helper_pid'])
    if helper.exists() and str(Path(__file__).resolve()) in (helper / 'cmdline').read_bytes().decode(errors='replace'):
        os.kill(state['helper_pid'], signal.SIGTERM)
    (BASE / 'session.json').rename(BASE / ('session-stopped-' + str(time.time_ns()) + '.json'))
    print(json.dumps({'stopped': True}))


if __name__ == '__main__':
    {'start': start, 'stop': stop, 'child': child}[sys.argv[1]]()
