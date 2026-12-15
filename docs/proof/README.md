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
- `journal-n20-v9.csv`, `summary-n20-v9.md`, `suite-n20-v9.log`, `sensitivity-v9.md`: the full experiment, `tests/fault_suite.sh 20` and `tests/collect_v9.sh`. It covers 3 supervisor modes, 2 drugs and 8 faults, with 20 runs each (960 episodes). v4 to v6 stay as history; their scoring rules were weaker (10 s timeout, a kill_safety exemption for an unclosed valve, rogue latch scored on flow only), so they are not comparable.
- `safety-death-final-image.log`, `safety-restart.log`, `hold-proof.log`, `storm-crc.log`: proofs rerun on the v9 image with `tests/safety_death_proof.sh`, `tests/safety_restart_proof.sh`, `tests/hold_proof.sh` and `tests/storm_crc_proof.sh`. `ctl-gap.log` (`tests/ctl_gap_proof.sh`) and `block-proof.log` (`tests/block_proof.sh`) are the controller-gap and controller-block proofs.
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
python3 tests/summarize.py docs/proof/journal-n20-v9.csv
```

## Reading summary-n20-v9.md

- `journal-n20-v9.csv` holds the 961 episodes of the N=20 run (the last 961 rows of the run's journal; the 21 rows before are warm-up and proof runs). 7 of the 961 are spontaneous watchdog trips without an injected fault; 6 took a run's place, so some cells show 19 runs, and the 7th was added.
- **Drug-aware mode** passed every fault for both drugs except the norepinephrine kinked line (0 of 20) and one insulin kinked-line run with a watchdog trip. The kink stops delivery for 3 s whatever the software does, against a 1 s budget. The supervisor raises a no-flow event after 1 s and the rate cap catches the release bolus, but it cannot clear the kink. Total 297 of 321 (norepinephrine 140 of 161, insulin 157 of 160), the rest being 3 spontaneous trips.
- **Stop mode** (how current pumps behave) fails norepinephrine on controller, supervisor and key bounce faults and on the kink: the line stays held about 3 s until the scripted acknowledge. It passes insulin 157 of 160 (the misses are spontaneous trips and one `timing_trip`). Total 215 of 320 (norepinephrine 58 of 160).
- **No supervision** passes norepinephrine except the kink (140 of 160) and fails insulin on kill controller, freeze controller and kill supervisor, because nothing latches the valve and the pump arms no dead-man. A key bounce passes in this run: the nurse re-enters the rate after 9 s, and the over-delivery (0.0123 and 0.0074 mL, limited by the drug library maximum) stays inside the budget. Total 240 of 320 (norepinephrine 140, insulin 100).
- Seven episodes had no injected fault (spontaneous watchdog trips: 3.1 to 5.3 s gaps in Stop mode and in Drug-aware insulin, one 0.1 s gap in Drug-aware norepinephrine); all 7 failed as `timing_trip`.
- The rogue latch passes only when the pump driver's refusal counter moved during the episode. 119 of 120 runs passed; the miss is a Stop-mode norepinephrine run in which a watchdog trip closed the valve on its own (1.83 s gap, `gap_over`).
- Dead-man and hold-on-death on the final image: `safety-death-final-image.log` (insulin latched after 20 of 20 supervisor kills, norepinephrine after 0 of 20). In the experiment 19 of the 20 Drug-aware norepinephrine kills left the valve open; in 1 the dead-man closed it (191 ms, gap 0.013 s).
- Controller gone for good (`ctl-gap.log`): the restart is blocked, the valve is latched from the first trip, and 3 s later the supervisor records "No healthy controller" and keeps the valve held and the watchdog alarm up. `block-proof.log`: the controller's state block is truncated and then unlinked from a root shell; the supervisor stays up and rebuilds it, norepinephrine keeps flowing with the alarm showing, insulin stays shut until acknowledged.

## Emulation timing

Under QEMU TCG the controller's heartbeat sometimes arrives 36 to 58 ms apart, against a 35 ms watchdog. The supervisor then trips exactly as it would for a real stall.

One consequence in the N=20 run: a few runs were scored `timing_trip` (Stop mode: 1 kink, 2 key bounce, 1 gateway kill; Drug-aware insulin: 1 kink). A watchdog trip during a kink, key bounce, gateway kill or rogue latch is scored as a failed run (`timing_trip`), so these stalls are not hidden inside a pass.

After boot, the supervisor's log goes to slog2 instead of the serial console, because console writes at priority 58 made these stalls more frequent.
