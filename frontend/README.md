# Multiprocess Log Search System — React Frontend

This is the **React 18 + Vite 6 + Tailwind CSS** web interface for the **Multiprocess Log Search System**, integrated with the C++ E4 HTTP service (`/api/public/*`, `/api/auth/*`, and `/api/admin/*`).

For full backend build instructions, MSYS2 setup, `.env` configuration, HTTP API contracts, and C++ tests, see the root [README.md](../README.md).

---

## 1. Quick Start (Run Inside `frontend/`)

Ensure the E4 backend server is running from the repository root (default target: `http://127.0.0.1:18080`).

### Install & Start Dev Server (Same-Origin `/api` Proxy)
```powershell
cd frontend
npm.cmd ci
npm.cmd run dev
```
*(Use `npm.cmd` in Windows PowerShell if execution policy restricts `npm.ps1`.)*

- Opens on **`http://localhost:3000`**.
- Requests to `/api/*` are proxied same-origin by `vite.config.js` to `http://127.0.0.1:18080`, preserving `Origin`, `HttpOnly` session cookies (`logsearch_admin_session`), and `X-CSRF-Token` headers.
- If port `3000` is unavailable, run `npm.cmd run dev -- --port 5173` (ports `3000`, `4173`, and `5173` on `localhost` and `127.0.0.1` are included in E4's default trusted origins).

### Production Build & Preview (`frontend/`)
```powershell
cd frontend
npm.cmd run build
npm.cmd run preview
```
- `npm.cmd run build` compiles the production bundle into `frontend/dist/`.
- `npm.cmd run preview` serves `frontend/dist/` on **`http://localhost:4173`** with the same `/api` proxy enabled.

*(Note: `frontend/server.py` is a legacy static server without `/api` proxying; use `npm.cmd run dev` or `npm.cmd run preview`.)*

---

## 2. Environment Configuration (`frontend/.env.example`)

- When no `frontend/.env` file exists, [e4Api.js](./src/services/e4Api.js) sends relative `/api/*` requests through Vite's proxy.
- Override the proxy target from PowerShell before launching Vite if needed:
  ```powershell
  $env:VITE_E4_PROXY_TARGET = "http://127.0.0.1:18080"
  npm.cmd run dev
  ```
- Optional `VITE_E4_API_URL` (`VITE_E3_API_URL` fallback) overrides the base URL for cross-origin setups. Keep it unset for local same-origin cookie & CSRF auth.

---

## 3. Routes, State Persistence & Security Behavior

- **`#` / `#landing` ([PublicLandingPage.jsx](./src/pages/PublicLandingPage.jsx)):** Unauthenticated search-first landing page loading source datasets from `/api/public/sources` and navigating to `#search?...` on submission. Does not expose internal database/index diagnostics or engineering controls.
- **`#search?...` ([SearchResultsPage.jsx](./src/pages/SearchResultsPage.jsx)):** Dedicated public results view syncing query, `AND`/`OR` match mode, severity, source, component, Unix epoch range filters, page size (`10`, `20`, `50`, `100`), and `offset` in the URL hash, with expandable sanitized log details and an empty-result message when zero indexed records match.
- **`#admin-login` ([LoginPage.jsx](./src/pages/LoginPage.jsx)):** Single-administrator sign-in (`POST /api/auth/login`). Public registration is disabled (`#register` routes to admin login).
- **`#admin` ([AdminDashboard.jsx](./src/pages/AdminDashboard.jsx)):** Protected engineering dashboard verified via `/api/auth/session` and guarded by `HttpOnly` cookies + in-memory `X-CSRF-Token`:
  - **Tab & Search URL-Hash Persistence:** Active tab (`#admin`, `#admin?tab=operations`, `#admin?tab=simulator`, `#admin?tab=search&...`) and committed Admin E3 search filters/pagination persist in `window.location.hash`, restoring the exact view and results across `F5` browser refreshes and Back/Forward history navigation.
  - **Zero Web Storage:** Neither `localStorage` nor `sessionStorage` is used for tokens, credentials, or query state.
  - **Logout & Session Expiry Cleanup:** Clicking **Sign Out** (`POST /api/auth/logout`) replaces the hash to clear admin route/search fragments from the active URL; HTTP `401` session expiration redirects to `#admin-login`.
  - **Pipeline Controls (`#admin?tab=operations`):**
    - **E1 Configurable Log Producers** (`POST /api/admin/e1/produce`): configure `producer_count`, `records_per_producer`, `start_producer_id`, optional `severity`, `source`, and `message`, preview requested totals, and inspect backend-confirmed `records_written` + per-producer stats.
    - **E2 Inverted Index** (`POST /api/admin/e2/index`): run `update` or `build` (newly generated E1 records remain unsearchable until E2 indexing succeeds).
    - **E5 Recovery & Confirmed Reset** (`POST /api/admin/e5/recover`, `POST /api/admin/e5/reset`): repair torn/corrupt/duplicate lines and inspect recovered/indexed counts, or trigger an explicit two-step confirmed dataset reset (`{"confirm":"RESET"}`).

---

## 4. Active Frontend Structure

```text
frontend/
├── index.html                        # Document shell ("Multiprocess Log Search System")
├── package.json                      # Dependencies & scripts (dev, build, preview)
├── vite.config.js                    # Vite dev/preview ports & /api proxy
├── tailwind.config.js                # Warm minimalist editorial theme tokens
├── .env.example                      # Optional VITE_E4_PROXY_TARGET / VITE_E4_API_URL template
├── dist/                             # Compiled production build output
└── src/
    ├── App.jsx                       # Hash router, /api/auth/session guard & logout URL cleanup
    ├── components/
    │   ├── SearchControls.jsx        # Shared keyword + severity/source/component/timestamp filters
    │   └── AdminSimulator.jsx        # Admin-gated client-side E1/E2 architecture visualizer
    ├── pages/
    │   ├── PublicLandingPage.jsx     # Public log search home
    │   ├── SearchResultsPage.jsx     # URL-synced public results table & pagination
    │   ├── LoginPage.jsx             # Administrator sign-in form
    │   └── AdminDashboard.jsx        # Protected E1–E5 diagnostics, controls & URL-synced admin search
    ├── services/
    │   └── e4Api.js                  # /api/public/*, /api/auth/*, and /api/admin/* client
    └── utils/
        └── searchValidation.js       # 64-bit timestamp validation, public/admin hash & badge helpers
```
