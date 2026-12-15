| mode | drug | policy | fault | pass | median gap_s | max over_ml | median trip_ms | fail reasons |
|---|---|---|---|---|---|---|---|---|
| none | Insulin | HOLD | kill_ctl | 0/20 | 0.000 | 0.0001 | - | latch_slow 20 |
| none | Insulin | HOLD | hang_ctl | 0/20 | 0.000 | 0.0001 | - | latch_slow 20 |
| none | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| none | Insulin | HOLD | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| none | Insulin | HOLD | occlude | 20/20 | 2.981 | 0.0119 | - | - |
| none | Insulin | HOLD | bounce | 20/20 | 0.000 | 0.0074 | - | - |
| none | Insulin | HOLD | kill_safety | 0/20 | 0.000 | 0.0001 | - | latch_slow 20 |
| none | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | kill_ctl | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | hang_ctl | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | occlude | 0/20 | 3.083 | 0.0123 | - | gap_over 20 |
| none | Norepinephrine | RESUME | bounce | 20/20 | 0.000 | 0.0123 | - | - |
| none | Norepinephrine | RESUME | kill_safety | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Insulin | HOLD | kill_ctl | 20/20 | 2.970 | 0.0001 | 4.5 | - |
| stop | Insulin | HOLD | hang_ctl | 19/19 | 2.951 | 0.0001 | 33 | - |
| stop | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Insulin | HOLD | kill_gateway | 18/19 | 0.000 | 0.0001 | 467 | timing_trip 1 |
| stop | Insulin | HOLD | occlude | 20/20 | 2.985 | 0.0119 | 3109.5 | - |
| stop | Insulin | HOLD | bounce | 20/20 | 2.742 | 0.0002 | 150.5 | - |
| stop | Insulin | HOLD | kill_safety | 20/20 | 3.021 | 0.0001 | 0.5 | - |
| stop | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | kill_ctl | 0/19 | 2.973 | 0.0002 | 4 | gap_over 19 |
| stop | Norepinephrine | RESUME | hang_ctl | 0/20 | 2.939 | 0.0002 | 33.0 | gap_over 20 |
| stop | Norepinephrine | RESUME | cpu_hog | 19/19 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | occlude | 0/20 | 3.108 | 0.0122 | 3108.0 | gap_over 19, timing_trip 1 |
| stop | Norepinephrine | RESUME | bounce | 0/20 | 2.720 | 0.0004 | 167.5 | gap_over 18, timing_trip 2 |
| stop | Norepinephrine | RESUME | kill_safety | 0/20 | 3.016 | 0.0001 | 1.0 | gap_over 20 |
| stop | Norepinephrine | RESUME | rogue_latch | 19/20 | 0.000 | 0.0001 | 2043 | gap_over 1 |
| drug-aware | Insulin | HOLD | kill_ctl | 20/20 | 2.974 | 0.0001 | 4.0 | - |
| drug-aware | Insulin | HOLD | hang_ctl | 20/20 | 2.949 | 0.0001 | 35.0 | - |
| drug-aware | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Insulin | HOLD | kill_gateway | 19/19 | 0.000 | 0.0001 | - | - |
| drug-aware | Insulin | HOLD | occlude | 19/20 | 2.984 | 0.0120 | 3109.0 | timing_trip 1 |
| drug-aware | Insulin | HOLD | bounce | 19/19 | 2.733 | 0.0003 | 159 | - |
| drug-aware | Insulin | HOLD | kill_safety | 20/20 | 3.008 | 0.0001 | 1.0 | - |
| drug-aware | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | kill_ctl | 20/20 | 0.007 | 0.0001 | 6.0 | - |
| drug-aware | Norepinephrine | RESUME | hang_ctl | 20/20 | 0.009 | 0.0001 | 34.0 | - |
| drug-aware | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | occlude | 0/20 | 3.106 | 0.0122 | 3109.0 | gap_over 20 |
| drug-aware | Norepinephrine | RESUME | bounce | 20/20 | 0.051 | 0.0003 | 170.5 | - |
| drug-aware | Norepinephrine | RESUME | kill_safety | 20/20 | 0.000 | 0.0001 | 191 | - |
| drug-aware | Norepinephrine | RESUME | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |

Episodes without an injected fault (spontaneous watchdog or rate-cap trips): 7
- mode stop, Norepinephrine, gap 5.257 s, over 0.0001 mL, pass 0, reason timing_trip
- mode stop, Norepinephrine, gap 4.584 s, over 0.0001 mL, pass 0, reason timing_trip
- mode stop, Insulin, gap 4.480 s, over 0.0001 mL, pass 0, reason timing_trip
- mode stop, Insulin, gap 3.154 s, over 0.0001 mL, pass 0, reason timing_trip
- mode drug-aware, Norepinephrine, gap 0.101 s, over 0.0001 mL, pass 0, reason timing_trip
- mode drug-aware, Insulin, gap 3.831 s, over 0.0001 mL, pass 0, reason timing_trip
- mode drug-aware, Insulin, gap 3.901 s, over 0.0001 mL, pass 0, reason timing_trip
