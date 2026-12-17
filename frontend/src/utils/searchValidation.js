export const SEVERITY_OPTIONS = [
  { value: '', label: 'All Severities' },
  { value: 'ERROR', label: 'ERROR' },
  { value: 'WARN', label: 'WARN / WARNING' },
  { value: 'FATAL', label: 'FATAL' },
  { value: 'SEVERE', label: 'SEVERE' },
  { value: 'CRITICAL', label: 'CRITICAL' },
  { value: 'ALERT', label: 'ALERT' },
  { value: 'EMERGENCY', label: 'EMERGENCY' },
  { value: 'INFO', label: 'INFO' },
  { value: 'NOTICE', label: 'NOTICE' },
  { value: 'DEBUG', label: 'DEBUG' },
  { value: 'VERBOSE', label: 'VERBOSE' },
  { value: 'UNKNOWN', label: 'UNKNOWN (NULL)' }
];

export const PAGE_SIZE_OPTIONS = [10, 20, 50, 100];

export const SAMPLE_QUERIES = [
  { label: 'database', q: 'database', mode: 'and' },
  { label: 'connection broken', q: 'connection broken', mode: 'and' },
  { label: 'disk OR error', q: 'disk error', mode: 'or' },
  { label: 'memory failure', q: 'memory failure', mode: 'and' }
];

const MAX_INT64 = 9223372036854775807n;

export function parseNonNegativeInt64(raw, fieldLabel) {
  if (!/^\d+$/.test(raw)) {
    return {
      value: null,
      error: `${fieldLabel} must be a non-negative integer (Unix epoch seconds).`
    };
  }
  const value = BigInt(raw);
  if (value > MAX_INT64) {
    return {
      value: null,
      error: `${fieldLabel} exceeds maximum supported signed 64-bit integer (${MAX_INT64.toString()}).`
    };
  }
  return { value, error: '' };
}

export function validateSearchForm(opts = {}) {
  const qVal = String(opts.q ?? '').trim();
  const sevVal = String(opts.severity ?? '').trim();
  const srcVal = String(opts.source ?? '').trim();
  const compVal = String(opts.component ?? '').trim();
  const fromRaw = String(opts.from ?? '').trim();
  const toRaw = String(opts.to ?? '').trim();

  if (!qVal && !sevVal && !srcVal && !compVal && !fromRaw && !toRaw) {
    return 'Enter a search keyword or choose at least one filter (severity, source, component, or time range).';
  }

  let parsedFrom = null;
  if (fromRaw !== '') {
    const parsed = parseNonNegativeInt64(fromRaw, 'Start timestamp');
    if (parsed.error) return parsed.error;
    parsedFrom = parsed.value;
  }

  let parsedTo = null;
  if (toRaw !== '') {
    const parsed = parseNonNegativeInt64(toRaw, 'End timestamp');
    if (parsed.error) return parsed.error;
    parsedTo = parsed.value;
  }

  if (parsedFrom !== null && parsedTo !== null && parsedFrom > parsedTo) {
    return 'Invalid timestamp range: Start timestamp cannot be greater than End timestamp.';
  }

  return '';
}

export function hasSearchCriteria(opts = {}) {
  return Boolean(
    String(opts.q ?? '').trim() ||
      String(opts.severity ?? '').trim() ||
      String(opts.source ?? '').trim() ||
      String(opts.component ?? '').trim() ||
      String(opts.from ?? '').trim() ||
      String(opts.to ?? '').trim()
  );
}

export function normalizeLimit(val) {
  const n = Number(val);
  return PAGE_SIZE_OPTIONS.includes(n) ? n : 20;
}

export function normalizeOffset(val) {
  const n = Number(val);
  if (!Number.isFinite(n) || n < 0) return 0;
  return Math.floor(n);
}

const VALID_ADMIN_TABS = ['DIAGNOSTICS', 'OPERATIONS', 'SEARCH', 'SIMULATOR'];

function parseParamsObject(sp) {
  return {
    q: sp.get('q') ?? '',
    mode: (sp.get('mode') || '').toLowerCase() === 'or' ? 'or' : 'and',
    severity: sp.get('severity') ?? '',
    source: sp.get('source') ?? '',
    component: sp.get('component') ?? '',
    from: sp.get('from') ?? '',
    to: sp.get('to') ?? '',
    limit: normalizeLimit(sp.get('limit')),
    offset: normalizeOffset(sp.get('offset'))
  };
}

function appendSearchQueryParams(params, state = {}, omitDefaultLimitWhenEmpty = false) {
  const q = String(state.q ?? '').trim();
  const mode = String(state.mode || 'and').toLowerCase() === 'or' ? 'or' : 'and';
  const severity = String(state.severity ?? '').trim();
  const source = String(state.source ?? '').trim();
  const component = String(state.component ?? '').trim();
  const from = String(state.from ?? '').trim();
  const to = String(state.to ?? '').trim();
  const limit = normalizeLimit(state.limit);
  const offset = normalizeOffset(state.offset);
  const anyFilter = Boolean(q || severity || source || component || from || to);

  if (q) params.set('q', q);
  if (mode !== 'and' || anyFilter) {
    params.set('mode', mode);
  }
  if (severity) params.set('severity', severity);
  if (source) params.set('source', source);
  if (component) params.set('component', component);
  if (from) params.set('from', from);
  if (to) params.set('to', to);
  if (limit !== 20 || anyFilter || (!omitDefaultLimitWhenEmpty && params.toString())) {
    params.set('limit', String(limit));
  }
  if (offset > 0) params.set('offset', String(offset));
}

export function parseSearchHash(hashStr = '') {
  const clean = String(hashStr || '').replace(/^#/, '');
  const qIdx = clean.indexOf('?');
  const rawQuery = qIdx >= 0 ? clean.slice(qIdx + 1) : '';
  return parseParamsObject(new URLSearchParams(rawQuery));
}

export function buildSearchHash(state = {}) {
  const params = new URLSearchParams();
  appendSearchQueryParams(params, state, false);
  const qs = params.toString();
  return qs ? `search?${qs}` : 'search';
}

export function parseAdminHash(hashStr = '') {
  const clean = String(hashStr || '').replace(/^#/, '');
  const qIdx = clean.indexOf('?');
  const pathPart = (qIdx >= 0 ? clean.slice(0, qIdx) : clean).toLowerCase();
  const rawQuery = qIdx >= 0 ? clean.slice(qIdx + 1) : '';
  const sp = new URLSearchParams(rawQuery);
  const rawTab = String(sp.get('tab') || '').trim().toUpperCase();
  const searchParams = parseParamsObject(sp);

  let tab = 'DIAGNOSTICS';
  if (VALID_ADMIN_TABS.includes(rawTab)) {
    tab = rawTab;
  } else if (pathPart === 'simulator') {
    tab = 'SIMULATOR';
  } else if (hasSearchCriteria(searchParams)) {
    tab = 'SEARCH';
  }

  return { tab, searchParams };
}

export function buildAdminHash(tab = 'DIAGNOSTICS', searchState = null) {
  const normTab = VALID_ADMIN_TABS.includes(String(tab || '').toUpperCase())
    ? String(tab).toUpperCase()
    : 'DIAGNOSTICS';

  const params = new URLSearchParams();
  if (normTab === 'OPERATIONS') {
    params.set('tab', 'operations');
  } else if (normTab === 'SIMULATOR') {
    params.set('tab', 'simulator');
  } else if (normTab === 'SEARCH') {
    params.set('tab', 'search');
    if (searchState && hasSearchCriteria(searchState)) {
      appendSearchQueryParams(params, searchState, true);
    }
  }

  const qs = params.toString();
  return qs ? `admin?${qs}` : 'admin';
}

export function formatEpochUtc(epochSeconds, isComplete) {
  if (!epochSeconds || epochSeconds === 0) {
    return 'Missing (NULL)';
  }
  try {
    const d = new Date(Number(epochSeconds) * 1000);
    if (Number.isNaN(d.getTime())) return String(epochSeconds);
    const iso = d.toISOString().replace('T', ' ').replace(/\.\d+Z$/, ' UTC');
    return isComplete ? iso : `${iso} (epoch ${epochSeconds})`;
  } catch {
    return String(epochSeconds);
  }
}

export function getSeverityBadgeClass(severity) {
  const sev = (severity || '').toUpperCase();
  if (
    sev === 'ERROR' ||
    sev === 'FATAL' ||
    sev === 'SEVERE' ||
    sev === 'CRITICAL' ||
    sev === 'ALERT' ||
    sev === 'EMERGENCY'
  ) {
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
