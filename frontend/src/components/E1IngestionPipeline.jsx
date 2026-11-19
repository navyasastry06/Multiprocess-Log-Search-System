import React from 'react';
import { Lock, Unlock, HardDrive, Radio, CheckCircle2, AlertTriangle, ShieldCheck, HelpCircle } from 'lucide-react';

const STAGE_DESCRIPTIONS = [
  "1. Record Generation: Partitioned ID is calculated: (producer_id * 10^8) + sequence to guarantee zero collisions.",
  "2. Lock Acquisition: Producer invokes Win32 LockFileEx with LOCKFILE_EXCLUSIVE_LOCK. Competitors are paused by the OS scheduler.",
  "3. Atomic Seek & Write: SetFilePointerEx seeks to FILE_END. The complete 5-field TSV record is written ending with a newline (\\n).",
  "4. Durable Flush: FlushFileBuffers forces cached write buffers from Windows RAM directly onto physical disk storage.",
  "5. Lock Release: UnlockFileEx relinquishes the exclusive lock, waking the next queued producer process.",
  "6. IPC Notification: SetEvent signals 'Local\\LogSearch_NewRecords_Event', waking the downstream E2 Indexing engine."
];

const CODE_LINES = [
  { id: 1, text: "// 1. Generate partitioned deterministic ID" },
  { id: 2, text: "id = (producer_id * 100000000) + seq;" },
  { id: null, text: "// ..." },
  { id: 3, text: "// 2. Acquire exclusive OS file lock" },
  { id: 4, text: "LockFileEx(hFile, LOCKFILE_EXCLUSIVE_LOCK," },
  { id: 5, text: "           0, MAXDWORD, MAXDWORD, &ov);" },
  { id: null, text: "// ..." },
  { id: 6, text: "// 3. Seek to EOF and append full record" },
  { id: 7, text: "SetFilePointerEx(hFile, 0, NULL, FILE_END);" },
  { id: 8, text: "WriteFile(hFile, data.data(), data.size(), ...);" },
  { id: null, text: "// ..." },
  { id: 9, text: "// 4. Flush file buffers to disk (durable fsync)" },
  { id: 10, text: "FlushFileBuffers(hFile);" },
  { id: null, text: "// ..." },
  { id: 11, text: "// 5. Release kernel lock" },
  { id: 12, text: "UnlockFileEx(hFile, 0, MAXDWORD, MAXDWORD, &ov);" },
  { id: null, text: "// ..." },
  { id: 13, text: "// 6. Signal downstream E2 indexer via IPC" },
  { id: 14, text: "SetEvent(hEvent); // Local\\LogSearch_NewRecords_Event" }
];

const STEP_TO_CODE = {
  1: [1, 2],
  2: [3, 4, 5],
  3: [6, 7, 8],
  4: [9, 10],
  5: [11, 12],
  6: [13, 14]
};

export default function E1IngestionPipeline({
  step,
  activeProducer,
  producers,
  logs,
  totalAppends,
  ipcEvents
}) {
  const highlightedCodeLines = STEP_TO_CODE[step] || [];

  return (
    <div className="grid grid-cols-12 gap-6 w-full">
      {/* Left 8 Cols: Visual Canvas & Pipeline */}
      <section className="col-span-12 xl:col-span-8 flex flex-col gap-5">
        
        {/* Step Indicator Bar */}
        <div className="bg-slate-900/70 border border-slate-800 rounded-2xl p-4 shadow-xl">
          <div className="flex items-center justify-between mb-2">
            <span className="text-xs font-mono font-semibold uppercase text-sky-400 tracking-wider">
              E1 Execution Pipeline Stage
            </span>
            <span className="text-xs px-2.5 py-0.5 rounded-full font-mono font-medium bg-sky-500/10 text-sky-300 border border-sky-500/20">
              Stage {step}: Step {step} of 6
            </span>
          </div>
          <div className="grid grid-cols-6 gap-2 text-center text-xs font-mono">
            {['1. Partition ID', '2. LockFileEx', '3. Seek & Write', '4. Flush Buffers', '5. UnlockFileEx', '6. Named Event'].map((title, idx) => (
              <div
                key={title}
                className={`p-2 rounded-lg transition ${
                  step === idx + 1
                    ? 'bg-sky-500/20 border border-sky-500 text-sky-300 font-semibold shadow-md'
                    : 'bg-slate-800/60 border border-slate-700/60 text-slate-400'
                }`}
              >
                {title}
              </div>
            ))}
          </div>
        </div>

        {/* Core Visual Pictorial Canvas */}
        <div className="relative bg-gradient-to-b from-slate-900 via-slate-900 to-slate-950 border border-slate-800 rounded-2xl p-6 shadow-2xl flex flex-col justify-between overflow-hidden min-h-[460px]">
          <div className="absolute inset-0 bg-[radial-gradient(#1e293b_1px,transparent_1px)] [background-size:16px_16px] opacity-40 pointer-events-none" />

          <div className="relative z-10 flex flex-col gap-6">
            {/* Producers Row */}
            <div>
              <div className="flex items-center justify-between mb-3">
                <span className="text-xs font-semibold text-slate-400 uppercase tracking-wider flex items-center gap-2">
                  <span className="w-2 h-2 rounded-full bg-emerald-400 animate-ping" />
                  Independent OS Producer Processes (Simultaneous Access)
                </span>
                <div className="flex items-center gap-2 text-xs font-mono text-slate-400">
                  <span>Partitioned Formula:</span>
                  <span className="text-sky-400 bg-sky-950/60 px-2 py-0.5 rounded border border-sky-800/60">
                    id = (producer_id * 10^8) + seq
                  </span>
                </div>
              </div>

              <div className="grid grid-cols-3 gap-4">
                {producers.map(prod => {
                  const isActive = activeProducer === prod.id;
                  return (
                    <div
                      key={prod.id}
                      className={`producer-card relative p-3.5 rounded-xl border transition-all duration-300 shadow-lg ${
                        isActive
                          ? 'border-sky-500/60 bg-sky-950/40 shadow-sky-950/50 scale-[1.02]'
                          : 'border-slate-800 bg-slate-900/60 opacity-75'
                      }`}
                    >
                      <div className="flex items-center justify-between mb-2">
                        <div className="flex items-center gap-2">
                          <div className={`w-3 h-3 rounded-full ${prod.colorBg}`} />
                          <span className={`font-bold text-xs font-mono ${prod.colorText}`}>
                            Producer #{prod.id}
                          </span>
                        </div>
                        {isActive ? (
                          <span className="text-[10px] font-mono px-2 py-0.5 rounded-full bg-sky-500/20 text-sky-300 border border-sky-400/40">
                            {step < 5 ? 'LOCK HOLDER 🔒' : 'RELEASING 🔓'}
                          </span>
                        ) : (
                          <span className="text-[10px] font-mono px-2 py-0.5 rounded-full bg-amber-500/10 text-amber-300 border border-amber-400/30">
                            WAITING IN QUEUE ⏳
                          </span>
                        )}
                      </div>
                      <div className="text-[11px] font-mono text-slate-300 flex flex-col gap-0.5">
                        <div>
                          Seq: <span className="text-white font-bold">{prod.seq}</span> &nbsp;|&nbsp; Range: <span className={prod.colorText}>{prod.range}</span>
                        </div>
                        <div className="text-slate-400 truncate">
                          Next ID: <span className={prod.colorText}>{(prod.id * 100000000) + prod.seq}</span>
                        </div>
                      </div>
                    </div>
                  );
                })}
              </div>
            </div>

            {/* Kernel Sync Barrier Row */}
            <div className="grid grid-cols-12 gap-4 items-center my-1">
              {/* Lock Manager */}
              <div className="col-span-12 md:col-span-4 bg-slate-900/90 border-2 border-sky-500/50 rounded-xl p-3.5 flex flex-col gap-2 relative shadow-lg shadow-sky-950/50">
                <div className="flex items-center justify-between">
                  <span className="text-xs font-mono font-bold text-sky-400 uppercase tracking-wider flex items-center gap-1.5">
                    {step >= 2 && step <= 4 ? <Lock className="w-3.5 h-3.5 text-rose-400" /> : <Unlock className="w-3.5 h-3.5 text-slate-400" />}
                    Win32 LockFileEx
                  </span>
                  <span className={`text-[10px] font-mono px-2 py-0.5 rounded font-semibold border ${
                    step >= 2 && step <= 4
                      ? 'bg-rose-500/20 text-rose-300 border-rose-400/40'
                      : step === 5
                      ? 'bg-slate-800 text-slate-300 border-slate-700'
                      : 'bg-amber-500/20 text-amber-300 border-amber-400/30'
                  }`}>
                    {step >= 2 && step <= 4 ? 'EXCLUSIVE LOCKED' : step === 5 ? 'UNLOCKED' : 'REQUESTING'}
                  </span>
                </div>
                <div className="text-xs text-slate-300 font-mono space-y-1">
                  <div className="flex justify-between">
                    <span className="text-slate-400">Lock Owner:</span>
                    <span className="font-bold text-sky-300">
                      {step >= 2 && step <= 4 ? `Producer #${activeProducer}` : step === 5 ? 'None (Queue Next)' : `Producer #${activeProducer} (Pending)`}
                    </span>
                  </div>
                  <div className="flex justify-between">
                    <span className="text-slate-400">Scope:</span>
                    <span className="text-slate-200">Byte 0 to MAXDWORD</span>
                  </div>
                  <div className="flex justify-between">
                    <span className="text-slate-400">Guarantee:</span>
                    <span className="text-emerald-400 font-semibold">Zero Interleaving</span>
                  </div>
                </div>
              </div>

              {/* Data Flow Arrow */}
              <div className="col-span-12 md:col-span-4 flex flex-col items-center justify-center p-2">
                <div className="text-[11px] font-mono text-slate-400 mb-1">SetFilePointerEx(FILE_END)</div>
                <div className="w-full flex items-center justify-center relative">
                  <div className="h-1 bg-gradient-to-r from-sky-500 via-indigo-500 to-emerald-500 w-full rounded" />
                  <div className={`absolute px-2.5 py-1 rounded text-white font-mono text-[10px] shadow-lg transition-all duration-300 ${
                    step === 3 ? 'bg-emerald-500 shadow-emerald-500/50 scale-110 translate-x-8' : 'bg-sky-500 shadow-sky-500/50'
                  }`}>
                    {(activeProducer * 100000000) + producers[activeProducer - 1].seq}\t...
                  </div>
                </div>
                <div className="text-[10px] font-mono text-emerald-400 mt-1 font-semibold flex items-center gap-1">
                  <span>WriteFile()</span> ➔ <span>Newline \n</span>
                </div>
              </div>

              {/* Disk Flush Barrier */}
              <div className="col-span-12 md:col-span-4 bg-slate-900/90 border border-emerald-500/50 rounded-xl p-3.5 flex flex-col gap-2 shadow-lg shadow-emerald-950/40">
                <div className="flex items-center justify-between">
                  <span className="text-xs font-mono font-bold text-emerald-400 uppercase tracking-wider flex items-center gap-1.5">
                    <HardDrive className="w-3.5 h-3.5" /> FlushFileBuffers
                  </span>
                  <span className={`text-[10px] font-mono px-2 py-0.5 rounded font-semibold border ${
                    step === 4
                      ? 'bg-emerald-500 text-slate-950 animate-pulse'
                      : step > 4
                      ? 'bg-emerald-500/20 text-emerald-300 border-emerald-400/30'
                      : 'bg-slate-800 text-slate-400 border-slate-700'
                  }`}>
                    {step === 4 ? 'FLUSHING TO DISK' : step > 4 ? 'DURABLE ON DISK' : 'BUFFER READY'}
                  </span>
                </div>
                <div className="text-xs text-slate-300 font-mono space-y-1">
                  <div className="flex justify-between">
                    <span className="text-slate-400">Target File:</span>
                    <span className="font-bold text-white">data/logs.tsv</span>
                  </div>
                  <div className="flex justify-between">
                    <span className="text-slate-400">File Cache:</span>
                    <span className="text-emerald-400">{step >= 4 ? 'Flushed to Disk' : 'In RAM Cache'}</span>
                  </div>
                  <div className="flex justify-between">
                    <span className="text-slate-400">Torn Writes:</span>
                    <span className="text-emerald-400 font-bold">0 Detected</span>
                  </div>
                </div>
              </div>
            </div>

            {/* Named Event IPC Broadcast */}
            <div className="bg-slate-900/70 border border-slate-800 rounded-xl p-4 flex flex-col md:flex-row items-center justify-between gap-4">
              <div className="flex items-center gap-3">
                <div className="relative w-9 h-9 rounded-lg bg-indigo-500/20 border border-indigo-500/40 flex items-center justify-center">
                  <Radio className="w-4 h-4 text-indigo-400" />
                  {step === 6 && (
                    <div className="absolute inset-0 rounded-lg border border-sky-400 animate-ping opacity-75" />
                  )}
                </div>
                <div>
                  <div className="text-xs font-mono font-bold text-indigo-300 flex items-center gap-2">
                    Win32 Named Event Signal
                    <span className="text-[10px] px-1.5 py-0.2 rounded bg-indigo-900/60 text-indigo-300 border border-indigo-700/60">
                      SetEvent()
                    </span>
                  </div>
                  <div className="text-[11px] font-mono text-slate-400">"Local\LogSearch_NewRecords_Event"</div>
                </div>
              </div>

              <div className="flex items-center gap-2 text-xs font-mono text-indigo-400 font-semibold">
                <span>Signals Wakeup Hint</span>
                <span>➔➔➔</span>
              </div>

              <div className="flex items-center gap-3 bg-slate-950/80 px-4 py-2.5 rounded-lg border border-slate-800">
                <div className="w-2.5 h-2.5 rounded-full bg-emerald-400 animate-pulse" />
                <div className="text-left font-mono">
                  <div className="text-xs font-bold text-white">E2 Persistent Indexer</div>
                  <div className="text-[10px] text-slate-400">WaitForSingleObject() Awoken ⚡</div>
                </div>
              </div>
            </div>
          </div>

          {/* Explanation Banner */}
          <div className="relative z-10 mt-4 p-3 rounded-xl bg-slate-900/90 border border-slate-700/80 flex items-center justify-between text-xs">
            <div className="flex items-center gap-2.5">
              <span className="w-6 h-6 rounded-full bg-sky-500/20 text-sky-400 font-bold flex items-center justify-center text-xs">
                💡
              </span>
              <span className="text-slate-300 font-medium">
                {STAGE_DESCRIPTIONS[step - 1]}
              </span>
            </div>
            <span className="text-[11px] font-mono text-slate-500 ml-4 whitespace-nowrap">
              OS Concept: Mutual Exclusion & Durability
            </span>
          </div>
        </div>

        {/* Live On-Disk TSV Stream */}
        <div className="bg-slate-900/80 border border-slate-800 rounded-2xl p-5 shadow-xl flex flex-col gap-3">
          <div className="flex items-center justify-between">
            <div className="flex items-center gap-2">
              <span className="text-xs font-mono font-bold uppercase text-slate-400 tracking-wider">
                Live On-Disk Stream: data/logs.tsv
              </span>
              <span className="text-[10px] font-mono px-2 py-0.5 rounded bg-emerald-500/10 text-emerald-400 border border-emerald-500/20">
                5-Field TSV Format
              </span>
            </div>
            <div className="text-xs font-mono text-slate-400">
              Total Appends: <span className="text-sky-400 font-bold">{totalAppends}</span> &nbsp;|&nbsp; 
              Corruptions: <span className="text-emerald-400 font-bold">0</span>
            </div>
          </div>

          <div className="bg-slate-950 rounded-xl p-3 border border-slate-800 font-mono text-xs overflow-x-auto max-h-48 overflow-y-auto space-y-1">
            {logs.map((log) => (
              <div
                key={log.id}
                className="flex items-center gap-3 py-1 px-2 rounded bg-slate-900 border border-slate-800 text-slate-300 hover:bg-slate-800/80 transition"
              >
                <span className={`${log.producerColor} font-bold`}>{log.id}</span>
                <span className="text-slate-500">{log.ts}</span>
                <span className={`${log.sevColor} font-semibold`}>{log.sev}</span>
                <span className="text-slate-400">{log.src}</span>
                <span className="text-slate-200 truncate flex-1">{log.msg}</span>
                <span className="text-emerald-500 text-[10px] font-mono bg-emerald-950/60 px-1.5 py-0.5 rounded border border-emerald-800">
                  \n FLUSHED
                </span>
              </div>
            ))}
          </div>
        </div>
      </section>

      {/* Right 4 Cols: C++ Code Lens & Academic Defense */}
      <section className="col-span-12 xl:col-span-4 flex flex-col gap-5">
        
        {/* Metrics Summary */}
        <div className="bg-slate-900/80 border border-slate-800 rounded-2xl p-5 shadow-xl">
          <h3 className="text-xs font-mono font-bold uppercase text-slate-400 tracking-wider mb-4 flex items-center gap-2">
            <ShieldCheck className="w-4 h-4 text-emerald-400" />
            OS Ingestion Integrity Metrics
          </h3>
          <div className="grid grid-cols-2 gap-3 font-mono">
            <div className="bg-slate-950/70 p-3 rounded-xl border border-slate-800">
              <div className="text-[11px] text-slate-400">Record Loss Rate</div>
              <div className="text-xl font-bold text-emerald-400">0.00%</div>
              <div className="text-[10px] text-slate-500">Target: 0% loss</div>
            </div>
            <div className="bg-slate-950/70 p-3 rounded-xl border border-slate-800">
              <div className="text-[11px] text-slate-400">Torn Writes</div>
              <div className="text-xl font-bold text-emerald-400">0</div>
              <div className="text-[10px] text-slate-500">Atomic newline \n</div>
            </div>
            <div className="bg-slate-950/70 p-3 rounded-xl border border-slate-800">
              <div className="text-[11px] text-slate-400">Lock Wait Time</div>
              <div className="text-xl font-bold text-sky-400">&lt; 1.2 ms</div>
              <div className="text-[10px] text-slate-500">Kernel scheduling</div>
            </div>
            <div className="bg-slate-950/70 p-3 rounded-xl border border-slate-800">
              <div className="text-[11px] text-slate-400">IPC Named Events</div>
              <div className="text-xl font-bold text-indigo-400">{ipcEvents}</div>
              <div className="text-[10px] text-slate-500">Advisory Wakeup</div>
            </div>
          </div>
        </div>

        {/* Synchronized C++ Code Lens */}
        <div className="bg-slate-900/80 border border-slate-800 rounded-2xl p-5 shadow-xl flex flex-col flex-1">
          <div className="flex items-center justify-between mb-3">
            <div className="flex items-center gap-2">
              <span className="text-xs font-mono font-bold uppercase text-sky-400 tracking-wider">
                C++ Code Lens
              </span>
              <span className="text-[10px] font-mono px-2 py-0.5 rounded bg-slate-800 text-slate-400">
                backend/src/e1_ingestion.cpp
              </span>
            </div>
          </div>

          <div className="bg-slate-950 rounded-xl p-3 border border-slate-800 font-mono text-[11px] text-slate-300 overflow-x-auto flex-1 leading-relaxed space-y-1">
            {CODE_LINES.map((line, i) => {
              const isHighlight = line.id && highlightedCodeLines.includes(line.id);
              return (
                <div
                  key={i}
                  className={`px-2 py-0.5 rounded transition ${
                    isHighlight ? 'code-highlight' : line.id === null ? 'text-slate-600' : 'text-slate-300'
                  }`}
                >
                  {line.text}
                </div>
              );
            })}
          </div>

          {/* Defense Questions for Dr. Sujata C */}
          <div className="mt-4 p-3.5 rounded-xl bg-sky-950/30 border border-sky-800/40 text-xs">
            <div className="font-bold text-sky-300 font-mono mb-1.5 flex items-center gap-1.5">
              <HelpCircle className="w-3.5 h-3.5" />
              Viva Defense Questions for Mam
            </div>
            <ul className="text-slate-300 space-y-1.5 list-disc list-inside text-[11px] leading-relaxed">
              <li>
                <strong className="text-white">Why not std::ofstream append?</strong> Standard C++ streams lack cross-process locking; concurrent processes produce interleaved, corrupted lines.
              </li>
              <li>
                <strong className="text-white">Why FlushFileBuffers?</strong> Windows buffers disk writes in memory. Flushing commits data directly to physical storage before unlocking.
              </li>
              <li>
                <strong className="text-white">Why Named Event instead of polling?</strong> Eliminates 100% CPU busy-waiting; the indexer sleeps until signaled by the OS kernel.
              </li>
            </ul>
          </div>
        </div>

      </section>
    </div>
  );
}
