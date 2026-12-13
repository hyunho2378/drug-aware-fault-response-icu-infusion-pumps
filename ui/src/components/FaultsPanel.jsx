import { Skull, Snowflake, Cpu, ServerCrash, Cable, RotateCcw, Keyboard, ShieldOff, ShieldAlert } from 'lucide-react';
import { api } from '../lib/store.js';

export const FAULTS = [
  { id: 'kill_ctl', label: 'Kill controller', short: 'Kill', note: 'SIGKILL to lf-ctl. The supervisor closes the valve and restarts it.', Icon: Skull },
  { id: 'hang_ctl', label: 'Freeze controller', short: 'Freeze', note: 'Stops lf-ctl without killing it. The heartbeat goes silent.', Icon: Snowflake },
  { id: 'cpu_hog', label: 'Starve CPU', short: 'Starve', note: 'Busy loops on every core at priority 30 for 8 s.', Icon: Cpu, arg: 8 },
  { id: 'kill_gateway', label: 'Crash server', short: 'Crash server', note: 'Kills lf-gateway. This page reconnects by itself.', Icon: ServerCrash },
  { id: 'occlude', label: 'Kink tube', short: 'Kink', note: 'Line pressure climbs until the occlusion alarm trips.', Icon: Cable, arg: 1 },
  { id: 'bounce', label: 'Key bounce', short: 'Key bounce', note: 'One key press read as ten. The command jumps to ten times the order.', Icon: Keyboard },
  { id: 'kill_safety', label: 'Kill supervisor', short: 'Kill supervisor', note: 'SIGKILL to the supervisor. The pump shuts the valve, slm restarts the supervisor.', Icon: ShieldOff },
  { id: 'rogue_latch', label: 'Rogue latch', short: 'Rogue latch', note: 'The fault injector tries to close the valve itself. The pump driver refuses it.', Icon: ShieldAlert },
  { id: 'clear', label: 'Clear faults', short: 'Clear', note: 'Stops the hogs and releases the tube.', Icon: RotateCcw },
];
export const fire = (f) => api(`/api/fault?type=${f.id}${f.arg ? `&arg=${f.arg}` : ''}`);

export default function FaultsPanel({ s }) {
  const stat = s.last?.stat;
  return (
    <>
      <div className="panel-head"><h2>Fault lab</h2></div>
      <div className="panel-body padded">
        <div className="stack">
          {FAULTS.map((f) => (
            <button key={f.id} className="preset-card fault-card" onClick={() => fire(f)}>
              <span className="fault-title"><f.Icon /><strong>{f.label}</strong></span>
              <span>{f.note}</span>
            </button>
          ))}
        </div>
        <div className="stat-grid">
          <div className="stat"><span>Last trip</span><b>{stat?.trips ? `${(stat.trip_us / 1000).toFixed(1)} ms` : 'none'}</b></div>
          <div className="stat"><span>Recovery</span><b>{stat?.trips ? `${stat.recover_ms} ms` : 'none'}</b></div>
        </div>
      </div>
    </>
  );
}
