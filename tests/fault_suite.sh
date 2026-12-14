#!/bin/bash
# Repeatable fault experiment for the drug-aware supervisor.
# For every supervisor mode (0 none, 1 stop, 2 drug-aware) and drug (0 Norepinephrine, 3 Insulin) the pump
# runs every fault N times: kill_ctl, hang_ctl, cpu_hog, kill_gateway, occlude, bounce, kill_safety, rogue_latch.
# Each fault is one episode scored by the pump's own dose ledger: seconds without drug and mL over the order.
#   tests/fault_suite.sh [N] [base-url] [out-dir]
# Only our own software is measured. No kernel or OS benchmark numbers.
set -u
N="${1:-20}"
B="${2:-http://127.0.0.1:8080}"
OUT="${3:-$(cd "$(dirname "$0")/.." && pwd)/docs/proof}"
MODES="${MODES:-0 1 2}"
DRUGS="${DRUGS:-0 3}"
mkdir -p "$OUT"

get() { curl -s -m 5 --retry 5 --retry-delay 1 --retry-connrefused "$B$1"; }
post() { curl -s -m 5 -X POST --retry 5 --retry-delay 1 --retry-connrefused "$B$1"; }
num() { sed -n "s/.*\"$1\":\([0-9]*\).*/\1/p"; }

echo "suite start $(date -u +%FT%TZ) N=$N" | tee "$OUT/suite.log"
for m in $MODES; do
  for d in $DRUGS; do
    post "/api/cmd?type=supmode&value=$m" >/dev/null
    post "/api/cmd?type=drug&value=$d" >/dev/null
    post "/api/cmd?type=ack" >/dev/null
    post "/api/cmd?type=start" >/dev/null
    sleep 2
    post "/api/suite?runs=$N" >/dev/null
    while :; do
      sleep 5
      s=$(get "/api/suite")
      r=$(echo "$s" | num running)
      echo "mode $m drug $d: $s" >> "$OUT/suite.log"
      [ "$r" = "0" ] && break
    done
    echo "mode $m drug $d done $(date -u +%T)" | tee -a "$OUT/suite.log"
  done
done
get "/api/report" > "$OUT/journal.json"
get "/api/report.csv" > "$OUT/journal.csv"
echo "suite end $(date -u +%FT%TZ)" | tee -a "$OUT/suite.log"
