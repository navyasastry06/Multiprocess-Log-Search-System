import React, { useState } from "react";
import "../landing.css";

export default function LoginPage({ onNavigate }) {
  const [email, setEmail] = useState("");
  const [password, setPassword] = useState("");
  const [showPassword, setShowPassword] = useState(false);
  const [isSubmitting, setIsSubmitting] = useState(false);

  const handleLogin = (e) => {
    e.preventDefault();
    setIsSubmitting(true);
    setTimeout(() => {
      setIsSubmitting(false);
      onNavigate("simulator");
    }, 400);
  };

  return (
    <div className="login-page">
      <div className="login-left">
        <div className="logo" onClick={() => onNavigate("landing")} style={{ cursor: "pointer" }}>
          <span className="logo-icon">LS</span>
          LogScope
        </div>

        <div className="login-intro">
          <span className="section-tag">LOG SEARCH PLATFORM</span>
          <h1>
            Your logs.
            <br />
            <span>Simulate real backend concurrency.</span>
          </h1>

          <p>
            Access the full multi-process engine visualizer showing Win32 file locking,
            durable disk flushing, IPC event pulses, and inverted indexing.
          </p>

          <div className="login-benefits">
            <div>
              <span>✓</span>
              2 to 50 concurrent producer processes
            </div>
            <div>
              <span>✓</span>
              Win32 LockFileEx exclusive lock queue
            </div>
            <div>
              <span>✓</span>
              Persistent inverted index & Checkpoint V2
            </div>
          </div>
        </div>

        <div className="login-left-footer">
          Multiprocess Search Engine with Persistent Index — Team 01
        </div>
      </div>

      <div className="login-right">
        <div className="login-card">
          <button onClick={() => onNavigate("landing")} className="back-link" style={{ background: "none", border: "none", cursor: "pointer" }}>
            ← Back to Home
          </button>

          <div className="login-heading">
            <div className="login-symbol">LS</div>
            <h2>Welcome Back</h2>
            <p>Sign in to enter the LogScope System Simulator.</p>
          </div>

          <form onSubmit={handleLogin}>
            <div className="form-group">
              <label htmlFor="email">Email Address</label>
              <input
                id="email"
                type="email"
                placeholder="developer@logsearch.internal"
                autoComplete="email"
                value={email}
                onChange={(e) => setEmail(e.target.value)}
                required
              />
            </div>

            <div className="form-group">
              <div className="password-label">
                <label htmlFor="password">Password</label>
              </div>

              <div className="password-input">
                <input
                  id="password"
                  type={showPassword ? "text" : "password"}
                  placeholder="Enter your password"
                  autoComplete="current-password"
                  value={password}
                  onChange={(e) => setPassword(e.target.value)}
                  required
                />

                <button
                  type="button"
                  className="show-password"
                  onClick={() => setShowPassword(!showPassword)}
                >
                  {showPassword ? "Hide" : "Show"}
                </button>
              </div>
            </div>

            <button
              type="submit"
              className={`login-submit${isSubmitting ? " is-loading" : ""}`}
              disabled={isSubmitting}
            >
              {isSubmitting ? "Entering Simulator…" : "Sign In & Launch Simulator →"}
            </button>

            <button
              type="button"
              onClick={() => onNavigate("simulator")}
              style={{
                width: "100%",
                marginTop: "12px",
                padding: "12px",
                borderRadius: "10px",
                background: "#0284c7",
                color: "white",
                border: "none",
                fontWeight: "700",
                cursor: "pointer"
              }}
            >
              ⚡ Instant Access (Demo Mode) →
            </button>
          </form>

          <div className="login-bottom">
            <span>
              New to LogScope?{" "}
              <button
                onClick={() => onNavigate("register")}
                style={{ background: "none", border: "none", color: "#795438", fontWeight: "700", cursor: "pointer" }}
              >
                Create an account
              </button>
            </span>
          </div>
        </div>
      </div>
    </div>
  );
}
