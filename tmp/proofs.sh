#!/bin/bash
cd /Users/juhyunho/qnx-hack/lifeline
S="ssh -F /Users/juhyunho/.lima/qnx/ssh.config lima-qnx"
$S 'sudo bash /srv/amd64/work/run-qemu.sh' </dev/null >/dev/null
for i in $(seq 1 30); do sleep 4; curl -s -m 3 http://127.0.0.1:8080/api/info >/dev/null && break; done
sleep 45
bash tests/hold_proof.sh > docs/proof/hold-proof.log 2>&1
bash tests/storm_crc_proof.sh > docs/proof/storm-crc.log 2>&1
$S 'bash /tmp/safety_restart_proof.sh 0' </dev/null > docs/proof/safety-restart.log 2>&1
$S 'bash /tmp/safety_restart_proof.sh 3' </dev/null >> docs/proof/safety-restart.log 2>&1
$S 'bash /tmp/safety_death_proof.sh 20' </dev/null > docs/proof/safety-death-final-image.log 2>&1
echo done > tmp/proofs.done
