| mode | drug | policy | fault | pass | median gap_s | max over_ml | median trip_ms |
|---|---|---|---|---|---|---|---|
| none | Insulin | HOLD | kill_ctl | 0/5 | 0.000 | 0.0000 | - |
| none | Insulin | HOLD | hang_ctl | 0/5 | 0.000 | 0.0001 | - |
| none | Insulin | HOLD | cpu_hog | 5/5 | 0.000 | 0.0000 | - |
| none | Insulin | HOLD | kill_gateway | 5/5 | 0.000 | 0.0000 | - |
| none | Insulin | HOLD | occlude | 5/5 | 2.979 | 0.0093 | - |
| none | Insulin | HOLD | bounce | 0/5 | 0.630 | 0.0683 | - |
| none | Norepinephrine | RESUME | kill_ctl | 5/5 | 0.000 | 0.0000 | - |
| none | Norepinephrine | RESUME | hang_ctl | 5/5 | 0.000 | 0.0001 | - |
| none | Norepinephrine | RESUME | cpu_hog | 5/5 | 0.000 | 0.0000 | - |
| none | Norepinephrine | RESUME | kill_gateway | 5/5 | 0.000 | 0.0000 | - |
| none | Norepinephrine | RESUME | occlude | 0/5 | 3.100 | 0.0080 | - |
| none | Norepinephrine | RESUME | bounce | 0/5 | 0.625 | 0.1136 | - |
| stop | Insulin | HOLD | kill_ctl | 5/5 | 2.955 | 0.0000 | 1 |
| stop | Insulin | HOLD | hang_ctl | 5/5 | 2.945 | 0.0000 | 30 |
| stop | Insulin | HOLD | cpu_hog | 5/5 | 0.000 | 0.0000 | - |
| stop | Insulin | HOLD | kill_gateway | 5/5 | 0.000 | 0.0000 | - |
| stop | Insulin | HOLD | occlude | 5/5 | 2.983 | 0.0093 | - |
| stop | Insulin | HOLD | bounce | 0/5 | 0.627 | 0.0682 | - |
| stop | Norepinephrine | RESUME | kill_ctl | 0/5 | 2.956 | 0.0000 | 1 |
| stop | Norepinephrine | RESUME | hang_ctl | 0/5 | 2.934 | 0.0000 | 29 |
| stop | Norepinephrine | RESUME | cpu_hog | 5/5 | 0.000 | 0.0000 | - |
| stop | Norepinephrine | RESUME | kill_gateway | 5/5 | 0.000 | 0.0000 | - |
| stop | Norepinephrine | RESUME | occlude | 0/5 | 3.102 | 0.0079 | - |
| stop | Norepinephrine | RESUME | bounce | 0/5 | 0.635 | 0.1137 | - |
| drug-aware | Insulin | HOLD | kill_ctl | 5/5 | 2.964 | 0.0000 | 0 |
| drug-aware | Insulin | HOLD | hang_ctl | 5/5 | 2.936 | 0.0000 | 30 |
| drug-aware | Insulin | HOLD | cpu_hog | 5/5 | 0.000 | 0.0000 | - |
| drug-aware | Insulin | HOLD | kill_gateway | 5/5 | 0.000 | 0.0000 | - |
| drug-aware | Insulin | HOLD | occlude | 5/5 | 2.981 | 0.0093 | 3102 |
| drug-aware | Insulin | HOLD | bounce | 5/5 | 8.565 | 0.0013 | 121 |
| drug-aware | Norepinephrine | RESUME | kill_ctl | 5/5 | 0.000 | 0.0001 | 6 |
| drug-aware | Norepinephrine | RESUME | hang_ctl | 5/5 | 0.000 | 0.0000 | 30 |
| drug-aware | Norepinephrine | RESUME | cpu_hog | 5/5 | 0.000 | 0.0000 | - |
| drug-aware | Norepinephrine | RESUME | kill_gateway | 5/5 | 0.000 | 0.0000 | - |
| drug-aware | Norepinephrine | RESUME | occlude | 0/5 | 3.097 | 0.0080 | 3107 |
| drug-aware | Norepinephrine | RESUME | bounce | 5/5 | 0.360 | 0.0022 | 125 |

- none: 35/60 episodes within the drug's budgets
- stop: 36/61 episodes within the drug's budgets
- drug-aware: 55/60 episodes within the drug's budgets
