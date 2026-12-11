import React, { useCallback, useEffect, useState } from 'react';
import {
  Activity,
  AlertCircle,
  CheckCircle2,
  ChevronDown,
  ChevronLeft,
  ChevronRight,
  ChevronUp,
  Clock,
  Database,
  Filter,
  Loader2,
  RefreshCw,
  Search,
  Server
} from 'lucide-react';
import { checkE3Health, fetchE3Sources, searchE3Logs } from '../services/e3Api';

const SEVERITY_OPTIONS = [
  { value: '', label: 'All Severities' },
  { value: 'ERROR', label: 'ERROR' },
  { value: 'WARN', label: 'WARN / WARNING' },
  { value: 'FATAL', label: 'FATAL' },
  { value: 'SEVERE', label: 'SEVERE' },
  { value: 'INFO', label: 'INFO' },
  { value: 'NOTICE', label: 'NOTICE' },
  { value: 'DEBUG', label: 'DEBUG' },
  { value: 'VERBOSE', label: 'VERBOSE' },
  { value: 'UNKNOWN', label: 'UNKNOWN (NULL)' }
];

const PAGE_SIZE_OPTIONS = [10, 20, 50, 100];

const SAMPLE_QUERIES = [
  { label: 'database', q: 'database', mode: 'and' },
  { label: 'connection broken', q: 'connection broken', mode: 'and' },
  { label: 'disk OR error', q: 'disk error', mode: 'or' },
  { label: 'memory failure', q: 'memory failure', mode: 'and' }
];

function formatEpochUtc(epochSeconds, isComplete) {
  if (!epochSeconds || epochSeconds === 0) {
    return 'Missing (NULL)';
  }
  try {
    const d = new Date(epochSeconds * 1000);
    if (Number.isNaN(d.getTime())) return String(epochSeconds);
    const iso = d.toISOString().replace('T', ' ').replace(/\.\d+Z$/, ' UTC');
    return isComplete ? iso : `${iso} (epoch ${epochSeconds})`;
  } catch {
    return String(epochSeconds);
  }
}

function getSeverityBadgeClass(severity) {
  const sev = (severity || '').toUpperCase();
  if (sev === 'ERROR' || sev === 'FATAL' || sev === 'SEVERE' || sev === 'CRITICAL' || sev === 'ALERT' || sev === 'EMERGENCY') {
    return 'bg-[#FDF1ED] text-[#9E3B24] border-[#E7BFB5]';
  }
  if (sev === 'WARN' || sev === 'WARNING') {
    return 'bg-[#FBF6E8] text-[#8A6116] border-[#E6D5A7]';
  }
  if (sev === 'INFO' || sev === 'NOTICE') {
    return 'bg-[#EFF5F1] text-[#2F684A] border-[#C5DDD0]';
  }
  return 'bg-[#F2EFE7] text-[#706D67] border-[#E5E0D8]';
}

export default function E3Search() {
  // Connection status: 'connecting' | 'connected' | 'disconnected'
  const [healthState, setHealthState] = useState('connecting');
  const [healthInfo, setHealthInfo] = useState(null);
  const [healthError, setHealthError] = useState('');

  // Dynamic source datasets retrieved from GET /sources
  const [availableSources, setAvailableSources] = useState([]);

  // Query form state
  const [queryText, setQueryText] = useState('');
  const [mode, setMode] = useState('and');
  const [severity, setSeverity] = useState('');
  const [source, setSource] = useState('');
  const [component, setComponent] = useState('');
  const [fromTs, setFromTs] = useState('');
  const [toTs, setToTs] = useState('');
  const [limit, setLimit] = useState(20);
  const [offset, setOffset] = useState(0);

  // Active execution state
  const [isLoading, setIsLoading] = useState(false);
  const [searchError, setSearchError] = useState('');
  const [searchResult, setSearchResult] = useState(null);
  const [browserLatencyMs, setBrowserLatencyMs] = useState(null);
  const [hasSearched, setHasSearched] = useState(false);
  const [expandedRows, setExpandedRows] = useState({});

  const refreshHealthAndSources = useCallback(async () => {
    setHealthState('connecting');
    setHealthError('');
    try {
      const health = await checkE3Health();
      setHealthInfo(health);
      if (health.ok) {
        setHealthState('connected');
        try {
          const sources = await fetchE3Sources();
          setAvailableSources(sources);
        } catch {
          // Non-fatal: manual source input remains usable
        }
      } else {
        setHealthState('disconnected');
        setHealthError(health.error || 'E3/Supabase reported unavailable.');
      }
    } catch (err) {
      setHealthState('disconnected');
      setHealthInfo(null);
      setHealthError(err instanceof Error ? err.message : 'Unable to connect to E4 backend.');
    }
  }, []);

  useEffect(() => {
    refreshHealthAndSources();
  }, [refreshHealthAndSources]);

  const validateForm = (opts) => {
    const qVal = (opts.q ?? queryText).trim();
    const sevVal = opts.severity ?? severity;
    const srcVal = (opts.source ?? source).trim();
    const compVal = (opts.component ?? component).trim();
    const fromRaw = String(opts.from ?? fromTs).trim();
    const toRaw = String(opts.to ?? toTs).trim();

    if (!qVal && !sevVal && !srcVal && !compVal && !fromRaw && !toRaw) {
      return 'Enter a search term or choose at least one filter (severity, source, component, or timestamp range).';
    }

    let parsedFrom = null;
    if (fromRaw !== '') {
      if (!/^\d+$/.test(fromRaw)) {
        return 'Start timestamp must be a non-negative integer (Unix epoch seconds).';
      }
      parsedFrom = Number(fromRaw);
    }

    let parsedTo = null;
    if (toRaw !== '') {
      if (!/^\d+$/.test(toRaw)) {
        return 'End timestamp must be a non-negative integer (Unix epoch seconds).';
      }
      parsedTo = Number(toRaw);
    }

    if (parsedFrom !== null && parsedTo !== null && parsedFrom > parsedTo) {
      return 'Invalid timestamp range: Start timestamp cannot be greater than End timestamp.';
    }

    return '';
  };

  const executeSearch = async (overrides = {}) => {
    const nextParams = {
      q: overrides.q !== undefined ? overrides.q : queryText,
      mode: overrides.mode !== undefined ? overrides.mode : mode,
      severity: overrides.severity !== undefined ? overrides.severity : severity,
      source: overrides.source !== undefined ? overrides.source : source,
      component: overrides.component !== undefined ? overrides.component : component,
      from: overrides.from !== undefined ? overrides.from : fromTs,
      to: overrides.to !== undefined ? overrides.to : toTs,
      limit: overrides.limit !== undefined ? overrides.limit : limit,
      offset: overrides.offset !== undefined ? overrides.offset : 0
    };

    const validationMsg = validateForm(nextParams);
    if (validationMsg) {
      setSearchError(validationMsg);
      return;
    }

    setIsLoading(true);
    setSearchError('');
    setHasSearched(true);
    setExpandedRows({});

    try {
      const { data, browserLatencyMs: bMs } = await searchE3Logs(nextParams);
      setOffset(nextParams.offset);
      setSearchResult(data);
      setBrowserLatencyMs(bMs);
      if (healthState !== 'connected') {
        setHealthState('connected');
        setHealthError('');
      }
    } catch (err) {
      setSearchResult(null);
      setBrowserLatencyMs(null);
      setSearchError(err instanceof Error ? err.message : 'Search request failed.');
      if (err && (err.code === 'NETWORK_ERROR' || err.code === 'TIMEOUT' || err.status === 503)) {
        setHealthState('disconnected');
      }
    } finally {
      setIsLoading(false);
    }
  };

  const handleSubmit = (e) => {
    e.preventDefault();
    executeSearch({ offset: 0 });
  };

  const handleClear = () => {
    setQueryText('');
    setMode('and');
    setSeverity('');
    setSource('');
    setComponent('');
    setFromTs('');
    setToTs('');
    setLimit(20);
    setOffset(0);
    setSearchError('');
    setSearchResult(null);
    setBrowserLatencyMs(null);
    setHasSearched(false);
    setExpandedRows({});
  };

  const handlePageSizeChange = (newLimit) => {
    setLimit(newLimit);
    if (hasSearched && !validateForm({})) {
      executeSearch({ limit: newLimit, offset: 0 });
    } else {
      setOffset(0);
    }
  };

  const toggleRowExpand = (rowKey) => {
    setExpandedRows((prev) => ({ ...prev, [rowKey]: !prev[rowKey] }));
  };

  const totalMatches = searchResult ? Number(searchResult.total_matches || 0) : 0;
  const returnedCount = searchResult ? Number(searchResult.count || 0) : 0;
  const candidateCount = searchResult ? Number(searchResult.candidate_count || 0) : 0;
  const currentPage = Math.floor(offset / limit) + 1;
  const totalPages = Math.max(1, Math.ceil(totalMatches / limit));
  const hasPrevPage = offset > 0;
  const hasNextPage = offset + limit < totalMatches;
  const results = searchResult && Array.isArray(searchResult.results) ? searchResult.results : [];

  return (
    <div className="grid grid-cols-12 gap-6 w-full">
      {/* Left 8 Cols: E3 Query Form, Connection Bar & Results */}
      <div className="col-span-12 xl:col-span-8 flex flex-col gap-6">
        {/* Backend Health Status Bar */}
        <div className="rounded-2xl px-5 py-3.5 border border-[#E5E0D8] bg-[#FFFFFF] shadow-sm flex flex-wrap items-center justify-between gap-3">
          <div className="flex items-center gap-3">
            <div className="flex items-center gap-2 text-xs font-mono font-bold uppercase tracking-wider text-[#262624]">
              <Server className="w-4 h-4 text-[#887B70]" />
              <span>E4 → E3 → Supabase Status:</span>
            </div>

            {healthState === 'connected' && (
              <span className="inline-flex items-center gap-1.5 px-3 py-1 rounded-full text-xs font-mono font-medium bg-[#EFF5F1] text-[#2F684A] border border-[#C5DDD0]">
                <span className="w-2 h-2 rounded-full bg-[#2F684A]" />
                Connected (PostgreSQL + Index Ready)
              </span>
            )}
            {healthState === 'connecting' && (
              <span className="inline-flex items-center gap-1.5 px-3 py-1 rounded-full text-xs font-mono font-medium bg-[#F2EFE7] text-[#706D67] border border-[#E5E0D8]">
                <Loader2 className="w-3 h-3 animate-spin" />
                Connecting…
              </span>
            )}
            {healthState === 'disconnected' && (
              <span className="inline-flex items-center gap-1.5 px-3 py-1 rounded-full text-xs font-mono font-medium bg-[#FDF1ED] text-[#9E3B24] border border-[#E7BFB5]">
                <span className="w-2 h-2 rounded-full bg-[#9E3B24]" />
                Disconnected
              </span>
            )}
          </div>

          <div className="flex items-center gap-3 text-xs font-mono text-[#706D67]">
            {healthState === 'connected' && healthInfo && typeof healthInfo.checkMs === 'number' && (
              <span>Health check: {healthInfo.checkMs.toFixed(1)} ms</span>
            )}
            {healthState === 'disconnected' && healthError && (
              <span className="text-[#9E3B24] max-w-md truncate" title={healthError}>
                {healthError}
              </span>
            )}
            <button
              type="button"
              onClick={refreshHealthAndSources}
              disabled={healthState === 'connecting'}
              className="inline-flex items-center gap-1.5 px-3 py-1 rounded-full border border-[#E5E0D8] bg-[#FAF9F6] hover:bg-[#F2EFE7] text-[#262624] font-medium transition-colors disabled:opacity-50"
            >
              <RefreshCw className={`w-3 h-3 ${healthState === 'connecting' ? 'animate-spin' : ''}`} />
              <span>Retry</span>
            </button>
          </div>
        </div>

        {/* Search & Filters Card */}
        <form
          onSubmit={handleSubmit}
          className="rounded-2xl p-6 border border-[#E5E0D8] bg-[#FFFFFF] shadow-sm flex flex-col gap-5"
        >
          <div className="flex flex-wrap items-center justify-between gap-2">
            <div>
              <h2 className="text-xs font-mono font-bold uppercase tracking-wider text-[#262624] flex items-center gap-2">
                <Search className="w-4 h-4 text-[#887B70]" />
                <span>E3 Indexed Query Retrieval (Live Supabase)</span>
              </h2>
              <p className="text-xs text-[#706D67] mt-0.5">
                Queries <code className="font-mono bg-[#F2EFE7] px-1 rounded">public.index_term</code> and{' '}
                <code className="font-mono bg-[#F2EFE7] px-1 rounded">public.record_term</code> via E4 HTTP API
              </p>
            </div>

            {/* Match Mode Switcher */}
            <div className="flex items-center gap-2 text-xs font-mono">
              <span className="text-[#706D67]">Match Mode:</span>
              <div className="flex items-center border border-[#E5E0D8] bg-[#FAF9F6] rounded-full p-0.5">
                {['and', 'or'].map((m) => (
                  <button
                    key={m}
                    type="button"
                    onClick={() => setMode(m)}
                    className={`px-3 py-0.5 rounded-full uppercase font-semibold transition-colors ${
                      mode === m
                        ? 'bg-[#262624] text-[#FAF9F6]'
                        : 'text-[#706D67] hover:text-[#262624]'
                    }`}
                  >
                    {m}
                  </button>
                ))}
              </div>
            </div>
          </div>

          {/* Primary Search Bar */}
          <div className="flex flex-col sm:flex-row gap-3">
            <div className="relative flex-1">
              <Search className="w-4 h-4 text-[#887B70] absolute left-3.5 top-3" />
              <input
                type="text"
                aria-label="Search log query"
                value={queryText}
                onChange={(e) => setQueryText(e.target.value)}
                placeholder='Search terms (e.g. database, disk error, connection broken)...'
                className="w-full border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl pl-10 pr-4 py-2.5 text-sm font-mono text-[#262624] placeholder-[#706D67]/70 focus:outline-none focus:border-[#262624] transition-colors"
              />
            </div>

            <div className="flex items-center gap-2">
              <button
                type="submit"
                disabled={isLoading}
                className="inline-flex items-center justify-center gap-2 px-6 py-2.5 rounded-full bg-[#262624] hover:bg-[#3D3A36] disabled:bg-[#887B70] text-[#FAF9F6] text-xs font-medium transition-colors shadow-xs"
              >
                {isLoading ? <Loader2 className="w-3.5 h-3.5 animate-spin" /> : <Search className="w-3.5 h-3.5" />}
                <span>{isLoading ? 'Searching…' : 'Search'}</span>
              </button>

              <button
                type="button"
                onClick={handleClear}
                disabled={isLoading}
                className="px-4 py-2.5 rounded-full border border-[#E5E0D8] bg-white hover:bg-[#F2EFE7] text-[#262624] text-xs font-medium transition-colors"
              >
                Clear
              </button>
            </div>
          </div>

          {/* Quick Real-Query Presets */}
          <div className="flex flex-wrap items-center gap-2 text-xs font-mono">
            <span className="text-[#706D67]">Quick queries:</span>
            {SAMPLE_QUERIES.map((sample) => (
              <button
                key={sample.label}
                type="button"
                disabled={isLoading}
                onClick={() => {
                  setQueryText(sample.q);
                  setMode(sample.mode);
                  executeSearch({ q: sample.q, mode: sample.mode, offset: 0 });
                }}
                className="px-2.5 py-1 rounded-full border border-[#E5E0D8] bg-[#FAF9F6] hover:bg-[#F2EFE7] text-[#262624] transition-colors"
              >
                {sample.label}
              </button>
            ))}
          </div>

          {/* Secondary Filters Grid */}
          <div className="pt-4 border-t border-[#E5E0D8] grid grid-cols-1 sm:grid-cols-2 lg:grid-cols-3 gap-3.5">
            <div className="flex flex-col gap-1">
              <label className="text-[11px] font-mono font-medium text-[#706D67] flex items-center gap-1">
                <Filter className="w-3 h-3" />
                Severity
              </label>
              <select
                aria-label="Severity filter"
                value={severity}
                onChange={(e) => setSeverity(e.target.value)}
                className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs font-mono text-[#262624] focus:outline-none focus:border-[#262624]"
              >
                {SEVERITY_OPTIONS.map((opt) => (
                  <option key={opt.value || 'all'} value={opt.value}>
                    {opt.label}
                  </option>
                ))}
              </select>
            </div>

            <div className="flex flex-col gap-1">
              <label className="text-[11px] font-mono font-medium text-[#706D67]">
                Source Dataset {availableSources.length > 0 ? `(${availableSources.length})` : ''}
              </label>
              {availableSources.length > 0 ? (
                <select
                  aria-label="Source dataset filter"
                  value={source}
                  onChange={(e) => setSource(e.target.value)}
                  className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs font-mono text-[#262624] focus:outline-none focus:border-[#262624]"
                >
                  <option value="">All Sources ({availableSources.length})</option>
                  {availableSources.map((src) => (
                    <option key={src} value={src}>
                      {src}
                    </option>
                  ))}
                </select>
              ) : (
                <input
                  type="text"
                  aria-label="Source dataset filter"
                  value={source}
                  onChange={(e) => setSource(e.target.value)}
                  placeholder="e.g. Android, Hadoop, CustomApp"
                  className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs font-mono text-[#262624] placeholder-[#706D67]/70 focus:outline-none focus:border-[#262624]"
                />
              )}
            </div>

            <div className="flex flex-col gap-1">
              <label className="text-[11px] font-mono font-medium text-[#706D67]">
                Component
              </label>
              <input
                type="text"
                aria-label="Component filter"
                value={component}
                onChange={(e) => setComponent(e.target.value)}
                placeholder="e.g. WindowManager, Backend"
                className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs font-mono text-[#262624] placeholder-[#706D67]/70 focus:outline-none focus:border-[#262624]"
              />
            </div>

            <div className="flex flex-col gap-1">
              <label className="text-[11px] font-mono font-medium text-[#706D67] flex items-center gap-1">
                <Clock className="w-3 h-3" />
                Start Timestamp (Epoch sec)
              </label>
              <input
                type="number"
                min={0}
                aria-label="Start timestamp"
                value={fromTs}
                onChange={(e) => setFromTs(e.target.value)}
                placeholder="e.g. 1 (excludes NULLs)"
                className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs font-mono text-[#262624] placeholder-[#706D67]/70 focus:outline-none focus:border-[#262624]"
              />
            </div>

            <div className="flex flex-col gap-1">
              <label className="text-[11px] font-mono font-medium text-[#706D67] flex items-center gap-1">
                <Clock className="w-3 h-3" />
                End Timestamp (Epoch sec)
              </label>
              <input
                type="number"
                min={0}
                aria-label="End timestamp"
                value={toTs}
                onChange={(e) => setToTs(e.target.value)}
                placeholder="e.g. 1494893381"
                className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs font-mono text-[#262624] placeholder-[#706D67]/70 focus:outline-none focus:border-[#262624]"
              />
            </div>

            <div className="flex flex-col gap-1">
              <label className="text-[11px] font-mono font-medium text-[#706D67]">
                Page Size
              </label>
              <select
                aria-label="Page size"
                value={limit}
                onChange={(e) => handlePageSizeChange(Number(e.target.value))}
                className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs font-mono text-[#262624] focus:outline-none focus:border-[#262624]"
              >
                {PAGE_SIZE_OPTIONS.map((sz) => (
                  <option key={sz} value={sz}>
                    {sz} records / page
                  </option>
                ))}
              </select>
            </div>
          </div>
        </form>

        {/* Error Display */}
        {searchError && (
          <div
            role="alert"
            className="rounded-2xl p-4 border border-[#E7BFB5] bg-[#FDF1ED] text-[#9E3B24] flex items-start gap-3 text-xs font-mono"
          >
            <AlertCircle className="w-4 h-4 shrink-0 mt-0.5" />
            <div>
              <div className="font-bold">Search Error</div>
              <div className="mt-0.5">{searchError}</div>
            </div>
          </div>
        )}

        {/* Search Results Card */}
        <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-[#FFFFFF] shadow-sm flex flex-col gap-4">
          <div className="flex flex-wrap items-center justify-between gap-3">
            <div>
              <h3 className="text-xs font-mono font-bold uppercase tracking-wider text-[#262624]">
                Search Results
              </h3>
              <p className="text-xs text-[#706D67] mt-0.5 font-mono">
                {searchResult
                  ? `Showing ${returnedCount === 0 ? 0 : offset + 1}–${offset + returnedCount} of ${totalMatches} matches`
                  : 'Submit a query above to retrieve real log records from Supabase'}
              </p>
            </div>

            {/* Pagination Controls */}
            {searchResult && totalMatches > 0 && (
              <div className="flex items-center gap-2 text-xs font-mono">
                <button
                  type="button"
                  disabled={!hasPrevPage || isLoading}
                  onClick={() => executeSearch({ offset: Math.max(0, offset - limit) })}
                  className="inline-flex items-center gap-1 px-3 py-1 rounded-full border border-[#E5E0D8] bg-white hover:bg-[#F2EFE7] text-[#262624] disabled:opacity-40 transition-colors"
                >
                  <ChevronLeft className="w-3.5 h-3.5" />
                  <span>Previous</span>
                </button>
                <span className="px-2 text-[#706D67]">
                  Page <strong className="text-[#262624]">{currentPage}</strong> of{' '}
                  <strong className="text-[#262624]">{totalPages}</strong>
                </span>
                <button
                  type="button"
                  disabled={!hasNextPage || isLoading}
                  onClick={() => executeSearch({ offset: offset + limit })}
                  className="inline-flex items-center gap-1 px-3 py-1 rounded-full border border-[#E5E0D8] bg-white hover:bg-[#F2EFE7] text-[#262624] disabled:opacity-40 transition-colors"
                >
                  <span>Next</span>
                  <ChevronRight className="w-3.5 h-3.5" />
                </button>
              </div>
            )}
          </div>

          {isLoading ? (
            <div className="py-12 flex flex-col items-center justify-center gap-2 text-xs font-mono text-[#706D67]">
              <Loader2 className="w-5 h-5 animate-spin text-[#262624]" />
              <span>Querying E4 → E3 → Supabase PostgreSQL…</span>
            </div>
          ) : !hasSearched ? (
            <div className="rounded-xl border border-[#E5E0D8] bg-[#FAF9F6] p-8 text-center text-xs font-mono text-[#706D67]">
              No query executed yet. Try searching for <strong>database</strong>,{' '}
              <strong>connection broken</strong>, or filtering by severity and source dataset.
            </div>
          ) : results.length === 0 && !searchError ? (
            <div className="rounded-xl border border-[#E5E0D8] bg-[#FAF9F6] p-8 text-center text-xs font-mono text-[#706D67]">
              <div className="font-semibold text-[#262624] mb-1">0 matching log records found</div>
              <div>
                All terms were resolved via the Supabase inverted index (`public.index_term` / `public.record_term`).
                Try switching Match Mode to <strong>OR</strong> or broadening your filters.
              </div>
            </div>
          ) : (
            <div className="space-y-3">
              {results.map((rec) => {
                const rowKey = rec.record_id || String(rec.id);
                const msg = rec.message || '';
                const isLong = msg.length > 180;
                const isExpanded = Boolean(expandedRows[rowKey]);
                const displayedMessage = isLong && !isExpanded ? `${msg.slice(0, 180)}…` : msg;

                return (
                  <article
                    key={rowKey}
                    className="rounded-xl border border-[#E5E0D8] bg-[#FAF9F6] p-4 hover:border-[#887B70] transition-colors"
                  >
                    <div className="flex flex-wrap items-center justify-between gap-2 mb-2">
                      <div className="flex flex-wrap items-center gap-2 font-mono text-xs">
                        <span className="font-bold text-[#262624] bg-white px-2.5 py-0.5 rounded-full border border-[#E5E0D8]">
                          {rec.record_id || `#${rec.id}`}
                        </span>
                        <span
                          className={`px-2.5 py-0.5 rounded-full border font-semibold text-[11px] ${getSeverityBadgeClass(
                            rec.severity
                          )}`}
                        >
                          {rec.severity || 'UNKNOWN'}
                        </span>
                        <span className="px-2.5 py-0.5 rounded-full bg-[#F2EFE7] border border-[#E5E0D8] text-[#262624]">
                          {rec.source_dataset}
                          {rec.component ? ` / ${rec.component}` : ''}
                        </span>
                        {rec.event_id && (
                          <span className="text-[11px] text-[#706D67]">Event: {rec.event_id}</span>
                        )}
                      </div>

                      <div className="text-[11px] font-mono text-[#706D67]">
                        {formatEpochUtc(rec.timestamp, rec.timestamp_is_complete)}
                      </div>
                    </div>

                    <p className="font-mono text-xs text-[#262624] leading-relaxed break-words whitespace-pre-wrap">
                      {displayedMessage}
                    </p>

                    {isLong && (
                      <button
                        type="button"
                        onClick={() => toggleRowExpand(rowKey)}
                        className="mt-2 inline-flex items-center gap-1 text-[11px] font-mono font-semibold text-[#887B70] hover:text-[#262624]"
                      >
                        {isExpanded ? (
                          <>
                            <ChevronUp className="w-3.5 h-3.5" />
                            <span>Collapse message</span>
                          </>
                        ) : (
                          <>
                            <ChevronDown className="w-3.5 h-3.5" />
                            <span>Expand full message ({msg.length} chars)</span>
                          </>
                        )}
                      </button>
                    )}
                  </article>
                );
              })}
            </div>
          )}
        </div>
      </div>

      {/* Right 4 Cols: Real E3 Query Statistics & Pipeline Info */}
      <div className="col-span-12 xl:col-span-4 flex flex-col gap-6">
        <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-[#FFFFFF] shadow-sm">
          <h3 className="text-xs font-mono font-bold uppercase tracking-wider text-[#262624] mb-4 flex items-center gap-2">
            <Activity className="w-4 h-4 text-[#887B70]" />
            E3 Query Statistics
          </h3>

          <div className="grid grid-cols-2 gap-3 font-mono">
            <div className="p-3.5 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
              <div className="text-[11px] text-[#706D67]">Total Matches</div>
              <div className="text-xl font-bold text-[#262624]">
                {searchResult ? totalMatches : '—'}
              </div>
              <div className="text-[10px] text-[#706D67]">Before pagination</div>
            </div>

            <div className="p-3.5 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
              <div className="text-[11px] text-[#706D67]">Candidate IDs</div>
              <div className="text-xl font-bold text-[#262624]">
                {searchResult ? candidateCount : '—'}
              </div>
              <div className="text-[10px] text-[#706D67]">Via record_term</div>
            </div>

            <div className="p-3.5 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
              <div className="text-[11px] text-[#706D67]">Returned Rows</div>
              <div className="text-xl font-bold text-[#262624]">
                {searchResult ? returnedCount : '—'}
              </div>
              <div className="text-[10px] text-[#706D67]">Current page</div>
            </div>

            <div className="p-3.5 rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]">
              <div className="text-[11px] text-[#706D67]">E3 / DB Latency</div>
              <div className="text-xl font-bold text-[#262624]">
                {searchResult && typeof searchResult.latency_ms === 'number'
                  ? `${searchResult.latency_ms.toFixed(1)} ms`
                  : '—'}
              </div>
              <div className="text-[10px] text-[#706D67]">Backend query time</div>
            </div>
          </div>

          <div className="mt-4 pt-4 border-t border-[#E5E0D8] space-y-2 font-mono text-xs">
            <div className="flex justify-between text-[#706D67]">
              <span>Browser Round-Trip:</span>
              <span className="font-semibold text-[#262624]">
                {browserLatencyMs !== null ? `${browserLatencyMs.toFixed(1)} ms` : '—'}
              </span>
            </div>
            <div className="flex justify-between text-[#706D67]">
              <span>DB Connect Time:</span>
              <span className="font-semibold text-[#262624]">
                {searchResult && typeof searchResult.connect_ms === 'number'
                  ? `${searchResult.connect_ms.toFixed(1)} ms`
                  : '—'}
              </span>
            </div>
            <div className="flex justify-between text-[#706D67]">
              <span>Candidate Retrieval:</span>
              <span className="font-semibold text-[#262624]">
                {searchResult && typeof searchResult.candidate_ms === 'number'
                  ? `${searchResult.candidate_ms.toFixed(1)} ms`
                  : '—'}
              </span>
            </div>
            <div className="flex justify-between text-[#706D67]">
              <span>Log Fetch + Filter:</span>
              <span className="font-semibold text-[#262624]">
                {searchResult && typeof searchResult.fetch_ms === 'number'
                  ? `${searchResult.fetch_ms.toFixed(1)} ms`
                  : '—'}
              </span>
            </div>
          </div>

          {searchResult && searchResult.query && (
            <div className="mt-4 pt-4 border-t border-[#E5E0D8] font-mono text-xs">
              <div className="text-[#706D67] mb-1.5">Normalized Tokens (ls::tokenize):</div>
              <div className="flex flex-wrap gap-1.5">
                {searchResult.query.tokens && searchResult.query.tokens.length > 0 ? (
                  searchResult.query.tokens.map((tok) => (
                    <span
                      key={tok}
                      className="px-2.5 py-0.5 rounded-full border border-[#E5E0D8] bg-[#F2EFE7] text-[#262624]"
                    >
                      {tok}
                    </span>
                  ))
                ) : (
                  <span className="text-[#706D67]">Filter-only query (no keyword tokens)</span>
                )}
              </div>
            </div>
          )}
        </div>

        <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-[#FFFFFF] shadow-sm flex flex-col gap-3">
          <div className="flex items-center justify-between">
            <span className="text-xs font-mono font-bold uppercase text-[#262624] tracking-wider flex items-center gap-1.5">
              <Database className="w-4 h-4 text-[#887B70]" />
              Live Execution Path
            </span>
            <span className="text-[10px] font-mono px-2 py-0.5 rounded-full bg-[#F2EFE7] text-[#706D67] border border-[#E5E0D8]">
              PostgreSQL
            </span>
          </div>

          <div className="rounded-xl p-3 border border-[#E5E0D8] bg-[#F2EFE7] font-mono text-[11px] space-y-1.5 text-[#262624]">
            <div className="p-2 rounded border border-[#E5E0D8] bg-white">
              1. React UI → E4 HTTP (<code className="text-[#887B70]">GET /search</code>)
            </div>
            <div className="p-2 rounded border border-[#E5E0D8] bg-white">
              2. E4 Worker Pool → E3 (<code className="text-[#887B70]">ls::search_logs</code>)
            </div>
            <div className="p-2 rounded border border-[#E5E0D8] bg-white">
              3. E3 → <code className="text-[#887B70]">public.index_term</code> &amp;{' '}
              <code className="text-[#887B70]">public.record_term</code>
            </div>
            <div className="p-2 rounded border border-[#887B70] bg-[#FAF9F6] font-semibold flex items-center gap-1.5">
              <CheckCircle2 className="w-3.5 h-3.5 text-[#887B70]" />
              <span>4. Join public.logs → Paginated JSON</span>
            </div>
          </div>
        </div>
      </div>
    </div>
  );
}
