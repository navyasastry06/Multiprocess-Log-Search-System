import React, { useState } from 'react';
import { Search, Filter, Clock, AlertCircle } from 'lucide-react';

export default function E3SearchPreview({ logs, invertedIndex }) {
  const [queryTerm, setQueryTerm] = useState('error');
  const [severityFilter, setSeverityFilter] = useState('');
  const [searched, setSearched] = useState(true);

  // E3 Search logic:
  // 1. lower(term) lookup in InvertedIndex -> candidate IDs
  // 2. Scan log records matching IDs + severity check
  const normalizedTerm = queryTerm.trim().toLowerCase();
  const indexEntry = invertedIndex.find(item => item.term === normalizedTerm);
  const candidateIds = indexEntry ? new Set(indexEntry.ids) : new Set();

  const matchingRecords = logs.filter(r => {
    // Must match candidate IDs from index
    if (!candidateIds.has(r.id)) return false;
    // Severity check
    if (severityFilter && r.sev.toLowerCase() !== severityFilter.toLowerCase()) return false;
    return true;
  });

  return (
    <div className="grid grid-cols-12 gap-6 w-full">
      <div className="col-span-12 flex flex-col gap-5">
        
        {/* Search Input Control */}
        <div className="bg-slate-900/80 border border-slate-800 rounded-2xl p-6 shadow-xl">
          <div className="flex items-center justify-between mb-4">
            <div>
              <h2 className="text-sm font-mono font-bold uppercase text-sky-400 tracking-wider">
                E3 Indexed Query Retrieval & Evaluation
              </h2>
              <p className="text-xs text-slate-400">
                O(log |Σ|) index lookup resolves candidate record IDs, followed by single-pass record extraction & filtering
              </p>
            </div>
            <span className="text-xs font-mono text-emerald-400 bg-emerald-950/60 px-3 py-1 rounded-full border border-emerald-800">
              Zero-Copy ID Set Intersection
            </span>
          </div>

          <div className="grid grid-cols-12 gap-3 items-center">
            {/* Term Input */}
            <div className="col-span-12 md:col-span-6 relative">
              <Search className="w-4 h-4 text-slate-500 absolute left-3.5 top-3" />
              <input
                type="text"
                value={queryTerm}
                onChange={e => setQueryTerm(e.target.value)}
                placeholder="Search single token (e.g. error, disk, admin, timeout)..."
                className="w-full bg-slate-950 border border-slate-700 pl-10 pr-4 py-2.5 rounded-xl text-xs font-mono focus:outline-none focus:border-sky-500 text-white placeholder-slate-500 shadow-inner"
              />
            </div>

            {/* Severity Filter */}
            <div className="col-span-12 md:col-span-3">
              <select
                value={severityFilter}
                onChange={e => setSeverityFilter(e.target.value)}
                className="w-full bg-slate-950 border border-slate-700 px-3 py-2.5 rounded-xl text-xs font-mono focus:outline-none focus:border-sky-500 text-white shadow-inner"
              >
                <option value="">All Severities (Any)</option>
                <option value="ERROR">ERROR</option>
                <option value="WARN">WARN</option>
                <option value="INFO">INFO</option>
                <option value="CRITICAL">CRITICAL</option>
              </select>
            </div>

            {/* Search Button */}
            <div className="col-span-12 md:col-span-3 flex gap-2">
              <button
                onClick={() => setSearched(true)}
                className="w-full bg-sky-600 hover:bg-sky-500 text-white font-mono font-semibold text-xs py-2.5 px-4 rounded-xl shadow-lg shadow-sky-600/30 transition flex items-center justify-center gap-2"
              >
                <Search className="w-3.5 h-3.5" />
                <span>Search Index</span>
              </button>
            </div>
          </div>
        </div>

        {/* Results Stream */}
        <div className="bg-slate-900/80 border border-slate-800 rounded-2xl p-6 shadow-xl flex flex-col gap-4">
          <div className="flex items-center justify-between">
            <div className="flex items-center gap-2">
              <span className="text-xs font-mono font-bold uppercase text-slate-300 tracking-wider">
                Query Results: term="{normalizedTerm}"
              </span>
              <span className="text-[10px] font-mono px-2 py-0.5 rounded bg-sky-500/10 text-sky-400 border border-sky-500/20">
                Candidate IDs: {candidateIds.size}
              </span>
            </div>
            <div className="text-xs font-mono text-slate-400">
              Matches Returned: <span className="text-emerald-400 font-bold">{matchingRecords.length}</span>
            </div>
          </div>

          {matchingRecords.length === 0 ? (
            <div className="p-8 text-center bg-slate-950 rounded-xl border border-slate-800 text-slate-500 font-mono text-xs">
              <AlertCircle className="w-6 h-6 mx-auto mb-2 text-slate-600" />
              No matching records found for term "{normalizedTerm}" {severityFilter ? `with severity ${severityFilter}` : ''}.
            </div>
          ) : (
            <div className="bg-slate-950 rounded-xl p-3 border border-slate-800 font-mono text-xs overflow-x-auto space-y-1.5">
              {matchingRecords.map(r => (
                <div
                  key={r.id}
                  className="flex items-center gap-3 py-2 px-3 rounded-lg bg-slate-900/80 border border-slate-800 text-slate-300 hover:border-slate-700 transition"
                >
                  <span className={`${r.producerColor} font-bold text-xs`}>{r.id}</span>
                  <span className="text-slate-500 text-[11px] flex items-center gap-1">
                    <Clock className="w-3 h-3 text-slate-600" />
                    {r.ts}
                  </span>
                  <span className={`${r.sevColor} font-semibold text-[11px] px-1.5 py-0.2 rounded bg-slate-950 border border-slate-800`}>
                    {r.sev}
                  </span>
                  <span className="text-slate-400 text-xs">{r.src}</span>
                  <span className="text-slate-200 truncate flex-1 text-xs">{r.msg}</span>
                  <span className="text-[10px] text-emerald-400 font-mono bg-emerald-950/60 px-2 py-0.5 rounded border border-emerald-800">
                    MATCH
                  </span>
                </div>
              ))}
            </div>
          )}
        </div>

      </div>
    </div>
  );
}
