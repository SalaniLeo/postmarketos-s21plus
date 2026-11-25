import json,re,sys,collections,bisect,statistics as st
def load(p):
    return json.load(open(p))['trace'] if p.endswith('.json') else open(p).read()
rx=re.compile(r'^\s*(.+?)-(\d+)\s+\[(\d+)\]\s+\S+\s+([\d.]+):\s+(\w+):\s*(.*)$')
def q(a,p):
    a=sorted(a); return a[min(len(a)-1,int(p*len(a)))] if a else float('nan')
for p in sys.argv[1:]:
    deliv=[];ss=[];se=[];starts={}
    for l in load(p).splitlines():
        m=rx.match(l)
        if not m: continue
        comm,tid,cpu,ts,ev,rest=m.groups();ts=float(ts)
        if ev=='drm_vblank_event_delivered': deliv.append(ts)
        elif ev=='workqueue_execute_start' and 't2s_send_work' in rest: starts[tid]=ts; ss.append(ts)
        elif ev=='workqueue_execute_end' and tid in starts: se.append((starts.pop(tid),ts))
    P=8.3333
    gaps=[(ss[i+1]-ss[i])*1000 for i in range(len(ss)-1) if ss[i+1]-ss[i]<0.05]
    h=collections.Counter(min(6,round(g/P)) for g in gaps)
    tot=sum(h.values())
    # event delivered vs send end (ms): negative = event before frame latched
    ends=sorted(e for s,e in se); d=[]
    for t in deliv:
        i=bisect.bisect_left(ends,t)
        c=[x for x in (ends[i-1] if i>0 else None, ends[i] if i<len(ends) else None) if x is not None]
        x=min(c,key=lambda e:abs(e-t)); d.append((t-x)*1000)
    send=[(e-s)*1000 for s,e in se]
    span=(max(ss)-min(ss)) if ss else 0
    persec=collections.Counter(int(x) for x in ss)
    print(p.split('/')[-1], 'sends',len(ss),'events',len(deliv))
    print('  send-start gap periods (<50ms):', {k:f'{v} ({100*v/tot:.0f}%)' for k,v in sorted(h.items())})
    print('  send worker ms p50/p95/max: %.2f %.2f %.2f'%(q(send,.5),q(send,.95),max(send)))
    print('  |event - nearest send end| ms p50/p95: %.3f %.3f'%(q([abs(x) for x in d],.5),q([abs(x) for x in d],.95)))
    print('  max sends in one second:', max(persec.values()), ' top secs:', sorted(persec.values())[-5:])
