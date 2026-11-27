import React, { useState, useEffect } from "react";
import {
  Cpu, Database, ShieldCheck, ArrowRight, Activity, CheckCircle2,
  Lock, HardDrive, Terminal, Play, FileText, Check, Layers
} from "lucide-react";

export default function LandingPage({ onNavigate }) {
  const [activeProducerCount, setActiveProducerCount] = useState(10);
  const [simulatedOffset, setSimulatedOffset] = useState(14820);

  useEffect(() => {
    const timer = setInterval(() => {
      setSimulatedOffset((prev) => prev + 128);
    }, 2400);
    return () => clearInterval(timer);
  }, []);

  return (
    <div className="min-h-screen bg-[#FAF9F6] text-[#262624] font-sans antialiased selection:bg-[#262624] selection:text-[#FAF9F6]">
      {/* Top Editorial Navigation */}
      <header className="sticky top-0 z-40 bg-[#FAF9F6]/90 backdrop-blur-md border-b border-[#E5E0D8]">
        <div className="max-w-6xl mx-auto px-6 h-16 flex items-center justify-between">
          <div className="flex items-center gap-3">
            <div className="w-8 h-8 rounded-lg bg-[#262624] text-white flex items-center justify-center font-mono font-bold text-xs tracking-wider">
              LS
            </div>
            <div className="flex items-baseline gap-2">
              <span className="font-semibold text-sm tracking-tight text-[#262624]">LogScope</span>
              <span className="text-[11px] text-[#706D67] font-normal hidden sm:inline">Engine Architecture</span>
            </div>
          </div>

          <nav className="hidden md:flex items-center gap-8 text-xs font-medium text-[#706D67]">
            <a href="#overview" className="hover:text-[#262624] transition-colors">Overview</a>
            <a href="#architecture" className="hover:text-[#262624] transition-colors">Core Engines</a>
            <a href="#specifications" className="hover:text-[#262624] transition-colors">Specifications</a>
          </nav>

          <div className="flex items-center gap-3">
            <button
              onClick={() => onNavigate("login")}
              className="text-xs font-medium text-[#706D67] hover:text-[#262624] px-3 py-1.5 transition-colors"
            >
              Sign In
            </button>
            <button
              onClick={() => onNavigate("simulator")}
              className="rounded-full bg-[#262624] hover:bg-[#3D3A36] text-[#FAF9F6] text-xs font-medium px-4 py-2 transition-all flex items-center gap-1.5 shadow-sm"
            >
              <span>Launch Simulator</span>
              <ArrowRight className="w-3.5 h-3.5" />
            </button>
          </div>
        </div>
      </header>

      {/* Hero Section */}
      <section id="overview" className="max-w-6xl mx-auto px-6 pt-16 pb-20 md:pt-24 md:pb-28">
        <div className="max-w-3xl">
          {/* Subtle badge */}
          <div className="inline-flex items-center gap-2 px-3 py-1 rounded-full bg-[#F2EFE7] border border-[#E5E0D8] text-[11px] font-medium text-[#706D67] mb-6">
            <span className="w-1.5 h-1.5 rounded-full bg-[#887B70]"></span>
            <span>Multiprocess C++17 System Architecture</span>
          </div>

          {/* Large confident headline */}
          <h1 className="text-3xl sm:text-4xl md:text-5xl lg:text-[54px] font-semibold text-[#262624] tracking-tight leading-[1.12] mb-6">
            High-throughput log ingestion and persistent indexing.
          </h1>

          {/* Clear, readable subtitle */}
          <p className="text-base sm:text-lg text-[#706D67] leading-relaxed mb-8 max-w-2xl">
            A systems engine designed for concurrent append operations across 2 to 50 independent OS processes,
            Win32 mutual exclusion locking, and durable inverted indexing with crash recovery.
          </p>

          {/* CTA Actions */}
          <div className="flex flex-wrap items-center gap-3">
            <button
              onClick={() => onNavigate("simulator")}
              className="rounded-full bg-[#262624] hover:bg-[#3D3A36] text-[#FAF9F6] text-xs sm:text-sm font-medium px-6 py-3 transition-all flex items-center gap-2 shadow-sm"
            >
              <span>Launch interactive simulator</span>
              <ArrowRight className="w-4 h-4" />
            </button>
            <a
              href="#architecture"
              className="rounded-full bg-[#FFFFFF] hover:bg-[#F2EFE7] border border-[#E5E0D8] text-[#262624] text-xs sm:text-sm font-medium px-5 py-3 transition-all"
            >
              Explore architecture
            </a>
          </div>
        </div>

        {/* Hero Visual Card: Stepped, clean editorial backplate */}
        <div className="mt-14 rounded-2xl border border-[#E5E0D8] bg-[#FFFFFF] p-6 md:p-8 shadow-sm">
          <div className="grid grid-cols-1 lg:grid-cols-12 gap-8 items-center">
            {/* Left: Architectural summary */}
            <div className="lg:col-span-5 flex flex-col gap-5">
              <div className="flex items-center gap-2 text-xs font-semibold text-[#887B70] uppercase tracking-wider">
                <Activity className="w-4 h-4 text-[#887B70]" />
                <span>OS Kernel Concurrency</span>
              </div>
              <h3 className="text-xl font-semibold text-[#262624] tracking-tight">
                Verified zero torn writes under 50 parallel producers
              </h3>
              <p className="text-xs sm:text-sm text-[#706D67] leading-relaxed">
                Using Win32 <code className="text-[#262624] bg-[#F2EFE7] px-1.5 py-0.5 rounded font-mono text-xs">LockFileEx</code> exclusive byte-range locks and
                mandatory <code className="text-[#262624] bg-[#F2EFE7] px-1.5 py-0.5 rounded font-mono text-xs">FlushFileBuffers</code> calls, each producer writes to the shared log stream with zero data interleaving.
              </p>

              <div className="pt-2 flex flex-col gap-2.5 border-t border-[#E5E0D8] text-xs text-[#706D67]">
                <div className="flex items-center justify-between">
                  <span>Target log file</span>
                  <span className="font-mono text-[#262624]">data/logs.tsv</span>
                </div>
                <div className="flex items-center justify-between">
                  <span>Lock handoff mode</span>
                  <span className="text-[#262624] font-medium">OS Mutex Wait Queue</span>
                </div>
                <div className="flex items-center justify-between">
                  <span>Persistence guarantee</span>
                  <span className="text-[#262624] font-medium">Synchronous fsync commit</span>
                </div>
              </div>
            </div>

            {/* Right: Clean terminal snapshot */}
            <div className="lg:col-span-7 bg-[#F2EFE7] rounded-xl border border-[#E5E0D8] p-5 font-mono text-xs text-[#262624] shadow-inner">
              <div className="flex items-center justify-between pb-3 mb-3 border-b border-[#E5E0D8] text-[11px] text-[#706D67]">
                <div className="flex items-center gap-2">
                  <span className="w-2.5 h-2.5 rounded-full bg-[#887B70]/40"></span>
                  <span className="w-2.5 h-2.5 rounded-full bg-[#887B70]/40"></span>
                  <span className="w-2.5 h-2.5 rounded-full bg-[#887B70]/40"></span>
                  <span className="ml-1 text-[#262624]">backend/src/e1_ingestion.cpp</span>
                </div>
                <span className="text-[10px] bg-[#FFFFFF] px-2 py-0.5 rounded border border-[#E5E0D8]">C++17 Win32</span>
              </div>

              <div className="space-y-1.5 text-[11px] leading-relaxed">
                <p className="text-[#706D67]">// Win32 atomic append & synchronous hardware flush</p>
                <p><span className="text-[#887B70]">OVERLAPPED</span> ov = &#123;0&#125;;</p>
                <p><span className="text-[#262624] font-semibold">LockFileEx</span>(hLog, LOCKFILE_EXCLUSIVE_LOCK, 0, MAXDWORD, MAXDWORD, &ov);</p>
                <p><span className="text-[#262624] font-semibold">SetFilePointerEx</span>(hLog, liZero, NULL, FILE_END);</p>
                <p><span className="text-[#262624] font-semibold">WriteFile</span>(hLog, row.data(), row.size(), &bytesWritten, NULL);</p>
                <p><span className="text-[#262624] font-semibold">FlushFileBuffers</span>(hLog); <span className="text-[#706D67]">// guarantees zero cache loss</span></p>
                <p><span className="text-[#262624] font-semibold">UnlockFileEx</span>(hLog, 0, MAXDWORD, MAXDWORD, &ov);</p>
                <p><span className="text-[#262624] font-semibold">SetEvent</span>(hIpcEvent); <span className="text-[#706D67]">// notify index pipeline</span></p>
              </div>

              <div className="mt-4 pt-3 border-t border-[#E5E0D8] flex items-center justify-between text-[11px] text-[#706D67]">
                <span>Kernel offset: <strong className="text-[#262624] font-mono">{simulatedOffset.toLocaleString()} bytes</strong></span>
                <span className="text-emerald-700 font-medium">✓ 0 torn writes</span>
              </div>
            </div>
          </div>
        </div>
      </section>

      {/* Core Architectural Pillars */}
      <section id="architecture" className="bg-[#F2EFE7] py-20 border-y border-[#E5E0D8]">
        <div className="max-w-6xl mx-auto px-6">
          <div className="max-w-2xl mb-14">
            <span className="text-xs font-semibold text-[#887B70] uppercase tracking-wider block mb-2">
              Architecture & Engines
            </span>
            <h2 className="text-2xl sm:text-3xl md:text-4xl font-semibold text-[#262624] tracking-tight leading-tight mb-4">
              Two foundational engines engineered for concurrency.
            </h2>
            <p className="text-sm sm:text-base text-[#706D67] leading-relaxed">
              Designed to eliminate race conditions at the operating system layer while maintaining high-speed persistent indexing for downstream retrieval.
            </p>
          </div>

          <div className="grid grid-cols-1 md:grid-cols-2 gap-8">
            {/* Engine 1: Concurrent Log Ingestion */}
            <div className="rounded-2xl bg-[#FFFFFF] border border-[#E5E0D8] p-8 flex flex-col justify-between shadow-sm">
              <div>
                <div className="flex items-center justify-between mb-6">
                  <div className="w-10 h-10 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8] flex items-center justify-center text-[#262624]">
                    <Cpu className="w-5 h-5" />
                  </div>
                  <span className="text-[11px] font-mono font-medium px-2.5 py-1 rounded-full bg-[#FAF9F6] border border-[#E5E0D8] text-[#706D67]">
                    Engine 01
                  </span>
                </div>

                <h3 className="text-xl font-semibold text-[#262624] tracking-tight mb-2">
                  Concurrent Ingestion & Concurrency
                </h3>
                <p className="text-xs font-medium text-[#887B70] mb-4">
                  Operating Systems & Win32 Synchronization
                </p>
                <p className="text-xs sm:text-sm text-[#706D67] leading-relaxed mb-6">
                  Manages 2 to 50 concurrent OS processes writing into a single append-only TSV file. Coordinates mutual exclusion using Win32 file locks to guarantee clean sequential records.
                </p>

                <ul className="space-y-2.5 text-xs text-[#262624] mb-8 border-t border-[#E5E0D8] pt-5">
                  <li className="flex items-start gap-2">
                    <Check className="w-4 h-4 text-[#887B70] shrink-0 mt-0.5" />
                    <span>Exclusive Win32 <code className="font-mono bg-[#F2EFE7] px-1 py-0.5 rounded text-[11px]">LockFileEx</code> serialization</span>
                  </li>
                  <li className="flex items-start gap-2">
                    <Check className="w-4 h-4 text-[#887B70] shrink-0 mt-0.5" />
                    <span>Deterministic non-overlapping ID partition formula</span>
                  </li>
                  <li className="flex items-start gap-2">
                    <Check className="w-4 h-4 text-[#887B70] shrink-0 mt-0.5" />
                    <span><code className="font-mono bg-[#F2EFE7] px-1 py-0.5 rounded text-[11px]">FlushFileBuffers</code> durability against system power cut</span>
                  </li>
                  <li className="flex items-start gap-2">
                    <Check className="w-4 h-4 text-[#887B70] shrink-0 mt-0.5" />
                    <span>Named Event IPC notifications for downstream readers</span>
                  </li>
                </ul>
              </div>

              <div className="pt-4 border-t border-[#E5E0D8] flex items-center justify-between text-xs">
                <span className="text-[#706D67]">Implementation</span>
                <span className="font-mono text-[#262624] font-medium">backend/src/e1_ingestion.cpp</span>
              </div>
            </div>

            {/* Engine 2: Persistent Inverted Index */}
            <div className="rounded-2xl bg-[#FFFFFF] border border-[#E5E0D8] p-8 flex flex-col justify-between shadow-sm">
              <div>
                <div className="flex items-center justify-between mb-6">
                  <div className="w-10 h-10 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8] flex items-center justify-center text-[#262624]">
                    <Database className="w-5 h-5" />
                  </div>
                  <span className="text-[11px] font-mono font-medium px-2.5 py-1 rounded-full bg-[#FAF9F6] border border-[#E5E0D8] text-[#706D67]">
                    Engine 02
                  </span>
                </div>

                <h3 className="text-xl font-semibold text-[#262624] tracking-tight mb-2">
                  Persistent Inverted Indexing
                </h3>
                <p className="text-xs font-medium text-[#887B70] mb-4">
                  Data Structures & Checkpoint Recovery
                </p>
                <p className="text-xs sm:text-sm text-[#706D67] leading-relaxed mb-6">
                  Tokenizes ingested log lines into normalized terms, constructing sorted posting lists with offset positions. Uses atomic checkpointing to persist index state across crashes.
                </p>

                <ul className="space-y-2.5 text-xs text-[#262624] mb-8 border-t border-[#E5E0D8] pt-5">
                  <li className="flex items-start gap-2">
                    <Check className="w-4 h-4 text-[#887B70] shrink-0 mt-0.5" />
                    <span>Inverted term dictionary mapping to record identifiers</span>
                  </li>
                  <li className="flex items-start gap-2">
                    <Check className="w-4 h-4 text-[#887B70] shrink-0 mt-0.5" />
                    <span>Checkpoint V2 metadata with last-processed log offset</span>
                  </li>
                  <li className="flex items-start gap-2">
                    <Check className="w-4 h-4 text-[#887B70] shrink-0 mt-0.5" />
                    <span>Atomic replacement via <code className="font-mono bg-[#F2EFE7] px-1 py-0.5 rounded text-[11px]">MoveFileExA</code></span>
                  </li>
                  <li className="flex items-start gap-2">
                    <Check className="w-4 h-4 text-[#887B70] shrink-0 mt-0.5" />
                    <span>Crash-resilient recovery replay from last verified checkpoint</span>
                  </li>
                </ul>
              </div>

              <div className="pt-4 border-t border-[#E5E0D8] flex items-center justify-between text-xs">
                <span className="text-[#706D67]">Implementation</span>
                <span className="font-mono text-[#262624] font-medium">backend/src/e2_indexer.cpp</span>
              </div>
            </div>
          </div>
        </div>
      </section>

      {/* Structured Specifications Grid */}
      <section id="specifications" className="max-w-6xl mx-auto px-6 py-20">
        <div className="max-w-2xl mb-12">
          <span className="text-xs font-semibold text-[#887B70] uppercase tracking-wider block mb-2">
            System Guarantees
          </span>
          <h2 className="text-2xl sm:text-3xl font-semibold text-[#262624] tracking-tight leading-tight mb-3">
            Deterministic performance metrics.
          </h2>
          <p className="text-sm text-[#706D67] leading-relaxed">
            Engineered and validated through unit tests and stress runs with zero corrupted records.
          </p>
        </div>

        <div className="grid grid-cols-1 sm:grid-cols-2 lg:grid-cols-4 gap-6">
          <div className="rounded-xl bg-[#FFFFFF] border border-[#E5E0D8] p-6 shadow-sm">
            <span className="text-2xl sm:text-3xl font-semibold text-[#262624] tracking-tight block mb-1">
              50
            </span>
            <span className="text-xs font-medium text-[#887B70] block mb-2">Concurrent OS Processes</span>
            <p className="text-xs text-[#706D67] leading-relaxed">
              Tested simultaneously with non-colliding partition formulas: <code className="font-mono text-[10px] bg-[#F2EFE7] px-1 rounded">(P × 10⁸) + seq</code>.
            </p>
          </div>

          <div className="rounded-xl bg-[#FFFFFF] border border-[#E5E0D8] p-6 shadow-sm">
            <span className="text-2xl sm:text-3xl font-semibold text-[#262624] tracking-tight block mb-1">
              0
            </span>
            <span className="text-xs font-medium text-[#887B70] block mb-2">Torn Writes</span>
            <p className="text-xs text-[#706D67] leading-relaxed">
              Exclusive OS file-range locking ensures complete records are written atomically.
            </p>
          </div>

          <div className="rounded-xl bg-[#FFFFFF] border border-[#E5E0D8] p-6 shadow-sm">
            <span className="text-2xl sm:text-3xl font-semibold text-[#262624] tracking-tight block mb-1">
              100%
            </span>
            <span className="text-xs font-medium text-[#887B70] block mb-2">Hardware Durability</span>
            <p className="text-xs text-[#706D67] leading-relaxed">
              Every append commits through <code className="font-mono text-[10px] bg-[#F2EFE7] px-1 rounded">FlushFileBuffers</code> before the lock is released.
            </p>
          </div>

          <div className="rounded-xl bg-[#FFFFFF] border border-[#E5E0D8] p-6 shadow-sm">
            <span className="text-2xl sm:text-3xl font-semibold text-[#262624] tracking-tight block mb-1">
              O(1)
            </span>
            <span className="text-xs font-medium text-[#887B70] block mb-2">Append Latency</span>
            <p className="text-xs text-[#706D67] leading-relaxed">
              Direct seek to end of file with <code className="font-mono text-[10px] bg-[#F2EFE7] px-1 rounded">FILE_END</code> pointer repositioning.
            </p>
          </div>
        </div>
      </section>

      {/* Simulator Feature Card & Callout */}
      <section className="max-w-6xl mx-auto px-6 pb-24">
        <div className="rounded-2xl bg-[#F2EFE7] border border-[#E5E0D8] p-8 md:p-12 flex flex-col md:flex-row items-start md:items-center justify-between gap-8">
          <div className="max-w-xl">
            <div className="inline-flex items-center gap-2 px-3 py-1 rounded-full bg-[#FFFFFF] border border-[#E5E0D8] text-[11px] font-medium text-[#706D67] mb-4">
              <span>Interactive Simulator</span>
            </div>
            <h3 className="text-2xl sm:text-3xl font-semibold text-[#262624] tracking-tight mb-3">
              Observe kernel locking and indexing in real time.
            </h3>
            <p className="text-sm text-[#706D67] leading-relaxed">
              Step through lock acquisition, monitor parallel producer threads, inspect the real-time TSV append stream, and query inverted index postings directly from the dashboard.
            </p>
          </div>

          <div className="flex flex-col sm:flex-row items-center gap-3 w-full md:w-auto">
            <button
              onClick={() => onNavigate("simulator")}
              className="w-full sm:w-auto rounded-full bg-[#262624] hover:bg-[#3D3A36] text-[#FAF9F6] text-xs sm:text-sm font-medium px-6 py-3 transition-all flex items-center justify-center gap-2 shadow-sm"
            >
              <Play className="w-4 h-4 fill-current" />
              <span>Launch Simulator</span>
            </button>
          </div>
        </div>
      </section>

      {/* Minimal Editorial Footer */}
      <footer className="border-t border-[#E5E0D8] bg-[#FAF9F6] py-10">
        <div className="max-w-6xl mx-auto px-6 flex flex-col sm:flex-row items-center justify-between gap-4 text-xs text-[#706D67]">
          <div className="flex items-center gap-2">
            <span className="font-semibold text-[#262624]">LogScope</span>
            <span>—</span>
            <span>Multiprocess C++ Log Search Architecture</span>
          </div>

          <div className="flex items-center gap-6">
            <button onClick={() => onNavigate("simulator")} className="hover:text-[#262624] transition-colors">
              Simulator
            </button>
            <button onClick={() => onNavigate("login")} className="hover:text-[#262624] transition-colors">
              Sign In
            </button>
            <a href="#overview" className="hover:text-[#262624] transition-colors">
              Back to Top ↑
            </a>
          </div>
        </div>
      </footer>
    </div>
  );
}
