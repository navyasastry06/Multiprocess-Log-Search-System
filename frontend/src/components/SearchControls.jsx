import React, { useEffect, useState } from 'react';
import { Clock, Filter, Loader2, Search, SlidersHorizontal, X } from 'lucide-react';
import { PAGE_SIZE_OPTIONS, SEVERITY_OPTIONS } from '../utils/searchValidation';

export default function SearchControls({
  values,
  availableSources = [],
  isLoading = false,
  validationError = '',
  submitLabel = 'Search Logs',
  showPageSize = true,
  compact = false,
  onChange,
  onSubmit,
  onClear,
  onPageSizeChange
}) {
  const [isManualSource, setIsManualSource] = useState(false);

  useEffect(() => {
    if (!values.source) {
      setIsManualSource(false);
    }
  }, [values.source]);

  const updateField = (field, value) => {
    onChange({
      ...values,
      [field]: value
    });
  };

  return (
    <form
      onSubmit={onSubmit}
      className={`rounded-2xl border border-[#E5E0D8] bg-[#FFFFFF] shadow-sm flex flex-col ${
        compact ? 'p-5 gap-4' : 'p-6 sm:p-8 gap-5'
      }`}
    >
      {/* Top row: keyword input + mode switcher + actions */}
      <div className="flex flex-col lg:flex-row gap-3">
        <div className="relative flex-1">
          <Search className="w-4 h-4 text-[#887B70] absolute left-4 top-3.5" />
          <input
            type="text"
            aria-label="Search log query"
            value={values.q}
            onChange={(e) => updateField('q', e.target.value)}
            placeholder="Search log messages, keywords, error terms (e.g. database, disk error)..."
            className="w-full border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl pl-11 pr-4 py-3 text-sm font-mono text-[#262624] placeholder-[#706D67]/70 focus:outline-none focus:border-[#262624] transition-colors"
          />
        </div>

        <div className="flex flex-wrap items-center gap-2.5">
          {/* Match Mode Switcher */}
          <div className="flex items-center gap-1.5 border border-[#E5E0D8] bg-[#FAF9F6] rounded-full px-2 py-1 text-xs font-mono">
            <span className="text-[#706D67] pl-1 hidden sm:inline">Match:</span>
            {['and', 'or'].map((m) => (
              <button
                key={m}
                type="button"
                onClick={() => updateField('mode', m)}
                className={`px-3 py-1 rounded-full uppercase font-semibold transition-colors ${
                  values.mode === m
                    ? 'bg-[#262624] text-[#FAF9F6]'
                    : 'text-[#706D67] hover:text-[#262624]'
                }`}
              >
                {m}
              </button>
            ))}
          </div>

          <button
            type="submit"
            disabled={isLoading}
            className="inline-flex items-center justify-center gap-2 px-6 py-2.5 rounded-full bg-[#262624] hover:bg-[#3D3A36] disabled:bg-[#887B70] text-[#FAF9F6] text-xs sm:text-sm font-medium transition-colors shadow-xs"
          >
            {isLoading ? (
              <Loader2 className="w-4 h-4 animate-spin" />
            ) : (
              <Search className="w-4 h-4" />
            )}
            <span>{isLoading ? 'Searching…' : submitLabel}</span>
          </button>

          {onClear && (
            <button
              type="button"
              onClick={() => {
                setIsManualSource(false);
                onClear();
              }}
              className="inline-flex items-center gap-1 px-4 py-2.5 rounded-full border border-[#E5E0D8] bg-white hover:bg-[#F2EFE7] text-[#262624] text-xs font-medium transition-colors"
            >
              <X className="w-3.5 h-3.5" />
              <span>Clear</span>
            </button>
          )}
        </div>
      </div>

      {/* Filters Header */}
      <div className="pt-4 border-t border-[#E5E0D8] flex flex-col gap-3.5">
        <div className="flex items-center gap-2 text-[11px] font-mono font-semibold uppercase tracking-wider text-[#706D67]">
          <SlidersHorizontal className="w-3.5 h-3.5 text-[#887B70]" />
          <span>Search Filters</span>
        </div>

        <div
          className={`grid grid-cols-1 sm:grid-cols-2 ${
            showPageSize ? 'lg:grid-cols-3 xl:grid-cols-6' : 'lg:grid-cols-5'
          } gap-3`}
        >
          {/* Severity */}
          <div className="flex flex-col gap-1">
            <label className="text-[11px] font-mono font-medium text-[#706D67] flex items-center gap-1">
              <Filter className="w-3 h-3" />
              Severity
            </label>
            <select
              aria-label="Severity filter"
              value={values.severity}
              onChange={(e) => updateField('severity', e.target.value)}
              className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs font-mono text-[#262624] focus:outline-none focus:border-[#262624]"
            >
              {SEVERITY_OPTIONS.map((opt) => (
                <option key={opt.value || 'all'} value={opt.value}>
                  {opt.label}
                </option>
              ))}
            </select>
          </div>

          {/* Source Dataset */}
          <div className="flex flex-col gap-1">
            <div className="flex items-center justify-between gap-2">
              <label className="text-[11px] font-mono font-medium text-[#706D67]">
                Source {availableSources.length > 0 ? `(${availableSources.length})` : ''}
              </label>
              {availableSources.length > 0 && isManualSource && (
                <button
                  type="button"
                  onClick={() => setIsManualSource(false)}
                  className="text-[10px] font-mono underline text-[#887B70] hover:text-[#262624]"
                >
                  Use list
                </button>
              )}
            </div>
            {availableSources.length > 0 && !isManualSource ? (
              <select
                aria-label="Source dataset filter"
                value={values.source}
                onChange={(e) => {
                  if (e.target.value === '__manual__') {
                    setIsManualSource(true);
                    return;
                  }
                  updateField('source', e.target.value);
                }}
                className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs font-mono text-[#262624] focus:outline-none focus:border-[#262624]"
              >
                <option value="">All Sources ({availableSources.length})</option>
                {values.source !== '' && !availableSources.includes(values.source) && (
                  <option value={values.source}>{values.source} (custom)</option>
                )}
                {availableSources.map((src) => (
                  <option key={src} value={src}>
                    {src}
                  </option>
                ))}
                <option value="__manual__">Enter custom source…</option>
              </select>
            ) : (
              <input
                type="text"
                aria-label="Source dataset filter"
                value={values.source}
                onChange={(e) => {
                  updateField('source', e.target.value);
                  if (e.target.value !== '') {
                    setIsManualSource(true);
                  }
                }}
                placeholder="e.g. Android, Hadoop"
                className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs font-mono text-[#262624] placeholder-[#706D67]/70 focus:outline-none focus:border-[#262624]"
              />
            )}
          </div>

          {/* Component */}
          <div className="flex flex-col gap-1">
            <label className="text-[11px] font-mono font-medium text-[#706D67]">
              Component
            </label>
            <input
              type="text"
              aria-label="Component filter"
              value={values.component}
              onChange={(e) => updateField('component', e.target.value)}
              placeholder="e.g. Backend, FS"
              className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs font-mono text-[#262624] placeholder-[#706D67]/70 focus:outline-none focus:border-[#262624]"
            />
          </div>

          {/* From Timestamp */}
          <div className="flex flex-col gap-1">
            <label className="text-[11px] font-mono font-medium text-[#706D67] flex items-center gap-1">
              <Clock className="w-3 h-3" />
              From (Epoch sec)
            </label>
            <input
              type="text"
              inputMode="numeric"
              aria-label="Start timestamp"
              value={values.from}
              onChange={(e) => updateField('from', e.target.value)}
              placeholder="e.g. 1"
              className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs font-mono text-[#262624] placeholder-[#706D67]/70 focus:outline-none focus:border-[#262624]"
            />
          </div>

          {/* To Timestamp */}
          <div className="flex flex-col gap-1">
            <label className="text-[11px] font-mono font-medium text-[#706D67] flex items-center gap-1">
              <Clock className="w-3 h-3" />
              To (Epoch sec)
            </label>
            <input
              type="text"
              inputMode="numeric"
              aria-label="End timestamp"
              value={values.to}
              onChange={(e) => updateField('to', e.target.value)}
              placeholder="e.g. 1700000000"
              className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs font-mono text-[#262624] placeholder-[#706D67]/70 focus:outline-none focus:border-[#262624]"
            />
          </div>

          {/* Page Size */}
          {showPageSize && (
            <div className="flex flex-col gap-1">
              <label className="text-[11px] font-mono font-medium text-[#706D67]">
                Page Size
              </label>
              <select
                aria-label="Page size"
                value={values.limit}
                disabled={isLoading}
                onChange={(e) => {
                  const newLimit = Number(e.target.value);
                  if (onPageSizeChange) {
                    onPageSizeChange(newLimit);
                  } else {
                    updateField('limit', newLimit);
                  }
                }}
                className="border border-[#E5E0D8] bg-[#FAF9F6] rounded-xl px-3 py-2 text-xs font-mono text-[#262624] focus:outline-none focus:border-[#262624] disabled:opacity-50"
              >
                {PAGE_SIZE_OPTIONS.map((sz) => (
                  <option key={sz} value={sz}>
                    {sz} / page
                  </option>
                ))}
              </select>
            </div>
          )}
        </div>
      </div>

      {validationError && (
        <div
          role="alert"
          className="rounded-xl px-4 py-2.5 border border-[#E7BFB5] bg-[#FDF1ED] text-[#9E3B24] text-xs font-mono"
        >
          {validationError}
        </div>
      )}
    </form>
  );
}
