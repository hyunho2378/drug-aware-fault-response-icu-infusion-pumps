#!/bin/bash
# Collect the v5 3-arm run (started 2026-12-13 11:37Z on lima-qnx, out dir /tmp/p5) once "suite end" is logged.
set -e
cd "$(dirname "$0")/.."
S="ssh -F /Users/juhyunho/.lima/qnx/ssh.config lima-qnx"
$S 'grep -q "suite end" /tmp/p5/suite.log' </dev/null || { echo "not finished: $($S 'tail -1 /tmp/p5/suite.log' </dev/null)"; exit 1; }
$S 'cat /tmp/p5/journal.csv' </dev/null > /tmp/v5-all.csv
$S 'cat /tmp/p5/suite.log' </dev/null > docs/proof/suite-n20-v5.log
# keep the header plus the last 960 rows (3 modes x 2 drugs x 8 faults x 20); earlier rows are proof runs
( head -1 /tmp/v5-all.csv; tail -n +2 /tmp/v5-all.csv | tail -960 ) > docs/proof/journal-n20-v5.csv
python3 tests/summarize.py docs/proof/journal-n20-v5.csv > docs/proof/summary-n20-v5.md
python3 tests/sensitivity.py docs/proof/journal-n20-v5.csv docs/proof/sensitivity.md
wc -l docs/proof/journal-n20-v5.csv
