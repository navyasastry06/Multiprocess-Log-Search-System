import React, { useCallback, useEffect, useRef, useState } from 'react';
import {
  AlertCircle,
  ArrowLeft,
  ChevronDown,
  ChevronLeft,
  ChevronRight,
  ChevronUp,
  Loader2,
  Lock,
  ShieldCheck
} from 'lucide-react';
import SearchControls from '../components/SearchControls';
import {
  fetchPublicSources,
  searchPublicLogs
} from '../services/e4Api';
import {
  formatEpochUtc,
  getSeverityBadgeClass,
  hasSearchCriteria,
  normalizeLimit,
  normalizeOffset,
  validateSearchForm
} from '../utils/searchValidation';

export default function SearchResultsPage({
  urlParams,
  authSession,
  onSyncUrlParams,
  onNavigate
}) {
  const [availableSources, setAvailableSources] = useState([]);
  const [formValues, setFormValues] = useState({
    q: urlParams.q || '',
    mode: urlParams.mode || 'and',
    severity: urlParams.severity || '',
    source: urlParams.source || '',
    component: urlParams.component || '',
    from: urlParams.from || '',
    to: urlParams.to || '',
    limit: normalizeLimit(urlParams.limit)
  });

  const [validationError, setValidationError] = useState('');
  const [isLoading, setIsLoading] = useState(false);
  const [searchError, setSearchError] = useState('');
  const [searchResult, setSearchResult] = useState(null);
  const [expandedRows, setExpandedRows] = useState({});

  const activeControllerRef = useRef(null);
  const searchSeqRef = useRef(0);

  // Sync local controlled inputs when URL parameters change (e.g. Back/Forward or pagination)
  useEffect(() => {
    setFormValues({
      q: urlParams.q || '',
      mode: urlParams.mode || 'and',
      severity: urlParams.severity || '',
      source: urlParams.source || '',
      component: urlParams.component || '',
      from: urlParams.from || '',
      to: urlParams.to || '',
      limit: normalizeLimit(urlParams.limit)
    });
  }, [
    urlParams.q,
    urlParams.mode,
    urlParams.severity,
    urlParams.source,
    urlParams.component,
    urlParams.from,
    urlParams.to,
    urlParams.limit
  ]);

  const loadSources = useCallback(async (signal) => {
    try {
      const sources = await fetchPublicSources({ signal });
      if (!signal?.aborted) setAvailableSources(sources);
    } catch {
      // Manual source input stays usable
    }
  }, []);

  useEffect(() => {
    const controller = new AbortController();
    loadSources(controller.signal);
    return () => {
      controller.abort();
      if (activeControllerRef.current) activeControllerRef.current.abort();
    };
  }, [loadSources]);

  // Execute public search whenever URL query state changes
  useEffect(() => {
    if (!hasSearchCriteria(urlParams)) {
      if (activeControllerRef.current) {
        activeControllerRef.current.abort();
        activeControllerRef.current = null;
      }
      setSearchResult(null);
      setSearchError('');
      setValidationError('');
      setIsLoading(false);
      return;
    }

    const vErr = validateSearchForm(urlParams);
    if (vErr) {
      setValidationError(vErr);
      setSearchResult(null);
      setIsLoading(false);
      return;
    }

    if (activeControllerRef.current) {
      activeControllerRef.current.abort();
    }
    const controller = new AbortController();
    activeControllerRef.current = controller;
    const seq = ++searchSeqRef.current;

    setValidationError('');
    setSearchError('');
    setIsLoading(true);
    setExpandedRows({});

    searchPublicLogs(
      {
        q: urlParams.q,
        mode: urlParams.mode,
        severity: urlParams.severity,
        source: urlParams.source,
        component: urlParams.component,
        from: urlParams.from,
        to: urlParams.to,
        limit: normalizeLimit(urlParams.limit),
        offset: normalizeOffset(urlParams.offset)
      },
      { signal: controller.signal }
    )
      .then(({ data }) => {
        if (seq !== searchSeqRef.current) return;
        setSearchResult(data);
      })
      .catch((err) => {
        if (err && err.isAborted) return;
        if (seq !== searchSeqRef.current) return;
        setSearchResult(null);
        const msg = err instanceof Error ? err.message : 'Search request failed.';
        const retryHint = err && err.retryAfter ? ` (Retry after ${err.retryAfter}s)` : '';
        setSearchError(`${msg}${retryHint}`);
      })
      .finally(() => {
        if (seq === searchSeqRef.current) {
          setIsLoading(false);
          activeControllerRef.current = null;
        }
      });
  }, [
    urlParams.q,
    urlParams.mode,
    urlParams.severity,
    urlParams.source,
    urlParams.component,
    urlParams.from,
    urlParams.to,
    urlParams.limit,
    urlParams.offset
  ]);

  const handleFormSubmit = (e) => {
    e.preventDefault();
    const err = validateSearchForm(formValues);
    if (err) {
      setValidationError(err);
      return;
    }
    setValidationError('');
    onSyncUrlParams({ ...formValues, offset: 0 });
  };

  const handlePageSizeChange = (newLimit) => {
    if (isLoading) return;
    const normalized = normalizeLimit(newLimit);
    if (hasSearchCriteria(urlParams) && !validateSearchForm(urlParams)) {
      onSyncUrlParams({
        q: urlParams.q,
        mode: urlParams.mode,
        severity: urlParams.severity,
        source: urlParams.source,
        component: urlParams.component,
        from: urlParams.from,
        to: urlParams.to,
        limit: normalized,
        offset: 0
      });
    } else {
      setFormValues((prev) => ({ ...prev, limit: normalized }));
    }
  };

  const handleClear = () => {
    if (activeControllerRef.current) {
      activeControllerRef.current.abort();
      activeControllerRef.current = null;
    }
    searchSeqRef.current += 1;
    const empty = {
      q: '',
      mode: 'and',
      severity: '',
      source: '',
      component: '',
      from: '',
      to: '',
      limit: 20,
      offset: 0
    };
    setFormValues(empty);
    setValidationError('');
    setSearchError('');
    setSearchResult(null);
    setExpandedRows({});
    onSyncUrlParams(empty);
  };

  const toggleRow = (rowKey) => {
    setExpandedRows((prev) => ({ ...prev, [rowKey]: !prev[rowKey] }));
  };

  const results = searchResult && Array.isArray(searchResult.results) ? searchResult.results : [];
  const totalMatches = searchResult ? Number(searchResult.total_matches || 0) : 0;
  const returnedCount = searchResult ? Number(searchResult.count || 0) : 0;
  const activeLimit =
    searchResult && searchResult.query && Number(searchResult.query.limit) > 0
      ? Number(searchResult.query.limit)
      : normalizeLimit(urlParams.limit);
  const activeOffset =
    searchResult && searchResult.query && typeof searchResult.query.offset === 'number'
      ? Number(searchResult.query.offset)
      : normalizeOffset(urlParams.offset);
  const currentPage = Math.floor(activeOffset / activeLimit) + 1;
  const totalPages = Math.max(1, Math.ceil(totalMatches / activeLimit));
  const hasPrev = activeOffset > 0;
  const hasNext = activeOffset + activeLimit < totalMatches;

  const goToOffset = (nextOffset) => {
    if (isLoading) return;
    onSyncUrlParams({
      q: urlParams.q,
      mode: urlParams.mode,
      severity: urlParams.severity,
      source: urlParams.source,
      component: urlParams.component,
      from: urlParams.from,
      to: urlParams.to,
      limit: activeLimit,
      offset: Math.max(0, nextOffset)
    });
  };

  return (
    <div className="min-h-screen bg-[#FAF9F6] text-[#262624] font-sans antialiased flex flex-col selection:bg-[#262624] selection:text-[#FAF9F6]">
      {/* Header */}
      <header className="sticky top-0 z-40 bg-[#FAF9F6]/90 backdrop-blur-md border-b border-[#E5E0D8]">
        <div className="max-w-7xl mx-auto px-6 h-16 flex items-center justify-between gap-4">
          <div className="flex items-center gap-3">
            <button
              type="button"
              onClick={() => onNavigate('landing')}
              className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-full border border-[#E5E0D8] bg-white hover:bg-[#F2EFE7] text-xs font-medium text-[#262624] transition-colors"
            >
              <ArrowLeft className="w-3.5 h-3.5" />
              <span>Home</span>
            </button>

            <div className="w-8 h-8 rounded-lg bg-[#262624] text-white flex items-center justify-center font-mono font-bold text-xs tracking-wider">
              LS
            </div>

            <div className="hidden sm:block">
              <div className="font-semibold text-sm tracking-tight text-[#262624]">
                Multiprocess Log Search System
              </div>
              <div className="text-[11px] text-[#706D67]">Search Results</div>
            </div>
          </div>

          <div className="flex items-center gap-3">
            {authSession && authSession.authenticated ? (
              <button
                type="button"
                onClick={() => onNavigate('admin')}
                className="inline-flex items-center gap-1.5 rounded-full bg-[#262624] hover:bg-[#3D3A36] text-[#FAF9F6] text-xs font-medium px-4 py-2 transition-colors"
              >
                <ShieldCheck className="w-3.5 h-3.5" />
                <span>Admin Dashboard</span>
              </button>
            ) : (
              <button
                type="button"
                onClick={() => onNavigate('login')}
                className="inline-flex items-center gap-1.5 rounded-full border border-[#E5E0D8] bg-white hover:bg-[#F2EFE7] text-[#262624] text-xs font-medium px-4 py-2 transition-colors"
              >
                <Lock className="w-3.5 h-3.5 text-[#887B70]" />
                <span>Admin Sign In</span>
              </button>
            )}
          </div>
        </div>
      </header>

      <main className="flex-1 max-w-7xl w-full mx-auto px-6 py-6 flex flex-col gap-5">
        {/* Preserved Search & Filters Bar */}
        <SearchControls
          values={formValues}
          availableSources={availableSources}
          isLoading={isLoading}
          validationError={validationError}
          submitLabel="Update Search"
          showPageSize={true}
          compact={true}
          onChange={(next) => {
            setFormValues(next);
            if (validationError) setValidationError('');
          }}
          onSubmit={handleFormSubmit}
          onClear={handleClear}
          onPageSizeChange={handlePageSizeChange}
        />

        {/* Error Banner */}
        {searchError && (
          <div
            role="alert"
            className="rounded-2xl p-4 border border-[#E7BFB5] bg-[#FDF1ED] text-[#9E3B24] flex items-start gap-3 text-xs font-mono"
          >
            <AlertCircle className="w-4 h-4 shrink-0 mt-0.5" />
            <div>
              <div className="font-bold">Unable to complete search</div>
              <div className="mt-0.5">{searchError}</div>
            </div>
          </div>
        )}

        {/* Structured Log Results Card */}
        <section className="rounded-2xl border border-[#E5E0D8] bg-white shadow-sm overflow-hidden">
          <div className="px-6 py-4 border-b border-[#E5E0D8] flex flex-wrap items-center justify-between gap-3 bg-[#FAF9F6]">
            <div>
              <h1 className="text-xs font-mono font-bold uppercase tracking-wider text-[#262624]">
                Matching Log Records
              </h1>
              <p className="text-xs text-[#706D67] font-mono mt-0.5">
                {searchResult
                  ? `Showing ${returnedCount === 0 ? 0 : activeOffset + 1}–${
                      activeOffset + returnedCount
                    } of ${totalMatches} matches (${activeLimit} per page)`
                  : hasSearchCriteria(urlParams)
                  ? 'Executing query…'
                  : 'Enter a keyword or choose filters above to search logs.'}
              </p>
            </div>

            {searchResult && totalMatches > 0 && (
              <div className="flex items-center gap-2 text-xs font-mono">
                <button
                  type="button"
                  disabled={!hasPrev || isLoading}
                  onClick={() => goToOffset(Math.max(0, activeOffset - activeLimit))}
                  className="inline-flex items-center gap-1 px-3 py-1.5 rounded-full border border-[#E5E0D8] bg-white hover:bg-[#F2EFE7] text-[#262624] disabled:opacity-40 transition-colors"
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
                  disabled={!hasNext || isLoading}
                  onClick={() => goToOffset(activeOffset + activeLimit)}
                  className="inline-flex items-center gap-1 px-3 py-1.5 rounded-full border border-[#E5E0D8] bg-white hover:bg-[#F2EFE7] text-[#262624] disabled:opacity-40 transition-colors"
                >
                  <span>Next</span>
                  <ChevronRight className="w-3.5 h-3.5" />
                </button>
              </div>
            )}
          </div>

          {isLoading ? (
            <div className="py-16 flex flex-col items-center justify-center gap-2.5 text-xs font-mono text-[#706D67]">
              <Loader2 className="w-5 h-5 animate-spin text-[#262624]" />
              <span>Searching indexed log records…</span>
            </div>
          ) : !hasSearchCriteria(urlParams) ? (
            <div className="p-10 text-center text-xs font-mono text-[#706D67]">
              No active search criteria. Enter a search term or select a filter above.
            </div>
          ) : results.length === 0 && !searchError ? (
            <div className="p-10 text-center text-xs font-mono text-[#706D67]">
              <div className="font-semibold text-[#262624] mb-1">
                0 matching log records found
              </div>
              <div>
                Try switching Match Mode to <strong>OR</strong> or broadening severity, source, or
                timestamp filters.
              </div>
            </div>
          ) : (
            <div className="overflow-x-auto">
              <table className="w-full text-left border-collapse">
                <thead className="bg-[#F2EFE7] border-b border-[#E5E0D8] text-[11px] font-mono uppercase tracking-wider text-[#262624]">
                  <tr>
                    <th className="py-3 px-4 w-10" aria-label="Expand details" />
                    <th className="py-3 px-4 whitespace-nowrap">Record ID</th>
                    <th className="py-3 px-4 whitespace-nowrap">Timestamp</th>
                    <th className="py-3 px-4 whitespace-nowrap">Severity</th>
                    <th className="py-3 px-4 whitespace-nowrap">Source / Component</th>
                    <th className="py-3 px-4 whitespace-nowrap">Event ID</th>
                    <th className="py-3 px-4">Message</th>
                  </tr>
                </thead>
                <tbody className="divide-y divide-[#E5E0D8] font-mono text-xs">
                  {results.map((rec, idx) => {
                    const rowKey = rec.record_id || `row-${activeOffset}-${idx}`;
                    const isExpanded = Boolean(expandedRows[rowKey]);
                    const msg = rec.message || '';
                    const preview = msg.length > 140 ? `${msg.slice(0, 140)}…` : msg;
                    const sourceLabel = rec.source_dataset || rec.source || 'Unknown';

                    return (
                      <React.Fragment key={rowKey}>
                        <tr
                          onClick={() => toggleRow(rowKey)}
                          className="cursor-pointer hover:bg-[#FAF9F6] transition-colors align-top"
                        >
                          <td className="py-3 px-4 text-[#706D67]">
                            <button
                              type="button"
                              aria-label={isExpanded ? 'Collapse log details' : 'Expand log details'}
                              onClick={(e) => {
                                e.stopPropagation();
                                toggleRow(rowKey);
                              }}
                              className="p-0.5 rounded hover:bg-[#E5E0D8]/60 text-[#262624]"
                            >
                              {isExpanded ? (
                                <ChevronUp className="w-4 h-4" />
                              ) : (
                                <ChevronDown className="w-4 h-4" />
                              )}
                            </button>
                          </td>
                          <td className="py-3 px-4 font-semibold text-[#262624] whitespace-nowrap">
                            {rec.record_id || '—'}
                          </td>
                          <td className="py-3 px-4 text-[#706D67] whitespace-nowrap">
                            {formatEpochUtc(rec.timestamp, rec.timestamp_is_complete)}
                          </td>
                          <td className="py-3 px-4 whitespace-nowrap">
                            <span
                              className={`inline-flex px-2.5 py-0.5 rounded-full border font-semibold text-[11px] ${getSeverityBadgeClass(
                                rec.severity
                              )}`}
                            >
                              {rec.severity || 'UNKNOWN'}
                            </span>
                          </td>
                          <td className="py-3 px-4 text-[#262624] whitespace-nowrap">
                            {sourceLabel}
                            {rec.component ? (
                              <span className="text-[#706D67]"> / {rec.component}</span>
                            ) : null}
                          </td>
                          <td className="py-3 px-4 text-[#706D67] whitespace-nowrap">
                            {rec.event_id || '—'}
                          </td>
                          <td className="py-3 px-4 text-[#262624] min-w-[260px] max-w-xl break-words">
                            {preview}
                          </td>
                        </tr>

                        {isExpanded && (
                          <tr className="bg-[#FAF9F6]">
                            <td colSpan={7} className="px-6 py-4 border-t border-[#E5E0D8]">
                              <div className="rounded-xl border border-[#E5E0D8] bg-white p-4 space-y-3">
                                <div className="flex flex-wrap items-center justify-between gap-2 pb-2 border-b border-[#E5E0D8] text-[11px] text-[#706D67]">
                                  <span>
                                    <strong className="text-[#262624]">Record ID:</strong>{' '}
                                    {rec.record_id || '—'}
                                  </span>
                                  <span>
                                    <strong className="text-[#262624]">Dataset:</strong>{' '}
                                    {rec.source_dataset || rec.source || '—'}
                                  </span>
                                  <span>
                                    <strong className="text-[#262624]">Component:</strong>{' '}
                                    {rec.component || '—'}
                                  </span>
                                  <span>
                                    <strong className="text-[#262624]">Event ID:</strong>{' '}
                                    {rec.event_id || '—'}
                                  </span>
                                  <span>
                                    <strong className="text-[#262624]">Epoch:</strong>{' '}
                                    {rec.timestamp ?? 0}
                                  </span>
                                </div>
                                <div>
                                  <div className="text-[11px] font-semibold uppercase tracking-wider text-[#706D67] mb-1">
                                    Full Log Message (Sanitized)
                                  </div>
                                  <pre className="font-mono text-xs text-[#262624] whitespace-pre-wrap break-words bg-[#FAF9F6] border border-[#E5E0D8] rounded-lg p-3">
                                    {msg}
                                  </pre>
                                </div>
                              </div>
                            </td>
                          </tr>
                        )}
                      </React.Fragment>
                    );
                  })}
                </tbody>
              </table>
            </div>
          )}

          {/* Bottom Pagination Bar when results exceed half screen */}
          {searchResult && results.length > 5 && (
            <div className="px-6 py-3.5 border-t border-[#E5E0D8] bg-[#FAF9F6] flex flex-wrap items-center justify-between gap-3 text-xs font-mono">
              <span className="text-[#706D67]">
                Showing {activeOffset + 1}–{activeOffset + returnedCount} of {totalMatches}
              </span>
              <div className="flex items-center gap-2">
                <button
                  type="button"
                  disabled={!hasPrev || isLoading}
                  onClick={() => goToOffset(Math.max(0, activeOffset - activeLimit))}
                  className="inline-flex items-center gap-1 px-3 py-1.5 rounded-full border border-[#E5E0D8] bg-white hover:bg-[#F2EFE7] text-[#262624] disabled:opacity-40 transition-colors"
                >
                  <ChevronLeft className="w-3.5 h-3.5" />
                  <span>Previous</span>
                </button>
                <span className="px-2 text-[#706D67]">
                  Page <strong className="text-[#262624]">{currentPage}</strong> / {totalPages}
                </span>
                <button
                  type="button"
                  disabled={!hasNext || isLoading}
                  onClick={() => goToOffset(activeOffset + activeLimit)}
                  className="inline-flex items-center gap-1 px-3 py-1.5 rounded-full border border-[#E5E0D8] bg-white hover:bg-[#F2EFE7] text-[#262624] disabled:opacity-40 transition-colors"
                >
                  <span>Next</span>
                  <ChevronRight className="w-3.5 h-3.5" />
                </button>
              </div>
            </div>
          )}
        </section>
      </main>
    </div>
  );
}
