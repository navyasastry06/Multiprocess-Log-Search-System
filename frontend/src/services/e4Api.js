export function getE4ApiBaseUrl() {
  const primary = typeof import.meta.env.VITE_E4_API_URL === 'string'
    ? import.meta.env.VITE_E4_API_URL.trim()
    : '';
  const legacyFallback = typeof import.meta.env.VITE_E3_API_URL === 'string'
    ? import.meta.env.VITE_E3_API_URL.trim()
    : '';
  const raw = primary || legacyFallback;
  return raw ? raw.replace(/\/+$/, '') : '';
}

export function getDisplayApiTarget() {
  return getE4ApiBaseUrl() || 'Same-Origin Proxy (/api)';
}

function defaultStatusMessage(status, statusText) {
  if (status === 400) return 'Invalid request or query parameters (HTTP 400).';
  if (status === 401) return 'Administrator authentication is required (HTTP 401).';
  if (status === 403) return 'Request rejected by origin or CSRF policy (HTTP 403).';
  if (status === 404) return 'Requested E4 API endpoint was not found (HTTP 404).';
  if (status === 408) return 'E4 server request timed out (HTTP 408).';
  if (status === 429) return 'Too many requests; rate limit temporarily exceeded (HTTP 429).';
  if (status === 500) return 'Backend internal error (HTTP 500).';
  if (status === 502 || status === 504) return `Search service unreachable via gateway (HTTP ${status}).`;
  if (status === 503) return 'Service is temporarily unavailable (HTTP 503).';
  return `E4 server returned HTTP ${status} ${statusText || ''}`.trim();
}

async function fetchJson(
  url,
  {
    method = 'GET',
    body = undefined,
    csrfToken = '',
    includeCredentials = false,
    timeoutMs = 15000,
    signal: externalSignal = undefined
  } = {}
) {
  const controller = new AbortController();
  let timedOut = false;

  const onExternalAbort = () => controller.abort();

  if (externalSignal) {
    if (externalSignal.aborted) {
      const abortErr = new Error('Request aborted.');
      abortErr.name = 'AbortError';
      abortErr.code = 'ABORTED';
      abortErr.isAborted = true;
      throw abortErr;
    }
    externalSignal.addEventListener('abort', onExternalAbort, { once: true });
  }

  const timer = setTimeout(() => {
    timedOut = true;
    controller.abort();
  }, timeoutMs);

  const headers = { Accept: 'application/json' };
  let serializedBody;
  if (method !== 'GET' && method !== 'HEAD') {
    headers['Content-Type'] = 'application/json';
    serializedBody = JSON.stringify(body === undefined ? {} : body);
    if (csrfToken) {
      headers['X-CSRF-Token'] = csrfToken;
    }
  }

  const start = performance.now();
  let response;
  try {
    response = await fetch(url, {
      method,
      headers,
      body: serializedBody,
      credentials: includeCredentials ? 'include' : 'same-origin',
      signal: controller.signal
    });
  } catch (err) {
    clearTimeout(timer);
    if (externalSignal) externalSignal.removeEventListener('abort', onExternalAbort);

    if (err && err.name === 'AbortError') {
      if (timedOut) {
        const timeoutErr = new Error(`Request timed out after ${timeoutMs / 1000}s while waiting for server.`);
        timeoutErr.code = 'TIMEOUT';
        throw timeoutErr;
      }
      const abortErr = new Error('Request cancelled.');
      abortErr.name = 'AbortError';
      abortErr.code = 'ABORTED';
      abortErr.isAborted = true;
      throw abortErr;
    }

    const netErr = new Error(
      `Unable to reach the log search backend (${getDisplayApiTarget()}). Verify that the E4 server is running.`
    );
    netErr.code = 'NETWORK_ERROR';
    throw netErr;
  }

  clearTimeout(timer);
  if (externalSignal) externalSignal.removeEventListener('abort', onExternalAbort);

  const browserLatencyMs = performance.now() - start;
  const retryAfter = response.headers ? response.headers.get('Retry-After') : null;

  let rawText = '';
  try {
    rawText = await response.text();
  } catch {
    throw new Error('Failed to read response body from E4 server.');
  }

  let data = null;
  if (rawText) {
    try {
      data = JSON.parse(rawText);
    } catch {
      const parseErr = new Error(`E4 server returned malformed JSON (HTTP ${response.status}).`);
      parseErr.status = response.status;
      parseErr.code = 'MALFORMED_JSON';
      throw parseErr;
    }
  }

  if (!response.ok) {
    const serverMessage =
      data && typeof data.error === 'string' && data.error.trim()
        ? data.error.trim()
        : defaultStatusMessage(response.status, response.statusText);
    const httpErr = new Error(serverMessage);
    httpErr.status = response.status;
    httpErr.code = `HTTP_${response.status}`;
    httpErr.data = data;
    httpErr.browserLatencyMs = browserLatencyMs;
    if (retryAfter !== null && retryAfter !== '') {
      httpErr.retryAfter = retryAfter;
    }
    throw httpErr;
  }

  if (!data || typeof data !== 'object') {
    throw new Error('E4 server returned an empty or invalid JSON payload.');
  }

  return { data, browserLatencyMs, retryAfter };
}

function buildSearchParams({
  q = '',
  mode = 'and',
  severity = '',
  source = '',
  component = '',
  from = '',
  to = '',
  limit = 20,
  offset = 0
} = {}) {
  const params = new URLSearchParams();
  if (q !== undefined && q !== null && String(q).trim() !== '') {
    params.set('q', String(q).trim());
  }
  params.set('mode', String(mode).toLowerCase() === 'or' ? 'or' : 'and');

  if (severity !== undefined && severity !== null && String(severity).trim() !== '') {
    params.set('severity', String(severity).trim());
  }
  if (source !== undefined && source !== null && String(source).trim() !== '') {
    params.set('source', String(source).trim());
  }
  if (component !== undefined && component !== null && String(component).trim() !== '') {
    params.set('component', String(component).trim());
  }
  if (from !== '' && from !== null && from !== undefined) {
    params.set('from', String(from).trim());
  }
  if (to !== '' && to !== null && to !== undefined) {
    params.set('to', String(to).trim());
  }
  if (limit !== '' && limit !== null && limit !== undefined) {
    params.set('limit', String(limit));
  }
  if (offset !== '' && offset !== null && offset !== undefined) {
    params.set('offset', String(offset));
  }
  return params;
}

// -----------------------------------------------------------------------------
// Public Read-Only API (/api/public/*)
// -----------------------------------------------------------------------------

export async function checkPublicHealth(options = {}) {
  const base = getE4ApiBaseUrl();
  try {
    const { data, browserLatencyMs } = await fetchJson(`${base}/api/public/health`, {
      includeCredentials: false,
      timeoutMs: options.timeoutMs ?? 8000,
      signal: options.signal
    });
    return {
      searchReady: Boolean(data.search_ready),
      status: data.status || 'available',
      browserLatencyMs
    };
  } catch (err) {
    if (
      err &&
      err.status === 503 &&
      err.data &&
      typeof err.data === 'object' &&
      ('search_ready' in err.data || 'status' in err.data)
    ) {
      return {
        searchReady: Boolean(err.data.search_ready),
        status: err.data.status || 'unavailable',
        browserLatencyMs: err.browserLatencyMs ?? null
      };
    }
    throw err;
  }
}

export async function fetchPublicSources(options = {}) {
  const base = getE4ApiBaseUrl();
  const { data } = await fetchJson(`${base}/api/public/sources`, {
    includeCredentials: false,
    timeoutMs: options.timeoutMs ?? 8000,
    signal: options.signal
  });
  if (!Array.isArray(data.sources)) {
    throw new Error('Invalid /api/public/sources response format.');
  }
  return data.sources;
}

export async function searchPublicLogs(searchInput = {}, options = {}) {
  const base = getE4ApiBaseUrl();
  const params = buildSearchParams(searchInput);
  return fetchJson(`${base}/api/public/search?${params.toString()}`, {
    includeCredentials: false,
    timeoutMs: options.timeoutMs ?? 20000,
    signal: options.signal
  });
}

// -----------------------------------------------------------------------------
// Administrator Authentication API (/api/auth/*)
// -----------------------------------------------------------------------------

export async function fetchAuthSession(options = {}) {
  const base = getE4ApiBaseUrl();
  const { data } = await fetchJson(`${base}/api/auth/session`, {
    includeCredentials: true,
    timeoutMs: options.timeoutMs ?? 8000,
    signal: options.signal
  });
  return {
    authenticated: Boolean(data.authenticated),
    configured: Boolean(data.configured),
    username: typeof data.username === 'string' ? data.username : '',
    csrfToken: typeof data.csrf_token === 'string' ? data.csrf_token : '',
    expiresIn: typeof data.expires_in === 'number' ? data.expires_in : 0
  };
}

export async function loginAdmin(username, password, options = {}) {
  const base = getE4ApiBaseUrl();
  const { data } = await fetchJson(`${base}/api/auth/login`, {
    method: 'POST',
    body: { username, password },
    includeCredentials: true,
    timeoutMs: options.timeoutMs ?? 10000,
    signal: options.signal
  });
  return {
    authenticated: Boolean(data.authenticated),
    username: typeof data.username === 'string' ? data.username : '',
    csrfToken: typeof data.csrf_token === 'string' ? data.csrf_token : '',
    expiresIn: typeof data.expires_in === 'number' ? data.expires_in : 0
  };
}

export async function logoutAdmin(csrfToken, options = {}) {
  const base = getE4ApiBaseUrl();
  const { data } = await fetchJson(`${base}/api/auth/logout`, {
    method: 'POST',
    body: {},
    csrfToken,
    includeCredentials: true,
    timeoutMs: options.timeoutMs ?? 8000,
    signal: options.signal
  });
  return Boolean(data.logged_out);
}

// -----------------------------------------------------------------------------
// Administrator API (/api/admin/*)
// -----------------------------------------------------------------------------

function normalizeAdminHealth(data, browserLatencyMs) {
  const backend = data.backend || 'postgresql';
  const isLocalTsv = backend === 'local_tsv';
  return {
    ok: Boolean(data.status === 'ok' && data.e3_ready && (isLocalTsv || data.db_connected)),
    status: data.status || 'unknown',
    engine: data.engine || 'E4',
    backend,
    e3Ready: Boolean(data.e3_ready),
    dbConnected: Boolean(data.db_connected),
    indexPopulated: Boolean(data.index_populated),
    checkMs: typeof data.check_ms === 'number' ? data.check_ms : null,
    authenticatedUser: typeof data.authenticated_user === 'string' ? data.authenticated_user : '',
    browserLatencyMs,
    error: typeof data.error === 'string' ? data.error : ''
  };
}

export async function checkAdminHealth(options = {}) {
  const base = getE4ApiBaseUrl();
  try {
    const { data, browserLatencyMs } = await fetchJson(`${base}/api/admin/health`, {
      includeCredentials: true,
      timeoutMs: options.timeoutMs ?? 8000,
      signal: options.signal
    });
    return normalizeAdminHealth(data, browserLatencyMs);
  } catch (err) {
    if (
      err &&
      err.status === 503 &&
      err.data &&
      typeof err.data === 'object' &&
      ('status' in err.data || 'db_connected' in err.data || 'e3_ready' in err.data)
    ) {
      return normalizeAdminHealth(err.data, err.browserLatencyMs ?? null);
    }
    throw err;
  }
}

export async function fetchAdminSources(options = {}) {
  const base = getE4ApiBaseUrl();
  const { data } = await fetchJson(`${base}/api/admin/sources`, {
    includeCredentials: true,
    timeoutMs: options.timeoutMs ?? 8000,
    signal: options.signal
  });
  if (!Array.isArray(data.sources)) {
    throw new Error('Invalid /api/admin/sources response format.');
  }
  return data.sources;
}

export async function searchAdminLogs(searchInput = {}, options = {}) {
  const base = getE4ApiBaseUrl();
  const params = buildSearchParams(searchInput);
  return fetchJson(`${base}/api/admin/search?${params.toString()}`, {
    includeCredentials: true,
    timeoutMs: options.timeoutMs ?? 20000,
    signal: options.signal
  });
}

export async function fetchAdminEngineStatus(options = {}) {
  const base = getE4ApiBaseUrl();
  const { data, browserLatencyMs } = await fetchJson(`${base}/api/admin/engine/status`, {
    includeCredentials: true,
    timeoutMs: options.timeoutMs ?? 10000,
    signal: options.signal
  });
  return { data, browserLatencyMs };
}

export async function triggerAdminE1Produce(config = {}, csrfToken, options = {}) {
  const base = getE4ApiBaseUrl();
  const payload = {
    producer_count: Number(config.producer_count ?? 1),
    records_per_producer: Number(config.records_per_producer ?? config.count ?? 100),
    start_producer_id: Number(config.start_producer_id ?? config.producer_id ?? 1)
  };
  const sev = typeof config.severity === 'string' ? config.severity.trim() : '';
  const src = typeof config.source === 'string' ? config.source.trim() : '';
  const msg = typeof config.message === 'string' ? config.message.trim() : '';
  if (sev) payload.severity = sev;
  if (src) payload.source = src;
  if (msg) payload.message = msg;

  const { data } = await fetchJson(`${base}/api/admin/e1/produce`, {
    method: 'POST',
    body: payload,
    csrfToken,
    includeCredentials: true,
    timeoutMs: options.timeoutMs ?? 20000,
    signal: options.signal
  });
  return data;
}

export async function triggerAdminE2Index({ mode = 'update' } = {}, csrfToken, options = {}) {
  const base = getE4ApiBaseUrl();
  const { data } = await fetchJson(`${base}/api/admin/e2/index`, {
    method: 'POST',
    body: { mode },
    csrfToken,
    includeCredentials: true,
    timeoutMs: options.timeoutMs ?? 15000,
    signal: options.signal
  });
  return data;
}

export async function triggerAdminE5Recover(csrfToken, options = {}) {
  const base = getE4ApiBaseUrl();
  const { data } = await fetchJson(`${base}/api/admin/e5/recover`, {
    method: 'POST',
    body: {},
    csrfToken,
    includeCredentials: true,
    timeoutMs: options.timeoutMs ?? 15000,
    signal: options.signal
  });
  return data;
}

export async function triggerAdminE5Reset(csrfToken, options = {}) {
  const base = getE4ApiBaseUrl();
  const { data } = await fetchJson(`${base}/api/admin/e5/reset`, {
    method: 'POST',
    body: { confirm: 'RESET' },
    csrfToken,
    includeCredentials: true,
    timeoutMs: options.timeoutMs ?? 15000,
    signal: options.signal
  });
  return data;
}
