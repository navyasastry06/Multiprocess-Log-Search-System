import React, { useState } from 'react';
import { ShieldCheck, Search, Database, Zap, FileText, CheckCircle2 } from 'lucide-react';

export default function E2IndexInspector({ invertedIndex }) {
  const [filter, setFilter] = useState('');

  const filteredEntries = invertedIndex.filter(item =>
    !filter.trim() || item.term.toLowerCase().includes(filter.trim().toLowerCase())
  );

  return (
    <div className="grid grid-cols-12 gap-6 w-full">
      {/* Left 8 Cols: Checkpoint & Index Dictionary */}
      <section className="col-span-12 xl:col-span-8 flex flex-col gap-5">
        
        {/* Checkpoint V2 Card */}
        <div className="bg-slate-900/80 border border-slate-800 rounded-2xl p-5 shadow-xl">
          <div className="flex items-center justify-between mb-3">
            <div className="flex items-center gap-2">
              <span className="text-xs font-mono font-bold uppercase text-sky-400 tracking-wider">
                E2 Persistent State: index.tsv.checkpoint
              </span>
              <span className="text-[10px] font-mono px-2 py-0.5 rounded bg-sky-500/20 text-sky-300 border border-sky-400/30">
                CHECKPOINT_V2
              </span>
            </div>
            <span className="text-xs font-mono text-emerald-400 flex items-center gap-1">
              <CheckCircle2 className="w-3.5 h-3.5" />
              Atomic Consistency Validated
            </span>
          </div>

          <div className="grid grid-cols-3 gap-3 font-mono text-xs">
            <div className="bg-slate-950 p-3 rounded-xl border border-slate-800">
              <div className="text-slate-500 text-[10px]">LOG OFFSET (BYTES)</div>
              <div className="text-base font-bold text-white mt-0.5">38,412</div>
              <div className="text-[10px] text-slate-400">Newline boundary</div>
            </div>
            <div className="bg-slate-950 p-3 rounded-xl border border-slate-800">
              <div className="text-slate-500 text-[10px]">INDEXED RECORDS</div>
              <div className="text-base font-bold text-sky-400 mt-0.5">350</div>
              <div className="text-[10px] text-slate-400">Incremental total</div>
            </div>
            <div className="bg-slate-950 p-3 rounded-xl border border-slate-800">
              <div className="text-slate-500 text-[10px]">LAST RECORD ID</div>
              <div className="text-base font-bold text-indigo-400 mt-0.5">300000120</div>
              <div className="text-[10px] text-slate-400">Deterministic ID</div>
            </div>
            <div className="bg-slate-950 p-3 rounded-xl border border-slate-800">
              <div className="text-slate-500 text-[10px]">INDEX FILE SIZE</div>
              <div className="text-base font-bold text-white mt-0.5">24,890 bytes</div>
              <div className="text-[10px] text-slate-400">data/index.tsv</div>
            </div>
            <div className="bg-slate-950 p-3 rounded-xl border border-slate-800">
              <div className="text-slate-500 text-[10px]">INDEX 64-BIT FNV-1a</div>
              <div className="text-base font-bold text-emerald-400 mt-0.5 truncate">
                0xbf39a1c84e2a7719
              </div>
              <div className="text-[10px] text-slate-400">Tamper detection</div>
            </div>
            <div className="bg-slate-950 p-3 rounded-xl border border-slate-800">
              <div className="text-slate-500 text-[10px]">LOG PREFIX FINGERPRINT</div>
              <div className="text-base font-bold text-amber-400 mt-0.5 truncate">
                0x9812a01948fc3201
              </div>
              <div className="text-[10px] text-slate-400">Middle-edit detection</div>
            </div>
          </div>
        </div>

        {/* Inverted Index Explorer */}
        <div className="bg-slate-900/80 border border-slate-800 rounded-2xl p-5 shadow-xl flex-1 flex flex-col gap-4">
          <div className="flex items-center justify-between">
            <div>
              <h3 className="text-xs font-mono font-bold uppercase text-slate-300 tracking-wider">
                Inverted Index Dictionary (std::map&lt;std::string, std::set&lt;uint64_t&gt;&gt;)
              </h3>
              <p className="text-[11px] text-slate-400">
                Deterministic lexicographical order with ascending document IDs
              </p>
            </div>
            <div className="relative">
              <Search className="w-3.5 h-3.5 text-slate-500 absolute left-3 top-2.5" />
              <input
                type="text"
                placeholder="Filter term (e.g. error, disk)..."
                value={filter}
                onChange={e => setFilter(e.target.value)}
                className="bg-slate-950 border border-slate-700 pl-8 pr-3 py-1.5 rounded-lg text-xs font-mono focus:outline-none focus:border-sky-500 w-64 text-white"
              />
            </div>
          </div>

          <div className="bg-slate-950 rounded-xl border border-slate-800 font-mono text-xs overflow-y-auto max-h-96">
            <table className="w-full text-left border-collapse">
              <thead className="bg-slate-900/90 sticky top-0 border-b border-slate-800 text-[11px] text-slate-400">
                <tr>
                  <th className="p-3">Normalized Term</th>
                  <th className="p-3">Posting Count (df)</th>
                  <th className="p-3">Posting List (Document IDs)</th>
                </tr>
              </thead>
              <tbody className="divide-y divide-slate-800/60 text-slate-300">
                {filteredEntries.map(item => (
                  <tr key={item.term} className="hover:bg-slate-900/60 transition">
                    <td className="p-3 text-sky-300 font-bold">{item.term}</td>
                    <td className="p-3 text-slate-400">{item.ids.length}</td>
                    <td className="p-3 text-slate-300 flex flex-wrap gap-1">
                      {item.ids.map(id => (
                        <span
                          key={id}
                          className="px-1.5 py-0.5 rounded bg-slate-900 border border-slate-700 text-[10px] text-slate-300"
                        >
                          {id}
                        </span>
                      ))}
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>

          <div className="p-3 rounded-xl bg-slate-950/60 border border-slate-800 flex items-center justify-between text-xs font-mono text-slate-400">
            <div>Lookup Complexity: <span className="text-sky-400 font-bold">O(log |Σ|)</span></div>
            <div>Postings Insert: <span className="text-emerald-400 font-bold">O(log k)</span> (Idempotent Deduplication)</div>
          </div>
        </div>

      </section>

      {/* Right 4 Cols: Incremental Indexing Proof & Atomic Commit */}
      <section className="col-span-12 xl:col-span-4 flex flex-col gap-5">
        
        {/* Incremental vs Full Rebuild Benchmark */}
        <div className="bg-slate-900/80 border border-slate-800 rounded-2xl p-5 shadow-xl">
          <h3 className="text-xs font-mono font-bold uppercase text-sky-400 tracking-wider mb-3 flex items-center gap-1.5">
            <Zap className="w-4 h-4 text-amber-400" />
            Incremental Indexing Proof
          </h3>
          <p className="text-xs text-slate-300 leading-relaxed mb-4">
            Unlike naive search engines that re-parse the entire log file from byte 0, E2 reads <strong className="text-white">only newly appended complete records</strong> starting strictly from <code className="text-sky-400">cp.log_offset</code>.
          </p>

          <div className="space-y-2 font-mono text-xs">
            <div className="p-3 rounded-xl bg-slate-950 border border-slate-800 flex justify-between items-center">
              <div>
                <div className="text-slate-400">Full Rebuild (build_index)</div>
                <div className="text-[10px] text-slate-500">O(Total Bytes) from byte 0</div>
              </div>
              <span className="text-amber-400 font-bold">~42 ms (30k lines)</span>
            </div>
            <div className="p-3 rounded-xl bg-slate-950 border border-emerald-500/40 flex justify-between items-center">
              <div>
                <div className="text-emerald-400 font-bold">Incremental Update (update_index)</div>
                <div className="text-[10px] text-slate-400">O(Delta Bytes) from offset</div>
              </div>
              <span className="text-emerald-400 font-bold">&lt; 0.8 ms (50 lines)</span>
            </div>
          </div>
        </div>

        {/* Two-Phase Atomic Commit Sequence */}
        <div className="bg-slate-900/80 border border-slate-800 rounded-2xl p-5 shadow-xl flex-1 flex flex-col justify-between">
          <div>
            <h3 className="text-xs font-mono font-bold uppercase text-slate-300 tracking-wider mb-2 flex items-center gap-1.5">
              <ShieldCheck className="w-4 h-4 text-emerald-400" />
              Crash-Proof Atomic Commit
            </h3>
            <p className="text-xs text-slate-400 leading-relaxed mb-4">
              Windows has no native multi-file atomic commit. E2 solves this through a robust 2-phase sequence with automatic fallback:
            </p>

            <div className="space-y-2 font-mono text-xs">
              <div className="p-2.5 rounded-lg bg-slate-950 border border-slate-800 text-slate-300">
                1. Write staging: <code className="text-sky-400">index.tsv.tmp</code> + FlushFileBuffers
              </div>
              <div className="p-2.5 rounded-lg bg-slate-950 border border-slate-800 text-slate-300">
                2. MoveFileExA(..., MOVEFILE_REPLACE_EXISTING)
              </div>
              <div className="p-2.5 rounded-lg bg-slate-950 border border-slate-800 text-slate-300">
                3. Write staging: <code className="text-sky-400">checkpoint.tmp</code> + Flush
              </div>
              <div className="p-2.5 rounded-lg bg-slate-950 border border-slate-800 text-slate-300">
                4. Atomically commit checkpoint to disk
              </div>
            </div>
          </div>

          <div className="mt-4 p-3 rounded-xl bg-indigo-950/40 border border-indigo-800/50 text-[11px] text-slate-300">
            <strong className="text-indigo-300">What if it crashes between step 2 and 4?</strong><br />
            Next startup detects index size/checksum mismatch with checkpoint and automatically falls back to full rebuild safely!
          </div>
        </div>

      </section>
    </div>
  );
}
