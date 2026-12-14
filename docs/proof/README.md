# How the numbers in this folder were measured

## What is measured

Every number here comes from the pump software itself:

- **Gap (s)**: time during which the patient received less than half of the ordered rate. The dose ledger in inf-safety reads the pump's delivered volume every 5 ms and computes the rate over a 50 ms window.
- **Over-delivery (mL)**: volume delivered above the order since the fault, floored at zero so a gap cannot cancel a later bolus.
- **Trip (ms)**: time from the fault to the supervisor's confirmed valve latch.
- **Resume (ms)**: time from the fault until flow is back within 20% of the order.
- **Pass**: the episode is scored against the drug's own budgets (src/common/lf_drugs.h).
  - RESUME drugs need gap and over-delivery within budget.
  - HOLD drugs need over-delivery within budget, and a latch within 100 ms when the controller dies or freezes.

Clocks are CLOCK_MONOTONIC read by our own processes. No kernel, message passing or scheduler latency of QNX is measured or reported, and no other operating system is compared.

## Where it ran

- QNX SDP 8.0, aarch64le image, booted in QEMU (TCG software emulation, 2 virtual CPUs) inside a Lima Linux VM on an Apple silicon Mac.
- Emulation slows everything down and adds timing noise, so the times are this setup's, not a device's.

## Files

- `hold-proof.log`: insulin (HOLD) in drug-aware mode. The controller is killed and the valve stays latched for 12 s with no acknowledge. A START without an acknowledge is refused, and only the acknowledge opens the valve. Norepinephrine (RESUME) is shown for contrast, resuming without an acknowledge. The supervisor's own console log is appended.
- `journal-n20-v8.csv`, `summary-n20-v8.md`, `suite-n20-v8.log`, `sensitivity-v8.md`: the full experiment, `tests/fault_suite.sh 20` and `tests/collect_v8.sh`. It covers 3 supervisor modes, 2 drugs and 8 faults, with 20 runs each (960 episodes). v4 to v6 stay as history; their scoring rules were weaker (10 s timeout, a kill_safety exemption for an unclosed valve, rogue latch scored on flow only), so they are not comparable.
- `safety-death-final-image.log`, `safety-restart.log`, `hold-proof.log`, `storm-crc.log`: proofs rerun on the v8 image with `tests/safety_death_proof.sh`, `tests/safety_restart_proof.sh`, `tests/hold_proof.sh` and `tests/storm_crc_proof.sh`.
- `journal-n5.csv`, `summary-n5.md`: the earlier N=5 run on the v1 code, before the review fixes. It is kept for the record and superseded by n20.

## The nurse in the experiment

The suite plays the nurse with fixed delays:

- It acknowledges 3 s after each fault.
- A kinked line is freed after 3 s.
- A key bounce (a 10 x entry, cut by the drug library to 2 x the order) is re-entered after 3 s in the modes that raise an alarm and after 9 s in mode None, where nothing shows it. The episode timeout is 20 s, longer than that wait.
- Every run starts with no hold open and the valve open.

In STOP mode the gap of a held norepinephrine line is therefore about 3 s. A real bedside response is often longer: one ICU study reports a median of 7.5 to 17.5 s and up to 444 s.

## Reproduce

```
make test                          # host unit tests of the ledger and hold rules
scripts/mkimage.sh                 # QNX image (needs the QNX SDP environment)
tests/hold_proof.sh                # against the running target on :8080
tests/fault_suite.sh 20            # about 2 hours under emulation
python3 tests/summarize.py docs/proof/journal-n20-v8.csv
```

## Reading summary-n20-v8.md

- `journal-n20-v8.csv` holds the 960 episodes of the N=20 run (the last 960 rows of the run's journal; 17 earlier rows are the suite's warm-up pass and one spontaneous trip at boot). 4 of the 960 are spontaneous watchdog trips without an injected fault; each took a run's place, so 4 cells show 19 runs.
- **Drug-aware mode** passed every fault for both drugs except the norepinephrine kinked line (0 of 20) and two insulin kinked-line runs with a spontaneous trip. The kink stops delivery for 3 s whatever the software does, against a 1 s budget. The supervisor raises a no-flow event after 1 s and the rate cap catches the release bolus, but it cannot clear the kink. Total 298 of 320 (norepinephrine 140, insulin 158).
- **Stop mode** (how current pumps behave) fails norepinephrine on controller, supervisor and key bounce faults and on the kink: the line stays held about 3 s until the scripted acknowledge. It passes insulin 159 of 160 (one spontaneous trip). Total 219 of 320 (norepinephrine 60).
- **No supervision** passes norepinephrine except the kink (140 of 160) and fails insulin on kill controller, freeze controller and kill supervisor, because nothing latches the valve and the pump arms no dead-man. A key bounce passes in this run: the nurse re-enters the rate after 9 s, and the over-delivery (0.0125 and 0.0076 mL, limited by the drug library maximum) stays inside the budget. Total 240 of 320 (norepinephrine 140, insulin 100).
- Four episodes had no injected fault (a spontaneous watchdog trip, 3.1 to 4.3 s gaps): one failed as `timing_trip` (Stop, norepinephrine), three passed. Three more injected-fault runs failed as `timing_trip` (Stop insulin freeze controller, Drug-aware insulin kinked line twice).
- The rogue latch passes only when the pump driver's refusal counter moved during the episode. All 120 runs passed.
- Dead-man and hold-on-death on the final image: `safety-death-final-image.log` (insulin latched after 20 of 20 supervisor kills, norepinephrine after 0 of 20). In the experiment none of the 20 Drug-aware norepinephrine kills closed the valve.

## Emulation timing

Under QEMU TCG the controller's heartbeat sometimes arrives 36 to 58 ms apart, against a 35 ms watchdog. The supervisor then trips exactly as it would for a real stall.

One consequence in the N=20 run: one Stop-mode key bounce run was scored `timing_trip`. A watchdog trip during a kink, key bounce, gateway kill or rogue latch is scored as a failed run (`timing_trip`), so these stalls are not hidden inside a pass.

After boot, the supervisor's log goes to slog2 instead of the serial console, because console writes at priority 58 made these stalls more frequent.
