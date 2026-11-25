#!/usr/bin/env python3
"""Bounded observational trace of an already running game; never controls the game."""
import argparse
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import time

TRACE = Path('/sys/kernel/tracing')
GLX = Path('/home/user/steam-exp/debian/usr/lib/aarch64-linux-gnu/libGLX.so.0.0.0')
PROFILE = Path('/home/user/steam-exp/debian/home/user/.local/share/Steam/steamapps/compatdata/1062160/pfx/drive_c/users/steamuser/AppData/LocalLow/Dry Cactus/Poly Bridge 2/Profiles/DefaultProfile')
PLAYER_LOG = PROFILE.parent.parent / 'Player.log'


def write(path, value):
    path.write_text(str(value))


def process_snapshot():
    result = {}
    for p in Path('/proc').iterdir():
        if not p.name.isdigit():
            continue
        try:
            fields = (p / 'stat').read_text().split(') ', 1)[1].split()
            if fields[0] == 'Z':
                continue
            result[p.name] = {'name': (p / 'comm').read_text().strip(),
                              'ticks': int(fields[11]) + int(fields[12]),
                              'observed_monotonic': time.monotonic(),
                              'starttime': int(fields[19]), 'threads': {}}
            for t in (p / 'task').iterdir():
                try:
                    stat = (t / 'stat').read_text().split(') ', 1)[1].split()
                    result[p.name]['threads'][t.name] = {
                        'name': (t / 'comm').read_text().strip(),
                        'ticks': int(stat[11]) + int(stat[12]),
                        'schedstat': [int(x) for x in (t / 'schedstat').read_text().split()],
                        'cpu': int(stat[36]), 'affinity': sorted(os.sched_getaffinity(int(t.name)))}
                except OSError:
                    pass
        except OSError:
            pass
    return result


def settings():
    text = PROFILE.read_text()
    keys = ('m_Replays', 'm_ShadowResolution', 'm_AntiAliasingQuality',
            'm_Vsync', 'm_FullScreen', 'm_Bloom', 'm_ColorGrading', 'm_VehicleLights')
    return {key: json.loads(m.group(1)) for key in keys
            if (m := re.search(r'"' + key + r'"\s*:\s*([^,\n]+)', text))}


def sample(pid):
    result = {'monotonic': time.monotonic(),
              'panel': Path('/sys/class/drm/card0-DSI-1/dpms').read_text().strip(),
              'gpu_hz': int(Path('/sys/class/devfreq/18500000.mali/cur_freq').read_text()),
              'mif_khz': int(Path('/sys/class/devfreq/17000010.devfreq_mif/cur_freq').read_text()),
              'mid_khz': int(Path('/sys/devices/system/cpu/cpufreq/policy4/scaling_cur_freq').read_text()),
              'big_khz': int(Path('/sys/devices/system/cpu/cpufreq/policy7/scaling_cur_freq').read_text()),
              'game_io': (Path('/proc') / str(pid) / 'io').read_text(),
              'player_log_bytes': PLAYER_LOG.stat().st_size}
    for zone in Path('/sys/class/thermal').glob('thermal_zone*'):
        try:
            result[(zone / 'type').read_text().strip()] = int((zone / 'temp').read_text()) / 1000
        except OSError:
            pass
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid', type=int, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--seconds', type=float, default=20)
    parser.add_argument('--observe-hot', action='store_true',
                        help='At most five seconds observing an existing hot workload; no stress is generated')
    args = parser.parse_args()
    if not 0 < args.seconds <= 60 or os.geteuid() != 0:
        parser.error('Run through sudo, for at most 60 seconds')
    if args.observe_hot and args.seconds > 5:
        parser.error('Hot-workload observation is limited to five seconds')
    if not (Path('/proc') / str(args.pid) / 'comm').read_text().startswith('Poly Bridge 2'):
        raise RuntimeError('Target is not the existing Poly Bridge 2 process')
    args.output.mkdir(parents=True, exist_ok=True)
    global_before = {key: (TRACE / key).read_text()
                     for key in ('tracing_on', 'current_tracer', 'trace_clock', 'buffer_size_kb')}
    tag = 't2s_live_on_' + str(os.getpid())
    names = [tag + '_swap', tag + '_swap_end']
    events = []
    instance = TRACE / 'instances' / tag
    perf = None
    result = {'pid': args.pid, 'seconds_requested': args.seconds,
              'settings_before': settings(), 'samples': [], 'uprobe_names': names,
              'clock_ticks_per_second': os.sysconf('SC_CLK_TCK'),
              'short_hot_observation': args.observe_hot,
              'global_before': global_before}
    try:
        subprocess.run(['perf', 'probe', '-x', str(GLX), '-a', names[0] + '=glXSwapBuffers',
                        '-a', names[1] + '=glXSwapBuffers%return'], check=True, capture_output=True)
        for line in (TRACE / 'uprobe_events').read_text().splitlines():
            definition = line.split()[0].split(':', 1)[1]
            group, event = definition.split('/', 1)
            if event in names or event == names[1] + '__return':
                events.append((group, event))
        if len(events) != 2:
            raise RuntimeError('Expected exactly two swap probes')
        result['uprobe_names'] = [event for group, event in events]
        instance.mkdir()
        write(instance / 'tracing_on', 0)
        write(instance / 'trace_clock', 'mono')
        write(instance / 'buffer_size_kb', 8192)
        if (instance / 'options/record-tgid').exists():
            write(instance / 'options/record-tgid', 1)
        events += [('workqueue', 'workqueue_execute_start'), ('workqueue', 'workqueue_execute_end'),
                   ('dma_fence', 'dma_fence_init'), ('dma_fence', 'dma_fence_signaled'),
                   ('dma_fence', 'dma_fence_wait_start'), ('dma_fence', 'dma_fence_wait_end'),
                   ('gpu_scheduler', 'drm_sched_job'), ('gpu_scheduler', 'drm_sched_process_job'),
                   ('drm', 'drm_vblank_event_delivered'), ('drm', 'drm_vblank_event_queued'),
                   ('sched', 'sched_switch')]
        for group, event in events:
            write(instance / 'events' / group / event / 'enable', 1)
        result['events'] = events
        result['processes_before'] = process_snapshot()
        result['meminfo_before'] = Path('/proc/meminfo').read_text()
        result['proc_stat_before'] = Path('/proc/stat').read_text()
        result['maps'] = (Path('/proc') / str(args.pid) / 'maps').read_text()
        result['game_environment'] = dict(e.split('=', 1) for e in
            (Path('/proc') / str(args.pid) / 'environ').read_bytes().decode(errors='replace').split('\0')
            if '=' in e and e.split('=', 1)[0].startswith(
                ('MESA_', 'mesa_', 'GALLIUM_', 'FEX_', 'PROTON_', 'LD_PRELOAD', 'LD_LIBRARY_PATH', 'DISPLAY')))
        write(instance / 'tracing_on', 1)
        result['start_monotonic'] = time.monotonic()
        with (args.output / 'cpu-record.log').open('w') as log:
            perf = subprocess.Popen(['perf', 'record', '-q', '--no-buildid-mmap', '--no-buildid',
                '-a', '-F', '99', '-e', 'cpu-clock', '-g', '--call-graph', 'fp', '--clockid', 'mono',
                '-o', str(args.output / 'cpu.perf'), '--', 'sleep', str(args.seconds)],
                stdout=log, stderr=subprocess.STDOUT)
            while time.monotonic() - result['start_monotonic'] < args.seconds:
                state = sample(args.pid)
                result['samples'].append(state)
                gpu_limit, cpu_limit, battery_limit = (88, 90, 45) if args.observe_hot else (75, 80, 42)
                if state.get('G3D', 100) >= gpu_limit or max(state.get('BIG', 100), state.get('MID', 100)) >= cpu_limit:
                    result['ended_early'] = 'temperature limit; stopped profiling only'
                    break
                if state.get('battery', 100) >= battery_limit:
                    result['ended_early'] = 'battery temperature limit; stopped profiling only'
                    break
                if perf.poll() is not None:
                    if perf.returncode:
                        raise RuntimeError('CPU profiler failed: ' + (args.output / 'cpu-record.log').read_text())
                    break
                time.sleep(0.5)
        write(instance / 'tracing_on', 0)
        result['end_monotonic'] = time.monotonic()
        result['processes_after'] = process_snapshot()
        result['meminfo_after'] = Path('/proc/meminfo').read_text()
        result['proc_stat_after'] = Path('/proc/stat').read_text()
        result['settings_after'] = settings()
        result['per_cpu_trace_stats'] = {p.parent.name: p.read_text()
                                       for p in (instance / 'per_cpu').glob('cpu*/stats')}
        (args.output / 'events.trace').write_text((instance / 'trace').read_text())
    finally:
        if instance.exists():
            write(instance / 'tracing_on', 0)
        if perf is not None:
            if perf.poll() is None:
                perf.send_signal(signal.SIGINT)
            perf.wait(timeout=10)
        if instance.exists():
            write(instance / 'events/enable', 0)
            instance.rmdir()
        definitions = (TRACE / 'uprobe_events').read_text().splitlines()
        for line in definitions:
            group, event = line.split()[0].split(':', 1)[1].split('/', 1)
            if event in names or event == names[1] + '__return':
                subprocess.run(['perf', 'probe', '-d', group + ':' + event],
                               check=True, capture_output=True)
        result['global_after'] = {key: (TRACE / key).read_text() for key in global_before}
        result['global_unchanged'] = result['global_after'] == global_before
        (args.output / 'capture.json').write_text(json.dumps(result))
    print(json.dumps({'output': str(args.output), 'duration_s': result.get('end_monotonic', 0)
        - result.get('start_monotonic', 0), 'global_unchanged': result['global_unchanged'],
        'samples': len(result['samples']), 'settings_unchanged':
        result.get('settings_after') == result['settings_before']}))


if __name__ == '__main__':
    main()
