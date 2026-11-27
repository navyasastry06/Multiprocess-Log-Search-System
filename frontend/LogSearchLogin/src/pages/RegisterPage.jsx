import React, { useState } from "react";
import { Link } from "react-router-dom";

function RegisterPage() {
  const [message, setMessage] = useState("");

  const handleRegister = (event) => {
    event.preventDefault();

    const formData = new FormData(event.currentTarget);
    const password = formData.get("password");
    const confirmPassword = formData.get("confirmPassword");

    if (password !== confirmPassword) {
      setMessage("Passwords do not match. Please try again.");
      return;
    }

    setMessage(
      "Demo only — registration is not connected, so no account was created.",
    );
  };

  return (
    <div className="login-page">
      <div className="login-left">
        <Link to="/" className="logo">
          <span className="logo-icon">L</span>
          LogScope
        </Link>

        <div className="login-intro">
          <span className="section-tag">GET STARTED WITH LOGSCOPE</span>
          <h1>
            Make your logs.
            <br />
            <span>Work for you.</span>
          </h1>
          <p>
            Create an account to explore concurrent log processing and
            persistent, indexed search.
          </p>
          <div className="login-benefits">
            <div>
              <span>✓</span>
              Search across multiple log streams
            </div>
            <div>
              <span>✓</span>
              Keep your index persistent
            </div>
            <div>
              <span>✓</span>
              Find relevant records efficiently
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
            <h2>Create your account</h2>
            <p>Register to get started with LogScope.</p>
          </div>

          <form onSubmit={handleRegister}>
            <div className="form-group">
              <label htmlFor="name">Name</label>
              <input
                id="name"
                name="name"
                type="text"
                placeholder="Enter your name"
                autoComplete="name"
                required
              />
            </div>

            <div className="form-group">
              <label htmlFor="email">Email Address</label>
              <input
                id="email"
                name="email"
                type="email"
                placeholder="Enter your email"
                autoComplete="email"
                required
              />
            </div>

            <div className="form-group">
              <label htmlFor="password">Password</label>
              <input
                id="password"
                name="password"
                type="password"
                placeholder="Create a password"
                autoComplete="new-password"
                minLength={8}
                required
              />
            </div>

            <div className="form-group">
              <label htmlFor="confirmPassword">Confirm Password</label>
              <input
                id="confirmPassword"
                name="confirmPassword"
                type="password"
                placeholder="Enter your password again"
                autoComplete="new-password"
                minLength={8}
                required
              />
            </div>

            <button type="submit" className="login-submit">
              Create Account <span>→</span>
            </button>

            {message && (
              <p className="login-message" role="status" aria-live="polite">
                {message}
              </p>
            )}
          </form>

          <div className="login-bottom">
            <span>
              Already registered? <Link to="/login">Sign in</Link>
            </span>
          </div>
        </div>
      </div>
    </div>
  );
}

export default RegisterPage;
