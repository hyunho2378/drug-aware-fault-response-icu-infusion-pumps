#!/bin/bash
# Collect the v9 3-arm run (started 2026-12-15 on lima-qnx, out dir /tmp/p9) once "suite end" is logged.
set -e
cd "$(dirname "$0")/.."
S="ssh -F /Users/juhyunho/.lima/qnx/ssh.config lima-qnx"
$S 'grep -q "suite end" /tmp/p9/suite.log' </dev/null || { echo "not finished: $($S 'tail -1 /tmp/p9/suite.log' </dev/null)"; exit 1; }
$S 'cat /tmp/p9/journal.csv' </dev/null > /tmp/v9-all.csv
$S 'cat /tmp/p9/suite.log' </dev/null > docs/proof/suite-n20-v9.log
# keep the header plus the last 961 rows (the 960 scheduled runs plus one extra spontaneous trip); the 21 rows before are warm-up and proof runs
( head -1 /tmp/v9-all.csv; tail -n +2 /tmp/v9-all.csv | tail -961 ) > docs/proof/journal-n20-v9.csv
python3 tests/summarize.py docs/proof/journal-n20-v9.csv > docs/proof/summary-n20-v9.md
python3 tests/sensitivity.py docs/proof/journal-n20-v9.csv docs/proof/sensitivity-v9.md
wc -l docs/proof/journal-n20-v9.csv
