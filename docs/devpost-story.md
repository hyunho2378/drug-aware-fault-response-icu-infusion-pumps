# Drug-Aware Fault Response for ICU Infusion Pumps

Tagline: When pump software fails, keep the vasopressor flowing and hold the insulin, then prove it in seconds and millilitres.

## Inspiration

We read the manuals of seven infusion pump families. All of them stop the infusion on a software error and wait for a person. In 2021 Baxter told hospitals that a processor overloaded by network traffic sends the Spectrum IQ watchdog into a "fail-safe mode which stops all pump processes, including delivery of fluid to the patient".

For many drugs that stop is right. For norepinephrine it is not: its half-life is 1 to 3 minutes, and pressure falls soon after it stops. On the other hand, a pump that restarts on its own can hurt a patient on insulin or a sedative. ISMP reported a dexmedetomidine infusion programmed at 35 mL/h that ran in at about 800 mL/h.

In Korean adult ICUs, one day-shift nurse looks after 2.8 patients on average, and 5.0 in combined ICUs (Korean Society of Critical Care Medicine, 2020 white paper). When an alarm goes off, the nurse is often at another bed.

Other entries in this hackathon pick one answer for every drug: always stop, or always keep going. We wanted the pump to know which answer fits the drug.

## What it does

- A drug table gives each drug a gap budget (seconds without drug) and an over-delivery budget (mL), plus a policy: Resume or Hold.
- A supervisor process on QNX watches the controller's 100 Hz heartbeat. After 35 ms of silence, or when the controller dies, it closes the valve and restarts the controller.
- Resume drugs (norepinephrine, epinephrine, epoprostenol) reopen on their own once the new controller is healthy.
- Hold drugs (insulin, dexmedetomidine) stay closed until a nurse acknowledges that exact hold.
- An independent rate cap closes the valve when measured flow stays above the order for 100 ms, for example after a key bounce enters 10 times the order.
- A dose ledger scores every fault: gap seconds, over-delivery mL, time to latch, time to resume, pass or fail against the drug's budgets.
- The dashboard shows the drug, whether it is going in, and the two numbers against their limits. A Tests view runs the full fault suite and exports the report as CSV.

## How we built it

- Five QNX processes in C: supervisor (priority 58), pump hardware model as a resource manager at `/dev/infusion/pump` (56), flow controller (50), fault injector (40), HTTP gateway (35).
- Heartbeats and timer ticks are pulses with explicit priorities. The supervisor, pump and fault injector use `_NTO_CHF_FIXED_PRIORITY` channels, so a starved client cannot lower the watchdog's priority.
- The valve has one writer: one devctl code per actuator, only the supervisor sends LATCH, and the pump driver has no root exception for the motor, the tube kink or the refill.
- Two shared-memory blocks: the supervisor's decisions (drug, mode, order, hold, ledger) and the controller's output, which the supervisor checks and rebuilds if the file is cut or removed. Every other process maps them read only and asks the supervisor by message, which checks the sender's user id. Slots are published with release/acquire ordering.
- The supervisor starts and restarts every process with `spawn()` and `waitpid()` in a helper thread, so its 5 ms loop never blocks, and logs to slog2 with `slog2_register()` and `slog2f()`.
- System Launch and Monitor (`slm`) restarts the supervisor itself. The restarted instance adopts the running processes from shared memory.
- Pump, controller, gateway and fault injector drop root at start with `procmgr_ability()` and `setuid()`. The pump resource manager checks the sender of every write command with `iofunc_client_info_ext()`: only the supervisor moves the valve, only the controller drives the motor. The dashboard server maps both blocks read only, changes the pump only through POST calls and asks the supervisor for every change, which checks the drug library limits. The `rogue_latch` fault proves the refusal.
- QNX 8.0 has no adaptive partitioning, so CPU isolation comes from priorities: supervisor 58 and pump 56 above the controller, which can be demoted to 9 so that CPU hogs starve it.
- The pump has two last lines of defence: a 45 ms dead-man if the supervisor goes silent, and hold-on-death, which shuts the valve in `close_ocb` the moment a dead supervisor's connection closes while a HOLD drug runs.
- A repeated-fault cap turns every drug into HOLD after a 4th controller restart in 60 s, and the controller's shared state carries a CRC-32 so a corrupted block is never resumed from.
- The dashboard is React, fed by server-sent events at 20 Hz.
- The supervisor mode is a runtime switch (None, Stop, Drug-aware), so the same binaries produce all three arms of the experiment.

## Challenges we ran into

- Our first version reopened the valve for insulin about 50 ms after a restart, because the latch release looked only at controller health. An independent code review caught it. Holds now carry a generation number, and only an acknowledge of that generation opens the valve.
- The fault injector and the supervisor shared one read-modify-write devctl, so the injector could have reopened a latched valve. We split the device interface into one command per actuator.
- Float volume counters lost every step at 2 mL/h once the counter passed 16 mL. All volumes are now double, with a unit test at 70 mL.
- Killing the supervisor first left insulin dosing in 18 of 20 runs, because the restart manager was faster than the dead-man. Hold-on-death in the pump made it 20 of 20. A second bug hid behind it: spawned children inherited the supervisor's pump connection, so its close never reached the pump until we opened it with `O_CLOEXEC`.
- A kinked line at 5 mL/h never reaches the pressure alarm within the 1 s budget. The supervisor now raises a no-flow event from measured delivery once the budget is used up.

## Accomplishments that we're proud of

- 960 scheduled fault episodes (961 scored, with 1 extra spontaneous trip): 3 supervisor modes x 2 drugs x 8 faults x 20 runs, all from one script on the current code.
- Drug-aware mode passed norepinephrine controller kill and freeze 40 of 40 times with a median gap of 0.007 s and 0.009 s. Stop mode, which behaves like current pumps, passed 0 of 39, with a median gap of 2.97 s against a 1.0 s budget. Totals: None 240 of 320, Stop 215 of 320, Drug-aware 297 of 321; insulin passed 157 of 160 in Drug-aware mode (3 watchdog trips under emulation).
- Insulin stayed latched for 12 s with no acknowledge, a start without acknowledge was refused, and only the acknowledge opened the valve (docs/proof/hold-proof.log).
- A 10 x key bounce entry is cut to the drug library maximum (2 x the order), and with the rate cap it over-delivered at most 0.0004 mL of norepinephrine and recovered in a median 0.051 s. Without supervision the wrong rate ran until the nurse noticed after 9 s: at most 0.0123 mL.
- Supervisor killed 20 times per drug on the final image: insulin latched 20 of 20, norepinephrine kept flowing 20 of 20. In the experiment, norepinephrine passed 20 of 20 (19 without any valve closure).
- The result does not hinge on the 1 s budget alone. In Stop mode the gap is the nurse's response time; with the restart times measured on real ICU pumps (median 7.5 to 17.5 s, maximum 444 s) norepinephrine misses the 1 s budget in every case, 0 of 39 (docs/proof/sensitivity-v9.md).
- Independent reviews found and we fixed issues over nine rounds, among them an acknowledge that did not check which hold it belonged to, one shared memory block that every process could write, and a supervisor loop that waited on process starts; 98 host unit tests cover the ledger, hold, repeated-fault and CRC rules.

## What we learned

- On QNX, priority inheritance through messages is a feature you have to switch off on purpose for a watchdog.
- "Fail safe" needs a drug name before it means anything.
- A number per fault (seconds, millilitres) settles arguments that a green or red light cannot.

## What's next

- Interviews with ICU nurses and pump firmware engineers to replace our budget targets with values from practice.
- A 5-second glance test of the dashboard with nursing students.
- A secpol policy for the image on top of the per-process uid and ability drop.
- A run on a real ARM board with a physical pump mechanism.
- More drugs and per-patient budgets set at order entry.

## Built with

C, QNX Neutrino 8.0, QNX SDP 8.0, QEMU, React, Vite, lucide-react, Python (report summary), Bash.
