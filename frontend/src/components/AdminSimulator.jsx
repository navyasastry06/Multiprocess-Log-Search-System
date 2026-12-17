import React, { useEffect, useRef, useState } from 'react';
import {
  Activity,
  BookOpen,
  CheckCircle2,
  Cpu,
  HardDrive,
  Lock,
  Pause,
  Play,
  Radio,
  RotateCcw,
  Search,
  Terminal
} from 'lucide-react';

const REALISTIC_LOG_TEMPLATES = [
  { sev: 'ERROR', src: 'kernel/disk', msg: 'disk controller timeout failure on channel 0' },
  { sev: 'WARN', src: 'network/rx', msg: 'packet dropped on interface eth0 rx_ring_buffer' },
  { sev: 'INFO', src: 'auth/login', msg: 'user admin authentication request verified successfully' },
  { sev: 'CRITICAL', src: 'storage/nvme', msg: 'nvme drive wear level reached critical 92%' },
  { sev: 'ERROR', src: 'database/pool', msg: 'connection pool exhausted; retry backoff initiated' },
  { sev: 'INFO', src: 'http/api', msg: 'GET /api/public/search query completed 200 ok' },
  { sev: 'WARN', src: 'fs/journal', msg: 'delayed journal write commit on inode 49102' },
  { sev: 'INFO', src: 'systemd', msg: 'service logsearch-producer worker task spawned' }
];

export default function AdminSimulator() {
  const [simTab, setSimTab] = useState('E1'); // 'E1' | 'E2'
  const [numProducers, setNumProducers] = useState(10);
  const [recordsPerProducer, setRecordsPerProducer] = useState(25);
  const [speedMultiplier, setSpeedMultiplier] = useState(5);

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
  const [invertedIndex, setInvertedIndex] = useState([]);
  const [indexFilter, setIndexFilter] = useState('');
  const [selectedProducerId, setSelectedProducerId] = useState(1);

  const fullLogsRef = useRef([]);
  const isInitialMount = useRef(true);

  const resetSimulation = () => {
    fullLogsRef.current = [];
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
        pid: 4100 + i * 4,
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

  useEffect(() => {
    resetSimulation();
    isInitialMount.current = false;
  }, []);

  useEffect(() => {
    if (isInitialMount.current) return;
    resetSimulation();
  }, [numProducers, recordsPerProducer]);

  const downloadFile = (filename, content) => {
    const blob = new Blob([content], { type: 'text/tab-separated-values' });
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
    const header = 'id\ttimestamp\tseverity\tsource\tmessage\n';
    const sourceList = fullLogsRef.current.length > 0 ? fullLogsRef.current : logs;
    const rows = sourceList.map((l) => `${l.id}\t${l.ts}\t${l.sev}\t${l.src}\t${l.msg}`).join('\n');
    downloadFile('logs.tsv', `${header}${rows}\n`);
  };

  const handleExportIndex = () => {
    const header = 'term\tdocument_frequency\tposting_list\n';
    const rows = invertedIndex.map((item) => `${item.term}\t${item.ids.length}\t${item.ids.join(',')}`).join('\n');
    downloadFile('index.tsv', `${header}${rows}\n`);
  };

  const simRef = useRef({
    isRunning,
    producersState,
    recordsPerProducer,
    speedMultiplier,
    startTime
  });
  simRef.current = {
    isRunning,
    producersState,
    recordsPerProducer,
    speedMultiplier,
    startTime
  };

  const executeSimulationStep = () => {
    const {
      isRunning: running,
      producersState: prods,
      recordsPerProducer: target,
      startTime: sTime,
      speedMultiplier: spd
    } = simRef.current;

    if (!running) return;
    const batchSize = spd >= 5 ? Math.min(5, Math.ceil(numProducers / 10)) : 1;

    let currentProds = [...prods];
    const newLogs = [];
    let writesInTick = 0;
    let lastWinnerId = null;

    for (let b = 0; b < batchSize; b++) {
      const eligible = currentProds.filter((p) => p.written < target);
      if (eligible.length === 0) {
        setIsRunning(false);
        setActiveLockHolder(null);
        setIsCompleted(true);
        setElapsedMs(sTime ? Date.now() - sTime : elapsedMs);
        break;
      }

      const winnerIdx = Math.floor(Math.random() * eligible.length);
      const winner = eligible[winnerIdx];
      lastWinnerId = winner.id;

      const seq = winner.written + 1;
      const recordId = winner.id * 100_000_000 + seq;
      const tpl = REALISTIC_LOG_TEMPLATES[(recordId + winner.id) % REALISTIC_LOG_TEMPLATES.length];
      const ts = Math.floor(Date.now() / 1000);

      newLogs.push({
        id: recordId,
        ts,
        sev: tpl.sev,
        src: tpl.src,
        msg: tpl.msg,
        producerId: winner.id,
        pid: winner.pid
      });
      writesInTick++;

      currentProds = currentProds.map((p) => {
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
      setTotalWritten((prev) => prev + writesInTick);
      setIpcEvents((prev) => prev + writesInTick);
      const batchBytes = newLogs.reduce(
        (acc, r) => acc + `${r.id}\t${r.ts}\t${r.sev}\t${r.src}\t${r.msg}\n`.length,
        0
      );
      setTotalBytesWritten((prev) => prev + batchBytes);
      fullLogsRef.current = [...newLogs, ...fullLogsRef.current];
      setLogs((prev) => [...[...newLogs].reverse(), ...prev.slice(0, 79)]);

      if (sTime) {
        setElapsedMs(Date.now() - sTime);
      }

      newLogs.forEach((rec) => {
        const rawTokens = `${rec.msg} ${rec.sev} ${rec.src}`
          .toLowerCase()
          .replace(/[^a-z0-9_]/g, ' ')
          .split(/\s+/)
          .filter(Boolean);
        const uniqueTokens = Array.from(new Set(rawTokens));

        setInvertedIndex((prev) => {
          const map = new Map(prev.map((item) => [item.term, new Set(item.ids)]));
          uniqueTokens.forEach((term) => {
            if (!map.has(term)) map.set(term, new Set());
            map.get(term).add(rec.id);
          });
          return Array.from(map.entries())
            .map(([term, idSet]) => ({ term, ids: Array.from(idSet).sort((a, b) => a - b) }))
            .sort((a, b) => a.term.localeCompare(b.term));
        });
      });
    }
  };

  useEffect(() => {
    if (!isRunning) return;
    const interval = setInterval(executeSimulationStep, Math.max(30, Math.floor(180 / speedMultiplier)));
    return () => clearInterval(interval);
  }, [isRunning, speedMultiplier]);

  const totalTarget = numProducers * recordsPerProducer;
  const progressPercent = totalTarget > 0 ? Math.min(100, Math.round((totalWritten / totalTarget) * 100)) : 0;
  const throughput = elapsedMs > 0 ? Math.round(totalWritten / (elapsedMs / 1000.0)) : 0;
  const selectedProd = producersState.find((p) => p.id === selectedProducerId) || producersState[0];

  return (
    <div className="flex flex-col gap-6">
      {/* Sub-header & controls */}
      <div className="rounded-2xl border border-[#E5E0D8] bg-[#F2EFE7]/80 px-5 py-3.5 flex flex-wrap items-center justify-between gap-4">
        <div className="flex items-center gap-3 flex-wrap">
          <div className="flex items-center bg-white border border-[#E5E0D8] rounded-full p-1 text-xs">
            <button
              type="button"
              onClick={() => setSimTab('E1')}
              className={`flex items-center gap-1.5 px-3.5 py-1 rounded-full font-medium transition ${
                simTab === 'E1' ? 'bg-[#262624] text-white' : 'text-[#706D67] hover:text-[#262624]'
              }`}
            >
              <Cpu className="w-3.5 h-3.5" />
              <span>E1 Ingestion Simulator</span>
            </button>
            <button
              type="button"
              onClick={() => setSimTab('E2')}
              className={`flex items-center gap-1.5 px-3.5 py-1 rounded-full font-medium transition ${
                simTab === 'E2' ? 'bg-[#262624] text-white' : 'text-[#706D67] hover:text-[#262624]'
              }`}
            >
              <BookOpen className="w-3.5 h-3.5" />
              <span>E2 Index Simulator</span>
            </button>
          </div>

          <div className="flex items-center gap-1.5 text-xs font-mono">
            {[2, 5, 10, 20, 50].map((count) => (
              <button
                key={count}
                type="button"
                disabled={isRunning}
                onClick={() => {
                  setNumProducers(count);
                  setRecordsPerProducer(count === 50 ? 20 : 25);
                }}
                className={`px-2.5 py-0.5 rounded-full border text-xs transition-colors font-mono ${
                  numProducers === count
                    ? 'bg-[#262624] border-[#262624] text-white font-medium'
                    : 'bg-white border-[#E5E0D8] text-[#706D67] hover:text-[#262624]'
                }`}
              >
                {count}p
              </button>
            ))}
          </div>
        </div>

        <div className="flex items-center gap-2.5 flex-wrap">
          <div className="flex items-center border border-[#E5E0D8] bg-white rounded-full p-0.5 text-xs font-mono">
            <span className="px-2 text-[11px] text-[#706D67]">Speed:</span>
            {[1, 2, 5, 10].map((mult) => (
              <button
                key={mult}
                type="button"
                onClick={() => setSpeedMultiplier(mult)}
                className={`px-2 py-0.5 rounded-full transition-colors ${
                  speedMultiplier === mult ? 'bg-[#262624] text-white font-medium' : 'text-[#706D67]'
                }`}
              >
                {mult}x
              </button>
            ))}
          </div>

          {!isRunning ? (
            <button
              type="button"
              disabled={isCompleted}
              onClick={() => {
                if (!startTime) setStartTime(Date.now());
                setIsRunning(true);
              }}
              className={`flex items-center gap-1.5 px-4 py-1.5 rounded-full text-xs font-medium transition ${
                isCompleted
                  ? 'bg-[#887B70] text-white cursor-default'
                  : 'bg-[#262624] hover:bg-[#3D3A36] text-white'
              }`}
            >
              {isCompleted ? <CheckCircle2 className="w-3.5 h-3.5" /> : <Play className="w-3.5 h-3.5 fill-current" />}
              <span>{isCompleted ? 'Completed' : totalWritten > 0 ? 'Resume' : 'Start'}</span>
            </button>
          ) : (
            <button
              type="button"
              onClick={() => setIsRunning(false)}
              className="flex items-center gap-1.5 px-4 py-1.5 rounded-full bg-[#887B70] hover:bg-[#72665C] text-white font-medium text-xs transition"
            >
              <Pause className="w-3.5 h-3.5" />
              <span>Pause</span>
            </button>
          )}

          <button
            type="button"
            onClick={resetSimulation}
            className="flex items-center gap-1.5 px-3 py-1.5 rounded-full text-xs font-medium border border-[#E5E0D8] bg-white hover:bg-[#FAF9F6] text-[#262624] transition"
          >
            <RotateCcw className="w-3 h-3" />
            <span>Reset</span>
          </button>
        </div>
      </div>

      {simTab === 'E1' ? (
        <div className="grid grid-cols-12 gap-6 w-full">
          <div className="col-span-12 xl:col-span-8 flex flex-col gap-6">
            <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-white shadow-sm">
              <div className="flex flex-wrap items-center justify-between gap-2 mb-3">
                <div className="flex items-center gap-2">
                  <Activity className="w-4 h-4 text-[#887B70]" />
                  <span className="text-xs font-mono font-bold uppercase tracking-wider text-[#262624]">
                    Simulated OS Producer Pool ({numProducers} Processes)
                  </span>
                </div>
                <div className="text-xs font-mono text-[#706D67]">
                  Throughput: <strong className="text-[#262624]">{throughput} rec/sec</strong> | Written:{' '}
                  <strong className="text-[#262624]">
                    {totalWritten}/{totalTarget}
                  </strong>{' '}
                  ({progressPercent}%)
                </div>
              </div>

              <div className="w-full h-1.5 rounded-full overflow-hidden mb-4 bg-[#F2EFE7] border border-[#E5E0D8]">
                <div className="h-full bg-[#262624] transition-all duration-150" style={{ width: `${progressPercent}%` }} />
              </div>

              <div
                className={`gap-2 mb-3 ${
                  numProducers <= 2
                    ? 'grid grid-cols-2 max-w-sm'
                    : numProducers <= 4
                    ? 'grid grid-cols-2 sm:grid-cols-4 max-w-xl'
                    : numProducers <= 10
                    ? 'grid grid-cols-2 sm:grid-cols-5 max-w-3xl'
                    : 'grid grid-cols-5 sm:grid-cols-10'
                }`}
              >
                {producersState.map((p) => {
                  const isLockOwner = activeLockHolder === p.id;
                  const isDone = p.written >= p.target;
                  const isSelected = selectedProducerId === p.id;
                  let tileClass = 'bg-white border-[#E5E0D8] text-[#706D67] hover:border-[#887B70]';
                  if (isLockOwner) tileClass = 'bg-[#262624] border-[#262624] text-[#FAF9F6]';
                  else if (isDone) tileClass = 'bg-[#F2EFE7] border-[#D8D3CA] text-[#262624]';

                  return (
                    <div
                      key={p.id}
                      onClick={() => setSelectedProducerId(p.id)}
                      className={`p-2 rounded-xl border text-center font-mono cursor-pointer transition ${tileClass} ${
                        isSelected ? 'ring-2 ring-[#262624]' : ''
                      }`}
                    >
                      <div className="text-[10px] font-bold flex items-center justify-between">
                        <span>P{p.id}</span>
                        <span className="text-[8px] opacity-70">#{p.pid}</span>
                      </div>
                      <div className="text-[9px] mt-0.5 truncate">
                        {p.written}/{p.target}
                      </div>
                    </div>
                  );
                })}
              </div>

              {selectedProd && (
                <div className="p-3.5 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7] flex flex-wrap items-center justify-between text-xs font-mono text-[#262624]">
                  <span>
                    Producer #{selectedProd.id} (PID {selectedProd.pid}): {selectedProd.written}/{selectedProd.target}
                  </span>
                  <span>
                    ID Range: {selectedProd.rangeStart} - {selectedProd.rangeEnd}
                  </span>
                </div>
              )}
            </div>

            <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-white shadow-sm flex flex-col gap-3">
              <div className="flex items-center justify-between">
                <div className="flex items-center gap-2">
                  <Terminal className="w-4 h-4 text-[#887B70]" />
                  <span className="text-xs font-mono font-bold uppercase tracking-wider text-[#262624]">
                    Simulated TSV Append Stream
                  </span>
                </div>
                {isCompleted && (
                  <div className="flex items-center gap-2">
                    <button
                      type="button"
                      onClick={handleExportLogs}
                      className="rounded-full px-3 py-1 bg-[#262624] text-white font-mono text-[11px]"
                    >
                      Download logs.tsv
                    </button>
                    <button
                      type="button"
                      onClick={handleExportIndex}
                      className="rounded-full px-3 py-1 border border-[#E5E0D8] bg-white text-[#262624] font-mono text-[11px]"
                    >
                      Download index.tsv
                    </button>
                  </div>
                )}
              </div>

              <div className="bg-[#262624] border border-[#3D3A36] rounded-xl p-4 font-mono text-xs overflow-x-auto max-h-60 overflow-y-auto space-y-1.5 text-[#FAF9F6]">
                {logs.length === 0 ? (
                  <div className="text-[#887B70] text-center py-6">
                    Click &quot;Start&quot; to simulate concurrent E1 writes...
                  </div>
                ) : (
                  logs.map((log) => (
                    <div key={log.id} className="flex items-center gap-3 py-1 px-2 rounded bg-[#2E2C29]">
                      <span className="text-[#D8D3CA] font-bold">{log.id}</span>
                      <span className="text-[#887B70]">{log.sev}</span>
                      <span className="text-[#D8D3CA]">{log.src}</span>
                      <span className="text-white truncate flex-1">{log.msg}</span>
                    </div>
                  ))
                )}
              </div>
            </div>
          </div>

          <div className="col-span-12 xl:col-span-4 flex flex-col gap-6">
            <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-white shadow-sm">
              <h3 className="text-xs font-mono font-bold uppercase tracking-wider mb-4 flex items-center gap-2 text-[#262624]">
                <Lock className="w-4 h-4 text-[#887B70]" />
                Simulated Kernel Metrics
              </h3>
              <div className="grid grid-cols-2 gap-3 font-mono">
                <div className="p-3 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
                  <div className="text-[11px] text-[#706D67]">Lock Acquisitions</div>
                  <div className="text-lg font-bold text-[#262624]">{totalWritten}</div>
                </div>
                <div className="p-3 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
                  <div className="text-[11px] text-[#706D67]">Bytes Persisted</div>
                  <div className="text-lg font-bold text-[#262624]">{totalBytesWritten} B</div>
                </div>
                <div className="p-3 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
                  <div className="text-[11px] text-[#706D67]">IPC Signals</div>
                  <div className="text-lg font-bold text-[#262624]">{ipcEvents}</div>
                </div>
                <div className="p-3 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
                  <div className="text-[11px] text-[#706D67]">Unique Terms</div>
                  <div className="text-lg font-bold text-[#262624]">{invertedIndex.length}</div>
                </div>
              </div>
            </div>

            <div className="rounded-2xl p-5 border border-[#E5E0D8] bg-white shadow-sm font-mono text-xs space-y-2">
              <div className="flex items-center gap-1.5 font-bold text-[#262624]">
                <HardDrive className="w-4 h-4 text-[#887B70]" />
                <span>Win32 Synchronization Model</span>
              </div>
              <div className="text-[#706D67] leading-relaxed">
                Visualizes partitioned producer IDs, exclusive <code className="text-[#262624]">LockFileEx</code>,{' '}
                <code className="text-[#262624]">FlushFileBuffers</code>, and <Radio className="w-3 h-3 inline" /> IPC events.
              </div>
            </div>
          </div>
        </div>
      ) : (
        <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-white shadow-sm flex flex-col gap-4">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <h3 className="text-xs font-mono font-bold uppercase tracking-wider text-[#262624]">
              Simulated Inverted Index ({invertedIndex.length} terms)
            </h3>
            <div className="relative">
              <Search className="w-3.5 h-3.5 text-[#706D67] absolute left-3 top-2.5" />
              <input
                type="text"
                placeholder="Filter term..."
                value={indexFilter}
                onChange={(e) => setIndexFilter(e.target.value)}
                className="border border-[#E5E0D8] bg-[#FAF9F6] pl-8 pr-3 py-1.5 rounded-full text-xs font-mono focus:outline-none focus:border-[#262624]"
              />
            </div>
          </div>

          <div className="rounded-xl border border-[#E5E0D8] font-mono text-xs overflow-y-auto max-h-96">
            <table className="w-full text-left border-collapse">
              <thead className="sticky top-0 border-b border-[#E5E0D8] bg-[#F2EFE7] uppercase">
                <tr>
                  <th className="py-2.5 px-4">Term</th>
                  <th className="py-2.5 px-4">df</th>
                  <th className="py-2.5 px-4">Posting IDs</th>
                </tr>
              </thead>
              <tbody className="divide-y divide-[#E5E0D8]">
                {invertedIndex
                  .filter((it) => !indexFilter.trim() || it.term.includes(indexFilter.trim().toLowerCase()))
                  .map((item) => (
                    <tr key={item.term}>
                      <td className="py-2.5 px-4 font-bold">{item.term}</td>
                      <td className="py-2.5 px-4 text-[#706D67]">{item.ids.length}</td>
                      <td className="py-2.5 px-4 flex flex-wrap gap-1">
                        {item.ids.slice(0, 12).map((id) => (
                          <span key={id} className="px-2 py-0.5 rounded-full border border-[#E5E0D8] bg-[#F2EFE7]">
                            {id}
                          </span>
                        ))}
                        {item.ids.length > 12 && <span className="text-[#706D67]">+{item.ids.length - 12} more</span>}
                      </td>
                    </tr>
                  ))}
                {invertedIndex.length === 0 && (
                  <tr>
                    <td colSpan={3} className="py-8 text-center text-[#706D67]">
                      Run the E1 simulation to populate terms into the simulated index.
                    </td>
                  </tr>
                )}
              </tbody>
            </table>
          </div>
        </div>
      )}
    </div>
  );
}
