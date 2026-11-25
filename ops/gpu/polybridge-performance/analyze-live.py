#!/usr/bin/env python3
"""Analyze a capture-live.py trace; elapsed stages overlap and must not be added."""
import bisect
from collections import Counter, defaultdict
import json
from pathlib import Path
import re
import statistics
import sys

base = Path(sys.argv[1])
data = json.loads((base / 'capture.json').read_text())
game = data['pid']
rx = re.compile(r'^\s*(.+)-(\d+)\s+\(\s*(\d+|-+)\)\s+\[(\d+)\]\s+\S+\s+([\d.]+):\s+([^: ]+):\s*(.*)$')
records = []
malformed = 0
for line in (base / 'events.trace').read_text().splitlines():
    if not line.strip() or line.startswith('#'):
        continue
    m = rx.match(line)
    if not m:
        malformed += 1
        continue
    comm, tid, tgid, cpu, ts, event, detail = m.groups()
    records.append((float(ts), comm.strip(), int(tid), None if '-' in tgid else int(tgid),
                    int(cpu), event, detail))
t0, t1 = records[0][0], records[-1][0]
elapsed = t1 - t0


def quantile(values, p):
    values = sorted(values)
    if not values:
        return None
    f = (len(values) - 1) * p
    lo, hi = int(f), min(len(values) - 1, int(f) + 1)
    return values[lo] * (hi - f) + values[hi] * (f - lo) if hi != lo else values[lo]


def stats(values):
    values = list(values)
    return {'count': len(values), 'median_ms': quantile(values, .5),
            'p95_ms': quantile(values, .95), 'max_ms': max(values) if values else None,
            'sum_ms': sum(values)}


def union_length(spans, lo=t0, hi=t1):
    spans = sorted((max(a, lo), min(z, hi)) for a, z in spans if a < hi and z > lo)
    end, total = lo, 0
    for a, z in spans:
        total += max(0, z - max(end, a))
        end = max(end, z)
    return total


# Running intervals from scheduler switches, including preemption of copy workers.
running = {}
oncpu = defaultdict(list)
for ts, comm, tid, tgid, cpu, ev, detail in records:
    if ev != 'sched_switch':
        continue
    m = re.search(r'prev_pid=(\d+).*next_pid=(\d+)', detail)
    prev, nxt = map(int, m.groups())
    begin, old = running.get(cpu, (t0, prev))
    oncpu[old].append((begin, ts))
    running[cpu] = (ts, nxt)
for begin, tid in running.values():
    oncpu[tid].append((begin, t1))


def cpu_overlap(tid, lo, hi):
    return union_length(oncpu[tid], lo, hi)


swap_start, swaps, entries = {}, [], []
work_start, work = {}, []
fence_start, hardware = {}, defaultdict(list)
job_start, jobs = {}, []
last_hw_signal, completed_hw, attributed_hw = {}, {}, []
wait_start, waits = {}, []
flips = []
enqueue_counts = Counter()
for ts, comm, tid, tgid, cpu, ev, detail in records:
    if ev in data['uprobe_names'] and tgid == game:
        if '__return' in ev:
            if tid in swap_start:
                begin = swap_start.pop(tid)
                swaps.append({'start': begin, 'end': ts, 'tid': tid,
                              'cpu_ms': 1000 * cpu_overlap(tid, begin, ts)})
        else:
            entries.append(ts)
            swap_start[tid] = ts
    elif ev == 'workqueue_execute_start':
        m = re.search(r'work struct (\S+): function (\S+)', detail)
        work_start[(tid, m.group(1))] = (ts, m.group(2), cpu)
    elif ev == 'workqueue_execute_end':
        m = re.search(r'work struct (\S+)', detail)
        begin = work_start.pop((tid, m.group(1)), None)
        if begin and begin[1] in ('t2s_strip_work', 't2s_send_work'):
            work.append({'start': begin[0], 'end': ts, 'name': begin[1], 'tid': tid,
                         'cpu': begin[2], 'cpu_ms': 1000 * cpu_overlap(tid, begin[0], ts)})
    elif ev.startswith('dma_fence_'):
        m = re.search(r'driver=(\S+) timeline=(\S+) context=(\d+) seqno=(\d+)', detail)
        if not m:
            continue
        key = m.groups()
        if ev == 'dma_fence_init' and key[0] == 'panfrost':
            fence_start[key] = ts
        elif ev == 'dma_fence_signaled' and key in fence_start:
            begin = fence_start.pop(key)
            hardware[key[1]].append((begin, ts))
            completed_hw[key] = (begin, ts)
            last_hw_signal[cpu] = (ts, tid, key)
        elif ev == 'dma_fence_wait_start':
            wait_start[(tid, key)] = ts
        elif ev == 'dma_fence_wait_end' and (tid, key) in wait_start:
            waits.append({'start': wait_start.pop((tid, key)), 'end': ts,
                          'tid': tid, 'tgid': tgid, 'driver': key[0]})
    elif ev == 'drm_sched_job':
        fence = re.search(r'fence=(\w+)', detail).group(1)
        job_start[fence] = (ts, tid, tgid, comm)
        enqueue_counts[(tgid, comm)] += 1
    elif ev == 'drm_sched_process_job':
        fence = re.search(r'fence=(\w+)', detail).group(1)
        begin = job_start.pop(fence, None)
        if begin:
            jobs.append({'start': begin[0], 'end': ts, 'tid': begin[1],
                         'tgid': begin[2], 'comm': begin[3]})
        # In this kernel the hardware fence signal synchronously invokes the
        # scheduler's completion callback on the same CPU/TID. Require proximity;
        # do not assume hardware sequence numbers equal scheduler job IDs.
        hw = last_hw_signal.pop(cpu, None)
        if begin and hw and hw[1] == tid and 0 <= ts - hw[0] < .0001:
            lo, hi = completed_hw[hw[2]]
            attributed_hw.append({'start': lo, 'end': hi, 'slot': hw[2][1],
                                  'tgid': begin[2], 'comm': begin[3]})
    elif ev == 'drm_vblank_event_delivered':
        flips.append(ts)

# The source queues four strip jobs and waits for all four before sending a frame.
strips = sorted((x for x in work if x['name'] == 't2s_strip_work'), key=lambda x: x['start'])
groups, group = [], []
for item in strips:
    if group and item['start'] > max(x['end'] for x in group):
        groups.append(group)
        group = []
    group.append(item)
if group:
    groups.append(group)
group_spans = [(min(x['start'] for x in g), max(x['end'] for x in g)) for g in groups]
send = sorted((x for x in work if x['name'] == 't2s_send_work'), key=lambda x: x['start'])
send_times = [x['start'] for x in send]
copy_to_send = []
for lo, hi in group_spans:
    index = bisect.bisect_left(send_times, hi - .000002)
    if index < len(send) and send[index]['start'] - hi < .03:
        copy_to_send.append((send[index]['end'] - lo) * 1000)

process_cpu = []
thread_cpu = []
hz = data['clock_ticks_per_second']
for pid, z in data['processes_after'].items():
    a = data['processes_before'].get(pid)
    if not a or a['starttime'] != z['starttime']:
        continue
    dt = z['observed_monotonic'] - a['observed_monotonic']
    process_cpu.append({'pid': int(pid), 'name': z['name'],
                        'cpu_pct': 100 * (z['ticks'] - a['ticks']) / hz / dt})
    if int(pid) == game:
        for tid, zz in z['threads'].items():
            aa = a['threads'].get(tid)
            if not aa:
                continue
            thread_cpu.append({'tid': int(tid), 'name': zz['name'],
                'cpu_pct': 100 * (zz['ticks'] - aa['ticks']) / hz / dt,
                'runqueue_wait_ms': (zz['schedstat'][1] - aa['schedstat'][1]) / 1e6})

job_groups = defaultdict(list)
for job in jobs:
    job_groups[(job['tgid'], job['comm'])].append(1000 * (job['end'] - job['start']))
wait_groups = defaultdict(list)
for wait in waits:
    wait_groups[(wait['tgid'], wait['tid'])].append(1000 * (wait['end'] - wait['start']))
swap_ms = [1000 * (x['end'] - x['start']) for x in swaps]
summary = {
    'scope': 'Live physical screen, current user-controlled workload; five-second hot-state observation',
    'duration_s': elapsed, 'events': len(records), 'malformed_lines': malformed,
    'game_swap_entries': len(entries), 'game_submit_fps': (len(entries) - 1) / (entries[-1] - entries[0]),
    'game_inter_submit': stats(1000 * (z - a) for a, z in zip(entries, entries[1:])),
    'game_swap_call_elapsed': stats(swap_ms),
    'game_swap_call_on_cpu': stats(x['cpu_ms'] for x in swaps),
    'game_swap_call_off_cpu': stats(total - x['cpu_ms'] for total, x in zip(swap_ms, swaps)),
    'phone_flip_completions': len(flips),
    'phone_flip_rate': (len(flips) - 1) / (flips[-1] - flips[0]),
    'phone_flip_intervals': stats(1000 * (z - a) for a, z in zip(flips, flips[1:])),
    'copy_strips_per_group': dict(Counter(len(g) for g in groups)),
    'phone_parallel_copy_elapsed': stats(1000 * (z - a) for a, z in group_spans),
    'phone_parallel_copy_cpu': stats(sum(x['cpu_ms'] for x in g) for g in groups),
    'phone_send_elapsed': stats(1000 * (x['end'] - x['start']) for x in send),
    'phone_send_cpu': stats(x['cpu_ms'] for x in send),
    'phone_copy_to_send_end': stats(copy_to_send),
    'gpu_hardware_fences': {slot: {'matched_jobs': len(spans),
        'outstanding_fraction': union_length(spans) / elapsed,
        'lifetimes': stats(1000 * (z - a) for a, z in spans)} for slot, spans in hardware.items()},
    'gpu_enqueue_counts': [{'tgid': pid, 'comm': comm, 'jobs': count}
                           for (pid, comm), count in enqueue_counts.most_common()],
    'gpu_callback_correlated_lifetimes': [
        {'tgid': pid, 'comm': comm, 'slot': slot, 'jobs': len(group),
         'lifetime_ms': sum(1000 * (x['end'] - x['start']) for x in group)}
        for (pid, comm, slot), group in (
            (key, [x for x in attributed_hw if (x['tgid'], x['comm'], x['slot']) == key])
            for key in sorted({(x['tgid'], x['comm'], x['slot']) for x in attributed_hw}))],
    'gpu_job_enqueue_to_completion': [{'tgid': pid, 'comm': comm, **stats(times)}
                                      for (pid, comm), times in job_groups.items()],
    'fence_waits': [{'tgid': pid, 'tid': tid, **stats(times)} for (pid, tid), times in wait_groups.items()],
    'process_cpu_pct_one_core_100': sorted(process_cpu, key=lambda x: x['cpu_pct'], reverse=True)[:20],
    'game_thread_cpu': sorted(thread_cpu, key=lambda x: x['cpu_pct'], reverse=True)[:12],
    'settings_before': data['settings_before'], 'settings_after': data['settings_after'],
    'all_panel_on': all(s['panel'] == 'On' for s in data['samples']),
    'global_trace_configuration_unchanged': data['global_unchanged'],
    'limitations': ['Stage elapsed times overlap and must not be summed.',
        'Hardware-fence occupancy is not shader-core utilization.',
        'Kernel instruction symbols are restricted; security settings were not changed.',
        'Short hot-state sample, not a controlled benchmark or optical presentation measurement.']}
(base / 'summary.json').write_text(json.dumps(summary, indent=2) + '\n')
print(json.dumps(summary, indent=2))
