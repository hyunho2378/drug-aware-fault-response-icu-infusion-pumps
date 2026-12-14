#!/bin/bash
# Collect the v7 3-arm run (started 2026-12-14 12:35Z on lima-qnx, out dir /tmp/p7) once "suite end" is logged.
set -e
cd "$(dirname "$0")/.."
S="ssh -F /Users/juhyunho/.lima/qnx/ssh.config lima-qnx"
$S 'grep -q "suite end" /tmp/p7/suite.log' </dev/null || { echo "not finished: $($S 'tail -1 /tmp/p7/suite.log' </dev/null)"; exit 1; }
$S 'cat /tmp/p7/journal.csv' </dev/null > /tmp/v7-all.csv
$S 'cat /tmp/p7/suite.log' </dev/null > docs/proof/suite-n20-v7.log
# keep the header plus the last 960 rows (3 modes x 2 drugs x 8 faults x 20); earlier rows are proof runs
( head -1 /tmp/v7-all.csv; tail -n +2 /tmp/v7-all.csv | tail -960 ) > docs/proof/journal-n20-v7.csv
python3 tests/summarize.py docs/proof/journal-n20-v7.csv > docs/proof/summary-n20-v7.md
python3 tests/sensitivity.py docs/proof/journal-n20-v7.csv docs/proof/sensitivity-v7.md
wc -l docs/proof/journal-n20-v7.csv
