#!/usr/bin/env python3
"""Short controlled swap measurement on the isolated lab display only."""
import json
import math
import os
from pathlib import Path
import re
import signal
import subprocess
import sys
import time

BASE = Path('/home/user/steam-exp/max-fps-lab')
BENCH = BASE.parent / 'perf-bench'
GLX = BASE.parent / 'debian/usr/lib/aarch64-linux-gnu/libGLX.so.0.0.0'


def lab_environment():
    return dict(e.split('=', 1) for e in json.loads((BASE / 'state.json').read_text())['extra_env'])


def game():
    matches = []
    target = lab_environment()
    for p in Path('/proc').iterdir():
        if not p.name.isdigit():
            continue
        try:
            if not (p / 'comm').read_text().startswith('Poly Bridge 2'):
                continue
            if (p / 'stat').read_text().split(') ', 1)[1][0] == 'Z':
                continue
            env = dict(e.split('=', 1) for e in
                       (p / 'environ').read_bytes().decode().split('\0') if '=' in e)
            if env.get('DISPLAY') == target['DISPLAY'] and env.get('XAUTHORITY') == target['XAUTHORITY']:
                matches.append(int(p.name))
        except (FileNotFoundError, PermissionError):
            pass
    if len(matches) > 1:
        raise RuntimeError('More than one lab game')
    return matches[0] if matches else None


def state():
    result = {'time': time.monotonic(), 'panel':
              Path('/sys/class/drm/card0-DSI-1/dpms').read_text().strip()}
    for p in Path('/sys/class/thermal').glob('thermal_zone*'):
        result[(p / 'type').read_text().strip()] = int((p / 'temp').read_text()) / 1000
    for key, path in {
        'gpu_hz': '/sys/class/devfreq/18500000.mali/cur_freq',
        'mif_khz': '/sys/class/devfreq/17000010.devfreq_mif/cur_freq',
        'mid_khz': '/sys/devices/system/cpu/cpufreq/policy4/scaling_cur_freq',
    }.items():
        result[key] = int(Path(path).read_text())
    return result


def hot(sample):
    return sample['G3D'] >= 73 or max(sample['BIG'], sample['MID']) >= 80 or sample['battery'] >= 42


def ticks(pid):
    stat = (Path('/proc') / str(pid) / 'stat').read_text().split(') ', 1)[1].split()
    return int(stat[11]) + int(stat[12])


def percentile(values, fraction):
    if not values:
        return None
    a = sorted(values)
    pos = (len(a) - 1) * fraction
    lo = math.floor(pos)
    hi = math.ceil(pos)
    return a[lo] + (a[hi] - a[lo]) * (pos - lo)


def guard():
    deadline = time.monotonic() + 1200
    while True:
        sample = state()
        reason = 'temperature' if hot(sample) else 'deadline' if sample['time'] >= deadline else None
        if reason:
            pid = game()
            if pid:
                os.kill(pid, signal.SIGSTOP)
            (BASE / 'guard-abort.json').write_text(json.dumps({'reason': reason, 'pid': pid, 'sample': sample}))
            return
        time.sleep(.5)


def measure(label):
    assert re.fullmatch(r'[a-zA-Z0-9_-]+', label)
    assert not (BASE / 'guard-abort.json').exists()
    pid = game()
    assert pid, 'No isolated game'
    verified = json.loads((BENCH / 'verified-scene.json').read_text())
    assert verified['pid'] == pid
    image = subprocess.run(['python3', str(BENCH / 'x11-control.py'), 'shot',
                            str(verified['window']), str(BASE / (label + '-preflight.png'))],
                           check=True, text=True, capture_output=True)
    pixels = json.loads(image.stdout)['check_pixels']
    expected = [[141, 134, 168], [245, 233, 0], [137, 131, 164]]
    assert len(pixels) == 3 and all(abs(a-b) <= 8 for v, w in zip(pixels, expected) for a, b in zip(v, w)), pixels
    begin = 't2s_ceiling_' + str(os.getpid())
    end = begin + '_end'
    result = {'label': label, 'pid': pid, 'preflight_pixels': pixels, 'samples': []}
    probe_events = []
    recorder = None
    try:
        subprocess.run(['sudo', '-n', 'perf', 'probe', '-x', str(GLX), '-a', begin + '=glXSwapBuffers',
                        '-a', end + '=glXSwapBuffers%return'], check=True, capture_output=True)
        definitions = subprocess.check_output(['sudo', '-n', 'cat', '/sys/kernel/tracing/uprobe_events'], text=True)
        for line in definitions.splitlines():
            event = line.split()[0].split(':', 1)[1]
            if event.split('/')[1] in (begin, end, end + '__return'):
                probe_events.append(event.replace('/', ':'))
        assert len(probe_events) == 2, probe_events
        assert not hot(state())
        os.kill(pid, signal.SIGCONT)
        time.sleep(1)
        result['start_ticks'] = ticks(pid)
        result['start'] = time.monotonic()
        command = ['sudo', '-n', 'perf', 'record', '-q', '--no-buildid-mmap', '--no-buildid', '-a']
        for event in probe_events:
            command += ['-e', event]
        command += ['-o', str(BASE / (label + '.perf')), '--', 'sleep', '6']
        with (BASE / (label + '-perf.log')).open('w') as log:
            recorder = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT)
            while recorder.poll() is None:
                sample = state()
                result['samples'].append(sample)
                assert not hot(sample), 'Temperature guard'
                assert not (BASE / 'guard-abort.json').exists(), 'Lab guard stopped the game'
                assert time.monotonic() - result['start'] < 15, 'Profiler deadline'
                time.sleep(.25)
        assert recorder.returncode == 0
        result['elapsed_s'] = time.monotonic() - result['start']
        result['cpu_pct_one_core'] = 100 * (ticks(pid)-result['start_ticks']) / os.sysconf('SC_CLK_TCK') / result['elapsed_s']
    finally:
        if game() == pid:
            os.kill(pid, signal.SIGSTOP)
        if recorder is not None and recorder.poll() is None:
            recorder.send_signal(signal.SIGINT)
            recorder.wait(timeout=8)
        for event in probe_events:
            subprocess.run(['sudo', '-n', 'perf', 'probe', '-d', event], check=True, capture_output=True)
        (BASE / (label + '.json')).write_text(json.dumps(result, indent=2))
    with (BASE / (label + '.trace')).open('w') as out:
        subprocess.run(['sudo', '-n', 'perf', 'script', '--ns', '-i', str(BASE / (label + '.perf')),
                        '-F', 'comm,pid,tid,cpu,time,event,trace'], check=True, stdout=out)
    starts, swaps, pending = [], [], {}
    for line in (BASE / (label + '.trace')).read_text().splitlines():
        m = re.search(r'\s(\d+)/\s*(\d+)\s+\[\d+\]\s+(\d+\.\d+):\s+(\S+):', line)
        if not m or int(m[1]) != pid:
            continue
        t, event, tid = float(m[3]), m[4], m[2]
        if event.endswith(':' + begin):
            starts.append(t)
            pending[tid] = t
        elif tid in pending:
            swaps.append(1000 * (t-pending.pop(tid)))
    intervals = [1000 * (b-a) for a, b in zip(starts, starts[1:])]
    assert len(intervals) >= 20, 'Too few paired submissions'
    result.update(submissions=len(starts), submissions_per_s=(len(starts)-1)/(starts[-1]-starts[0]),
                  frame_median_ms=percentile(intervals, .5), frame_p95_ms=percentile(intervals, .95),
                  swap_median_ms=percentile(swaps, .5), swap_p95_ms=percentile(swaps, .95),
                  swap_pairs=len(swaps), probe_cleanup=True)
    (BASE / (label + '.json')).write_text(json.dumps(result, indent=2))
    print(json.dumps({k: v for k, v in result.items() if k != 'samples'}, indent=2))


if __name__ == '__main__':
    if sys.argv[1] == 'guard':
        guard()
    elif sys.argv[1] == 'measure':
        measure(sys.argv[2])
    else:
        raise SystemExit('Unknown command')
