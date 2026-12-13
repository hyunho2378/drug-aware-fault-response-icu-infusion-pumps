# Drug-aware arm, N=20, after the QNX native pass (v4)

Run 2026-12-13 06:43 to 07:22 UTC with `MODES=2 tests/fault_suite.sh 20` on QNX 8.0 aarch64le under QEMU (TCG emulation).
2 drugs (Norepinephrine RESUME, Insulin HOLD) by 8 faults by 20 runs: 320 episodes, 300 passed.
Every episode is scored by our own dose ledger in the pump driver: seconds without drug (gap_s) and mL above the order (over_ml) against the drug's own budget. Only our software is measured.
Raw rows: `journal-n20-v4.csv`. Progress log: `suite-n20-v4.log`.
Comparison baseline: `summary-n20.md` and `journal-n20.csv` (all three modes, earlier code, kept as recorded).

| mode | drug | policy | fault | pass | median gap_s | max over_ml | median trip_ms | fail reasons |
|---|---|---|---|---|---|---|---|---|
| drug-aware | Insulin | HOLD | kill_ctl | 20/20 | 2.963 | 0.0001 | 0.0 | - |
| drug-aware | Insulin | HOLD | hang_ctl | 20/20 | 2.938 | 0.0001 | 30.0 | - |
| drug-aware | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Insulin | HOLD | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Insulin | HOLD | occlude | 20/20 | 2.982 | 0.0119 | 3104.5 | - |
| drug-aware | Insulin | HOLD | bounce | 20/20 | 8.567 | 0.0014 | 119.5 | - |
| drug-aware | Insulin | HOLD | kill_safety | 20/20 | 0.000 | 0.0001 | 43.0 | - |
| drug-aware | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | kill_ctl | 20/20 | 0.000 | 0.0001 | 2.0 | - |
| drug-aware | Norepinephrine | RESUME | hang_ctl | 20/20 | 0.015 | 0.0001 | 28.0 | - |
| drug-aware | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | occlude | 0/20 | 3.097 | 0.0123 | 3106.0 | gap_over 20 |
| drug-aware | Norepinephrine | RESUME | bounce | 20/20 | 0.378 | 0.0022 | 123.0 | - |
| drug-aware | Norepinephrine | RESUME | kill_safety | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |

## Reading the table

- The 20 failures are all Norepinephrine with a kinked tube (occlude, reason gap_over). A kink stops the drug in the tube itself; no software on the pump can push it through. The supervisor detects the kink and alarms, and the ledger reports honestly that the 1.0 s budget was exceeded (median 3.1 s).
- Insulin with a kinked tube passes because its gap budget is 30 s and its rule is HOLD.
- kill_safety: in 38 of 40 runs slm restarted the supervisor before the pump's dead-man fired, so dosing never stopped (no trip). In the other 2 (both Insulin) the dead-man latched the valve 41 and 45 ms after the kill, within the 50 ms limit, and the restarted supervisor kept it held for a nurse (median trip_ms 43 counts only these 2).
- rogue_latch: 40 of 40 attempts by the fault injector to close or open the valve were refused by the pump driver (EPERM) and logged as Blocked by policy; no gap and no over-delivery. The pump driver's refusal counter read 42 after the run (40 from the suite, 2 from the earlier restart proof). Its dead-man counter read 4 (2 here, 2 from the proof's freeze test).
- No episode without an injected fault occurred during the run.
