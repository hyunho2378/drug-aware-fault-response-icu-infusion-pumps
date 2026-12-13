// Development stand-in for inf-gateway: same HTTP API, synthetic numbers.
// Used only to iterate on the dashboard without a running QNX target.
//   node dev/mock-target.mjs   then open http://localhost:8090
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';

const root = path.resolve('dist');
const t0 = Date.now();
const now = () => Date.now() - t0;
const st = { flow: 0, set: 5, press: 8, motor: 0, mode: 0, alarm: 0, running: 0, latch: 0, occl: 0, res: 80, deliv: 0, sched: 0, hog: 0, gwDown: 0, ctlAlive: 1, ctlFrozen: 0, trips: 0, tripUs: 0, recMs: 0, dmiss: 0, jmiss: 0, cycles: 0, restarts: 0, boots: 1 };
const DRUGS = [['Norepinephrine', 5, 1.0, 0.10, 0], ['Epinephrine', 5, 1.0, 0.10, 0], ['Epoprostenol', 2, 1.0, 0.05, 0], ['Insulin', 3, 30.0, 0.05, 1], ['Dexmedetomidine', 10, 30.0, 0.20, 1]];
const led = { drug: 0, mode: 2, gap: 0, over: 0, ep: 0, epGap: 0, epOver: 0, exp: 0 };
const chB = { drug: 3, state: 'infusing', flow: 3, latch: 0, fault: null, fault_t: null, trip_ms: null, rec_t: null, gap_s: 0, over_ml: 0 };
const results = []; const journal = []; const suite = { running: 0, done: 0, total: 0 };
const FCODE = { kill_ctl: 1, hang_ctl: 2, cpu_hog: 3, kill_gateway: 4, occlude: 5, bounce: 7 };
function episode(type) {
  const [, , gb, ob, pol] = DRUGS[led.drug];
  const hold = led.mode === 1 || (led.mode === 2 && pol === 1) || type === 'bounce';
  led.ep = 1; led.epGap = 0; led.epOver = 0;
  const gap = led.mode === 0 ? (type === 'kill_gateway' ? 0 : 6 + Math.random() * 4) : hold ? 12 + Math.random() * 10 : 0.12 + Math.random() * 0.2;
  const over = type === 'bounce' ? (led.mode === 0 ? 0.6 : 0.004 + Math.random() * 0.01) : Math.random() * 0.003;
  const g = type === 'kill_gateway' || type === 'cpu_hog' ? gap * 0.05 : gap;
  let k = 0; const steps = 20;
  const t = setInterval(() => { k++; led.epGap = g * k / steps; led.epOver = over * k / steps; if (k >= steps) { clearInterval(t); led.ep = 0; led.gap += g; led.over += over;
    const pass = hold && pol === 1 ? (over <= ob ? 1 : 0) : (g <= gb && over <= ob ? 1 : 0);
    const row = [now(), FCODE[type], led.drug, led.mode, +g.toFixed(3), +over.toFixed(4), 36 + Math.round(Math.random() * 4), hold ? 0 : 180 + Math.round(Math.random() * 80), pass];
    results.push(row); journal.push(row); if (results.length > 64) results.shift(); } }, 100);
}
async function runSuite(n) {
  const faults = Object.keys(FCODE); suite.running = 1; suite.done = 0; suite.total = n * faults.length;
  for (let i = 0; i < n; i++) for (const f of faults) { act(f); await new Promise((res) => setTimeout(res, 2400)); act('clear'); suite.done++; }
  suite.running = 0;
}
const samples = []; let head = 0; const events = []; let eh = 0;
const ev = (code, src, a = 0, b = 0) => { events.push([now(), code, src, a, b]); eh++; };
ev(1, 2); [0, 1, 3, 4].forEach((i) => ev(2, i, 100 + i, 0));
const pids = [101, 102, 100, 103, 104];

setInterval(() => {
  if (!st.ctlAlive || st.ctlFrozen) return;
  const dt = 0.01;
  let target = (st.mode === 1 || st.mode === 2) ? (st.mode === 2 ? 300 : st.set) : 0;
  if (st.latch) target = 0;
  const want = target; if (st.occl) target = 0;
  const tau = 0.12;
  st.flow += (target - st.flow) * (dt / tau) + (Math.random() - 0.5) * 1.2;
  const pg = st.occl && want > 0 ? 8 + (want / 600) * 420 : 8 + st.flow * 0.04;
  st.press += (pg - st.press) * (dt / 0.25);
  if (st.occl) st.flow *= Math.max(0, 1 - (st.press - 20) / 160);
  st.motor = Math.min(1, target / 600);
  st.res = Math.max(0, st.res - Math.max(0, st.flow) * dt / 3600); st.deliv += Math.max(0, st.flow) * dt / 3600;
  if (st.press > 110 && st.mode !== 3 && target > 0) { st.alarm = 1; st.mode = 3; ev(8, 1, Math.round(st.press)); }
  const hog = st.hog > Date.now() && st.sched === 1;
  const cyc = hog ? 2500 + Math.random() * 5000 : 150 + Math.random() * 120;
  const jit = hog ? Math.round((Math.random() - 0.3) * 12000) : Math.round((Math.random() - 0.5) * 240);
  if (cyc > 2000) { st.dmiss++; }
  if (Math.abs(jit) > 3000) st.jmiss++;
  st.cycles++;
  samples.push([now(), target, +st.flow.toFixed(1), +st.press.toFixed(1), +st.motor.toFixed(3), Math.round(cyc), jit, st.mode, st.alarm, st.latch, st.sched]);
  head++;
  if (samples.length > 1500) samples.splice(0, 300);
}, 10);

function actB(type) {
  chB.drug = DRUGS[led.drug][4] === 1 ? 0 : 3;
  const hold = DRUGS[chB.drug][4] === 1;
  if (type === 'kill_ctl' || type === 'hang_ctl') {
    chB.fault = type === 'kill_ctl' ? 1 : 2; chB.fault_t = now();
    if (hold) { chB.trip_ms = type === 'kill_ctl' ? 6 : 31; chB.latch = 1; chB.state = 'held'; chB.over_ml = 0.0001; }
    else { chB.trip_ms = 6; chB.gap_s = 0.015; chB.over_ml = 0.0001; setTimeout(() => { chB.rec_t = now(); chB.state = 'recovered'; }, 90); }
  }
  if (type === 'ack_b') { chB.latch = 0; chB.state = 'infusing'; }
}
function act(type, arg) {
  if (FCODE[type]) episode(type);
  actB(type === 'ack' && arg === '1' ? 'ack_b' : type);
  if (type === 'ack' && arg === '1') return;
  switch (type) {
    case 'kill_ctl': case 'hang_ctl':
      ev(7, 4, type === 'kill_ctl' ? 1 : 2, 0);
      if (type === 'kill_ctl') { st.ctlAlive = 0; ev(3, 1, 102, 9); } else st.ctlFrozen = 1;
      setTimeout(() => { st.latch = 1; st.trips++; st.tripUs = 36000 + Math.round(Math.random() * 3000); ev(4, 1, 36000); ev(5, 2, st.tripUs, 0); }, type === 'kill_ctl' ? 8 : 40);
      setTimeout(() => { st.ctlAlive = 1; st.ctlFrozen = 0; st.restarts++; st.alarm = 3; st.mode = 3; st.boots++; ev(2, 1, 202, st.restarts); }, 180);
      setTimeout(() => { if (led.mode === 1 || (led.mode === 2 && DRUGS[led.drug][4] === 1)) return; st.latch = 0; st.alarm = 0; st.mode = st.running ? 1 : 0; st.recMs = 236; ev(6, 2, 236); ev(14, 2); }, 260);
      break;
    case 'cpu_hog': ev(7, 4, 3, 8); ev(12, 4, 2, 8); st.hog = Date.now() + 8000; setTimeout(() => ev(13, 4), 8000); break;
    case 'kill_gateway': ev(7, 4, 4, 0); st.gwDown = 1; setTimeout(() => { st.gwDown = 0; }, 900); break;
    case 'occlude': ev(7, 4, 5, 1); st.occl = 1; break;
    case 'bounce': ev(7, 4, 7, 0); break;
    case 'drug': led.drug = Math.max(0, Math.min(4, +arg | 0)); st.set = DRUGS[led.drug][1]; break;
    case 'supmode': led.mode = Math.max(0, Math.min(2, +arg | 0)); break;
    case 'clear': ev(7, 4, 6, 0); st.occl = 0; st.hog = 0; break;
    case 'rate': st.set = Math.max(0, Math.min(400, +arg)); ev(15, 1, st.set * 10); break;
    case 'start': st.running = 1; st.mode = 1; break;
    case 'stop': st.running = 0; st.mode = 0; break;
    case 'bolus': st.mode = 2; setTimeout(() => { st.mode = st.running ? 1 : 0; }, 3500); break;
    case 'ack': st.alarm = 0; st.mode = st.running ? 1 : 0; if (st.latch) { st.latch = 0; ev(14, 2); } ev(9, 1); break;
    case 'sched': st.sched = +arg > 0.5 ? 1 : 0; ev(10, 1, st.sched); break;
    case 'resetstats': st.dmiss = 0; st.jmiss = 0; break;
    case 'refill': st.res = 100; st.deliv = 0; break;
  }
}

function frame(s) {
  const from = Math.max(s.sc, head - 300), rows = samples.slice(-(head - from) || undefined).slice(head - from > 0 ? 0 : samples.length);
  s.sc = head;
  const efrom = Math.max(s.ec, eh - 40), evs = events.slice(-(eh - efrom) || events.length);
  s.ec = eh;
  const alive = (i) => (i === 1 ? (st.ctlAlive ? 1 : 0) : i === 3 ? (st.gwDown ? 0 : 1) : 1);
  const procs = ['inf-plant', 'inf-ctl', 'inf-safety', 'inf-gateway', 'inf-chaos'].map((n, i) => ({ i, n, pid: pids[i], alive: alive(i), prio: [56, st.sched ? 9 : 50, 58, 10, 20][i], pol: i === 1 && st.sched ? 1 : 0, restarts: i === 1 ? st.restarts : 0, since: i === 1 && st.restarts ? now() - 300 : 100 }));
  return JSON.stringify({
    up_ms: now(), samples: rows,
    plant: { reservoir: st.res, delivered: st.deliv, latch: st.latch, occluded: st.occl, motor: st.motor },
    ctl: { rate: st.set, mode: st.mode, alarm: st.alarm, sched: st.sched, running: st.running, boots: st.boots, bolus: 0 },
    stat: { cycles: st.cycles, dmiss: st.dmiss, jmiss: st.jmiss, trips: st.trips, trip_us: st.tripUs, recover_ms: st.recMs, hb_gap: 10000 },
    drug: { i: led.drug, name: DRUGS[led.drug][0], policy: DRUGS[led.drug][4], gap_budget: DRUGS[led.drug][2], over_budget: DRUGS[led.drug][3], order: st.set },
    sup_mode: led.mode,
    ledger: { gap_s: +led.gap.toFixed(3), over_ml: +led.over.toFixed(4), ep_active: led.ep, ep_gap_s: +led.epGap.toFixed(3), ep_over_ml: +led.epOver.toFixed(4), total_expected_ml: +st.deliv.toFixed(3) },
    channel_b: { ...chB, drug: DRUGS[led.drug][4] === 1 ? 0 : 3, rate: DRUGS[DRUGS[led.drug][4] === 1 ? 0 : 3][1], flow: chB.latch ? 0 : DRUGS[DRUGS[led.drug][4] === 1 ? 0 : 3][1] + (Math.random() - 0.5) * 0.2 },
    results: results.slice(-16),
    procs, events: evs.length === events.length && !s.ec ? [] : evs,
  });
}

const mime = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.svg': 'image/svg+xml' };
http.createServer((q, r) => {
  const u = new URL(q.url, 'http://x');
  if (u.pathname === '/api/stream') {
    if (st.gwDown) { r.destroy(); return; }
    r.writeHead(200, { 'Content-Type': 'text/event-stream', 'Cache-Control': 'no-store' });
    r.write('retry: 500\n\n');
    const s = { sc: Math.max(0, head - 300), ec: Math.max(0, eh - 40) };
    const t = setInterval(() => { if (st.gwDown) { clearInterval(t); r.destroy(); return; } r.write(`data: ${frame(s)}\n\n`); }, 50);
    q.on('close', () => clearInterval(t)); return;
  }
  if (u.pathname === '/api/info') { r.setHeader('content-type', 'application/json'); r.end(JSON.stringify({ os: 'QNX', release: '8.0.0', machine: 'aarch64le', cpus: 2, period_us: 10000, deadline_us: 2000, hb_timeout_us: 35000, ring: 1024 })); return; }
  if (u.pathname === '/api/cmd') { act(u.searchParams.get('type'), u.searchParams.get('value')); r.setHeader('content-type', 'application/json'); r.end('{"ok":1}'); return; }
  if (u.pathname === '/api/fault') { act(u.searchParams.get('type'), u.searchParams.get('arg')); r.setHeader('content-type', 'application/json'); r.end('{"ok":1}'); return; }
  if (u.pathname === '/api/suite') { if (q.method === 'POST') runSuite(+(u.searchParams.get('runs') || 5)); r.setHeader('content-type', 'application/json'); r.end(JSON.stringify(suite)); return; }
  if (u.pathname === '/api/report') { r.setHeader('content-type', 'application/json'); r.end(JSON.stringify({ results: journal })); return; }
  if (u.pathname === '/api/report.csv') { r.setHeader('content-type', 'text/csv'); r.end('t_ms,fault,drug,mode,gap_s,over_ml,trip_ms,resume_ms,pass\n' + journal.map((x) => x.join(',')).join('\n')); return; }
  let f = path.join(root, u.pathname === '/' ? 'index.html' : u.pathname);
  if (!fs.existsSync(f) || fs.statSync(f).isDirectory()) f = path.join(root, 'index.html');
  r.setHeader('content-type', mime[path.extname(f)] || 'application/octet-stream'); fs.createReadStream(f).pipe(r);
}).listen(Number(process.env.PORT) || 8090, () => console.log(`mock target on http://localhost:${Number(process.env.PORT) || 8090}`));
