# Drug table: budgets and sources

The supervisor scores every fault against two numbers per drug and picks the response from one policy field. The table lives in [`src/common/lf_drugs.h`](../src/common/lf_drugs.h) and is mirrored in `ui/src/lib/drugs.js`.

- **Gap budget (s)**: how long delivery may stay below 50% of the order.
- **Over budget (mL)**: how much may be delivered above the order during one fault episode, summed in 50 ms blocks.
- **On fault**: Resume (restart the controller and keep infusing) or Hold (keep the valve latched until a nurse acknowledges).
- **Rate cap**: measured flow above order x cap for 100 ms closes the valve.
- **Maximum rate and bolus rate (mL/h)**: drug library limits. No order, controller command or key press goes above the maximum, and a drug with bolus 0 has no bolus. Norepinephrine 10 and 0, epinephrine 10 and 0, epoprostenol 4 and 0, insulin 6 and 0, dexmedetomidine 20 and 60.

The budgets are team targets set from the sources below. Clinician interviews are planned to replace them with values from practice.

## How the two budgets were set

- Resume drugs get a 1.0 s gap budget. It is a team target derived from three sourced facts: the effect of these drugs fades 1 to 2 minutes after the infusion stops (Source: HPRA, Noradrenaline Kabi summary of product characteristics (2026-01-30)); low-flow syringe pumps deliver nothing for more than 55 s before an occlusion alarm, about a 25% fall in plasma epinephrine (Source: British Journal of Anaesthesia, low-flow syringe pump study (2020-02)); and nurses take a median 7.5 to 17.5 s, up to 444 s, to restart such a drug after it stops (Source: JMIR Human Factors, ICU infusion pump log analysis of 1,183 pumps (2019-08-12)). A software fault should add nothing a nurse could notice, so the budget sits well under the fastest human response.
- The comparison does not depend on that exact value: docs/proof/sensitivity-v7.md recomputes the pass rate for budgets of 1, 5, 15, 30 and 60 s and for nurse response times of 3, 7.5, 17.5, 60 and 444 s.
- Details of the original reasoning: Their effect fades within 1 to 3 minutes of interruption, and low-flow syringe pumps already lose 55 s or more before an occlusion alarm. A budget 50 times shorter than the shortest half-life leaves room for detection, restart and motor lag, and is still inside what a 100 Hz controller with a 35 ms watchdog can meet.
  Source: British Journal of Anaesthesia, low-flow syringe pump performance study (2020-02): every pump took more than 55 s to reach a 20 mmHg occlusion pressure.
- Resume drugs get an over budget of 0.10 mL at 5 mL/h, which is 72 s of the ordered dose. Epoprostenol runs at 2 mL/h, so it gets 0.05 mL (90 s of dose).
- Hold drugs get a 30 s gap budget. Stopping them is the safe state, so the gap is recorded but not scored.
- Hold drugs get a tight over budget (insulin 0.05 mL, which is 60 s of dose at 3 mL/h) because over-delivery is the harm.
- The rate cap is 1.5 x order for Resume drugs and 1.3 x order for Hold drugs. Resume drugs need headroom for the controller's catch-up after a restart; Hold drugs do not.

## Norepinephrine: 5 mL/h, gap 1.0 s, over 0.10 mL, Resume

- Plasma half-lives are 120 to 180 s for norepinephrine, and interruption of short half-life vasoactive drugs can cause hemodynamic instability and severe hypotension.
  Source: JMIR Human Factors, [infusion interruptions in 1,183 ICU pumps](https://humanfactors.jmir.org/2019/3/e14123) (2019-08-12)
- The Heart Failure Association lists elimination half-lives of about 2 min for dobutamine, about 2.5 min for epinephrine and 1 to 2 min for norepinephrine.
  Source: European Journal of Heart Failure, [Inotropic therapy in patients with advanced heart failure](https://onlinelibrary.wiley.com/doi/full/10.1002/ejhf.2814) (2023-04)
- In 411 norepinephrine syringe changeovers, mean arterial pressure fell by 20% or more in 12.4% of manual quick changes and 5.5% of automated changes.
  Source: Annals of Intensive Care, Argaud et al., Automatic versus manual changeovers of norepinephrine infusion pumps (2015-11-14)
- In 628 changeovers across 6 ICUs, pressure swings above 15 mmHg occurred in 25.4% to 39.7% of changes depending on method.
  Source: British Journal of Anaesthesia, [Minimising haemodynamic lability during changeover of syringes infusing norepinephrine](https://www.bjanaesthesia.org/article/S0007-0912(20)30501-8/fulltext) (2020-10-01)

## Epinephrine: 5 mL/h, gap 1.0 s, over 0.10 mL, Resume

- Plasma half-life is 180 s, in the same class of short half-life vasoactive drugs as norepinephrine.
  Source: JMIR Human Factors, [infusion interruptions in 1,183 ICU pumps](https://humanfactors.jmir.org/2019/3/e14123) (2019-08-12)
- In 1,329 vasopressor changeovers, hemodynamic incidents fell from 20% (137 of 681) with manual changes to 11% (73 of 648) with automated relay.
  Source: British Journal of Anaesthesia, [Benefits of smart pumps for automated changeovers of vasoactive drug infusion pumps](https://www.bjanaesthesia.org/article/S0007-0912(17)32028-7/fulltext) (2013-11-01)

## Epoprostenol: 2 mL/h, gap 1.0 s, over 0.05 mL, Resume

- A patient with pulmonary arterial hypertension had a cardiac arrest after an epoprostenol infusion was interrupted by a blocked catheter and died the next day.
  Source: ISMP Canada, [Interruption of Epoprostenol (Flolan) Infusion Leads to Patient's Death](https://ismpcanada.ca/wp-content/uploads/ISMPCSB2011-02-Epoprostenol.pdf) (2011-03-31)
- The product information states that abrupt withdrawal or large reductions can cause a fatal rebound and must be avoided.
  Source: HPRA, [Flolan Summary of Product Characteristics PA1077-058-001](https://assets.hpra.ie/products/Human/24561/Licence_PA1077-058-001_03022026163658.pdf) (2026-02-03)
- Emergency instructions give a half-life of 4 to 6 minutes and tell staff to restart the infusion at once when the pump alarms or fails.
  Source: Royal Free London NHS Foundation Trust, [Pulmonary hypertension infusion pump: instructions for emergency staff](https://www.royalfree.nhs.uk/services/pulmonary-hypertension/infusion-pump) (undated)
- In 493 inhaled epoprostenol courses in critically ill patients, 31 (6.3%) had an unexpected interruption, most needing treatment.
  Source: Critical Care Explorations, [Unexpected Interruptions in the Inhaled Epoprostenol Delivery](https://journals.lww.com/ccejournal/fulltext/2021/10000/unexpected_interruptions_in_the_inhaled.17.aspx) (2021-10-14)

## Insulin: 3 mL/h, gap 30.0 s, over 0.05 mL, Hold

- Intravenous insulin has a half-life of 5 minutes, and the guideline keeps the infusion running 30 minutes after subcutaneous insulin restarts.
  Source: Joint British Diabetes Societies, [The Management of Diabetic Ketoacidosis in Adults](https://abcd.care/sites/default/files/site_uploads/JBDS_Guidelines_Current/JBDS_02_DKA_Guideline_with_QR_code_March_2023.pdf) (2023-03)
- In a 6-hour planned interruption of continuous insulin, glucose rose significantly only from hour 3, so a short hold is recoverable.
  Source: PubMed 6347779, [A 6-hour nocturnal interruption of a continuous subcutaneous insulin infusion](https://pubmed.ncbi.nlm.nih.gov/6347779) (1983)
- Key bounce led to 11 further over-infusion incidents in one hospital, insulin among them.
  Source: ISMP Canada, [Potential for Key Bounce with Infusion Pumps](https://ismpcanada.ca/wp-content/uploads/ISMPCSB2006-06KeyBounce.pdf) (2006-09-07)

## Dexmedetomidine: 10 mL/h, gap 30.0 s, over 0.20 mL, Hold

- The distribution half-life is about 6 minutes (360 s) and the terminal half-life about 2 hours, so a gap of 30 s is far inside the drug's own decay time.
  Source: FDA, [PRECEDEX label, section 12.3](https://www.accessdata.fda.gov/drugsatfda_docs/label/2026/021038s061lbl.pdf) (2026-05-05)

- A double-checked dexmedetomidine infusion programmed at 35 mL/h ran in at about 800 mL/h within 15 minutes and the patient was intubated; the pump log showed correct programming.
  Source: ISMP, [Smart infusion pump investigations after an unexplained over-infusion](https://www.ismp.org/sites/default/files/newsletter-issues/20230518.pdf) (2023-05-18)
- More than 30 over-infusion incidents with one pump brand led to a 10-month root cause investigation in British Columbia.
  Source: ECRI, [Investigating Overinfusions](https://members.ecri.org/guidance/investigating-overinfusions-award-winning-joint-effort-by-lower-mainland-bi) (2020-11-11)

## Why over-delivery is treated as the higher risk

- The University of Minnesota generic pump requirements give over-infusion High priority with infusion inhibited, and under-infusion Medium priority with a display only.
  Source: University of Minnesota, [GPCA System Requirements DRAFT, REQ 59](https://crisys.cs.umn.edu/downloads/gpca/SystemRequirements.pdf) (2013-10-16)
- FDA guidance asks that a safety case cover hazards started by the safety mechanism itself, which is why an automatic resume is limited to the drugs where stopping is the larger hazard.
  Source: FDA, [Infusion Pumps Total Product Life Cycle, section F](https://www.fda.gov/media/78369/download) (2014-12-02)
