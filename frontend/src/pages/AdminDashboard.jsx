import React, { useCallback, useEffect, useRef, useState } from 'react';
import {
  Activity,
  AlertCircle,
  ArrowLeft,
  CheckCircle2,
  ChevronDown,
  ChevronLeft,
  ChevronRight,
  ChevronUp,
  Cpu,
  Database,
  HardDrive,
  Loader2,
  LogOut,
  RefreshCw,
  Search,
  Server,
  ShieldCheck,
  Terminal,
  Trash2,
  Wrench
} from 'lucide-react';
import AdminSimulator from '../components/AdminSimulator';
import SearchControls from '../components/SearchControls';
import {
  checkAdminHealth,
  fetchAdminEngineStatus,
  fetchAdminSources,
  getDisplayApiTarget,
  logoutAdmin,
  searchAdminLogs,
  triggerAdminE1Produce,
  triggerAdminE2Index,
  triggerAdminE5Recover,
  triggerAdminE5Reset
} from '../services/e4Api';
import {
  SEVERITY_OPTIONS,
  buildAdminHash,
  formatEpochUtc,
  getSeverityBadgeClass,
  hasSearchCriteria,
  normalizeLimit,
  normalizeOffset,
  validateSearchForm
} from '../utils/searchValidation';

export default function AdminDashboard({
  authSession,
  adminRouteState,
  onSyncAdminRoute,
  onLoggedOut,
  onSessionExpired,
  onNavigate
}) {
  const adminTab = adminRouteState?.tab || 'DIAGNOSTICS'; // 'DIAGNOSTICS' | 'OPERATIONS' | 'SEARCH' | 'SIMULATOR'
  const urlSearchParams = adminRouteState?.searchParams || {};
  const [isLoggingOut, setIsLoggingOut] = useState(false);

  // Diagnostics state
  const [diagLoading, setDiagLoading] = useState(true);
  const [diagError, setDiagError] = useState('');
  const [adminHealth, setAdminHealth] = useState(null);
  const [engineStatus, setEngineStatus] = useState(null);
  const [adminSources, setAdminSources] = useState([]);

  // E1 / E2 / E5 pipeline operation controls state
  const [producerCount, setProducerCount] = useState(1);
  const [recordsPerProducer, setRecordsPerProducer] = useState(10);
  const [startProducerId, setStartProducerId] = useState(1);
  const [customSeverity, setCustomSeverity] = useState('');
  const [customSource, setCustomSource] = useState('');
  const [customMessage, setCustomMessage] = useState('');
  const [indexMode, setIndexMode] = useState('update');
  const [confirmReset, setConfirmReset] = useState(false);
  const [opBusy, setOpBusy] = useState('');
  const [opError, setOpError] = useState('');
  const [e1Result, setE1Result] = useState(null);
  const [e2Result, setE2Result] = useState(null);
  const [e5Result, setE5Result] = useState(null);
  const [opOutput, setOpOutput] = useState(null);

  // Admin unredacted E3 search state
  const [searchValues, setSearchValues] = useState({
    q: urlSearchParams.q || '',
    mode: urlSearchParams.mode || 'and',
    severity: urlSearchParams.severity || '',
    source: urlSearchParams.source || '',
    component: urlSearchParams.component || '',
    from: urlSearchParams.from || '',
    to: urlSearchParams.to || '',
    limit: normalizeLimit(urlSearchParams.limit)
  });
  const [searchOffset, setSearchOffset] = useState(normalizeOffset(urlSearchParams.offset));
  const [searchValidationErr, setSearchValidationErr] = useState('');
  const [searchLoading, setSearchLoading] = useState(false);
  const [searchError, setSearchError] = useState('');
  const [searchResult, setSearchResult] = useState(null);
  const [searchBrowserMs, setSearchBrowserMs] = useState(null);
  const [expandedRows, setExpandedRows] = useState({});
  const adminSearchCtrlRef = useRef(null);
  const adminSearchSeqRef = useRef(0);

  useEffect(() => {
    setSearchValues({
      q: urlSearchParams.q || '',
      mode: urlSearchParams.mode || 'and',
      severity: urlSearchParams.severity || '',
      source: urlSearchParams.source || '',
      component: urlSearchParams.component || '',
      from: urlSearchParams.from || '',
      to: urlSearchParams.to || '',
      limit: normalizeLimit(urlSearchParams.limit)
    });
    setSearchOffset(normalizeOffset(urlSearchParams.offset));
  }, [
    urlSearchParams.q,
    urlSearchParams.mode,
    urlSearchParams.severity,
    urlSearchParams.source,
    urlSearchParams.component,
    urlSearchParams.from,
    urlSearchParams.to,
    urlSearchParams.limit,
    urlSearchParams.offset
  ]);

  const handleAuthFailure = useCallback(
    (err) => {
      if (err && err.status === 401) {
        onSessionExpired();
        return true;
      }
      return false;
    },
    [onSessionExpired]
  );

  const loadDiagnostics = useCallback(async () => {
    setDiagLoading(true);
    setDiagError('');
    try {
      const [healthRes, statusRes] = await Promise.all([
        checkAdminHealth(),
        fetchAdminEngineStatus()
      ]);
      setAdminHealth(healthRes);
      setEngineStatus(statusRes.data);

      try {
        const sources = await fetchAdminSources();
        setAdminSources(sources);
      } catch (srcErr) {
        if (handleAuthFailure(srcErr)) return;
      }
    } catch (err) {
      if (handleAuthFailure(err)) return;
      setDiagError(err instanceof Error ? err.message : 'Failed to load administrator diagnostics.');
    } finally {
      setDiagLoading(false);
    }
  }, [handleAuthFailure]);

  useEffect(() => {
    loadDiagnostics();
    return () => {
      if (adminSearchCtrlRef.current) adminSearchCtrlRef.current.abort();
    };
  }, [loadDiagnostics]);

  const handleLogout = async () => {
    if (adminSearchCtrlRef.current) {
      adminSearchCtrlRef.current.abort();
      adminSearchCtrlRef.current = null;
    }
    adminSearchSeqRef.current += 1;
    setIsLoggingOut(true);
    try {
      await logoutAdmin(authSession.csrfToken);
    } catch {
      // Clear client state even if session already expired
    } finally {
      setIsLoggingOut(false);
      onLoggedOut();
    }
  };

  const parsedProducerCount = Number(producerCount);
  const parsedRecordsPerProducer = Number(recordsPerProducer);
  const requestedTotalPreview =
    Number.isInteger(parsedProducerCount) &&
    parsedProducerCount >= 1 &&
    Number.isInteger(parsedRecordsPerProducer) &&
    parsedRecordsPerProducer >= 1
      ? parsedProducerCount * parsedRecordsPerProducer
      : null;

  const handleRunE1Produce = async (e) => {
    e.preventDefault();
    const pc = Number(producerCount);
    const rpp = Number(recordsPerProducer);
    const spid = Number(startProducerId);
    if (
      !Number.isInteger(pc) ||
      pc < 1 ||
      pc > 1000 ||
      !Number.isInteger(rpp) ||
      rpp < 1 ||
      rpp > 100000 ||
      !Number.isInteger(spid) ||
      spid < 1 ||
      spid > 1000000 ||
      spid + pc - 1 > 1000000
    ) {
      setOpError(
        'E1 produce requires producers 1..1000, records per producer 1..100000, and starting producer ID 1..1000000.'
      );
      return;
    }
    setOpBusy('E1');
    setOpError('');
    setConfirmReset(false);
    try {
      const res = await triggerAdminE1Produce(
        {
          producer_count: pc,
          records_per_producer: rpp,
          start_producer_id: spid,
          severity: customSeverity,
          source: customSource,
          message: customMessage
        },
        authSession.csrfToken
      );
      setE1Result(res);
      setOpOutput(res);
      await loadDiagnostics();
    } catch (err) {
      if (handleAuthFailure(err)) return;
      setOpError(err instanceof Error ? err.message : 'E1 produce failed.');
    } finally {
      setOpBusy('');
    }
  };

  const handleRunE2Index = async (modeOverride) => {
    const modeToRun = modeOverride || indexMode;
    setOpBusy('E2');
    setOpError('');
    setConfirmReset(false);
    try {
      const res = await triggerAdminE2Index({ mode: modeToRun }, authSession.csrfToken);
      setE2Result(res);
      setOpOutput(res);
      await loadDiagnostics();
    } catch (err) {
      if (handleAuthFailure(err)) return;
      setOpError(err instanceof Error ? err.message : 'E2 index operation failed.');
    } finally {
      setOpBusy('');
    }
  };

  const handleRunE5Recover = async () => {
    setOpBusy('E5');
    setOpError('');
    setConfirmReset(false);
    try {
      const res = await triggerAdminE5Recover(authSession.csrfToken);
      setE5Result(res);
      setOpOutput(res);
      await loadDiagnostics();
    } catch (err) {
      if (handleAuthFailure(err)) return;
      setOpError(err instanceof Error ? err.message : 'E5 recovery failed.');
    } finally {
      setOpBusy('');
    }
  };

  const handleConfirmE5Reset = async () => {
    setOpBusy('E5_RESET');
    setOpError('');
    try {
      const res = await triggerAdminE5Reset(authSession.csrfToken);
      setConfirmReset(false);
      setE1Result(null);
      setE2Result(null);
      setE5Result(null);
      setOpOutput(res);
      await loadDiagnostics();
    } catch (err) {
      if (handleAuthFailure(err)) return;
      setOpError(err instanceof Error ? err.message : 'Dataset reset failed.');
    } finally {
      setOpBusy('');
    }
  };

  const runAdminSearchRequest = useCallback(
    async (params) => {
      const vErr = validateSearchForm(params);
      if (vErr) {
        setSearchValidationErr(vErr);
        setSearchResult(null);
        setSearchBrowserMs(null);
        setSearchLoading(false);
        return;
      }

      if (adminSearchCtrlRef.current) {
        adminSearchCtrlRef.current.abort();
      }
      const controller = new AbortController();
      adminSearchCtrlRef.current = controller;
      const seq = ++adminSearchSeqRef.current;

      setSearchValidationErr('');
      setSearchError('');
      setSearchLoading(true);
      setExpandedRows({});

      try {
        const { data, browserLatencyMs } = await searchAdminLogs(params, {
          signal: controller.signal
        });
        if (seq !== adminSearchSeqRef.current) return;
        setSearchOffset(normalizeOffset(params.offset));
        setSearchResult(data);
        setSearchBrowserMs(browserLatencyMs);
      } catch (err) {
        if (err && err.isAborted) return;
        if (handleAuthFailure(err)) return;
        if (seq !== adminSearchSeqRef.current) return;
        setSearchResult(null);
        setSearchBrowserMs(null);
        setSearchError(err instanceof Error ? err.message : 'Administrator search failed.');
      } finally {
        if (seq === adminSearchSeqRef.current) {
          setSearchLoading(false);
          adminSearchCtrlRef.current = null;
        }
      }
    },
    [handleAuthFailure]
  );

  useEffect(() => {
    if (adminTab !== 'SEARCH' || !hasSearchCriteria(urlSearchParams)) {
      if (adminSearchCtrlRef.current) {
        adminSearchCtrlRef.current.abort();
        adminSearchCtrlRef.current = null;
      }
      adminSearchSeqRef.current += 1;
      setSearchResult(null);
      setSearchBrowserMs(null);
      setSearchError('');
      setSearchValidationErr('');
      setSearchLoading(false);
      return;
    }

    runAdminSearchRequest({
      q: urlSearchParams.q || '',
      mode: urlSearchParams.mode || 'and',
      severity: urlSearchParams.severity || '',
      source: urlSearchParams.source || '',
      component: urlSearchParams.component || '',
      from: urlSearchParams.from || '',
      to: urlSearchParams.to || '',
      limit: normalizeLimit(urlSearchParams.limit),
      offset: normalizeOffset(urlSearchParams.offset)
    });

    return () => {
      if (adminSearchCtrlRef.current) {
        adminSearchCtrlRef.current.abort();
        adminSearchCtrlRef.current = null;
      }
      adminSearchSeqRef.current += 1;
    };
  }, [
    adminTab,
    urlSearchParams.q,
    urlSearchParams.mode,
    urlSearchParams.severity,
    urlSearchParams.source,
    urlSearchParams.component,
    urlSearchParams.from,
    urlSearchParams.to,
    urlSearchParams.limit,
    urlSearchParams.offset,
    runAdminSearchRequest
  ]);

  const handleAdminSearchSubmit = (e) => {
    e.preventDefault();
    const next = {
      q: searchValues.q,
      mode: searchValues.mode,
      severity: searchValues.severity,
      source: searchValues.source,
      component: searchValues.component,
      from: searchValues.from,
      to: searchValues.to,
      limit: normalizeLimit(searchValues.limit),
      offset: 0
    };
    const vErr = validateSearchForm(next);
    if (vErr) {
      setSearchValidationErr(vErr);
      return;
    }
    const nextHash = buildAdminHash('SEARCH', next);
    const currentHash = String(window.location.hash || '').replace(/^#/, '');
    if (nextHash === currentHash) {
      runAdminSearchRequest(next);
    } else {
      onSyncAdminRoute('SEARCH', next);
    }
  };

  const goToAdminOffset = (nextOffset) => {
    if (searchLoading) return;
    onSyncAdminRoute('SEARCH', {
      q: urlSearchParams.q || '',
      mode: urlSearchParams.mode || 'and',
      severity: urlSearchParams.severity || '',
      source: urlSearchParams.source || '',
      component: urlSearchParams.component || '',
      from: urlSearchParams.from || '',
      to: urlSearchParams.to || '',
      limit: activeLimit,
      offset: Math.max(0, nextOffset)
    });
  };

  const results = searchResult && Array.isArray(searchResult.results) ? searchResult.results : [];
  const totalMatches = searchResult ? Number(searchResult.total_matches || 0) : 0;
  const returnedCount = searchResult ? Number(searchResult.count || 0) : 0;
  const activeLimit =
    searchResult && searchResult.query && Number(searchResult.query.limit) > 0
      ? Number(searchResult.query.limit)
      : normalizeLimit(urlSearchParams.limit);
  const activeOffset =
    searchResult && searchResult.query && typeof searchResult.query.offset === 'number'
      ? Number(searchResult.query.offset)
      : searchOffset;
  const currentPage = Math.floor(activeOffset / activeLimit) + 1;
  const totalPages = Math.max(1, Math.ceil(totalMatches / activeLimit));

  const localPipe = engineStatus?.local_pipeline || null;
  const caps = engineStatus?.capabilities || null;

  return (
    <div className="min-h-screen bg-[#FAF9F6] text-[#262624] font-sans antialiased flex flex-col selection:bg-[#262624] selection:text-[#FAF9F6]">
      {/* Top Administrator Header */}
      <header className="sticky top-0 z-50 border-b border-[#E5E0D8] bg-[#FAF9F6]/95 backdrop-blur px-6 py-3">
        <div className="max-w-[1600px] mx-auto flex flex-wrap items-center justify-between gap-4">
          <div className="flex items-center gap-3">
            <button
              type="button"
              onClick={() => onNavigate('landing')}
              className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-full border border-[#E5E0D8] bg-white hover:bg-[#F2EFE7] text-xs font-medium text-[#262624] transition-colors"
            >
              <ArrowLeft className="w-3.5 h-3.5" />
              <span>Public Search</span>
            </button>

            <div className="w-8 h-8 rounded-lg bg-[#262624] text-white flex items-center justify-center font-mono font-bold text-xs">
              LS
            </div>

            <div>
              <h1 className="text-sm font-semibold tracking-tight text-[#262624] flex items-center gap-2">
                <span>Administrator Engineering Dashboard</span>
                <span className="px-2 py-0.5 rounded-full text-[10px] font-mono bg-[#EFF5F1] text-[#2F684A] border border-[#C5DDD0]">
                  Authenticated: {authSession.username}
                </span>
              </h1>
              <p className="text-[11px] font-mono text-[#706D67]">
                E1–E5 Telemetry, Local Pipeline Controls &amp; Unredacted E3 Search ({getDisplayApiTarget()})
              </p>
            </div>
          </div>

          <div className="flex flex-wrap items-center gap-3">
            <div className="flex items-center bg-white border border-[#E5E0D8] rounded-full p-1 text-xs">
              {[
                { id: 'DIAGNOSTICS', label: 'Status & Diagnostics', icon: Activity },
                { id: 'OPERATIONS', label: 'E1 / E2 / E5 Controls', icon: Wrench },
                { id: 'SEARCH', label: 'Admin E3 Search', icon: Search },
                { id: 'SIMULATOR', label: 'E1/E2 Simulator', icon: Cpu }
              ].map((tab) => {
                const Icon = tab.icon;
                return (
                  <button
                    key={tab.id}
                    type="button"
                    onClick={() => onSyncAdminRoute(tab.id, null)}
                    className={`flex items-center gap-1.5 px-3.5 py-1 rounded-full font-medium transition-colors ${
                      adminTab === tab.id
                        ? 'bg-[#262624] text-[#FAF9F6]'
                        : 'text-[#706D67] hover:text-[#262624]'
                    }`}
                  >
                    <Icon className="w-3.5 h-3.5" />
                    <span>{tab.label}</span>
                  </button>
                );
              })}
            </div>

            <button
              type="button"
              onClick={handleLogout}
              disabled={isLoggingOut}
              className="inline-flex items-center gap-1.5 px-4 py-1.5 rounded-full border border-[#E7BFB5] bg-[#FDF1ED] hover:bg-[#F9E3DC] text-[#9E3B24] text-xs font-medium transition-colors disabled:opacity-60"
            >
              {isLoggingOut ? (
                <Loader2 className="w-3.5 h-3.5 animate-spin" />
              ) : (
                <LogOut className="w-3.5 h-3.5" />
              )}
              <span>Sign Out</span>
            </button>
          </div>
        </div>
      </header>

      <main className="flex-1 max-w-[1600px] w-full mx-auto px-6 py-6 flex flex-col gap-6">
        {diagError && (
          <div
            role="alert"
            className="rounded-2xl p-4 border border-[#E7BFB5] bg-[#FDF1ED] text-[#9E3B24] flex items-center justify-between gap-3 text-xs font-mono"
          >
            <div className="flex items-center gap-2">
              <AlertCircle className="w-4 h-4 shrink-0" />
              <span>{diagError}</span>
            </div>
            <button
              type="button"
              onClick={loadDiagnostics}
              className="px-3 py-1 rounded-full border border-[#E7BFB5] bg-white text-[#9E3B24] font-semibold"
            >
              Retry
            </button>
          </div>
        )}

        {/* TAB 1: E1-E5 Engineering Status & Diagnostics */}
        {adminTab === 'DIAGNOSTICS' && (
          <div className="flex flex-col gap-6">
            <div className="flex items-center justify-between">
              <h2 className="text-xs font-mono font-bold uppercase tracking-wider text-[#262624] flex items-center gap-2">
                <Server className="w-4 h-4 text-[#887B70]" />
                <span>Backend Health &amp; E3 PostgreSQL Status</span>
              </h2>
              <button
                type="button"
                onClick={loadDiagnostics}
                disabled={diagLoading}
                className="inline-flex items-center gap-1.5 px-4 py-1.5 rounded-full border border-[#E5E0D8] bg-white hover:bg-[#F2EFE7] text-xs font-mono text-[#262624]"
              >
                <RefreshCw className={`w-3.5 h-3.5 ${diagLoading ? 'animate-spin' : ''}`} />
                <span>Refresh Telemetry</span>
              </button>
            </div>

            <div className="grid grid-cols-1 sm:grid-cols-2 lg:grid-cols-4 gap-4 font-mono">
              <div className="rounded-2xl p-5 border border-[#E5E0D8] bg-white shadow-sm">
                <div className="text-[11px] text-[#706D67]">E4 / E3 Overall Status</div>
                <div className="mt-2 flex items-center gap-2">
                  <span
                    className={`w-2.5 h-2.5 rounded-full ${
                      adminHealth?.ok ? 'bg-[#2F684A]' : 'bg-[#8A6116]'
                    }`}
                  />
                  <span className="text-lg font-bold text-[#262624]">
                    {diagLoading ? 'Loading…' : adminHealth?.ok ? 'READY (200)' : 'DEGRADED (503)'}
                  </span>
                </div>
                <div className="text-[11px] text-[#706D67] mt-1">
                  Backend: {adminHealth?.backend || 'postgresql'}
                </div>
              </div>

              <div className="rounded-2xl p-5 border border-[#E5E0D8] bg-white shadow-sm">
                <div className="text-[11px] text-[#706D67]">
                  {adminHealth?.backend === 'local_tsv'
                    ? 'Producer TSV Storage'
                    : 'PostgreSQL / Supabase Connection'}
                </div>
                <div className="text-lg font-bold text-[#262624] mt-2">
                  {adminHealth
                    ? adminHealth.backend === 'local_tsv'
                      ? (adminHealth.e3Ready ? 'LOCAL TSV READY' : 'AWAITING INDEX')
                      : (adminHealth.dbConnected ? 'CONNECTED' : 'OFFLINE')
                    : '—'}
                </div>
                <div className="text-[11px] text-[#706D67] mt-1">
                  Health check: {adminHealth?.checkMs !== null && adminHealth?.checkMs !== undefined ? `${adminHealth.checkMs.toFixed(1)} ms` : '—'}
                </div>
              </div>

              <div className="rounded-2xl p-5 border border-[#E5E0D8] bg-white shadow-sm">
                <div className="text-[11px] text-[#706D67]">DB Inverted Index Tables</div>
                <div className="text-lg font-bold text-[#262624] mt-2">
                  {adminHealth ? (adminHealth.indexPopulated ? 'POPULATED' : 'EMPTY') : '—'}
                </div>
                <div className="text-[11px] text-[#706D67] mt-1">
                  Sources listed: {adminSources.length}
                </div>
              </div>

              <div className="rounded-2xl p-5 border border-[#E5E0D8] bg-white shadow-sm">
                <div className="text-[11px] text-[#706D67]">Authenticated Session</div>
                <div className="text-lg font-bold text-[#262624] mt-2 flex items-center gap-1.5">
                  <ShieldCheck className="w-4 h-4 text-[#2F684A]" />
                  <span>{authSession.username}</span>
                </div>
                <div className="text-[11px] text-[#706D67] mt-1">
                  HttpOnly cookie + CSRF active
                </div>
              </div>
            </div>

            {adminHealth?.error && (
              <div className="rounded-xl p-4 border border-[#E6D5A7] bg-[#FBF6E8] text-xs font-mono text-[#8A6116]">
                <strong>Backend Diagnostic Error:</strong> {adminHealth.error}
              </div>
            )}

            {/* Local E1/E2/E5 Pipeline Checkpoint V2 Inspection */}
            <div className="grid grid-cols-1 lg:grid-cols-12 gap-6">
              <div className="lg:col-span-7 rounded-2xl p-6 border border-[#E5E0D8] bg-white shadow-sm font-mono">
                <div className="flex items-center justify-between mb-4">
                  <h3 className="text-xs font-bold uppercase tracking-wider text-[#262624] flex items-center gap-2">
                    <HardDrive className="w-4 h-4 text-[#887B70]" />
                    <span>Local TSV &amp; Checkpoint V2 Pipeline State</span>
                  </h3>
                  <span className="text-[11px] px-2.5 py-0.5 rounded-full bg-[#F2EFE7] border border-[#E5E0D8] text-[#706D67]">
                    {localPipe ? localPipe.data_dir : '—'}
                  </span>
                </div>

                <div className="grid grid-cols-2 sm:grid-cols-3 gap-3 text-xs">
                  <div className="p-3 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8]">
                    <div className="text-[10px] text-[#706D67]">logs.tsv / index.tsv</div>
                    <div className="font-bold text-[#262624] mt-1">
                      {localPipe
                        ? `${localPipe.log_exists ? 'Log OK' : 'No Log'} / ${
                            localPipe.index_exists ? 'Index OK' : 'No Index'
                          }`
                        : '—'}
                    </div>
                  </div>

                  <div className="p-3 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8]">
                    <div className="text-[10px] text-[#706D67]">Checkpoint V2</div>
                    <div className="font-bold text-[#262624] mt-1">
                      {localPipe ? (localPipe.checkpoint_valid ? 'VALID' : 'MISSING / INVALID') : '—'}
                    </div>
                  </div>

                  <div className="p-3 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8]">
                    <div className="text-[10px] text-[#706D67]">Indexed Records</div>
                    <div className="font-bold text-[#262624] mt-1">
                      {localPipe ? localPipe.indexed_records : '—'}
                    </div>
                  </div>

                  <div className="p-3 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8]">
                    <div className="text-[10px] text-[#706D67]">Log Byte Offset</div>
                    <div className="font-bold text-[#262624] mt-1">
                      {localPipe ? `${localPipe.log_offset} B` : '—'}
                    </div>
                  </div>

                  <div className="p-3 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8]">
                    <div className="text-[10px] text-[#706D67]">Index Size</div>
                    <div className="font-bold text-[#262624] mt-1">
                      {localPipe ? `${localPipe.index_size} B` : '—'}
                    </div>
                  </div>

                  <div className="p-3 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8]">
                    <div className="text-[10px] text-[#706D67]">Last Record ID</div>
                    <div className="font-bold text-[#262624] mt-1">
                      {localPipe ? localPipe.last_record_id : '—'}
                    </div>
                  </div>

                  <div className="p-3 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8] col-span-2 sm:col-span-3 flex flex-wrap justify-between gap-2">
                    <span>
                      <strong>Index FNV-1a:</strong>{' '}
                      {localPipe ? `0x${Number(localPipe.index_checksum).toString(16)}` : '—'}
                    </span>
                    <span>
                      <strong>Log Fingerprint:</strong>{' '}
                      {localPipe ? `0x${Number(localPipe.log_fingerprint).toString(16)}` : '—'}
                    </span>
                  </div>
                </div>
              </div>

              {/* Explicit Capability Matrix */}
              <div className="lg:col-span-5 rounded-2xl p-6 border border-[#E5E0D8] bg-white shadow-sm font-mono text-xs flex flex-col gap-3">
                <h3 className="text-xs font-bold uppercase tracking-wider text-[#262624] flex items-center gap-2">
                  <Database className="w-4 h-4 text-[#887B70]" />
                  <span>Supported HTTP Engine Capabilities</span>
                </h3>
                <div className="space-y-2">
                  {[
                    ['E1 Local TSV Produce', caps?.e1_produce_local_tsv],
                    ['E2 Local TSV Index (build/update)', caps?.e2_index_local_tsv],
                    ['E3 PostgreSQL Indexed Search', caps?.e3_postgres_search],
                    ['E5 Local Crash Recovery', caps?.e5_recover_local_tsv],
                    ['HTTP PostgreSQL Ingestion', caps?.http_postgres_ingestion],
                    ['HTTP Worker Pool Pause/Resume', caps?.worker_pool_live_pause_resume],
                    ['Persistent HTTP Audit Log', caps?.persistent_audit_log]
                  ].map(([label, enabled]) => (
                    <div
                      key={label}
                      className="flex items-center justify-between px-3 py-2 rounded-xl border border-[#E5E0D8] bg-[#FAF9F6]"
                    >
                      <span className="text-[#262624]">{label}</span>
                      <span
                        className={`px-2 py-0.5 rounded-full text-[10px] font-semibold ${
                          enabled
                            ? 'bg-[#EFF5F1] text-[#2F684A] border border-[#C5DDD0]'
                            : 'bg-[#F2EFE7] text-[#706D67] border border-[#E5E0D8]'
                        }`}
                      >
                        {enabled === undefined ? '—' : enabled ? 'Supported' : 'Not Supported via HTTP'}
                      </span>
                    </div>
                  ))}
                </div>
              </div>
            </div>
          </div>
        )}

        {/* TAB 2: Protected Local Pipeline Operations (E1 / E2 / E5) */}
        {adminTab === 'OPERATIONS' && (
          <div className="flex flex-col gap-6">
            {opError && (
              <div
                role="alert"
                className="rounded-xl p-4 border border-[#E7BFB5] bg-[#FDF1ED] text-xs font-mono text-[#9E3B24]"
              >
                {opError}
              </div>
            )}

            <div className="grid grid-cols-1 lg:grid-cols-3 gap-6 font-mono">
              {/* E1 Configurable Multi-Producer Produce */}
              <form
                onSubmit={handleRunE1Produce}
                className="rounded-2xl p-6 border border-[#E5E0D8] bg-white shadow-sm flex flex-col gap-3.5"
              >
                <div>
                  <h3 className="text-xs font-bold uppercase tracking-wider text-[#262624]">
                    E1 — Configurable Log Producers
                  </h3>
                  <p className="text-[11px] text-[#706D67] mt-1">
                    Calls <code className="bg-[#F2EFE7] px-1 rounded">POST /api/admin/e1/produce</code> with concurrent producers and OS locking.
                  </p>
                </div>

                <div className="grid grid-cols-2 gap-3">
                  <div className="flex flex-col gap-1">
                    <label htmlFor="e1-producer-count" className="text-[11px] text-[#706D67]">
                      Producers (1–1,000)
                    </label>
                    <input
                      id="e1-producer-count"
                      type="number"
                      min={1}
                      max={1000}
                      value={producerCount}
                      onChange={(e) => setProducerCount(e.target.value)}
                      className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs text-[#262624]"
                    />
                  </div>

                  <div className="flex flex-col gap-1">
                    <label htmlFor="e1-records-per-producer" className="text-[11px] text-[#706D67]">
                      Records / Producer
                    </label>
                    <input
                      id="e1-records-per-producer"
                      type="number"
                      min={1}
                      max={100000}
                      value={recordsPerProducer}
                      onChange={(e) => setRecordsPerProducer(e.target.value)}
                      className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs text-[#262624]"
                    />
                  </div>
                </div>

                <div className="grid grid-cols-2 gap-3">
                  <div className="flex flex-col gap-1">
                    <label htmlFor="e1-start-producer-id" className="text-[11px] text-[#706D67]">
                      Start Producer ID
                    </label>
                    <input
                      id="e1-start-producer-id"
                      type="number"
                      min={1}
                      max={1000000}
                      value={startProducerId}
                      onChange={(e) => setStartProducerId(e.target.value)}
                      className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs text-[#262624]"
                    />
                  </div>

                  <div className="flex flex-col gap-1">
                    <label htmlFor="e1-severity" className="text-[11px] text-[#706D67]">
                      Severity (Optional)
                    </label>
                    <select
                      id="e1-severity"
                      value={customSeverity}
                      onChange={(e) => setCustomSeverity(e.target.value)}
                      className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs text-[#262624]"
                    >
                      <option value="">Default E1 Mix (ERROR/WARN/INFO)</option>
                      {SEVERITY_OPTIONS.filter((opt) => opt.value !== '').map((opt) => (
                        <option key={opt.value} value={opt.value}>
                          {opt.label}
                        </option>
                      ))}
                    </select>
                  </div>
                </div>

                <div className="flex flex-col gap-1">
                  <label htmlFor="e1-source" className="text-[11px] text-[#706D67]">
                    Source (Optional, e.g. checkout-svc/api)
                  </label>
                  <input
                    id="e1-source"
                    type="text"
                    placeholder="Default: producer-<id>"
                    value={customSource}
                    onChange={(e) => setCustomSource(e.target.value)}
                    className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs text-[#262624]"
                  />
                </div>

                <div className="flex flex-col gap-1">
                  <label htmlFor="e1-message" className="text-[11px] text-[#706D67]">
                    Custom Message (Optional)
                  </label>
                  <input
                    id="e1-message"
                    type="text"
                    placeholder="Default: sample operational events"
                    value={customMessage}
                    onChange={(e) => setCustomMessage(e.target.value)}
                    className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs text-[#262624]"
                  />
                </div>

                <div className="rounded-xl border border-[#E5E0D8] bg-[#FAF9F6] px-3 py-2 text-[11px] flex items-center justify-between">
                  <span className="text-[#706D67]">Requested Total Logs:</span>
                  <strong className="text-[#262624]">
                    {requestedTotalPreview !== null
                      ? `${requestedTotalPreview} (${parsedProducerCount} × ${parsedRecordsPerProducer})`
                      : 'Invalid range'}
                  </strong>
                </div>

                {e1Result && (
                  <div className="rounded-xl border border-[#C5DDD0] bg-[#EFF5F1] p-3 text-[11px] text-[#2F684A] space-y-1.5">
                    <div className="flex items-center justify-between font-bold">
                      <span>Confirmed Written Logs</span>
                      <span>
                        {e1Result.records_written} / {e1Result.requested_records}
                      </span>
                    </div>
                    {Array.isArray(e1Result.producers) && e1Result.producers.length > 0 && (
                      <div className="flex flex-wrap gap-1.5 pt-1">
                        {e1Result.producers.map((p) => (
                          <span
                            key={p.producer_id}
                            className="px-2 py-0.5 rounded-full bg-white border border-[#C5DDD0] text-[#262624]"
                          >
                            P{p.producer_id}: {p.records_written}/{p.requested_records}
                          </span>
                        ))}
                      </div>
                    )}
                    <div className="text-[10px] text-[#262624]">
                      New records stay unsearchable until E2 indexing completes.
                    </div>
                  </div>
                )}

                <button
                  type="submit"
                  disabled={opBusy !== ''}
                  className="mt-auto rounded-full py-2.5 bg-[#262624] hover:bg-[#3D3A36] disabled:bg-[#887B70] text-white text-xs font-semibold flex items-center justify-center gap-2"
                >
                  {opBusy === 'E1' && <Loader2 className="w-3.5 h-3.5 animate-spin" />}
                  <span>Run E1 Produce</span>
                </button>
              </form>

              {/* E2 Index */}
              <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-white shadow-sm flex flex-col gap-4">
                <div>
                  <h3 className="text-xs font-bold uppercase tracking-wider text-[#262624]">
                    E2 — Local Inverted Index
                  </h3>
                  <p className="text-[11px] text-[#706D67] mt-1">
                    Calls <code className="bg-[#F2EFE7] px-1 rounded">POST /api/admin/e2/index</code> on local TSV files.
                  </p>
                </div>

                <div className="p-3 rounded-xl border border-[#E6D5A7] bg-[#FBF6E8] text-[11px] text-[#8A6116]">
                  Newly produced E1 records are excluded from public and admin search until E2 indexing succeeds.
                </div>

                <div className="flex flex-col gap-1">
                  <label htmlFor="e2-index-mode" className="text-[11px] text-[#706D67]">
                    Index Mode
                  </label>
                  <select
                    id="e2-index-mode"
                    value={indexMode}
                    onChange={(e) => setIndexMode(e.target.value)}
                    className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs text-[#262624]"
                  >
                    <option value="update">Incremental Update (update)</option>
                    <option value="build">Full Rebuild (build)</option>
                  </select>
                </div>

                {e2Result && (
                  <div className="rounded-xl border border-[#C5DDD0] bg-[#EFF5F1] p-3 text-[11px] text-[#2F684A] space-y-1">
                    <div className="flex items-center justify-between font-bold">
                      <span>Index Completed ({e2Result.mode})</span>
                      <span>{e2Result.checkpoint_valid ? 'Checkpoint VALID' : 'Invalid'}</span>
                    </div>
                    <div className="flex justify-between text-[#262624]">
                      <span>Indexed Records:</span>
                      <strong>{e2Result.indexed_records}</strong>
                    </div>
                    <div className="flex justify-between text-[#262624]">
                      <span>Log Offset / Index Size:</span>
                      <span>
                        {e2Result.log_offset} B / {e2Result.index_size} B
                      </span>
                    </div>
                  </div>
                )}

                <div className="mt-auto flex flex-col gap-2">
                  <button
                    type="button"
                    disabled={opBusy !== ''}
                    onClick={() => handleRunE2Index(indexMode)}
                    className="rounded-full py-2.5 bg-[#262624] hover:bg-[#3D3A36] disabled:bg-[#887B70] text-white text-xs font-semibold flex items-center justify-center gap-2"
                  >
                    {opBusy === 'E2' && <Loader2 className="w-3.5 h-3.5 animate-spin" />}
                    <span>Execute E2 ({indexMode})</span>
                  </button>
                </div>
              </div>

              {/* E5 Recover & Dataset Reset */}
              <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-white shadow-sm flex flex-col gap-4">
                <div>
                  <h3 className="text-xs font-bold uppercase tracking-wider text-[#262624]">
                    E5 — Fault Recovery &amp; Lifecycle
                  </h3>
                  <p className="text-[11px] text-[#706D67] mt-1">
                    Calls <code className="bg-[#F2EFE7] px-1 rounded">POST /api/admin/e5/recover</code> to trim torn lines, remove duplicates &amp; rebuild index.
                  </p>
                </div>

                <div className="p-3 rounded-xl border border-[#E5E0D8] bg-[#FAF9F6] text-[11px] text-[#706D67]">
                  Serializes safely on backend <code className="text-[#262624]">local_engine_mutex()</code>.
                </div>

                {e5Result && (
                  <div className="rounded-xl border border-[#C5DDD0] bg-[#EFF5F1] p-3 text-[11px] text-[#2F684A] space-y-1">
                    <div className="flex items-center justify-between font-bold">
                      <span>Recovery Completed</span>
                      <span>{e5Result.checkpoint_valid ? 'Checkpoint VALID' : 'Unindexed'}</span>
                    </div>
                    <div className="flex justify-between text-[#262624]">
                      <span>Recovered / Indexed:</span>
                      <strong>
                        {e5Result.surviving_records} / {e5Result.indexed_records}
                      </strong>
                    </div>
                    <div className="text-[10px] text-[#706D67]">{e5Result.report}</div>
                  </div>
                )}

                <div className="mt-auto flex flex-col gap-2">
                  <button
                    type="button"
                    disabled={opBusy !== ''}
                    onClick={handleRunE5Recover}
                    className="rounded-full py-2.5 bg-[#262624] hover:bg-[#3D3A36] disabled:bg-[#887B70] text-white text-xs font-semibold flex items-center justify-center gap-2"
                  >
                    {opBusy === 'E5' && <Loader2 className="w-3.5 h-3.5 animate-spin" />}
                    <span>Run E5 Recovery</span>
                  </button>

                  {!confirmReset ? (
                    <button
                      type="button"
                      disabled={opBusy !== ''}
                      onClick={() => setConfirmReset(true)}
                      className="rounded-full py-2 border border-[#E7BFB5] bg-[#FDF1ED] hover:bg-[#F9E3DC] disabled:opacity-50 text-[#9E3B24] text-xs font-semibold flex items-center justify-center gap-1.5"
                    >
                      <Trash2 className="w-3.5 h-3.5" />
                      <span>Reset Local Dataset…</span>
                    </button>
                  ) : (
                    <div className="rounded-xl border border-[#E7BFB5] bg-[#FDF1ED] p-3 space-y-2 text-[11px]">
                      <div className="font-bold text-[#9E3B24]">
                        Confirm deleting local logs.tsv, index.tsv &amp; checkpoint?
                      </div>
                      <div className="flex items-center gap-2">
                        <button
                          type="button"
                          disabled={opBusy !== ''}
                          onClick={handleConfirmE5Reset}
                          className="flex-1 rounded-full py-1.5 bg-[#9E3B24] hover:bg-[#822E1B] disabled:opacity-60 text-white font-semibold flex items-center justify-center gap-1.5"
                        >
                          {opBusy === 'E5_RESET' && <Loader2 className="w-3 h-3 animate-spin" />}
                          <span>Confirm Reset</span>
                        </button>
                        <button
                          type="button"
                          disabled={opBusy !== ''}
                          onClick={() => setConfirmReset(false)}
                          className="px-3 py-1.5 rounded-full border border-[#E5E0D8] bg-white text-[#262624] font-medium"
                        >
                          Cancel
                        </button>
                      </div>
                    </div>
                  )}
                </div>
              </div>
            </div>

            {opOutput && (
              <div className="rounded-2xl p-5 border border-[#E5E0D8] bg-white shadow-sm font-mono text-xs">
                <div className="flex items-center gap-2 font-bold text-[#262624] mb-2">
                  <Terminal className="w-4 h-4 text-[#887B70]" />
                  <span>Last Engine Response ({opOutput.engine || 'Backend'})</span>
                </div>
                <pre className="p-3 rounded-xl bg-[#FAF9F6] border border-[#E5E0D8] overflow-x-auto text-[#262624]">
                  {JSON.stringify(opOutput, null, 2)}
                </pre>
              </div>
            )}
          </div>
        )}

        {/* TAB 3: Unredacted Administrator Search & E3 Telemetry */}
        {adminTab === 'SEARCH' && (
          <div className="grid grid-cols-12 gap-6">
            <div className="col-span-12 xl:col-span-8 flex flex-col gap-5">
              <SearchControls
                values={searchValues}
                availableSources={adminSources}
                isLoading={searchLoading}
                validationError={searchValidationErr}
                submitLabel="Run Admin E3 Search"
                showPageSize={true}
                compact={true}
                onChange={(next) => {
                  setSearchValues(next);
                  if (searchValidationErr) setSearchValidationErr('');
                }}
                onSubmit={handleAdminSearchSubmit}
                onClear={() => {
                  if (adminSearchCtrlRef.current) {
                    adminSearchCtrlRef.current.abort();
                    adminSearchCtrlRef.current = null;
                  }
                  adminSearchSeqRef.current += 1;
                  setSearchValues({
                    q: '',
                    mode: 'and',
                    severity: '',
                    source: '',
                    component: '',
                    from: '',
                    to: '',
                    limit: 20
                  });
                  setSearchOffset(0);
                  setSearchResult(null);
                  setSearchBrowserMs(null);
                  setSearchError('');
                  setSearchValidationErr('');
                  onSyncAdminRoute('SEARCH', null);
                }}
                onPageSizeChange={(newLimit) => {
                  if (searchLoading) return;
                  const normalized = normalizeLimit(newLimit);
                  if (hasSearchCriteria(urlSearchParams) && !validateSearchForm(urlSearchParams)) {
                    onSyncAdminRoute('SEARCH', {
                      q: urlSearchParams.q || '',
                      mode: urlSearchParams.mode || 'and',
                      severity: urlSearchParams.severity || '',
                      source: urlSearchParams.source || '',
                      component: urlSearchParams.component || '',
                      from: urlSearchParams.from || '',
                      to: urlSearchParams.to || '',
                      limit: normalized,
                      offset: 0
                    });
                  } else {
                    setSearchValues((prev) => ({ ...prev, limit: normalized }));
                  }
                }}
              />

              {searchError && (
                <div
                  role="alert"
                  className="rounded-2xl p-4 border border-[#E7BFB5] bg-[#FDF1ED] text-xs font-mono text-[#9E3B24]"
                >
                  {searchError}
                </div>
              )}

              <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-white shadow-sm flex flex-col gap-4">
                <div className="flex flex-wrap items-center justify-between gap-2">
                  <div>
                    <h3 className="text-xs font-mono font-bold uppercase tracking-wider text-[#262624]">
                      Administrator Search Results (<code className="font-normal">GET /api/admin/search</code>)
                    </h3>
                    <p className="text-xs font-mono text-[#706D67] mt-0.5">
                      {searchResult
                        ? `Showing ${returnedCount === 0 ? 0 : activeOffset + 1}–${
                            activeOffset + returnedCount
                          } of ${totalMatches} unredacted matches`
                        : 'Submit a query above to inspect raw E3 results and query timings.'}
                    </p>
                  </div>

                  {searchResult && totalMatches > 0 && (
                    <div className="flex items-center gap-2 text-xs font-mono">
                      <button
                        type="button"
                        disabled={activeOffset === 0 || searchLoading}
                        onClick={() => goToAdminOffset(Math.max(0, activeOffset - activeLimit))}
                        className="inline-flex items-center gap-1 px-3 py-1 rounded-full border border-[#E5E0D8] bg-white hover:bg-[#F2EFE7] disabled:opacity-40"
                      >
                        <ChevronLeft className="w-3.5 h-3.5" />
                        <span>Prev</span>
                      </button>
                      <span>
                        Page <strong>{currentPage}</strong> / {totalPages}
                      </span>
                      <button
                        type="button"
                        disabled={activeOffset + activeLimit >= totalMatches || searchLoading}
                        onClick={() => goToAdminOffset(activeOffset + activeLimit)}
                        className="inline-flex items-center gap-1 px-3 py-1 rounded-full border border-[#E5E0D8] bg-white hover:bg-[#F2EFE7] disabled:opacity-40"
                      >
                        <span>Next</span>
                        <ChevronRight className="w-3.5 h-3.5" />
                      </button>
                    </div>
                  )}
                </div>

                {searchLoading ? (
                  <div className="py-10 flex items-center justify-center gap-2 text-xs font-mono text-[#706D67]">
                    <Loader2 className="w-4 h-4 animate-spin text-[#262624]" />
                    <span>Querying E3 via /api/admin/search…</span>
                  </div>
                ) : (
                  <div className="space-y-2.5">
                    {results.map((rec, idx) => {
                      const key = rec.record_id || `${rec.id}-${idx}`;
                      const open = Boolean(expandedRows[key]);
                      return (
                        <div
                          key={key}
                          className="rounded-xl border border-[#E5E0D8] bg-[#FAF9F6] p-4 font-mono text-xs"
                        >
                          <div className="flex flex-wrap items-center justify-between gap-2 mb-1.5">
                            <div className="flex flex-wrap items-center gap-2">
                              <span className="font-bold bg-white px-2 py-0.5 rounded-full border border-[#E5E0D8]">
                                {rec.record_id || `#${rec.id}`}
                              </span>
                              <span className={`px-2 py-0.5 rounded-full border text-[11px] font-semibold ${getSeverityBadgeClass(rec.severity)}`}>
                                {rec.severity}{rec.severity_raw ? ` (${rec.severity_raw})` : ''}
                              </span>
                              <span className="text-[#262624]">
                                {rec.source_dataset || rec.source}{rec.component ? ` / ${rec.component}` : ''}
                              </span>
                            </div>
                            <span className="text-[11px] text-[#706D67]">
                              {formatEpochUtc(rec.timestamp, rec.timestamp_is_complete)}
                            </span>
                          </div>
                          <div className="text-[#262624] break-words whitespace-pre-wrap">{rec.message}</div>
                          {rec.event_template && (
                            <div className="mt-1.5 text-[11px] text-[#706D67]">
                              <strong>Template:</strong> {rec.event_template}
                            </div>
                          )}
                          <button
                            type="button"
                            onClick={() => setExpandedRows((prev) => ({ ...prev, [key]: !prev[key] }))}
                            className="mt-2 inline-flex items-center gap-1 text-[11px] font-semibold text-[#887B70] hover:text-[#262624]"
                          >
                            {open ? <ChevronUp className="w-3.5 h-3.5" /> : <ChevronDown className="w-3.5 h-3.5" />}
                            <span>{open ? 'Hide raw fields' : 'Show raw fields'}</span>
                          </button>
                          {open && (
                            <pre className="mt-2 p-2.5 rounded-lg bg-white border border-[#E5E0D8] text-[11px] overflow-x-auto">
                              {JSON.stringify(rec, null, 2)}
                            </pre>
                          )}
                        </div>
                      );
                    })}
                  </div>
                )}
              </div>
            </div>

            {/* Right 4 Cols: E3 Timing & Token Telemetry */}
            <div className="col-span-12 xl:col-span-4 flex flex-col gap-6 font-mono text-xs">
              <div className="rounded-2xl p-6 border border-[#E5E0D8] bg-white shadow-sm">
                <h3 className="text-xs font-bold uppercase tracking-wider text-[#262624] mb-4 flex items-center gap-2">
                  <Activity className="w-4 h-4 text-[#887B70]" />
                  <span>E3 Query Telemetry</span>
                </h3>
                <div className="grid grid-cols-2 gap-3">
                  <div className="p-3 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8]">
                    <div className="text-[10px] text-[#706D67]">Total Matches</div>
                    <div className="text-lg font-bold text-[#262624]">
                      {searchResult ? totalMatches : '—'}
                    </div>
                  </div>
                  <div className="p-3 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8]">
                    <div className="text-[10px] text-[#706D67]">Candidate Count</div>
                    <div className="text-lg font-bold text-[#262624]">
                      {searchResult ? searchResult.candidate_count : '—'}
                    </div>
                  </div>
                  <div className="p-3 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8]">
                    <div className="text-[10px] text-[#706D67]">Total Latency</div>
                    <div className="text-lg font-bold text-[#262624]">
                      {searchResult && typeof searchResult.latency_ms === 'number'
                        ? `${searchResult.latency_ms.toFixed(1)} ms`
                        : '—'}
                    </div>
                  </div>
                  <div className="p-3 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8]">
                    <div className="text-[10px] text-[#706D67]">Browser RTT</div>
                    <div className="text-lg font-bold text-[#262624]">
                      {searchBrowserMs !== null ? `${searchBrowserMs.toFixed(1)} ms` : '—'}
                    </div>
                  </div>
                </div>

                <div className="mt-4 pt-4 border-t border-[#E5E0D8] space-y-1.5 text-[#706D67]">
                  <div className="flex justify-between">
                    <span>Connect Latency:</span>
                    <strong className="text-[#262624]">
                      {searchResult && typeof searchResult.connect_ms === 'number'
                        ? `${searchResult.connect_ms.toFixed(1)} ms`
                        : '—'}
                    </strong>
                  </div>
                  <div className="flex justify-between">
                    <span>Candidate Latency:</span>
                    <strong className="text-[#262624]">
                      {searchResult && typeof searchResult.candidate_ms === 'number'
                        ? `${searchResult.candidate_ms.toFixed(1)} ms`
                        : '—'}
                    </strong>
                  </div>
                  <div className="flex justify-between">
                    <span>Fetch Latency:</span>
                    <strong className="text-[#262624]">
                      {searchResult && typeof searchResult.fetch_ms === 'number'
                        ? `${searchResult.fetch_ms.toFixed(1)} ms`
                        : '—'}
                    </strong>
                  </div>
                </div>

                {searchResult?.query?.tokens && (
                  <div className="mt-4 pt-4 border-t border-[#E5E0D8]">
                    <div className="text-[#706D67] mb-1.5">Normalized E3 Tokens:</div>
                    <div className="flex flex-wrap gap-1.5">
                      {searchResult.query.tokens.length > 0 ? (
                        searchResult.query.tokens.map((tok) => (
                          <span key={tok} className="px-2 py-0.5 rounded-full bg-[#F2EFE7] border border-[#E5E0D8]">
                            {tok}
                          </span>
                        ))
                      ) : (
                        <span className="text-[#706D67]">None (filter-only)</span>
                      )}
                    </div>
                  </div>
                )}
              </div>
            </div>
          </div>
        )}

        {/* TAB 4: Client-Side E1/E2 Architecture Simulator (Protected behind Admin Auth) */}
        {adminTab === 'SIMULATOR' && <AdminSimulator />}
      </main>
    </div>
  );
}
