#!/bin/bash
# Supervisor death, 20 kills per drug: HOLD drugs must latch every time (pump hold-on-death), RESUME drugs keep dosing.
# Usage: tests/safety_death_proof.sh [N]   (dashboard on 127.0.0.1:8080)
U=http://127.0.0.1:8080; N=${1:-20}
p() { curl -s -m 3 -XPOST "$U$1" >/dev/null; }
j() { curl -s -m 2 $U/api/stream | head -c 200000 | grep -m1 '^data' | sed 's/^data: //'; }
st() { j | python3 -c "
import sys,json
d=json.loads(sys.stdin.read()); p=d['plant']; c=d['ctl']
ev=d['events']; lost=sum(1 for e in ev if e[1]==27); dm=sum(1 for e in ev if e[1]==23)
fl=sum(r[2] for r in d['samples'][-10:])/max(1,len(d['samples'][-10:]))
print('latch=%d flow=%.2f mode=%d alarm=%d sup_lost_events=%d deadman_events=%d' % (p['latch'], fl, c['mode'], c['alarm'], lost, dm))"; }
for D in 3 0; do
  name=$([ $D = 3 ] && echo "Insulin (HOLD)" || echo "Norepinephrine (RESUME)")
  echo "== $name, drug-aware mode, $N supervisor kills"
  p "/api/cmd?type=supmode&value=2"; p "/api/cmd?type=drug&value=$D"; p "/api/cmd?type=ack"; p "/api/cmd?type=start"; sleep 3
  latched=0
  for i in $(seq 1 $N); do
    p "/api/cmd?type=resetstats"; p "/api/cmd?type=ack"; p "/api/cmd?type=start"; sleep 2.5
    p "/api/fault?type=kill_safety"; sleep 0.6
    s=$(st); echo "kill $i: $s"
    case "$s" in latch=1*) latched=$((latched+1));; esac
    sleep 1.5
  done
  echo "RESULT $name: valve latched after $latched of $N supervisor kills"
  p "/api/cmd?type=ack"; p "/api/cmd?type=start"; sleep 2
done
