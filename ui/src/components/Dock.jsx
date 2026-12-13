import { delivery } from './BudgetBar.jsx';
import { useEffect, useRef } from 'react';
import { ChevronDown, RotateCcw } from 'lucide-react';
import { S, api } from '../lib/store.js';
import { limits } from '../lib/limits.js';
import { fixed } from '../lib/format.js';
import { cssVars } from '../lib/theme.js';

const WINDOW_MS = 10000;

function Scope({ themeKey }) {
  const ref = useRef(null);
  useEffect(() => {
    const cv = ref.current;
    const ctx = cv.getContext('2d');
    let raf = 0, w = 0, h = 0;
    const resize = () => {
      const r = cv.getBoundingClientRect();
      const dpr = Math.min(window.devicePixelRatio || 1, 2);
      w = r.width; h = r.height;
      cv.width = Math.round(w * dpr); cv.height = Math.round(h * dpr);
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    };
    const ro = new ResizeObserver(resize); ro.observe(cv); resize();
    const c = cssVars(['line', 'ink3', 'blue', 'ink2', 'red-bg', 'red', 'f']);

    const draw = () => {
      raf = requestAnimationFrame(draw);
      ctx.clearRect(0, 0, w, h);
      const padL = 40, padR = 40, padT = 20, padB = 18;
      const pw = w - padL - padR, ph = h - padT - padB;
      if (pw < 10 || ph < 10) return;
      const rows = S.samples;
      const tEnd = rows.length ? rows[rows.length - 1][0] : 0;
      const t0 = tEnd - WINDOW_MS;
      const X = (t) => padL + ((t - t0) / WINDOW_MS) * pw;
      let peak = Math.max(1, (S.last?.drug?.order ?? 0) * 1.5);
      for (let i = Math.max(0, rows.length - 400); i < rows.length; i++) peak = Math.max(peak, rows[i][1], rows[i][2]);
      const fMax = [4, 8, 12, 20, 40, 80, 120, 240, 400].find((m) => m >= peak) ?? 400, pMax = 240;
      const Y = (v, m) => padT + ph - (Math.max(0, Math.min(m, v)) / m) * ph;
      ctx.font = `500 11px ${c.f}`;
      ctx.fillStyle = c.ink3; ctx.strokeStyle = c.line; ctx.lineWidth = 1;
      for (let i = 0; i <= 4; i++) {
        const y = padT + (ph * i) / 4;
        ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(padL + pw, y); ctx.stroke();
        ctx.textAlign = 'right'; ctx.textBaseline = 'middle'; ctx.fillText(String(+(fMax - (fMax * i) / 4).toFixed(1)), padL - 6, y);
        ctx.textAlign = 'left'; ctx.fillText(String(Math.round(pMax - (pMax * i) / 4)), padL + pw + 6, y);
      }
      ctx.textBaseline = 'alphabetic'; ctx.textAlign = 'left'; ctx.fillText('mL/h', padL - 34, 11);
      ctx.textAlign = 'right'; ctx.fillText('kPa', padL + pw + 34, 11);
      ctx.textAlign = 'center';
      for (let k = 0, st = pw < 300 ? 5 : 2; k <= 10; k += st) ctx.fillText(k === 10 ? 'now' : `-${10 - k} s`, padL + (k / 10) * pw, h - 4);
      if (!rows.length) return;

      ctx.fillStyle = c['red-bg'];
      let start = -1;
      for (let i = 0; i < rows.length; i++) {
        const on = rows[i][9] === 1;
        if (on && start < 0) start = i;
        if ((!on || i === rows.length - 1) && start >= 0) {
          const xa = Math.max(padL, X(rows[start][0])), xb = Math.min(padL + pw, X(rows[i][0]));
          if (xb > xa) ctx.fillRect(xa, padT, xb - xa, ph);
          start = -1;
        }
      }
      ctx.strokeStyle = c.ink2; ctx.setLineDash([4, 4]); ctx.globalAlpha = 0.7;
      ctx.beginPath(); ctx.moveTo(padL, Y(limits.pressureAlarm, pMax)); ctx.lineTo(padL + pw, Y(limits.pressureAlarm, pMax)); ctx.stroke();
      ctx.setLineDash([]); ctx.globalAlpha = 1;

      const line = (idx, m, col, lw) => {
        ctx.beginPath(); ctx.strokeStyle = col; ctx.lineWidth = lw; ctx.lineJoin = 'round';
        let began = false;
        for (let i = 0; i < rows.length; i++) {
          const t = rows[i][0]; if (t < t0) continue;
          const x = X(t), y = Y(rows[i][idx], m);
          if (!began) { ctx.moveTo(x, y); began = true; } else ctx.lineTo(x, y);
        }
        ctx.stroke();
      };
      line(1, fMax, c.ink3, 1.25);
      line(3, pMax, c.ink2, 1.5);
      line(2, fMax, c.blue, 2);
      for (const e of S.events) {
        if (e.t < t0 || e.t > tEnd) continue;
        if (![3, 4, 5, 6, 7].includes(e.code)) continue;
        const x = X(e.t);
        ctx.strokeStyle = e.code === 6 || e.code === 5 ? c.blue : c.red; ctx.lineWidth = 1;
        ctx.beginPath(); ctx.moveTo(x, padT); ctx.lineTo(x, padT + ph); ctx.stroke();
      }
    };
    draw();
    return () => { cancelAnimationFrame(raf); ro.disconnect(); };
  }, [themeKey]);
  return <div className="chart"><canvas ref={ref} className="chart-canvas" role="img" aria-label="Flow, setpoint and line pressure, last ten seconds" /></div>;
}

const EDGES = [100, 250, 500, 1000, 2000, 4000];
const NAMES = ['<0.1', '0.25', '0.5', '1', '2', '4', '>4'];
function Histogram({ rows }) {
  const bins = new Array(EDGES.length + 1).fill(0);
  const n = Math.min(rows.length, 500);
  for (let i = rows.length - n; i < rows.length; i++) {
    const j = Math.abs(rows[i][6]); let b = 0;
    while (b < EDGES.length && j >= EDGES[b]) b++;
    bins[b]++;
  }
  const peak = Math.max(1, ...bins);
  return (
    <div className="hist" role="img" aria-label="Start-time jitter of the last 500 control steps">
      {bins.map((b, i) => (
        <div className="hist-col" key={i}>
          <div className="hist-bar" data-hot={i >= 4 ? '1' : '0'} style={{ transform: `scaleY(${n ? b / peak : 0})` }} />
          <span className="num hist-name">{NAMES[i]}</span>
        </div>
      ))}
    </div>
  );
}

export default function Dock({ s, collapsed, onToggle, themeKey }) {
  const rows = s.samples;
  const stat = s.last?.stat;
  const tail = rows.slice(-20);
  const cyc = tail.length ? tail.reduce((a, r) => a + r[5], 0) / tail.length : 0;
  const worst = rows.slice(-200).reduce((m, r) => Math.max(m, r[5]), 0);
  const flowNow = delivery(s).flow;
  const jmax = rows.slice(-200).reduce((m, r) => Math.max(m, Math.abs(r[6])), 0);
  return (
    <section className={`dock ${collapsed ? 'collapsed' : ''}`} aria-label="Live data">
      <header className="dock-head">
        <h2>Live data</h2>
        <span className={`chip ${s.conn === 'live' ? 'ready' : 'error'}`}>{s.conn === 'live' ? '20 Hz' : 'Reconnecting'}</span>
        <div className="dock-legend">
          <span><i style={{ background: 'var(--blue)' }} />Flow mL/h</span>
          <span><i style={{ background: 'var(--ink3)' }} />Setpoint</span>
          <span><i style={{ background: 'var(--ink2)' }} />Pressure kPa</span>
        </div>
        <span style={{ flex: 1 }} />
        <button className="btn ghost icon sm" aria-label={collapsed ? 'Expand' : 'Collapse'} onClick={onToggle}><ChevronDown style={{ rotate: collapsed ? '180deg' : '0deg' }} /></button>
      </header>
      {!collapsed && (
        <div className="dock-body">
          <div className="dock-cell hist-cell">
            <header><strong>Start jitter</strong><span className="meta">ms, last 500</span></header>
            <Histogram rows={rows} />
          </div>
          <div className="dock-cell flow-cell">
            <header><strong>Flow and pressure</strong><span className="meta num">{fixed(flowNow, 1)} mL/h</span></header>
            <Scope themeKey={themeKey} />
          </div>
          <div className="dock-cell info">
            <header><strong>Real-time budget</strong><button className="btn ghost sm" style={{ marginLeft: 'auto' }} aria-label="Reset counters" title="Reset counters" onClick={() => api('/api/cmd?type=resetstats')}><RotateCcw />Reset</button></header>
            <div className="dock-info">
              <div className="stat-grid">
                <div className="stat"><span>Step now</span><b>{fixed(cyc / 1000, 2)} ms</b></div>
                <div className="stat"><span>Worst step</span><b>{fixed(worst / 1000, 2)} ms</b></div>
                <div className="stat"><span>Deadline misses</span><b className={stat?.dmiss ? 'tone-bad' : ''}>{stat?.dmiss ?? 0}</b></div>
                <div className="stat"><span>Jitter misses</span><b className={stat?.jmiss ? 'tone-bad' : ''}>{stat?.jmiss ?? 0}</b></div>
                <div className="stat"><span>Worst jitter</span><b>{fixed(jmax / 1000, 2)} ms</b></div>
                <div className="stat"><span>Steps run</span><b>{stat?.cycles ?? 0}</b></div>
              </div>
            </div>
          </div>
        </div>
      )}
    </section>
  );
}
