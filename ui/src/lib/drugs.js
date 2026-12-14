// Mirror of src/common/lf_drugs.h. Budgets are team targets: gap = seconds without drug, over = mL above the order.
export const RESUME = 0;
export const HOLD = 1;
export const DRUGS = [
  { i: 0, name: 'Norepinephrine', rate: 5, halfLife: 150, gap: 1.0, over: 0.10, policy: RESUME, cap: 1.5, maxRate: 10, bolus: 0 },
  { i: 1, name: 'Epinephrine', rate: 5, halfLife: 180, gap: 1.0, over: 0.10, policy: RESUME, cap: 1.5, maxRate: 10, bolus: 0 },
  { i: 2, name: 'Epoprostenol', rate: 2, halfLife: 300, gap: 1.0, over: 0.05, policy: RESUME, cap: 1.5, maxRate: 4, bolus: 0 },
  { i: 3, name: 'Insulin', rate: 3, halfLife: 300, gap: 30.0, over: 0.05, policy: HOLD, cap: 1.3, maxRate: 6, bolus: 0 },
  { i: 4, name: 'Dexmedetomidine', rate: 10, halfLife: 360, gap: 30.0, over: 0.20, policy: HOLD, cap: 1.3, maxRate: 20, bolus: 60 },
];
export const POLICY = ['Resume', 'Hold'];
export const SUP_MODES = ['None', 'Stop', 'Drug-aware'];
export const FAULT_NAMES = { 0: 'No fault', 1: 'Kill controller', 2: 'Freeze controller', 3: 'Starve CPU', 4: 'Crash server', 5: 'Kink tube', 7: 'Key bounce', 10: 'Kill supervisor', 11: 'Rogue latch' };
export const REASONS = { gap_over: 'Gap over', over_over: 'Over-delivery', latch_slow: 'Latch slow', timeout: 'Timeout', timing_trip: 'Timing trip' };
export const REASON_CODES = ['', 'gap_over', 'over_over', 'latch_slow', 'timeout', 'timing_trip'];

// Stream drug object wins; the local table fills in when the target is older.
export function currentDrug(d) {
  const sd = d?.drug;
  const base = DRUGS[sd?.i ?? 0] ?? DRUGS[0];
  if (!sd) return base;
  return { ...base, name: sd.name ?? base.name, policy: sd.policy ?? base.policy, gap: sd.gap_budget ?? base.gap, over: sd.over_budget ?? base.over, rate: sd.order ?? base.rate };
}
