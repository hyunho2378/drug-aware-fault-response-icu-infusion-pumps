#!/bin/bash
# The controller's shared-memory block is shortened, then unlinked, from a root shell on the target (the same
# effect a compromised controller has). The supervisor must keep running, rebuild the block, restart the controller
# idle-safe and show the alarm; the pressor goes on at the prescribed rate, the insulin stays shut.
U=http://127.0.0.1:8080
T='sudo ssh -i /root/qnxkey -p 2222 -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR root@localhost'
p() { curl -s -m 3 -XPOST "$U$1" >/dev/null; }
j() { curl -s -m 2 $U/api/stream | head -c 200000 | grep -m1 '^data' | sed 's/^data: //'; }
st() { j | python3 -c "
import sys,json
d=json.loads(sys.stdin.read()); p=d['plant']; c=d['ctl']; s=d['stat']; pr={x['n']:x for x in d['procs']}
print('latch=%d motor=%.2f mode=%d alarm=%d shm_bad=%d safety_pid=%d ctl_restarts=%d' % (p['latch'], p['motor'], c['mode'], c['alarm'], s['shm_bad'], pr['inf-safety']['pid'], pr['inf-ctl']['restarts']))"; }
for D in 0 3; do
  echo "== drug $D ($([ $D = 0 ] && echo Norepinephrine || echo Insulin)), drug-aware"
  p "/api/cmd?type=supmode&value=2"; p "/api/cmd?type=drug&value=$D"; p "/api/cmd?type=resetstats"; p "/api/cmd?type=ack"; p "/api/cmd?type=start"; sleep 3
  echo "before: $(st)"
  $T "echo -n > /dev/shmem/infusion_telem"
  for t in 0.3 1 2 4; do sleep $t; echo "after truncate +$t s: $(st)"; done
  p "/api/cmd?type=ack"; sleep 1; echo "acknowledged: $(st)"
  p "/api/cmd?type=start"; sleep 2
  $T "rm /dev/shmem/infusion_telem"
  for t in 0.3 1 2 4; do sleep $t; echo "after unlink +$t s: $(st)"; done
  p "/api/cmd?type=ack"; sleep 1; p "/api/cmd?type=start"; sleep 2; echo "acknowledged and started: $(st)"
done
