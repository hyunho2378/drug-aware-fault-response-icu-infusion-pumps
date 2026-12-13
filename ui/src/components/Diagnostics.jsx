import { AlertTriangle, CircleAlert, Info } from 'lucide-react';

export default function Diagnostics({ items }) {
  if (!items.length) return null;
  return (
    <ul className="diag">
      {items.map((d) => (
        <li key={d.id} className={`diag-${d.severity}`}>
          {d.severity === 'error' ? <CircleAlert /> : d.severity === 'warning' ? <AlertTriangle /> : <Info />}
          <div><span className="code">{d.code}</span><span className="msg">{d.msg}</span></div>
        </li>
      ))}
    </ul>
  );
}
