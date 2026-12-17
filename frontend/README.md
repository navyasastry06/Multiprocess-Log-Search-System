# Multiprocess Log Search System — React Frontend

This is the **React 18 + Vite 6 + Tailwind CSS** web interface for the **Multiprocess Log Search System**, integrated with the C++ E4 HTTP service (`/api/public/*`, `/api/auth/*`, and `/api/admin/*`).

For full backend build, `.env` configuration, API contracts, and C++ testing instructions, see the root [README.md](../README.md).

---

## 1. Quick Start

Ensure the E4 backend server is running (default expected target: `http://127.0.0.1:18080`).

### Development Server (Same-Origin `/api` Proxy)
```powershell
cd frontend
npm.cmd ci
npm.cmd run dev
```
*(On Windows PowerShell, use `npm.cmd` if execution policy blocks `npm.ps1`.)*

- Opens on **`http://localhost:3000`**.
- Requests to `/api/*` are proxied same-origin by `vite.config.js` to `http://127.0.0.1:18080`, preserving `Origin`, `HttpOnly` session cookies (`logsearch_admin_session`), and `X-CSRF-Token` headers.
- If port `3000` is unavailable, start on port `5173` (`npm.cmd run dev -- --port 5173`) so the origin matches E4's default trusted origins (`3000`, `4173`, `5173`).

### Production Build & Preview
```powershell
cd frontend
npm.cmd run build
npm.cmd run preview
```
- `npm.cmd run build` compiles the production bundle into `frontend/dist/`.
- `npm.cmd run preview` serves `frontend/dist/` on **`http://localhost:4173`** with the `/api` proxy configured.

*(Note: `frontend/server.py` is a legacy static file server on port `8000` without `/api` proxying; use `npm.cmd run dev` or `npm.cmd run preview` for full API, cookie, and CSRF support.)*

---

## 2. Environment Configuration (`frontend/.env.example`)

- By default (when no `frontend/.env` file is present), [e4Api.js](./src/services/e4Api.js) sends relative `/api/*` requests through Vite's proxy.
- Override proxy target in the shell if needed:
  ```powershell
  $env:VITE_E4_PROXY_TARGET = "http://127.0.0.1:18080"
  npm.cmd run dev
  ```
- Optional `VITE_E4_API_URL` (`VITE_E3_API_URL` legacy fallback) overrides the base URL for cross-origin deployments.

---

## 3. Application Routes & Features

- **`#` / `#landing` ([PublicLandingPage.jsx](./src/pages/PublicLandingPage.jsx)):** Unauthenticated search-first landing page connecting to `/api/public/sources` and navigating to `#search?...` on submission. Does not expose database diagnostics, internal timings, or engineering controls.
- **`#search?...` ([SearchResultsPage.jsx](./src/pages/SearchResultsPage.jsx)):** Dedicated results page preserving query, `AND`/`OR` match mode, severity, source, component, epoch timestamp filters, page size (`10`, `20`, `50`, `100`), and offset in the URL hash. Renders a structured table with expandable sanitized log details.
- **`#admin-login` ([LoginPage.jsx](./src/pages/LoginPage.jsx)):** Single-administrator login via `POST /api/auth/login` (`HttpOnly` cookie + in-memory CSRF token). Public registration is disabled (`#register` routes to admin login).
- **`#admin` ([AdminDashboard.jsx](./src/pages/AdminDashboard.jsx)):** Session-protected engineering dashboard integrating `/api/auth/session`, `/api/auth/logout`, `/api/admin/health`, `/api/admin/engine/status`, `/api/admin/e1/produce`, `/api/admin/e2/index`, `/api/admin/e5/recover`, `/api/admin/sources`, `/api/admin/search`, and the client-side [AdminSimulator.jsx](./src/components/AdminSimulator.jsx) tab.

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
    ├── App.jsx                       # Hash router & in-memory /api/auth/session guard
    ├── components/
    │   ├── SearchControls.jsx        # Shared keyword + severity/source/component/timestamp filters
    │   └── AdminSimulator.jsx        # Admin-gated client-side E1/E2 architecture visualizer
    ├── pages/
    │   ├── PublicLandingPage.jsx     # Public log search home
    │   ├── SearchResultsPage.jsx     # URL-synced public results table & pagination
    │   ├── LoginPage.jsx             # Administrator sign-in form
    │   └── AdminDashboard.jsx        # Protected E1–E5 diagnostics, controls & admin search
    ├── services/
    │   └── e4Api.js                  # /api/public/*, /api/auth/*, and /api/admin/* client
    └── utils/
        └── searchValidation.js       # 64-bit timestamp validation, URL hash & badge helpers
```
