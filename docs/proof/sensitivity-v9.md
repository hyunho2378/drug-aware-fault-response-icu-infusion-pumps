| Mode | Fault | Runs | Median gap s | gap <= 1 s | gap <= 5 s | gap <= 15 s | gap <= 30 s | gap <= 60 s |
|---|---|---|---|---|---|---|---|---|
| None | kill_ctl | 20 | 0.000 | 20/20 | 20/20 | 20/20 | 20/20 | 20/20 |
| None | hang_ctl | 20 | 0.000 | 20/20 | 20/20 | 20/20 | 20/20 | 20/20 |
| Stop | kill_ctl | 19 | 2.973 | 0/19 | 19/19 | 19/19 | 19/19 | 19/19 |
| Stop | hang_ctl | 20 | 2.939 | 0/20 | 20/20 | 20/20 | 20/20 | 20/20 |
| Drug-aware | kill_ctl | 20 | 0.007 | 20/20 | 20/20 | 20/20 | 20/20 | 20/20 |
| Drug-aware | hang_ctl | 20 | 0.009 | 20/20 | 20/20 | 20/20 | 20/20 | 20/20 |

| Stop mode, nurse response | Median gap s (kill_ctl) | Pass at 1 s budget |
|---|---|---|
| 3.0 s | 2.97 | 0/19 |
| 7.5 s | 7.47 | 0/19 |
| 17.5 s | 17.47 | 0/19 |
| 444.0 s | 443.97 | 0/19 |

Stop mode, norepinephrine, kill_ctl and hang_ctl pooled (39 runs). Cell = runs inside the gap budget.

| Gap budget | nurse 3 s | nurse 7.5 s | nurse 17.5 s | nurse 60 s | nurse 444 s |
|---|---|---|---|---|---|
| 1 s | 0/39 | 0/39 | 0/39 | 0/39 | 0/39 |
| 5 s | 39/39 | 0/39 | 0/39 | 0/39 | 0/39 |
| 15 s | 39/39 | 39/39 | 0/39 | 0/39 | 0/39 |
| 30 s | 39/39 | 39/39 | 39/39 | 0/39 | 0/39 |
| 60 s | 39/39 | 39/39 | 39/39 | 37/39 | 0/39 |
