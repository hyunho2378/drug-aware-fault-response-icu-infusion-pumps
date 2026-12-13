import { useEffect, useState } from 'react';
import { Download, Play } from 'lucide-react';
import { api } from '../lib/store.js';
import { DRUGS, FAULT_NAMES, SUP_MODES, REASONS, REASON_CODES, currentDrug } from '../lib/drugs.js';
import { fixed } from '../lib/format.js';

const FAULT_CODE = { none: 0, kill_ctl: 1, hang_ctl: 2, cpu_hog: 3, kill_gateway: 4, occlude: 5, bounce: 7, kill_safety: 10, rogue_latch: 11 };
// /api/report returns objects, the stream returns arrays: [t, fault, drug, mode, gap, over, trip, resume, pass]
function toRow(r) {
  if (Array.isArray(r)) return r;
  const di = DRUGS.findIndex((d) => d.name === r.drug);
  return [r.t_ms, FAULT_CODE[r.fault] ?? r.fault, di < 0 ? r.drug : di, r.mode, r.gap_s, r.over_ml, r.trip_ms, r.resume_ms, r.pass, r.reason ?? ''];
}

export default function SuitePanel({ s }) {
  const [runs, setRuns] = useState(5);
  const [prog, setProg] = useState({ running: 0, done: 0, total: 0 });
  const [all, setAll] = useState(null);
  useEffect(() => {
    let stop = false;
    const tick = async () => {
      try {
        const r = await fetch('/api/suite');
        if (r.ok && !stop) setProg(await r.json());
      } catch { /* target down */ }
    };
    tick();
    const t = setInterval(tick, 1000);
    return () => { stop = true; clearInterval(t); };
  }, []);
  const lastT = s.last?.results?.length ? s.last.results[s.last.results.length - 1][0] : 0;
  useEffect(() => {
    fetch('/api/report').then((r) => r.json()).then((j) => setAll(j.results || [])).catch(() => {});
  }, [prog.running, prog.done, lastT]);
  const recent = (all && all.length ? all : s.last?.results || []).map(toRow).slice(-40).reverse();
  const rows = [...recent.filter((r) => r[8] !== 1), ...recent.filter((r) => r[8] === 1)];
  const drug = currentDrug(s.last);
  const pass = rows.filter((r) => r[8] === 1).length;
  const fail = rows.length - pass;
  const start = () => { api(`/api/suite?runs=${runs}`); setProg({ running: 1, done: 0, total: runs * 8 }); };
  return (
    <>
      <div className="panel-head"><h2>Test suite</h2>{rows.length > 0 && <span className="meta grow-right num"><span className={fail ? 'tone-bad' : ''}>{fail ? `${fail} fail, ` : ''}</span>{pass}/{rows.length} pass</span>}</div>
      <div className="panel-body padded">
        <div className="suite-run">
          <div className="num-wrap">
            <input className="input" type="number" min="1" max="50" value={runs} aria-label="Runs per fault"
              onChange={(e) => setRuns(Math.max(1, Math.min(50, Number(e.target.value) || 1)))} />
            <span className="unit">runs</span>
          </div>
          <button className="btn primary" disabled={prog.running === 1} onClick={start}><Play />{prog.running ? 'Running' : 'Run suite'}</button>
        </div>
        <div className="suite-meta num"><span>Next run: {drug.name}</span><span>{SUP_MODES[s.last?.sup_mode ?? 2]}</span></div>
        {prog.total > 0 && (
          <div className="progress" role="progressbar" aria-valuemin={0} aria-valuemax={prog.total} aria-valuenow={prog.done}>
            <i style={{ transform: `scaleX(${prog.total ? prog.done / prog.total : 0})` }} />
            <span className="num">{prog.done}/{prog.total}</span>
          </div>
        )}
        <ul className="results" aria-label="Results, failures first">
          {rows.map((r, k) => {
            const dg = DRUGS[r[2]] ?? drug;
            const ok = r[8] === 1;
            return (
              <li key={`${r[0]}-${k}`} className={ok ? '' : 'fail'}>
                <span className="res-fault">{FAULT_NAMES[r[1]] ?? r[1]}</span>
                <span className={`res-verdict ${ok ? 'pass' : 'fail'}`}>{ok ? 'Pass' : (REASONS[typeof r[9] === 'number' ? REASON_CODES[r[9]] : r[9]] ?? 'Fail')}</span>
                <span className="res-drug">{dg.name}, {SUP_MODES[r[3]] ?? ''}</span>
                <span className="res-nums num"><span className={dg.policy === 0 && r[4] > dg.gap ? 'tone-bad' : ''}>Gap {fixed(r[4], 2)}/{fixed(dg.gap, 1)} s</span><span className={r[5] > dg.over ? 'tone-bad' : ''}>Over {fixed(r[5], 3)}/{fixed(dg.over, 2)} mL</span></span>
              </li>
            );
          })}
        </ul>
        <a className="btn block" href="/api/report.csv" download="fault-report.csv"><Download />Download CSV</a>
      </div>
    </>
  );
}
