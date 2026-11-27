import React, { useState } from "react";
import { ArrowLeft, Lock, Mail, ArrowRight } from "lucide-react";

export default function LoginPage({ onNavigate }) {
  const [email, setEmail] = useState("");
  const [password, setPassword] = useState("");
  const [isSubmitting, setIsSubmitting] = useState(false);

  const handleLogin = (e) => {
    e.preventDefault();
    setIsSubmitting(true);
    setTimeout(() => {
      setIsSubmitting(false);
      onNavigate("simulator");
    }, 300);
  };

  return (
    <div className="min-h-screen bg-[#FAF9F6] text-[#262624] font-sans antialiased flex flex-col justify-center items-center p-6 selection:bg-[#262624] selection:text-[#FAF9F6]">
      <div className="w-full max-w-md flex flex-col gap-6">
        <button
          onClick={() => onNavigate("landing")}
          className="self-start flex items-center gap-1.5 text-xs font-medium text-[#706D67] hover:text-[#262624] transition-colors"
        >
          <ArrowLeft className="w-3.5 h-3.5" />
          <span>Back to Overview</span>
        </button>

        <div className="bg-[#FFFFFF] border border-[#E5E0D8] rounded-2xl p-8 sm:p-10 shadow-sm flex flex-col gap-6">
          <div className="flex items-center gap-3">
            <div className="w-9 h-9 rounded-lg bg-[#262624] text-white flex items-center justify-center font-mono font-bold text-xs tracking-wider">
              LS
            </div>
            <div>
              <h2 className="text-base font-semibold text-[#262624] tracking-tight">Sign in to LogScope</h2>
              <p className="text-xs text-[#706D67]">Multiprocess Log Search System</p>
            </div>
          </div>

          <form onSubmit={handleLogin} className="flex flex-col gap-4">
            <div className="flex flex-col gap-1.5">
              <label className="text-xs font-medium text-[#262624]">Email address</label>
              <div className="relative">
                <Mail className="w-4 h-4 text-[#887B70] absolute left-3.5 top-3" />
                <input
                  type="email"
                  value={email}
                  onChange={(e) => setEmail(e.target.value)}
                  placeholder="developer@logsearch.internal"
                  required
                  className="w-full bg-[#FAF9F6] border border-[#E5E0D8] rounded-xl pl-10 pr-4 py-2.5 text-xs text-[#262624] placeholder-[#706D67]/60 focus:outline-none focus:border-[#262624] transition-colors font-mono"
                />
              </div>
            </div>

            <div className="flex flex-col gap-1.5">
              <label className="text-xs font-medium text-[#262624]">Password</label>
              <div className="relative">
                <Lock className="w-4 h-4 text-[#887B70] absolute left-3.5 top-3" />
                <input
                  type="password"
                  value={password}
                  onChange={(e) => setPassword(e.target.value)}
                  placeholder="••••••••••••"
                  required
                  className="w-full bg-[#FAF9F6] border border-[#E5E0D8] rounded-xl pl-10 pr-4 py-2.5 text-xs text-[#262624] placeholder-[#706D67]/60 focus:outline-none focus:border-[#262624] transition-colors font-mono"
                />
              </div>
            </div>

            <button
              type="submit"
              disabled={isSubmitting}
              className="mt-2 w-full flex items-center justify-center gap-2 py-2.5 rounded-full bg-[#262624] hover:bg-[#3D3A36] text-[#FAF9F6] font-medium text-xs shadow-sm transition-all"
            >
              <span>{isSubmitting ? "Authenticating…" : "Sign In & Open Dashboard"}</span>
              <ArrowRight className="w-3.5 h-3.5" />
            </button>

            <button
              type="button"
              onClick={() => onNavigate("simulator")}
              className="w-full py-2.5 rounded-full bg-[#F2EFE7] hover:bg-[#EAE6DF] text-[#262624] font-medium text-xs border border-[#E5E0D8] transition-colors"
            >
              Demo Access (Launch Simulator) →
            </button>
          </form>

          <div className="pt-4 border-t border-[#E5E0D8] text-center text-xs text-[#706D67]">
            <span>Don't have an account? </span>
            <button
              onClick={() => onNavigate("register")}
              className="text-[#262624] font-semibold hover:underline"
            >
              Create one
            </button>
          </div>
        </div>
      </div>
    </div>
  );
}
