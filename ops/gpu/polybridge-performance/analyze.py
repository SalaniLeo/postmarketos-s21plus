#!/usr/bin/env python3
"""Summarize a measure.py JSON and perf script --ns trace as JSON."""
import argparse
import json
import math
import re
import statistics
import sys
from collections import defaultdict

LINE = re.compile(r'^\s*(.*?)\s+(\d+)/(\d+)\s+\[(\d+)\]\s+(\d+)\.(\d{9}):\s+(\S+):\s*(.*)$')
FENCE = re.compile(r'^driver=panfrost\s+timeline=(panfrost-js-\d+)\s+context=(\d+)\s+seqno=(\d+)(?:\s|$)')
EVENTS = {'probe_libGLX:t2s_pb2_glx': 'GLX', 'probe_libEGL:t2s_pb2_egl': 'EGL'}


def percentile(values, p):
    if not values:
        return None
    values = sorted(values)
    pos = (len(values) - 1) * p
    lo = int(pos)
    hi = math.ceil(pos)
    return values[lo] + (values[hi] - values[lo]) * (pos - lo)


def analyze(data, trace):
    pid = data['pid']
    submissions = defaultdict(list)
    pending = {}
    jobs = defaultdict(list)
    unmatched_signals = 0
    malformed = 0
    with open(trace, encoding='utf-8') as source:
        for line in source:
            if not line.strip() or line.lstrip().startswith('#'):
                continue
            match = LINE.match(line.rstrip('\n'))
            if not match:
                malformed += 1
                continue
            comm, process, tid, cpu, sec, ns, event, detail = match.groups()
            timestamp = int(sec) * 1000000000 + int(ns)
            if int(process) == pid and event in EVENTS:
                submissions[EVENTS[event]].append(timestamp)
            if event not in ('dma_fence:dma_fence_init', 'dma_fence:dma_fence_signaled'):
                continue
            fence = FENCE.match(detail)
            if not fence:
                continue
            slot, context, seqno = fence.groups()
            key = (context, seqno)
            if event.endswith('_init'):
                pending[key] = (slot, timestamp)
            else:
                start = pending.pop(key, None)
                if start and start[0] == slot and timestamp >= start[1]:
                    jobs[slot].append((start[1], timestamp))
                else:
                    unmatched_signals += 1
    api = next ( (name for name in ('GLX', 'EGL') if submissions[name]), None)
    frames = sorted(submissions[api]) if api else []
    window = (frames[-1] - frames[0]) if len(frames) >= 2 else 0
    fps = (len(frames) - 1) * 1e9 / window if window else None
    intervals = [(b - a) / 1e6 for a, b in zip(frames, frames[1:])]
    slots = {}
    for slot, spans in sorted(jobs.items()):
        clipped = sorted((max(a, frames[0]), min(b, frames[-1])) for a, b in spans if window and a < frames[-1] and b > frames[0])
        total = 0
        end = None
        for a, b in clipped:
            total += max(0, b - max(a, end if end is not None else a))
            end = max(end if end is not None else b, b)
        slots[slot] = {'matched_jobs': len(spans), 'jobs_overlapping_render_window': len(clipped), 'busy_fraction': total / window if window else None}
    samples = data.get('samples', [])
    excluded = {'time', 'panel', 'threads', 'gpu_hz', 'mid_khz', 'big_khz', 'mif_khz', 'MemAvailable_kB', 'SwapFree_kB'}
    temps = {k: max(s[k] for s in samples if k in s) for k in sorted({k for s in samples for k in s if k not in excluded})}
    frequencies = [s['gpu_hz'] for s in samples if 'gpu_hz' in s]
    cpu = data.get('total_game_cpu_pct')
    return {'label': data.get('label'), 'pid': pid, 'api': api, 'frames': len(frames), 'render_window_s': window / 1e9 if len(frames) >= 2 else None, 'submit_fps': fps, 'inter_submit_ms': {'median': percentile(intervals, .5), 'p95': percentile(intervals, .95), 'p99': percentile(intervals, .99), 'max': max(intervals) if intervals else None}, 'sample_game_cpu_pct': cpu, 'cpu_ms_per_frame': cpu * 10 / fps if cpu is not None and fps else None, 'max_temperatures_C': temps, 'median_gpu_hz': statistics.median(frequencies) if frequencies else None, 'all_panel_off': all(s.get('panel') == 'Off' for s in samples) if samples and all('panel' in s for s in samples) else None, 'fences': {'scope': 'system-wide panfrost hardware fence intervals, union per slot within render window; not GPU core utilization or physical display FPS', 'slots': slots, 'unmatched_inits': len(pending), 'unmatched_signals': unmatched_signals}, 'malformed_trace_lines': malformed, 'errors': [] if frames else ['No target PID GLX or EGL submissions found']}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('json_file')
    parser.add_argument('trace_file')
    args = parser.parse_args()
    try:
        with open(args.json_file, encoding='utf-8') as source:
            data = json.load(source)
        result = analyze(data, args.trace_file)
        print(json.dumps(result, allow_nan=False))
        return 1 if result['errors'] else 0
    except (OSError, ValueError, KeyError, TypeError) as exc:
        print(json.dumps({'error': str(exc)}), file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
