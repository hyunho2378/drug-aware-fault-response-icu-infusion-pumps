import { PROCS, procState } from '../lib/model.js';
import { nodeMetric, nodeState } from './Diagram.jsx';

// Narrow screens: the process graph becomes a list with one state word and one value per process.
export default function StatusList({ s }) {
  const latched = s.last?.plant?.latch === 1;
  return (
    <ul className="status-list" aria-label="Processes">
      {PROCS.map((m) => {
        const st = nodeState(s, m);
        return (
          <li key={m.key} className={`status-item node-${st.status}`}>
            <strong>{m.label}</strong>
            <span className="status-state">{st.text}</span>
            <span className="num status-val">{nodeMetric(m.key, s)}</span>
          </li>
        );
      })}
      <li className={`status-item ${latched ? 'node-error' : 'node-ok'}`}>
        <strong>Latch</strong><span className="status-state">{latched ? 'Closed' : 'Open'}</span><span />
      </li>
    </ul>
  );
}
