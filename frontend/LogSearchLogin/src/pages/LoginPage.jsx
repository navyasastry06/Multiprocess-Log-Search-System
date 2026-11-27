import React, { useEffect, useRef, useState } from "react";
import { Link } from "react-router-dom";

function LoginPage() {
  const [email, setEmail] = useState("");
  const [password, setPassword] = useState("");
  const [showPassword, setShowPassword] = useState(false);
  const [message, setMessage] = useState("");
  const [isSubmitting, setIsSubmitting] = useState(false);
  const submissionTimer = useRef(null);

  useEffect(() => () => window.clearTimeout(submissionTimer.current), []);

  const magnetizeSubmit = (event) => {
    if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) return;

    const bounds = event.currentTarget.getBoundingClientRect();
    const x = (event.clientX - bounds.left - bounds.width / 2) * 0.1;
    const y = (event.clientY - bounds.top - bounds.height / 2) * 0.1;
    event.currentTarget.style.setProperty("--magnet-x", `${x}px`);
    event.currentTarget.style.setProperty("--magnet-y", `${y}px`);
  };

  const releaseSubmit = (event) => {
    event.currentTarget.style.setProperty("--magnet-x", "0px");
    event.currentTarget.style.setProperty("--magnet-y", "0px");
  };

  const handleLogin = (e) => {
    e.preventDefault();

    if (!email || !password) {
      setMessage("Please enter both email and password.");
      return;
    }

    setIsSubmitting(true);
    setMessage("");
    submissionTimer.current = window.setTimeout(() => {
      setIsSubmitting(false);
      setMessage(
        "Demo only — authentication is not connected, so no sign-in was performed.",
      );
    }, 450);
  };

  return (
    <div className="login-page">
      <div className="login-left">
        <Link to="/" className="logo">
          <span className="logo-icon">L</span>
          LogScope
        </Link>

        <div className="login-intro">
          <span className="section-tag">LOG SEARCH PLATFORM</span>

          <h1>
            Your logs.
            <br />
            <span>Your insights.</span>
          </h1>

          <p>
            Access your log search workspace and explore information
            through fast, indexed log retrieval.
          </p>

          <div className="login-benefits">
            <div>
              <span>✓</span>
              Concurrent log processing
            </div>
            <div>
              <span>✓</span>
              Persistent inverted indexing
            </div>
            <div>
              <span>✓</span>
              Efficient log retrieval
            </div>
          </div>
        </div>

        <div className="login-left-footer">
          Multiprocess Search Engine with Persistent Index
        </div>
      </div>

      <div className="login-right">
        <div className="login-card">
          <Link to="/" className="back-link">
            ← Back to Home
          </Link>

          <div className="login-heading">
            <div className="login-symbol">L</div>
            <h2>Welcome Back</h2>
            <p>Sign in to continue to LogScope.</p>
          </div>

          <form onSubmit={handleLogin}>
            <div className="form-group">
              <label htmlFor="email">Email Address</label>
              <input
                id="email"
                type="email"
                placeholder="Enter your email"
                autoComplete="email"
                value={email}
                onChange={(e) => setEmail(e.target.value)}
                required
              />
            </div>

            <div className="form-group">
              <div className="password-label">
                <label htmlFor="password">Password</label>
                <a href="mailto:support@example.com?subject=Password%20help">
                  Forgot password?
                </a>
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
                  aria-label={showPassword ? "Hide password" : "Show password"}
                  onClick={() => setShowPassword(!showPassword)}
                >
                  {showPassword ? "Hide" : "Show"}
                </button>
              </div>
            </div>

            <label className="remember-me">
              <input type="checkbox" />
              <span>Remember me</span>
            </label>

            <button
              type="submit"
              className={`login-submit${isSubmitting ? " is-loading" : ""}`}
              disabled={isSubmitting}
              onPointerMove={magnetizeSubmit}
              onPointerLeave={releaseSubmit}
            >
              {isSubmitting && <span className="button-spinner" aria-hidden="true"></span>}
              {isSubmitting ? "Checking demo…" : "Sign In"}
              {!isSubmitting && <span aria-hidden="true">→</span>}
            </button>

            {message && (
              <p className="login-message" role="status" aria-live="polite">
                {message}
              </p>
            )}
          </form>

          <div className="login-bottom">
            <span>
              New to LogScope? <Link to="/register">Create an account</Link>
            </span>
          </div>
        </div>
      </div>
    </div>
  );
}

export default LoginPage;