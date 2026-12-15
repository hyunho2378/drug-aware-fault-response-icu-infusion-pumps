import { limits } from './limits.js';

export const MODE = ['Idle', 'Running', 'Bolus', 'Alarm', 'Safe state'];
export const ALARM = ['None', 'Occlusion', 'Reservoir empty', 'Watchdog recovery', 'Over rate'];

export const fixed = (v, n = 1) => (Number.isFinite(v) ? v.toFixed(n) : '0');
export const secs = (ms) => `${(ms / 1000).toFixed(1)} s`;

const FAULT = {
  1: 'Kill controller',
  2: 'Freeze controller',
  3: 'Starve CPU',
  4: 'Crash dashboard server',
  5: 'Kink tube',
  6: 'Clear faults',
  7: 'Key bounce',
  10: 'Kill supervisor',
  11: 'Rogue latch',
};

export function describe(e, procs) {
  const NAMES = ['pump', 'controller', 'supervisor', 'dashboard server', 'fault injector'];
  const name = (i) => NAMES[i] ?? 'process';
  switch (e.code) {
    case 1: return { text: 'System boot', tone: 'neutral' };
    case 2: return { text: `Started ${name(e.src)}`, tone: e.b > 0 ? 'warn' : 'neutral' };
    case 3: return { text: `${name(e.src)} died`, tone: 'bad' };
    case 4: return { text: `Heartbeat lost for ${fixed(e.a / 1000, 0)} ms`, tone: 'bad' };
    case 5: return { text: `Valve closed ${fixed(e.a / 1000, 1)} ms after the last heartbeat`, tone: 'good' };
    case 6: return { text: `Controller back in ${e.a} ms`, tone: 'good' };
    case 7: return { text: `Fault: ${FAULT[e.a] ?? 'unknown'}`, tone: 'bad' };
    case 8: return { text: `Occlusion alarm at ${e.a} kPa`, tone: 'warn' };
    case 9: return { text: 'Alarm acknowledged', tone: 'neutral' };
    case 10: return { text: e.a === 0 ? 'Controller scheduling: real time, FIFO 50' : 'Controller scheduling: fair share, RR 9', tone: 'warn' };
    case 11: return { text: `Control step ${fixed(e.a / 1000, 1)} ms`, tone: 'bad' };
    case 12: return { text: `CPU hogs on ${e.a} cores for ${e.b} s at priority 30`, tone: 'bad' };
    case 13: return { text: 'CPU hogs stopped', tone: 'neutral' };
    case 14: return { text: 'Safety latch released', tone: 'neutral' };
    case 15: return { text: `Rate set to ${fixed(e.a / 10, 1)} mL/h`, tone: 'neutral' };
    case 16: return { text: 'Over rate', tone: 'bad' };
    case 17: return { text: 'Fault scored', tone: 'neutral' };
    case 18: return { text: 'Drug changed', tone: 'neutral' };
    case 19: return { text: 'Supervisor mode changed', tone: 'neutral' };
    case 20: return { text: `No flow for ${fixed(e.a / 1000, 1)} s`, tone: 'bad' };
    case 21: return { text: 'Blocked by policy', tone: 'good' };
    case 22: return { text: 'Latch not blocked', tone: 'bad' };
    case 23: return { text: 'Supervisor silent', tone: 'bad' };
    case 24: return { text: `Supervisor restarted by slm (${e.b})`, tone: 'warn' };
    case 25: return { text: `Repeated faults: every drug held (${e.a})`, tone: 'bad' };
    case 26: return { text: 'Controller state block damaged, rebuilt', tone: 'warn' };
    case 27: return { text: 'Supervisor connection to the pump lost', tone: 'bad' };
    case 28: return { text: `No healthy controller after ${fixed(e.a / 1000, 1)} s: valve held`, tone: 'bad' };
    default: return { text: `Event ${e.code}`, tone: 'neutral' };
  }
}
