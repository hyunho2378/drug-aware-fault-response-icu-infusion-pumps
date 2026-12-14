| mode | drug | policy | fault | pass | median gap_s | max over_ml | median trip_ms | fail reasons |
|---|---|---|---|---|---|---|---|---|
| none | Insulin | HOLD | kill_ctl | 0/20 | 0.000 | 0.0001 | - | latch_slow 20 |
| none | Insulin | HOLD | hang_ctl | 0/20 | 0.000 | 0.0011 | - | latch_slow 20 |
| none | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| none | Insulin | HOLD | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| none | Insulin | HOLD | occlude | 20/20 | 2.982 | 0.0120 | - | - |
| none | Insulin | HOLD | bounce | 20/20 | 0.000 | 0.0077 | - | - |
| none | Insulin | HOLD | kill_safety | 0/20 | 0.000 | 0.0001 | - | latch_slow 20 |
| none | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | kill_ctl | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | hang_ctl | 20/20 | 0.000 | 0.0010 | - | - |
| none | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | occlude | 0/20 | 3.099 | 0.0122 | - | gap_over 20 |
| none | Norepinephrine | RESUME | bounce | 20/20 | 0.000 | 0.0126 | - | - |
| none | Norepinephrine | RESUME | kill_safety | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Insulin | HOLD | kill_ctl | 19/19 | 2.964 | 0.0001 | 0 | - |
| stop | Insulin | HOLD | hang_ctl | 19/19 | 2.933 | 0.0001 | 31 | - |
| stop | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Insulin | HOLD | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Insulin | HOLD | occlude | 20/20 | 2.983 | 0.0119 | 3104.0 | - |
| stop | Insulin | HOLD | bounce | 20/20 | 2.729 | 0.0002 | 146.0 | - |
| stop | Insulin | HOLD | kill_safety | 20/20 | 3.006 | 0.0001 | 0.0 | - |
| stop | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | kill_ctl | 0/20 | 2.966 | 0.0001 | 3.5 | gap_over 20 |
| stop | Norepinephrine | RESUME | hang_ctl | 0/20 | 2.933 | 0.0001 | 30.0 | gap_over 20 |
| stop | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | occlude | 0/20 | 3.101 | 0.0123 | 3105.0 | gap_over 20 |
| stop | Norepinephrine | RESUME | bounce | 0/19 | 2.713 | 0.0004 | 165 | gap_over 19 |
| stop | Norepinephrine | RESUME | kill_safety | 0/20 | 3.002 | 0.0001 | 0.0 | gap_over 20 |
| stop | Norepinephrine | RESUME | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Insulin | HOLD | kill_ctl | 20/20 | 2.969 | 0.0001 | 5.0 | - |
| drug-aware | Insulin | HOLD | hang_ctl | 20/20 | 2.939 | 0.0001 | 30.0 | - |
| drug-aware | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Insulin | HOLD | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Insulin | HOLD | occlude | 20/20 | 2.982 | 0.0119 | 3104.0 | - |
| drug-aware | Insulin | HOLD | bounce | 20/20 | 2.732 | 0.0003 | 147.0 | - |
| drug-aware | Insulin | HOLD | kill_safety | 20/20 | 3.001 | 0.0001 | 0.0 | - |
| drug-aware | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | kill_ctl | 20/20 | 0.000 | 0.0001 | 0.0 | - |
| drug-aware | Norepinephrine | RESUME | hang_ctl | 20/20 | 0.000 | 0.0001 | 30.0 | - |
| drug-aware | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | occlude | 0/20 | 3.099 | 0.0122 | 3104.5 | gap_over 20 |
| drug-aware | Norepinephrine | RESUME | bounce | 20/20 | 0.050 | 0.0004 | 164.0 | - |
| drug-aware | Norepinephrine | RESUME | kill_safety | 20/20 | 0.000 | 0.0001 | 45 | - |
| drug-aware | Norepinephrine | RESUME | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |

Episodes without an injected fault (spontaneous watchdog or rate-cap trips): 3
- mode stop, Norepinephrine, gap 4.203 s, over 0.0001 mL, pass 0, reason timing_trip
- mode stop, Insulin, gap 5.068 s, over 0.0002 mL, pass 1, reason -
- mode stop, Insulin, gap 4.901 s, over 0.0001 mL, pass 1, reason -
