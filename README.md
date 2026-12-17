# Multiprocess Log Search System

A C++17 multiprocess log ingestion, persistent inverted-index, query, recovery, and HTTP service platform paired with a React 18 + Vite 6 + Tailwind CSS web application.

This guide gives verified, copy-paste-ready **Windows PowerShell** instructions for setting up, building, running, testing, and using the complete system.

---

## 1. Architecture Overview (E1–E5)

| Layer | Source | Role |
|---|---|---|
| **E1 — Concurrent Ingestion** | `backend/src/e1_ingestion.cpp` | Writes 5-column TSV records (`id`, `timestamp`, `severity`, `source`, `message`) via `append_record()`, `generate_records()`, and multi-producer `generate_records_batch()` with OS-level locking (`LockFileEx` + `FlushFileBuffers` on Windows; `flock` + `fsync` on Unix) and IPC signaling (`Local\LogSearch_NewRecords_Event`). |
| **E2 — Persistent Inverted Index** | `backend/src/e2_index.cpp` | Builds (`build_index`) and incrementally updates (`update_index`) local `index.tsv` and `CHECKPOINT_V2` (`index.tsv.checkpoint`) using shared log locks, 64-bit FNV-1a checksums, log-prefix fingerprinting, and atomic file replacement (`MoveFileExA` / `rename`). |
| **E3 — Query Engine** | `backend/src/e3_query.cpp` | Supports both **producer-scoped TSV/index search** (`search_logs_tsv`, `check_health_tsv`, `list_sources_tsv`) and **PostgreSQL/Supabase search** (`search_logs`, `check_health`, `list_sources`) with `AND`/`OR` matching, severity normalization (`WARNING` -> `WARN`, empty -> `UNKNOWN`), source/component filters, epoch range filters, and pagination. |
| **E4 — HTTP Query & Security Service** | `backend/src/e4_http.cpp`, `backend/src/e4_security.cpp` | Cross-platform HTTP/1.1 server (`Winsock2` on Windows) binding to `127.0.0.1:<port>` (`8` worker threads, `64` pending queue, `5000 ms` I/O timeout), PBKDF2-HMAC-SHA256 single-admin auth, `HttpOnly` cookies, CSRF checks, trusted-origin CORS, per-IP rate limiting, and public search secret redaction. |
| **E5 — Crash Recovery & Lifecycle** | `backend/src/e5_recovery.cpp` | `recover_dataset()` / `recover()` truncates incomplete trailing lines, removes corrupt or duplicate-ID TSV lines atomically, rebuilds the E2 index/checkpoint cleanly, and reports recovered vs. indexed counts; `reset_dataset()` deletes only the configured dataset files when explicitly invoked. |
| **Frontend** | `frontend/src/` | React 18 + Vite 6 + Tailwind CSS interface separating unauthenticated **Public Log Search** from the **Administrator Dashboard**, communicating over Vite's same-origin `/api` proxy. |

### Producer TSV HTTP Mode vs. PostgreSQL / Supabase Mode
- **HTTP Server Mode (`logsearch.exe serve 18080` or `serve <log> <index> <port>`):** Automatically enables **producer TSV mode** (`"backend":"local_tsv"`). `/api/public/*` and `/api/admin/*` query **only** the local E1/E2 TSV log and index files (`data\logs.tsv` and `data\index.tsv` by default, or caller-supplied paths). Preloaded Supabase records do not appear in producer TSV search, and records written by E1 remain invisible to search until E2 indexing completes.
- **PostgreSQL / Supabase CLI & Live-Test Mode (`logsearch.exe search <term>` and `unit_tests.exe --live-db`):** Connects directly to PostgreSQL/Supabase (`public.logs`, `public.source`, `public.index_term`, `public.record_term`) via `PgConnectionPool` (requires `DB_*` variables in `.env`).

---

## 2. Prerequisites & Verified Tooling (Windows)

Verified toolchain versions in this environment:
- **MSYS2 UCRT64 (`C:\msys64\ucrt64\bin`)**:
  - `mingw-w64-ucrt-x86_64-gcc` (GCC/G++ `16.2.0`, C++17 required)
  - `mingw-w64-ucrt-x86_64-cmake` (CMake `4.5.1`, minimum `3.16`)
  - `mingw-w64-ucrt-x86_64-ninja` (Ninja `1.13.2`)
  - `mingw-w64-ucrt-x86_64-postgresql` (PostgreSQL `19.0` `libpq-fe.h` & `libpq`)
  - `mingw-w64-ucrt-x86_64-openssl` (OpenSSL `4.1.1` `OpenSSL::Crypto`)
- **Node.js & npm** (verified `v24.14.0` / npm `11.9.0`)
- **Git**

Install MSYS2 packages from an **MSYS2 UCRT64** terminal:
```bash
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-postgresql mingw-w64-ucrt-x86_64-openssl
```

*(Windows system socket library `ws2_32` is linked automatically by [backend/CMakeLists.txt](./backend/CMakeLists.txt).)*

---

## 3. Setup, Configuration & Build (Windows PowerShell)

### Step 1: Clone the Repository (Any Parent Folder)
```powershell
git clone https://github.com/navyasastry06/Multiprocess-Log-Search-System.git
cd Multiprocess-Log-Search-System
```

### Step 2: Build the C++ Backend
Choose either option below (both produce `logsearch.exe` and `unit_tests.exe` inside the build folder). Keep `C:\msys64\ucrt64\bin` on `PATH` so `libpq` and OpenSSL DLLs resolve cleanly.

**Option A — Run from the repository root (Recommended):**
```powershell
$env:PATH = "C:\msys64\ucrt64\bin;" + $env:PATH
cmake -G Ninja -S backend -B backend/build
cmake --build backend/build
```
Outputs: `backend\build\logsearch.exe` and `backend\build\unit_tests.exe`.

**Option B — Run from the `backend/` directory:**
```powershell
cd backend
$env:PATH = "C:\msys64\ucrt64\bin;" + $env:PATH
cmake -G Ninja -B build
cmake --build build
cd ..
```
Outputs: `build\logsearch.exe` and `build\unit_tests.exe` (relative to `backend\`).

### Step 3: Create `.env` & Generate Administrator Password Hash (Repository Root)
Backend configuration loads process environment variables first, then checks `./.env`, `../.env`, and `../../.env` relative to the executable's working directory. Placing `.env` at the **repository root** works regardless of whether you launch from root, `backend/`, or `backend/build/`.

```powershell
Copy-Item .env.example .env
$env:PATH = "C:\msys64\ucrt64\bin;" + $env:PATH
.\backend\build\logsearch.exe hash-password
```
> **Note on `hash-password`:** It reads one line from standard input **without printing a prompt**. Type your chosen administrator password and press `Enter`, then paste the output line `ADMIN_PASSWORD_HASH=pbkdf2_sha256$...` into `.env`. Never commit `.env` (it is gitignored).

**Which `.env` variables do you need?**
| Variables | Required For | Notes |
|---|---|---|
| `ADMIN_USERNAME`, `ADMIN_PASSWORD_HASH` | Admin login (`/api/auth/login`, `/api/admin/*`) | Always required to use the Admin Dashboard. Public search works without logging in. |
| `ADMIN_SESSION_TTL_SECONDS`, `ADMIN_COOKIE_SECURE`, `ADMIN_ALLOW_JSON_TOKEN`, `CORS_ALLOWED_ORIGINS` | Optional HTTP security settings | Defaults: `3600` sec TTL, `false` cookie `Secure` flag (set `true` behind HTTPS), `false` JSON Bearer token exposure, and trusted Vite dev/preview origins (`localhost` & `127.0.0.1` on ports `3000`, `4173`, `5173`). |
| `DB_HOST`, `DB_PORT`, `DB_NAME`, `DB_USER`, `DB_PASSWORD`, `DB_SSLMODE`, `DB_CONNECT_TIMEOUT` | **Only** PostgreSQL CLI (`logsearch.exe search <term>`) and `unit_tests.exe --live-db` | **Not required** when running the local producer TSV HTTP server (`logsearch.exe serve 18080`). |

### Step 4: Start the E4 Backend Server on Port `18080` (Repository Root)
Keep this PowerShell terminal open:
```powershell
$env:PATH = "C:\msys64\ucrt64\bin;" + $env:PATH
.\backend\build\logsearch.exe serve 18080
```
*(To serve isolated custom dataset files instead of `data\logs.tsv` and `data\index.tsv`: `.\backend\build\logsearch.exe serve path\to\logs.tsv path\to\index.tsv 18080`.)*

### Step 5: Install & Start the Frontend (Second PowerShell Terminal, Inside `frontend/`)
```powershell
cd frontend
npm.cmd ci
npm.cmd run dev
```
*(Using `npm.cmd` avoids PowerShell execution-policy blocks on `npm.ps1`. Leave `VITE_E4_API_URL` unset so Vite's same-origin `/api` proxy handles `HttpOnly` cookies and `X-CSRF-Token` headers cleanly.)*

---

## 4. Application URLs

| Service / View | URL |
|---|---|
| **Frontend Dev Server** | `http://localhost:3000` |
| **Frontend Production Preview** | `http://localhost:4173` (via `npm.cmd run preview`) |
| **Backend HTTP API (`127.0.0.1`)** | `http://127.0.0.1:18080` |
| **Public Search Landing** | `http://localhost:3000/#` (or `#landing`) |
| **Public Search Results** | `http://localhost:3000/#search?...` |
| **Administrator Sign In** | `http://localhost:3000/#admin-login` |
| **Administrator Dashboard** | `http://localhost:3000/#admin` (`#admin?tab=operations`, `#admin?tab=search&...`, `#admin?tab=simulator`) |

Open **`http://localhost:3000`** in your browser rather than hitting `127.0.0.1:18080` directly so Vite's proxy and E4's same-origin cookie/CORS checks align.

---

## 5. Complete Workflow: Produce -> Index -> Search -> Recover -> Reset

### Option A: Using the Web Interface (`http://localhost:3000`)
1. Click **Admin Sign In** (`#admin-login`) and authenticate with `ADMIN_USERNAME` and your password.
   - Sessions use an `HttpOnly; SameSite=Lax` cookie (`logsearch_admin_session`) and an in-memory CSRF token (never stored in `localStorage` or `sessionStorage`).
2. Open **E1 / E2 / E5 Controls** (`#admin?tab=operations`):
   - **Produce (`E1`):** Set **Producers** (e.g., `3`), **Records / Producer** (e.g., `10`), **Start Producer ID**, and optional **Severity**, **Source**, and **Custom Message**. The UI previews `Requested Total Logs` (`3 × 10 = 30`) and after execution displays backend-confirmed `records_written / requested_records` plus per-producer stats.
   - **Note before indexing:** Newly generated E1 records stay invisible to both public and admin searches (`0` matches, public health returns `503` if no index exists yet) until E2 runs.
3. **Index (`E2`):** Choose `update` (incremental) or `build` (full rebuild) and click **Execute E2**. Confirm `indexed_records` and `Checkpoint VALID`.
4. **Search (`E3`):**
   - **Admin E3 Search** (`#admin?tab=search`): Search unredacted producer records with full E3 timing telemetry (`connect_ms`, `candidate_ms`, `fetch_ms`, `latency_ms`). Active filters, page size (`10`, `20`, `50`, `100`), and `offset` stay synced in `#admin?tab=search&...` across `F5` browser refreshes and Back/Forward history navigation.
   - **Public Search** (`http://localhost:3000/#`): Search as an unauthenticated visitor with automatic secret/PII redaction, `10/20/50/100` pagination, and URL-synced `#search?...` state. Unproduced phrases return `0 matching log records found`.
5. **Recover (`E5`):** Click **Run E5 Recovery** to clean incomplete trailing lines, corrupt rows, and duplicate IDs, rebuild the index, and confirm matching `surviving_records` and `indexed_records`.
6. **Sign Out & Session Expiry:** Clicking **Sign Out** calls `POST /api/auth/logout`, clears the cookie, and cleans `#admin?...` from the active URL bar. An expired session (`401`) clears the search fragment and returns to `#admin-login`.

### Option B: Equivalent Backend CLI Commands (Repository Root)
```powershell
$env:PATH = "C:\msys64\ucrt64\bin;" + $env:PATH

# 1. Produce 10 sample logs for producer ID 1
.\backend\build\logsearch.exe produce data\logs.tsv 10 1

# 2. Index them into data\index.tsv + data\index.tsv.checkpoint
.\backend\build\logsearch.exe index data\logs.tsv data\index.tsv

# 3. Search local TSV + index directly
.\backend\build\logsearch.exe search --tsv data\logs.tsv data\index.tsv error

# 4. Run E5 crash recovery & index rebuild
.\backend\build\logsearch.exe recover data\logs.tsv data\index.tsv
```

---

## 6. Runtime Data Files & Reset Precautions

Running from the repository root creates/manages the following gitignored runtime files under `data\`:
- `data\logs.tsv` — E1 raw 5-column TSV producer records (`id\ttimestamp\tseverity\tsource\tmessage`).
- `data\index.tsv` — E2 inverted index (`term\trecord_id1,record_id2,...`).
- `data\index.tsv.checkpoint` — `CHECKPOINT_V2` file (`log_offset`, `indexed_records`, `last_record_id`, `index_size`, 64-bit `index_checksum`, `log_fingerprint`).
- `data\index.tsv.lock` — Exclusive index lockfile coordinated across processes.
- Transient atomic staging files (`*.tmp`, `*.recover.tmp`) during E2/E5 writes.

> **WARNING — Destructive Reset (`POST /api/admin/e5/reset` / UI "Reset Local Dataset…"):**
> Resetting permanently deletes `logs.tsv`, `index.tsv`, `index.tsv.checkpoint`, `index.tsv.lock`, and `.recover.tmp`/`.tmp` artifacts for the server's configured dataset. Both the UI (two-step inline **Reset Local Dataset… -> Confirm Reset**) and backend (`{"confirm":"RESET"}` + admin cookie + trusted origin + `X-CSRF-Token`) require explicit confirmation. Back up any logs you want to keep before resetting.

---

## 7. HTTP API Endpoints (`backend/src/e4_http.cpp`)

### Public Endpoints (Unauthenticated, `60 req / 60s` per IP, Redacted)
- `GET /api/public/health` — Returns `{"status":"available"|"unavailable","search_ready":true|false}` (`200` or `503`). Exposes no database or internal metrics.
- `GET /api/public/sources` — Returns `{"sources":[...]}` from indexed producer datasets (`[]` before first index).
- `GET /api/public/search` (alias `GET /search`) — Query params: `q`, `mode` (`and` | `or`), `severity`, `source`, `component`, `from`, `to`, `limit` (`1..100`, default `20`), `offset` (`0..1000000`). Rejects duplicate or unknown parameters (`400`), redacts credentials/PII (`event_id` preserved), and suppresses secret-existence count/pagination oracles.

### Authentication Endpoints (`HttpOnly` Cookie + CSRF)
- `POST /api/auth/login` — Rate limited (`10 req / 60s` per IP). Requires `Content-Type: application/json`, trusted `Origin`, and `{"username":"...","password":"..."}`. Sets `logsearch_admin_session` (`HttpOnly; Path=/; SameSite=Lax`) and returns `csrf_token`.
- `GET /api/auth/session` — Returns `{ "authenticated", "configured", "username", "csrf_token", "expires_in" }`.
- `POST /api/auth/logout` — Requires `Content-Type: application/json`, trusted `Origin`/`Referer`, and `X-CSRF-Token`; revokes session and clears cookie.

### Administrator Endpoints (Authenticated, `120 req / 60s` per IP)
All `/api/admin/*` endpoints return `401 Unauthorized` without a valid session; `POST` routes enforce `Content-Type: application/json`, trusted `Origin`/`Referer`, and `X-CSRF-Token`:
- `GET /api/admin/health` (alias `/health`) — Reports `e3_ready`, `backend` (`local_tsv` or `postgresql`), `db_connected`, `index_populated`, `check_ms`, and `authenticated_user`.
- `GET /api/admin/sources` (alias `/sources`) — Returns indexed source list (`503` on corrupt index).
- `GET /api/admin/search` — Unredacted E3 search (`limit` up to `1000`) with token breakdown and stage timings.
- `GET /api/admin/engine/status` — Reports E3 readiness, local TSV/index/`CHECKPOINT_V2` state, and HTTP capability flags.
- `POST /api/admin/e1/produce` — Accepts `producer_count` (`1..1000`), `records_per_producer` (`1..100000`, alias `count`), `start_producer_id` (`1..1000000`, alias `producer_id`), and optional `severity`, `source`, `message`. Returns `requested_records`, `records_written`, `notified`, and `producers[]`.
- `POST /api/admin/e2/index` — Body `{"mode":"update"|"build"}`. Returns `checkpoint_valid`, `indexed_records`, `log_offset`, and `index_size`.
- `POST /api/admin/e5/recover` — Body `{}`. Cleans incomplete/corrupt/duplicate records, rebuilds index, and returns `log_existed`, `truncated_incomplete_tail`, `surviving_records`, `corrupt_lines_removed`, `duplicate_records_removed`, `indexed_records`, `checkpoint_valid`, and `report`.
- `POST /api/admin/e5/reset` — Body `{"confirm":"RESET"}`. Permanently removes only the configured dataset's TSV, index, checkpoint, lock, and temp artifacts.

---

## 8. Testing & Production Build (Windows PowerShell)

### Offline Backend Unit & Security Suite (Repository Root — No `.env` or Network Required)
```powershell
$env:PATH = "C:\msys64\ucrt64\bin;" + $env:PATH
ctest --test-dir backend/build --output-on-failure
```
*(Or from `backend\build\`: `ctest --output-on-failure`. Add `-V` for verbose per-suite logs.)*

### Live Supabase Verification Suite (Repository Root — Requires `DB_*` in `.env`)
```powershell
$env:PATH = "C:\msys64\ucrt64\bin;" + $env:PATH
.\backend\build\unit_tests.exe --live-db
```

### Frontend Production Build & Preview (`frontend/`)
*(Note: `frontend/package.json` defines `dev`, `build`, and `preview`; there is no standalone frontend unit-test script.)*
```powershell
cd frontend
npm.cmd run build
npm.cmd run preview
cd ..
```

### Windows Multi-Process E1 Concurrency Demo (`backend/demo_e1_concurrency.ps1`)
Writes isolated demo output to `backend\data\demo_concurrent_logs.tsv`:
```powershell
$env:PATH = "C:\msys64\ucrt64\bin;" + $env:PATH
.\backend\demo_e1_concurrency.ps1
```

---

## 9. Security Model, Known Limitations & Troubleshooting

### Security Model & Limitations
- **Cookie + CSRF Auth (No Browser Storage):** Authentication relies strictly on `HttpOnly; SameSite=Lax` cookies plus in-memory `X-CSRF-Token`. Zero session tokens or credentials are stored in `localStorage`, `sessionStorage`, or URL hashes.
- **In-Memory Server State:** Sessions and rate-limit buckets live in E4 process memory; restarting `logsearch.exe` invalidates active sessions and resets rate-limit counters.
- **Remote/HTTPS Deployment:** `HttpServer` binds strictly to `127.0.0.1:<port>`. Put E4 behind a TLS reverse proxy and set `ADMIN_COOKIE_SECURE=true` before exposing over a network.
- **Public Scan Cap (`5,000` raw E3 rows):** To suppress cross-page secret-existence count/pagination oracles, `execute_public_search` scans up to `5,000` raw matches per query before computing redacted `total_matches`.

### Windows PowerShell Troubleshooting
- **`npm.ps1 cannot be loaded because running scripts is disabled`:** Always use `npm.cmd` (e.g., `npm.cmd ci`, `npm.cmd run dev`, `npm.cmd run build`).
- **`libpq.dll` or OpenSSL DLL not found / exit code `-1073741515`:** Run `$env:PATH = "C:\msys64\ucrt64\bin;" + $env:PATH` in the current PowerShell session before running `cmake`, `ctest`, or `logsearch.exe`.
- **`logsearch.exe hash-password` appears to hang:** Normal behavior — it reads stdin silently without printing a prompt. Type your password and press `Enter`.
- **Admin login returns HTTP `503` ("authentication is not configured"):** Ensure root `.env` defines both `ADMIN_USERNAME` and a valid `ADMIN_PASSWORD_HASH=pbkdf2_sha256$...`, and run `logsearch.exe serve 18080` from the repository root (or within 2 parent directories of `.env`).
- **Admin POST returns HTTP `403` CORS/Origin error:** Open the frontend on `http://localhost:3000`, `http://localhost:4173`, or `http://localhost:5173`, or add your origin to `CORS_ALLOWED_ORIGINS` in `.env`.
- **Vite proxy override (`VITE_E4_PROXY_TARGET`):** `frontend/vite.config.js` reads `VITE_E4_PROXY_TARGET` from the shell environment (not `frontend/.env`). Set `$env:VITE_E4_PROXY_TARGET = "http://127.0.0.1:18081"` in PowerShell before `npm.cmd run dev` if changing the backend port.
- **Public search returns `0` matches after producing logs:** Run **E2 Index** (`Execute E2` in Admin Dashboard or `logsearch.exe index data\logs.tsv data\index.tsv`) first; unindexed E1 logs are intentionally excluded from search.
