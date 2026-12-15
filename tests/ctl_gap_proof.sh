#!/bin/bash
# Controller gone and not coming back, norepinephrine (RESUME) in drug-aware mode. The restart is blocked by removing
# the execute bit of inf-ctl on the target. Expected: flow stays at or below the order while the controller is silent,
# and 3 s after the trip the valve latches and the watchdog alarm shows. Run from the Lima VM or the Mac (ssh config below).
U=http://127.0.0.1:8080
T='sudo ssh -i /root/qnxkey -p 2222 -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR root@localhost'
p() { curl -s -m 3 -XPOST "$U$1" >/dev/null; }
j() { curl -s -m 2 $U/api/stream | head -c 200000 | grep -m1 '^data' | sed 's/^data: //'; }
st() { j | python3 -c "
import sys,json
d=json.loads(sys.stdin.read()); p=d['plant']; c=d['ctl']; s=d['stat']; ev=d['events']
gap=[e for e in ev if e[1]==28]
print('latch=%d motor=%.2f ctl_alive=%d storm=%d ctl_gap_event=%s' % (p['latch'], p['motor'], d['procs'][1]['alive'], s['storm'], ('at %.1f s' % (gap[-1][0]/1e3)) if gap else 'no'))"; }
p "/api/cmd?type=supmode&value=2"; p "/api/cmd?type=drug&value=0"; p "/api/cmd?type=resetstats"; p "/api/cmd?type=ack"; p "/api/cmd?type=start"; sleep 3
echo "before: $(st)"
$T "chmod -x /data/infusion/bin/inf-ctl"
p "/api/fault?type=kill_ctl"
n=0; for t in 1 2 3 4 5 6; do sleep 1; n=$((n+1)); echo "poll $n (about 1 s apart): $(st)"; done
$T "chmod +x /data/infusion/bin/inf-ctl"
sleep 3; echo "execute bit restored, controller back: $(st)"
p "/api/cmd?type=ack"; sleep 1.5; p "/api/cmd?type=start"; sleep 2; echo "after acknowledge and start: $(st)"
