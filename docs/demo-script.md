# Demo video script

Recorded on the QNX 8.0 image in QEMU, dashboard at http://127.0.0.1:8080, 1600 x 790 plus a subtitle band, exported at 1920 x 1080. Voice: en-US-AndrewNeural. Subtitles show the written form; the voice line uses spoken forms (Q N X, milliliters).

## s01
- Screen: Bedside, norepinephrine infusing, 60 s flow trend.
- Subtitle: When pump software fails, today's pumps stop the drug. Every drug, the same way.

## s02
- Screen: Same.
- Subtitle: For norepinephrine, the stop is the danger. For insulin, an automatic restart is.

## s03
- Screen: Engineer view, Therapy section outlined.
- Subtitle: So each drug gets a gap limit in seconds, an excess limit in mL, and one choice: resume or hold.
- Voice: So each drug gets a gap limit in seconds, an excess limit in milliliters, and one choice. Resume, or hold.

## s04
- Screen: Engineer view, process diagram outlined. Kill controller at 1 s.
- Subtitle: We kill the flow controller. The QNX supervisor restarts it, and norepinephrine keeps flowing.
- Voice: We kill the flow controller. The Q N X supervisor restarts it, and norepinephrine keeps flowing.

## s05
- Screen: Bedside: Recovered banner, dip in the flow trend.
- Subtitle: At the bedside, the nurse sees one line: recovered, and the gap stayed under one second.
- Voice: At the bedside, the nurse sees one line. Recovered, and the gap stayed under one second.

## s06
- Screen: Bedside, insulin infusing. Kill controller at 1 s: Held, valve closed.
- Subtitle: Same fault with insulin. This time the valve stays closed.
- Voice: Same fault, with insulin. This time, the valve stays closed.

## s07
- Screen: Confirm order, then Resume infusion.
- Subtitle: The nurse confirms the order first. Only then can the infusion resume.
- Voice: The nurse confirms the order first. Only then, can the infusion resume.

## s08
- Screen: Engineer view, dose budget outlined. Key bounce at 1 s.
- Subtitle: A stuck key sends ten times the order. The rate cap closes the valve in about a tenth of a second.

## s09
- Screen: Engineer view, process diagram outlined.
- Subtitle: Five QNX processes. The valve driver takes the close command from the supervisor only.
- Voice: Five Q N X processes. The valve driver takes the close command from the supervisor only.

## s10
- Screen: Kill supervisor at 1 s: Supervisor Restarted, pump keeps delivering.
- Subtitle: If the supervisor dies, the pump acts on its own. Insulin locks. Norepinephrine keeps going.

## s11
- Screen: Results card (docs/proof/summary-n20-v9.md).
- Subtitle: We ran 8 faults, 2 drugs and 3 setups, 20 times each.
- Voice: We ran eight faults, two drugs, and three setups, twenty times each.

## s12
- Screen: Same.
- Subtitle: Drug-aware passed 297 of 321. Stop mode, like today's pumps, passed 215 of 320.
- Voice: Drug aware passed two ninety seven, out of three twenty one. Stop mode, like today's pumps, passed two fifteen, out of three twenty.

## s13
- Screen: Title card over the bedside view.
- Subtitle: Drug-Aware Fault Response for ICU Infusion Pumps. Keep the pressor flowing. Hold the insulin.
- Voice: Drug aware fault response, for I C U infusion pumps. Keep the pressor flowing. Hold the insulin.
