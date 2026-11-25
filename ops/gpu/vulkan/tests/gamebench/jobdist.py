# perf script (dma_fence init/signaled) -> per-slot job duration distribution
import re, sys, collections
st = {}; d = collections.defaultdict(list)
for l in sys.stdin:
    m = re.search(r"(\d+\.\d+):\s+dma_fence:dma_fence_(init|signaled): driver=panfrost timeline=(panfrost-js-\d) context=\d+ seqno=(\d+)", l)
    if not m: continue
    t, ev, tl, s = float(m[1]), m[2], m[3], m[4]
    if ev == "init": st[(tl, s)] = t
    elif (tl, s) in st: d[tl].append((t - st.pop((tl, s))) * 1000)
for tl, v in sorted(d.items()):
    v.sort(); n = len(v)
    print(tl, n, "p50=%.2f p90=%.2f p99=%.2f max=%.2f sum=%.0fms" % (v[n//2], v[n*9//10], v[n*99//100], v[-1], sum(v)))
    b = collections.Counter(min(int(x), 20) for x in v); print("  ms-buckets", sorted(b.items()))
