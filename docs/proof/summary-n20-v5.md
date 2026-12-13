| mode | drug | policy | fault | pass | median gap_s | max over_ml | median trip_ms | fail reasons |
|---|---|---|---|---|---|---|---|---|
| none | Insulin | HOLD | kill_ctl | 0/19 | 0.000 | 0.0001 | - | latch_slow 19 |
| none | Insulin | HOLD | hang_ctl | 0/20 | 0.000 | 0.0010 | - | latch_slow 20 |
| none | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| none | Insulin | HOLD | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| none | Insulin | HOLD | occlude | 20/20 | 2.983 | 0.0119 | - | - |
| none | Insulin | HOLD | bounce | 0/20 | 0.630 | 0.0683 | - | over_over 20 |
| none | Insulin | HOLD | kill_safety | 20/20 | 0.000 | 0.0001 | 44.0 | - |
| none | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0000 | - | - |
| none | Norepinephrine | RESUME | kill_ctl | 19/19 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | hang_ctl | 20/20 | 0.000 | 0.0015 | - | - |
| none | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | occlude | 0/20 | 3.096 | 0.0122 | - | gap_over 20 |
| none | Norepinephrine | RESUME | bounce | 0/20 | 0.625 | 0.1134 | - | over_over 20 |
| none | Norepinephrine | RESUME | kill_safety | 16/20 | 0.000 | 0.0002 | 45.0 | gap_over 4 |
| none | Norepinephrine | RESUME | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Insulin | HOLD | kill_ctl | 20/20 | 2.968 | 0.0001 | 0.0 | - |
| stop | Insulin | HOLD | hang_ctl | 20/20 | 2.932 | 0.0001 | 30.0 | - |
| stop | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Insulin | HOLD | kill_gateway | 19/19 | 0.000 | 0.0001 | 729 | - |
| stop | Insulin | HOLD | occlude | 20/20 | 2.984 | 0.0120 | - | - |
| stop | Insulin | HOLD | bounce | 0/20 | 0.625 | 0.0682 | - | over_over 20 |
| stop | Insulin | HOLD | kill_safety | 20/20 | 3.002 | 0.0001 | 1.0 | - |
| stop | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | kill_ctl | 0/20 | 2.959 | 0.0002 | 2.0 | gap_over 20 |
| stop | Norepinephrine | RESUME | hang_ctl | 0/20 | 2.934 | 0.0002 | 30.0 | gap_over 20 |
| stop | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | occlude | 0/20 | 3.093 | 0.0123 | - | gap_over 20 |
| stop | Norepinephrine | RESUME | bounce | 0/20 | 0.625 | 0.1132 | - | over_over 20 |
| stop | Norepinephrine | RESUME | kill_safety | 0/20 | 3.003 | 0.0002 | 1.0 | gap_over 20 |
| stop | Norepinephrine | RESUME | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Insulin | HOLD | kill_ctl | 20/20 | 2.960 | 0.0001 | 0.0 | - |
| drug-aware | Insulin | HOLD | hang_ctl | 20/20 | 2.930 | 0.0001 | 30.0 | - |
| drug-aware | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Insulin | HOLD | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Insulin | HOLD | occlude | 20/20 | 2.984 | 0.0119 | 3104.5 | - |
| drug-aware | Insulin | HOLD | bounce | 20/20 | 8.567 | 0.0014 | 120.0 | - |
| drug-aware | Insulin | HOLD | kill_safety | 20/20 | 3.001 | 0.0001 | 1.0 | - |
| drug-aware | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | kill_ctl | 20/20 | 0.000 | 0.0001 | 0.0 | - |
| drug-aware | Norepinephrine | RESUME | hang_ctl | 20/20 | 0.009 | 0.0001 | 30.0 | - |
| drug-aware | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | occlude | 0/20 | 3.096 | 0.0123 | 3104.5 | gap_over 20 |
| drug-aware | Norepinephrine | RESUME | bounce | 20/20 | 0.385 | 0.0023 | 121.0 | - |
| drug-aware | Norepinephrine | RESUME | kill_safety | 20/20 | 0.000 | 0.0001 | 41 | - |
| drug-aware | Norepinephrine | RESUME | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |

Episodes without an injected fault (spontaneous watchdog or rate-cap trips): 3
- mode none, Insulin, gap 3.743 s, over 0.0001 mL, pass 1, reason -
- mode stop, Insulin, gap 3.143 s, over 0.0000 mL, pass 1, reason -
- mode stop, Insulin, gap 9.912 s, over 0.0000 mL, pass 1, reason -
