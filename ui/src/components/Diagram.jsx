import { useEffect, useLayoutEffect, useRef, useState, useImperativeHandle, forwardRef } from 'react';
import { PROCS, procState } from '../lib/model.js';
import { fixed } from '../lib/format.js';
import { delivery } from './BudgetBar.jsx';

// Nodes are HTML boxes in CSS pixels; the edge layer is an SVG in the same pixel space.
// Layout is recomputed from the canvas size, so text never scales below its token size at zoom 100%.
const NODE_W = 160, NODE_H = 56, GAP = 16;

function layout(w, h) {
  if (w >= 600) {
    const nw = Math.min(NODE_W, (w - 4 * GAP) / 3);
    const top = Math.max(NODE_H / 2 + 8, h * 0.24), bot = Math.min(h - NODE_H / 2 - 8, h * 0.76);
    return { nw, pos: {
      safety: { x: w * 0.3, y: top }, chaos: { x: w * 0.76, y: top },
      plant: { x: GAP + nw / 2, y: bot }, ctl: { x: w / 2, y: bot }, gateway: { x: w - GAP - nw / 2, y: bot },
    } };
  }
  const nw = Math.min(NODE_W, (w - 3 * GAP) / 2);
  const c1 = GAP + nw / 2, c2 = w - GAP - nw / 2;
  const step = NODE_H + Math.max(GAP, Math.min(48, (h - 3 * NODE_H) / 2));
  const y0 = Math.max(8, (h - 2 * step - NODE_H) / 2) + NODE_H / 2;
  return { nw, pos: {
    safety: { x: c1, y: y0 }, chaos: { x: c2, y: y0 },
    ctl: { x: c1, y: y0 + step }, gateway: { x: c2, y: y0 + step },
    plant: { x: c2, y: y0 + 2 * step },
  } };
}

const EDGES = [
  { id: 'devctl', a: 'ctl', b: 'plant', label: 'devctl' },
  { id: 'hb', a: 'ctl', b: 'safety', label: 'heartbeat' },
  { id: 'latch', a: 'safety', b: 'plant', label: 'latch', latch: true },
  { id: 'msg1', a: 'gateway', b: 'ctl', label: 'MsgSend' },
  { id: 'msg2', a: 'gateway', b: 'chaos', label: 'MsgSend' },
];

export function nodeMetric(key, s) {
  const d = s.last;
  const row = s.samples[s.samples.length - 1];
  switch (key) {
    case 'plant': return d?.plant?.latch ? 'Valve closed' : `${fixed(delivery(s).flow, 1)} mL/h`;
    case 'ctl': return `${fixed((row ? row[5] : 0) / 1000, 2)} ms step`;
    case 'safety': { const n = d?.stat?.trips ?? 0; return `${n} ${n === 1 ? 'trip' : 'trips'}`; }
    case 'gateway': return s.conn === 'live' ? '20 Hz' : 'No stream';
    default: return 'Armed';
  }
}

const NAME = { gateway: 'Server', chaos: 'Injector' };

// The pump node reports delivery, the other nodes report process state.
export function nodeState(s, m) {
  const st = procState(s, m);
  if (m.key !== 'plant' || st.status === 'error') return st;
  if (s.last?.plant?.latch === 1) return { ...st, status: 'error', text: 'Held' };
  return { ...st, text: s.last?.ctl?.running === 1 ? 'Delivering' : 'Idle' };
}

const Diagram = forwardRef(function Diagram({ s, selected, onSelect, onZoom }, ref) {
  const wrap = useRef(null);
  const [size, setSize] = useState({ w: 0, h: 0 });
  const [view, setView] = useState({ k: 1, x: 0, y: 0 });
  const viewRef = useRef(view);
  viewRef.current = view;
  const drag = useRef(null);
  const latched = s.last?.plant?.latch === 1;

  useLayoutEffect(() => {
    const el = wrap.current;
    const ro = new ResizeObserver(() => setSize({ w: el.clientWidth, h: el.clientHeight }));
    ro.observe(el);
    setSize({ w: el.clientWidth, h: el.clientHeight });
    return () => ro.disconnect();
  }, []);

  const apply = (v) => { setView(v); onZoom?.(v.k); };
  const zoomAt = (f, cx, cy) => {
    const v = viewRef.current;
    const k = Math.max(0.5, Math.min(3, v.k * f));
    const r = k / v.k;
    apply({ k, x: cx - (cx - v.x) * r, y: cy - (cy - v.y) * r });
  };
  useImperativeHandle(ref, () => ({
    zoomBy: (f) => zoomAt(f, (wrap.current?.clientWidth ?? 0) / 2, (wrap.current?.clientHeight ?? 0) / 2),
    fit: () => apply({ k: 1, x: 0, y: 0 }),
  }));

  useEffect(() => {
    const el = wrap.current;
    const onWheel = (e) => {
      e.preventDefault();
      const b = el.getBoundingClientRect();
      zoomAt(Math.exp(-e.deltaY * 0.0015), e.clientX - b.left, e.clientY - b.top);
    };
    el.addEventListener('wheel', onWheel, { passive: false });
    return () => el.removeEventListener('wheel', onWheel);
  }, []);

  const down = (e) => {
    if (e.target.closest('.node')) return;
    drag.current = { x: e.clientX, y: e.clientY, vx: viewRef.current.x, vy: viewRef.current.y };
    e.currentTarget.setPointerCapture(e.pointerId);
    onSelect(null);
  };
  const move = (e) => {
    if (!drag.current) return;
    apply({ ...viewRef.current, x: drag.current.vx + e.clientX - drag.current.x, y: drag.current.vy + e.clientY - drag.current.y });
  };
  const up = () => { drag.current = null; };

  const isDown = (key) => procState(s, PROCS.find((p) => p.key === key)).status === 'error';
  const { nw, pos } = layout(size.w, size.h);

  return (
    <div className="diagram" ref={wrap} onPointerDown={down} onPointerMove={move} onPointerUp={up} role="img" aria-label="Process diagram">
      {size.w > 0 && (
        <div className="world" style={{ transform: `translate(${view.x}px, ${view.y}px) scale(${view.k})` }}>
          <svg className="edges" width={size.w} height={size.h} aria-hidden="true">
            {EDGES.map((e) => {
              const a = pos[e.a], b = pos[e.b];
              const dead = isDown(e.a) || isDown(e.b);
              const cut = e.latch && latched;
              return <line key={e.id} x1={a.x} y1={a.y} x2={b.x} y2={b.y} className={`edge ${dead ? 'dead' : ''} ${cut ? 'cut' : ''}`} />;
            })}
          </svg>
          {EDGES.map((e) => {
            const a = pos[e.a], b = pos[e.b];
            const cut = e.latch && latched;
            const dead = isDown(e.a) || isDown(e.b);
            const mx = (a.x + b.x) / 2, my = (a.y + b.y) / 2;
            const hit = Object.values(pos).some((q) => Math.abs(q.x - mx) < nw / 2 + 36 && Math.abs(q.y - my) < NODE_H / 2 + 10);
            if (hit) return null;
            return (
              <span key={e.id} className={`edge-tag ${cut || dead ? 'bad' : ''}`} style={{ left: (a.x + b.x) / 2, top: (a.y + b.y) / 2 }}>
                {cut ? 'latched' : e.label}
              </span>
            );
          })}
          {PROCS.map((m) => {
            const p = pos[m.key];
            const { status, text } = nodeState(s, m);
            return (
              <button key={m.key} type="button" className={`node node-${status} ${selected === m.key ? 'sel' : ''}`}
                style={{ left: p.x - nw / 2, top: p.y - NODE_H / 2, width: nw, height: NODE_H }}
                onClick={() => onSelect(m.key)} aria-label={`${m.label}, ${text}`}>
                <span className="node-head"><strong>{NAME[m.key] ?? m.label}</strong><span className="node-state">{text}</span></span>
                <span className="node-metric num">{nodeMetric(m.key, s)}</span>
              </button>
            );
          })}
        </div>
      )}
    </div>
  );
});
export default Diagram;
