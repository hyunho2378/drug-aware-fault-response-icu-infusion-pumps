#!/bin/bash
# Repeated-fault cap and corrupted controller state, norepinephrine (RESUME) in drug-aware mode.
U=http://127.0.0.1:8080
p() { curl -s -m 3 -XPOST "$U$1" >/dev/null; }
j() { curl -s -m 2 $U/api/stream | head -c 200000 | grep -m1 '^data' | sed 's/^data: //'; }
st() { j | python3 -c "
import sys,json
d=json.loads(sys.stdin.read()); p=d['plant']; c=d['ctl']; s=d['stat']
fl=sum(r[2] for r in d['samples'][-10:])/max(1,len(d['samples'][-10:]))
print('latch=%d flow=%.2f rate_set=%.1f mode=%d alarm=%d storm=%d storm_count=%d shm_bad=%d' % (p['latch'], fl, c['rate'], c['mode'], c['alarm'], s['storm'], s['storm_count'], s['shm_bad']))"; }
p "/api/cmd?type=supmode&value=2"; p "/api/cmd?type=drug&value=0"; p "/api/cmd?type=resetstats"; p "/api/cmd?type=ack"; p "/api/cmd?type=start"; sleep 3
echo "== repeated-fault cap: kill the controller 4 times, 6 s apart (no reset in between)"
for i in 1 2 3 4; do p "/api/fault?type=kill_ctl"; sleep 1; echo "kill $i (+1 s): $(st)"; sleep 5; done
echo "== 10 s later, no acknowledge"; sleep 10; echo "$(st)"
echo "== acknowledge"; p "/api/cmd?type=ack"; sleep 1.5; echo "$(st)"
echo "== one more kill after the acknowledge: automatic resumption is back"; sleep 2; p "/api/fault?type=kill_ctl"; sleep 1; echo "$(st)"
echo "== corrupted controller state: integrator 512 and rate 37 x order written into shared memory, then the controller dies"
p "/api/cmd?type=resetstats"; sleep 3; echo "before: $(st)"
p "/api/fault?type=corrupt_state"; sleep 0.5; echo "+0.5 s: $(st)"; sleep 2; echo "+2.5 s: $(st)"
