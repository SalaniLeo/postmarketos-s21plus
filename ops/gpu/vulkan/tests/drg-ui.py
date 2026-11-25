#!/usr/bin/env python3
"""Drive only the known private DRG welcome menu and inspect the world afterward."""
import argparse
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import time

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--trial', required=True, type=Path)
parser.add_argument('--world-seconds', type=int, default=100)
parser.add_argument('--timeout', type=int, default=260)
parser.add_argument('--capture-dir', type=Path)
parser.add_argument('--input-check', action='store_true')
args = parser.parse_args()
helper = '/home/user/steam-exp/d3d11-lab/x11-control.py'
env = os.environ.copy()
env['T2S_X11_ENV_FILE'] = '/home/user/steam-exp/d3d11-lab/headless/extra-env.json'
private = dict(s.split('=', 1) for s in json.loads(Path(env['T2S_X11_ENV_FILE']).read_text()))
if private['DISPLAY'] == ':0':
    raise RuntimeError('physical display is forbidden')
env.update(private)
events = []


def control(*argv):
    return subprocess.check_output(['python3', helper, *map(str, argv)], env=env, text=True)


def event(kind, **data):
    events.append({'seconds': time.monotonic() - start, 'event': kind, **data})
    (args.trial / 'private-ui.json').write_text(json.dumps(events, indent=2))


def identity(pid):
    p = Path('/proc') / str(pid)
    e = set((p / 'environ').read_bytes().split(b'\0'))
    if not (p / 'comm').read_text().startswith('FSD') or not all(v in e for v in [b'SteamAppId=548430', b'DISPLAY=:2']):
        raise RuntimeError('unverified private game process')
    expected = ('DXVK_CONFIG_FILE=' + str(args.trial).removeprefix('/home/user/steam-exp/debian') + '/dxvk.conf').encode()
    if expected not in e:
        raise RuntimeError('wrong trial process')
    return (p / 'stat').read_text().split(') ', 1)[1].split()[19]


start = time.monotonic()
entered = None
last_return = 0
captured = set()
flashed = False
capture_started = False
input_checked = False
points = [(620, 332), (620, 340), (600, 335)]
points += [(x, y) for y in range(110, 300, 30) for x in range(220, 630, 40)]
event('started')
while time.monotonic() - start < args.timeout:
    rows = [json.loads(s) for s in control('list').splitlines()]
    parents = [r for r in rows if r['level'] == 1 and r['title'].strip() == 'Deep Rock Galactic']
    children = [r for r in rows if r['level'] == 2 and (r['width'], r['height']) == (640, 360)]
    if len(parents) != 1 or len(children) != 1:
        if entered is not None:
            event('window_exited')
            break
        time.sleep(2)
        continue
    parent, child = parents[0], children[0]
    props = subprocess.check_output(['xprop', '-id', str(parent['window']), '_NET_WM_PID'], env=env, text=True)
    pid = int(re.search(r'= (\d+)', props)[1])
    token = identity(pid)
    colors = json.loads(control('pixels', child['window'], *[str(x) + ',' + str(y) for x, y in points]))['pixels']
    welcome = all(r > 230 and 120 < g < 190 and b < 20 for r, g, b in colors[:3])
    fraction = sum(max(p) > 8 for p in colors[3:]) / len(colors[3:])
    now = time.monotonic()
    if entered is None:
        if welcome:
            control('shot', child['window'], args.trial / 'private-welcome.png')
            control('click', parent['x'] + child['x'] + 570, parent['y'] + child['y'] + 337)
            entered = now
            event('continue_clicked', pid=pid, window=child['window'])
        elif fraction > 0.15 and now - last_return > 5:
            control('focus', parent['window'])
            control('key', 'Return')
            last_return = now
            event('return_pressed')
    else:
        elapsed = now - entered
        if elapsed > 65 and args.input_check and not input_checked:
            if fraction > 0.15:
                control('focus', parent['window'])
                control('shot', child['window'], args.trial / 'private-input-before.png')
                control('hold', 'w', 1000)
                control('key', 'space')
                time.sleep(1)
                control('shot', child['window'], args.trial / 'private-input-after.png')
                after = json.loads(control('pixels', child['window'], *[str(x) + ',' + str(y) for x, y in points]))['pixels']
                event('input_check', changed_samples=sum(a != b for a, b in zip(colors[3:], after[3:])),
                      samples=len(colors[3:]))
            else:
                event('input_check_skipped_dark')
            input_checked = True
        if elapsed > 60 and args.capture_dir and not capture_started:
            if args.capture_dir.parent != args.trial or not args.capture_dir.is_dir():
                raise RuntimeError('capture must target this private trial directory')
            (args.capture_dir / 'trigger').touch(exist_ok=False)
            capture_started = True
            event('render_target_capture_started')
        for threshold in [3, 12, 25, 60, 90]:
            if elapsed >= threshold and threshold not in captured:
                control('shot', child['window'], args.trial / ('private-world-' + str(threshold) + '.png'))
                captured.add(threshold)
                event('world_sample', after_continue=elapsed, nonblack_fraction=fraction)
        if elapsed > 70 and not flashed:
            control('key', 'f')
            flashed = True
            event('flashlight_toggled')
        if elapsed > args.world_seconds:
            if identity(pid) != token:
                raise RuntimeError('process identity changed')
            os.kill(pid, signal.SIGTERM)
            event('test_client_stopped', pid=pid)
            break
    time.sleep(2)
