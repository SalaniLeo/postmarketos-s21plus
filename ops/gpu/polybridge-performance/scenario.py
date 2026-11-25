#!/usr/bin/env python3
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import time

base = Path('/home/user/steam-exp/perf-bench')
helper = str(base / 'x11-control.py')
deadline = time.monotonic() + 90
pid = None
while time.monotonic() < deadline:
    for p in Path('/proc').iterdir():
        if not p.name.isdigit():
            continue
        try:
            if (p / 'comm').read_text().startswith('Poly Bridge 2'):
                if (p / 'stat').read_text().split(') ', 1)[1][0] != 'Z':
                    pid = int(p.name)
        except OSError:
            pass
    if pid:
        break
    time.sleep(0.5)
if not pid:
    raise RuntimeError('Game did not start')
os.kill(pid, signal.SIGCONT)
try:
    while time.monotonic() < deadline:
        result = subprocess.run(['python3', helper, 'list'], capture_output=True, text=True)
        if result.returncode:
            # X11 windows can disappear while XQueryTree is being walked during
            # Steam startup. Retry the read within the existing bounded wait.
            time.sleep(0.25)
            continue
        windows = [json.loads(l) for l in result.stdout.splitlines()]
        parent = next((i for i, w in enumerate(windows) if w['title'] == 'Poly Bridge 2'
                       and w['width'] >= 1000 and w['height'] >= 600), None)
        player_log = Path('/home/user/steam-exp/debian/home/user/.local/share/Steam/steamapps/compatdata/1062160/pfx/drive_c/users/steamuser/AppData/LocalLow/Dry Cactus/Poly Bridge 2/Player.log')
        ready = '>>> GAME VERSION:' in player_log.read_text(errors='replace')
        if parent is not None and ready:
            window = windows[parent]['window']
            for candidate in windows[parent + 1:]:
                if candidate['level'] <= windows[parent]['level']:
                    break
                if candidate['width'] >= 1000 and candidate['height'] >= 600:
                    window = candidate['window']
                    break
            break
        time.sleep(0.5)
    else:
        raise RuntimeError('Game window did not appear')
    time.sleep(3)
    subprocess.run(['python3', helper, 'focus', str(window)], check=True)
    for x, y, delay in [(1120, 40, 3), (450, 125, 1.2), (450, 125, 1.2),
                        (875, 595, 6), (640, 425, 1)]:
        subprocess.run(['python3', helper, 'click', str(x), str(y)], check=True)
        time.sleep(delay)
finally:
    os.kill(pid, signal.SIGSTOP)
capture = subprocess.run(['python3', helper, 'shot', str(window), str(base / (sys.argv[1] + '-scene.png'))],
                         capture_output=True, text=True, check=True)
image = json.loads(capture.stdout)
# Stable pixels from the verified level-ready.png baseline: grid, road node,
# and area below the bridge. These reject the menu and the introductory modal.
expected = [[141, 134, 168], [245, 233, 0], [137, 131, 164]]
if len(image['check_pixels']) != 3 or any(abs(a - b) > 8
        for actual, target in zip(image['check_pixels'], expected)
        for a, b in zip(actual, target)):
    raise RuntimeError('Benchmark scene differs from verified baseline: ' + capture.stdout)
print(capture.stdout.strip())
(base / 'verified-scene.json').write_text(json.dumps({'pid': pid, 'window': window,
                                                     'check_pixels': image['check_pixels']}))
print(json.dumps({'pid': pid, 'window': window, 'scenario': '1-01 Ten Meter Simple Bridge, build mode'}))
