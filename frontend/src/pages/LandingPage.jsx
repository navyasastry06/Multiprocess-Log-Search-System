import React, { useState } from "react";
import { motion, AnimatePresence } from "framer-motion";
import {
  Cpu, Database, Search, Globe, ShieldCheck, ArrowRight,
  HelpCircle, ChevronDown, Check, Play, Server, Layers,
  Terminal, Activity, Sparkles, RefreshCw, Lock
} from "lucide-react";
import heroImg from "../assets/img.png";

const SYSTEM_PIPELINE = [
  {
    step: "01",
    id: "E1",
    name: "Concurrent Ingestion & OS Persistence",
    domain: "Operating Systems & Kernel Locking",
    desc: "Coordinates 2 to 50 independent OS processes writing simultaneously to an append-only TSV stream. Enforces Win32 LockFileEx mutual exclusion, deterministic non-overlapping partition arithmetic, and hardware FlushFileBuffers persistence.",
    badge: "Active in Simulator",
    color: "#262624"
  },
  {
    step: "02",
    id: "E2",
    name: "Persistent Inverted Indexing",
    domain: "Data Structures & Lexical Indexing",
    desc: "Incrementally tokenizes incoming log streams into sorted posting lists. Maintains Checkpoint V2 state with binary 64-bit FNV-1a checksums and atomic MoveFileExA file replacement to eliminate index corruption.",
    badge: "Active in Simulator",
    color: "#887B70"
  },
  {
    step: "03",
    id: "E3",
    name: "Indexed Query Retrieval",
    domain: "DBMS & Filter Processing",
    desc: "Resolves candidate record IDs in logarithmic time through inverted index intersection. Evaluates secondary multi-attribute filters across normalized severity classes (ERROR, WARN, INFO) and UTC timestamp ranges.",
    badge: "System Vision",
    color: "#706D67"
  },
  {
    step: "04",
    id: "E4",
    name: "Network Query Service",
    domain: "Computer Networks & REST API",
    desc: "Exposes high-concurrency HTTP API query endpoints on port 8080. Validates incoming query parameters, dispatches retrieval requests to the query engine, and streams serialized JSON response payloads.",
    badge: "System Vision",
    color: "#706D67"
  },
  {
    step: "05",
    id: "E5",
    name: "Fault Recovery & Consistency",
    domain: "Systems Reliability & Self-Healing",
    desc: "Monitors file integrity, detects truncated or torn lines from abrupt power loss, safely rewinds streams to the last valid newline boundary, and reconciles storage against persistent PostgreSQL records.",
    badge: "System Vision",
    color: "#706D67"
  }
];

const WHY_IT_MATTERS_QUESTIONS = [
  {
    id: "q1",
    question: "Why can't standard file appends handle concurrent logging processes?",
    highlight: "Operating System Race Conditions & Torn Writes",
    answer: "When multiple OS processes write to the same log file without kernel synchronization, write buffers interleave unpredictably. This creates 'torn records'—corrupted, partial lines that break downstream analytics. LogScope coordinates OS-level exclusive byte-range locks (Win32 LockFileEx) alongside deterministic PID partition formulas ((producer_id * 10^8) + seq). This mathematically guarantees zero collisions and zero torn lines even under 50 simultaneous writers."
  },
  {
    id: "q2",
    question: "Why not just index all logs directly inside a traditional SQL database?",
    highlight: "Indexing Bottlenecks & Dual-Copy Bloat",
    answer: "Relational databases introduce heavy write overhead, transaction locking, and storage amplification when handling thousands of continuous telemetry writes per second. LogScope adopts a hybrid architecture: PostgreSQL stores the structured relational source of truth, while an independent C++ inverted index maintains term-to-record postings in a dedicated file format with Checkpoint V2 metadata, delivering sub-millisecond keyword retrieval with zero database lock contention."
  },
  {
    id: "q3",
    question: "What happens when an unexpected system crash or power outage occurs?",
    highlight: "Durable Disk Flushing & Atomic Recovery",
    answer: "Most logging systems buffer writes in operating system page cache, risking silent data loss during power cuts. LogScope enforces mandatory FlushFileBuffers calls before releasing any lock. Furthermore, the E5 recovery engine inspects tail offsets, detects incomplete terminal records, cleanly truncates corrupted byte fragments to the last valid newline, and atomically restores index consistency using 2-phase replacement."
  },
  {
    id: "q4",
    question: "How does the complete 5-engine pipeline work end-to-end?",
    highlight: "Modular Pipeline Architecture",
    answer: "The architecture functions as a unified pipeline: E1 ingests telemetry across parallel producers into data/logs.tsv; E2 tail-reads the stream and updates lexical posting lists; E3 resolves complex multi-term queries with severity and date range filtering; E4 delivers JSON results to client applications over HTTP; and E5 guards continuous data consistency."
  }
];

export default function LandingPage({ onNavigate }) {
  const [openQuestion, setOpenQuestion] = useState("q1");
  const [activeEngineTab, setActiveEngineTab] = useState(0);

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
              <span className="text-[11px] text-[#706D67] font-normal hidden sm:inline">Systems Architecture</span>
            </div>
          </div>

          <nav className="hidden md:flex items-center gap-8 text-xs font-medium text-[#706D67]">
            <a href="#vision" className="hover:text-[#262624] transition-colors">Vision</a>
            <a href="#why-it-matters" className="hover:text-[#262624] transition-colors">Why It Matters</a>
            <a href="#pipeline" className="hover:text-[#262624] transition-colors">5-Engine Pipeline</a>
            <a href="#specifications" className="hover:text-[#262624] transition-colors">Guarantees</a>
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

      {/* Hero Teaser Section */}
      <section id="vision" className="max-w-6xl mx-auto px-6 pt-16 pb-20 md:pt-24 md:pb-28">
        <div className="grid grid-cols-1 lg:grid-cols-12 gap-10 lg:gap-12 items-center">
          {/* Left Column: Editorial System Illustration */}
          <div className="lg:col-span-5 order-2 lg:order-1">
            <div className="rounded-2xl border border-[#E5E0D8] bg-[#FFFFFF] p-3 sm:p-4 shadow-sm overflow-hidden group">
              <img
                src={heroImg}
                alt="Multiprocess Log Search System Engineering"
                className="w-full h-auto object-contain rounded-xl transition-transform duration-300 group-hover:scale-[1.01]"
              />
              <div className="pt-3 px-1 flex items-center justify-between text-[11px] text-[#706D67] font-mono border-t border-[#E5E0D8] mt-3">
                <span className="flex items-center gap-1.5">
                  <span className="w-2 h-2 rounded-full bg-[#887B70]"></span>
                  <span>Systems Architecture</span>
                </span>
                <span>C++17 • Win32</span>
              </div>
            </div>
          </div>

          {/* Right Column: Hero Headline & Vision Copy */}
          <div className="lg:col-span-7 order-1 lg:order-2">
            {/* Subtle badge */}
            <div className="inline-flex items-center gap-2 px-3 py-1 rounded-full bg-[#F2EFE7] border border-[#E5E0D8] text-[11px] font-medium text-[#706D67] mb-6">
              <span className="w-1.5 h-1.5 rounded-full bg-[#887B70]"></span>
              <span>Architectural Teaser — Multiprocess C++ Log Analytics System</span>
            </div>

            {/* Large confident headline */}
            <h1 className="text-3xl sm:text-4xl md:text-5xl lg:text-[48px] font-semibold text-[#262624] tracking-tight leading-[1.14] mb-6">
              The high-throughput log search architecture for mission-critical systems.
            </h1>

            {/* Subtitle */}
            <p className="text-base sm:text-lg text-[#706D67] leading-relaxed mb-8">
              Modern distributed services produce thousands of concurrent telemetry events every second.
              LogScope explores a complete five-engine ecosystem designed to ingest, index, query, serve,
              and recover telemetry across parallel OS processes with mathematical consistency and zero torn records.
            </p>

            {/* CTA Actions */}
            <div className="flex flex-wrap items-center gap-3">
              <button
                onClick={() => onNavigate("simulator")}
                className="rounded-full bg-[#262624] hover:bg-[#3D3A36] text-[#FAF9F6] text-xs sm:text-sm font-medium px-6 py-3 transition-all flex items-center gap-2 shadow-sm"
              >
                <Play className="w-4 h-4 fill-current" />
                <span>Launch Live Simulator</span>
                <ArrowRight className="w-4 h-4" />
              </button>
              <a
                href="#why-it-matters"
                className="rounded-full bg-[#FFFFFF] hover:bg-[#F2EFE7] border border-[#E5E0D8] text-[#262624] text-xs sm:text-sm font-medium px-5 py-3 transition-all"
              >
                Why this project matters ↓
              </a>
            </div>
          </div>
        </div>

        {/* Hero Visual Teaser: Stepped Editorial Card */}
        <div className="mt-14 rounded-2xl border border-[#E5E0D8] bg-[#FFFFFF] p-6 md:p-8 shadow-sm">
          <div className="grid grid-cols-1 lg:grid-cols-12 gap-8 items-center">
            {/* Left: Overall Vision Statement */}
            <div className="lg:col-span-5 flex flex-col gap-5">
              <div className="flex items-center gap-2 text-xs font-semibold text-[#887B70] uppercase tracking-wider">
                <Activity className="w-4 h-4 text-[#887B70]" />
                <span>The Core Engineering Problem</span>
              </div>
              <h3 className="text-xl font-semibold text-[#262624] tracking-tight">
                How do you log from 50 processes simultaneously without corrupting data or losing speed?
              </h3>
              <p className="text-xs sm:text-sm text-[#706D67] leading-relaxed">
                Traditional logging solutions either rely on monolithic databases that slow down continuous ingestion,
                or use naive file appends that suffer from race conditions, torn writes, and dirty-page cache loss during OS crashes.
              </p>

              <div className="pt-2 flex flex-col gap-2.5 border-t border-[#E5E0D8] text-xs text-[#706D67]">
                <div className="flex items-center justify-between">
                  <span>Architecture</span>
                  <span className="font-medium text-[#262624]">Hybrid Relational + Inverted File Index</span>
                </div>
                <div className="flex items-center justify-between">
                  <span>Input Corpus</span>
                  <span className="font-medium text-[#262624]">30,000 Records Across 15 Datasets</span>
                </div>
                <div className="flex items-center justify-between">
                  <span>Concurrency Guarantee</span>
                  <span className="font-medium text-[#262624]">Zero Interleaved Writes • Win32 Locking</span>
                </div>
              </div>
            </div>

            {/* Right: Architectural Teaser Diagram */}
            <div className="lg:col-span-7 bg-[#F2EFE7] rounded-xl border border-[#E5E0D8] p-6 font-mono text-xs text-[#262624]">
              <div className="flex items-center justify-between pb-3 mb-4 border-b border-[#E5E0D8] text-[11px] text-[#706D67]">
                <div className="flex items-center gap-2">
                  <span className="w-2.5 h-2.5 rounded-full bg-[#887B70]/40"></span>
                  <span className="w-2.5 h-2.5 rounded-full bg-[#887B70]/40"></span>
                  <span className="w-2.5 h-2.5 rounded-full bg-[#887B70]/40"></span>
                  <span className="ml-1 text-[#262624] font-sans font-semibold">End-to-End System Pipeline</span>
                </div>
                <span className="text-[10px] bg-[#FFFFFF] px-2 py-0.5 rounded border border-[#E5E0D8]">5 Engines</span>
              </div>

              {/* Visual Flow Steps */}
              <div className="space-y-3 font-sans">
                <div className="flex items-center justify-between p-2.5 rounded-lg bg-white border border-[#E5E0D8] text-xs">
                  <div className="flex items-center gap-2.5">
                    <span className="font-mono font-bold text-[#887B70]">E1</span>
                    <span className="font-semibold text-[#262624]">Concurrent Ingestion</span>
                  </div>
                  <span className="font-mono text-[11px] text-[#706D67]">2–50 Producers → logs.tsv</span>
                </div>

                <div className="flex justify-center text-[#887B70] text-xs">↓ IPC Named Event</div>

                <div className="flex items-center justify-between p-2.5 rounded-lg bg-white border border-[#E5E0D8] text-xs">
                  <div className="flex items-center gap-2.5">
                    <span className="font-mono font-bold text-[#887B70]">E2</span>
                    <span className="font-semibold text-[#262624]">Inverted Indexing</span>
                  </div>
                  <span className="font-mono text-[11px] text-[#706D67]">Checkpoint V2 + Postings</span>
                </div>

                <div className="flex justify-center text-[#887B70] text-xs">↓ Candidate IDs</div>

                <div className="flex items-center justify-between p-2.5 rounded-lg bg-white border border-[#E5E0D8] text-xs">
                  <div className="flex items-center gap-2.5">
                    <span className="font-mono font-bold text-[#887B70]">E3 & E4</span>
                    <span className="font-semibold text-[#262624]">Query Filter & HTTP API</span>
                  </div>
                  <span className="font-mono text-[11px] text-[#706D67]">REST Client Response :8080</span>
                </div>

                <div className="flex justify-center text-[#887B70] text-xs">↕ Integrity Self-Healing</div>

                <div className="flex items-center justify-between p-2.5 rounded-lg bg-[#FAF9F6] border border-[#D8D3CA] text-xs">
                  <div className="flex items-center gap-2.5">
                    <span className="font-mono font-bold text-[#887B70]">E5</span>
                    <span className="font-semibold text-[#262624]">Crash Recovery & Consistency</span>
                  </div>
                  <span className="font-mono text-[11px] text-[#706D67]">PostgreSQL Reconcile</span>
                </div>
              </div>
            </div>
          </div>
        </div>
      </section>

      {/* Interactive Q&A Narrative: Why This Project Matters */}
      <section id="why-it-matters" className="bg-[#F2EFE7] py-20 border-y border-[#E5E0D8]">
        <div className="max-w-6xl mx-auto px-6">
          <div className="max-w-2xl mb-12">
            <span className="text-xs font-semibold text-[#887B70] uppercase tracking-wider block mb-2">
              Systems Questions & Engineering Answers
            </span>
            <h2 className="text-2xl sm:text-3xl md:text-4xl font-semibold text-[#262624] tracking-tight leading-tight mb-4">
              Why does this project matter?
            </h2>
            <p className="text-sm sm:text-base text-[#706D67] leading-relaxed">
              Explore the critical operating systems, algorithmic, and data consistency challenges that drove this system's architecture.
            </p>
          </div>

          {/* Stepped Interactive Accordion */}
          <div className="space-y-4">
            {WHY_IT_MATTERS_QUESTIONS.map((item) => {
              const isOpen = openQuestion === item.id;
              return (
                <div
                  key={item.id}
                  className="rounded-2xl bg-[#FFFFFF] border border-[#E5E0D8] overflow-hidden shadow-xs transition-colors"
                >
                  <button
                    onClick={() => setOpenQuestion(isOpen ? null : item.id)}
                    className="w-full p-6 text-left flex items-start justify-between gap-4 hover:bg-[#FAF9F6] transition-colors"
                  >
                    <div className="flex items-start gap-4">
                      <div className="w-8 h-8 rounded-full bg-[#F2EFE7] border border-[#E5E0D8] flex items-center justify-center shrink-0 mt-0.5">
                        <HelpCircle className="w-4 h-4 text-[#887B70]" />
                      </div>
                      <div>
                        <span className="text-[11px] font-mono text-[#887B70] uppercase tracking-wider block mb-1">
                          {item.highlight}
                        </span>
                        <h3 className="text-base sm:text-lg font-semibold text-[#262624] tracking-tight">
                          {item.question}
                        </h3>
                      </div>
                    </div>
                    <div className={`w-8 h-8 rounded-full border border-[#E5E0D8] flex items-center justify-center shrink-0 transition-transform duration-200 ${isOpen ? 'rotate-180 bg-[#F2EFE7]' : 'bg-white'}`}>
                      <ChevronDown className="w-4 h-4 text-[#706D67]" />
                    </div>
                  </button>

                  <AnimatePresence>
                    {isOpen && (
                      <motion.div
                        initial={{ opacity: 0, height: 0 }}
                        animate={{ opacity: 1, height: "auto" }}
                        exit={{ opacity: 0, height: 0 }}
                        transition={{ duration: 0.25, ease: [0.22, 1, 0.36, 1] }}
                        className="px-6 pb-6 pt-2 border-t border-[#E5E0D8]"
                      >
                        <p className="text-xs sm:text-sm text-[#706D67] leading-relaxed pl-12">
                          {item.answer}
                        </p>
                      </motion.div>
                    )}
                  </AnimatePresence>
                </div>
              );
            })}
          </div>
        </div>
      </section>

      {/* The Complete 5-Engine Pipeline Teaser */}
      <section id="pipeline" className="max-w-6xl mx-auto px-6 py-20">
        <div className="max-w-2xl mb-12">
          <span className="text-xs font-semibold text-[#887B70] uppercase tracking-wider block mb-2">
            The Complete Vision
          </span>
          <h2 className="text-2xl sm:text-3xl font-semibold text-[#262624] tracking-tight leading-tight mb-3">
            Five engines designed as a unified system.
          </h2>
          <p className="text-sm text-[#706D67] leading-relaxed">
            From the operating system kernel to network query retrieval, each engine is decoupled to handle its domain with maximum efficiency.
          </p>
        </div>

        {/* 5-Engine Structured Interactive Grid */}
        <div className="grid grid-cols-1 md:grid-cols-2 lg:grid-cols-3 gap-6">
          {SYSTEM_PIPELINE.map((eng) => (
            <div
              key={eng.id}
              className="rounded-2xl bg-[#FFFFFF] border border-[#E5E0D8] p-6 shadow-sm flex flex-col justify-between"
            >
              <div>
                <div className="flex items-center justify-between mb-4">
                  <span className="w-8 h-8 rounded-lg bg-[#F2EFE7] border border-[#E5E0D8] flex items-center justify-center font-mono font-bold text-xs text-[#262624]">
                    {eng.id}
                  </span>
                  <span className={`text-[10px] font-mono font-medium px-2.5 py-0.5 rounded-full border ${
                    eng.badge.includes('Active')
                      ? 'bg-[#262624] text-white border-[#262624]'
                      : 'bg-[#F2EFE7] text-[#706D67] border-[#E5E0D8]'
                  }`}>
                    {eng.badge}
                  </span>
                </div>

                <h3 className="text-base font-semibold text-[#262624] tracking-tight mb-1">
                  {eng.name}
                </h3>
                <p className="text-[11px] font-medium text-[#887B70] mb-3">
                  {eng.domain}
                </p>
                <p className="text-xs text-[#706D67] leading-relaxed">
                  {eng.desc}
                </p>
              </div>

              <div className="pt-4 mt-5 border-t border-[#E5E0D8] flex items-center justify-between text-[11px] text-[#706D67] font-mono">
                <span>Stage {eng.step}</span>
                <span className="text-[#262624]">logsearch::{eng.id.toLowerCase()}</span>
              </div>
            </div>
          ))}

          {/* Visual Simulator Callout Card */}
          <div className="rounded-2xl bg-[#F2EFE7] border border-[#D8D3CA] p-6 shadow-sm flex flex-col justify-between">
            <div>
              <div className="w-8 h-8 rounded-lg bg-[#262624] text-white flex items-center justify-center mb-4">
                <Play className="w-4 h-4 fill-current" />
              </div>
              <h3 className="text-base font-semibold text-[#262624] tracking-tight mb-2">
                Simulate Concurrency Live
              </h3>
              <p className="text-xs text-[#706D67] leading-relaxed">
                Experience the concurrent kernel ingestion pipeline, lock handoff queue, and inverted indexing live in your browser.
              </p>
            </div>

            <button
              onClick={() => onNavigate("simulator")}
              className="mt-6 rounded-full bg-[#262624] hover:bg-[#3D3A36] text-white text-xs font-medium py-2.5 px-4 transition-all flex items-center justify-center gap-2 shadow-xs"
            >
              <span>Open Simulator</span>
              <ArrowRight className="w-3.5 h-3.5" />
            </button>
          </div>
        </div>
      </section>

      {/* Specifications & Guarantees */}
      <section id="specifications" className="max-w-6xl mx-auto px-6 pb-20">
        <div className="rounded-2xl bg-[#FFFFFF] border border-[#E5E0D8] p-8 md:p-10 shadow-sm">
          <div className="max-w-2xl mb-8">
            <span className="text-xs font-semibold text-[#887B70] uppercase tracking-wider block mb-2">
              Verified Properties
            </span>
            <h2 className="text-2xl font-semibold text-[#262624] tracking-tight">
              Deterministic architectural guarantees.
            </h2>
          </div>

          <div className="grid grid-cols-1 sm:grid-cols-2 lg:grid-cols-4 gap-6">
            <div className="p-4 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8]">
              <span className="text-2xl font-semibold text-[#262624] block mb-1">50 Writers</span>
              <span className="text-xs font-medium text-[#887B70] block mb-1.5">OS Concurrency</span>
              <p className="text-xs text-[#706D67] leading-relaxed">
                Tested up to 50 concurrent processes writing into a single append file simultaneously.
              </p>
            </div>

            <div className="p-4 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8]">
              <span className="text-2xl font-semibold text-[#262624] block mb-1">0 Torn Lines</span>
              <span className="text-xs font-medium text-[#887B70] block mb-1.5">Zero Data Interleaving</span>
              <p className="text-xs text-[#706D67] leading-relaxed">
                Every log line is guaranteed complete and atomic via Win32 LockFileEx exclusive locks.
              </p>
            </div>

            <div className="p-4 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8]">
              <span className="text-2xl font-semibold text-[#262624] block mb-1">30,000 Records</span>
              <span className="text-xs font-medium text-[#887B70] block mb-1.5">15 Datasets</span>
              <p className="text-xs text-[#706D67] leading-relaxed">
                Real telemetry from Apache, Linux kernel, HDFS, Android, OpenStack, and HPC clusters.
              </p>
            </div>

            <div className="p-4 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8]">
              <span className="text-2xl font-semibold text-[#262624] block mb-1">O(log |Σ|)</span>
              <span className="text-xs font-medium text-[#887B70] block mb-1.5">Sub-ms Search</span>
              <p className="text-xs text-[#706D67] leading-relaxed">
                Lexicographically sorted posting lists permit binary search over candidate record IDs.
              </p>
            </div>
          </div>
        </div>
      </section>

      {/* Minimal Editorial Footer */}
      <footer className="border-t border-[#E5E0D8] bg-[#FAF9F6] py-10">
        <div className="max-w-6xl mx-auto px-6 flex flex-col sm:flex-row items-center justify-between gap-4 text-xs text-[#706D67]">
          <div className="flex items-center gap-2">
            <span className="font-semibold text-[#262624]">LogScope</span>
            <span>—</span>
            <span>Multiprocess C++ Log Analytics System</span>
          </div>

          <div className="flex items-center gap-6">
            <button onClick={() => onNavigate("simulator")} className="hover:text-[#262624] transition-colors">
              Simulator
            </button>
            <button onClick={() => onNavigate("login")} className="hover:text-[#262624] transition-colors">
              Sign In
            </button>
            <a href="#vision" className="hover:text-[#262624] transition-colors">
              Back to Top ↑
            </a>
          </div>
        </div>
      </footer>
    </div>
  );
}
