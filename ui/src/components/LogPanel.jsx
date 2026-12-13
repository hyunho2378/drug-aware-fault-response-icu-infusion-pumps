import { useEffect, useRef } from 'react';
import { describe, fixed } from '../lib/format.js';

export default function LogPanel({ s, focusId }) {
  const items = s.events.slice(-60).reverse();
  const ref = useRef(null);
  useEffect(() => { ref.current?.scrollIntoView({ block: 'nearest' }); }, [focusId]);
  return (
    <>
      <div className="panel-head"><h2>Timeline</h2><span className="chip">{s.events.length}</span></div>
      <div className="panel-body tree">
        {items.map((e) => {
          const d = describe(e, s.last?.procs);
          return (
            <div key={e.id} ref={e.id === focusId ? ref : undefined} className={`log-row log-${d.tone} ${e.id === focusId ? 'focus' : ''}`}>
              <span className="num log-t">{fixed(e.t / 1000, 1)}</span>
              <span className="log-text">{d.text}</span>
            </div>
          );
        })}
      </div>
    </>
  );
}
