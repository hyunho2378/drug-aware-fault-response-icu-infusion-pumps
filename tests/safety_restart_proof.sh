#!/bin/bash
# Proof for supervisor loss: kill inf-safety while a drug is infusing and record what the pump did.
# Runs on the Lima host (dashboard forwarded to 127.0.0.1:8080). Usage: tests/safety_restart_proof.sh DRUG_INDEX
U=http://127.0.0.1:8080
D=${1:-0}
j() { curl -s -m 2 $U/api/stream | head -c 200000 | grep -m1 '^data' | sed 's/^data: //'; }
show() { j | python3 -c "
import sys,json
d=json.loads(sys.stdin.read())
p=d['plant']; c=d['ctl']; s=[x for x in d['procs'] if x['i']==2][0]
print('t=%7.2fs latch=%d deadman=%d deadman_count=%d silence_us=%d denied=%d flow=%.2f mode=%d alarm=%d safety_pid=%d restarts=%d delivered=%.4f' % (d['up_ms']/1000, p['latch'], p['deadman'], p['deadman_count'], p['deadman_gap_us'], p['denied'], d['samples'][-1][2] if d['samples'] else -1, c['mode'], c['alarm'], s['pid'], s['restarts'], p['delivered']))"; }
p() { curl -s -XPOST "$U$1"; echo; }
echo "== drug $D, drug-aware mode"; p "/api/cmd?type=resetstats"
p "/api/cmd?type=supmode&value=2"; p "/api/cmd?type=drug&value=$D"; p "/api/cmd?type=ack"; p "/api/cmd?type=start"
sleep 4; show
echo "== rogue latch from the fault injector"
p "/api/fault?type=rogue_latch"; sleep 0.3; show
echo "== kill the supervisor"
p "/api/fault?type=kill_safety"
sleep 0.2
j | python3 -c "
import sys,json
d=json.loads(sys.stdin.read())
ev=d['events']; f=[e for e in ev if e[1]==7 and e[3]==10]; a=[e for e in ev if e[1]==24]
if f and a: print('supervisor killed at %.3f s, restarted by slm and adopted at %.3f s: %d ms' % (f[-1][0]/1e3, a[-1][0]/1e3, a[-1][0]-f[-1][0]))
else: print('restart events not in window', f[-1:], a[-1:])"
for i in 1 2 3 4 5 6; do sleep 0.25; show; done
sleep 3; show
echo "== after 10 s without acknowledge"; sleep 10; show
echo "== acknowledge"; p "/api/cmd?type=ack"; sleep 1; show
echo "== freeze the supervisor for 1 s (SIGSTOP from a root shell on the target): the pump's dead-man must shut the valve"
sudo ssh -i /root/qnxkey -p 2222 -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR root@localhost "slay -s SIGSTOP inf-safety; sleep 1; slay -s SIGCONT inf-safety"
sleep 0.3; show
echo "== after 10 s without acknowledge"; sleep 10; show
echo "== acknowledge"; p "/api/cmd?type=ack"; sleep 1; show
echo "== events"
j | python3 -c "
import sys,json
d=json.loads(sys.stdin.read())
names={2:'PROC_START',3:'PROC_DIED',5:'TRIP',7:'FAULT',14:'LATCH_RELEASE',17:'EPISODE_END',21:'POLICY_BLOCK',22:'POLICY_HOLE',23:'DEADMAN',24:'SUP_ADOPT'}
for e in d['events'][-25:]:
    if e[1] in names: print('%9.3f s %-14s src=%d a=%d b=%d' % (e[0]/1e3, names[e[1]], e[2], e[3], e[4]))
print('results [t_ms,fault,drug,mode,gap_s,over_ml,trip_ms,resume_ms,pass,reason] (last 4):'); [print(' ', r) for r in d['results'][-4:]]"
