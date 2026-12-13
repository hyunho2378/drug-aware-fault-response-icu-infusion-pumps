import { Check, ChevronLeft } from 'lucide-react';
import { HOLD, POLICY, SUP_MODES, currentDrug } from '../lib/drugs.js';
import { api } from '../lib/store.js';
import { fixed } from '../lib/format.js';

function Metric({ label, value, unit, budget, digits, over }) {
  return (
    <div className={`budget-metric ${over ? 'bad' : ''}`}>
      <span className="budget-label">{label}</span>
      <span className="budget-value num"><b>{fixed(value, digits)}</b><i>{unit}</i><span className="budget-limit">max {fixed(budget, digits)} {unit}</span></span>
    </div>
  );
}

// What the drug is doing right now, from the valve, the run flag and measured flow.
export function delivery(s) {
  const d = s.last;
  const rows = s.samples;
  const n = Math.min(rows.length, 20);
  let f = 0;
  for (let i = rows.length - n; i < rows.length; i++) f += Math.max(0, rows[i][2]);
  const flow = n ? f / n : 0;
  if (d?.plant?.latch === 1) return { key: 'held', text: 'Held, valve closed', tone: 'bad', flow };
  if (d?.ctl?.running !== 1) return { key: 'stopped', text: 'Stopped', tone: '', flow };
  if (flow < 0.05) return { key: 'noflow', text: 'No flow', tone: 'bad', flow };
  return { key: 'infusing', text: `Infusing ${fixed(flow, 1)} mL/h`, tone: 'good', flow };
}

// Main canvas HUD: is the drug going in, is the patient inside the drug's budgets, and the next action.
export default function BudgetBar({ s, onBedside }) {
  const d = s.last;
  const drug = currentDrug(d);
  const L = d?.ledger;
  const live = L?.ep_active === 1;
  const gap = (live ? L.ep_gap_s : lastOf(d, 4, L?.gap_s)) ?? 0;
  const over = (live ? L.ep_over_ml : lastOf(d, 5, L?.over_ml)) ?? 0;
  const mode = d?.sup_mode ?? 2;
  const del = delivery(s);
  const alarm = d?.ctl?.alarm ?? 0;
  const gapOver = drug.policy !== HOLD && gap > drug.gap;
  const overOver = over > drug.over;
  const held = del.key === 'held' || alarm !== 0;
  const verdict = gapOver || overOver ? [live || held ? 'Over limit' : 'Last fault over limit', 'bad'] : ['Within limits', 'good'];
  return (
    <section className="hud budget" aria-label="Dose budget">
      <div className="budget-drug">
        <strong>{drug.name}</strong>
        <span className="num">{fixed(drug.rate, 1)} mL/h</span>
        <span className="chip">On fault: {POLICY[drug.policy]}</span>
        {onBedside && <button className="budget-link" onClick={onBedside}><ChevronLeft />Bedside</button>}
      </div>
      <div className="budget-status">
        <span className={`budget-word tone-${del.tone || 'mute'}`}>{del.text}</span>
        <span className={`budget-word tone-${verdict[1]}`}>{verdict[0]}</span>
        {alarm !== 0 && (
          <button className="btn primary sm budget-ack" onClick={() => api('/api/cmd?type=ack')}><Check />Resume infusion</button>
        )}
      </div>
      <div className="budget-metrics">
        <Metric label="Gap" value={gap} unit="s" budget={drug.gap} digits={2} over={gapOver} />
        <Metric label="Over-delivery" value={over} unit="mL" budget={drug.over} digits={3} over={overOver} />
      </div>
    </section>
  );
}

// Outside an episode, show the latest scored fault so the result stays on screen.
function lastOf(d, col, fallback) {
  const r = d?.results;
  if (r && r.length) return r[r.length - 1][col];
  return fallback ?? 0;
}
