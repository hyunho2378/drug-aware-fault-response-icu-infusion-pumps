# N=20 fault experiment (v3 code, 2026-12-13T04:29:36Z)

QEMU TCG emulation of QNX 8.0 aarch64le. Our own software clocks only; see README.md.

| mode | drug | policy | fault | pass | median gap_s | max over_ml | median trip_ms |
|---|---|---|---|---|---|---|---|
| none | Insulin | HOLD | kill_ctl | 0/20 | 0.000 | 0.0001 | - |
| none | Insulin | HOLD | hang_ctl | 0/20 | 0.000 | 0.0012 | - |
| none | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - |
| none | Insulin | HOLD | kill_gateway | 20/20 | 0.000 | 0.0001 | - |
| none | Insulin | HOLD | occlude | 20/20 | 2.982 | 0.0119 | - |
| none | Insulin | HOLD | bounce | 0/20 | 0.625 | 0.0681 | - |
| none | Norepinephrine | RESUME | kill_ctl | 20/20 | 0.000 | 0.0001 | - |
| none | Norepinephrine | RESUME | hang_ctl | 20/20 | 0.000 | 0.0013 | - |
| none | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - |
| none | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - |
| none | Norepinephrine | RESUME | occlude | 0/20 | 3.099 | 0.0122 | - |
| none | Norepinephrine | RESUME | bounce | 0/20 | 0.629 | 0.1138 | - |
| stop | Insulin | HOLD | kill_ctl | 20/20 | 2.960 | 0.0001 | 2.0 |
| stop | Insulin | HOLD | hang_ctl | 20/20 | 2.929 | 0.0002 | 30.0 |
| stop | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - |
| stop | Insulin | HOLD | kill_gateway | 20/20 | 0.000 | 0.0001 | - |
| stop | Insulin | HOLD | occlude | 19/19 | 2.983 | 0.0119 | - |
| stop | Insulin | HOLD | bounce | 1/20 | 0.626 | 0.0684 | 6199 |
| stop | Norepinephrine | RESUME | kill_ctl | 0/20 | 2.960 | 0.0002 | 0.0 |
| stop | Norepinephrine | RESUME | hang_ctl | 0/20 | 2.929 | 0.0002 | 30.5 |
| stop | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - |
| stop | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - |
| stop | Norepinephrine | RESUME | occlude | 0/20 | 3.102 | 0.0122 | 4016 |
| stop | Norepinephrine | RESUME | bounce | 0/19 | 0.627 | 0.1137 | 1909 |
| drug-aware | Insulin | HOLD | kill_ctl | 20/20 | 2.960 | 0.0001 | 0.0 |
| drug-aware | Insulin | HOLD | hang_ctl | 20/20 | 2.933 | 0.0001 | 29.0 |
| drug-aware | Insulin | HOLD | cpu_hog | 20/20 | 0.000 | 0.0001 | - |
| drug-aware | Insulin | HOLD | kill_gateway | 20/20 | 0.000 | 0.0001 | - |
| drug-aware | Insulin | HOLD | occlude | 18/20 | 2.984 | 0.0119 | 3104.0 |
| drug-aware | Insulin | HOLD | bounce | 20/20 | 8.566 | 0.0014 | 117.5 |
| drug-aware | Norepinephrine | RESUME | kill_ctl | 20/20 | 0.000 | 0.0001 | 0.0 |
| drug-aware | Norepinephrine | RESUME | hang_ctl | 19/19 | 0.000 | 0.0001 | 30 |
| drug-aware | Norepinephrine | RESUME | cpu_hog | 20/20 | 0.000 | 0.0001 | - |
| drug-aware | Norepinephrine | RESUME | kill_gateway | 20/20 | 0.000 | 0.0001 | - |
| drug-aware | Norepinephrine | RESUME | occlude | 0/19 | 3.099 | 0.0122 | 3103 |
| drug-aware | Norepinephrine | RESUME | bounce | 20/20 | 0.369 | 0.0023 | 124.0 |

Episodes without an injected fault (spontaneous watchdog or rate-cap trips): 4
- mode stop, Norepinephrine, gap 10.002 s, over 0.0000 mL, pass 0
- mode stop, Insulin, gap 5.540 s, over 0.0001 mL, pass 1
- mode drug-aware, Norepinephrine, gap 0.041 s, over 0.0002 mL, pass 1
- mode drug-aware, Norepinephrine, gap 3.120 s, over 0.0122 mL, pass 0
