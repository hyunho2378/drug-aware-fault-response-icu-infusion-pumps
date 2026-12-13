import { Skull, Snowflake, Cpu, Box } from 'lucide-react';
import { GROUPS, PROCS } from '../lib/model.js';
import { nodeState } from './Diagram.jsx';
import { api } from '../lib/store.js';

export default function ProcessesPanel({ s, selected, onSelect }) {
  const stop = (e, path) => { e.stopPropagation(); api(path); };
  return (
    <>
      <div className="panel-head"><h2>Processes</h2><span className="chip">{PROCS.length}</span></div>
      <div className="panel-body tree">
        {GROUPS.map((g) => (
          <div className="tree-group" key={g.id}>
            <header><span>{g.name}</span><span className="meta">{PROCS.filter((p) => p.group === g.id).length}</span></header>
            {PROCS.filter((p) => p.group === g.id).map((m) => {
              const { p, status, text } = nodeState(s, m);
              return (
                <div key={m.key} className={`tree-row ${status === 'error' ? 'flagged' : ''}`} role="option" aria-selected={selected === m.key} tabIndex={0}
                  onClick={() => onSelect(m.key)} onKeyDown={(e) => { if (e.key === 'Enter') onSelect(m.key); }}>
                  <span className="row-glyph"><Box /></span>
                  <span className="row-name"><span>{m.label}</span></span>
                  <span className="row-side">
                    {m.key === 'ctl' && (
                      <span className="row-actions">
                        <button className="btn ghost icon sm" title="Freeze controller" aria-label="Freeze controller" onClick={(e) => stop(e, '/api/fault?type=hang_ctl')}><Snowflake /></button>
                        <button className="btn ghost icon sm danger" title="Kill controller" aria-label="Kill controller" onClick={(e) => stop(e, '/api/fault?type=kill_ctl')}><Skull /></button>
                      </span>
                    )}
                    <span className={`chip ${status === 'ok' ? 'ready' : status}`}>{text}</span>
                  </span>
                </div>
              );
            })}
          </div>
        ))}
      </div>
    </>
  );
}
