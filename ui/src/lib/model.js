import { limits } from './limits.js';
import { ALARM, fixed } from './format.js';

// Display metadata for the five processes (index = slot in the shared telemetry block).
export const PROCS = [
  { i: 0, key: 'plant', label: 'Pump', exe: 'lf-plant', role: 'Pump hardware', group: 'plant' },
  { i: 1, key: 'ctl', label: 'Controller', exe: 'lf-ctl', role: 'PID rate loop, 10 ms', group: 'control' },
  { i: 2, key: 'safety', label: 'Supervisor', exe: 'lf-safety', role: 'Watchdog, dose ledger, rate cap', group: 'control' },
  { i: 3, key: 'gateway', label: 'Dashboard server', exe: 'lf-gateway', role: 'HTTP and event stream', group: 'services' },
  { i: 4, key: 'chaos', label: 'Fault injector', exe: 'lf-chaos', role: 'Kills, freezes and starves processes', group: 'services' },
];
export const GROUPS = [
  { id: 'plant', name: 'Plant' },
  { id: 'control', name: 'Control' },
  { id: 'services', name: 'Services' },
];

export function procState(s, meta) {
  const p = s.last?.procs?.find((x) => x.i === meta.i);
  const gwDown = meta.key === 'gateway' && s.conn !== 'live';
  let status = 'ok';
  let text = p ? 'Running' : 'Waiting';
  if (gwDown) { status = 'error'; text = 'Unreachable'; }
  else if (p && p.alive === 0) { status = 'error'; text = 'Down'; }
  else if (p && p.restarts > 0 && s.last && s.last.up_ms - p.since < 2500) { status = 'restart'; text = 'Restarted'; }
  return { p, status, text };
}

// Pre-run style checks, derived live from telemetry.
export function diagnose(s) {
  const out = [];
  const d = s.last;
  if (!d) return out;
  if (d.plant?.latch === 1) out.push({ id: 'latch', severity: 'error', code: 'Valve closed', msg: 'Flow 0 mL/h' });
  for (const m of PROCS) {
    const { status, text } = procState(s, m);
    if (status === 'error') out.push({ id: `down-${m.key}`, severity: 'error', code: m.label, msg: text });
  }
  const alarm = d.ctl?.alarm ?? 0;
  if (alarm === 4) out.push({ id: 'overrate', severity: 'error', code: 'Over rate', msg: 'Valve held, ack needed' });
  else if (alarm) out.push({ id: 'alarm', severity: 'warning', code: 'Alarm', msg: `${ALARM[alarm]}, ack needed` });
  if (d.stat?.dmiss) out.push({ id: 'dmiss', severity: 'warning', code: 'Deadline', msg: `${d.stat.dmiss} steps over ${fixed(limits.deadlineUs / 1000, 1)} ms` });
  if (d.stat?.jmiss) out.push({ id: 'jmiss', severity: 'warning', code: 'Jitter', msg: `${d.stat.jmiss} wake-ups over ${fixed(limits.jitterUs / 1000, 1)} ms late` });
  if ((d.plant?.reservoir ?? 100) < 10) out.push({ id: 'res', severity: 'warning', code: 'Reservoir', msg: 'Under 10 mL' });
  if (d.ctl?.sched === 1) out.push({ id: 'sched', severity: 'info', code: 'Scheduling', msg: 'Controller RR 9' });
  return out;
}
