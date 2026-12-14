| mode | drug | policy | fault | pass | median gap_s | max over_ml | median trip_ms | fail reasons |
|---|---|---|---|---|---|---|---|---|
| none | Insulin | HOLD | kill_ctl | 0/20 | 0.000 | 0.0001 | - | latch_slow 20 |
| none | Insulin | HOLD | hang_ctl | 0/20 | 0.000 | 0.0010 | - | latch_slow 20 |
| none | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| none | Insulin | HOLD | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| none | Insulin | HOLD | occlude | 20/20 | 2.982 | 0.0119 | - | - |
| none | Insulin | HOLD | bounce | 20/20 | 0.000 | 0.0076 | - | - |
| none | Insulin | HOLD | kill_safety | 0/20 | 0.000 | 0.0001 | - | latch_slow 20 |
| none | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | kill_ctl | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | hang_ctl | 20/20 | 0.000 | 0.0009 | - | - |
| none | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | occlude | 0/20 | 3.083 | 0.0122 | - | gap_over 20 |
| none | Norepinephrine | RESUME | bounce | 20/20 | 0.000 | 0.0125 | - | - |
| none | Norepinephrine | RESUME | kill_safety | 20/20 | 0.000 | 0.0001 | - | - |
| none | Norepinephrine | RESUME | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Insulin | HOLD | kill_ctl | 20/20 | 2.968 | 0.0001 | 5.0 | - |
| stop | Insulin | HOLD | hang_ctl | 18/19 | 2.937 | 0.0001 | 34 | timing_trip 1 |
| stop | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Insulin | HOLD | kill_gateway | 19/19 | 0.000 | 0.0001 | - | - |
| stop | Insulin | HOLD | occlude | 20/20 | 2.982 | 0.0119 | 3106.0 | - |
| stop | Insulin | HOLD | bounce | 20/20 | 2.731 | 0.0003 | 155.0 | - |
| stop | Insulin | HOLD | kill_safety | 20/20 | 3.006 | 0.0002 | 0.0 | - |
| stop | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | kill_ctl | 0/20 | 2.962 | 0.0001 | 5.5 | gap_over 20 |
| stop | Norepinephrine | RESUME | hang_ctl | 0/20 | 2.934 | 0.0002 | 35.5 | gap_over 20 |
| stop | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| stop | Norepinephrine | RESUME | occlude | 0/20 | 3.100 | 0.0122 | 3106.5 | gap_over 20 |
| stop | Norepinephrine | RESUME | bounce | 0/19 | 2.711 | 0.0004 | 174 | gap_over 19 |
| stop | Norepinephrine | RESUME | kill_safety | 0/20 | 3.011 | 0.0001 | 0.0 | gap_over 20 |
| stop | Norepinephrine | RESUME | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Insulin | HOLD | kill_ctl | 20/20 | 2.970 | 0.0001 | 4.0 | - |
| drug-aware | Insulin | HOLD | hang_ctl | 20/20 | 2.934 | 0.0001 | 34.5 | - |
| drug-aware | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Insulin | HOLD | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Insulin | HOLD | occlude | 17/19 | 2.982 | 0.0119 | 3108 | timing_trip 2 |
| drug-aware | Insulin | HOLD | bounce | 20/20 | 2.729 | 0.0003 | 154.5 | - |
| drug-aware | Insulin | HOLD | kill_safety | 20/20 | 3.005 | 0.0001 | 1.0 | - |
| drug-aware | Insulin | HOLD | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | kill_ctl | 20/20 | 0.000 | 0.0001 | 5.0 | - |
| drug-aware | Norepinephrine | RESUME | hang_ctl | 20/20 | 0.014 | 0.0001 | 33.5 | - |
| drug-aware | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - | - |
| drug-aware | Norepinephrine | RESUME | occlude | 0/20 | 3.082 | 0.0122 | 3107.5 | gap_over 20 |
| drug-aware | Norepinephrine | RESUME | bounce | 20/20 | 0.046 | 0.0004 | 170.0 | - |
| drug-aware | Norepinephrine | RESUME | kill_safety | 20/20 | 0.000 | 0.0001 | 46 | - |
| drug-aware | Norepinephrine | RESUME | rogue_latch | 20/20 | 0.000 | 0.0001 | - | - |

Episodes without an injected fault (spontaneous watchdog or rate-cap trips): 4
- mode stop, Norepinephrine, gap 3.087 s, over 0.0001 mL, pass 0, reason timing_trip
- mode stop, Insulin, gap 3.655 s, over 0.0001 mL, pass 1, reason -
- mode stop, Insulin, gap 3.738 s, over 0.0001 mL, pass 1, reason -
- mode drug-aware, Insulin, gap 4.253 s, over 0.0001 mL, pass 1, reason -
