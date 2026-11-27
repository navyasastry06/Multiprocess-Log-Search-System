import React, { useState, useEffect } from "react";
import { Terminal, Cpu, Database, Search, ShieldCheck, ArrowRight, Activity, CheckCircle2, Lock, Radio, HardDrive, Layers } from "lucide-react";

const ENGINES = [
  {
    id: "E1",
    name: "Concurrent Log Processing & Persistence",
    lead: "Navya Sastry THM",
    subject: "Operating Systems & Systems Programming",
    icon: Cpu,
    color: "sky",
    desc: "Orchestrates 2 to 50 concurrent producer processes, Win32 LockFileEx exclusive file locking, atomic EOF appends, FlushFileBuffers durability, and SetEvent IPC signaling."
  },
  {
    id: "E2",
    name: "Persistent Inverted Indexing Engine",
    lead: "K Sree Vaishnavi",
    subject: "Data Structures & Algorithms",
    icon: Database,
    color: "indigo",
    desc: "Tokenizes log streams into lexical terms, builds persistent posting lists, maintains Checkpoint V2 recovery metadata, and ensures atomic file replacement via MoveFileExA."
  },
  {
    id: "E3",
    name: "Indexed Query Retrieval Engine",
    lead: "Anish S Naik",
    subject: "DBMS & Algorithms",
    icon: Search,
    color: "amber",
    desc: "Resolves candidate record IDs through inverted index lookup, applying secondary filtering across severity categories and UTC timestamp ranges."
  },
  {
    id: "E4",
    name: "Network Query Service Engine",
    lead: "Gaurav P Mukkannavar",
    subject: "Computer Networks",
    icon: Activity,
    color: "emerald",
    desc: "Exposes HTTP API endpoints on port 8080, validating client query parameters and returning structured JSON search results."
  },
  {
    id: "E5",
    name: "Fault Recovery & Consistency Engine",
    lead: "Shared Team Responsibility",
    subject: "Systems Reliability",
    icon: ShieldCheck,
    color: "rose",
    desc: "Detects incomplete writes, truncates torn final records to the last clean newline, reconciles storage, and rebuilds corrupted index structures."
  }
];

export default function LandingPage({ onNavigate }) {
  const [typedCmd, setTypedCmd] = useState("");
  const fullCmd = 'logsearch search "error"';

  useEffect(() => {
    let i = 0;
    const timer = setInterval(() => {
      i++;
      setTypedCmd(fullCmd.slice(0, i));
      if (i >= fullCmd.length) clearInterval(timer);
    }, 45);
    return () => clearInterval(timer);
  }, []);

  return (
    <div className="min-h-screen bg-slate-950 text-slate-100 font-sans selection:bg-sky-500 selection:text-white flex flex-col">
      {/* Top Navbar */}
      <header className="border-b border-slate-800/80 bg-slate-900/90 backdrop-blur sticky top-0 z-50 px-6 py-3.5 flex items-center justify-between">
        <div className="flex items-center gap-3 cursor-pointer" onClick={() => onNavigate("landing")}>
          <div className="w-9 h-9 rounded-xl bg-gradient-to-tr from-sky-500 via-indigo-600 to-blue-400 p-0.5 flex items-center justify-center shadow-lg shadow-sky-500/20">
            <div className="w-full h-full bg-slate-950 rounded-[10px] flex items-center justify-center font-mono font-bold text-sky-400 text-sm">
              LS
            </div>
          </div>
          <div>
            <div className="font-bold text-white text-base tracking-tight flex items-center gap-2">
              LogScope
              <span className="text-[10px] font-mono px-2 py-0.5 rounded-full bg-sky-500/10 text-sky-400 border border-sky-500/30">
                Team 01
              </span>
            </div>
            <p className="text-[11px] text-slate-400">Multiprocess Log Search System</p>
          </div>
        </div>

        <nav className="flex items-center gap-3 sm:gap-6">
          <a href="#architecture" className="text-xs font-medium text-slate-300 hover:text-white transition hidden md:block">
            Architecture
          </a>
          <a href="#engines" className="text-xs font-medium text-slate-300 hover:text-white transition hidden md:block">
            Engines
          </a>
          <button
            onClick={() => onNavigate("simulator")}
            className="flex items-center gap-2 px-4 py-2 rounded-xl bg-sky-600 hover:bg-sky-500 text-white font-semibold text-xs shadow-lg shadow-sky-600/30 transition border border-sky-400/30"
          >
            <span>⚡ Live Simulator</span>
            <ArrowRight className="w-3.5 h-3.5" />
          </button>
          <button
            onClick={() => onNavigate("login")}
            className="px-3 py-1.5 rounded-lg text-xs font-medium text-slate-300 hover:text-white hover:bg-slate-800 transition"
          >
            Sign In
          </button>
        </nav>
      </header>

      {/* Hero Section */}
      <section className="relative overflow-hidden pt-12 pb-16 px-6 max-w-7xl mx-auto w-full flex-1 flex flex-col justify-center">
        {/* Subtle Background Glow */}
        <div className="absolute top-1/4 left-1/4 w-96 h-96 bg-sky-600/10 rounded-full blur-3xl pointer-events-none" />
        <div className="absolute top-1/3 right-1/4 w-96 h-96 bg-indigo-600/10 rounded-full blur-3xl pointer-events-none" />

        <div className="grid grid-cols-1 lg:grid-cols-12 gap-12 items-center">
          {/* Left Column: Headlines & Call to Action */}
          <div className="lg:col-span-7 flex flex-col items-start gap-6">
            <div className="inline-flex items-center gap-2 px-3 py-1 rounded-full bg-slate-900 border border-slate-700/80 text-xs font-mono text-sky-400 shadow-inner">
              <span className="w-2 h-2 rounded-full bg-emerald-400 animate-pulse" />
              <span>MULTIPROCESS LOG SEARCH SYSTEM — TEAM 01</span>
            </div>

            <h1 className="text-4xl sm:text-5xl lg:text-6xl font-extrabold tracking-tight text-white leading-[1.12]">
              Search Logs. <br />
              <span className="bg-gradient-to-r from-sky-400 via-blue-400 to-indigo-400 bg-clip-text text-transparent">
                Simulate Real Backend OS Concurrency.
              </span>
            </h1>

            <p className="text-base sm:text-lg text-slate-300 leading-relaxed max-w-xl font-normal">
              A high-performance C++17 log engine designed for concurrent ingestion across 2 to 50 independent processes,
              Win32 kernel file locking, persistent inverted indexing, and microsecond query retrieval.
            </p>

            <div className="flex flex-wrap items-center gap-4 pt-2">
              <button
                onClick={() => onNavigate("simulator")}
                className="flex items-center gap-2.5 px-6 py-3.5 rounded-xl bg-gradient-to-r from-sky-500 to-blue-600 hover:from-sky-400 hover:to-blue-500 text-white font-bold text-sm shadow-xl shadow-sky-600/30 transition transform hover:-translate-y-0.5"
              >
                <span>⚡ Launch Live Simulator</span>
                <ArrowRight className="w-4 h-4" />
              </button>

              <button
                onClick={() => onNavigate("login")}
                className="px-5 py-3.5 rounded-xl bg-slate-900 hover:bg-slate-800 text-slate-200 hover:text-white font-semibold text-sm border border-slate-700 transition"
              >
                Sign In
              </button>

              <a href="#architecture" className="text-xs font-semibold text-slate-400 hover:text-sky-400 transition ml-2">
                Explore Architecture ↓
              </a>
            </div>

            {/* Subtitle / Evaluator note */}
            <div className="pt-4 border-t border-slate-800/80 text-xs text-slate-400 flex flex-wrap items-center gap-3">
              <span>Project Guide: <strong className="text-slate-200">Dr. Sujata C</strong></span>
              <span>•</span>
              <span>E1: <strong className="text-sky-400">Navya Sastry</strong> (OS)</span>
              <span>•</span>
              <span>E2: <strong className="text-indigo-400">Sree Vaishnavi</strong> (DSA)</span>
            </div>
          </div>

          {/* Right Column: Live Terminal Visual & Metrics */}
          <div className="lg:col-span-5 flex flex-col gap-4">
            <div className="rounded-2xl border border-slate-800 bg-slate-900/95 shadow-2xl p-5 font-mono text-xs overflow-hidden backdrop-blur">
              {/* Terminal Header */}
              <div className="flex items-center justify-between pb-3 mb-3 border-b border-slate-800">
                <div className="flex items-center gap-2">
                  <span className="w-3 h-3 rounded-full bg-rose-500/80" />
                  <span className="w-3 h-3 rounded-full bg-amber-500/80" />
                  <span className="w-3 h-3 rounded-full bg-emerald-500/80" />
                  <span className="text-slate-400 text-[11px] ml-2">logsearch.exe — terminal audit</span>
                </div>
                <span className="text-[10px] px-2 py-0.5 rounded bg-sky-500/10 text-sky-400 border border-sky-500/30 font-semibold">
                  C++17 Ninja
                </span>
              </div>

              {/* Terminal Body */}
              <div className="space-y-2.5 text-[11px]">
                <p className="text-slate-500">{"// Testing 50 concurrent OS processes"}</p>
                <p className="text-slate-200 flex items-center gap-1.5">
                  <span className="text-sky-400 font-bold">$</span>
                  <span>{typedCmd}</span>
                  <span className="w-1.5 h-3 bg-sky-400 inline-block animate-pulse" />
                </p>

                <div className="p-3 rounded-xl bg-slate-950/80 border border-slate-800 space-y-1.5 mt-3">
                  <div className="flex items-center gap-1.5 text-emerald-400 font-semibold">
                    <CheckCircle2 className="w-3.5 h-3.5" />
                    <span>50 Concurrent Producers Synchronized</span>
                  </div>
                  <div className="flex justify-between text-slate-300">
                    <span className="text-slate-400">Records Persisted:</span>
                    <span className="font-bold text-white">50,000 records</span>
                  </div>
                  <div className="flex justify-between text-slate-300">
                    <span className="text-slate-400">Ingestion Speed:</span>
                    <span className="font-bold text-sky-400">1,462 records / sec</span>
                  </div>
                  <div className="flex justify-between text-slate-300">
                    <span className="text-slate-400">Data Integrity:</span>
                    <span className="font-bold text-emerald-400">0 torn writes • 0 dropped lines</span>
                  </div>
                  <div className="flex justify-between text-slate-300">
                    <span className="text-slate-400">Win32 Locks:</span>
                    <span className="font-bold text-indigo-300">LockFileEx / FlushFileBuffers</span>
                  </div>
                </div>

                <p className="text-[10px] text-slate-500 pt-1">
                  {"// Reactive IPC signaling active (Local\\LogSearch_NewRecords_Event)"}
                </p>
              </div>
            </div>

            {/* High-Level Feature Badges */}
            <div className="grid grid-cols-2 gap-3">
              <div
                onClick={() => onNavigate("simulator")}
                className="p-3.5 rounded-xl border border-slate-800 bg-slate-900/60 hover:bg-slate-900 hover:border-sky-500/40 cursor-pointer transition flex items-center gap-3"
              >
                <div className="w-8 h-8 rounded-lg bg-sky-500/10 border border-sky-500/20 flex items-center justify-center text-sky-400">
                  <Lock className="w-4 h-4" />
                </div>
                <div>
                  <div className="text-xs font-bold text-white">E1: OS Locking</div>
                  <div className="text-[10px] text-slate-400">Win32 LockFileEx & IPC</div>
                </div>
              </div>

              <div
                onClick={() => onNavigate("simulator")}
                className="p-3.5 rounded-xl border border-slate-800 bg-slate-900/60 hover:bg-slate-900 hover:border-indigo-500/40 cursor-pointer transition flex items-center gap-3"
              >
                <div className="w-8 h-8 rounded-lg bg-indigo-500/10 border border-indigo-500/20 flex items-center justify-center text-indigo-400">
                  <Database className="w-4 h-4" />
                </div>
                <div>
                  <div className="text-xs font-bold text-white">E2: Inverted Index</div>
                  <div className="text-[10px] text-slate-400">Checkpoint V2 Recovery</div>
                </div>
              </div>
            </div>
          </div>
        </div>
      </section>

      {/* Core Architecture Section */}
      <section id="architecture" className="border-t border-slate-800/80 bg-slate-900/40 py-16 px-6">
        <div className="max-w-7xl mx-auto">
          <div className="text-center max-w-2xl mx-auto mb-12">
            <span className="text-xs font-mono font-bold uppercase text-sky-400 tracking-wider">
              System Architecture
            </span>
            <h2 className="text-2xl sm:text-3xl font-bold text-white mt-2">
              Built on First-Principles Systems Engineering
            </h2>
            <p className="text-xs sm:text-sm text-slate-400 mt-2">
              Every engine models core Operating Systems and Data Structures concepts with full mathematical verification.
            </p>
          </div>

          <div className="grid grid-cols-1 md:grid-cols-3 gap-6">
            <div className="p-6 rounded-2xl border border-slate-800 bg-slate-900/60 hover:border-slate-700 transition flex flex-col gap-3">
              <div className="w-10 h-10 rounded-xl bg-sky-500/10 border border-sky-500/20 flex items-center justify-center text-sky-400">
                <Lock className="w-5 h-5" />
              </div>
              <h3 className="text-base font-bold text-white">Mutual Exclusion at Kernel Level</h3>
              <p className="text-xs text-slate-300 leading-relaxed">
                Processes have separate virtual address spaces. Instead of in-memory mutexes, E1 uses Windows Win32 <code className="text-sky-400 font-mono">LockFileEx</code> exclusive locks with atomic <code className="text-sky-400 font-mono">SetFilePointerEx</code> appends.
              </p>
            </div>

            <div className="p-6 rounded-2xl border border-slate-800 bg-slate-900/60 hover:border-slate-700 transition flex flex-col gap-3">
              <div className="w-10 h-10 rounded-xl bg-indigo-500/10 border border-indigo-500/20 flex items-center justify-center text-indigo-400">
                <Radio className="w-5 h-5" />
              </div>
              <h3 className="text-base font-bold text-white">Reactive IPC Signaling</h3>
              <p className="text-xs text-slate-300 leading-relaxed">
                Rather than wasting CPU cycles polling in an infinite loop, E1 wakes up E2 through a Win32 Named Event (<code className="text-indigo-400 font-mono">SetEvent</code> / <code className="text-indigo-400 font-mono">WaitForSingleObject</code>).
              </p>
            </div>

            <div className="p-6 rounded-2xl border border-slate-800 bg-slate-900/60 hover:border-slate-700 transition flex flex-col gap-3">
              <div className="w-10 h-10 rounded-xl bg-emerald-500/10 border border-emerald-500/20 flex items-center justify-center text-emerald-400">
                <HardDrive className="w-5 h-5" />
              </div>
              <h3 className="text-base font-bold text-white">Crash-Resilient Durability</h3>
              <p className="text-xs text-slate-300 leading-relaxed">
                Every record write commits from dirty OS cache pages to physical NVMe/HDD storage with <code className="text-emerald-400 font-mono">FlushFileBuffers</code> before releasing locks, preventing lost writes on crashes.
              </p>
            </div>
          </div>
        </div>
      </section>

      {/* Engine Team Map Section */}
      <section id="engines" className="border-t border-slate-800/80 py-16 px-6">
        <div className="max-w-7xl mx-auto">
          <div className="text-center max-w-2xl mx-auto mb-12">
            <span className="text-xs font-mono font-bold uppercase text-sky-400 tracking-wider">
              Team 01 Engine Distribution
            </span>
            <h2 className="text-2xl sm:text-3xl font-bold text-white mt-2">
              Five Engines. One Cohesive System.
            </h2>
            <p className="text-xs sm:text-sm text-slate-400 mt-2">
              Under the guidance of <strong className="text-white">Dr. Sujata C</strong>.
            </p>
          </div>

          <div className="grid grid-cols-1 md:grid-cols-2 lg:grid-cols-3 gap-6">
            {ENGINES.map((eng) => {
              const Icon = eng.icon;
              return (
                <div
                  key={eng.id}
                  onClick={() => onNavigate("simulator")}
                  className="p-6 rounded-2xl border border-slate-800 bg-slate-900/50 hover:bg-slate-900 hover:border-sky-500/30 transition cursor-pointer flex flex-col justify-between gap-4 group"
                >
                  <div className="space-y-3">
                    <div className="flex items-center justify-between">
                      <span className="text-xs font-mono font-bold px-2.5 py-1 rounded-lg bg-sky-500/10 text-sky-400 border border-sky-500/20">
                        {eng.id}
                      </span>
                      <Icon className="w-4 h-4 text-slate-400 group-hover:text-sky-400 transition" />
                    </div>
                    <div>
                      <h4 className="text-sm font-bold text-white group-hover:text-sky-300 transition">
                        {eng.name}
                      </h4>
                      <p className="text-xs font-medium text-sky-400 mt-0.5">
                        {eng.lead}
                      </p>
                      <p className="text-[11px] text-slate-400 font-mono">
                        {eng.subject}
                      </p>
                    </div>
                    <p className="text-xs text-slate-300 leading-relaxed">
                      {eng.desc}
                    </p>
                  </div>

                  <div className="flex items-center gap-1.5 text-xs font-semibold text-sky-400 pt-2 border-t border-slate-800/80">
                    <span>Inspect in Simulator</span>
                    <ArrowRight className="w-3.5 h-3.5 group-hover:translate-x-1 transition" />
                  </div>
                </div>
              );
            })}
          </div>
        </div>
      </section>

      {/* Footer */}
      <footer className="border-t border-slate-800/80 bg-slate-900/80 py-8 px-6 text-xs text-slate-400">
        <div className="max-w-7xl mx-auto flex flex-col sm:flex-row items-center justify-between gap-4">
          <div className="flex items-center gap-2">
            <span className="font-bold text-white">LogScope</span>
            <span>• Multiprocess Search Engine with Persistent Index</span>
          </div>
          <div className="flex items-center gap-4">
            <button
              onClick={() => onNavigate("simulator")}
              className="text-sky-400 hover:text-sky-300 font-semibold"
            >
              Launch Simulator
            </button>
            <span>•</span>
            <button
              onClick={() => onNavigate("login")}
              className="text-slate-300 hover:text-white"
            >
              Sign In
            </button>
          </div>
        </div>
      </footer>
    </div>
  );
}
