import { useRef, useState } from 'react';
import { Check, ChevronRight } from 'lucide-react';
import { DRUGS, HOLD, RESUME, FAULT_NAMES, currentDrug } from '../lib/drugs.js';
import { api, S } from '../lib/store.js';
import { fixed } from '../lib/format.js';
import { delivery } from './BudgetBar.jsx';

// Bedside view: one card per pump channel, read in five seconds by a nurse returning to the bed.
// Words and colours are the same as the engineer view: Infusing, Held, Gap, Over-delivery.

const RECENT_MS = 120000;
const clock = (up, t) => new Date(Date.now() - (up - t)).toLocaleTimeString('en-GB', { hour12: false });
const ago = (ms) => (ms < 60000 ? `${Math.max(0, Math.round(ms / 1000))} s ago` : `${Math.floor(ms / 60000)} min ago`);
const mmss = (ms) => { const s = Math.max(0, Math.floor(ms / 1000)); return `${String(Math.floor(s / 60)).padStart(2, '0')}:${String(s % 60).padStart(2, '0')}`; };

function lastEvent(evs, codes) {
  for (let i = evs.length - 1; i >= 0; i--) if (codes.includes(evs[i].code)) return evs[i];
  return null;
}

// Channel A: the live pump on the target.
function liveChannel(s, noflowS, dismissed) {
  const d = s.last;
  const drug = currentDrug(d);
  const del = delivery(s);
  const up = d?.up_ms ?? 0;
  const L = d?.ledger;
  const res = d?.results?.length ? d.results[d.results.length - 1] : null;
  const fault = lastEvent(s.events, [7]);
  const trip = lastEvent(s.events, [5, 16, 23]);
  const rec = lastEvent(s.events, [6]);
  const alarm = d?.ctl?.alarm ?? 0;
  const gap = L?.ep_active ? L.ep_gap_s : res ? res[4] : 0;
  const over = L?.ep_active ? L.ep_over_ml : res ? res[5] : 0;
  let state = 'infusing';
  if (del.key === 'held' || alarm) state = 'held';
  else if (del.key === 'stopped') state = 'stopped';
  else if (drug.policy === RESUME && noflowS > drug.gap) state = 'noflow';
  else if (drug.policy === RESUME && rec && up - rec.t < RECENT_MS && dismissed !== `a${rec.id}`) state = 'recovered';
  return {
    id: 'a', live: true, drug, state, up, flow: del.flow, rate: drug.rate, gap, over, noflowS,
    faultT: fault?.t, faultCode: fault?.a, faultId: fault?.id,
    tripT: trip?.t, tripMs: trip && fault ? Math.max(0, trip.t - fault.t) : null,
    recT: rec?.t, recKey: rec ? `a${rec.id}` : null,
    reservoir: d?.plant?.reservoir, delivered: d?.plant?.delivered, holdGen: d?.stat?.hold_gen ?? 0,
  };
}

// Channel B: second pump on the same patient, present only when the target reports it.
function pairChannel(s, dismissed) {
  const b = s.last?.channel_b;
  if (!b) return null;
  const base = DRUGS[b.drug] ?? DRUGS[3];
  const up = s.last.up_ms;
  let state = b.state;
  const recKey = b.rec_t ? `b${b.rec_t}` : null;
  if (state === 'recovered' && (up - b.rec_t > RECENT_MS || dismissed === recKey)) state = 'infusing';
  return {
    id: 'b', live: false, drug: { ...base, rate: b.rate ?? base.rate }, state, up, flow: b.flow, rate: b.rate ?? base.rate,
    gap: b.gap_s ?? 0, over: b.over_ml ?? 0, noflowS: b.noflow_s ?? 0,
    faultT: b.fault_t, faultCode: b.fault, faultId: null, tripT: b.fault_t != null && b.trip_ms != null ? b.fault_t + b.trip_ms : null, tripMs: b.trip_ms,
    recT: b.rec_t, recKey,
  };
}

function Limit({ label, value, unit, max, digits, bad }) {
  return (
    <div className={`bed-metric ${bad ? 'bad' : ''}`}>
      <span>{label}</span>
      <b className="num">{fixed(value, digits)}<i>{unit}</i></b>
      <em className="num">max {fixed(max, digits)} {unit}</em>
    </div>
  );
}

// Flow over the last 60 s for this channel, kept per card at the render rate.
const TREND_MS = 60000;
const HIST = {};
function Trend({ c }) {
  // Kept per channel outside the component so switching views does not erase it.
  const hk = `${c.id}:${c.drug.name}`;
  const h0 = HIST[hk] ?? (HIST[hk] = []);
  if (!h0.length && c.live && S.last?.drug?.i === c.drug.i) for (const r of S.samples) h0.push({ t: c.up - (S.samples[S.samples.length - 1][0] - r[0]), f: r[2] });
  if (!h0.length || c.up > h0[h0.length - 1].t) h0.push({ t: c.up, f: c.flow ?? 0 });
  while (h0.length && c.up - h0[0].t > TREND_MS) h0.shift();
  let h = h0;
  // 1 s averages so the line reads as a trend, not sensor noise
  const buckets = new Map();
  for (const p of h) { const k = Math.floor((c.up - p.t) / 1000); const b = buckets.get(k) ?? { n: 0, f: 0 }; b.n += 1; b.f += p.f; buckets.set(k, b); }
  h = [...buckets.entries()].sort((a, b) => b[0] - a[0]).map(([k, b]) => ({ t: c.up - k * 1000 - 500, f: b.f / b.n }));
  const max = Math.max(c.rate * 1.5, ...h.map((p) => p.f), 1);
  const W = 600, H = 100;
  const x = (t) => W - ((c.up - t) / TREND_MS) * W;
  const y = (v) => H - (Math.min(v, max) / max) * H;
  // Fault and recovery moments of the live channel, drawn as thin vertical lines.
  const marks = c.live ? S.events.filter((e) => (e.code === 7 || e.code === 6) && c.up - e.t <= TREND_MS && e.t <= c.up).map((e) => ({ id: e.id, t: e.t, kind: e.code === 7 ? 'fault' : 'rec' })) : (c.faultT != null && c.up - c.faultT <= TREND_MS ? [{ id: 'f', t: c.faultT, kind: 'fault' }] : []);
  const pts = h.map((p) => `${x(p.t).toFixed(1)},${y(p.f).toFixed(1)}`).join(' ');
  return (
    <div className="bed-trend">
      <div className="bed-trend-head"><span>Flow, last 60 s</span><span className="num">Order {fixed(c.rate, 1)} mL/h</span></div>
      <svg viewBox={`0 0 ${W} ${H}`} preserveAspectRatio="none" role="img" aria-label="Flow, last 60 seconds">
        <line className="order" x1="0" x2={W} y1={y(c.rate)} y2={y(c.rate)} vectorEffect="non-scaling-stroke" />
        {marks.map((m) => <line key={m.id} className={`mark ${m.kind}`} x1={x(m.t)} x2={x(m.t)} y1="0" y2={H} vectorEffect="non-scaling-stroke" />)}
        {h.length > 1 && <polyline className="flow" points={pts} vectorEffect="non-scaling-stroke" />}
      </svg>
      <div className="bed-trend-axis num"><span>-60 s</span><span>-30 s</span><span>now</span></div>
    </div>
  );
}

function Facts({ c }) {
  if (c.reservoir == null) return null;
  const hrs = c.rate > 0 ? c.reservoir / c.rate : null;
  const empty = hrs == null ? '-' : `${Math.floor(hrs)} h ${String(Math.floor((hrs % 1) * 60)).padStart(2, '0')} m`;
  return (
    <dl className="bed-facts">
      <div><dt>Delivered</dt><dd className="num">{fixed(c.delivered, 2)} mL</dd></div>
      <div><dt>Reservoir</dt><dd className="num">{fixed(c.reservoir, 1)} mL</dd></div>
      <div><dt>Empty in</dt><dd className="num">{empty}</dd></div>
    </dl>
  );
}

function Card({ c, onDetails, onDismiss, focused }) {
  const [confirmed, setConfirmed] = useState(null);
  const { drug, state } = c;
  const held = state === 'held';
  const holdKey = held ? `${c.tripT ?? c.faultT ?? 0}` : null;
  const isConfirmed = held && confirmed === holdKey;
  const word = {
    infusing: `Infusing ${fixed(c.flow, 1)} mL/h`,
    recovered: `Infusing ${fixed(c.flow, 1)} mL/h`,
    held: 'Held',
    noflow: `No flow ${fixed(c.noflowS, 1)} s`,
    stopped: 'Stopped',
  }[state];
  const tone = held || state === 'noflow' ? 'bad' : state === 'stopped' ? '' : 'good';
  const resume = () => { api(c.live ? `/api/cmd?type=ack${c.holdGen ? `&gen=${c.holdGen}` : ''}` : '/api/cmd?type=ack&value=1'); setConfirmed(null); };
  const details = () => onDetails(c);
  return (
    <section className={`bed-card is-${state} ${focused ? 'focused' : ''}`} aria-label={`${drug.name} pump`}>
      <header className="bed-head">
        <h2>{drug.name}</h2>
        <span className="num">Order {fixed(c.rate, 1)} mL/h</span>
        <span className="bed-policy">On fault: {drug.policy === HOLD ? 'Hold' : 'Resume'}</span>
      </header>

      <div className="bed-status">
        <p className={`bed-word tone-${tone}`}>{word}</p>
        {state === 'noflow' && <strong className="bed-action">Check line</strong>}
        {held && (
          <ul className="bed-events">
            {c.faultT != null && <li><span className="num">{clock(c.up, c.faultT)}</span>{c.faultCode === 1 || c.faultCode === 2 ? 'Controller fault' : c.faultCode === 10 ? 'Supervisor fault' : FAULT_NAMES[c.faultCode] ?? 'Fault'}</li>}
            {c.tripMs != null && <li><span className="num">{clock(c.up, c.tripT)}</span>Valve closed in {c.tripMs} ms</li>}
          </ul>
        )}
      </div>

      {state === 'noflow' && (
        <div className="bed-metrics one">
          <Limit label="Gap" value={c.noflowS} unit="s" max={drug.gap} digits={1} bad />
        </div>
      )}

      {held && (
        <>
          <div className="bed-metrics">
            <Limit label="Over-delivery" value={c.over} unit="mL" max={drug.over} digits={3} bad={c.over > drug.over} />
            <div className="bed-metric"><span>Stopped</span><b className="num">{mmss(c.up - (c.tripT ?? c.faultT ?? c.up))}</b></div>
          </div>
          <div className="bed-steps">
            <button className={`btn ${isConfirmed ? 'done' : ''}`} onClick={() => setConfirmed(holdKey)} aria-pressed={isConfirmed}>
              <Check />{isConfirmed ? `Order ${fixed(c.rate, 1)} mL/h confirmed` : `Confirm order ${fixed(c.rate, 1)} mL/h`}
            </button>
            <button className="btn primary" disabled={!isConfirmed} onClick={resume}>Resume infusion</button>
          </div>
        </>
      )}

      {state === 'recovered' && (
        <div className="bed-brief quiet">
          <div className="bed-recovered">
            <strong>Recovered {ago(c.up - c.recT)}</strong>
            <span className="num">Gap {fixed(c.gap, 3)} s  max {fixed(drug.gap, 1)} s</span>
          </div>
          <button className="btn" onClick={() => onDismiss(c.recKey)}><Check />BP checked</button>
        </div>
      )}

      {(state === 'infusing' || state === 'stopped') && (
        <div className="bed-metrics">
          <Limit label="Gap" value={c.gap} unit="s" max={drug.gap} digits={2} bad={drug.policy !== HOLD && c.gap > drug.gap} />
          <Limit label="Over-delivery" value={c.over} unit="mL" max={drug.over} digits={3} bad={c.over > drug.over} />
        </div>
      )}

      <Trend c={c} />
      <Facts c={c} />

      {state !== 'infusing' && state !== 'stopped' && (
        <button className="btn ghost bed-details" onClick={details}>Details<ChevronRight /></button>
      )}
    </section>
  );
}

export default function BedsidePanel({ s, onDetails, focusChannel }) {
  const [dismissed, setDismissed] = useState({ a: null, b: null });
  const since = useRef(null);
  const del = delivery(s);
  const order = currentDrug(s.last).rate;
  // Same rule as the dose ledger: intended to infuse, valve open, measured flow under half the order.
  const starving = (del.key === 'infusing' || del.key === 'noflow') && del.flow < 0.5 * order;
  const okSince = useRef(null);
  const tNow = performance.now();
  if (starving) { if (since.current == null) since.current = tNow; okSince.current = null; }
  else { if (okSince.current == null) okSince.current = tNow; if (tNow - okSince.current > 300) since.current = null; }
  const L = s.last?.ledger;
  const noflowS = Math.max(since.current == null ? 0 : (performance.now() - since.current) / 1000, starving && L?.ep_active ? L.ep_gap_s : 0);
  const a = liveChannel(s, noflowS, dismissed.a);
  const b = pairChannel(s, dismissed.b);
  const dismiss = (key) => setDismissed((x) => ({ ...x, [key?.[0]]: key }));
  return (
    <main className={`bedside ${b ? 'pair' : 'single'}`} aria-label="Bedside">
      <Card key="a" c={a} onDetails={onDetails} onDismiss={dismiss} focused={focusChannel === 'a'} />
      {b && <Card key="b" c={b} onDetails={onDetails} onDismiss={dismiss} focused={focusChannel === 'b'} />}
    </main>
  );
}
