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
    SHM[("/infusion_telem<br/>shared memory")]
  end
  CTL -- "heartbeat pulse, fixed prio 58" --> SAF
  CTL -- "devctl MOTOR / READ" --> PLA
  SAF -- "devctl LATCH (only writer)" --> PLA
  CHA -- "devctl OCCLUDE" --> PLA
  GW -- "MsgSend infusion/ctl" --> CTL
  GW -- "MsgSend infusion/chaos" --> CHA
  SAF -. "spawn, waitpid, restart" .-> CTL
  CTL --> SHM
  SAF --> SHM
  SHM --> GW
```

- inf-safety starts every other process with `spawn()` and restarts any that dies.
- Channels of inf-safety, inf-plant and inf-chaos are created with `_NTO_CHF_FIXED_PRIORITY`, so a starved client cannot drag the server's priority down. The controller channel keeps priority inheritance, which the demoted-controller experiment relies on.
- The pump device takes one devctl per command. Only inf-safety sends LATCH, and the fault injector has no command that reaches the valve.

## QNX features used

| Feature | Where |
|---|---|
| Synchronous message passing, `name_attach` / `name_open` | [`src/ctl/ctl.c`](src/ctl/ctl.c), [`src/chaos/chaos.c`](src/chaos/chaos.c), [`src/gateway/gateway.c`](src/gateway/gateway.c) |
| Pulses: heartbeat, READY, timer ticks via `SIGEV_PULSE_INIT` + `timer_create` | [`src/ctl/ctl.c`](src/ctl/ctl.c), [`src/safety/safety.c`](src/safety/safety.c), [`src/plant/plant.c`](src/plant/plant.c) |
| `_NTO_CHF_FIXED_PRIORITY` channels, `MsgSendPulse` at an explicit priority | [`src/safety/safety.c`](src/safety/safety.c), [`src/plant/plant.c`](src/plant/plant.c), [`src/chaos/chaos.c`](src/chaos/chaos.c) |
| Resource manager `/dev/infusion/pump` with custom devctl codes | [`src/plant/plant.c`](src/plant/plant.c) |
| Priority-driven scheduling, SCHED_FIFO and SCHED_RR (demotion test) | [`src/common/lf_util.c`](src/common/lf_util.c), [`src/ctl/ctl.c`](src/ctl/ctl.c) |
| POSIX shared memory with release/acquire publication | [`src/common/lf_util.c`](src/common/lf_util.c), [`src/common/lf_common.h`](src/common/lf_common.h) |
| `spawn()` and `waitpid()` supervision | [`src/safety/safety.c`](src/safety/safety.c) |
| slog2 logging (`slog2_register()`, `slog2f()`) into a memory buffer, so logging never delays the heartbeat | [`src/safety/safety.c`](src/safety/safety.c) |

## Platform hardening

Only the supervisor may close or open the valve, and the supervisor itself is restarted by the platform.

- One writer per actuator. `inf-ctl`, `inf-gateway` and `inf-chaos` drop root at start and run as uid 2010, 2020 and 2030 (`lf_drop_to()` in `src/common/lf_util.c`). They call `procmgr_ability()` to deny and lock `SETUID` and `SPAWN_SETUID`, then `setuid()` and `setgroups(0, NULL)`. `pidin abilities` on the target shows both locked.
- The pump resource manager checks the sender of every latch devctl with `iofunc_client_info_ext()` (`src/plant/plant.c`). Only the supervisor (euid 0) passes; any other process gets `EPERM`. The `rogue_latch` fault tries exactly this from the fault injector and is logged as "Blocked by policy".
- Operator acknowledges reach the supervisor as a QNX message (`lf_ack_t`) and are accepted only from the supervisor's own uid or the dashboard uid.
- System Launch and Monitor (`slm`, priority 57, `scripts/target/slm.xml`) restarts `inf-safety` if it dies. The restarted supervisor rebuilds its state from shared memory and keeps the valve shut until the controller is READY plus 5 clean heartbeats.
- Hold-on-death in the pump: every latch command also carries a flag that says whether the current drug must stop without supervision (HOLD drugs, Stop mode, an open hold, the repeated-fault cap). When the supervisor process dies the kernel closes its connection to the pump resource manager, and `close_ocb` shuts the valve at once if the flag is set. The pump open uses `O_CLOEXEC` so spawned children never keep that connection alive. Measured: insulin latched after 20 of 20 supervisor kills, norepinephrine kept flowing after 20 of 20 (`docs/proof/safety-death.log`, `tests/safety_death_proof.sh`).
- Repeated-fault cap: a 4th controller restart within 60 s, or fault gaps (RESUME drugs) or over-delivery (any drug) adding up to more than 3 times the drug budget within 10 minutes, switch every drug to HOLD with alarm "Repeated fault" until a nurse acknowledges (`lf_storm_*` in `src/common/lf_ledger.c`, `docs/proof/storm-crc.log`).
- Controller state integrity: the controller seals its shared-memory block with a sequence number and CRC-32 after every control step and command. A restarted controller that finds a bad CRC starts cold from the prescribed order, and the supervisor counts the event. With an integrator of 512 and a rate of 37 times the order written into the block, the new controller ran at the 5 mL/h order (`docs/proof/storm-crc.log`).
- Dead-man in the pump: if the supervisor stops refreshing the latch for 45 ms, the pump closes the valve on its next 5 ms step. The `kill_safety` fault exercises this; evidence in `docs/proof/safety-restart.log`.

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
| `POST /api/fault?type=kill_ctl\|hang_ctl\|cpu_hog\|kill_gateway\|occlude\|bounce\|clear` | inject one fault |
| `POST /api/suite?runs=N`, `GET /api/suite` | run every fault N times for the current drug and mode |
| `GET /api/report`, `GET /api/report.csv` | every scored episode |

## Reproduce the experiment

```sh
make test                                   # host unit tests: ledger, hold, timeout, refill, precision
tests/hold_proof.sh                         # insulin held 12 s without ack, then released by ack
tests/fault_suite.sh 20                     # 3 modes x 2 drugs x 6 faults x 20 runs
python3 tests/summarize.py docs/proof/journal-n20.csv
```

How each number is measured, and on what setup: [docs/proof/README.md](docs/proof/README.md).

## Results (N=20 per cell)

Pass counts per supervisor mode. "None" has no watchdog, "Stop" behaves like current pumps (latch and wait for a nurse for every drug), "Drug-aware" is this project. Full table with median gap and max over-delivery: [docs/proof/summary-n20.md](docs/proof/summary-n20.md).

| Drug | Fault | None | Stop | Drug-aware |
|---|---|---|---|---|
| Norepinephrine (Resume) | Kill controller | 20/20 | 0/20 | 20/20 |
| Norepinephrine (Resume) | Freeze controller | 20/20 | 0/20 | 19/19 |
| Norepinephrine (Resume) | CPU hog | 20/20 | 20/20 | 20/20 |
| Norepinephrine (Resume) | Kill dashboard server | 20/20 | 20/20 | 20/20 |
| Norepinephrine (Resume) | Kinked line | 0/20 | 0/20 | 0/19 |
| Norepinephrine (Resume) | Key bounce (10 x order) | 0/20 | 0/19 | 20/20 |
| Insulin (Hold) | Kill controller | 0/20 | 20/20 | 20/20 |
| Insulin (Hold) | Freeze controller | 0/20 | 20/20 | 20/20 |
| Insulin (Hold) | CPU hog | 20/20 | 20/20 | 20/20 |
| Insulin (Hold) | Kill dashboard server | 20/20 | 20/20 | 20/20 |
| Insulin (Hold) | Kinked line | 20/20 | 19/19 | 18/20 |
| Insulin (Hold) | Key bounce (10 x order) | 0/20 | 1/20 | 20/20 |

- Stop mode fails norepinephrine on every controller fault: the line stays closed for a median 2.96 s against a 1.0 s budget, and that is with a scripted nurse who answers in 3 s.
- Drug-aware mode keeps norepinephrine flowing through a killed controller with a median gap of 0.000 s, and latches insulin within a median 0 ms (kill) and 29 ms (freeze).
- No supervision passes norepinephrine controller faults but fails insulin, because nothing closes the valve.
- Key bounce over-delivers 0.114 mL of norepinephrine and 0.068 mL of insulin without the rate cap; with the cap it is 0.0023 mL and 0.0014 mL.
- A kinked norepinephrine line fails in every mode. The kink stops delivery for 3 s and no software can clear it; drug-aware mode raises a no-flow alarm when the 1 s budget is used up.
- The two insulin kinked-line failures and the cells with 19 runs come from spontaneous watchdog trips under emulation, explained in [docs/proof/README.md](docs/proof/README.md).

### Hardened build, drug-aware only (N=20 per cell, 8 faults)

After the platform hardening above, the drug-aware arm was run again with two more faults: killing the supervisor itself and a rogue latch attempt from the fault injector. 300 of 320 episodes passed. All 20 failures are the norepinephrine kinked line (gap over budget, median 3.1 s). Killing the supervisor passed 40 of 40: `slm` restarted it within 17 to 34 ms, and in the 2 runs where the dead-man fired first the valve was closed 41 and 45 ms after the kill. The rogue latch was refused 40 of 40 times. Full table: [docs/proof/summary-n20-v4.md](docs/proof/summary-n20-v4.md).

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

## License

MIT, see [LICENSE](LICENSE).
