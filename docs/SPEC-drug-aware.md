# Drug-aware fault response: interface spec (v2, 2026-12-13)

Service: "Drug-Aware Fault Response for ICU Infusion Pumps" (KR: 중환자실 약물별 펌프 고장 대응 서비스).
Core rule: when pump software fails, the safe state depends on the drug. Each drug carries a gap budget (seconds without drug) and an over-delivery budget (mL). The supervisor decides RESUME or HOLD from the drug policy, and an independent dose ledger scores every fault against the budgets.

## Drug library (src/common/lf_drugs.h, same table mirrored in ui/src/lib/drugs.js)

| i | name | rate mL/h | half-life s | gap budget s | over budget mL | policy | cap x |
|---|------|-----------|-------------|--------------|----------------|--------|-------|
| 0 | Norepinephrine | 5 | 150 | 1.0 | 0.10 | RESUME | 1.5 |
| 1 | Epinephrine | 5 | 180 | 1.0 | 0.10 | RESUME | 1.5 |
| 2 | Epoprostenol | 2 | 300 | 1.0 | 0.05 | RESUME | 1.5 |
| 3 | Insulin | 3 | 300 | 30.0 | 0.05 | HOLD | 1.3 |
| 4 | Dexmedetomidine | 10 | 360 | 30.0 | 0.20 | HOLD | 1.3 |

Policy RESUME = latch valve, restart controller, release latch automatically once the controller is READY, continue at the ordered rate.
Policy HOLD = latch valve, restart controller, keep valve latched until operator ack (alarm WATCHDOG).
Budgets are team targets; keep them in one table.

## Supervisor modes (experiment arms), shm field `sup_mode`

0 NONE  : no heartbeat supervision, no ledger actions (ledger still counts)
1 STOP  : conventional pump: latch + alarm, wait for ack, for every drug
2 DRUG  : drug-aware (default)

## Order vs command

- `order_rate` (shm, owned by supervisor/gateway): the prescribed rate. Set by operator `rate` command and by `drug` selection (drug default rate).
- controller `rate_set` is the command. Fault `bounce` corrupts only the controller command to order x10 (key bounce, FDA example 10 -> 100 mL/h).
- Rate cap (independent, in lf-safety): if measured flow > order x cap for > 100 ms, latch + alarm OVERRATE (new alarm code 4), HOLD for every drug.

## Dose ledger (lf-safety, every 10 ms)

- expected_ml += order_rate * dt while infusing is intended (ctl.running==1, operator has not pressed stop, reservoir > 0).
- gap: accumulate dt while intended and measured delivery rate < 50% of order.
- over: accumulate max(0, delivered_step - order_step) while intended (and any delivery while not intended).
- Episode: starts at a fault event or trip; ends when flow has been within 20% of order for 2 s (RESUME) or on ack (HOLD), or after 30 s timeout. On end, write result: {fault, drug, mode, gap_s, over_ml, trip_ms, resume_ms, pass}. pass = gap_s <= drug gap budget AND over_ml <= drug over budget, except HOLD drugs where gap is expected: pass for HOLD = over_ml <= budget AND valve latched within 100 ms.
- Keep last 64 results in shm ring `results[]`; gateway appends each new result as one JSON line to /data/infusion/var/journal.jsonl.

## New fault (lf-chaos)

- LF_FAULT_BOUNCE: set controller command to order x10 (via new ctl cmd LF_CMD_CORRUPT, value = rate). arg unused.

## Stream additions (gateway /api/stream JSON object)

```
"drug": {"i":0,"name":"Norepinephrine","policy":0,"gap_budget":1.0,"over_budget":0.10,"order":5.0},
"sup_mode": 2,
"ledger": {"gap_s":0.00,"over_ml":0.000,"ep_active":0,"ep_gap_s":0.00,"ep_over_ml":0.000,"total_expected_ml":1.234},
"results": [[t_ms, fault, drug, mode, gap_s, over_ml, trip_ms, resume_ms, pass], ...]   // last 16, newest last
```
policy: 0 RESUME, 1 HOLD. fault codes: 1 kill_ctl, 2 hang_ctl, 3 cpu_hog, 4 kill_gateway, 5 occlude, 7 bounce.

## New API

- POST /api/cmd?type=drug&value=i
- POST /api/cmd?type=supmode&value=0|1|2
- POST /api/fault?type=bounce
- POST /api/suite?runs=N : runs every fault N times for the current drug and mode, sequentially, in a gateway thread; GET /api/suite returns {"running":0|1,"done":k,"total":n}
- GET /api/report : JSON {"results":[...all journal lines...]}; GET /api/report.csv : CSV

## Experiment

tests/fault_suite.sh: from the Lima host via curl to 127.0.0.1:8080, for modes {0,1,2} x drugs {0,3} x faults {kill_ctl, hang_ctl, cpu_hog, kill_gateway, occlude, bounce, kill_safety, rogue_latch} x N=20. Raw journal and a summary table (pass count, median gap, max over) go to docs/proof/.
Only our own software is measured. No QNX kernel/IPC benchmark numbers, no OS comparison.

## Changes (backend implementation, 2026-12-13)

1. Rate cap response follows the drug policy. RESUME drugs: valve closed, the order is written back into the controller command, valve reopens after 200 ms, no alarm. HOLD drugs: valve closed, alarm OVERRATE (4), pump holds until ack. Reason: holding a vasopressor after a corrected command would turn a 0.004 mL error into a gap above its 1 s budget.
2. Ledger tick is 5 ms (the supervisor's own tick), measured rate uses a 50 ms window; the recovery band (within 20% of order) uses a 0.5 s average so pump ripple does not reset it.
3. Over-delivery is the episode's net excess, max over the episode of (delivered minus expected since episode start), not a sum of positive steps. A per-step sum counts normal pump ripple as overdose.
4. Episode ends after 2 s in the recovery band (min age 0.5 s) or a 20 s timeout (v7; the unsupervised key bounce waits 9 s, which a 10 s timeout cut off). HOLD episodes end after the operator ack when flow is back in band.
5. HOLD pass rule: over_ml <= budget, and for kill_ctl or hang_ctl the valve must close within 100 ms of the fault (trip_ms <= 100). Faults that do not stop the controller (cpu_hog, kill_gateway, occlude, bounce) only need the over budget. RESUME pass: gap_s <= budget and over_ml <= budget.
6. The suite runs inside lf-chaos (fault LF_FAULT_SUITE, arg = N), because kill_gateway would kill a gateway thread. /api/suite?runs=N starts it, GET /api/suite reads progress, stream field "suite" also shows it. Per run: baseline (ack, rate = order, start), 2.5 s settle, fault, 3 s, scripted nurse action (occlude after 3 s: free the line then 1 s; bounce after 9 s: re-enter the order, because a wrong entry is not seen at once; hang_ctl: SIGCONT for the unsupervised arm), ack + start, wait for the episode result (15 s max).
7. cpu_hog in the suite runs 3 s. Mode NONE: a dead controller is restarted without touching the valve, a frozen one is not detected.
8. Drug-aware mode adds an early no-flow event (LF_EV_NOFLOW) once the gap budget is used up; a 5 mL/h line kinked for 3 s never reaches the 110 kPa pressure alarm.
9. Plant occlusion model: a kinked line stores the pushed volume in the tube (compliance 0.0001 mL per kPa) and releases it as a bolus over about 0.2 s when freed; the rate cap catches that bolus in drug-aware mode.
10. Extra stream fields: ledger.total_delivered_ml, suite. The journal lives in /data/infusion/var, owned by the gateway uid. Result trip_ms/resume_ms are -1 when the event did not happen.

## Changes after the independent review (v2, 2026-12-13)

11. Operator hold. HOLD drugs, and every drug in STOP mode, keep the valve itself latched after a watchdog trip or an OVERRATE until a nurse acknowledges. lf-safety owns `sup_hold`, `sup_alarm`, `sup_hold_ack0`; the controller owns `ack_seq` (bumped on every ack). The valve opens only when `sup_hold` is set, the restarted controller is healthy (5 clean heartbeats) and `ack_seq` moved past `sup_hold_ack0`. Before v2 the latch opened after 5 heartbeats and only the controller's alarm mode kept the motor at 0.
12. The controller refuses START and BOLUS while an alarm is set or a hold is unacknowledged; STOP keeps ALARM mode when an alarm is set. While held it shows `sup_alarm` itself, so the supervisor no longer writes the controller's block while the controller runs. A rate fix after OVERRATE is a request (`rate_fix_seq`): the controller reloads the order into its command register.
13. Pump devctl split into one field per command: LATCH (lf-safety only), OCCLUDE (fault injector), REFILL (gateway). The fault injector has no command that reaches the latch. lf-safety re-applies the wanted latch state every tick if the pump disagrees (pump driver restart).
14. Recovery: a controller that dies again while recovering is restarted with the valve latched; a restarted controller that is not healthy after 2 s is killed and started again; a controller that never sends its first heartbeat trips after 8 s; failed spawns are retried every 200 ms, the controller included.
15. Volumes are double (pump state, ledger). At 2 mL/h a 5 ms step is 2.8e-6 mL, below float resolution once the counter passes 16 mL.
16. Rate cap: limit = order x cap while infusing, 1.2 x bolus rate during an operator bolus, 1 mL/h while stopped (free flow). The +0.5 mL/h slack is gone. A 0.6 s grace follows a legitimate change of order, bolus or run state (motor lag); three ticks under the limit are needed to clear the 100 ms timer.
17. Ledger moved to src/common/lf_ledger.c (no QNX headers) and is unit tested on the host (tests/host/test_ledger.c, `make test`). Over-delivery is the running excess over the order floored at 0, so a gap never banks credit against a later bolus (supersedes change 3). Refill resets the whole rate window. Drug and mode are taken at the start of the episode. The 2 s back-in-band timer restarts with every episode.
18. Timeout (20 s since v7; it was 10 s): a RESUME episode that is not back in band 20 s after the fault fails. A HOLD episode still held at 20 s passes if over-delivery is in budget (holding is the safe state); after the acknowledge the pump gets its own 20 s to get back in band, otherwise it fails.
19. Shared memory publication: events reserve a slot, fill it and publish a per-slot sequence with release order; readers stop at an unpublished slot. Sample and result heads are stored with release order and read with acquire order.
20. Fixed-priority channels for the pump driver and the fault injector (the supervisor had one already). The controller channel keeps priority inheritance on purpose: the demoted-controller experiment depends on it.
21. Names: processes inf-plant, inf-ctl, inf-safety, inf-gateway, inf-chaos; names infusion/ctl, infusion/safety, infusion/chaos; device /dev/infusion/pump; shared memory /infusion_sup (supervisor block) and /infusion_telem (controller block); files under /data/infusion.

## Changes after the second review (v3, 2026-12-13)

22. Acknowledge by generation. Every hold gets a new `sup_hold_gen`. The bedside screen sends the generation it displayed with the acknowledge; the dashboard server passes it to the supervisor, which records it as `sup_ack_gen`; the valve opens only when it equals `sup_hold_gen`. An acknowledge that was in flight when a new hold started cannot open the new hold.
23. Over-delivery is summed in 50 ms blocks: each block adds max(0, delivered - expected). Two bursts separated by a gap add up; ripple inside a block cancels. A trip that opens its own episode carries the excess of the last 200 ms (supersedes change 17 on this point).
24. Held means the pump confirms the latch (`st.latch`), not a controller alarm. Once a hold was released in an episode, a later hold is not the safe state: the episode then needs recovery within 10 s of the release or fails.
25. A free-flow OVERRATE on a stopped pump holds every drug. A RESUME cap release re-checks the drug and mode before opening. An OVERRATE whose latch is not confirmed still opens the hold and the episode; the latch is re-applied every tick.
26. Heartbeats count only after READY from the current controller instance. A pending rate fix survives a warm controller restart (`rate_fix_seen` in the controller block). An operator bolus on a stopped pump is intended delivery. Non-finite API values are refused and `lf_clampf` maps NaN to the lower bound. The journal head moves only after a clean write.
27. After boot the supervisor logs to slog2 only. Writing to the emulated serial console at priority 58 delayed the controller's heartbeat past 35 ms.

### Changes 28 to 36 (QNX native pass, 2026-12-13)

28. Process identities instead of a QNX security policy. `mkqnximage --secpol=secure` needs one policy covering every process of the image (sshd, io-sock, devb, pci-server), which is generated with secpolgenerate over many boots. We use the fallback the QNX ability system gives: inf-ctl (uid 2010), inf-gateway (2020) and inf-chaos (2030) drop root right after start with `lf_drop_to()` (procmgr_ability, then setuid, then SETUID and SPAWN_SETUID denied and locked). inf-safety and inf-plant stay root.
29. The pump driver checks the sender of every latch devctl with `iofunc_client_info_ext()`. Anything but euid 0 gets EPERM and is counted in `plant.denied`. The controller can still drive the motor and the injector can still kink the tube; neither can open or close the valve.
30. Abilities kept after the drop: PRIORITY for all three, SIGNAL for inf-chaos (it kills other processes on request), CONNECTION for inf-ctl (QNX refuses a pulse to a process of another user without it; the heartbeat goes to the root supervisor). The heartbeat pulse now carries the sender's own priority (-1): the supervisor channel is `_NTO_CHF_FIXED_PRIORITY`, so the watchdog thread runs at 58 regardless.
31. Fault `rogue_latch` (11): inf-chaos opens the pump and sends latch=1. Expected and observed: EPERM, event `POLICY_BLOCK` (21, "Blocked by policy"). A success would raise `POLICY_HOLE` (22).
32. Pump dead-man: the supervisor refreshes the latch every 5 ms tick. If it is silent for `LF_DEADMAN_US` (45 ms) the pump shuts the valve itself, so the valve is shut at most one 5 ms step later (50 ms). Event `DEADMAN` (23) carries the measured silence.
33. Supervisor restart: QNX slm (`/data/infusion/slm.xml`, `-r restart -R 60/min -b 0`) starts inf-safety and restarts it when it dies. The new instance finds the shared block with a dead supervisor pid, adopts the running processes (polled with `kill(pid, 0)` because they are no longer its children), opens a fault episode at the injected kill, and applies the drug rule when the dead-man fired: RESUME reopens, HOLD stays shut for a nurse. Event `SUP_ADOPT` (24). Fault `kill_safety` (10). The controller reconnects its heartbeat when the old supervisor channel disappears.
34. A supervisor frozen long enough for the dead-man (seen with SIGSTOP) is handled the same way when it runs again: HOLD drugs are held, RESUME drugs reopen.
35. Machine stall compensation: under QEMU the whole guest sometimes pauses for 40 to 70 ms. A periodic task (pump step, supervisor tick) that arrives more than 10 ms late means the machine stalled, so neither the dead-man nor the heartbeat watchdog counts that time. Counted in `stat.stalls`.
36. Result `reason` (`lf_result_t.reason`, stream index 9, journal and CSV column): gap_over, over_over, latch_slow, timeout, timing_trip, policy_hole. kill_safety follows the 100 ms latch rule for HOLD drugs in every case: a valve that never closed fails. A watchdog or dead-man trip during an occlusion, key bounce, gateway kill or rogue latch scores as timing_trip, and a rogue latch passes only when the pump driver's refusal (a policy block event) was seen.

### Changes 37 to 41 (third independent review, 2026-12-13)

37. The hold decision lives inside inf-safety (`g_hold`, `g_hold_gen`, `g_ack_gen`). `sup_hold`, `sup_hold_gen` and `ack_gen` in shared memory are display copies; writing them changes nothing. An acknowledge is a QNX message (`lf_ack_t`) from inf-ctl to the supervisor channel, accepted only when the kernel reports the sender as uid 2010 (the controller; no root exception), and only when a hold is open, the controller is healthy and the message carries the generation of that hold (any other message gets EPERM or EBUSY and a `POLICY_BLOCK` event). A new generation starts at every hold, when the controller dies again while recovering, and when a restarted supervisor adopts an open hold. The controller sets the display flag `ack_gen` only after the supervisor accepted, and clears its alarm only then. A restarted supervisor keeps the hold and its generation and needs a new acknowledge. The drug, supervision mode and order live in the supervisor block, which only the supervisor writes (item 47).
38. The pump starts with the valve latched; the supervisor's first latch command opens it and arms the dead-man.
39. A restarted supervisor that finds the valve shut, or cannot read the pump, keeps it shut and treats the controller as recovering: READY and 5 clean heartbeats before a RESUME drug reopens; HOLD drugs and STOP mode wait for a nurse. A dead-man always starts a new hold generation for HOLD drugs, and a hold is cleared in the supervisor before the valve opens, so a restart in between keeps the valve shut. The event scan on adopt checks each slot's sequence number and reads the clock after the pump poll.
40. When the controller finishes recovering while the drug or mode has changed to HOLD, the valve stays latched and a new hold starts. A trip that kills an adopted controller waits up to 100 ms for it to disappear before starting a new one. slm runs at priority 57 so CPU hogs cannot delay a supervisor restart. `setgroups(0, NULL)` is called before the user switch.
41. Result reason: a HOLD drug that was held at the 10 s limit with a late latch is `latch_slow`, not `timeout`. Not changed: the controller does not reopen the pump device after a pump driver restart (the pump driver is never restarted in any fault; the supervisor's latch path does reopen).
42. Hold-on-death: latch devctl payload bit0 = close, bit1 = hold-on-death (set when sup_mode != NONE and the drug holds, a hold is open, or the repeated-fault cap is on). The pump latches the valve in close_ocb when the supervisor's open closes with bit1 set (suplost_count, suplost_us; event LF_EV_SUP_LOST). The supervisor opens the pump with O_CLOEXEC so children never keep that open alive. Deterministic regardless of slm restart time; RESUME drugs continue.
43. Repeated-fault cap (LF_ALARM_REPEATED = 6): 4th controller restart within 60 s, or summed episode gap (RESUME drugs only) or over-delivery above 3 x the drug budget within 10 min, holds every drug until acknowledged; the acknowledge clears the counters. shm storm_reset_seq (bumped by the suite baseline and resetstats) clears counters between independent suite runs.
44. Controller block integrity: lf_ctl_state_t gains seq and crc (CRC-32 over all fields before crc), sealed after every control step and command (the supervisor no longer writes the block of a dead controller: v8 item 52). A warm restart with a bad CRC cold-starts from order_rate (integrator 0, bolus 0, idle with the watchdog alarm; v8 item 51); the supervisor counts shm_bad. New fault corrupt_state (12) proves it.
45. Logging uses slog2_register()/slog2f() (libslog2); legacy slogf removed.
46. Review 4 fixes: trip() reseals the controller block only if it was valid before (a corrupted block is never blessed); hold generation skips 0; adopt() holds the valve whenever the drug holds, a hold is open or the cap is on, even if the pump has not yet processed the dead instance's close; a cold controller start also zeroes bolus, integrator and sched; storm_reset_seq is bumped only by the suite baseline (removed from resetstats).

47. Shared memory split (v8). `/infusion_sup` (lf_sup_t, root:root 0644): process table, drug, supervisor mode, order, ledger, results, journal position, suite counters, hold, hold generation, rate-fix counter, repeated-fault cap, stalls, trips. Mapped read write by inf-safety only. `/infusion_telem` (lf_shm_t, owner inf-ctl 0644): sample ring, event ring, controller state block, deadline counters, `ack_gen`. The supervisor (root) also writes events into it. inf-ctl, inf-chaos and inf-gateway map the supervisor block read only; inf-chaos and inf-gateway map the controller block read only. The `telem` group and `LF_KEEP_SHM` are removed. Messages to the supervisor (`lf_gw_msg_t`, sender uid checked with `ConnectClientInfo()`): from uid 2020 `LF_GW_SET_DRUG`, `LF_GW_SET_MODE`, `LF_GW_SET_RATE`, `LF_GW_JOURNAL`, `LF_GW_RESET`; from uid 2030 `LF_CH_EVENT` (codes fault, hog start and stop, policy block and hole only), `LF_CH_STORM_RESET`, `LF_CH_SUITE`; from uid 2010 the acknowledge. The controller announces its priority with a `LF_EV_SCHED` event and the supervisor writes its table entry. Fault `corrupt_state` is now a controller command (`LF_CMD_SCRIBBLE`, accepted from the fault injector) because the injector cannot write the controller block any more.
48. Pulse senders. `LF_PULSE_HEARTBEAT` and `LF_PULSE_READY` are accepted only when `ConnectClientInfo(pulse.scoid)` reports uid 2010; `LF_PULSE_SPAWNED` only from root (the helper thread). Others are dropped and logged as a policy block with the pulse code and the sender uid in the event.
49. Spawn helper (RT-1). After boot the supervisor loop never calls `spawn()`, `waitpid()` blocking or `usleep()`. A request flag per child and a semaphore wake a helper thread at priority 54 (`LF_PRIO_HELPER`), which waits for a killed process to disappear, spawns, stores the pid and sends `LF_PULSE_SPAWNED`; the loop registers the child on that pulse (and on every tick as a fallback) and treats a child that is already gone as dead. Boot and adoption start children inline before the loop runs.
50. Hold generation. Every trip while a hold is open starts a new generation (`lf_hold_new_gen(hold, resume_ok)`: a hold is open or the drug does not resume), also the dead-man and a lost pump connection; `lf_ack_accept` refuses generation 0; `g_storm_skip_ep` starts at 0 and is cleared by adoption and by the suite reset. The rogue-latch block flag is cleared whenever an episode opens. Host tests `GEN:` reproduce the old rule (a RESUME drug with an open hold keeps an earlier acknowledge valid across a trip) and the fixed rule.
51. Gateway: `/api/cmd`, `/api/fault` and `/api/suite?runs=` accept POST only (405 otherwise); no CORS header; `OPTIONS` gets 405. The journal directory and file are handed to uid 2020 through `O_NOFOLLOW` descriptors. The pump driver rejects combined messages (`_IO_COMBINE_FLAG`) with `ENOSYS`. A controller that finds a bad CRC starts idle with the watchdog alarm (the running flag of a corrupted block is not trusted).
52. Review fixes after the first v8 build. (a) `trip()` no longer writes or seals the controller block: the old instance may still be exiting, and the new one shows the alarm from `sup_hold`, `sup_alarm` and `sup_hold_gen`. (b) The spawn helper hand-over is one atomic state word per child (0 idle, 1 requested, 2 working, 3 result ready), so a child that dies as its result is collected is still restarted. (c) The timer tick pulse is accepted only from this process (pid check); a failed lookup for the tick, which the kernel sends, is accepted. (d) A fault episode opens from the `LF_CH_EVENT` message; `last_fault` and `last_fault_us` in the supervisor block replace the event-ring scan in `adopt()`. (e) Adoption is decided by the supervisor block only; a damaged controller block is rebuilt and counted in `shm_bad`. (f) The fault injector keeps its own suite state (`g_suite_active`, `g_suite_stop`) so a stop request is not overwritten by a progress report, and retries a message to a restarting supervisor for about a second. (g) A POST with an `Origin` header that is not the server's host gets 403. (h) `lf_hold_may_release` also refuses generation 0. (i) The pump driver also refuses a devctl that is not the first part of a combined message (`ctp->offset != 0`). (j) `lf_drop_to()` fails closed when the ability lock fails. (k) Rate cap grace renews at most 4 times in 10 s. (l) The journal file is created with `openat()` relative to the checked directory descriptor.
53. Review 5 and 6 fixes (v9). (a) Controller gap: after `LF_MOTOR_STALE_US` (150 ms) without a motor command the pump drives the motor at no more than the prescribed rate (`LF_DCMD_ORDER`, supervisor only); `LF_CTL_GAP_MAX_US` (3 s) after a trip without a healthy controller the supervisor latches the valve and opens a hold with the watchdog alarm, also for a Resume drug (event `LF_EV_CTL_GAP`). (b) The supervisor handles SIGBUS and SIGSEGV on the controller block by mapping zero pages over it, checks inode, size and link every 100 ms, and rebuilds the block (valve latched first, controller killed, server and injector restarted). (c) `ctl_started` in the supervisor block replaces the controller's boot counter as the test for a warm start. (d) A hold always means a shut valve in `ledger_tick`; a trip clears a scheduled cap release. (e) Spontaneous trips (no injected fault) fail in `lf_ledger_score`. (f) The acknowledge goes from the dashboard server (or the experiment's scripted nurse) to the supervisor with the hold generation shown; the controller refuses it and cannot acknowledge its own hold; `sup_ack_gen` is written by the supervisor. (g) Dead-man on a Resume drug waits for 5 clean heartbeats before the valve opens. (h) The adoption path rebuilds a missing controller block. (i) Gateway: integer parameters are plain decimal digits, a missing or malformed value is a 400, `SO_SNDTIMEO` 3 s. (j) Heartbeat and READY pulses must come from the current controller pid. (k) Fault commands (`CORRUPT`, `SCRIBBLE`) only from the injector.
