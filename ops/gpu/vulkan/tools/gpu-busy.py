#!/usr/bin/env python3
# Per-slot GPU busy time from `perf script` output of dma_fence:dma_fence_init / dma_fence_signaled
# (panfrost hardware fences, created in run_job = job start, signalled at job done; kernel 5.4 has no drm_run_job).
# Usage: perf script -i X.data | gpu-busy.py [FRAMES]   (FRAMES: also print per-frame values)
import re, sys, collections
fr = int(sys.argv[1]) if len(sys.argv) > 1 else 0
rx = re.compile(r'^\s*(\S+)\s+(\d+)\s.*?([\d.]+):\s+dma_fence:dma_fence_(init|signaled):\s+driver=(\S+) timeline=(\S+) context=(\d+) seqno=(\d+)')
start, busy, n, span = {}, collections.Counter(), collections.Counter(), [None, None]
for line in sys.stdin:
    m = rx.match(line)
    if not m or m.group(5) != 'panfrost':
        continue
    comm, tid, t, ev, _, tl, ctx, seq = m.groups()
    t = float(t); key = (ctx, seq)
    span[0] = t if span[0] is None else span[0]; span[1] = t
    if ev == 'init':
        start[key] = (t, tl, comm)
    elif key in start:
        t0, tl, c = start.pop(key)
        busy[tl] += t - t0; n[tl] += 1
w = (span[1] or 0) - (span[0] or 0)
print(f"window {w:.3f} s")
for tl in sorted(busy):
    pf = f" per frame: jobs={n[tl]/fr:.1f} busy={1000*busy[tl]/fr:.2f} ms" if fr else ""
    print(f"{tl}: jobs={n[tl]} busy={busy[tl]:.3f} s ({100*busy[tl]/w:.0f}%) avg={1000*busy[tl]/n[tl]:.2f} ms{pf}")
