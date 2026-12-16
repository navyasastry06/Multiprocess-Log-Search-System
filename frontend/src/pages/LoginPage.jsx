import React, { useState } from 'react';
import { AlertCircle, ArrowLeft, ArrowRight, Loader2, Lock, Shield, User } from 'lucide-react';
import { loginAdmin } from '../services/e4Api';

export default function LoginPage({
  authSession,
  onLoginSuccess,
  onNavigate
}) {
  const [username, setUsername] = useState('');
  const [password, setPassword] = useState('');
  const [isSubmitting, setIsSubmitting] = useState(false);
  const [errorMsg, setErrorMsg] = useState('');

  const handleLogin = async (e) => {
    e.preventDefault();
    const trimmedUser = username.trim();
    if (!trimmedUser || !password) {
      setErrorMsg('Enter both administrator username and password.');
      return;
    }

    setIsSubmitting(true);
    setErrorMsg('');
    try {
      const session = await loginAdmin(trimmedUser, password);
      setPassword('');
      onLoginSuccess(session);
    } catch (err) {
      const base = err instanceof Error ? err.message : 'Administrator sign-in failed.';
      const retryHint = err && err.retryAfter ? ` Try again in ${err.retryAfter}s.` : '';
      setErrorMsg(`${base}${retryHint}`);
    } finally {
      setIsSubmitting(false);
    }
  };

  return (
    <div className="min-h-screen bg-[#FAF9F6] text-[#262624] font-sans antialiased flex flex-col justify-center items-center p-6 selection:bg-[#262624] selection:text-[#FAF9F6]">
      <div className="w-full max-w-md flex flex-col gap-6">
        <button
          type="button"
          onClick={() => onNavigate('landing')}
          className="self-start flex items-center gap-1.5 text-xs font-medium text-[#706D67] hover:text-[#262624] transition-colors"
        >
          <ArrowLeft className="w-3.5 h-3.5" />
          <span>Back to Public Log Search</span>
        </button>

        <div className="bg-[#FFFFFF] border border-[#E5E0D8] rounded-2xl p-8 sm:p-10 shadow-sm flex flex-col gap-6">
          <div className="flex items-center gap-3">
            <div className="w-9 h-9 rounded-lg bg-[#262624] text-white flex items-center justify-center font-mono font-bold text-xs tracking-wider">
              LS
            </div>
            <div>
              <h1 className="text-base font-semibold text-[#262624] tracking-tight">
                Administrator Sign In
              </h1>
              <p className="text-xs text-[#706D67]">Multiprocess Log Search System</p>
            </div>
          </div>

          <div className="rounded-xl border border-[#E5E0D8] bg-[#F2EFE7]/70 px-3.5 py-2.5 text-[11px] font-mono text-[#706D67] flex items-start gap-2">
            <Shield className="w-4 h-4 text-[#887B70] shrink-0 mt-0.5" />
            <span>
              Restricted to the single configured system administrator account. Uses HttpOnly session
              cookies and CSRF verification.
            </span>
          </div>

          {authSession && authSession.sessionChecked && !authSession.configured && (
            <div
              role="alert"
              className="rounded-xl border border-[#E6D5A7] bg-[#FBF6E8] px-3.5 py-2.5 text-xs font-mono text-[#8A6116]"
            >
              Administrator authentication is not currently configured on the backend server.
            </div>
          )}

          {errorMsg && (
            <div
              role="alert"
              className="rounded-xl border border-[#E7BFB5] bg-[#FDF1ED] px-3.5 py-2.5 text-xs font-mono text-[#9E3B24] flex items-start gap-2"
            >
              <AlertCircle className="w-4 h-4 shrink-0 mt-0.5" />
              <span>{errorMsg}</span>
            </div>
          )}

          <form onSubmit={handleLogin} className="flex flex-col gap-4">
            <div className="flex flex-col gap-1.5">
              <label htmlFor="admin-username" className="text-xs font-medium text-[#262624]">
                Administrator Username
              </label>
              <div className="relative">
                <User className="w-4 h-4 text-[#887B70] absolute left-3.5 top-3" />
                <input
                  id="admin-username"
                  type="text"
                  autoComplete="username"
                  value={username}
                  onChange={(e) => setUsername(e.target.value)}
                  placeholder="Enter administrator username"
                  required
                  className="w-full bg-[#FAF9F6] border border-[#E5E0D8] rounded-xl pl-10 pr-4 py-2.5 text-xs text-[#262624] placeholder-[#706D67]/60 focus:outline-none focus:border-[#262624] transition-colors font-mono"
                />
              </div>
            </div>

            <div className="flex flex-col gap-1.5">
              <label htmlFor="admin-password" className="text-xs font-medium text-[#262624]">
                Password
              </label>
              <div className="relative">
                <Lock className="w-4 h-4 text-[#887B70] absolute left-3.5 top-3" />
                <input
                  id="admin-password"
                  type="password"
                  autoComplete="current-password"
                  value={password}
                  onChange={(e) => setPassword(e.target.value)}
                  placeholder="Enter administrator password"
                  required
                  className="w-full bg-[#FAF9F6] border border-[#E5E0D8] rounded-xl pl-10 pr-4 py-2.5 text-xs text-[#262624] placeholder-[#706D67]/60 focus:outline-none focus:border-[#262624] transition-colors font-mono"
                />
              </div>
            </div>

            <button
              type="submit"
              disabled={isSubmitting}
              className="mt-2 w-full flex items-center justify-center gap-2 py-2.5 rounded-full bg-[#262624] hover:bg-[#3D3A36] disabled:bg-[#887B70] text-[#FAF9F6] font-medium text-xs shadow-sm transition-all"
            >
              {isSubmitting ? (
                <Loader2 className="w-3.5 h-3.5 animate-spin" />
              ) : (
                <ArrowRight className="w-3.5 h-3.5" />
              )}
              <span>{isSubmitting ? 'Signing In…' : 'Sign In to Administrator Dashboard'}</span>
            </button>
          </form>
        </div>
      </div>
    </div>
  );
}
