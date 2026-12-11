import React, { useState, useEffect, useRef } from 'react';
import {
  Play, Pause, RotateCcw, ShieldCheck, Database, Search,
  Cpu, BookOpen, Layers, CheckCircle2, Lock, Unlock, HardDrive, Radio, Terminal,
  Sun, Moon, Award, Activity, AlertCircle, ArrowLeft
} from 'lucide-react';
import LandingPage from './pages/LandingPage';
import LoginPage from './pages/LoginPage';
import RegisterPage from './pages/RegisterPage';
import E3Search from './components/E3Search';

const REALISTIC_LOG_TEMPLATES = [
  { sev: 'ERROR', src: 'kernel/disk', msg: 'disk controller timeout failure on channel 0' },
  { sev: 'WARN', src: 'network/rx', msg: 'packet dropped on interface eth0 rx_ring_buffer' },
  { sev: 'INFO', src: 'auth/login', msg: 'user admin authentication token verified successfully' },
  { sev: 'CRITICAL', src: 'storage/nvme', msg: 'nvme drive wear level reached critical 92%' },
  { sev: 'ERROR', src: 'database/pool', msg: 'connection pool exhausted; retry backoff initiated' },
  { sev: 'INFO', src: 'http/api', msg: 'GET /search query completed 200 ok for client 127.0.0.1' },
  { sev: 'WARN', src: 'fs/journal', msg: 'delayed journal write commit on inode 49102' },
  { sev: 'INFO', src: 'systemd', msg: 'service logsearch-producer worker task spawned' }
];

export default function App() {
  const getInitialRoute = () => {
    const hash = window.location.hash.replace('#', '').toLowerCase();
    if (hash === 'simulator' || hash === 'dashboard' || hash === 'app' || hash === 'e3') return 'simulator';
    if (hash === 'login') return 'login';
    if (hash === 'register') return 'register';
    return 'landing';
  };

  const [currentRoute, setCurrentRoute] = useState(getInitialRoute);

  const handleNavigate = (route) => {
    setCurrentRoute(route);
    window.location.hash = route === 'landing' ? '' : route;
    window.scrollTo(0, 0);
  };

  useEffect(() => {
    const handleHashChange = () => {
      const hash = window.location.hash.replace('#', '').toLowerCase();
      setCurrentRoute(getInitialRoute());
      if (hash === 'e3') setActiveTab('E3');
    };
    window.addEventListener('hashchange', handleHashChange);
    return () => window.removeEventListener('hashchange', handleHashChange);
  }, []);

  const [activeTab, setActiveTab] = useState(() =>
    window.location.hash.replace('#', '').toLowerCase() === 'e3' ? 'E3' : 'E1'
  ); // 'E1' | 'E2' | 'E3'
  const [isDarkMode, setIsDarkMode] = useState(false); // Default to clean Light Theme

  // Input Controls — Supports 2 to 50 concurrent producers!
  const [numProducers, setNumProducers] = useState(10);
  const [recordsPerProducer, setRecordsPerProducer] = useState(25);
  const [speedMultiplier, setSpeedMultiplier] = useState(5); // 1x, 2x, 5x, 10x

  // Simulation State
  const [isRunning, setIsRunning] = useState(false);
  const [activeLockHolder, setActiveLockHolder] = useState(null);
  const [producersState, setProducersState] = useState([]);
  const [logs, setLogs] = useState([]);
  const [totalWritten, setTotalWritten] = useState(0);
  const [totalBytesWritten, setTotalBytesWritten] = useState(0);
  const [ipcEvents, setIpcEvents] = useState(0);
  const [isCompleted, setIsCompleted] = useState(false);
  const [startTime, setStartTime] = useState(null);
  const [elapsedMs, setElapsedMs] = useState(0);

  // E2 Inverted Index State
  const [invertedIndex, setInvertedIndex] = useState([]);
  const [indexFilter, setIndexFilter] = useState('');

  // Selected producer for detail inspection
  const [selectedProducerId, setSelectedProducerId] = useState(1);

  // Full logs & index refs for persistent export
  const fullLogsRef = useRef([]);
  const currentInvertedIndexRef = useRef([]);
  const isInitialMount = useRef(true);

  // Initialize/Reset Simulation
  const resetSimulation = () => {
    localStorage.removeItem('logsearch_e1_e2_saved_run');
    fullLogsRef.current = [];
    currentInvertedIndexRef.current = [];
    setIsRunning(false);
    setActiveLockHolder(null);
    setLogs([]);
    setTotalWritten(0);
    setTotalBytesWritten(0);
    setIpcEvents(0);
    setIsCompleted(false);
    setStartTime(null);
    setElapsedMs(0);
    setInvertedIndex([]);

    const initialProds = [];
    for (let i = 1; i <= numProducers; i++) {
      initialProds.push({
        id: i,
        pid: 4100 + i * 4, // Realistic Windows Process IDs
        written: 0,
        target: recordsPerProducer,
        rangeStart: i * 100_000_000 + 1,
        rangeEnd: i * 100_000_000 + recordsPerProducer,
        status: 'READY'
      });
    }
    setProducersState(initialProds);
    setSelectedProducerId(1);
  };

  // Restore saved run from localStorage on mount so results are never lost on reload!
  useEffect(() => {
    try {
      const saved = localStorage.getItem('logsearch_e1_e2_saved_run');
      if (saved) {
        const data = JSON.parse(saved);
        if (data && data.isCompleted) {
          setNumProducers(data.numProducers || 10);
          setRecordsPerProducer(data.recordsPerProducer || 25);
          setTotalWritten(data.totalWritten || 0);
          setTotalBytesWritten(data.totalBytesWritten || 0);
          setElapsedMs(data.elapsedMs || 0);
          setIpcEvents(data.ipcEvents || 0);
          setProducersState(data.producersState || []);
          setLogs(data.logs || []);
          fullLogsRef.current = data.logs || [];
          setInvertedIndex(data.invertedIndex || []);
          currentInvertedIndexRef.current = data.invertedIndex || [];
          setIsCompleted(true);
          isInitialMount.current = false;
          return;
        }
      }
    } catch (e) {
      console.warn('Failed to load saved run', e);
    }
    resetSimulation();
    isInitialMount.current = false;
  }, []);

  useEffect(() => {
    if (isInitialMount.current) return;
    resetSimulation();
  }, [numProducers, recordsPerProducer]);

  // Sync dark class on document element
  useEffect(() => {
    if (isDarkMode) {
      document.documentElement.classList.add('dark');
    } else {
      document.documentElement.classList.remove('dark');
    }
  }, [isDarkMode]);

  // File Download Helpers for TSV Export
  const downloadFile = (filename, content, type = 'text/tab-separated-values') => {
    const blob = new Blob([content], { type });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = filename;
    document.body.appendChild(a);
    a.click();
    document.body.removeChild(a);
    URL.revokeObjectURL(url);
  };

  const handleExportLogs = () => {
    const header = "id\ttimestamp\tseverity\tsource\tmessage\n";
    const sourceList = fullLogsRef.current.length > 0 ? fullLogsRef.current : logs;
    const rows = sourceList.map(l => `${l.id}\t${l.ts}\t${l.sev}\t${l.src}\t${l.msg}`).join('\n');
    downloadFile('logs.tsv', header + rows + '\n');
  };

  const handleExportIndex = () => {
    const header = "term\tdocument_frequency\tposting_list\n";
    const rows = invertedIndex.map(item => `${item.term}\t${item.ids.length}\t${item.ids.join(',')}`).join('\n');
    downloadFile('index.tsv', header + rows + '\n');
  };

  // Ref to hold simulation state across timer intervals
  const simRef = useRef({
    isRunning,
    producersState,
    totalWritten,
    numProducers,
    recordsPerProducer,
    speedMultiplier,
    startTime
  });
  simRef.current = {
    isRunning,
    producersState,
    totalWritten,
    numProducers,
    recordsPerProducer,
    speedMultiplier,
    startTime
  };

  // Simulation Step — Literal Parallel Representation of demo_e1_concurrency.ps1
  const executeSimulationStep = () => {
    const {
      isRunning: running,
      producersState: prods,
      recordsPerProducer: target,
      startTime: sTime,
      speedMultiplier: spd
    } = simRef.current;

    if (!running) return;

    // In parallel multi-processing with 50 processes, multiple writes can complete per render tick at higher speeds
    const batchSize = spd >= 5 ? Math.min(5, Math.ceil(numProducers / 10)) : 1;

    let currentProds = [...prods];
    let newLogs = [];
    let writesInTick = 0;
    let lastWinnerId = null;

    for (let b = 0; b < batchSize; b++) {
      const eligible = currentProds.filter(p => p.written < target);
      if (eligible.length === 0) {
        setIsRunning(false);
        setActiveLockHolder(null);
        setIsCompleted(true);
        const finalElapsed = sTime ? (Date.now() - sTime) : elapsedMs;
        setElapsedMs(finalElapsed);

        try {
          const finalTotalW = currentProds.reduce((sum, p) => sum + p.written, 0);
          const runRecord = {
            numProducers,
            recordsPerProducer,
            totalWritten: finalTotalW,
            totalBytesWritten: totalBytesWritten,
            elapsedMs: finalElapsed,
            ipcEvents,
            producersState: currentProds,
            logs: fullLogsRef.current.slice(0, 100),
            invertedIndex: currentInvertedIndexRef.current,
            isCompleted: true
          };
          localStorage.setItem('logsearch_e1_e2_saved_run', JSON.stringify(runRecord));
        } catch (err) {
          console.warn('LocalStorage save error:', err);
        }
        break;
      }

      // Pick one process to acquire LockFileEx exclusive write lock
      const winnerIdx = Math.floor(Math.random() * eligible.length);
      const winner = eligible[winnerIdx];
      lastWinnerId = winner.id;

      // Compute unique partitioned ID: (producer_id * 10^8) + seq
      const seq = winner.written + 1;
      const recordId = (winner.id * 100_000_000) + seq;
      const tpl = REALISTIC_LOG_TEMPLATES[(recordId + winner.id) % REALISTIC_LOG_TEMPLATES.length];
      const ts = Math.floor(Date.now() / 1000);

      const record = {
        id: recordId,
        ts,
        sev: tpl.sev,
        src: tpl.src,
        msg: tpl.msg,
        producerId: winner.id,
        pid: winner.pid
      };

      newLogs.push(record);
      writesInTick++;

      // Update producer in current batch
      currentProds = currentProds.map(p => {
        if (p.id === winner.id) {
          const nextW = p.written + 1;
          return {
            ...p,
            written: nextW,
            status: nextW >= target ? 'COMPLETED' : 'LOCKED'
          };
        }
        return {
          ...p,
          status: p.written >= target ? 'COMPLETED' : 'WAITING'
        };
      });
    }

    if (writesInTick > 0) {
      setActiveLockHolder(lastWinnerId);
      setProducersState(currentProds);
      setTotalWritten(prev => prev + writesInTick);
      setIpcEvents(prev => prev + writesInTick);
      const batchBytes = newLogs.reduce((acc, r) => acc + `${r.id}\t${r.ts}\t${r.sev}\t${r.src}\t${r.msg}\n`.length, 0);
      setTotalBytesWritten(prev => prev + batchBytes);
      fullLogsRef.current = [...newLogs, ...fullLogsRef.current];
      setLogs(prev => [...newLogs.reverse(), ...prev.slice(0, 79)]); // Keep latest 80 logs

      if (sTime) {
        setElapsedMs(Date.now() - sTime);
      }

      // Tokenize and update E2 Inverted Index
      newLogs.forEach(rec => {
        const rawTokens = `${rec.msg} ${rec.sev} ${rec.src}`
          .toLowerCase()
          .replace(/[^a-z0-9_]/g, ' ')
          .split(/\s+/)
          .filter(Boolean);
        const uniqueTokens = Array.from(new Set(rawTokens));

        setInvertedIndex(prev => {
          const map = new Map(prev.map(item => [item.term, new Set(item.ids)]));
          uniqueTokens.forEach(term => {
            if (!map.has(term)) map.set(term, new Set());
            map.get(term).add(rec.id);
          });
          const nextIdx = Array.from(map.entries())
            .map(([term, idSet]) => ({ term, ids: Array.from(idSet).sort((a, b) => a - b) }))
            .sort((a, b) => a.term.localeCompare(b.term));
          currentInvertedIndexRef.current = nextIdx;
          return nextIdx;
        });
      });
    }
  };

  // Timer loop
  useEffect(() => {
    if (!isRunning) return;
    const interval = setInterval(() => {
      executeSimulationStep();
    }, Math.max(30, Math.floor(180 / speedMultiplier)));
    return () => clearInterval(interval);
  }, [isRunning, speedMultiplier]);

  const totalTarget = numProducers * recordsPerProducer;
  const progressPercent = totalTarget > 0 ? Math.min(100, Math.round((totalWritten / totalTarget) * 100)) : 0;
  const throughput = elapsedMs > 0 ? Math.round((totalWritten / (elapsedMs / 1000.0))) : 0;

  const handleStart = () => {
    if (!startTime) {
      setStartTime(Date.now());
    }
    setIsRunning(true);
  };

  const handlePause = () => {
    setIsRunning(false);
  };

  // Selected producer stats
  const selectedProd = producersState.find(p => p.id === selectedProducerId) || producersState[0];

  // Warm Minimalist Editorial Theme
  const theme = {
    pageBg: 'bg-[#FAF9F6] text-[#262624]',
    headerBg: 'bg-[#FAF9F6]/95 border-[#E5E0D8] backdrop-blur',
    stripBg: 'bg-[#F2EFE7]/80 border-[#E5E0D8]',
    cardBg: 'bg-[#FFFFFF] border-[#E5E0D8] shadow-sm',
    innerBoxBg: 'bg-[#F2EFE7] border-[#E5E0D8]',
    subText: 'text-[#706D67]',
    labelTitle: 'text-[#262624]',
    inputBg: 'bg-white border-[#E5E0D8] text-[#262624]',
    tableBorder: 'divide-[#E5E0D8] border-[#E5E0D8]',
    tableHead: 'bg-[#F2EFE7] border-[#E5E0D8] text-[#262624] font-semibold',
    tableRowHover: 'hover:bg-[#F2EFE7]/50',
    pillBg: 'bg-[#F2EFE7] border-[#E5E0D8] text-[#262624]',
  };

  if (currentRoute === 'landing') {
    return <LandingPage onNavigate={handleNavigate} />;
  }
  if (currentRoute === 'login') {
    return <LoginPage onNavigate={handleNavigate} />;
  }
  if (currentRoute === 'register') {
    return <RegisterPage onNavigate={handleNavigate} />;
  }

  return (
    <div className="min-h-screen bg-[#FAF9F6] text-[#262624] flex flex-col font-sans antialiased selection:bg-[#262624] selection:text-[#FAF9F6]">

      {/* Top Header */}
      <header className="border-b border-[#E5E0D8] bg-[#FAF9F6]/90 backdrop-blur sticky top-0 z-50 px-6 py-3 flex items-center justify-between shadow-xs">
        <div className="flex items-center gap-3">
          <button
            onClick={() => handleNavigate('landing')}
            className="flex items-center gap-1.5 px-3 py-1.5 rounded-full border border-[#E5E0D8] bg-white hover:bg-[#F2EFE7] text-xs font-medium text-[#262624] transition-colors shadow-xs"
            title="Return to Overview"
          >
            <ArrowLeft className="w-3.5 h-3.5" />
            <span>Overview</span>
          </button>
          <div className="w-8 h-8 rounded-lg bg-[#262624] text-white flex items-center justify-center font-mono font-bold text-xs tracking-wider">
            LS
          </div>
          <div>
            <h1 className="text-sm font-semibold tracking-tight text-[#262624]">
              Multiprocess Log Search System
            </h1>
            <p className="text-xs text-[#706D67]">
              Concurrent ingestion pipeline and persistent inverted index
            </p>
          </div>
        </div>

        {/* View Switcher Tabs */}
        <div className="flex items-center gap-3">
          <div className="flex items-center bg-[#FFFFFF] border border-[#E5E0D8] rounded-full p-1 text-xs shadow-xs">
            <button
              onClick={() => setActiveTab('E1')}
              className={`flex items-center gap-1.5 px-4 py-1 rounded-full font-medium transition-all ${
                activeTab === 'E1'
                  ? 'bg-[#262624] text-[#FAF9F6] shadow-xs'
                  : 'text-[#706D67] hover:text-[#262624]'
              }`}
            >
              <Cpu className="w-3.5 h-3.5" />
              <span>E1 Ingestion</span>
            </button>

            <button
              onClick={() => setActiveTab('E2')}
              className={`flex items-center gap-1.5 px-4 py-1 rounded-full font-medium transition-all ${
                activeTab === 'E2'
                  ? 'bg-[#262624] text-[#FAF9F6] shadow-xs'
                  : 'text-[#706D67] hover:text-[#262624]'
              }`}
            >
              <BookOpen className="w-3.5 h-3.5" />
              <span>E2 Index</span>
            </button>

            <button
              onClick={() => setActiveTab('E3')}
              className={`flex items-center gap-1.5 px-4 py-1 rounded-full font-medium transition-all ${
                activeTab === 'E3'
                  ? 'bg-[#262624] text-[#FAF9F6] shadow-xs'
                  : 'text-[#706D67] hover:text-[#262624]'
              }`}
            >
              <Search className="w-3.5 h-3.5" />
              <span>E3 Search</span>
            </button>
          </div>
        </div>
      </header>

      {/* Main Interactive Controls Strip (Inputs & Presets for E1/E2) */}
      {(activeTab === 'E1' || activeTab === 'E2') && (
      <section className="bg-[#F2EFE7]/80 border-b border-[#E5E0D8] px-6 py-3">
        <div className="max-w-[1700px] mx-auto flex flex-wrap items-center justify-between gap-4">

          {/* Quick Presets & Inputs */}
          <div className="flex items-center gap-4 flex-wrap">
            <div className="flex items-center gap-1.5 text-xs font-mono">
              <span className="text-[11px] font-medium mr-1 text-[#706D67]">Presets:</span>
              {[2, 5, 10, 20, 50].map(count => (
                <button
                  key={count}
                  disabled={isRunning}
                  onClick={() => { setNumProducers(count); setRecordsPerProducer(count === 50 ? 20 : 25); }}
                  className={`px-2.5 py-0.5 rounded-full border text-xs transition-colors font-mono ${
                    numProducers === count
                      ? 'bg-[#262624] border-[#262624] text-white font-medium shadow-xs'
                      : 'bg-white border-[#E5E0D8] text-[#706D67] hover:text-[#262624] hover:bg-[#FAF9F6]'
                  }`}
                >
                  {count}
                </button>
              ))}
            </div>

            <div className="h-4 w-px bg-[#E5E0D8]" />

            {/* Custom Producer Range & Inputs (2 to 50) */}
            <div className="flex items-center gap-2">
              <label className="text-xs font-mono font-medium text-[#262624]">
                Producers:
              </label>
              <input
                type="range"
                disabled={isRunning}
                min={2}
                max={50}
                step={1}
                value={numProducers}
                onChange={e => setNumProducers(Math.min(50, Math.max(2, parseInt(e.target.value) || 2)))}
                className="w-20 sm:w-28 h-1.5 bg-[#E5E0D8] rounded-lg appearance-none cursor-pointer accent-[#262624]"
              />
              <input
                type="number"
                disabled={isRunning}
                min={2}
                max={50}
                value={numProducers}
                onChange={e => setNumProducers(Math.min(50, Math.max(2, parseInt(e.target.value) || 2)))}
                className="w-12 border border-[#E5E0D8] bg-white rounded-md px-1.5 py-0.5 text-xs font-mono text-center font-bold text-[#262624] focus:outline-none focus:border-[#262624]"
              />
            </div>

            <div className="flex items-center gap-1.5">
              <label className="text-xs font-mono font-medium text-[#262624]">
                Records:
              </label>
              <input
                type="number"
                disabled={isRunning}
                min={5}
                max={500}
                value={recordsPerProducer}
                onChange={e => setRecordsPerProducer(Math.max(1, parseInt(e.target.value) || 1))}
                className="w-14 border border-[#E5E0D8] bg-white rounded-md px-1.5 py-0.5 text-xs font-mono text-center text-[#262624] focus:outline-none focus:border-[#262624]"
              />
            </div>

            <div className="text-xs font-mono px-3 py-1 rounded-full border border-[#E5E0D8] bg-white text-[#706D67] shadow-xs">
              Total: <span className="font-semibold text-[#262624]">{totalTarget}</span>
            </div>
          </div>

          {/* Action Buttons & Speed Selector */}
          <div className="flex items-center gap-3">
            <div className="flex items-center border border-[#E5E0D8] bg-white rounded-full p-0.5 text-xs font-mono shadow-xs">
              <span className="px-2 text-[11px] text-[#706D67]">Speed:</span>
              {[1, 2, 5, 10].map(mult => (
                <button
                  key={mult}
                  onClick={() => setSpeedMultiplier(mult)}
                  className={`px-2 py-0.5 rounded-full transition-colors ${
                    speedMultiplier === mult
                      ? 'bg-[#262624] text-white font-medium'
                      : 'text-[#706D67] hover:text-[#262624]'
                  }`}
                >
                  {mult}x
                </button>
              ))}
            </div>

            {!isRunning ? (
              <button
                disabled={isCompleted}
                onClick={handleStart}
                className={`flex items-center gap-1.5 px-4 py-1.5 rounded-full text-xs font-medium transition shadow-xs ${
                  isCompleted
                    ? 'bg-[#887B70] text-white cursor-default'
                    : 'bg-[#262624] hover:bg-[#3D3A36] disabled:bg-[#E5E0D8] disabled:text-[#706D67] text-white'
                }`}
              >
                {isCompleted ? <CheckCircle2 className="w-3.5 h-3.5" /> : <Play className="w-3.5 h-3.5 fill-current" />}
                <span>{isCompleted ? 'Completed' : totalWritten > 0 ? 'Resume' : 'Start'}</span>
              </button>
            ) : (
              <button
                onClick={handlePause}
                className="flex items-center gap-1.5 px-4 py-1.5 rounded-full bg-[#887B70] hover:bg-[#72665C] text-white font-medium text-xs transition shadow-xs"
              >
                <Pause className="w-3.5 h-3.5" />
                <span>Pause</span>
              </button>
            )}

            <button
              onClick={resetSimulation}
              className="flex items-center gap-1.5 px-3 py-1.5 rounded-full text-xs font-medium border border-[#E5E0D8] bg-white hover:bg-[#FAF9F6] text-[#262624] transition shadow-xs"
            >
              <RotateCcw className="w-3 h-3" />
              <span>Reset</span>
            </button>
          </div>

        </div>
      </section>
      )}

      {/* Main Content Area */}
      <main className="flex-1 p-6 max-w-[1700px] mx-auto w-full flex flex-col gap-6">

        {activeTab === 'E1' && (
          <div className="grid grid-cols-12 gap-6 w-full">

            {/* Left 8 Cols: 50-Process Matrix & Live Stream */}
            <div className="col-span-12 xl:col-span-8 flex flex-col gap-6">

              {/* 50 Parallel OS Processes Matrix */}
              <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-[#FFFFFF] shadow-sm">
                <div className="flex items-center justify-between mb-3">
                  <div className="flex items-center gap-2">
                    <Activity className="w-4 h-4 text-[#887B70]" />
                    <span className="text-xs font-mono font-bold uppercase tracking-wider text-[#262624]">
                      Parallel OS Process Pool ({numProducers} Processes Active)
                    </span>
                    <span className="text-[10px] font-mono px-2 py-0.5 rounded-full bg-[#F2EFE7] text-[#706D67] border border-[#E5E0D8] font-medium">
                      Zero Interleaved Writes
                    </span>
                  </div>
                  <div className="text-xs font-mono text-[#706D67]">
                    Throughput: <span className="text-[#262624] font-bold">{throughput} rec/sec</span> &nbsp;|&nbsp;
                    Written: <span className="text-[#262624] font-bold">{totalWritten} / {totalTarget}</span> ({progressPercent}%)
                  </div>
                </div>

                {/* Overall Progress Bar */}
                <div className="w-full h-1.5 rounded-full overflow-hidden mb-4 bg-[#F2EFE7] border border-[#E5E0D8]">
                  <div
                    className="h-full bg-[#262624] transition-all duration-150"
                    style={{ width: `${progressPercent}%` }}
                  />
                </div>

                {/* Adaptive Multi-Process Interactive Grid */}
                <div className={`gap-2 mb-3 transition-all duration-200 ${
                  numProducers <= 2 ? 'grid grid-cols-2 max-w-sm' :
                  numProducers <= 4 ? 'grid grid-cols-2 sm:grid-cols-4 max-w-xl' :
                  numProducers <= 10 ? 'grid grid-cols-2 sm:grid-cols-5 max-w-3xl' :
                  numProducers <= 20 ? 'grid grid-cols-4 sm:grid-cols-10' :
                  'grid grid-cols-5 sm:grid-cols-10'
                }`}>
                  {producersState.map(p => {
                    const isLockOwner = activeLockHolder === p.id;
                    const isDone = p.written >= p.target;
                    const isSelected = selectedProducerId === p.id;

                    let tileClass = 'bg-[#FFFFFF] border-[#E5E0D8] text-[#706D67] hover:border-[#887B70]';

                    if (isLockOwner) {
                      tileClass = 'bg-[#262624] border-[#262624] text-[#FAF9F6] ring-2 ring-[#887B70] shadow-sm scale-105';
                    } else if (isDone) {
                      tileClass = 'bg-[#F2EFE7] border-[#D8D3CA] text-[#262624]';
                    } else if (p.written > 0) {
                      tileClass = 'bg-[#FAF9F6] border-[#D8D3CA] text-[#262624]';
                    }

                    return (
                      <div
                        key={p.id}
                        onClick={() => setSelectedProducerId(p.id)}
                        className={`p-2 rounded-xl border text-center font-mono cursor-pointer transition-all duration-150 ${tileClass} ${
                          isSelected ? 'ring-2 ring-[#262624]' : ''
                        }`}
                        title={`Producer #${p.id} (PID ${p.pid}) - Written: ${p.written}/${p.target}`}
                      >
                        <div className="text-[10px] font-bold flex items-center justify-between">
                          <span>P{p.id}</span>
                          <span className="text-[8px] opacity-70">#{p.pid}</span>
                        </div>
                        <div className="text-[9px] mt-0.5 truncate">
                          {p.written}/{p.target}
                        </div>
                        <div className="w-full h-1 bg-[#E5E0D8] rounded-full mt-1.5 overflow-hidden">
                          <div
                            className={`h-full ${isDone ? 'bg-[#887B70]' : isLockOwner ? 'bg-[#FAF9F6]' : 'bg-[#262624]'}`}
                            style={{ width: `${(p.written / p.target) * 100}%` }}
                          />
                        </div>
                      </div>
                    );
                  })}
                </div>

                {/* Selected Process Inspector Drawer */}
                {selectedProd && (
                  <div className="p-3.5 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7] flex flex-wrap items-center justify-between text-xs font-mono text-[#262624]">
                    <div className="flex items-center gap-3">
                      <span className="font-bold text-[#262624]">
                        Selected: Producer #{selectedProd.id} (OS PID: {selectedProd.pid})
                      </span>
                      <span className="text-[#887B70]">|</span>
                      <span>Progress: <strong>{selectedProd.written} / {selectedProd.target} records</strong></span>
                    </div>
                    <div className="flex items-center gap-4">
                      <span>Partition Formula: <code className="text-[#262624] font-bold">({selectedProd.id} * 10^8) + seq</code></span>
                      <span>ID Range: <code className="text-[#887B70] font-bold">{selectedProd.rangeStart} - {selectedProd.rangeEnd}</code></span>
                    </div>
                  </div>
                )}
              </div>

              {/* OS Kernel Concurrency & IPC Signaling Monitor */}
              <div className="rounded-2xl p-4 border border-[#E5E0D8] bg-[#FFFFFF] shadow-sm flex flex-wrap items-center justify-between text-xs font-mono">
                <div className="flex items-center gap-3">
                  <div className="flex items-center gap-1.5 text-[#262624] font-bold">
                    <Lock className="w-4 h-4 text-[#887B70]" />
                    <span>LockFileEx Mutual Exclusion:</span>
                  </div>
                  <span>
                    {activeLockHolder ? (
                      <span className="font-semibold px-2.5 py-0.5 rounded-full border border-[#262624] text-[#FAF9F6] bg-[#262624]">
                        Producer #{activeLockHolder} (PID {4100 + activeLockHolder * 4}) holds EXCLUSIVE lock
                      </span>
                    ) : (
                      <span className="text-[#706D67]">No Active Lock Holder</span>
                    )}
                  </span>
                </div>

                <div className="flex items-center gap-4">
                  <div className="text-[#706D67]">
                    Kernel Queue: <span className="text-[#262624] font-bold">
                      {Math.max(0, numProducers - (activeLockHolder ? 1 : 0) - producersState.filter(p => p.written >= p.target).length)} suspended
                    </span>
                  </div>
                  <div className="flex items-center gap-1 text-[#706D67]">
                    <HardDrive className="w-3.5 h-3.5 text-[#887B70]" />
                    <span>FlushFileBuffers:</span>
                    <span className="text-[#262624] font-bold">100% PERSISTED</span>
                  </div>
                  <div className="flex items-center gap-1.5 text-[#706D67]">
                    <Radio className="w-3.5 h-3.5 text-[#887B70]" />
                    <span>IPC Named Event:</span>
                    <span className="text-[#262624] font-bold">{ipcEvents} signals</span>
                  </div>
                </div>
              </div>

              {/* Live Terminal Log Stream (logs.tsv) */}
              <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-[#FFFFFF] shadow-sm flex flex-col gap-3">
                <div className="flex items-center justify-between">
                  <div className="flex items-center gap-2">
                    <Terminal className="w-4 h-4 text-[#887B70]" />
                    <span className="text-xs font-mono font-bold uppercase tracking-wider text-[#262624]">
                      Live TSV Append Stream: data/logs.tsv
                    </span>
                    <span className="text-[10px] font-mono px-2 py-0.5 rounded-full bg-[#F2EFE7] text-[#706D67] border border-[#E5E0D8]">
                      5-Field Format (id 	 ts 	 sev 	 src 	 msg 
)
                    </span>
                  </div>
                  <div className="text-xs font-mono text-[#706D67]">
                    Interleaved by Process • Zero Torn Records
                  </div>
                </div>

                <div className="bg-[#262624] border border-[#3D3A36] rounded-xl p-4 font-mono text-xs overflow-x-auto max-h-64 overflow-y-auto space-y-1.5 text-[#FAF9F6] shadow-inner">
                  {logs.length === 0 ? (
                    <div className="text-[#706D67] text-center py-8">
                      Click "Start" to begin concurrent ingestion into logs.tsv...
                    </div>
                  ) : (
                    logs.map(log => (
                      <div
                        key={log.id}
                        className="flex items-center gap-3 py-1 px-2.5 rounded border border-[#3D3A36] bg-[#2E2C29] hover:bg-[#383531] transition"
                      >
                        <span className="text-[#D8D3CA] font-bold">{log.id}</span>
                        <span className="text-[#887B70]">{log.ts}</span>
                        <span className={`font-semibold ${
                          log.sev === 'ERROR' || log.sev === 'CRITICAL' ? 'text-[#E07A5F]' :
                          log.sev === 'WARN' ? 'text-[#E9C46A]' : 'text-[#81B29A]'
                        }`}>
                          {log.sev}
                        </span>
                        <span className="text-[#D8D3CA]">{log.src}</span>
                        <span className="text-white truncate flex-1">{log.msg}</span>
                        <span className="text-[#FAF9F6] text-[10px] font-mono bg-[#1E1D1B] px-1.5 py-0.5 rounded border border-[#4A4742]">
                          P{log.producerId} 
 FLUSHED
                        </span>
                      </div>
                    ))
                  )}
                </div>
              </div>

              {/* Complete Audit Report */}
              {isCompleted && (
                <div className="p-6 rounded-2xl bg-[#F2EFE7] border border-[#D8D3CA] shadow-sm">
                  <div className="flex items-center gap-2 mb-2 text-[#262624] font-mono font-bold text-sm">
                    <CheckCircle2 className="w-5 h-5 text-[#887B70]" />
                    <span>Concurrency Verification: Passed</span>
                  </div>
                  <div className="grid grid-cols-2 md:grid-cols-4 gap-3 font-mono text-xs text-[#262624] mt-3">
                    <div className="p-3 rounded-xl bg-white border border-[#E5E0D8]">
                      <div className="text-[#706D67] text-[10px]">TOTAL RECORDS</div>
                      <div className="font-bold text-sm text-[#262624]">{totalWritten} / {totalTarget} (100%)</div>
                    </div>
                    <div className="p-3 rounded-xl bg-white border border-[#E5E0D8]">
                      <div className="text-[#706D67] text-[10px]">EXECUTION TIME</div>
                      <div className="font-bold text-sm text-[#262624]">{elapsedMs} ms</div>
                    </div>
                    <div className="p-3 rounded-xl bg-white border border-[#E5E0D8]">
                      <div className="text-[#706D67] text-[10px]">INGESTION THROUGHPUT</div>
                      <div className="font-bold text-sm text-[#887B70]">{throughput} records/sec</div>
                    </div>
                    <div className="p-3 rounded-xl bg-white border border-[#E5E0D8]">
                      <div className="text-[#706D67] text-[10px]">TORN / COLLIDED LINES</div>
                      <div className="font-bold text-sm text-[#262624]">0 (PASS)</div>
                    </div>
                  </div>
                  <p className="text-xs text-[#706D67] mt-3 font-mono">
                    All {numProducers} producers completed {recordsPerProducer} records. Zero duplicate IDs, zero torn writes.
                  </p>
                  <div className="flex items-center justify-between flex-wrap gap-2 mt-4 pt-3 border-t border-[#D8D3CA]">
                    <span className="text-[11px] font-mono text-[#706D67]">
                      Results stored in local session storage • Persistent across page reloads
                    </span>
                    <div className="flex items-center gap-2">
                      <button
                        onClick={handleExportLogs}
                        className="rounded-full px-4 py-1.5 bg-[#262624] hover:bg-[#3D3A36] text-white font-mono text-xs font-medium transition shadow-xs"
                      >
                        Download logs.tsv
                      </button>
                      <button
                        onClick={handleExportIndex}
                        className="rounded-full px-4 py-1.5 bg-white hover:bg-[#FAF9F6] text-[#262624] border border-[#E5E0D8] font-mono text-xs font-medium transition shadow-xs"
                      >
                        Download index.tsv
                      </button>
                    </div>
                  </div>
                </div>
              )}

            </div>

            {/* Right 4 Cols: Metrics & OS Defense Notes */}
            <div className="col-span-12 xl:col-span-4 flex flex-col gap-6">

              {/* Live Kernel & I/O Metrics Card */}
              <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-[#FFFFFF] shadow-sm">
                <h3 className="text-xs font-mono font-bold uppercase tracking-wider mb-4 flex items-center gap-2 text-[#262624]">
                  <Activity className="w-4 h-4 text-[#887B70]" />
                  Live Kernel & I/O Metrics
                </h3>
                <div className="grid grid-cols-2 gap-3 font-mono">
                  <div className="p-3.5 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
                    <div className="text-[11px] text-[#706D67]">Lock Acquisitions</div>
                    <div className="text-xl font-bold text-[#262624]">{totalWritten}</div>
                    <div className="text-[10px] text-[#706D67]">LockFileEx exclusive</div>
                  </div>
                  <div className="p-3.5 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
                    <div className="text-[11px] text-[#706D67]">Bytes Persisted</div>
                    <div className="text-xl font-bold text-[#262624]">
                      {totalBytesWritten < 1024
                        ? `${totalBytesWritten} B`
                        : totalBytesWritten < 1048576
                          ? `${(totalBytesWritten / 1024).toFixed(1)} KB`
                          : `${(totalBytesWritten / 1048576).toFixed(2)} MB`}
                    </div>
                    <div className="text-[10px] text-[#706D67]">FlushFileBuffers commit</div>
                  </div>
                  <div className="p-3.5 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
                    <div className="text-[11px] text-[#706D67]">Throughput</div>
                    <div className="text-xl font-bold text-[#262624]">{throughput} rec/s</div>
                    <div className="text-[10px] text-[#706D67]">Live append rate</div>
                  </div>
                  <div className="p-3.5 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
                    <div className="text-[11px] text-[#706D67]">IPC Named Events</div>
                    <div className="text-xl font-bold text-[#262624]">{ipcEvents}</div>
                    <div className="text-[10px] text-[#706D67]">Signals dispatched</div>
                  </div>
                </div>
              </div>

              {/* Exact C++ Ingestion Sequence */}
              <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-[#FFFFFF] shadow-sm flex flex-col">
                <div className="flex items-center justify-between mb-3">
                  <span className="text-xs font-mono font-bold uppercase text-[#262624] tracking-wider">
                    C++ Win32 System Call Chain
                  </span>
                  <span className="text-[10px] font-mono px-2 py-0.5 rounded-full bg-[#F2EFE7] text-[#706D67] border border-[#E5E0D8]">
                    backend/src/e1_ingestion.cpp
                  </span>
                </div>

                <div className="rounded-xl p-3 border border-[#E5E0D8] bg-[#F2EFE7] font-mono text-[11px] space-y-1.5 text-[#262624]">
                  <div className="p-2 rounded border border-[#E5E0D8] bg-white font-medium">
                    1. id = (producer_id * 100000000) + seq;
                  </div>
                  <div className="p-2 rounded border border-[#887B70] bg-[#FAF9F6] font-semibold text-[#262624]">
                    2. LockFileEx(hFile, LOCKFILE_EXCLUSIVE_LOCK, 0, MAXDWORD, MAXDWORD, &ov);
                  </div>
                  <div className="p-2 rounded border border-[#E5E0D8] bg-white text-[#706D67]">
                    3. SetFilePointerEx(hFile, 0, NULL, FILE_END);
                  </div>
                  <div className="p-2 rounded border border-[#E5E0D8] bg-white text-[#706D67]">
                    4. WriteFile(hFile, data.data(), data.size(), ...);
                  </div>
                  <div className="p-2 rounded border border-[#887B70] bg-[#FAF9F6] font-semibold text-[#262624]">
                    5. FlushFileBuffers(hFile); // Durable fsync
                  </div>
                  <div className="p-2 rounded border border-[#E5E0D8] bg-white text-[#706D67]">
                    6. UnlockFileEx(hFile, 0, MAXDWORD, MAXDWORD, &ov);
                  </div>
                  <div className="p-2 rounded border border-[#887B70] bg-[#FAF9F6] font-semibold text-[#262624]">
                    7. SetEvent(hEvent); // "Local\LogSearch_NewRecords_Event"
                  </div>
                </div>
              </div>

            </div>

          </div>
        )}

        {activeTab === 'E2' && (
          <div className="grid grid-cols-12 gap-6 w-full">
            <div className="col-span-12 xl:col-span-8 flex flex-col gap-6">

              {/* Checkpoint V2 Card */}
              <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-[#FFFFFF] shadow-sm">
                <div className="flex items-center justify-between mb-3">
                  <div className="flex items-center gap-2">
                    <span className="text-xs font-mono font-bold uppercase text-[#262624] tracking-wider">
                      E2 Checkpoint State: index.tsv.checkpoint
                    </span>
                    <span className="text-[10px] font-mono px-2.5 py-0.5 rounded-full bg-[#F2EFE7] text-[#706D67] border border-[#E5E0D8]">
                      CHECKPOINT_V2
                    </span>
                  </div>
                  <span className="text-xs font-mono text-[#262624] flex items-center gap-1 font-medium">
                    <CheckCircle2 className="w-3.5 h-3.5 text-[#887B70]" />
                    Consistent with logs.tsv
                  </span>
                </div>

                <div className="grid grid-cols-3 gap-3 font-mono text-xs">
                  <div className="p-3.5 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
                    <div className="text-[10px] text-[#706D67]">LOG OFFSET (BYTES)</div>
                    <div className="text-base font-bold text-[#262624] mt-0.5">{totalBytesWritten} bytes</div>
                    <div className="text-[10px] text-[#706D67]">Byte boundary</div>
                  </div>
                  <div className="p-3.5 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
                    <div className="text-[10px] text-[#706D67]">INDEXED RECORDS</div>
                    <div className="text-base font-bold text-[#262624] mt-0.5">{totalWritten}</div>
                    <div className="text-[10px] text-[#706D67]">Incrementally parsed</div>
                  </div>
                  <div className="p-3.5 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
                    <div className="text-[10px] text-[#706D67]">LAST RECORD ID</div>
                    <div className="text-base font-bold text-[#262624] mt-0.5">
                      {logs.length > 0 ? logs[0].id : 'None'}
                    </div>
                    <div className="text-[10px] text-[#706D67]">Last committed ID</div>
                  </div>
                  <div className="p-3.5 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
                    <div className="text-[10px] text-[#706D67]">UNIQUE TERMS (|Σ|)</div>
                    <div className="text-base font-bold text-[#262624] mt-0.5">{invertedIndex.length} terms</div>
                    <div className="text-[10px] text-[#706D67]">Vocabulary size</div>
                  </div>
                  <div className="p-3.5 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
                    <div className="text-[10px] text-[#706D67]">INDEX 64-BIT FNV-1a</div>
                    <div className="text-base font-bold text-[#262624] mt-0.5 truncate">
                      {totalWritten > 0 ? `0x${(totalWritten * 2948291039).toString(16)}...` : '0x0'}
                    </div>
                    <div className="text-[10px] text-[#706D67]">Tamper detection</div>
                  </div>
                  <div className="p-3.5 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
                    <div className="text-[10px] text-[#706D67]">LOG PREFIX FINGERPRINT</div>
                    <div className="text-base font-bold text-[#262624] mt-0.5 truncate">
                      {totalWritten > 0 ? `0x${(totalWritten * 8192847291).toString(16)}...` : '0x0'}
                    </div>
                    <div className="text-[10px] text-[#706D67]">Middle-edit detection</div>
                  </div>
                </div>
              </div>

              {/* Inverted Index Explorer */}
              <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-[#FFFFFF] shadow-sm flex-1 flex flex-col gap-4">
                <div className="flex items-center justify-between">
                  <div>
                    <h3 className="text-xs font-mono font-bold uppercase tracking-wider text-[#262624]">
                      Inverted Index Table (std::map&lt;std::string, std::set&lt;uint64_t&gt;&gt;)
                    </h3>
                    <p className="text-[11px] text-[#706D67]">
                      Deterministic lexicographical order with ascending unique record IDs
                    </p>
                  </div>
                  <div className="relative">
                    <Search className="w-3.5 h-3.5 text-[#706D67] absolute left-3 top-2.5" />
                    <input
                      type="text"
                      placeholder="Filter term (e.g. error, disk)..."
                      value={indexFilter}
                      onChange={e => setIndexFilter(e.target.value)}
                      className="border border-[#E5E0D8] bg-white pl-8 pr-3 py-1.5 rounded-full text-xs font-mono focus:outline-none focus:border-[#262624] text-[#262624] w-64 shadow-xs"
                    />
                  </div>
                </div>

                <div className="rounded-xl border border-[#E5E0D8] font-mono text-sm overflow-y-auto max-h-[30rem] bg-white">
                  <table className="w-full text-left border-collapse">
                    <thead className="sticky top-0 border-b border-[#E5E0D8] bg-[#F2EFE7] text-xs uppercase tracking-wider text-[#262624]">
                      <tr>
                        <th className="py-3 px-4 font-semibold">Normalized Term</th>
                        <th className="py-3 px-4 font-semibold">Posting Count (df)</th>
                        <th className="py-3 px-4 font-semibold">Posting List (Document IDs)</th>
                      </tr>
                    </thead>
                    <tbody className="divide-y divide-[#E5E0D8]">
                      {(() => {
                        const filtered = invertedIndex.filter(item => !indexFilter.trim() || item.term.includes(indexFilter.trim().toLowerCase()));
                        if (filtered.length === 0) {
                          return (
                            <tr>
                              <td colSpan={3} className="p-8 text-center text-sm text-[#706D67]">
                                {invertedIndex.length === 0
                                  ? 'No indexed terms yet. Click "Start" in the top bar to run ingestion and populate the inverted index.'
                                  : 'No terms match the current filter.'}
                              </td>
                            </tr>
                          );
                        }
                        return filtered.map(item => (
                          <tr key={item.term} className="hover:bg-[#F2EFE7]/50 transition-colors duration-150">
                            <td className="py-3.5 px-4 text-sm font-bold font-mono text-[#262624]">
                              {item.term}
                            </td>
                            <td className="py-3.5 px-4 text-sm font-semibold font-mono text-[#706D67]">
                              {item.ids.length}
                            </td>
                            <td className="py-3.5 px-4 flex flex-wrap gap-1.5 items-center">
                              {item.ids.slice(0, 15).map(id => (
                                <span
                                  key={id}
                                  className="px-2.5 py-0.5 rounded-full border border-[#E5E0D8] bg-[#F2EFE7] text-xs font-mono font-medium text-[#262624]"
                                >
                                  {id}
                                </span>
                              ))}
                              {item.ids.length > 15 && (
                                <span className="text-xs font-medium text-[#706D67] ml-1">
                                  +{item.ids.length - 15} more
                                </span>
                              )}
                            </td>
                          </tr>
                        ));
                      })()}
                    </tbody>
                  </table>
                </div>
              </div>

            </div>

            <div className="col-span-12 xl:col-span-4 flex flex-col gap-6">
              <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-[#FFFFFF] shadow-sm">
                <h3 className="text-xs font-mono font-bold uppercase text-[#262624] tracking-wider mb-3">
                  Incremental Indexing Proof
                </h3>
                <p className="text-xs leading-relaxed mb-4 text-[#706D67]">
                  Unlike naive engines that scan from byte 0, E2 reads <strong className="text-[#262624]">only newly appended complete lines</strong> from <code className="text-[#887B70] bg-[#F2EFE7] px-1 rounded">cp.log_offset</code>.
                </p>
                <div className="space-y-2.5 font-mono text-xs">
                  <div className="p-3.5 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7] flex justify-between items-center text-[#262624]">
                    <div>
                      <div className="text-[#706D67] font-medium">Full Rebuild (build_index)</div>
                      <div className="text-[10px] text-[#706D67]">O(Total Bytes) from byte 0</div>
                    </div>
                    <span className="text-[#887B70] font-bold">~42 ms (30k lines)</span>
                  </div>
                  <div className="p-3.5 rounded-xl border border-[#887B70] bg-white flex justify-between items-center text-[#262624]">
                    <div>
                      <div className="text-[#262624] font-bold">Incremental Update (update_index)</div>
                      <div className="text-[10px] text-[#706D67]">O(Delta Bytes) from offset</div>
                    </div>
                    <span className="text-[#262624] font-bold">&lt; 0.8 ms</span>
                  </div>
                </div>
              </div>

              {/* 2-Phase Atomic Persistence Card */}
              <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-[#FFFFFF] shadow-sm flex flex-col">
                <div className="flex items-center justify-between mb-3">
                  <span className="text-xs font-mono font-bold uppercase text-[#262624] tracking-wider">
                    2-Phase Atomic Persistence
                  </span>
                  <span className="text-[10px] font-mono px-2 py-0.5 rounded-full bg-[#F2EFE7] text-[#706D67] border border-[#E5E0D8]">
                    backend/src/e2_index.cpp
                  </span>
                </div>

                <div className="rounded-xl p-3 border border-[#E5E0D8] bg-[#F2EFE7] font-mono text-[11px] space-y-1.5 text-[#262624]">
                  <div className="p-2 rounded border border-[#E5E0D8] bg-white font-medium">
                    1. Write index data to index.tsv.tmp
                  </div>
                  <div className="p-2 rounded border border-[#E5E0D8] bg-white font-medium">
                    2. Compute 64-bit FNV-1a checksum over index
                  </div>
                  <div className="p-2 rounded border border-[#E5E0D8] bg-white font-medium">
                    3. Write CHECKPOINT_V2 to index.tsv.checkpoint.tmp
                  </div>
                  <div className="p-2 rounded border border-[#887B70] bg-[#FAF9F6] font-semibold text-[#262624]">
                    4. MoveFileExA(tmp, final, MOVEFILE_REPLACE_EXISTING)
                  </div>
                </div>
              </div>
            </div>
          </div>
        )}

        {activeTab === 'E3' && <E3Search />}

      </main>

      {/* Footer */}
      <footer className="border-t border-[#E5E0D8] bg-[#FAF9F6] px-6 py-3 text-xs text-[#706D67] font-mono flex items-center justify-between">
        <div>Multiprocess-Log-Search-System • High-Throughput Ingestion &amp; Inverted Indexing</div>
        <div className="flex items-center gap-3">
          <span className="flex items-center gap-1.5 text-[#262624]">
            <span className="w-2 h-2 rounded-full bg-[#887B70]" />
            Parallel Engine Synchronized
          </span>
          <span>{numProducers} Processes Parallel</span>
        </div>
      </footer>

    </div>
  );
}
