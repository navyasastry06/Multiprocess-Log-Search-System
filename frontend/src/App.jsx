import React, { useCallback, useEffect, useState } from 'react';
import { Loader2 } from 'lucide-react';
import AdminDashboard from './pages/AdminDashboard';
import LoginPage from './pages/LoginPage';
import PublicLandingPage from './pages/PublicLandingPage';
import SearchResultsPage from './pages/SearchResultsPage';
import { fetchAuthSession } from './services/e4Api';
import {
  buildAdminHash,
  buildSearchHash,
  parseAdminHash,
  parseSearchHash
} from './utils/searchValidation';

function parseLocationRoute(hashStr) {
  const clean = String(hashStr || '').replace(/^#/, '');
  const qIdx = clean.indexOf('?');
  const path = (qIdx >= 0 ? clean.slice(0, qIdx) : clean).toLowerCase();

  if (path === 'search') {
    return { route: 'search', searchParams: parseSearchHash(hashStr), adminState: null };
  }
  if (path === 'admin' || path === 'dashboard' || path === 'simulator' || path === 'app') {
    return { route: 'admin', searchParams: null, adminState: parseAdminHash(hashStr) };
  }
  if (path === 'login' || path === 'admin-login' || path === 'register') {
    return { route: 'login', searchParams: null, adminState: null };
  }
  return { route: 'landing', searchParams: null, adminState: null };
}

export default function App() {
  const [locState, setLocState] = useState(() => parseLocationRoute(window.location.hash));
  const [authSession, setAuthSession] = useState({
    sessionChecked: false,
    authenticated: false,
    configured: true,
    username: '',
    csrfToken: ''
  });

  const refreshSession = useCallback(async () => {
    try {
      const sess = await fetchAuthSession();
      setAuthSession({
        sessionChecked: true,
        authenticated: sess.authenticated,
        configured: sess.configured,
        username: sess.username,
        csrfToken: sess.csrfToken
      });
    } catch {
      setAuthSession((prev) => ({
        ...prev,
        sessionChecked: true,
        authenticated: false,
        username: '',
        csrfToken: ''
      }));
    }
  }, []);

  useEffect(() => {
    refreshSession();
  }, [refreshSession]);

  useEffect(() => {
    const onHashChange = () => {
      setLocState(parseLocationRoute(window.location.hash));
      window.scrollTo(0, 0);
    };
    window.addEventListener('hashchange', onHashChange);
    return () => window.removeEventListener('hashchange', onHashChange);
  }, []);

  useEffect(() => {
    if (locState.route === 'login' && authSession.sessionChecked && authSession.authenticated) {
      window.location.hash = 'admin';
      setLocState(parseLocationRoute('#admin'));
    }
  }, [locState.route, authSession.sessionChecked, authSession.authenticated]);

  const handleNavigate = useCallback((target) => {
    let nextHash = '';
    if (target === 'admin') nextHash = 'admin';
    else if (target === 'login') nextHash = 'admin-login';
    else if (target === 'search') nextHash = 'search';
    else nextHash = '';

    window.location.hash = nextHash;
    setLocState(parseLocationRoute(nextHash ? `#${nextHash}` : ''));
    window.scrollTo(0, 0);
  }, []);

  const handleSyncSearchParams = useCallback((nextParams) => {
    const nextHash = buildSearchHash(nextParams);
    window.location.hash = nextHash;
    setLocState(parseLocationRoute(`#${nextHash}`));
    window.scrollTo(0, 0);
  }, []);

  const handleSyncAdminRoute = useCallback((tab, nextSearchParams = null) => {
    const nextHash = buildAdminHash(tab, nextSearchParams);
    window.location.hash = nextHash;
    setLocState(parseLocationRoute(`#${nextHash}`));
    window.scrollTo(0, 0);
  }, []);

  const handleLoginSuccess = useCallback((sess) => {
    setAuthSession({
      sessionChecked: true,
      authenticated: Boolean(sess.authenticated),
      configured: true,
      username: sess.username || '',
      csrfToken: sess.csrfToken || ''
    });
    const current = parseLocationRoute(window.location.hash);
    if (current.route === 'admin' && current.adminState) {
      setLocState(current);
    } else {
      window.location.hash = 'admin';
      setLocState(parseLocationRoute('#admin'));
    }
    window.scrollTo(0, 0);
  }, []);

  const handleLoggedOut = useCallback(() => {
    setAuthSession((prev) => ({
      ...prev,
      sessionChecked: true,
      authenticated: false,
      username: '',
      csrfToken: ''
    }));
    if (window.history && typeof window.history.replaceState === 'function') {
      window.history.replaceState(
        null,
        '',
        `${window.location.pathname}${window.location.search}`
      );
    } else {
      window.location.hash = '';
    }
    setLocState(parseLocationRoute(''));
    window.scrollTo(0, 0);
  }, []);

  const handleSessionExpired = useCallback(() => {
    setAuthSession((prev) => ({
      ...prev,
      sessionChecked: true,
      authenticated: false,
      username: '',
      csrfToken: ''
    }));
    if (window.history && typeof window.history.replaceState === 'function') {
      window.history.replaceState(
        null,
        '',
        `${window.location.pathname}${window.location.search}#admin-login`
      );
    } else {
      window.location.hash = 'admin-login';
    }
    setLocState(parseLocationRoute('#admin-login'));
  }, []);

  if (locState.route === 'admin') {
    if (!authSession.sessionChecked) {
      return (
        <div className="min-h-screen bg-[#FAF9F6] text-[#262624] flex items-center justify-center p-6 font-mono text-xs gap-2">
          <Loader2 className="w-4 h-4 animate-spin" />
          <span>Verifying administrator session…</span>
        </div>
      );
    }
    if (!authSession.authenticated) {
      return (
        <LoginPage
          authSession={authSession}
          onLoginSuccess={handleLoginSuccess}
          onNavigate={handleNavigate}
        />
      );
    }
    return (
      <AdminDashboard
        authSession={authSession}
        adminRouteState={locState.adminState}
        onSyncAdminRoute={handleSyncAdminRoute}
        onLoggedOut={handleLoggedOut}
        onSessionExpired={handleSessionExpired}
        onNavigate={handleNavigate}
      />
    );
  }

  if (locState.route === 'login') {
    if (authSession.sessionChecked && authSession.authenticated) {
      return (
        <AdminDashboard
          authSession={authSession}
          adminRouteState={locState.adminState || { tab: 'DIAGNOSTICS', searchParams: parseAdminHash('#admin').searchParams }}
          onSyncAdminRoute={handleSyncAdminRoute}
          onLoggedOut={handleLoggedOut}
          onSessionExpired={handleSessionExpired}
          onNavigate={handleNavigate}
        />
      );
    }
    return (
      <LoginPage
        authSession={authSession}
        onLoginSuccess={handleLoginSuccess}
        onNavigate={handleNavigate}
      />
    );
  }

  if (locState.route === 'search') {
    return (
      <SearchResultsPage
        urlParams={locState.searchParams}
        authSession={authSession}
        onSyncUrlParams={handleSyncSearchParams}
        onNavigate={handleNavigate}
      />
    );
  }

  return (
    <PublicLandingPage
      authSession={authSession}
      onSubmitSearch={handleSyncSearchParams}
      onNavigate={handleNavigate}
    />
  );
}
