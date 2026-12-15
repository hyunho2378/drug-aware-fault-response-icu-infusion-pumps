# Drug-Aware Fault Response for ICU Infusion Pumps

When the infusion pump software fails, a supervisor on QNX looks up the drug and picks one of two responses: keep a vasopressor flowing, or hold insulin and sedatives until a nurse confirms. A dose ledger then scores every fault in seconds without drug and mL over the order.

## The problem

Infusion pumps on the market stop every infusion when their software fails, whatever the drug. That is the right call for some drugs and the wrong one for others. Norepinephrine, epinephrine and dobutamine have plasma half-lives of 120 to 180 s, and stopping them can cause severe hypotension within minutes. Sedatives and insulin are the opposite case: a pump that restarts on its own and over-delivers them can harm the patient.

- Baxter told hospitals that a processor overloaded by network traffic drives the Spectrum IQ watchdog into a "fail-safe mode which stops all pump processes, including delivery of fluid to the patient".
  Source: Baxter, [Urgent Medical Device Correction for All Spectrum IQ Infusion Pumps](https://www.baxter.com/news-insights/baxter-issues-urgent-medical-device-correction-for-all-spectrum-iq-infusion-pumps-to-reinforce-important-safety-information-regarding-best-practices-for-customer-initiated-it-network-updates) (2021-08-24)
- Plasma half-lives are 180 s for epinephrine, 120 s for dobutamine and 120 to 180 s for norepinephrine, and interruption of these drugs can cause hemodynamic instability and severe hypotension.
  Source: JMIR Human Factors, [infusion interruptions in 1,183 ICU pumps](https://humanfactors.jmir.org/2019/3/e14123) (2019-08-12)
- A double-checked dexmedetomidine infusion programmed at 35 mL/h ran in at about 800 mL/h within 15 minutes and the patient was intubated.
  Source: ISMP, [Smart infusion pump investigations after an unexplained over-infusion](https://www.ismp.org/sites/default/files/newsletter-issues/20230518.pdf) (2023-05-18)

## The rule: two budgets per drug

Each drug carries a gap budget (seconds below half of the order) and an over-delivery budget (mL above the order). The policy decides what happens after a software fault. Source of truth: [`src/common/lf_drugs.h`](src/common/lf_drugs.h). Rationale and sources per drug: [docs/DRUG-TABLE.md](docs/DRUG-TABLE.md).

| Drug | Rate (mL/h) | Gap budget (s) | Over budget (mL) | On fault | Rate cap |
|---|---|---|---|---|---|
| Norepinephrine | 5 | 1.0 | 0.10 | Resume | 1.5 x order |
| Epinephrine | 5 | 1.0 | 0.10 | Resume | 1.5 x order |
| Epoprostenol | 2 | 1.0 | 0.05 | Resume | 1.5 x order |
| Insulin | 3 | 30.0 | 0.05 | Hold | 1.3 x order |
| Dexmedetomidine | 10 | 30.0 | 0.20 | Hold | 1.3 x order |

- **Resume**: the valve latches, the controller restarts with its saved state, and the valve reopens on its own once the new controller sends 5 clean heartbeats.
- **Hold**: the valve latches and stays latched until a nurse acknowledges that exact hold. Start and bolus are refused until then.
- **Rate cap**: an independent check in the supervisor. Measured flow above order x cap for 100 ms closes the valve for every drug.

## Architecture

```mermaid
flowchart LR
  subgraph QNX Neutrino 8.0
    SAF["inf-safety<br/>prio 58 FIFO<br/>watchdog, dose ledger, rate cap"]
    PLA["inf-plant<br/>prio 56<br/>resource manager /dev/infusion/pump"]
    CTL["inf-ctl<br/>prio 50 FIFO<br/>100 Hz PID"]
    CHA["inf-chaos<br/>prio 40<br/>fault injector, test suite"]
    GW["inf-gateway<br/>prio 35<br/>HTTP :8080, SSE 20 Hz"]
    SUP[("/infusion_sup<br/>supervisor block<br/>root writes")]
    SHM[("/infusion_telem<br/>controller block<br/>inf-ctl writes")]
  end
  CTL -- "heartbeat pulse, own prio; channel fixed at 58" --> SAF
  CTL -- "devctl MOTOR / READ" --> PLA
  SAF -- "devctl LATCH (only writer)" --> PLA
  CHA -- "devctl OCCLUDE" --> PLA
  GW -- "MsgSend infusion/ctl" --> CTL
  GW -- "MsgSend infusion/chaos" --> CHA
  SAF -. "spawn, waitpid, restart" .-> CTL
  CTL --> SHM
  SAF --> SUP
  SAF --> SHM
  SUP -. "read only" .-> CTL
  SUP -. "read only" .-> CHA
  SUP -. "read only" .-> GW
  SHM -. "read only" .-> GW
  GW -- "MsgSend: drug, mode, rate" --> SAF
  CHA -- "MsgSend: events, suite" --> SAF
```

- inf-safety starts every other process with `spawn()` and restarts any that dies. After boot, `spawn()` and the wait for a killed process run in a helper thread at priority 54, below the supervisor (58) and the pump model (56); the 5 ms supervisor loop only sets a request and a pulse brings back the result, so the loop never blocks on process creation.
- Channels of inf-safety, inf-plant and inf-chaos are created with `_NTO_CHF_FIXED_PRIORITY`, so a starved client cannot drag the server's priority down. The controller channel keeps priority inheritance, which the demoted-controller experiment relies on.
- The pump device takes one devctl per command. Only inf-safety sends LATCH, and the fault injector has no command that reaches the valve.

## QNX features used

| Feature | Where |
|---|---|
| Synchronous message passing, `name_attach` / `name_open` | [`src/ctl/ctl.c`](src/ctl/ctl.c), [`src/chaos/chaos.c`](src/chaos/chaos.c), [`src/gateway/gateway.c`](src/gateway/gateway.c) |
| Pulses: heartbeat, READY, timer ticks via `SIGEV_PULSE_INIT` + `timer_create` | [`src/ctl/ctl.c`](src/ctl/ctl.c), [`src/safety/safety.c`](src/safety/safety.c), [`src/plant/plant.c`](src/plant/plant.c) |
| `_NTO_CHF_FIXED_PRIORITY` channels; timer pulses at an explicit priority, heartbeat pulses at the sender's own priority (`-1`) | [`src/safety/safety.c`](src/safety/safety.c), [`src/plant/plant.c`](src/plant/plant.c), [`src/chaos/chaos.c`](src/chaos/chaos.c) |
| Resource manager `/dev/infusion/pump` with custom devctl codes | [`src/plant/plant.c`](src/plant/plant.c) |
| Priority-driven scheduling, SCHED_FIFO and SCHED_RR (demotion test) | [`src/common/lf_util.c`](src/common/lf_util.c), [`src/ctl/ctl.c`](src/ctl/ctl.c) |
| POSIX shared memory with release/acquire publication | [`src/common/lf_util.c`](src/common/lf_util.c), [`src/common/lf_common.h`](src/common/lf_common.h) |
| `spawn()` and `waitpid()` supervision in a helper thread, `sem_post` hand-over, `ConnectClientInfo()` on pulse senders | [`src/safety/safety.c`](src/safety/safety.c) |
| slog2 logging (`slog2_register()`, `slog2f()`) into a memory buffer, so logging never delays the heartbeat | [`src/safety/safety.c`](src/safety/safety.c) |

## Platform hardening

Only the supervisor may close or open the valve, and the supervisor itself is restarted by the platform.

- One writer per actuator. `inf-plant`, `inf-ctl`, `inf-gateway` and `inf-chaos` drop root at start and run as uid 2000, 2010, 2020 and 2030 (`lf_drop_to()` in `src/common/lf_util.c`). Each calls `procmgr_ability()` to deny the signal and connection abilities it does not need (the controller keeps the pulse connection, the fault injector keeps the signal), clears its supplementary groups (`setgroups(0, NULL)`), calls `setgid()` and `setuid()`, and then denies and locks `SETUID` and `SPAWN_SETUID`. The dashboard server drops root before it creates any thread or socket; it binds port 8080, which needs no root.
- The pump resource manager checks the sender of every write devctl with `iofunc_client_info_ext()` (`src/plant/plant.c`): the latch only from the supervisor (euid 0), the motor only from `inf-ctl`, the tube kink only from `inf-chaos`, the refill only from `inf-gateway`, with no root exception on the last three. Write commands with a short buffer get `EINVAL`. The controller's message channel accepts only the dashboard server and the fault injector, and the fault injector's channel only the dashboard server. Any other sender gets `EPERM`, and reading the pump state is open to every user. The `rogue_latch` fault tries exactly this from the fault injector and is logged as "Blocked by policy".
- Two shared-memory blocks. `/infusion_sup` (root:root, mode 0644) holds what the supervisor decides: drug, supervisor mode, order, process table, hold and its generation, repeated-fault cap, dose ledger, results and the suite counters. Only `inf-safety` maps it read and write; every other process maps it read only. `/infusion_telem` (owner `inf-ctl`, mode 0644) holds the controller's samples, event ring, state block and deadline counters; `inf-ctl` and the supervisor (root) write it, the dashboard server and the fault injector map it read only. Nothing is group-writable and the `telem` group is gone. Changes go to the supervisor as QNX messages (`lf_gw_msg_t`). It checks the sender's user id with `ConnectClientInfo()`: drug, mode, order, journal position and counter reset only from `inf-gateway` (2020) and checked against the drug library; event reports, repeated-fault reset and suite progress only from `inf-chaos` (2030, event codes limited to fault, hog and policy entries); the acknowledge only from `inf-gateway` (2020), with the hold generation the nurse's screen showed. Heartbeat and READY pulses on the supervisor's channel must come from uid 2010 and from the pid of the controller the supervisor started, the helper's wake-up pulse and the timer tick from the supervisor's own process (checked with the sender's pid); anything else is dropped and logged as a policy block. A fault episode opens from the fault injector's message, not from the event ring, and the supervisor keeps the last reported fault in its own block for a restarted instance. The controller shows its priority in an event and the supervisor writes the process table. A restarted supervisor adopts the running processes from the supervisor block alone; a damaged controller block is rebuilt and counted, and it never decides whether to adopt. The rate cap's grace (motor lag after a change that lowers the limit; the controller's run flag is one of its inputs) renews at most 4 times in 10 s, so toggling the flag cannot switch the cap off. The supervisor watches the controller block itself: the file must keep its inode, its size and a link, checked every 100 ms, and a fault on the mapping (`SIGBUS` or `SIGSEGV` after a truncation) is caught by a handler that maps zero pages over the block. Either case rebuilds the block, restarts the controller idle-safe with the alarm (a pressor goes on at the prescribed rate, a drug that holds stays shut) and restarts the dashboard server and the fault injector so they map the new object (`tests/block_proof.sh`). Whether a controller instance finds earlier state is recorded in the supervisor block (`ctl_started`), not in a counter the controller can write. The supervisor also ignores a tick that comes less than 3 ms after the last one. The bolus command goes to the controller, which refuses a bolus for a drug whose library bolus rate is 0 and runs the bolus at the library rate.
- Every call that changes the pump (`/api/cmd`, `/api/fault`, `/api/suite?runs=`) must be a POST, and the dashboard server sends no CORS header and refuses a POST whose `Origin` header names another host: a link, an image tag or a form on another web page cannot trigger it. The pump driver rejects combined messages. The dashboard server hands its journal directory and file to its own user through descriptors opened with `O_NOFOLLOW`, so a planted link at the directory or the file cannot make root change another file's owner.
- The drug library limits apply to every rate path: dashboard, controller command, order reload, cold start and key bounce (the controller clamps the target every cycle). Norepinephrine tops out at 10 mL/h and has no bolus; Dexmedetomidine accepts a 60 mL/h bolus, its own library rate. A bolus ends at once when the drug changes to one without a bolus.
- The independent rate cap runs in Stop mode too, so the comparison with Drug-aware mode does not leave a drug library limit out of the baseline.
- CPU isolation relies on priorities. QNX 8.0 has no adaptive partitioning, so the supervisor (58 FIFO) and the pump model (56 FIFO) sit above the controller. The CPU-starvation fault runs busy threads below the controller, and the `sched` command moves the controller to priority 9 so the same threads starve it; the demoted-controller experiment shows the supervisor and the pump stay on time.
- Operator acknowledges travel from the dashboard server to the supervisor as a QNX message (`lf_ack_t`), with the hold generation the nurse's screen showed (the bedside card sends `gen=`; a script without `gen` acknowledges the hold open at that moment). The supervisor accepts it only from the dashboard server's uid (2020), only while a hold is open and the controller is healthy, and only with the generation of that hold. The controller cannot acknowledge its own hold. Every new trip during an open hold (controller death, dead-man, lost pump connection, adoption by a restarted supervisor) gets a new generation, also for a drug that would otherwise resume, and generation 0 is never accepted, so an older acknowledge is void (host tests `GEN:` in `tests/host/test_ledger.c`). The supervisor writes the accepted generation to `sup_ack_gen`; the controller clears its alarm afterwards. The controller's PID integrator stays at zero while the valve is latched, so a released valve does not open at full speed.
- System Launch and Monitor (`slm`, priority 57, `scripts/target/slm.xml`) restarts `inf-safety` if it dies. The restarted supervisor rebuilds its state from shared memory. When the valve is shut (a hold, or the pump's dead-man or hold-on-death closed it) it keeps the valve shut until the controller is READY plus 5 clean heartbeats; a Resume drug whose valve never closed keeps infusing and the 35 ms watchdog applies again at once.
- Hold-on-death in the pump: every latch command also carries a flag that says whether the current drug must stop without supervision (HOLD drugs, Stop mode, an open hold, the repeated-fault cap). When the supervisor process dies the kernel closes its connection to the pump resource manager, and `close_ocb` shuts the valve at once if the flag is set. The pump open uses `O_CLOEXEC` so spawned children never keep that connection alive. Measured: insulin latched after 20 of 20 supervisor kills, norepinephrine kept flowing after 20 of 20 (`docs/proof/safety-death-final-image.log`, `tests/safety_death_proof.sh`).
- Repeated-fault cap: a 4th controller restart within 60 s, or fault gaps (RESUME drugs) or over-delivery (any drug) adding up to more than 3 times the drug budget within 10 minutes, switch every drug to HOLD with alarm "Repeated fault" until a nurse acknowledges (`lf_storm_*` in `src/common/lf_ledger.c`, `docs/proof/storm-crc.log`).
- Controller state integrity: the controller seals its shared-memory block with a sequence number and CRC-32 after every control step and command. A restarted controller that finds a bad CRC trusts nothing in the block, not even the running flag: it starts cold from the prescribed order with the alarm shown until a nurse acknowledges, and the supervisor counts the event. A drug that holds, or a pressor the supervisor last saw stopped (`run_good`, the run flag the supervisor copies while the block is valid), stays idle; a pressor the supervisor last saw running goes on at the prescribed rate with the alarm showing. With an integrator of 512 and a rate of 37 times the order written into the block (the controller does it to itself on request of the fault injector and then dies), the new controller started from the 5 mL/h order with the alarm showing (`docs/proof/storm-crc.log`).
- Dead-man in the pump: if the supervisor stops refreshing the latch for 45 ms, the pump closes the valve on its next 5 ms step. A stopped supervisor (`SIGSTOP`) exercises it; `kill_safety` (`SIGKILL`) is caught first by hold-on-death for HOLD drugs and Stop mode, and by `slm` for norepinephrine. Evidence in `docs/proof/safety-restart.log` and `docs/proof/safety-death-final-image.log`.

## Quick start

Requirements: QNX SDP 8.0 on a Linux x86_64 host, QEMU for aarch64, Node.js 20 or newer.

```sh
# 1. dashboard bundle served by the target
cd ui && npm ci && npm run build && cd ..

# 2. binaries and a bootable QEMU image (aarch64le)
source ~/qnx800/qnxsdp-env.sh
make ARCH=aarch64le
scripts/mkimage.sh image

# 3. boot (forwards the dashboard to localhost:8080)
cd image
qemu-system-aarch64 -machine virt-4.2 -cpu cortex-a57 -smp 2 -m 1G \
  -drive file=output/disk-qemu.vmdk,if=none,id=drv0 -device virtio-blk-device,drive=drv0 \
  -netdev user,id=net0,hostfwd=tcp::8080-:8080 -device virtio-net-device,netdev=net0 \
  -kernel output/ifs.bin -nographic

# 4. open http://127.0.0.1:8080
```

Dashboard development against a running target:

```sh
cd ui && npm run dev            # proxies /api to 127.0.0.1:8080
node dev/mock-target.mjs        # optional mock target on :8090 when no QNX image is running
```

### HTTP API

| Call | Effect |
|---|---|
| `GET /api/stream` | server-sent events, 20 Hz: samples, drug, ledger, results, processes |
| `POST /api/cmd?type=drug&value=0..4` | select drug (sets its default order) |
| `POST /api/cmd?type=supmode&value=0..2` | supervisor: none, stop (conventional pump), drug-aware |
| `POST /api/cmd?type=start\|stop\|rate\|bolus\|ack\|refill` | operator commands |
| `POST /api/fault?type=kill_ctl\|hang_ctl\|cpu_hog\|kill_gateway\|occlude\|bounce\|kill_safety\|rogue_latch\|corrupt_state\|clear` | inject one fault |
| `POST /api/suite?runs=N`, `GET /api/suite` | run every fault N times for the current drug and mode |
| `GET /api/report`, `GET /api/report.csv` | every scored episode |

## Reproduce the experiment

```sh
make test                                   # host unit tests: ledger, hold, timeout, refill, precision
tests/hold_proof.sh                         # insulin held 12 s without ack, then released by ack
tests/fault_suite.sh 20                     # 3 modes x 2 drugs x 8 faults x 20 runs
python3 tests/summarize.py docs/proof/journal-n20-v9.csv
```

How each number is measured, and on what setup: [docs/proof/README.md](docs/proof/README.md).

## Results (N=20 per cell, 8 faults)

Pass counts per supervisor mode, from one run of one script on the final code (v9, 961 scored episodes: 954 with an injected fault and 7 spontaneous watchdog trips, 6 of which took a run's place and 1 of which was added; 20 per cell otherwise). "None" has no watchdog and no dead-man, "Stop" behaves like current pumps (latch and wait for a nurse for every drug), "Drug-aware" is this project. Full table with median gap, maximum over-delivery and fail reasons: [docs/proof/summary-n20-v9.md](docs/proof/summary-n20-v9.md).

| Drug | Fault | None | Stop | Drug-aware |
|---|---|---|---|---|
| Norepinephrine (Resume) | Kill controller | 20/20 | 0/19 | 20/20 |
| Norepinephrine (Resume) | Freeze controller | 20/20 | 0/20 | 20/20 |
| Norepinephrine (Resume) | CPU hog | 20/20 | 19/19 | 20/20 |
| Norepinephrine (Resume) | Kill dashboard server | 20/20 | 20/20 | 20/20 |
| Norepinephrine (Resume) | Kinked line | 0/20 | 0/20 | 0/20 |
| Norepinephrine (Resume) | Key bounce (10 x order entry) | 20/20 | 0/20 | 20/20 |
| Norepinephrine (Resume) | Kill supervisor | 20/20 | 0/20 | 20/20 |
| Norepinephrine (Resume) | Rogue latch | 20/20 | 19/20 | 20/20 |
| Insulin (Hold) | Kill controller | 0/20 | 20/20 | 20/20 |
| Insulin (Hold) | Freeze controller | 0/20 | 19/19 | 20/20 |
| Insulin (Hold) | CPU hog | 20/20 | 20/20 | 20/20 |
| Insulin (Hold) | Kill dashboard server | 20/20 | 18/19 | 19/19 |
| Insulin (Hold) | Kinked line | 20/20 | 20/20 | 19/20 |
| Insulin (Hold) | Key bounce (10 x order entry) | 20/20 | 20/20 | 19/19 |
| Insulin (Hold) | Kill supervisor | 0/20 | 20/20 | 20/20 |
| Insulin (Hold) | Rogue latch | 20/20 | 20/20 | 20/20 |

Totals: None 240 of 320, Stop 215 of 320, Drug-aware 297 of 321 (spontaneous trips count as failures). Per drug: Norepinephrine None 140/160, Stop 58/160, Drug-aware 140/161; Insulin None 100/160, Stop 157/160, Drug-aware 157/160.

- Stop mode fails norepinephrine on every controller and supervisor fault (kill controller, freeze controller, kill supervisor and key bounce: 0 of 19 or 0 of 20 each). The line stays closed for a median 2.97 s (kill) and 2.94 s (freeze) against a 1.0 s budget, with a scripted nurse who answers in 3 s.
- Drug-aware mode keeps norepinephrine flowing through a killed controller with a median gap of 0.007 s (0.009 s for a frozen one), and latches insulin within a median 4 ms (kill) and 35 ms (freeze). Insulin passed 157 of 160; the 3 misses are `timing_trip` (a watchdog trip on top of a kink in one run, and 2 spontaneous trips, emulation stalls).
- No supervision keeps norepinephrine flowing but fails insulin on kill controller, freeze controller and kill supervisor (0 of 20 each, latch too slow), because nothing closes the valve and the pump arms no dead-man without a supervisor.
- A key bounce (a 10 x order entry) is limited by the drug library to 10 mL/h for norepinephrine and 6 mL/h for insulin, 2 x the order. The nurse re-enters the rate after 3 s when an alarm showed and after 9 s when nothing did (mode None). Over-delivery is at most 0.0123 mL (norepinephrine) and 0.0074 mL (insulin) with no supervision, and at most 0.0004 mL in Stop and Drug-aware mode, both with the rate cap. Drug-aware norepinephrine recovers with a median gap of 0.051 s, Stop mode's cap closes the valve until the nurse acknowledges (median gap 2.72 s).
- Supervisor killed (`kill_safety`): in Drug-aware mode norepinephrine passed 20 of 20 with a gap of 0.000 s (`slm` restarted the supervisor), and insulin passed 20 of 20 with the valve shut by hold-on-death within a median 1 ms. In 1 of the 20 norepinephrine runs the dead-man closed the valve (191 ms, gap 0.013 s). Stop mode closes norepinephrine's valve too (0 of 20, gap about 3 s). On the final image the 20-kill proof shows insulin latched 20 of 20 and norepinephrine flowing 20 of 20 (`docs/proof/safety-death-final-image.log`).
- The rogue latch attempt from the fault injector was refused by the pump driver in all 120 runs, and a run counts as passed only when the driver's own refusal counter moved: 119 of 120. The miss is one Stop-mode norepinephrine run in which a watchdog trip closed the valve on its own, a 1.83 s gap scored `gap_over`.
- The Drug-aware misses are the norepinephrine kinked line (20 of 20), one insulin kinked-line run with a watchdog trip, and 3 spontaneous trips. The kink stops delivery for 3 s and no software can clear it; the supervisor raises a no-flow alarm when the 1 s budget is used up. The same cell fails in None and Stop mode too (0 of 20 each). The 7 episodes without an injected fault (4 in Stop, 3 in Drug-aware mode; gaps of 0.1 to 5.3 s) are watchdog trips on their own under emulation; each took a run's place and is counted in the totals.
- The result does not hinge on the 1 s budget alone. Stop mode's gap equals the nurse's response time: [docs/proof/sensitivity-v9.md](docs/proof/sensitivity-v9.md) recomputes pass rates for gap budgets of 1, 5, 15, 30 and 60 s against nurse response times of 3, 7.5, 17.5, 60 and 444 s (JMIR Human Factors 2019 for 7.5, 17.5 and 444 s). At the 1 s budget Stop passes 0 of 39 norepinephrine controller faults for every response time; Stop passes 39 of 39 whenever the budget is at least as long as the nurse's response (37 of 39 at 60 s against 60 s).
- Controller gone for good: with the restart blocked, the valve stays shut from the first trip and the supervisor logs "No healthy controller" 3 s later, also for a pressor (`docs/proof/ctl-gap.log`). A controller state block that is truncated or unlinked is rebuilt: the pressor keeps flowing with the alarm showing, insulin stays shut (`docs/proof/block-proof.log`).
- Fairness rules in the script: every run starts with no hold open and the valve open; the timeout is 20 s, longer than the 9 s wait of the unsupervised key bounce; a watchdog trip during a kink, key bounce, gateway kill or rogue latch scores as a failed run (reason `timing_trip`).

Earlier runs are kept in `docs/proof/summary-n20-v8.md`, `v7`, `v6`, `v5` and `v4` (earlier builds). The scoring rules of v4 to v6 differed (10 s timeout, kill_safety exemption, rogue latch scored on flow only), so those numbers are not comparable.

## What's next

- A secpol policy for the image on top of the per-process uid and ability drop.
- Start, stop and bolus still go from the dashboard server straight to the controller, and the supervisor's rate cap reads the controller's run and bolus flags (the supervisor copies the run flag while the block is valid, for restarts). Routing them through the supervisor would let the cap use an operating state that only the supervisor writes.
- Bound the priority each non-root process may take (`PROCMGR_AOP_SUBRANGE`), and put a secret token on the timer pulses of the supervisor and the pump model, so a compromised process cannot pre-empt them or feed them extra ticks.
- The controller owns its own shared memory block, so a compromised controller can truncate, unlink or replace it. The supervisor now survives that (fault handler, inode, size and link check every 100 ms, rebuild, `tests/block_proof.sh`), but it still maps a file the controller can resize, and a rebuilt block reads as a stopped pump for a moment. Moving the event ring into the supervisor's block and sending controller state by message would remove the mapping.
- Found by the last review of this build and not fixed in it, because the 960 runs had been measured on this code: (a) after a plant restart `open()` can return the same descriptor number, so the supervisor does not resend the prescribed rate to the new pump model (`src/safety/safety.c`, `sent_fd`; a generation counter would fix it); (b) `adopt()` clears the latch request of a Resume drug whose controller is dead when the valve is open, which skips the 3 s gap bound until the next trip; (c) the acknowledge from the dashboard fills in the current hold generation when the request has none, so only the scripted nurse of the experiment pins the generation; (d) after the 3 s gap bound has held a pressor, the acknowledge is followed at once by the repeated-fault cap (`docs/proof/ctl-gap.log` ends latched with the alarm up); (e) `api_fault` and `api_suite` still parse with `atoi`, and a client that sends its header slowly can occupy the 24 client slots; (f) `lf_drop_to` does not lock the signal and connection abilities of the non-root processes; (g) the elapsed-time labels of `tests/ctl_gap_proof.sh` are nominal.
- A login for the dashboard server. It listens on port 8080 of the target and changes the pump for anyone who can reach the port; the demo runs on a local QEMU forward.
- The supervisor's 5 ms loop still waits for the pump model's answer to a latch command (the model runs above the controller and answers within one step); a pump that hangs would hold the loop until the dead-man closes the valve.
- Interviews with ICU nurses and pump firmware engineers to replace the budget targets with values from practice.

## Repository layout

```
src/common/    shared definitions, drug table, dose ledger (host-testable), utilities
src/plant/     inf-plant: pump hardware resource manager /dev/infusion/pump
src/ctl/       inf-ctl: 100 Hz flow controller
src/safety/    inf-safety: supervisor, watchdog, ledger, rate cap, process restart
src/chaos/     inf-chaos: fault injector and test suite runner
src/gateway/   inf-gateway: HTTP server, SSE stream, journal
ui/            React dashboard (Vite)
tests/         host unit tests, hold proof, fault suite, summarizer
scripts/       QNX image builder
docs/          spec, drug table, codelab, proof
```

## Documentation

- [docs/DESIGN.md](docs/DESIGN.md): design decisions
- [docs/DRUG-TABLE.md](docs/DRUG-TABLE.md): budgets and sources per drug
- [docs/codelab.md](docs/codelab.md): build a drug-aware watchdog on QNX in 30 minutes
- [docs/SPEC-drug-aware.md](docs/SPEC-drug-aware.md): interface spec and change log
- [docs/proposal.pdf](docs/proposal.pdf): proposal (background, QNX use, design, results, impact)
- [docs/report/development-report.pdf](docs/report/development-report.pdf): development report (architecture, fault handling, hardening, experiment, reviews)
- [Demo video](https://youtu.be/gZ8Mc93rH2E): 86 s walkthrough on YouTube
- [Figma design system](https://www.figma.com/design/eiusYN1XvRJLoZEWjVWRxW/-Medical--Drug-Aware-Fault-Response-for-ICU-Infusion-Pumps_DS): variables, components and screens
- [Devpost submission](https://devpost.com/software/drug-aware-fault-response-for-icu-infusion-pumps)

## License

MIT, see [LICENSE](LICENSE).
