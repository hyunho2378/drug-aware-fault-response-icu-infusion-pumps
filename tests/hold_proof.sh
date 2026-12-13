#!/bin/bash
# HOLD proof: with a HOLD drug (insulin) in drug-aware mode, killing the controller latches the valve, and the
# valve stays latched with no acknowledge for 12 s. Only the nurse's acknowledge opens it.
#   tests/hold_proof.sh [base-url]
B="${1:-http://127.0.0.1:8080}"
post() { curl -s -m 5 -X POST "$B$1"; }
snap() {   # one telemetry frame: plant latch, controller mode/alarm/boots, supervisor trips
  curl -s -m 2 "$B/api/stream" | grep -m1 '^data:' | python3 -c '
import json,sys
d=json.loads(sys.stdin.read()[5:])
p=d["plant"] or {}
s=d["samples"][-1] if d["samples"] else None
print("latch=%s flow=%.2f mL/h mode=%s alarm=%s boots=%s trips=%s drug=%s sup_mode=%s" % (p.get("latch"), s[2] if s else -1,
      d["ctl"]["mode"], d["ctl"]["alarm"], d["ctl"]["boots"], d["stat"]["trips"], d["drug"]["name"], d["sup_mode"]))'
}
echo "hold proof $(date -u +%FT%TZ) target $B"
post "/api/cmd?type=supmode&value=2" >/dev/null
post "/api/cmd?type=drug&value=3" >/dev/null
post "/api/cmd?type=ack" >/dev/null
post "/api/cmd?type=start" >/dev/null
sleep 3
echo "before fault:   $(snap)"
echo "fault kill_ctl: $(post '/api/fault?type=kill_ctl')"
for i in $(seq 1 12); do sleep 1; echo "t+${i}s no ack:  $(snap)"; done
echo "start without ack (must be refused): $(post '/api/cmd?type=start')"
sleep 0.5; echo "after refused start: $(snap)"
echo "ack:            $(post '/api/cmd?type=ack')"
sleep 0.3; echo "t+0.3s after ack: $(snap)"
post "/api/cmd?type=start" >/dev/null
sleep 2; echo "t+2s after ack+start: $(snap)"
echo "--- norepinephrine (RESUME) for contrast"
post "/api/cmd?type=drug&value=0" >/dev/null
post "/api/cmd?type=start" >/dev/null
sleep 3
echo "before fault:   $(snap)"
echo "fault kill_ctl: $(post '/api/fault?type=kill_ctl')"
sleep 0.3; echo "t+0.3s no ack:  $(snap)"
sleep 2; echo "t+2.3s no ack:  $(snap)"
