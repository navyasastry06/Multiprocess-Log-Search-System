import React, { useState } from "react";
import "../landing.css";

export default function RegisterPage({ onNavigate }) {
  const [name, setName] = useState("");
  const [email, setEmail] = useState("");
  const [password, setPassword] = useState("");

  const handleRegister = (e) => {
    e.preventDefault();
    onNavigate("simulator");
  };

  return (
    <div className="login-page">
      <div className="login-left">
        <div className="logo" onClick={() => onNavigate("landing")} style={{ cursor: "pointer" }}>
          <span className="logo-icon">LS</span>
          LogScope
        </div>

        <div className="login-intro">
          <span className="section-tag">GET STARTED WITH LOGSCOPE</span>
          <h1>
            Explore the
            <br />
            <span>Multi-Process Architecture.</span>
          </h1>
          <p>
            Create an account or jump straight into simulating concurrent log streams,
            Win32 file locking, and microsecond inverted index queries.
          </p>
          <div className="login-benefits">
            <div>
              <span>✓</span>
              Simulate 2 to 50 concurrent producers
            </div>
            <div>
              <span>✓</span>
              Inspect Checkpoint V2 recovery state
            </div>
            <div>
              <span>✓</span>
              Real-time keyword & severity filtering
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
            <h2>Create Account</h2>
            <p>Register to enter the LogScope System Simulator.</p>
          </div>

          <form onSubmit={handleRegister}>
            <div className="form-group">
              <label htmlFor="name">Full Name</label>
              <input
                id="name"
                type="text"
                placeholder="Navya Sastry"
                value={name}
                onChange={(e) => setName(e.target.value)}
                required
              />
            </div>

            <div className="form-group">
              <label htmlFor="email">Email Address</label>
              <input
                id="email"
                type="email"
                placeholder="developer@logsearch.internal"
                value={email}
                onChange={(e) => setEmail(e.target.value)}
                required
              />
            </div>

            <div className="form-group">
              <label htmlFor="password">Password</label>
              <input
                id="password"
                type="password"
                placeholder="Create a password"
                value={password}
                onChange={(e) => setPassword(e.target.value)}
                required
              />
            </div>

            <button type="submit" className="login-submit">
              Register & Launch Simulator →
            </button>
          </form>

          <div className="login-bottom">
            <span>
              Already registered?{" "}
              <button
                onClick={() => onNavigate("login")}
                style={{ background: "none", border: "none", color: "#795438", fontWeight: "700", cursor: "pointer" }}
              >
                Sign in
              </button>
            </span>
          </div>
        </div>
      </div>
    </div>
  );
}
