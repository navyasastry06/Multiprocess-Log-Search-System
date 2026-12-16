import React, { useEffect, useState } from 'react';
import {
  ArrowRight,
  Clock,
  Filter,
  Lock,
  Search,
  ShieldCheck
} from 'lucide-react';
import SearchControls from '../components/SearchControls';
import { fetchPublicSources } from '../services/e4Api';
import { SAMPLE_QUERIES, validateSearchForm } from '../utils/searchValidation';

export default function PublicLandingPage({
  authSession,
  onSubmitSearch,
  onNavigate
}) {
  const [availableSources, setAvailableSources] = useState([]);
  const [formValues, setFormValues] = useState({
    q: '',
    mode: 'and',
    severity: '',
    source: '',
    component: '',
    from: '',
    to: '',
    limit: 20
  });
  const [validationError, setValidationError] = useState('');

  useEffect(() => {
    const controller = new AbortController();

    async function loadSources() {
      try {
        const sources = await fetchPublicSources({ signal: controller.signal });
        if (!controller.signal.aborted) {
          setAvailableSources(sources);
        }
      } catch {
        // Manual source input remains available even when list cannot load
      }
    }

    loadSources();
    return () => controller.abort();
  }, []);

  const handleSearchSubmit = (e) => {
    e.preventDefault();
    const err = validateSearchForm(formValues);
    if (err) {
      setValidationError(err);
      return;
    }
    setValidationError('');
    onSubmitSearch({ ...formValues, offset: 0 });
  };

  const handleSampleClick = (sample) => {
    const next = {
      ...formValues,
      q: sample.q,
      mode: sample.mode,
      offset: 0
    };
    setFormValues(next);
    setValidationError('');
    onSubmitSearch(next);
  };

  const handleClear = () => {
    setFormValues({
      q: '',
      mode: 'and',
      severity: '',
      source: '',
      component: '',
      from: '',
      to: '',
      limit: 20
    });
    setValidationError('');
  };

  return (
    <div className="min-h-screen bg-[#FAF9F6] text-[#262624] font-sans antialiased flex flex-col selection:bg-[#262624] selection:text-[#FAF9F6]">
      {/* Top Navigation */}
      <header className="sticky top-0 z-40 bg-[#FAF9F6]/90 backdrop-blur-md border-b border-[#E5E0D8]">
        <div className="max-w-6xl mx-auto px-6 h-16 flex items-center justify-between gap-4">
          <button
            type="button"
            onClick={() => onNavigate('landing')}
            className="flex items-center gap-3 text-left"
          >
            <div className="w-8 h-8 rounded-lg bg-[#262624] text-white flex items-center justify-center font-mono font-bold text-xs tracking-wider">
              LS
            </div>
            <div>
              <div className="font-semibold text-sm tracking-tight text-[#262624]">
                Multiprocess Log Search System
              </div>
              <div className="text-[11px] text-[#706D67] hidden sm:block">
                Public Log Search
              </div>
            </div>
          </button>

          <div className="flex items-center gap-3">
            {authSession && authSession.authenticated ? (
              <button
                type="button"
                onClick={() => onNavigate('admin')}
                className="inline-flex items-center gap-1.5 rounded-full bg-[#262624] hover:bg-[#3D3A36] text-[#FAF9F6] text-xs font-medium px-4 py-2 transition-colors shadow-xs"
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

      {/* Search-First Hero */}
      <main className="flex-1">
        <section className="max-w-5xl mx-auto px-6 pt-14 pb-16 md:pt-20 md:pb-20">
          <div className="max-w-3xl mx-auto text-center mb-10">
            <div className="inline-flex items-center gap-2 px-3 py-1 rounded-full bg-[#F2EFE7] border border-[#E5E0D8] text-[11px] font-medium text-[#706D67] mb-5">
              <Search className="w-3.5 h-3.5 text-[#887B70]" />
              <span>Indexed System Telemetry &amp; Event Retrieval</span>
            </div>

            <h1 className="text-3xl sm:text-4xl md:text-[42px] font-semibold text-[#262624] tracking-tight leading-[1.15] mb-4">
              Search distributed system logs in seconds.
            </h1>

            <p className="text-sm sm:text-base text-[#706D67] leading-relaxed">
              Query indexed system events across datasets by keyword, severity level, source,
              component, or time window with automatic sensitive-data redaction.
            </p>
          </div>

          <SearchControls
            values={formValues}
            availableSources={availableSources}
            validationError={validationError}
            submitLabel="Search Logs"
            showPageSize={true}
            onChange={(next) => {
              setFormValues(next);
              if (validationError) setValidationError('');
            }}
            onSubmit={handleSearchSubmit}
            onClear={handleClear}
          />

          {/* Quick Sample Queries */}
          <div className="mt-5 flex flex-wrap items-center justify-center gap-2 text-xs font-mono">
            <span className="text-[#706D67]">Try a query:</span>
            {SAMPLE_QUERIES.map((sample) => (
              <button
                key={sample.label}
                type="button"
                onClick={() => handleSampleClick(sample)}
                className="inline-flex items-center gap-1 px-3 py-1.5 rounded-full border border-[#E5E0D8] bg-white hover:bg-[#F2EFE7] text-[#262624] transition-colors"
              >
                <span>{sample.label}</span>
                <ArrowRight className="w-3 h-3 text-[#887B70]" />
              </button>
            ))}
          </div>
        </section>

        {/* Clean Capability Overview (Public, Non-Internal) */}
        <section className="bg-[#F2EFE7] border-t border-[#E5E0D8] py-14">
          <div className="max-w-5xl mx-auto px-6 grid grid-cols-1 md:grid-cols-3 gap-6">
            <div className="rounded-2xl border border-[#E5E0D8] bg-white p-6">
              <div className="w-9 h-9 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8] flex items-center justify-center mb-4">
                <Search className="w-4 h-4 text-[#262624]" />
              </div>
              <h2 className="text-sm font-semibold text-[#262624] mb-1.5">
                AND / OR Keyword Matching
              </h2>
              <p className="text-xs text-[#706D67] leading-relaxed">
                Combine multiple log terms with strict AND matching or broader OR matching,
                or run filter-only queries across datasets.
              </p>
            </div>

            <div className="rounded-2xl border border-[#E5E0D8] bg-white p-6">
              <div className="w-9 h-9 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8] flex items-center justify-center mb-4">
                <Filter className="w-4 h-4 text-[#262624]" />
              </div>
              <h2 className="text-sm font-semibold text-[#262624] mb-1.5">
                Structured Log Filtering
              </h2>
              <p className="text-xs text-[#706D67] leading-relaxed">
                Narrow results by normalized severity, dataset source, subsystem component,
                and Unix epoch timestamp boundaries.
              </p>
            </div>

            <div className="rounded-2xl border border-[#E5E0D8] bg-white p-6">
              <div className="w-9 h-9 rounded-xl bg-[#F2EFE7] border border-[#E5E0D8] flex items-center justify-center mb-4">
                <Clock className="w-4 h-4 text-[#262624]" />
              </div>
              <h2 className="text-sm font-semibold text-[#262624] mb-1.5">
                URL-Synced Pagination &amp; Privacy
              </h2>
              <p className="text-xs text-[#706D67] leading-relaxed">
                Bookmark or share search results with 10, 20, 50, or 100 records per page.
                Credentials and sensitive tokens are automatically redacted.
              </p>
            </div>
          </div>
        </section>
      </main>

      {/* Footer */}
      <footer className="border-t border-[#E5E0D8] bg-[#FAF9F6] px-6 py-4 text-xs text-[#706D67]">
        <div className="max-w-6xl mx-auto flex flex-wrap items-center justify-between gap-2">
          <span>Multiprocess Log Search System</span>
          <span>Public Read-Only Search Interface</span>
        </div>
      </footer>
    </div>
  );
}
