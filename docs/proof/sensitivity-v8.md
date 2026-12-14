| Mode | Fault | Runs | Median gap s | gap <= 1 s | gap <= 5 s | gap <= 15 s | gap <= 30 s | gap <= 60 s |
|---|---|---|---|---|---|---|---|---|
| None | kill_ctl | 20 | 0.000 | 20/20 | 20/20 | 20/20 | 20/20 | 20/20 |
| None | hang_ctl | 20 | 0.000 | 20/20 | 20/20 | 20/20 | 20/20 | 20/20 |
| Stop | kill_ctl | 20 | 2.962 | 0/20 | 20/20 | 20/20 | 20/20 | 20/20 |
| Stop | hang_ctl | 20 | 2.934 | 0/20 | 20/20 | 20/20 | 20/20 | 20/20 |
| Drug-aware | kill_ctl | 20 | 0.000 | 20/20 | 20/20 | 20/20 | 20/20 | 20/20 |
| Drug-aware | hang_ctl | 20 | 0.014 | 20/20 | 20/20 | 20/20 | 20/20 | 20/20 |

| Stop mode, nurse response | Median gap s (kill_ctl) | Pass at 1 s budget |
|---|---|---|
| 3.0 s | 3.00 | 0/20 |
| 7.5 s | 7.50 | 0/20 |
| 17.5 s | 17.50 | 0/20 |
| 444.0 s | 444.00 | 0/20 |

Stop mode, norepinephrine, kill_ctl and hang_ctl pooled (40 runs). Cell = runs inside the gap budget.

| Gap budget | nurse 3 s | nurse 7.5 s | nurse 17.5 s | nurse 60 s | nurse 444 s |
|---|---|---|---|---|---|
| 1 s | 0/40 | 0/40 | 0/40 | 0/40 | 0/40 |
| 5 s | 40/40 | 0/40 | 0/40 | 0/40 | 0/40 |
| 15 s | 40/40 | 40/40 | 0/40 | 0/40 | 0/40 |
| 30 s | 40/40 | 40/40 | 40/40 | 0/40 | 0/40 |
| 60 s | 40/40 | 40/40 | 40/40 | 40/40 | 0/40 |
