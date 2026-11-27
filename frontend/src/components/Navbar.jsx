import React from 'react';
import { Cpu, Play, Pause, RotateCcw, ChevronRight, BookOpen, Layers } from 'lucide-react';

export default function Navbar({ 
  activeTab, 
  setActiveTab, 
  isAutoPlay, 
  setIsAutoPlay, 
  onNextStep, 
  onReset,
  onGoHome 
}) {
  return (
    <header className="border-b border-slate-800 bg-slate-900/90 backdrop-blur sticky top-0 z-50 px-6 py-3.5 flex items-center justify-between shadow-2xl">
      <div className="flex items-center gap-4">
        {onGoHome && (
          <button
            onClick={onGoHome}
            className="flex items-center gap-1.5 px-3 py-1.5 rounded-lg text-slate-300 hover:text-white bg-slate-800 hover:bg-slate-700 border border-slate-700 font-medium text-xs transition shadow-sm"
            title="Return to Project Overview"
          >
            <span>← Overview</span>
          </button>
        )}
        <div className="flex items-center gap-3">
          <div className="w-10 h-10 rounded-xl bg-gradient-to-tr from-sky-500 via-indigo-600 to-emerald-400 p-0.5 flex items-center justify-center shadow-lg shadow-sky-500/20">
            <div className="w-full h-full bg-slate-950 rounded-[10px] flex items-center justify-center">
              <span className="text-sky-400 font-mono font-bold text-lg">LS</span>
            </div>
          </div>
          <div>
            <div className="flex items-center gap-2">
              <h1 className="text-base font-bold tracking-tight text-white flex items-center gap-2">
                Multiprocess Log Search System
              </h1>
              <span className="px-2 py-0.5 text-xs font-mono font-semibold rounded-full bg-sky-500/10 text-sky-400 border border-sky-500/30">
                Live Simulator
              </span>
              <span className="px-2 py-0.5 text-xs font-mono font-semibold rounded-full bg-indigo-500/10 text-indigo-400 border border-indigo-500/30">
                Team 01 — Dr. Sujata C
              </span>
            </div>
            <p className="text-xs text-slate-400">
              Win32 LockFileEx • Durable FlushFileBuffers • IPC SetEvent • Checkpoint V2
            </p>
          </div>
        </div>
      </div>

      {/* Engine Switcher Tabs */}
      <div className="flex items-center bg-slate-800/80 border border-slate-700/80 rounded-xl p-1 text-xs">
        <button
          onClick={() => setActiveTab('E1')}
          className={`flex items-center gap-1.5 px-4 py-1.5 rounded-lg font-semibold transition ${
            activeTab === 'E1'
              ? 'bg-sky-500 text-white shadow-md shadow-sky-500/30'
              : 'text-slate-400 hover:text-white'
          }`}
        >
          <Cpu className="w-3.5 h-3.5" />
          <span>E1: Concurrency Pipeline</span>
          <span className="text-[10px] px-1.5 py-0.2 rounded bg-sky-950/80 text-sky-300 border border-sky-800">
            OS
          </span>
        </button>

        <button
          onClick={() => setActiveTab('E2')}
          className={`flex items-center gap-1.5 px-4 py-1.5 rounded-lg font-semibold transition ${
            activeTab === 'E2'
              ? 'bg-sky-500 text-white shadow-md shadow-sky-500/30'
              : 'text-slate-400 hover:text-white'
          }`}
        >
          <BookOpen className="w-3.5 h-3.5" />
          <span>E2: Inverted Index & Checkpoint</span>
          <span className="text-[10px] px-1.5 py-0.2 rounded bg-slate-700 text-slate-300">
            DSA
          </span>
        </button>

        <button
          onClick={() => setActiveTab('E3')}
          className={`flex items-center gap-1.5 px-4 py-1.5 rounded-lg font-semibold transition ${
            activeTab === 'E3'
              ? 'bg-sky-500 text-white shadow-md shadow-sky-500/30'
              : 'text-slate-400 hover:text-white'
          }`}
        >
          <Layers className="w-3.5 h-3.5" />
          <span>E3: Query Retrieval</span>
          <span className="text-[10px] px-1.5 py-0.2 rounded bg-slate-700 text-slate-300">
            Search
          </span>
        </button>
      </div>

      {/* Simulator Controls */}
      <div className="flex items-center gap-2">
        {activeTab === 'E1' && (
          <>
            <div className="flex items-center bg-slate-800/80 border border-slate-700 rounded-lg p-0.5 text-xs">
              <button
                onClick={() => setIsAutoPlay(false)}
                className={`px-2.5 py-1 rounded-md font-medium transition ${
                  !isAutoPlay ? 'bg-sky-500 text-white shadow-sm' : 'text-slate-400 hover:text-white'
                }`}
              >
                Step Mode
              </button>
              <button
                onClick={() => setIsAutoPlay(true)}
                className={`px-2.5 py-1 rounded-md font-medium transition ${
                  isAutoPlay ? 'bg-sky-500 text-white shadow-sm' : 'text-slate-400 hover:text-white'
                }`}
              >
                Auto Play
              </button>
            </div>

            {isAutoPlay ? (
              <button
                onClick={() => setIsAutoPlay(false)}
                className="flex items-center gap-1.5 px-3 py-1.5 rounded-lg bg-emerald-600 hover:bg-emerald-500 text-white font-medium text-xs transition shadow-lg shadow-emerald-600/20"
              >
                <Pause className="w-3.5 h-3.5" />
                <span>Pause</span>
              </button>
            ) : (
              <button
                onClick={() => setIsAutoPlay(true)}
                className="flex items-center gap-1.5 px-3 py-1.5 rounded-lg bg-emerald-600 hover:bg-emerald-500 text-white font-medium text-xs transition shadow-lg shadow-emerald-600/20"
              >
                <Play className="w-3.5 h-3.5" />
                <span>Resume</span>
              </button>
            )}

            {!isAutoPlay && (
              <button
                onClick={onNextStep}
                className="flex items-center gap-1 px-3 py-1.5 rounded-lg bg-sky-600 hover:bg-sky-500 text-white font-medium text-xs transition shadow-lg shadow-sky-600/20"
              >
                <span>Next Step</span>
                <ChevronRight className="w-3.5 h-3.5" />
              </button>
            )}

            <button
              onClick={onReset}
              className="p-1.5 rounded-lg bg-slate-800 hover:bg-slate-700 text-slate-300 text-xs font-medium border border-slate-700 transition"
              title="Reset Simulation"
            >
              <RotateCcw className="w-3.5 h-3.5" />
            </button>
          </>
        )}
      </div>
    </header>
  );
}
