const API_BASE_URL = (import.meta.env.VITE_E3_API_URL || '').trim().replace(/\/+$/, '');

function ensureApiConfigured() {
  if (!API_BASE_URL) {
    throw new Error(
      'E4 API endpoint is not configured. Set VITE_E3_API_URL in frontend/.env.'
    );
  }
  return API_BASE_URL;
}

async function fetchJsonWithTimeout(url, timeoutMs = 15000) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), timeoutMs);
  const start = performance.now();

  let response;
  try {
    response = await fetch(url, {
      method: 'GET',
      headers: { Accept: 'application/json' },
      signal: controller.signal
    });
  } catch (err) {
    clearTimeout(timer);
    if (err && err.name === 'AbortError') {
      const timeoutErr = new Error(`Request timed out after ${timeoutMs / 1000}s while waiting for E4 server.`);
      timeoutErr.code = 'TIMEOUT';
      throw timeoutErr;
    }
    const netErr = new Error(
      'Unable to reach the E4 HTTP server. Verify that logsearch serve 18080 is running.'
    );
    netErr.code = 'NETWORK_ERROR';
    throw netErr;
  }

  clearTimeout(timer);
  const browserLatencyMs = performance.now() - start;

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
    const serverMessage = data && typeof data.error === 'string' && data.error.trim()
      ? data.error.trim()
      : `E4 server returned HTTP ${response.status} ${response.statusText || ''}`.trim();
    const httpErr = new Error(serverMessage);
    httpErr.status = response.status;
    httpErr.data = data;
    throw httpErr;
  }

  if (!data || typeof data !== 'object') {
    throw new Error('E4 server returned an empty or invalid JSON payload.');
  }

  return { data, browserLatencyMs };
}

export async function checkE3Health() {
  const base = ensureApiConfigured();
  const { data, browserLatencyMs } = await fetchJsonWithTimeout(`${base}/health`, 8000);
  return {
    ok: Boolean(data.status === 'ok' && data.db_connected && data.e3_ready),
    status: data.status || 'unknown',
    engine: data.engine || 'E4',
    backend: data.backend || 'postgresql',
    e3Ready: Boolean(data.e3_ready),
    dbConnected: Boolean(data.db_connected),
    indexPopulated: Boolean(data.index_populated),
    checkMs: typeof data.check_ms === 'number' ? data.check_ms : null,
    browserLatencyMs,
    error: data.error || ''
  };
}

export async function fetchE3Sources() {
  const base = ensureApiConfigured();
  const { data } = await fetchJsonWithTimeout(`${base}/sources`, 8000);
  if (!Array.isArray(data.sources)) {
    throw new Error('Invalid /sources response format from E4 server.');
  }
  return data.sources;
}

export async function searchE3Logs({
  q = '',
  mode = 'and',
  severity = '',
  source = '',
  component = '',
  from = '',
  to = '',
  limit = 20,
  offset = 0
}) {
  const base = ensureApiConfigured();
  const params = new URLSearchParams();

  if (q !== undefined && q !== null && String(q).trim() !== '') {
    params.set('q', String(q).trim());
  }
  params.set('mode', mode === 'or' ? 'or' : 'and');
  if (severity) params.set('severity', severity);
  if (source) params.set('source', source.trim());
  if (component) params.set('component', component.trim());
  if (from !== '' && from !== null && from !== undefined) params.set('from', String(from).trim());
  if (to !== '' && to !== null && to !== undefined) params.set('to', String(to).trim());
  params.set('limit', String(limit));
  params.set('offset', String(offset));

  const url = `${base}/search?${params.toString()}`;
  return fetchJsonWithTimeout(url, 15000);
}
