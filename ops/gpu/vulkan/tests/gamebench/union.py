import re, sys
rx = re.compile(r'^\s*(\S+)\s+(\d+)\s.*?([\d.]+):\s+dma_fence:dma_fence_(init|signaled):\s+driver=(\S+) timeline=(\S+) context=(\d+) seqno=(\d+)')
start = {}; iv = []
for line in sys.stdin:
    m = rx.match(line)
    if not m or m.group(5) != 'panfrost': continue
    comm, tid, t, ev, _, tl, ctx, seq = m.groups(); t = float(t); k = (ctx, seq)
    if ev == 'init': start[k] = (t, tl)
    elif k in start:
        t0, tl = start.pop(k); iv.append((t0, t, tl))
iv.sort(); lo = iv[0][0]; hi = max(e for _, e, _ in iv)
u = 0; cs, ce = None, None
for s, e, _ in iv:
    if ce is None or s > ce:
        if ce is not None: u += ce - cs
        cs, ce = s, e
    else: ce = max(ce, e)
u += ce - cs
# both-busy time
ev = sorted([(s, 1, tl) for s, e, tl in iv] + [(e, -1, tl) for s, e, tl in iv])
act = {}; both = 0; last = None
for t, d, tl in ev:
    if last is not None and sum(1 for v in act.values() if v > 0) >= 2: both += t - last
    act[tl] = act.get(tl, 0) + d; last = t
print(f"window {hi-lo:.2f}s union busy {100*u/(hi-lo):.0f}%  both slots busy {100*both/(hi-lo):.0f}%")
