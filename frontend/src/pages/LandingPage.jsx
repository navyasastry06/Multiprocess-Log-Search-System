import React, { useState, useEffect } from "react";
import { motion, useMotionValue, useSpring, useTransform } from "framer-motion";
import {
  Terminal, Cpu, Database, ShieldCheck, ArrowRight, Activity, CheckCircle2,
  Lock, Radio, HardDrive, Layers, Sparkles, ChevronRight, Play, Server, Zap, RefreshCw
} from "lucide-react";

// Interactive 3D mouse-tilt card physics from Awwwards motion recipes
function TiltCard({ children, className = "" }) {
  const x = useMotionValue(0);
  const y = useMotionValue(0);
  const rotateX = useSpring(useTransform(y, [-120, 120], [8, -8]), { damping: 25, stiffness: 200 });
  const rotateY = useSpring(useTransform(x, [-120, 120], [-8, 8]), { damping: 25, stiffness: 200 });

  function onMove(e) {
    const r = e.currentTarget.getBoundingClientRect();
    x.set(e.clientX - r.left - r.width / 2);
    y.set(e.clientY - r.top - r.height / 2);
  }
  function onLeave() {
    x.set(0);
    y.set(0);
  }

  return (
    <motion.div
      onMouseMove={onMove}
      onMouseLeave={onLeave}
      style={{ rotateX, rotateY, transformPerspective: 1200 }}
      className={`will-change-transform ${className}`}
    >
      {children}
    </motion.div>
  );
}

const ENGINES = [
  {
    id: "E1",
    name: "Concurrent Log Ingestion & Persistence",
    lead: "Navya Sastry THM",
    subject: "Operating Systems & Systems Programming",
    icon: Cpu,
    accent: "from-sky-500 to-cyan-400",
    borderGlow: "group-hover:border-sky-500/50",
    tag: "OS Kernel Lock",
    desc: "Orchestrates 2 to 50 concurrent producer processes, Win32 LockFileEx exclusive file locking, atomic EOF appends, FlushFileBuffers durability, and SetEvent IPC signaling."
  },
  {
    id: "E2",
    name: "Persistent Inverted Indexing Engine",
    lead: "K Sree Vaishnavi",
    subject: "Data Structures & Algorithms",
    icon: Database,
    accent: "from-indigo-500 to-blue-400",
    borderGlow: "group-hover:border-indigo-500/50",
    tag: "Checkpoint V2",
    desc: "Tokenizes log streams into lexical terms, builds persistent posting lists, maintains Checkpoint V2 recovery metadata, and ensures atomic file replacement via MoveFileExA."
  },
  {
    id: "E3",
    name: "Indexed Query Retrieval Engine",
    lead: "Anish S Naik",
    subject: "DBMS & Algorithms",
    icon: Layers,
    accent: "from-amber-500 to-orange-400",
    borderGlow: "group-hover:border-amber-500/50",
    tag: "O(log |Σ|) Search",
    desc: "Resolves candidate record IDs through inverted index lookup, applying secondary filtering across normalized severity categories and UTC timestamp ranges."
  },
  {
    id: "E4",
    name: "Network Query Service Engine",
    lead: "Gaurav P Mukkannavar",
    subject: "Computer Networks",
    icon: Activity,
    accent: "from-emerald-500 to-teal-400",
    borderGlow: "group-hover:border-emerald-500/50",
    tag: "HTTP / REST API",
    desc: "Exposes HTTP API endpoints on port 8080, validating client query parameters, and serializing query matching records into structured JSON responses."
  },
  {
    id: "E5",
    name: "Fault Recovery & Consistency Engine",
    lead: "Shared Team Responsibility",
    subject: "Systems Reliability",
    icon: ShieldCheck,
    accent: "from-rose-500 to-pink-400",
    borderGlow: "group-hover:border-rose-500/50",
    tag: "Atomic Recovery",
    desc: "Detects incomplete writes, truncates torn final records to the last clean newline, reconciles storage against PostgreSQL, and rebuilds corrupted index structures."
  }
];

export default function LandingPage({ onNavigate }) {
  const [typedCmd, setTypedCmd] = useState("");
  const fullCmd = 'logsearch.exe produce logs.tsv 1000 1';

  // Real-time simulated active producer tick for the hero terminal
  const [activeProducerTick, setActiveProducerTick] = useState(1);

  useEffect(() => {
    let i = 0;
    const timer = setInterval(() => {
      i++;
      setTypedCmd(fullCmd.slice(0, i));
      if (i >= fullCmd.length) clearInterval(timer);
    }, 45);
    return () => clearInterval(timer);
  }, []);

  useEffect(() => {
    const tickTimer = setInterval(() => {
      setActiveProducerTick(prev => (prev % 50) + 1);
    }, 1200);
    return () => clearInterval(tickTimer);
  }, []);

  // Motion orchestration variants (Polish lens: custom easing [0.22, 1, 0.36, 1])
  const container = {
    hidden: { opacity: 0 },
    show: {
      opacity: 1,
      transition: { staggerChildren: 0.08, delayChildren: 0.1 }
    }
  };

  const item = {
    hidden: { opacity: 0, y: 24 },
    show: {
      opacity: 1,
      y: 0,
      transition: { duration: 0.65, ease: [0.22, 1, 0.36, 1] }
    }
  };

  return (
    <div className="min-h-screen bg-[#060913] text-slate-100 font-sans selection:bg-sky-500 selection:text-white flex flex-col relative overflow-hidden">
      {/* Ambient background mesh glow (Awwwards lighting technique) */}
      <div className="absolute top-0 left-1/2 -translate-x-1/2 w-[1200px] h-[550px] bg-gradient-to-b from-sky-500/15 via-indigo-600/10 to-transparent blur-[140px] pointer-events-none -z-10" />
      <div className="absolute top-[30%] -left-40 w-[600px] h-[600px] bg-blue-600/10 rounded-full blur-[160px] pointer-events-none -z-10" />
      <div className="absolute top-[60%] -right-40 w-[600px] h-[600px] bg-sky-600/10 rounded-full blur-[160px] pointer-events-none -z-10" />

      {/* Grid overlay texture */}
      <div
        className="absolute inset-0 bg-[linear-gradient(to_right,#ffffff05_1px,transparent_1px),linear-gradient(to_bottom,#ffffff05_1px,transparent_1px)] bg-[size:4rem_4rem] [mask-image:radial-gradient(ellipse_60%_50%_at_50%_0%,#000_70%,transparent_100%)] pointer-events-none -z-10"
      />

      {/* Top Navbar */}
      <header className="border-b border-white/[0.08] bg-[#060913]/80 backdrop-blur-xl sticky top-0 z-50 px-6 sm:px-10 py-4 flex items-center justify-between">
        <div
          className="flex items-center gap-3.5 cursor-pointer group"
          onClick={() => onNavigate("landing")}
        >
          <div className="w-10 h-10 rounded-xl bg-gradient-to-tr from-sky-500 via-cyan-400 to-indigo-500 p-0.5 flex items-center justify-center shadow-lg shadow-sky-500/25 group-hover:scale-105 transition-transform duration-300">
            <div className="w-full h-full bg-[#0a0f1d] rounded-[10px] flex items-center justify-center font-mono font-black text-sky-400 text-sm">
              LS
            </div>
          </div>
          <div>
            <div className="font-extrabold text-white text-base tracking-tight flex items-center gap-2">
              <span>LogScope</span>
              <span className="text-[10px] font-mono px-2 py-0.5 rounded-full bg-sky-500/15 text-sky-300 border border-sky-400/30">
                Team 01
              </span>
            </div>
            <p className="text-[11px] text-zinc-400 font-medium">Multiprocess Log Search System</p>
          </div>
        </div>

        <nav className="flex items-center gap-4 sm:gap-7">
          <a
            href="#architecture"
            className="text-xs font-semibold text-zinc-300 hover:text-white transition hidden md:block"
          >
            Architecture
          </a>
          <a
            href="#engines"
            className="text-xs font-semibold text-zinc-300 hover:text-white transition hidden md:block"
          >
            Engines
          </a>
          <button
            onClick={() => onNavigate("simulator")}
            className="flex items-center gap-2 px-4 sm:px-5 py-2.5 rounded-xl bg-gradient-to-r from-sky-500 to-blue-600 hover:from-sky-400 hover:to-blue-500 text-white font-bold text-xs shadow-lg shadow-sky-500/25 transition-all duration-300 transform hover:-translate-y-0.5 border border-sky-300/30"
          >
            <Sparkles className="w-3.5 h-3.5" />
            <span>Live Simulator</span>
            <ArrowRight className="w-3.5 h-3.5 ml-0.5" />
          </button>
          <button
            onClick={() => onNavigate("login")}
            className="px-3.5 py-2 rounded-xl text-xs font-semibold text-zinc-300 hover:text-white hover:bg-white/[0.05] transition border border-transparent hover:border-white/[0.08]"
          >
            Sign In
          </button>
        </nav>
      </header>

      {/* Hero Section */}
      <motion.section
        variants={container}
        initial="hidden"
        animate="show"
        className="pt-14 pb-20 px-6 sm:px-10 max-w-7xl mx-auto w-full flex-1 flex flex-col justify-center"
      >
        <div className="grid grid-cols-1 lg:grid-cols-12 gap-12 lg:gap-14 items-center">
          {/* Left Column: Headline and Call to Action */}
          <div className="lg:col-span-7 flex flex-col items-start gap-6">
            <motion.div
              variants={item}
              className="inline-flex items-center gap-2.5 px-3.5 py-1.5 rounded-full bg-slate-900/90 border border-sky-500/30 text-xs font-mono text-sky-300 shadow-[0_0_20px_rgba(14,165,233,0.15)]"
            >
              <span className="w-2 h-2 rounded-full bg-emerald-400 animate-pulse" />
              <span className="font-semibold tracking-wide">C++17 MULTIPROCESS SEARCH ARCHITECTURE</span>
            </motion.div>

            <motion.h1
              variants={item}
              className="text-4xl sm:text-6xl lg:text-7xl font-black tracking-tight text-white leading-[1.08]"
            >
              Search Logs. <br />
              <span className="bg-gradient-to-r from-sky-400 via-cyan-300 to-indigo-400 bg-clip-text text-transparent drop-shadow-[0_0_35px_rgba(56,189,248,0.3)]">
                Simulate Real OS Concurrency.
              </span>
            </motion.h1>

            <motion.p
              variants={item}
              className="text-base sm:text-lg text-zinc-300 leading-relaxed max-w-2xl font-normal"
            >
              A high-performance C++17 log engine designed for concurrent ingestion across <strong className="text-white font-semibold">2 to 50 independent processes</strong>,
              Win32 kernel file locking (<code className="text-sky-300 font-mono text-sm bg-sky-950/60 px-1.5 py-0.5 rounded border border-sky-800/40">LockFileEx</code>),
              durable disk flushing (<code className="text-sky-300 font-mono text-sm bg-sky-950/60 px-1.5 py-0.5 rounded border border-sky-800/40">FlushFileBuffers</code>),
              and persistent inverted indexing with microsecond query retrieval.
            </motion.p>

            <motion.div
              variants={item}
              className="flex flex-wrap items-center gap-4 pt-3"
            >
              <button
                onClick={() => onNavigate("simulator")}
                className="group flex items-center gap-3 px-7 py-4 rounded-xl bg-gradient-to-r from-sky-500 via-blue-600 to-indigo-600 hover:from-sky-400 hover:via-blue-500 hover:to-indigo-500 text-white font-extrabold text-sm shadow-[0_0_30px_rgba(14,165,233,0.4)] transition-all duration-300 transform hover:-translate-y-0.5 border border-sky-300/40"
              >
                <Zap className="w-4 h-4 fill-current text-sky-200" />
                <span>Launch Interactive Simulator</span>
                <ArrowRight className="w-4 h-4 group-hover:translate-x-1 transition-transform" />
              </button>

              <button
                onClick={() => onNavigate("login")}
                className="px-6 py-4 rounded-xl bg-slate-900/90 hover:bg-slate-800 text-zinc-200 hover:text-white font-bold text-sm border border-white/[0.12] hover:border-sky-500/40 transition shadow-lg"
              >
                Developer Login
              </button>

              <a
                href="#architecture"
                className="text-xs font-bold text-zinc-400 hover:text-sky-300 transition ml-2 flex items-center gap-1"
              >
                <span>View Architecture</span>
                <span>↓</span>
              </a>
            </motion.div>

            {/* Evaluator & Academic Credit Strip */}
            <motion.div
              variants={item}
              className="pt-6 border-t border-white/[0.08] text-xs text-zinc-400 flex flex-wrap items-center gap-3 font-medium"
            >
              <span>Project Guide: <strong className="text-white">Dr. Sujata C</strong></span>
              <span className="text-zinc-600">•</span>
              <span>E1: <strong className="text-sky-400">Navya Sastry THM</strong> (OS Lead)</span>
              <span className="text-zinc-600">•</span>
              <span>E2: <strong className="text-indigo-400">K Sree Vaishnavi</strong> (DSA Lead)</span>
            </motion.div>
          </div>

          {/* Right Column: Sleek 3D Tilt Terminal Card */}
          <motion.div variants={item} className="lg:col-span-5 flex flex-col gap-4">
            <TiltCard className="rounded-3xl border border-white/[0.12] bg-[#0c1222]/90 shadow-[0_20px_60px_-15px_rgba(0,0,0,0.7)] p-6 font-mono text-xs backdrop-blur-xl relative group">
              {/* Top ambient card glow */}
              <div className="absolute top-0 right-0 w-48 h-48 bg-sky-500/10 rounded-full blur-2xl pointer-events-none" />

              {/* Terminal Window Header */}
              <div className="flex items-center justify-between pb-3.5 mb-3.5 border-b border-white/[0.08]">
                <div className="flex items-center gap-2.5">
                  <span className="w-3 h-3 rounded-full bg-rose-500/80 shadow-sm shadow-rose-500/50" />
                  <span className="w-3 h-3 rounded-full bg-amber-500/80 shadow-sm shadow-amber-500/50" />
                  <span className="w-3 h-3 rounded-full bg-emerald-500/80 shadow-sm shadow-emerald-500/50" />
                  <span className="text-zinc-400 text-[11px] ml-2 font-medium tracking-wide">
                    logsearch.exe — terminal audit
                  </span>
                </div>
                <span className="text-[10px] px-2.5 py-0.5 rounded-full bg-sky-500/15 text-sky-300 border border-sky-400/30 font-bold">
                  Win32 Native
                </span>
              </div>

              {/* Terminal Body */}
              <div className="space-y-3 text-[11px]">
                <p className="text-zinc-500">{"// Stress test: 50 concurrent OS processes"}</p>
                <div className="p-2.5 rounded-xl bg-[#060913] border border-white/[0.06] flex items-center justify-between">
                  <div className="flex items-center gap-2">
                    <span className="text-sky-400 font-black">$</span>
                    <span className="text-zinc-100 font-semibold">{typedCmd}</span>
                    <span className="w-1.5 h-3 bg-sky-400 inline-block animate-pulse" />
                  </div>
                  <span className="text-[10px] text-emerald-400 font-bold">EXIT: 0</span>
                </div>

                <div className="p-4 rounded-2xl bg-[#060913]/90 border border-white/[0.08] space-y-2 mt-3 shadow-inner">
                  <div className="flex items-center gap-2 text-emerald-400 font-bold text-xs pb-1.5 border-b border-white/[0.06]">
                    <CheckCircle2 className="w-4 h-4 text-emerald-400" />
                    <span>50 Concurrent Producers Synchronized</span>
                  </div>

                  <div className="flex justify-between items-center text-zinc-300 pt-1">
                    <span className="text-zinc-400">Total Persisted:</span>
                    <span className="font-bold text-white text-xs">50,000 records</span>
                  </div>

                  <div className="flex justify-between items-center text-zinc-300">
                    <span className="text-zinc-400">Ingestion Throughput:</span>
                    <span className="font-extrabold text-sky-400 text-xs">1,462 records / sec</span>
                  </div>

                  <div className="flex justify-between items-center text-zinc-300">
                    <span className="text-zinc-400">Data Integrity:</span>
                    <span className="font-bold text-emerald-400 text-xs">0 torn writes • 0 dropped lines</span>
                  </div>

                  <div className="flex justify-between items-center text-zinc-300">
                    <span className="text-zinc-400">Active Lock Holder:</span>
                    <span className="font-bold text-amber-300 text-xs">Producer #{activeProducerTick} (Exclusive)</span>
                  </div>

                  <div className="flex justify-between items-center text-zinc-300">
                    <span className="text-zinc-400">Durability Guarantee:</span>
                    <span className="font-bold text-indigo-300 text-xs">FlushFileBuffers (Physical NVMe)</span>
                  </div>
                </div>

                <div className="flex items-center justify-between text-[10px] text-zinc-400 pt-1">
                  <span>IPC Bus: <strong className="text-sky-300">Local\LogSearch_NewRecords_Event</strong></span>
                  <span className="text-emerald-400 flex items-center gap-1">
                    <span className="w-1.5 h-1.5 rounded-full bg-emerald-400 animate-ping" />
                    Live Pulse
                  </span>
                </div>
              </div>
            </TiltCard>

            {/* Quick-Access Engine Pills (Below terminal, cleanly separated) */}
            <div className="grid grid-cols-2 gap-3 pt-1">
              <div
                onClick={() => onNavigate("simulator")}
                className="p-4 rounded-2xl border border-white/[0.08] bg-[#0c1222]/60 hover:bg-[#0c1222] hover:border-sky-500/50 cursor-pointer transition-all duration-300 flex items-center gap-3.5 group shadow-lg"
              >
                <div className="w-9 h-9 rounded-xl bg-sky-500/10 border border-sky-500/25 flex items-center justify-center text-sky-400 group-hover:scale-110 transition-transform">
                  <Lock className="w-4 h-4" />
                </div>
                <div>
                  <div className="text-xs font-bold text-white group-hover:text-sky-300 transition">E1: Concurrency</div>
                  <div className="text-[10px] text-zinc-400 font-mono">Win32 LockFileEx</div>
                </div>
              </div>

              <div
                onClick={() => onNavigate("simulator")}
                className="p-4 rounded-2xl border border-white/[0.08] bg-[#0c1222]/60 hover:bg-[#0c1222] hover:border-indigo-500/50 cursor-pointer transition-all duration-300 flex items-center gap-3.5 group shadow-lg"
              >
                <div className="w-9 h-9 rounded-xl bg-indigo-500/10 border border-indigo-500/25 flex items-center justify-center text-indigo-400 group-hover:scale-110 transition-transform">
                  <Database className="w-4 h-4" />
                </div>
                <div>
                  <div className="text-xs font-bold text-white group-hover:text-indigo-300 transition">E2: Inverted Index</div>
                  <div className="text-[10px] text-zinc-400 font-mono">Checkpoint V2 State</div>
                </div>
              </div>
            </div>
          </motion.div>
        </div>
      </motion.section>

      {/* Bento Grid Architecture Section (Awwwards Showcase Feature) */}
      <section id="architecture" className="border-t border-white/[0.08] bg-[#080d19]/60 py-20 px-6 sm:px-10 relative">
        <div className="max-w-7xl mx-auto">
          <div className="text-center max-w-2xl mx-auto mb-14">
            <span className="text-xs font-mono font-bold uppercase text-sky-400 tracking-wider px-3 py-1 rounded-full bg-sky-500/10 border border-sky-500/20">
              System Engineering Architecture
            </span>
            <h2 className="text-3xl sm:text-4xl font-extrabold text-white mt-3 tracking-tight">
              First-Principles Systems Engineering
            </h2>
            <p className="text-sm text-zinc-300 mt-2.5 font-normal leading-relaxed">
              Every engine models core Operating Systems, Distributed Systems, and Data Structures principles.
            </p>
          </div>

          <div className="grid grid-cols-1 md:grid-cols-3 gap-6">
            <TiltCard className="p-7 rounded-3xl border border-white/[0.08] bg-[#0b1120]/80 hover:border-sky-500/40 transition-all duration-300 flex flex-col gap-4 shadow-xl">
              <div className="w-12 h-12 rounded-2xl bg-sky-500/15 border border-sky-400/30 flex items-center justify-center text-sky-400">
                <Lock className="w-6 h-6" />
              </div>
              <div>
                <span className="text-[10px] font-mono font-bold text-sky-400 uppercase tracking-widest">
                  Operating Systems
                </span>
                <h3 className="text-lg font-bold text-white mt-1">
                  Kernel-Level Mutual Exclusion
                </h3>
              </div>
              <p className="text-xs text-zinc-300 leading-relaxed font-normal">
                Processes have completely isolated virtual memory spaces. Instead of in-memory mutexes, E1 uses Windows Win32 <code className="text-sky-300 font-mono bg-sky-950/60 px-1 py-0.5 rounded">LockFileEx</code> exclusive locking and atomic <code className="text-sky-300 font-mono bg-sky-950/60 px-1 py-0.5 rounded">SetFilePointerEx</code> appends to prevent race conditions.
              </p>
            </TiltCard>

            <TiltCard className="p-7 rounded-3xl border border-white/[0.08] bg-[#0b1120]/80 hover:border-indigo-500/40 transition-all duration-300 flex flex-col gap-4 shadow-xl">
              <div className="w-12 h-12 rounded-2xl bg-indigo-500/15 border border-indigo-400/30 flex items-center justify-center text-indigo-400">
                <Radio className="w-6 h-6" />
              </div>
              <div>
                <span className="text-[10px] font-mono font-bold text-indigo-400 uppercase tracking-widest">
                  Inter-Process Communication
                </span>
                <h3 className="text-lg font-bold text-white mt-1">
                  Event-Driven Signaling (Zero CPU Polling)
                </h3>
              </div>
              <p className="text-xs text-zinc-300 leading-relaxed font-normal">
                Rather than burning CPU cycles in an infinite <code className="text-indigo-300 font-mono bg-indigo-950/60 px-1 py-0.5 rounded">while (true) sleep()</code> loop, E1 broadcasts an event via <code className="text-indigo-300 font-mono bg-indigo-950/60 px-1 py-0.5 rounded">SetEvent</code>, reactively waking E2's <code className="text-indigo-300 font-mono bg-indigo-950/60 px-1 py-0.5 rounded">WaitForSingleObject</code> instantly.
              </p>
            </TiltCard>

            <TiltCard className="p-7 rounded-3xl border border-white/[0.08] bg-[#0b1120]/80 hover:border-emerald-500/40 transition-all duration-300 flex flex-col gap-4 shadow-xl">
              <div className="w-12 h-12 rounded-2xl bg-emerald-500/15 border border-emerald-400/30 flex items-center justify-center text-emerald-400">
                <HardDrive className="w-6 h-6" />
              </div>
              <div>
                <span className="text-[10px] font-mono font-bold text-emerald-400 uppercase tracking-widest">
                  Storage & Durability
                </span>
                <h3 className="text-lg font-bold text-white mt-1">
                  Physical Disk Flush Guarantee
                </h3>
              </div>
              <p className="text-xs text-zinc-300 leading-relaxed font-normal">
                Before releasing the lock, E1 invokes <code className="text-emerald-300 font-mono bg-emerald-950/60 px-1 py-0.5 rounded">FlushFileBuffers</code> (Windows equivalent of POSIX <code className="text-emerald-300 font-mono bg-emerald-950/60 px-1 py-0.5 rounded">fsync</code>) to guarantee writes survive unexpected power cuts or sudden process terminations.
              </p>
            </TiltCard>
          </div>
        </div>
      </section>

      {/* Engine Team Map Section */}
      <section id="engines" className="border-t border-white/[0.08] py-20 px-6 sm:px-10">
        <div className="max-w-7xl mx-auto">
          <div className="text-center max-w-2xl mx-auto mb-14">
            <span className="text-xs font-mono font-bold uppercase text-sky-400 tracking-wider px-3 py-1 rounded-full bg-sky-500/10 border border-sky-500/20">
              Team 01 Engine Distribution
            </span>
            <h2 className="text-3xl sm:text-4xl font-extrabold text-white mt-3 tracking-tight">
              Five Cooperating Engines
            </h2>
            <p className="text-sm text-zinc-300 mt-2.5 font-normal">
              Developed under the academic guidance of <strong className="text-white">Dr. Sujata C</strong>.
            </p>
          </div>

          <div className="grid grid-cols-1 md:grid-cols-2 lg:grid-cols-3 gap-6">
            {ENGINES.map((eng) => {
              const Icon = eng.icon;
              return (
                <div
                  key={eng.id}
                  onClick={() => onNavigate("simulator")}
                  className={`p-7 rounded-3xl border border-white/[0.08] bg-[#0c1222]/70 hover:bg-[#0c1222] ${eng.borderGlow} transition-all duration-300 cursor-pointer flex flex-col justify-between gap-5 group shadow-lg hover:-translate-y-1`}
                >
                  <div className="space-y-3.5">
                    <div className="flex items-center justify-between">
                      <span className="text-xs font-mono font-black px-3 py-1 rounded-lg bg-white/[0.06] text-white border border-white/[0.1]">
                        {eng.id}
                      </span>
                      <span className="text-[10px] font-mono px-2 py-0.5 rounded-full bg-sky-500/10 text-sky-300 border border-sky-500/20">
                        {eng.tag}
                      </span>
                    </div>

                    <div>
                      <h4 className="text-base font-extrabold text-white group-hover:text-sky-300 transition">
                        {eng.name}
                      </h4>
                      <p className="text-xs font-bold text-sky-400 mt-1">
                        {eng.lead}
                      </p>
                      <p className="text-[11px] text-zinc-400 font-mono mt-0.5">
                        {eng.subject}
                      </p>
                    </div>

                    <p className="text-xs text-zinc-300 leading-relaxed font-normal">
                      {eng.desc}
                    </p>
                  </div>

                  <div className="flex items-center justify-between pt-3 border-t border-white/[0.06] text-xs font-semibold text-sky-400">
                    <span>Inspect in Simulator</span>
                    <ArrowRight className="w-4 h-4 group-hover:translate-x-1 transition-transform" />
                  </div>
                </div>
              );
            })}
          </div>
        </div>
      </section>

      {/* Footer */}
      <footer className="border-t border-white/[0.08] bg-[#050810] py-8 px-6 sm:px-10 text-xs text-zinc-400">
        <div className="max-w-7xl mx-auto flex flex-col sm:flex-row items-center justify-between gap-4">
          <div className="flex items-center gap-2">
            <span className="font-extrabold text-white">LogScope</span>
            <span>• Multiprocess Search Engine with Persistent Index (Team 01)</span>
          </div>

          <div className="flex items-center gap-4">
            <button
              onClick={() => onNavigate("simulator")}
              className="text-sky-400 hover:text-sky-300 font-bold transition flex items-center gap-1.5"
            >
              <span>Launch Simulator</span>
              <ArrowRight className="w-3.5 h-3.5" />
            </button>
            <span className="text-zinc-600">•</span>
            <button
              onClick={() => onNavigate("login")}
              className="text-zinc-300 hover:text-white transition"
            >
              Sign In
            </button>
          </div>
        </div>
      </footer>
    </div>
  );
}
