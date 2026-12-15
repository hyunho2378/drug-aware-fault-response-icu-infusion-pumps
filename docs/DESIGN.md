# Design decisions

## 1. The safe state depends on the drug

Every pump manual we read (BD Alaris, Plum 360, Baxter Spectrum IQ, Fresenius Agilia SP, B. Braun Infusomat Space, Mindray BeneFusion, Graseby MI20) stops the infusion on a software or system error. For a vasopressor that stop is the hazard; for insulin or a sedative it is the safe state. The supervisor therefore reads one policy field per drug (Resume or Hold) and two budgets that turn "was the response right" into numbers.

## 2. Separate processes, one writer per actuator

| Process | Priority | Owns |
|---|---|---|
| inf-safety | 58 FIFO | watchdog, valve latch, dose ledger, rate cap, process restart |
| inf-plant | 56 | pump hardware model behind `/dev/infusion/pump` |
| inf-ctl | 50 FIFO | 100 Hz flow PID, motor command |
| inf-chaos | 40 | fault injection, test suite |
| inf-gateway | 35 | HTTP API, SSE stream, journal |

- Two shared-memory blocks. The supervisor block (`/infusion_sup`: drug, mode, order, process table, hold, repeated-fault cap, ledger, results) is root:root 0644 and written only by `inf-safety`; the controller block (`/infusion_telem`: samples, events, controller state) belongs to `inf-ctl`, and the supervisor also writes its event ring and counters. The supervisor checks the block's inode, size and link every 100 ms and catches a fault on its mapping, so a controller that truncates or unlinks the file cannot stop the supervisor; the block is rebuilt and the controller restarts idle-safe with the alarm. Every other process maps both read only. Drug, mode and order changes go to the supervisor as messages from the dashboard server's uid, and event reports and suite progress from the fault injector's uid; they are checked against the drug library (maximum rate, bolus rate) before they are written. Heartbeat and READY pulses on the supervisor's channel must come from the controller's uid. The pump checks the sender of every write command, with no root exception except the latch: latch from the supervisor (euid 0), motor from the controller, tube kink from the fault injector, refill from the dashboard server. The controller channel takes messages only from the dashboard server and the fault injector, the fault injector's channel only from the dashboard server, and the supervisor takes an acknowledge only from the dashboard server and only for the hold that is open now while the controller is healthy.
- The valve latch has one writer: inf-safety. The pump device takes one devctl per command (LATCH, MOTOR, OCCLUDE, REFILL), so the fault injector can kink the line but cannot reach the latch.
- inf-safety re-applies the latch it wants on every tick, so a restarted pump driver cannot come back with the valve open.
- The supervisor never writes the controller's state block while the controller runs. It raises requests (`sup_hold`, `sup_alarm`, `rate_fix_seq`) that the controller follows.

## 3. Watchdog and restart

- The controller sends a heartbeat pulse every 10 ms at its own priority (50, or 9 when demoted; a non-root process may not raise a pulse above itself). The supervisor's channel is `_NTO_CHF_FIXED_PRIORITY`, so the thread that receives it runs at 58 whoever sends, and a starved controller cannot slow the supervisor that watches it.
- 35 ms without a heartbeat, or a dead controller reported by `waitpid`, latches the valve and restarts the controller with `spawn()`. The `spawn()`, the wait for a killed process to disappear and the retry delay run in a helper thread at priority 54; the 5 ms supervisor loop only sets a request and picks up the result from a pulse, so it never blocks on process creation.
- The controller keeps its integrator, rate and bolus state in shared memory, so a restart continues where it stopped.
- Heartbeats count only after READY from the new instance. After 5 clean heartbeats the controller is healthy again.
- A controller that dies while recovering, or is not healthy after 2 s, is restarted again with the valve latched.

## 4. Hold until this exact hold is acknowledged

- Every hold gets a new generation number. The controller shows the alarm; the bedside screen reads the generation from the stream and sends it back with the acknowledge to the dashboard server, which passes it to the supervisor.
- The valve opens only when the acknowledged generation equals the current hold. An acknowledge that was in flight when a new hold started cannot open it.
- Start and bolus are refused while a hold or alarm is active.

## 5. Dose ledger

- Runs inside inf-safety every 5 ms and reads the delivered volume from the pump device.
- Gap: time while infusing is intended and the 50 ms rate is below half of the order.
- Over-delivery: summed in 50 ms blocks, each adding max(0, delivered minus expected), so ripple cancels and separate bursts add up.
- An episode starts at a fault or trip and ends after 2 s back within 20% of the order, or after an acknowledge for held lines, or at a 20 s timeout (longer than the 9 s wait of the unsupervised key bounce).
- The ledger is plain C without QNX headers ([`src/common/lf_ledger.c`](../src/common/lf_ledger.c)) and runs in host unit tests.

## 6. Rate cap independent of the controller

- Limit: order x cap while infusing, 1.2 x the drug's bolus rate during a bolus, 1 mL/h while stopped (free flow).
- Above the limit for 100 ms, the valve closes. Resume drugs get the order written back and reopen once after 200 ms; a second cap trip within 10 s, and every Hold drug, stays held until a nurse acknowledges. The cap is active in Stop mode as well.
- A 0.6 s grace follows a deliberate change of order, so motor lag is not counted as overdose.

## 7. Comparison arms built in

The supervisor mode is a runtime switch, so the same binaries produce all three arms of the experiment:

- None: no watchdog, a dead controller is restarted without touching the valve.
- Stop: latch and wait for a nurse for every drug, as current pumps do.
- Drug-aware: the policy from the drug table.

## 8. Measurement

Only our own processes' `CLOCK_MONOTONIC` readings are reported: gap, over-delivery, time to latch and time to resume. See [proof/README.md](proof/README.md).

## 9. Dashboard

- The first thing on screen is the drug, whether it is going in, and the two budget numbers against their maximum.
- When a hold is active, the next action ("Resume infusion") sits next to those numbers at every screen width.
- Fault injection lives in the Tests view, away from the monitoring view.

## 10. Supervisor death, repeated faults and corrupted state

- Hold-on-death. The safe state without a supervisor follows the same drug rule. The supervisor sends a hold-on-death flag with every latch refresh; the pump resource manager latches the valve in `close_ocb` when the supervisor's connection closes and the flag is set. This is independent of how fast `slm` restarts the supervisor. RESUME drugs keep dosing and the restarted supervisor adopts them.
- Repeated faults. Automatic resumption is safe only while faults are rare. A 4th controller restart within 60 s, or gaps and over-delivery above 3 times the drug budget within 10 minutes, hold every drug until acknowledged. The suite resets the counters at the start of each run, because each run models an independent fault; `tests/storm_crc_proof.sh` exercises the cap without that reset.
- Corrupted state. The controller block in shared memory is sealed with a sequence number and CRC-32. A bad block is never trusted, not even its running flag: the controller starts cold from the order with an alarm that a nurse acknowledges (a drug that holds, or a pressor the supervisor last saw stopped, stays idle until started; a pressor the supervisor last saw running goes on at the order), and the valve still needs READY plus 5 clean heartbeats before it opens.
