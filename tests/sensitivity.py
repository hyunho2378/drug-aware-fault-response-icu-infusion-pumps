#!/usr/bin/env python3
"""Gap-budget sensitivity: pass rate of norepinephrine controller faults per supervisor mode if the gap
budget were 1, 5, 15, 30 or 60 s, recomputed from the measured gaps in a journal CSV (no rerun).
Usage: tests/sensitivity.py journal.csv [out.md]"""
import csv, sys
rows = list(csv.DictReader(open(sys.argv[1])))
budgets = [1, 5, 15, 30, 60]
modes = {'0': 'None', '1': 'Stop', '2': 'Drug-aware'}
faults = ['kill_ctl', 'hang_ctl']
out = ['| Mode | Fault | Runs | Median gap s | ' + ' | '.join('gap <= %d s' % b for b in budgets) + ' |',
       '|---|---|---|---|' + '---|' * len(budgets)]
for m in ['0', '1', '2']:
    for f in faults:
        g = sorted(float(r['gap_s']) for r in rows if r['drug'] == 'Norepinephrine' and r['mode'] == m and r['fault'] == f)
        if not g: continue
        med = g[len(g) // 2] if len(g) % 2 else (g[len(g) // 2 - 1] + g[len(g) // 2]) / 2
        out.append('| %s | %s | %d | %.3f | ' % (modes[m], f, len(g), med) +
                   ' | '.join('%d/%d' % (sum(1 for x in g if x <= b), len(g)) for b in budgets) + ' |')
# Stop mode: the gap is the time until a nurse acknowledges. The suite's scripted nurse answers at 3 s.
# Replace that with the restart times measured on real ICU pumps (JMIR Human Factors 2019: median 7.5 to 17.5 s
# for short half-life drugs, maximum 444 s) and score against the 1 s norepinephrine budget.
SCRIPTED = 3.0
out += ['', '| Stop mode, nurse response | Median gap s (kill_ctl) | Pass at 1 s budget |', '|---|---|---|']
g = sorted(float(r['gap_s']) for r in rows if r['drug'] == 'Norepinephrine' and r['mode'] == '1' and r['fault'] == 'kill_ctl')
if g:
    for t in [3.0, 7.5, 17.5, 444.0]:
        m = [x + (t - SCRIPTED) for x in g]   # keeps the measured spread: no clipping at the scripted response
        m.sort()
        out.append('| %.1f s | %.2f | %d/%d |' % (t, m[len(m) // 2], sum(1 for x in m if x <= 1.0), len(m)))
# Two dimensions: gap budget x nurse response, Stop mode, controller faults (kill_ctl and hang_ctl pooled).
# Method: measured Stop gap minus the scripted 3 s response plus the substituted response (a measured gap just under 3 s keeps its spread), compared with the budget.
# Sources: JMIR Human Factors 2019 (median restart time 7.5 s and 17.5 s for short half-life drugs, maximum 444 s).
resp = [3.0, 7.5, 17.5, 60.0, 444.0]
gs = sorted(float(r['gap_s']) for r in rows if r['drug'] == 'Norepinephrine' and r['mode'] == '1' and r['fault'] in ('kill_ctl', 'hang_ctl'))
if gs:
    out += ['', 'Stop mode, norepinephrine, kill_ctl and hang_ctl pooled (%d runs). Cell = runs inside the gap budget.' % len(gs), '',
            '| Gap budget | ' + ' | '.join('nurse %s s' % ('%g' % t) for t in resp) + ' |', '|---|' + '---|' * len(resp)]
    for b in budgets:
        cells = []
        for t in resp:
            m = [x + (t - SCRIPTED) for x in gs]
            cells.append('%d/%d' % (sum(1 for x in m if x <= b), len(m)))
        out.append('| %d s | ' % b + ' | '.join(cells) + ' |')
text = '\n'.join(out)
print(text)
if len(sys.argv) > 2: open(sys.argv[2], 'w').write(text + '\n')
