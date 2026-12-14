#!/bin/bash
# Collect the v6 3-arm run (started 2026-12-14 09:33Z on lima-qnx, out dir /tmp/p6) once "suite end" is logged.
set -e
cd "$(dirname "$0")/.."
S="ssh -F /Users/juhyunho/.lima/qnx/ssh.config lima-qnx"
$S 'grep -q "suite end" /tmp/p6/suite.log' </dev/null || { echo "not finished: $($S 'tail -1 /tmp/p6/suite.log' </dev/null)"; exit 1; }
$S 'cat /tmp/p6/journal.csv' </dev/null > /tmp/v6-all.csv
$S 'cat /tmp/p6/suite.log' </dev/null > docs/proof/suite-n20-v6.log
# keep the header plus the last 960 rows (3 modes x 2 drugs x 8 faults x 20); earlier rows are proof runs
( head -1 /tmp/v6-all.csv; tail -n +2 /tmp/v6-all.csv | tail -960 ) > docs/proof/journal-n20-v6.csv
python3 tests/summarize.py docs/proof/journal-n20-v6.csv > docs/proof/summary-n20-v6.md
python3 tests/sensitivity.py docs/proof/journal-n20-v6.csv docs/proof/sensitivity-v6.md
wc -l docs/proof/journal-n20-v6.csv
