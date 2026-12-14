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
- `journal-n20-v6.csv`, `summary-n20-v6.md`, `suite-n20-v6.log`, `sensitivity-v6.md`: the full experiment, `tests/fault_suite.sh 20` and `tests/collect_v6.sh`. It covers 3 supervisor modes, 2 drugs and 8 faults, with 20 runs each (960 episodes). Older runs (v4, v5) stay as history.
- `journal-n5.csv`, `summary-n5.md`: the earlier N=5 run on the v1 code, before the review fixes. It is kept for the record and superseded by n20.

## The nurse in the experiment

The suite plays the nurse with fixed delays:

- It acknowledges 3 s after each fault.
- A kinked line is freed after 3 s.
- A key bounce (10 x the order) is noticed and re-entered after 9 s.

In STOP mode the gap of a held norepinephrine line is therefore about 3 s. A real bedside response is often longer: one ICU study reports a median of 7.5 to 17.5 s and up to 444 s.

## Reproduce

```
make test                          # host unit tests of the ledger and hold rules
scripts/mkimage.sh                 # QNX image (needs the QNX SDP environment)
tests/hold_proof.sh                # against the running target on :8080
tests/fault_suite.sh 20            # about 2 hours under emulation
python3 tests/summarize.py docs/proof/journal-n20-v6.csv
```

## Reading summary-n20-v6.md

- `journal-n20-v6.csv` holds the 960 episodes of the N=20 run. Rows of an earlier smoke test on the same disk image were cut off.
- **Drug-aware mode** passed every fault for both drugs except one:
  - Norepinephrine with a kinked line, 0 of 20 runs. The kink stops delivery for 3 s whatever the software does, against a 1 s budget. The supervisor raises a no-flow event after 1 s and the rate cap catches the release bolus, but it cannot clear the kink.
- **Stop mode** (how current pumps behave) fails norepinephrine on every controller fault: the line stays held about 3 s until the scripted acknowledge. It passes insulin.
- **No supervision** fails insulin on controller faults, because nothing latches the valve. It fails both drugs on key bounce, which nothing clears (0.0126 and 0.0074 mL over, limited by the drug library maximum).
- Some rows show 19 runs. In those runs a spontaneous trip had already opened an episode, and the injected fault was scored inside it. They appear at the end of the summary as episodes without an injected fault.

## Emulation timing

Under QEMU TCG the controller's heartbeat sometimes arrives 36 to 58 ms apart, against a 35 ms watchdog. The supervisor then trips exactly as it would for a real stall.

Two consequences in the N=20 run:

- It produced 4 episodes without an injected fault.
- It caused both insulin kink failures. A spontaneous trip came right after the scripted acknowledge and started a new hold. The script does not acknowledge twice, so that hold stayed latched past the 10 s timeout. The valve stayed closed, which is the intended behaviour for a held line, but the run is scored as a fail.

After boot, the supervisor's log goes to slog2 instead of the serial console, because console writes at priority 58 made these stalls more frequent.
