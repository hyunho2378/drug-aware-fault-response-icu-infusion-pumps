import { useSyncExternalStore } from 'react';

// Telemetry arrives as server-sent events at 20 Hz. Samples are kept in a
// plain array that the scope canvas reads directly every frame; React state
// only refreshes at 10 Hz for the numbers.
const MAX_SAMPLES = 1200;
export const S = { samples: [], events: [], last: null, conn: 'connecting', info: null, rx: 0, evSeq: 0 };

let version = 0;
let dirty = false;
const listeners = new Set();
let es;

function flush() {
  if (!dirty) return;
  dirty = false;
  version += 1;
  listeners.forEach((l) => l());
}

function onData(raw) {
  let d;
  try { d = JSON.parse(raw); } catch { return; }
  S.rx = performance.now();
  S.conn = 'live';
  for (const row of d.samples) S.samples.push(row);
  if (S.samples.length > MAX_SAMPLES) S.samples.splice(0, S.samples.length - MAX_SAMPLES);
  for (const e of d.events) {
    const key = `${e[0]}:${e[1]}:${e[2]}:${e[3]}:${e[4]}`;
    if (S.events.some((x) => x.key === key)) continue;
    S.events.push({ key, id: ++S.evSeq, t: e[0], code: e[1], src: e[2], a: e[3], b: e[4] });
  }
  if (S.events.length > 200) S.events.splice(0, S.events.length - 200);
  S.last = d;
  dirty = true;
}

export function connect() {
  if (es) return;
  fetch('/api/info').then((r) => r.json()).then((i) => { S.info = i; dirty = true; }).catch(() => {});
  const open = () => {
    es = new EventSource('/api/stream');
    es.onmessage = (m) => onData(m.data);
    es.onerror = () => { S.conn = 'down'; dirty = true; };
  };
  open();
  setInterval(flush, 100);
  setInterval(() => {
    // the stream stalls without an error when the server process is frozen or killed mid-frame
    if (S.conn === 'live' && performance.now() - S.rx > 1500) { S.conn = 'down'; dirty = true; }
    if (S.conn === 'down' && es && es.readyState === 2) { es = undefined; open(); }
  }, 500);
}

export function useStore() {
  useSyncExternalStore(
    (cb) => { listeners.add(cb); return () => listeners.delete(cb); },
    () => version,
  );
  return S;
}

export async function api(path) {
  try {
    const r = await fetch(path, { method: 'POST' });
    return await r.json();
  } catch {
    return { ok: 0 };
  }
}
