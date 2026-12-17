# Multiprocess Log Search System

A C++17 multiprocess log ingestion, persistent inverted-index, PostgreSQL/Supabase query, and HTTP API system paired with a React 18 + Vite + Tailwind CSS web interface.

---

## 1. Architecture Overview (E1–E5)

The backend consists of five engines compiled into `backend/build/logsearch.exe`, while `frontend/` provides a public search experience and an authenticated administrator dashboard:

| Engine / Layer | Source | Current Responsibility & Storage Scope |
|---|---|---|
| **E1 — Ingestion** | `backend/src/e1_ingestion.cpp` | Appends 5-field TSV log records (`id`, `timestamp`, `severity`, `source`, `message`) to local `logs.tsv` using Win32 `LockFileEx` + `FlushFileBuffers` (or POSIX `flock` + `fsync`) and signals `Local\LogSearch_NewRecords_Event`. |
| **E2 — Inverted Index** | `backend/src/e2_index.cpp` | Maintains a deterministic local `std::map<std::string, std::set<unsigned long long>>` inverted index (`index.tsv`) and `CHECKPOINT_V2` state (`index.tsv.checkpoint`) with 64-bit FNV-1a checksums, log-prefix fingerprinting, and atomic file replacement (`MoveFileExA` / `rename`). |
| **E3 — Query Engine** | `backend/src/e3_query.cpp` | Connects to PostgreSQL/Supabase via a bounded connection pool (`PgConnectionPool`, default size `8` in `default_db_pool()`), queries `public.index_term`, `public.record_term`, `public.logs`, and `public.source` (`18` datasets), and applies `AND`/`OR` matching, severity normalization (`WARNING` -> `WARN`, NULL -> `UNKNOWN`), source/component filtering, epoch timestamp filtering, and pagination. Also supports explicit offline TSV search via `search_logs_tsv`. |
| **E4 — HTTP Query & Security Service** | `backend/src/e4_http.cpp`, `backend/src/e4_security.cpp` | Cross-platform HTTP/1.1 server (`Winsock2` on Windows, POSIX sockets on Unix) binding to `127.0.0.1:<port>` with bounded workers (default `8`), bounded pending queue (default `64`), configurable I/O timeout (default `5000 ms`), per-IP rate limiting, PBKDF2-HMAC-SHA256 single-admin authentication, `HttpOnly` session cookies, CSRF validation, trusted-origin CORS, and public search redaction. |
| **E5 — Recovery** | `backend/src/e5_recovery.cpp` | Inspects local `logs.tsv` for incomplete/non-newline-terminated trailing records, atomically truncates torn tails back to the last valid newline, and rebuilds `index.tsv` via E2 `build_index()`. |
| **Frontend** | `frontend/src/` | React 18 + Vite 6 + Tailwind CSS UI separating unauthenticated **Public Log Search** (`#` landing + `#search?...` URL-synced results) from the **Administrator Dashboard** (`#admin-login` / `#admin`), routed through Vite's same-origin `/api` proxy during development/preview. |

> **Important Storage Distinction:** E3 serves indexed search queries directly against PostgreSQL/Supabase (`public.logs`, `public.source`, `public.index_term`, `public.record_term`). HTTP admin operations for E1, E2, and E5 (`POST /api/admin/e1/produce`, `POST /api/admin/e2/index`, `POST /api/admin/e5/recover`) operate on local TSV and index files under `data/` relative to the server's working directory; PostgreSQL ingestion via HTTP is disabled (`"http_postgres_ingestion": false`).

---

## 2. Windows Prerequisites & Backend Build

### Prerequisites (Windows — MSYS2 UCRT64)
- **MSYS2 UCRT64** toolchain and libraries:
  - `mingw-w64-ucrt-x86_64-gcc` (GCC/G++ with C++17)
  - `mingw-w64-ucrt-x86_64-cmake` (CMake >= 3.16)
  - `mingw-w64-ucrt-x86_64-ninja` (Ninja generator)
  - `mingw-w64-ucrt-x86_64-postgresql` (`libpq` headers and libraries)
  - `mingw-w64-ucrt-x86_64-openssl` (`OpenSSL::Crypto` for PBKDF2-HMAC-SHA256 and secure random tokens)
- Windows system library `ws2_32` (linked automatically by `backend/CMakeLists.txt`).
- **Frontend:** Node.js and `npm`.

Install the MSYS2 UCRT64 packages from an MSYS2 UCRT64 shell:
```bash
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-postgresql mingw-w64-ucrt-x86_64-openssl
```

### Build the Backend (`logsearch.exe` and `unit_tests.exe`)
From PowerShell at the repository root:
```powershell
$env:PATH = "C:\msys64\ucrt64\bin;" + $env:PATH
cmake -G Ninja -S backend -B backend/build
cmake --build backend/build
```
The compiled executables are placed at `backend/build/logsearch.exe` and `backend/build/unit_tests.exe`. Keep `C:\msys64\ucrt64\bin` on `PATH` when running them so `libpq.dll` and OpenSSL runtime DLLs resolve cleanly.

---

## 3. Environment Configuration

Backend configuration is resolved from **process environment variables first**, then the nearest `.env` file checking `./.env`, `../.env`, and `../../.env` relative to the executable's working directory. Copy `.env.example` to `.env` at the repository root and fill in your credentials safely (`.env` is gitignored):

### Backend Database Variables (`backend/src/db.cpp`)
| Variable | Required | Default | Description |
|---|---|---|---|
| `DB_HOST` | Yes | — | PostgreSQL / Supabase host |
| `DB_PORT` | No | `5432` | Port (`1..65535`) |
| `DB_NAME` | Yes | — | Database name (e.g. `postgres`) |
| `DB_USER` | Yes | — | Database user |
| `DB_PASSWORD` | Yes | — | Database password |
| `DB_SSLMODE` | No | `require` | `disable`, `allow`, `prefer`, `require`, `verify-ca`, or `verify-full` |
| `DB_CONNECT_TIMEOUT` | No | `10` | Connection timeout in seconds (`1..300`) |

### Backend Administrator Auth & CORS Variables (`backend/src/e4_security.cpp`)
| Variable | Required | Default | Description |
|---|---|---|---|
| `ADMIN_USERNAME` | For admin login | — | Single administrator username (`1..64` safe chars) |
| `ADMIN_PASSWORD_HASH` | For admin login | — | PBKDF2-HMAC-SHA256 hash (`pbkdf2_sha256$...`) |
| `ADMIN_SESSION_TTL_SECONDS` | No | `3600` | Session lifetime (`60..86400` seconds) |
| `ADMIN_COOKIE_SECURE` | No | `false` | Set `true` in HTTPS deployments to add `; Secure` to `Set-Cookie` |
| `ADMIN_ALLOW_JSON_TOKEN` | No | `false` | Set `true` only if non-browser CLI callers require `token` in login JSON |
| `CORS_ALLOWED_ORIGINS` | No | Local Vite ports | Comma-separated trusted `http(s)://host[:port]` origins (`CORS_ALLOWED_ORIGIN` alias supported). Default trusted origins: `localhost` and `127.0.0.1` on ports `3000`, `4173`, `5173`. |

Generate `ADMIN_PASSWORD_HASH` from PowerShell using `logsearch.exe hash-password` (reads password from stdin):
```powershell
$env:PATH = "C:\msys64\ucrt64\bin;" + $env:PATH
.\backend\build\logsearch.exe hash-password
```

### Frontend Environment Variables (`frontend/.env.example`)
| Variable | Default | Description |
|---|---|---|
| `VITE_E4_PROXY_TARGET` | `http://127.0.0.1:18080` | Shell environment override for Vite dev/preview `/api` proxy target in `frontend/vite.config.js` |
| `VITE_E4_API_URL` | `""` (same-origin `/api`) | Optional explicit backend base URL (`VITE_E3_API_URL` fallback); leave unset to use the Vite `/api` proxy |

---

## 4. Backend Startup & CLI Commands

Run from the repository root so `./.env` and `data/` resolve consistently:

```powershell
$env:PATH = "C:\msys64\ucrt64\bin;" + $env:PATH
.\backend\build\logsearch.exe serve 18080
```

Other supported `logsearch.exe` CLI commands (`backend/src/main.cpp`):
- `produce <log> <count> <producer-id>` — Append E1 records to local TSV and signal IPC event.
- `index <log> <index>` — Build local E2 inverted index and checkpoint.
- `search <term> [--severity S] [--source DS] [--component C] [--from TS] [--to TS] [--mode and|or] [--limit N] [--offset N]` — Run E3 query against PostgreSQL.
- `search --tsv <log> <index> <term>` — Run offline E3 query against local TSV and index files.
- `recover <log> <index>` — Run E5 trailing-line recovery and rebuild local index.
- `serve <port>` / `serve <log> <index> <port>` — Start E4 HTTP server on `127.0.0.1:<port>` (Note: HTTP admin TSV operations use `data/` relative to `cwd`).
- `hash-password` — Read an administrator password from stdin and output `ADMIN_PASSWORD_HASH=...`.

---

## 5. Frontend Installation & Startup

### Install Dependencies & Start Dev Server (Recommended)
```powershell
cd frontend
npm.cmd ci
npm.cmd run dev
```
- Runs Vite on `http://localhost:3000` (if port `3000` is busy, use `npm.cmd run dev -- --port 5173` since ports `3000`, `4173`, and `5173` are in E4's default trusted origins).
- Proxies `/api/*` same-origin to `http://127.0.0.1:18080` so `HttpOnly` cookies (`SameSite=Lax`) and `X-CSRF-Token` work seamlessly.

### Production Build & Preview
```powershell
cd frontend
npm.cmd run build
npm.cmd run preview
```
- `npm.cmd run build` outputs the bundle to `frontend/dist/`.
- `npm.cmd run preview` serves `frontend/dist/` on `http://localhost:4173` with the same `/api` proxy enabled.

> **Routes:** `#` / `#landing` (Public Log Search), `#search?...` (URL-synced Search Results with `10/20/50/100` pagination), `#admin-login` (Administrator Sign In), and `#admin` (Protected Engineering Dashboard).

---

## 6. HTTP API Endpoints (`backend/src/e4_http.cpp`)

### Public Endpoints (Unauthenticated, `60 req / 60s` per IP, Redacted)
- `GET /api/public/health` — Returns `{ "status": "available"|"unavailable", "search_ready": true|false }` (`200` or `503`). Does not expose database diagnostics.
- `GET /api/public/sources` — Returns `{ "sources": [...] }` (`200` or `503`).
- `GET /api/public/search` (alias `GET /search`) — Query parameters: `q`, `mode` (`and` | `or`), `severity`, `source`, `component`, `from`, `to`, `limit` (`1..100`, default `20`), `offset` (`0..1000000`). Rejects duplicate or unknown parameters with `400`. Redacts credentials/secrets/PII (`event_id` preserved) and suppresses secret-existence count/pagination oracles across pages.

### Authentication Endpoints (`HttpOnly` Cookie + CSRF)
- `POST /api/auth/login` — Rate limited (`10 req / 60s` per IP). Requires `Content-Type: application/json` body `{"username":"...","password":"..."}` and a trusted `Origin`. Sets `logsearch_admin_session` cookie (`HttpOnly; Path=/; SameSite=Lax`) and returns `{ "authenticated": true, "username": "...", "csrf_token": "...", "expires_in": ... }`. Returns `503` if admin auth is not configured in env.
- `GET /api/auth/session` — Validates the session cookie/Bearer token and returns `{ "authenticated": ..., "configured": ..., "username": "...", "csrf_token": "...", "expires_in": ... }`.
- `POST /api/auth/logout` — Requires `Content-Type: application/json`, trusted `Origin`/`Referer`, and `X-CSRF-Token` header when cookie-authenticated. Revokes the session and clears the cookie.

### Administrator Endpoints (Authenticated, `120 req / 60s` per IP)
All `/api/admin/*` routes return `401 Unauthorized` without a valid session; `POST` routes require `Content-Type: application/json`, trusted `Origin`/`Referer`, and `X-CSRF-Token`.
- `GET /api/admin/health` (alias `/health`) — Returns detailed `e3_ready`, `db_connected`, `index_populated`, `check_ms`, `authenticated_user`, and error details.
- `GET /api/admin/sources` (alias `/sources`) — Returns source dataset list.
- `GET /api/admin/search` — Unredacted E3 search (`limit` up to `1000`) plus `tokens`, `candidate_count`, `connect_ms`, `candidate_ms`, `fetch_ms`, `latency_ms`, `id`, `severity_raw`, and `event_template`.
- `GET /api/admin/engine/status` — Returns E3 health, local TSV/index/`CHECKPOINT_V2` telemetry, and explicit HTTP capability flags.
- `POST /api/admin/e1/produce` — Body `{"count": 1..10000, "producer_id": 1..1000}`. Runs E1 local TSV ingestion under `local_engine_mutex`.
- `POST /api/admin/e2/index` — Body `{"mode": "update"|"build"}`. Updates or rebuilds local `index.tsv`.
- `POST /api/admin/e5/recover` — Body `{}`. Runs E5 local TSV tail recovery and index rebuild.

---

## 7. Testing

### Offline Backend Unit & Security Tests (No `.env` or Network Required)
```powershell
$env:PATH = "C:\msys64\ucrt64\bin;" + $env:PATH
ctest --test-dir backend/build --output-on-failure
```
Covers E1 concurrency, E2 `CHECKPOINT_V2`/integrity/lock contention, E3 offline TSV search & query validation, E4 HTTP parsing/JSON/CORS/queue saturation/overload/shutdown concurrency, and E4 security (PBKDF2, login/logout/session/CSRF, rate limiting, redaction, and multi-page public search oracle suppression).

### Live Supabase Integration & Evaluation Suite
Requires a configured root `.env` (`DB_*`) and outbound network access:
```powershell
$env:PATH = "C:\msys64\ucrt64\bin;" + $env:PATH
.\backend\build\unit_tests.exe --live-db
```
Runs all offline tests plus live PostgreSQL/Supabase verification (`18` datasets, `WARN`/`WARNING`/`UNKNOWN` normalization, `NULL` timestamp handling, `16`-client burst against the `8`-connection pool, and `Q1–Q4` SQL ground-truth precision/recall & 5-run latency benchmarks).

### Frontend Production Build Check
`frontend/package.json` defines `dev`, `build`, and `preview` (no standalone JS test runner is configured):
```powershell
cd frontend
npm.cmd run build
```

### E1 Windows Concurrency Demo
Interactive Win32 multiprocess stress demo:
```powershell
.\backend\demo_e1_concurrency.ps1
```

---

## 8. Known Limitations & Security Notes

- **In-memory admin sessions & rate limiters:** Session tokens and per-IP rate-limit buckets are stored in memory inside the E4 process; restarting the server clears active sessions and rate-limit counters. Designed for single-instance deployment.
- **Public search scan cap (`5,000` raw E3 rows):** To prevent cross-page `OR`/`AND` secret-existence count and pagination oracles without altering database schemas, `execute_public_search` scans up to `5,000` rows from E3 per request before computing sanitized `total_matches`. Exact totals for public queries exceeding `5,000` raw database matches would require ingestion-time redaction.
- **HTTP server capacity & binding:** `HttpServer` binds strictly to `127.0.0.1:<port>` with `8` worker threads, `64` pending sockets, and an `8`-connection PostgreSQL pool. Place E4 behind a TLS reverse proxy and set `ADMIN_COOKIE_SECURE=true` before exposing remotely.
- **Unsupported HTTP controls & external CLI coordination:** HTTP endpoints do not perform PostgreSQL ingestion (`http_postgres_ingestion: false`), live worker-pool pause/resume (`worker_pool_live_pause_resume: false`), or persistent audit logging (`persistent_audit_log: false`). External CLI tools modifying `data/` concurrently with E4 are protected by OS file locks (`LockFileEx`/`flock`), not E4's internal in-process `local_engine_mutex`.
- **Vite proxy `.env` caveat:** `frontend/vite.config.js` reads `process.env.VITE_E4_PROXY_TARGET` from the shell environment rather than `.env` via `loadEnv()`. Set `VITE_E4_PROXY_TARGET` in the shell if overriding the default `127.0.0.1:18080` proxy target.
- **Legacy unused files in `frontend/`:** `frontend/server.py`, `frontend/standalone.html`, `frontend/src/components/Navbar.jsx`, `frontend/src/components/E1IngestionPipeline.jsx`, and `frontend/src/components/E2IndexInspector.jsx` are legacy artifacts not imported by the active app (`server.py` does not proxy `/api`).
