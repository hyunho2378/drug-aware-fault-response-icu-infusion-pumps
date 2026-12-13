import { useEffect, useRef, useState } from 'react';
import { Activity, AlertTriangle, Check, Monitor, Cpu, Cable, ListTree, FlaskConical, Moon, PanelLeft, Play, ServerCrash, Skull, Snowflake, Square, Sun, ZoomIn, ZoomOut, ScrollText, RotateCcw, Maximize, Keyboard, ShieldOff, ShieldAlert } from 'lucide-react';
import { api, connect, useStore } from './lib/store.js';
import { diagnose } from './lib/model.js';
import { fixed } from './lib/format.js';
import Diagram from './components/Diagram.jsx';
import Dock from './components/Dock.jsx';
import Inspector from './components/Inspector.jsx';
import ProcessesPanel from './components/ProcessesPanel.jsx';
import { FAULTS, fire } from './components/FaultsPanel.jsx';
import SuitePanel from './components/SuitePanel.jsx';
import BudgetBar from './components/BudgetBar.jsx';
import LogPanel from './components/LogPanel.jsx';
import StatusList from './components/StatusList.jsx';

const TOOL_ICON = { kill_ctl: Skull, hang_ctl: Snowflake, cpu_hog: Cpu, kill_gateway: ServerCrash, occlude: Cable, bounce: Keyboard, kill_safety: ShieldOff, rogue_latch: ShieldAlert, clear: RotateCcw };

export default function App() {
  const s = useStore();
  const [theme, setTheme] = useState('dark');
  const [activity, setActivity] = useState('monitor');
  const [selected, setSelected] = useState(null);
  const [ui, setUi] = useState(() => ({ sideCollapsed: typeof window !== 'undefined' && window.innerWidth < 1200 && window.innerWidth > 900, dockCollapsed: false }));
  const [zoom, setZoom] = useState(1);
    const canvasRef = useRef(null);

  useEffect(() => { connect(); }, []);
  useEffect(() => { document.documentElement.dataset.theme = theme; }, [theme]);
  useEffect(() => {
    const onKey = (e) => {
      if (e.target.matches('input, textarea, select')) return;
      if (e.key === 'Escape') setSelected(null);
      if (e.key === '1') setActivity('monitor');
      if (e.key === '2') setActivity('tests');
      if (e.key === '3') setActivity('log');
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);

  const d = s.last;
  const diagnostics = diagnose(s);
  const errors = diagnostics.filter((x) => x.severity === 'error').length;
  const warnings = diagnostics.filter((x) => x.severity === 'warning').length;
  const actionable = diagnostics.filter((x) => x.severity !== 'info');
  const running = d?.ctl?.running === 1;
  const latched = d?.plant?.latch === 1;
  const up = d ? Math.floor(d.up_ms / 1000) : 0;
  const upText = `${String(Math.floor(up / 60)).padStart(2, '0')}:${String(up % 60).padStart(2, '0')}`;
  const top = actionable.find((x) => x.severity === 'error') ?? actionable[0];
  const statusText = top ? (actionable.length > 1 ? `${top.code} +${actionable.length - 1}` : top.code) : 'Nominal';
  const showFindings = () => {
    setSelected(null);
    setUi((u) => ({ ...u, inspectorHidden: false }));
    requestAnimationFrame(() => {
      const el = document.getElementById('findings');
      if (el) { el.open = true; el.scrollIntoView({ block: 'nearest', behavior: 'smooth' }); el.querySelector('summary')?.focus({ preventScroll: true }); }
    });
  };

  const rail = [
    ['monitor', 'Monitor', Monitor, '1'],
    ['tests', 'Tests', FlaskConical, '2'],
    ['log', 'Log', ScrollText, '3'],
  ];

  return (
    <div className="app">
      <header className="topbar">
        <div className="brand" aria-label="Drug-Aware Fault Response">
          <span className="brand-mark"><Activity /></span>
          <strong>Drug-Aware Fault Response</strong>
        </div>
        <div className="doc">
          <span className="sep">/</span>
          <span className="doc-label">ICU infusion</span>
          {s.info && <span className="num faint">{s.info.os} {s.info.release} {s.info.machine}</span>}
        </div>
        <div className="topbar-actions">
          {running
            ? <button className="btn run-btn stop" onClick={() => api('/api/cmd?type=stop')}><Square />Stop pump</button>
            : <button className="btn primary run-btn" onClick={() => api('/api/cmd?type=start')}><Play />Start pump</button>}
        </div>
      </header>

      <div className={`workbench view-${activity} ${ui.sideCollapsed ? 'side-collapsed' : ''}`}>
        <nav className="rail" aria-label="Workspace">
          {rail.map(([id, name, Icon, key]) => (
            <button key={id} className="rail-btn" aria-pressed={activity === id && !ui.sideCollapsed} title={`${name} (${key})`} aria-label={name}
              onClick={() => { setActivity(id); setUi((u) => ({ ...u, sideCollapsed: false })); }}><Icon /><span className="rail-label">{name}</span></button>
          ))}
        </nav>

        <aside className="panel activity" aria-label="Side panel">
          {activity === 'monitor' && <ProcessesPanel s={s} selected={selected} onSelect={setSelected} />}
          {activity === 'tests' && <SuitePanel s={s} />}
          {activity === 'log' && <LogPanel s={s} />}
        </aside>

        <main className="stage">
          <div className="viewport">
            <Diagram ref={canvasRef} s={s} selected={selected} onSelect={setSelected} onZoom={setZoom} />
            <StatusList s={s} />
            <BudgetBar s={s} />
            <div className="hud view" role="toolbar" aria-label="View">
              <button className="btn" aria-label="Zoom out" onClick={() => canvasRef.current?.zoomBy(1 / 1.25)}><ZoomOut /></button>
              <span className="zoom">{Math.round(zoom * 100)}%</span>
              <button className="btn" aria-label="Zoom in" onClick={() => canvasRef.current?.zoomBy(1.25)}><ZoomIn /></button>
              <button className="btn" aria-label="Fit" onClick={() => canvasRef.current?.fit()}><Maximize /></button>
            </div>
            {activity === 'tests' && <div className="hud tools labeled" role="toolbar" aria-label="Fault injection">
              {FAULTS.map((f, i) => {
                const Icon = TOOL_ICON[f.id];
                return (
                  <span key={f.id} className="tool-wrap">
                    <button className="btn" title={f.note} aria-label={f.label} onClick={() => fire(f)}><Icon /><span>{f.short}</span></button>
                  </span>
                );
              })}
            </div>}
          </div>
          <Dock s={s} collapsed={ui.dockCollapsed} onToggle={() => setUi((u) => ({ ...u, dockCollapsed: !u.dockCollapsed }))} themeKey={theme} />
        </main>

        <Inspector s={s} selected={selected} diagnostics={diagnostics} />
      </div>
      <footer className="statusbar">
        <div className="statusbar-group">
          <button className="status-btn" aria-label={`Findings: ${statusText}`} onClick={showFindings}>
            <span className={`chip ${errors ? 'error' : warnings ? 'warning' : 'ready'}`}>
              {errors || warnings ? <AlertTriangle /> : <Check />}{statusText}
            </span>
          </button>
          <span className="num faint">Up {upText}</span>
        </div>
        <div className="statusbar-group">
          <button className="btn ghost icon sm" aria-label={theme === 'dark' ? 'Light theme' : 'Dark theme'} title={theme === 'dark' ? 'Light theme' : 'Dark theme'} onClick={() => setTheme(theme === 'dark' ? 'light' : 'dark')}>{theme === 'dark' ? <Sun /> : <Moon />}</button>
          <button className="btn ghost icon sm" aria-label="Side panel" aria-pressed={!ui.sideCollapsed} title="Show or hide the side panel" onClick={() => setUi((u) => ({ ...u, sideCollapsed: !u.sideCollapsed }))}><PanelLeft /></button>
        </div>
      </footer>
    </div>
  );
}
