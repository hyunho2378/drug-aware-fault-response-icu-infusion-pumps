#!/usr/bin/env python3
"""Summarize a journal CSV from /api/report.csv: pass count, median gap_s, max over_ml, median trip_ms and
the failure reasons per mode x drug x fault. Usage: tests/summarize.py [journal.csv]"""
import csv, statistics, sys
from collections import Counter
src = sys.argv[1] if len(sys.argv) > 1 else "docs/proof/journal.csv"
rows = list(csv.DictReader(open(src)))
modes = {"0": "none", "1": "stop", "2": "drug-aware"}
faults = ["kill_ctl", "hang_ctl", "cpu_hog", "kill_gateway", "occlude", "bounce", "kill_safety", "rogue_latch"]
groups = {}
for r in rows:
    groups.setdefault((r["mode"], r["drug"], r["fault"]), []).append(r)
print("| mode | drug | policy | fault | pass | median gap_s | max over_ml | median trip_ms | fail reasons |")
print("|---|---|---|---|---|---|---|---|---|")
for m in ["0", "1", "2"]:
    for d in sorted({k[1] for k in groups}):
        for f in faults:
            g = groups.get((m, d, f))
            if not g: continue
            gaps = [float(x["gap_s"]) for x in g]
            over = [float(x["over_ml"]) for x in g]
            trips = [int(x["trip_ms"]) for x in g if int(x["trip_ms"]) >= 0]
            p = sum(int(x["pass"]) for x in g)
            why = Counter(x.get("reason") or "" for x in g if x["pass"] != "1")
            whys = ", ".join(f"{k or 'unknown'} {v}" for k, v in why.most_common()) or "-"
            print(f"| {modes[m]} | {d} | {g[0]['policy']} | {f} | {p}/{len(g)} | {statistics.median(gaps):.3f} | {max(over):.4f} | {statistics.median(trips) if trips else '-'} | {whys} |")

other = [r for r in rows if r["fault"] not in faults]
if other:
    print()
    print(f"Episodes without an injected fault (spontaneous watchdog or rate-cap trips): {len(other)}")
    for r in other:
        print(f"- mode {modes.get(r['mode'], r['mode'])}, {r['drug']}, gap {float(r['gap_s']):.3f} s, over {float(r['over_ml']):.4f} mL, pass {r['pass']}, reason {r.get('reason') or '-'}")
