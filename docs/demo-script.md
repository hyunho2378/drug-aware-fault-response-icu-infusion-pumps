# Demo video script (3:00)

Setup before recording: QNX image running, dashboard at http://127.0.0.1:8080 in a 1440 x 900 window, dark theme, Monitor view, drug Norepinephrine, supervisor Drug-aware, pump running at 5 mL/h. Counters reset. A completed N=20 report is on disk for the last scene.

## 0:00 to 0:20 Problem

- Screen: the dashboard idle on Monitor, budget HUD visible (Norepinephrine, Infusing 5.0 mL/h, Gap and Over-delivery).
- Narration: "When infusion pump software fails, today's pumps stop the infusion, whatever the drug. For norepinephrine, with a half-life of one to three minutes, that stop is the danger. For insulin or a sedative, a pump that restarts on its own is the danger."

## 0:20 to 0:40 The rule

- Screen: open the inspector Therapy section. Point at Gap budget 1.0 s, Over budget 0.10 mL, On fault Resume. Switch the drug select to Insulin for a second (30.0 s, 0.05 mL, Hold), then back to Norepinephrine.
- Narration: "Each drug gets two numbers: how many seconds it may be missing, and how many millilitres too much it may get. And one decision: resume or hold."

## 0:40 to 1:05 Norepinephrine: kill the controller

- Screen: click Tests in the rail, then Kill. The Controller node shows Restarted, the Pump node shows Delivering, the flow line on the chart barely dips. Budget HUD: Gap stays under 1.00 s, "Within limits".
- Narration: "We kill the flow controller. The supervisor on QNX sees it, closes the valve, restarts the controller and reopens in about 80 milliseconds. The patient is never without drug for more than the budget."

## 1:05 to 1:35 Insulin: same fault, opposite answer

- Screen: switch drug to Insulin, wait for Infusing 3.0 mL/h. Click Kill. HUD turns to "Held, valve closed" in red and shows the "Resume infusion" button. Pump node: Held, Valve closed. Wait 5 seconds on screen.
- Narration: "Same fault, insulin. Now the valve stays closed. A restart could over-deliver, so the pump waits for a nurse. Start is refused until this exact hold is acknowledged."
- Screen: click "Resume infusion". HUD back to Infusing.

## 1:35 to 1:55 Key bounce

- Screen: drug Norepinephrine. Click Key bounce. Chart shows a short spike cut off, Findings show "Over rate" briefly, Over-delivery reads about 0.002 mL against max 0.100 mL.
- Narration: "A key bounce sends ten times the order. An independent rate cap in the supervisor closes the valve within about 120 milliseconds and puts the order back."

## 1:55 to 2:35 The test suite

- Screen: Tests view, runs 5, click Run suite. Progress bar moves; results list fills with Pass rows. Then open the saved N=20 report (docs/proof/summary-n20-v5.md or the CSV in a spreadsheet) and highlight three rows: Norepinephrine Kill controller (None 19/19, Stop 0/20, Drug-aware 20/20), Insulin Kill controller (None 0/19, Stop 20/20, Drug-aware 20/20), Key bounce (None 0/20 and Stop 0/20, Drug-aware 20/20 for both drugs).
- Narration: "Every fault is scored automatically. We ran eight faults, two drugs and three supervisors, twenty times each: 960 episodes. No supervision fails insulin. A stop-everything pump fails norepinephrine. Drug-aware passes both."

## 2:35 to 2:50 How it runs on QNX

- Screen: Monitor view, process diagram. Hover Supervisor (priority 58), Pump (resource manager /dev/infusion/pump), Controller (100 Hz).
- Narration: "Five QNX processes. Heartbeats are pulses with fixed priority, the valve is a resource manager with a single writer, and the supervisor restarts anything that dies."

## 2:50 to 3:00 Close

- Screen: budget HUD on Norepinephrine, Infusing, Within limits. Title card: Drug-Aware Fault Response for ICU Infusion Pumps, repository URL.
- Narration: "Drug-Aware Fault Response for ICU Infusion Pumps. Keep the vasopressor flowing, hold the insulin, and show the numbers."
