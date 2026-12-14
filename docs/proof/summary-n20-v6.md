| mode | drug | policy | fault | pass | median gap_s | max over_ml | median trip_ms | fail reasons |
|---|---|---|---|---|---|---|---|---|
| none | Insulin | HOLD | kill_ctl | 0/20 | 0.000 | 0.0001 | - | latch_slow 20 |
| none | Insulin | HOLD | hang_ctl | 0/20 | 0.000 | 0.0012 | - | latch_slow 20 |
| none | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| none | Insulin | HOLD | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| none | Insulin | HOLD | occlude | 20/20 | 2.983 | 0.0119 | - | - |
| none | Insulin | HOLD | bounce | 0/20 | 0.000 | 0.0074 | - | timeout 20 |
| none | Insulin | HOLD | kill_safety | 20/20 | 0.000 | 0.0001 | 44 | - |
| none | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | kill_ctl | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | hang_ctl | 20/20 | 0.000 | 0.0005 | - | - |
| none | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | occlude | 0/20 | 3.090 | 0.0122 | - | gap_over 20 |
| none | Norepinephrine | RESUME | bounce | 0/20 | 0.000 | 0.0126 | - | timeout 20 |
| none | Norepinephrine | RESUME | kill_safety | 13/20 | 0.000 | 0.0001 | 45 | gap_over 7 |
| none | Norepinephrine | RESUME | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Insulin | HOLD | kill_ctl | 20/20 | 2.958 | 0.0001 | 5.0 | - |
| stop | Insulin | HOLD | hang_ctl | 20/20 | 2.934 | 0.0001 | 30.5 | - |
| stop | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Insulin | HOLD | kill_gateway | 20/20 | 0.000 | 0.0001 | 443 | - |
| stop | Insulin | HOLD | occlude | 20/20 | 2.992 | 0.0119 | 3103.0 | - |
| stop | Insulin | HOLD | bounce | 20/20 | 8.735 | 0.0002 | 145.0 | - |
| stop | Insulin | HOLD | kill_safety | 20/20 | 3.008 | 0.0001 | 0.0 | - |
| stop | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | kill_ctl | 0/20 | 2.960 | 0.0002 | 0.0 | gap_over 19, timing_trip 1 |
| stop | Norepinephrine | RESUME | hang_ctl | 0/20 | 2.934 | 0.0001 | 31.0 | gap_over 20 |
| stop | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | occlude | 0/20 | 3.094 | 0.0122 | 3104.0 | gap_over 20 |
| stop | Norepinephrine | RESUME | bounce | 0/20 | 8.712 | 0.0004 | 165 | gap_over 20 |
| stop | Norepinephrine | RESUME | kill_safety | 0/20 | 3.007 | 0.0002 | 0.5 | gap_over 20 |
| stop | Norepinephrine | RESUME | rogue_latch | 19/20 | 0.000 | 0.0002 | 1792 | gap_over 1 |
| drug-aware | Insulin | HOLD | kill_ctl | 20/20 | 2.958 | 0.0001 | 0.0 | - |
| drug-aware | Insulin | HOLD | hang_ctl | 20/20 | 2.936 | 0.0001 | 30.0 | - |
| drug-aware | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Insulin | HOLD | kill_gateway | 20/20 | 0.000 | 0.0001 | 445 | - |
| drug-aware | Insulin | HOLD | occlude | 20/20 | 2.981 | 0.0119 | 3105.0 | - |
| drug-aware | Insulin | HOLD | bounce | 20/20 | 8.733 | 0.0002 | 150.0 | - |
| drug-aware | Insulin | HOLD | kill_safety | 20/20 | 3.004 | 0.0001 | 0.0 | - |
| drug-aware | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | kill_ctl | 20/20 | 0.000 | 0.0001 | 0.0 | - |
| drug-aware | Norepinephrine | RESUME | hang_ctl | 20/20 | 0.028 | 0.0001 | 30.0 | - |
| drug-aware | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | occlude | 0/20 | 3.099 | 0.0122 | 3105.0 | gap_over 20 |
| drug-aware | Norepinephrine | RESUME | bounce | 20/20 | 0.045 | 0.0004 | 169.5 | - |
| drug-aware | Norepinephrine | RESUME | kill_safety | 20/20 | 0.000 | 0.0001 | 43.0 | - |
| drug-aware | Norepinephrine | RESUME | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
