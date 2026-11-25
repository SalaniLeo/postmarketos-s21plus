#!/usr/bin/env python3
import json
import os
import re
from pathlib import Path
import signal
import subprocess
import sys
import time

BASE = Path('/home/user/steam-exp/perf-bench')
label = sys.argv[1]
seconds = float(sys.argv[2]) if len(sys.argv) > 2 else 15
scene = sys.argv[3] if len(sys.argv) > 3 else 'build'
if scene not in ('build', 'physics'):
    raise RuntimeError('Scene must be build or physics')
if not label.replace('-', '').replace('_', '').isalnum():
    raise RuntimeError('Invalid result label')
games = []
for p in Path('/proc').iterdir():
    if not p.name.isdigit():
        continue
    try:
        if (p / 'comm').read_text().startswith('Poly Bridge 2'):
            if (p / 'stat').read_text().split(') ', 1)[1][0] != 'Z':
                games.append(int(p.name))
    except OSError:
        pass
if len(games) != 1:
    raise RuntimeError(f'Expected one running game, found {games}')
pid = games[0]
verified = json.loads((BASE / 'verified-scene.json').read_text())
if verified['pid'] != pid:
    raise RuntimeError('Current game has not passed scene verification')
capture = subprocess.run(['python3', str(BASE / 'x11-control.py'), 'shot',
                         str(verified['window']), str(BASE / (label + '-preflight.png'))],
                         check=True, capture_output=True, text=True)
pixels = json.loads(capture.stdout)['check_pixels']
expected = [[141, 134, 168], [245, 233, 0], [137, 131, 164]]
if scene == 'build' and (len(pixels) != 3 or any(abs(a - b) > 8
        for actual, target in zip(pixels, expected) for a, b in zip(actual, target))):
    raise RuntimeError('Build scene preflight failed; no measurement started: ' + capture.stdout)
if scene == 'physics' and (len(pixels) != 3 or any(abs(a - b) > 8
        for a, b in zip(pixels[0], [97, 90, 80]))):
    raise RuntimeError('Physics scene preflight failed; no measurement started: ' + capture.stdout)
proc = Path('/proc') / str(pid)
ticks = os.sysconf('SC_CLK_TCK')


def threads():
    result = {}
    for p in (proc / 'task').iterdir():
        try:
            stat = (p / 'stat').read_text().split(') ', 1)[1].split()
            result[p.name] = {'name': (p / 'comm').read_text().strip(),
                              'ticks': int(stat[11]) + int(stat[12]),
                              'cpu': int(stat[36]),
                              'affinity': sorted(os.sched_getaffinity(int(p.name)))}
        except OSError:
            pass
    return result


def runtime_processes():
    result = {}
    for p in Path('/proc').iterdir():
        if not p.name.isdigit():
            continue
        try:
            if p.stat().st_uid != os.getuid() or os.readlink(p / 'root') != '/home/user/steam-exp/debian':
                continue
            stat = (p / 'stat').read_text().split(') ', 1)[1].split()
            result[p.name] = {'name': (p / 'comm').read_text().strip(),
                              'ticks': int(stat[11]) + int(stat[12])}
        except OSError:
            pass
    return result


def state():
    result = {'time': time.monotonic(), 'panel': Path('/sys/class/drm/card0-DSI-1/dpms').read_text().strip()}
    for zone in Path('/sys/class/thermal').glob('thermal_zone*'):
        try:
            result[(zone / 'type').read_text().strip()] = int((zone / 'temp').read_text()) / 1000
        except OSError:
            pass
    for name, path in [('gpu_hz', '/sys/class/devfreq/18500000.mali/cur_freq'),
                       ('mif_khz', '/sys/class/devfreq/17000010.devfreq_mif/cur_freq'),
                       ('mid_khz', '/sys/devices/system/cpu/cpufreq/policy4/scaling_cur_freq'),
                       ('big_khz', '/sys/devices/system/cpu/cpufreq/policy7/scaling_cur_freq')]:
        result[name] = int(Path(path).read_text())
    for line in Path('/proc/meminfo').read_text().splitlines():
        key, value = line.split(':', 1)
        if key in ('MemAvailable', 'SwapFree'):
            result[key + '_kB'] = int(value.split()[0])
    result['threads'] = threads()
    return result


result = {'label': label, 'pid': pid, 'seconds_requested': seconds,
          'scene': scene, 'preflight_pixels': pixels,
          'affinity': sorted(os.sched_getaffinity(pid)), 'samples': []}
profile = Path('/home/user/steam-exp/debian/home/user/.local/share/Steam/steamapps/compatdata/1062160/pfx/drive_c/users/steamuser/AppData/LocalLow/Dry Cactus/Poly Bridge 2/Profiles/DefaultProfile').read_text()
result['game_settings'] = {key: json.loads(re.search(r'"' + key + r'"\s*:\s*([^,\n]+)', profile).group(1))
                          for key in ('m_Replays', 'm_ShadowResolution', 'm_AntiAliasingQuality')}
result['mapped_graphics'] = sorted({line.split(None, 5)[5].strip()
    for line in (proc / 'maps').read_text().splitlines()
    if any(name in line for name in ('libgallium-', 'libGLX_mesa', 'libEGL_mesa', 'libMangoHud'))})
env = dict(e.split('=', 1) for e in (proc / 'environ').read_bytes().decode(errors='replace').split('\0') if '=' in e)
result['environment'] = {k: v for k, v in env.items() if k.startswith(('MESA_', 'GALLIUM_', 'FEX_', 'PROTON_', 'WINEDEBUG', 'MANGOHUD', 'LD_PRELOAD', 'LD_LIBRARY_PATH'))}
perf_path = BASE / (label + '.perf')
command = ['sudo', '-n', 'perf', 'record', '-q', '--no-buildid-mmap', '--no-buildid', '-a',
           '-e', 'probe_libGL:t2s_pb2_swap', '-e', 'probe_libGLX:t2s_pb2_glx',
           '-e', 'probe_libEGL:t2s_pb2_egl', '-e', 'dma_fence:dma_fence_init',
           '-e', 'dma_fence:dma_fence_signaled', '-o', str(perf_path), '--', 'sleep', str(seconds)]
perf = None
try:
    os.kill(pid, signal.SIGCONT)
    time.sleep(2)
    start = time.monotonic()
    runtime_before = runtime_processes()
    with (BASE / (label + '.perf.log')).open('w') as log:
        perf = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT)
        while perf.poll() is None:
            sample = state()
            result['samples'].append(sample)
            if sample['panel'] != 'Off':
                raise RuntimeError('Physical phone panel woke')
            if sample['G3D'] >= 73 or sample['BIG'] >= 78 or sample['MID'] >= 78:
                raise RuntimeError('Benchmark temperature guard reached')
            if time.monotonic() - start > seconds + 12:
                raise RuntimeError('Profiler runtime exceeded bound')
            time.sleep(0.5)
        if perf.returncode:
            raise RuntimeError('Profiler failed: ' + (BASE / (label + '.perf.log')).read_text())
    result['elapsed_s'] = time.monotonic() - start
finally:
    os.kill(pid, signal.SIGSTOP)
    if perf is not None and perf.poll() is None:
        perf.send_signal(signal.SIGINT)
        perf.wait(timeout=8)
    (BASE / (label + '.json')).write_text(json.dumps(result))

runtime_after = runtime_processes()
runtime_dt = time.monotonic() - start
result['runtime_process_cpu_pct'] = [{
    'pid': int(p), 'name': end['name'],
    'cpu_pct': round(100 * (end['ticks'] - runtime_before[p]['ticks']) / ticks / runtime_dt, 2)
} for p, end in runtime_after.items() if p in runtime_before]
result['game_plus_wineserver_cpu_pct'] = round(sum(p['cpu_pct'] for p in result['runtime_process_cpu_pct']
    if p['pid'] == pid or p['name'] == 'wineserver'), 2)
result['steam_chroot_cpu_pct'] = round(sum(p['cpu_pct'] for p in result['runtime_process_cpu_pct']), 2)

with (BASE / (label + '.trace')).open('w') as out, (BASE / (label + '.script.log')).open('w') as err:
    subprocess.run(['sudo', '-n', 'perf', 'script', '--ns', '-i', str(perf_path),
                    '-F', 'comm,pid,tid,cpu,time,event,trace'], stdout=out, stderr=err, check=True)
first, last = result['samples'][0], result['samples'][-1]
dt = last['time'] - first['time']
cpu = []
for tid, end in last['threads'].items():
    if tid in first['threads']:
        cpu.append({'tid': int(tid), 'name': end['name'],
                    'cpu_pct': round(100 * (end['ticks'] - first['threads'][tid]['ticks']) / ticks / dt, 2)})
result['top_threads'] = sorted(cpu, key=lambda t: t['cpu_pct'], reverse=True)[:12]
result['total_game_cpu_pct'] = round(sum(t['cpu_pct'] for t in cpu), 2)
result['max_gpu_C'] = max(s['G3D'] for s in result['samples'])
result['max_big_C'] = max(s['BIG'] for s in result['samples'])
(BASE / (label + '.json')).write_text(json.dumps(result))
print(json.dumps({k: v for k, v in result.items() if k not in ('samples', 'environment')}))
