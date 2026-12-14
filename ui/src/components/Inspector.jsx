import { useEffect, useState } from 'react';
import { Box, Check, ChevronDown, ChevronRight, Droplets, Minus, Play, Plus, Square, Syringe } from 'lucide-react';
import { api } from '../lib/store.js';
import { ALARM, MODE, fixed } from '../lib/format.js';
import { PROCS, procState } from '../lib/model.js';
import { limits } from '../lib/limits.js';
import Diagnostics from './Diagnostics.jsx';
import { delivery } from './BudgetBar.jsx';
import { FAULTS, fire } from './FaultsPanel.jsx';
import { DRUGS, POLICY, SUP_MODES, currentDrug } from '../lib/drugs.js';

function Section({ title, meta, metaTone, children, open = true, id }) {
  return (
    <details className="section" open={open} id={id}>
      <summary><ChevronRight className="chev" />{title}{meta != null && <span className={`meta ${metaTone || ''}`}>{meta}</span>}</summary>
      <div className="section-body">{children}</div>
    </details>
  );
}
const Row = ({ k, v, tone }) => <><span className="prop-label">{k}</span><span className={`num ${tone || ''}`}>{v}</span></>;

function Infusion({ s, onBedside }) {
  const d = s.last;
  const ctl = d?.ctl, plant = d?.plant;
  const rate = ctl ? ctl.rate : 0;
  const [draft, setDraft] = useState(String(rate));
  useEffect(() => { setDraft(String(Math.round(rate * 10) / 10)); }, [rate]);
  const commit = (v) => { const n = Math.max(0, Math.min(400, Number(v) || 0)); api(`/api/cmd?type=rate&value=${n}`); };
  const running = ctl?.running === 1;
  const alarm = ctl?.alarm ?? 0;
  const row = s.samples[s.samples.length - 1];
  return (
    <Section title="Infusion" meta={MODE[ctl?.mode ?? 0]} metaTone={alarm || ctl?.mode === 3 ? 'tone-bad' : ''}>
      <div className="prop-grid">
        <label htmlFor="rate">Rate</label>
        <div className="row">
          <button className="btn icon sm" aria-label="Lower rate" onClick={() => commit(Math.round((rate - 0.5) * 10) / 10)}><Minus /></button>
          <div className="num-wrap grow">
            <input id="rate" className="input" type="number" min="0" max="400" step="0.5" value={draft}
              onChange={(e) => setDraft(e.target.value)} onBlur={() => commit(draft)} onKeyDown={(e) => { if (e.key === 'Enter') e.currentTarget.blur(); }} />
            <span className="unit">mL/h</span>
          </div>
          <button className="btn icon sm" aria-label="Raise rate" onClick={() => commit(Math.round((rate + 0.5) * 10) / 10)}><Plus /></button>
        </div>
        <Row k="Flow" v={`${fixed(delivery(s).flow, 1)} mL/h`} />
        <Row k="Pressure" v={`${fixed(row ? row[3] : 0, 0)} kPa`} tone={row && row[3] > limits.pressureAlarm ? 'tone-bad' : ''} />
        <Row k="Motor drive" v={`${fixed((row ? row[4] : 0) * 100, 0)} %`} />
        <Row k="Reservoir" v={`${fixed(plant?.reservoir ?? 0, 1)} mL`} />
        <Row k="Delivered" v={`${fixed(plant?.delivered ?? 0, 2)} mL`} />
      </div>
      <div className="action-row">
        {running
          ? <button className="btn" onClick={() => api('/api/cmd?type=stop')}><Square />Stop</button>
          : <button className="btn primary" onClick={() => api('/api/cmd?type=start')}><Play />Start</button>}
        <button className="btn" onClick={() => api('/api/cmd?type=bolus&value=0.5')}><Syringe />Bolus 0.5 mL</button>
      </div>
      <button className="btn block" onClick={() => api('/api/cmd?type=refill')}><Droplets />Refill reservoir</button>
      {alarm !== 0 && (
        <div className={`notice ${alarm === 3 ? 'error' : 'warning'}`} role="alert">
          <div className="grow"><strong>{ALARM[alarm]}</strong></div>
          <button className="btn sm" onClick={onBedside}><Check />Resume at bedside</button>
        </div>
      )}
    </Section>
  );
}

function Therapy({ s }) {
  const d = s.last;
  const drug = currentDrug(d);
  const mode = d?.sup_mode ?? 2;
  return (
    <Section title="Therapy" meta={POLICY[drug.policy]}>
      <div className="prop-grid">
        <label htmlFor="drug">Drug</label>
        <div className="select-wrap">
          <select id="drug" className="input select" value={d?.drug?.i ?? 0} onChange={(e) => api(`/api/cmd?type=drug&value=${e.target.value}`)}>
            {DRUGS.map((x) => <option key={x.i} value={x.i}>{x.name}</option>)}
          </select>
          <ChevronDown aria-hidden="true" />
        </div>
        <Row k="Gap budget" v={`${fixed(drug.gap, 1)} s`} />
        <Row k="Over budget" v={`${fixed(drug.over, 2)} mL`} />
        <Row k="On fault" v={drug.policy === 1 ? 'Hold valve' : 'Resume'} />
      </div>
      <div className="seg block" role="group" aria-label="Supervisor mode">
        {SUP_MODES.map((m, i) => <button key={m} aria-pressed={mode === i} onClick={() => api(`/api/cmd?type=supmode&value=${i}`)}>{m}</button>)}
      </div>
    </Section>
  );
}

export default function Inspector({ s, selected, diagnostics, onBedside }) {
  const meta = PROCS.find((p) => p.key === selected);
  const st = meta ? procState(s, meta) : null;
  const d = s.last;
  const sched = d?.ctl?.sched ?? 0;
  const stat = d?.stat;
  const info = s.info;
  const findings = diagnostics.filter((x) => x.severity !== 'info').length;
  const FindingsSection = (
    <Section id="findings" title="Findings" meta={findings} metaTone={findings ? 'tone-bad' : ''} open={diagnostics.length > 0}>
      <Diagnostics items={diagnostics} />
    </Section>
  );
  return (
    <aside className="panel inspector" aria-label="Inspector">
      <div className="insp-head">
        <span className="insp-glyph"><Box /></span>
        <div className="insp-title"><strong>{meta ? meta.label : 'System'}</strong><span>{meta ? meta.role : info ? `${info.os} ${info.release} ${info.machine}` : 'QNX Neutrino'}</span></div>
        {st && <span className={`chip ${st.status === 'ok' ? 'ready' : st.status}`}>{st.text}</span>}
      </div>
      <div className="panel-body">
        {findings > 0 && FindingsSection}
        {(!meta || meta.key === 'plant' || meta.key === 'safety') && <Therapy s={s} />}
        {(!meta || meta.key === 'plant') && <Infusion s={s} onBedside={onBedside} />}

        {meta && (
          <Section title="Process">
            <div className="prop-grid">
              <Row k="Executable" v={meta.exe} />
              <Row k="PID" v={st.p ? st.p.pid : 'none'} />
              <Row k="Priority" v={st.p ? st.p.prio : 'none'} />
              <Row k="Policy" v={st.p ? (st.p.pol === 1 ? 'Round robin' : 'FIFO') : 'none'} />
              <Row k="Restarts" v={st.p ? st.p.restarts : 0} />
            </div>
          </Section>
        )}

        {meta?.key === 'ctl' && (
          <Section title="Scheduling">
            <div className="seg block" role="group" aria-label="Controller scheduling">
              <button aria-pressed={sched === 0} onClick={() => { api('/api/cmd?type=resetstats'); api('/api/cmd?type=sched&value=0'); }}>Real time FIFO 50</button>
              <button aria-pressed={sched === 1} onClick={() => { api('/api/cmd?type=resetstats'); api('/api/cmd?type=sched&value=1'); }}>Fair share RR 9</button>
            </div>
            <div className="prop-grid">
              <Row k="Period" v={`${limits.periodMs} ms`} />
              <Row k="Deadline" v={`${fixed(limits.deadlineUs / 1000, 1)} ms`} />
              <Row k="Cold starts" v={d?.ctl?.boots ?? 0} />
            </div>
          </Section>
        )}

        {meta?.key === 'safety' && (
          <Section title="Watchdog">
            <div className="prop-grid">
              <Row k="Timeout" v={`${limits.hbTimeoutMs} ms`} />
              <Row k="Heartbeat gap" v={`${fixed((stat?.hb_gap ?? 0) / 1000, 1)} ms`} />
              <Row k="Trips" v={stat?.trips ?? 0} />
              <Row k="Last trip" v={stat?.trips ? `${fixed(stat.trip_us / 1000, 1)} ms` : 'none'} />
              <Row k="Recovery" v={stat?.trips ? `${stat.recover_ms} ms` : 'none'} />
              <Row k="Valve" v={d?.plant?.latch ? 'Closed' : 'Open'} tone={d?.plant?.latch ? 'tone-bad' : ''} />
            </div>
          </Section>
        )}

        {meta?.key === 'gateway' && (
          <Section title="Server">
            <div className="prop-grid">
              <Row k="Port" v="8080" />
              <Row k="Stream" v={s.conn === 'live' ? '20 Hz' : 'down'} />
              <Row k="OS" v={info ? `${info.os} ${info.release}` : 'none'} />
              <Row k="Machine" v={info ? info.machine : 'none'} />
              <Row k="Cores" v={info ? info.cpus : 'none'} />
            </div>
          </Section>
        )}

        {meta?.key === 'chaos' && (
          <Section title="Inject">
            <div className="stack">
              {FAULTS.map((f) => <button key={f.id} className="btn block" onClick={() => fire(f)}><f.Icon />{f.label}</button>)}
            </div>
          </Section>
        )}

        {findings === 0 && FindingsSection}
      </div>
    </aside>
  );
}
