import { describe, fixed } from '../lib/format.js';

export default function LogPanel({ s }) {
  const items = s.events.slice(-60).reverse();
  return (
    <>
      <div className="panel-head"><h2>Timeline</h2><span className="chip">{s.events.length}</span></div>
      <div className="panel-body tree">
        {items.map((e) => {
          const d = describe(e, s.last?.procs);
          return (
            <div key={e.id} className={`log-row log-${d.tone}`}>
              <span className="num log-t">{fixed(e.t / 1000, 1)}</span>
              <span className="log-text">{d.text}</span>
            </div>
          );
        })}
      </div>
    </>
  );
}
