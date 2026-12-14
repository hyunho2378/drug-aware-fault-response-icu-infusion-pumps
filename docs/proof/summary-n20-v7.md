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
| none | Norepinephrine | RESUME | hang_ctl | 20/20 | 0.000 | 0.0011 | - | - |
| none | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | occlude | 0/20 | 3.095 | 0.0122 | - | gap_over 20 |
| none | Norepinephrine | RESUME | bounce | 20/20 | 0.000 | 0.0126 | - | - |
| none | Norepinephrine | RESUME | kill_safety | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Insulin | HOLD | kill_ctl | 20/20 | 2.965 | 0.0001 | 0.0 | - |
| stop | Insulin | HOLD | hang_ctl | 20/20 | 2.937 | 0.0001 | 30.0 | - |
| stop | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Insulin | HOLD | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Insulin | HOLD | occlude | 20/20 | 2.985 | 0.0119 | 3103.5 | - |
| stop | Insulin | HOLD | bounce | 20/20 | 2.728 | 0.0002 | 145.5 | - |
| stop | Insulin | HOLD | kill_safety | 20/20 | 3.009 | 0.0001 | 0.0 | - |
| stop | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | kill_ctl | 0/20 | 2.967 | 0.0002 | 0.0 | gap_over 20 |
| stop | Norepinephrine | RESUME | hang_ctl | 0/20 | 2.939 | 0.0002 | 30.0 | gap_over 20 |
| stop | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | occlude | 0/20 | 3.093 | 0.0122 | 3104.0 | gap_over 20 |
| stop | Norepinephrine | RESUME | bounce | 0/20 | 2.713 | 0.0005 | 163.0 | gap_over 19, timing_trip 1 |
| stop | Norepinephrine | RESUME | kill_safety | 0/20 | 3.007 | 0.0002 | 0.0 | gap_over 20 |
| stop | Norepinephrine | RESUME | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Insulin | HOLD | kill_ctl | 20/20 | 2.966 | 0.0001 | 1.0 | - |
| drug-aware | Insulin | HOLD | hang_ctl | 20/20 | 2.935 | 0.0001 | 31.0 | - |
| drug-aware | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Insulin | HOLD | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Insulin | HOLD | occlude | 20/20 | 2.982 | 0.0120 | 3102.5 | - |
| drug-aware | Insulin | HOLD | bounce | 20/20 | 2.737 | 0.0002 | 145.5 | - |
| drug-aware | Insulin | HOLD | kill_safety | 20/20 | 3.010 | 0.0001 | 0.0 | - |
| drug-aware | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0000 | - | - |
| drug-aware | Norepinephrine | RESUME | kill_ctl | 20/20 | 0.005 | 0.0001 | 5.0 | - |
| drug-aware | Norepinephrine | RESUME | hang_ctl | 20/20 | 0.010 | 0.0001 | 31.5 | - |
| drug-aware | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | occlude | 0/20 | 3.093 | 0.0122 | 3101.0 | gap_over 20 |
| drug-aware | Norepinephrine | RESUME | bounce | 20/20 | 0.050 | 0.0003 | 160.0 | - |
| drug-aware | Norepinephrine | RESUME | kill_safety | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
