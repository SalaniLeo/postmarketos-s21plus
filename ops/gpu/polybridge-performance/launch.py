#!/usr/bin/env python3
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import time

base = Path('/home/user/steam-exp/perf-bench')
label = sys.argv[1]
marker = base / 'verified-scene.json'
if marker.exists():
    marker.rename(base / (label + '-previous-scene.json'))
game_args = []
options = []
for arg in sys.argv[2:]:
    if not game_args and arg == '--':
        game_args.append('--')
    elif game_args:
        game_args.append(arg)
    else:
        options.append(arg)
if game_args:
    game_args = game_args[1:]

for p in Path('/proc').iterdir():
    if not p.name.isdigit():
        continue
    try:
        if (p / 'comm').read_text().startswith('Poly Bridge 2'):
            if (p / 'stat').read_text().split(') ', 1)[1][0] != 'Z':
                os.kill(int(p.name), signal.SIGCONT)
                os.kill(int(p.name), signal.SIGTERM)
                deadline = time.monotonic() + 30
                while p.exists() and (p / 'stat').read_text().split(') ', 1)[1][0] != 'Z':
                    if time.monotonic() >= deadline:
                        raise RuntimeError('Previous game did not exit; no SIGKILL used')
                    time.sleep(0.25)
    except FileNotFoundError:
        pass

for name in ('Left AMP Mute', 'Right AMP Mute'):
    subprocess.run(['amixer', '-c', '0', 'cset', 'name=' + name, 'Muted'], capture_output=True, check=True)

steam = '/home/user/.local/share/Steam'
extra = json.loads((base / 'extra-env.json').read_text())
server_env = os.environ.copy()
server_env['EXTRA_ENV'] = ' '.join(extra + ['WINEPREFIX=' + steam + '/steamapps/compatdata/1062160/pfx'])
server = steam + '/steamapps/common/Proton 11.0 (ARM64)/files/bin-arm64/wineserver'
for arg in ('-k', '-w'):
    stopped = subprocess.run(['/home/user/steam-exp/enter.sh', server, arg], env=server_env,
                             capture_output=True, timeout=20)
    # wineserver -k returns 1 without diagnostics when no server exists.
    # The following -w must still succeed, confirming the prefix is idle.
    absent = arg == '-k' and stopped.returncode == 1 and not stopped.stdout and not stopped.stderr
    if stopped.returncode and not absent:
        raise RuntimeError('Prefix server shutdown failed: ' + repr(stopped.stderr))
extra += ['PROTON_USE_WINED3D=1', 'WINEDEBUG=-all', 'MESA_GL_VERSION_OVERRIDE=3.3',
          'MESA_GLSL_VERSION_OVERRIDE=330', 'SteamAppId=1062160', 'SteamGameId=1062160',
          'STEAM_COMPAT_DATA_PATH=' + steam + '/steamapps/compatdata/1062160',
          'STEAM_COMPAT_CLIENT_INSTALL_PATH=' + steam,
          'LD_LIBRARY_PATH=' + steam + '/steamrtarm64', 'T2S_OVERLAY=0', 'GALLIUM_HUD=fps,cpu']
extra.extend(options)
env = os.environ.copy()
env['EXTRA_ENV'] = ' '.join(extra)
proton = steam + '/steamapps/common/Proton 11.0 (ARM64)/proton'
game = steam + '/steamapps/common/Poly Bridge 2/Poly Bridge 2.exe'
cmd = ['/home/user/steam-exp/enter.sh', 'taskset', '-c', '0-6', 'python3', proton, 'run', game,
       '-screen-width', '1280', '-screen-height', '720', '-screen-fullscreen', '0', '-noaudio'] + game_args
with (base / (label + '-launch.log')).open('w') as log:
    child = subprocess.Popen(cmd, env=env, stdin=subprocess.DEVNULL, stdout=log,
                             stderr=subprocess.STDOUT, start_new_session=True)
(base / 'game-launcher.pid').write_text(str(child.pid))
print(json.dumps({'label': label, 'launcher_pid': child.pid, 'command': cmd, 'options': options}))
