import React, { useEffect, useState } from "react";
import "../landing.css";

const engines = [
  {
    id: "E1",
    title: "Concurrent Log Processing and Persistence Engine",
    lead: "Navya Sastry THM",
    subject: "Operating Systems & Systems Programming",
    description: "Orchestrates 2-50 concurrent producer processes, Win32 LockFileEx exclusive file locking, atomic EOF appends, FlushFileBuffers persistence, and SetEvent IPC signaling.",
  },
  {
    id: "E2",
    title: "Persistent Inverted Indexing Engine",
    lead: "K Sree Vaishnavi",
    subject: "Data Structures & Algorithms",
    description: "Extracts searchable tokens, builds persistent posting lists, maintains Checkpoint V2 state, and handles crash-resilient atomic index file replacement.",
  },
  {
    id: "E3",
    title: "Indexed Query Retrieval and Evaluation Engine",
    lead: "Anish S Naik",
    subject: "DBMS & Algorithms",
    description: "Evaluates search terms against inverted index postings with secondary filtering by severity and timestamp ranges.",
  },
  {
    id: "E4",
    title: "Network Query Service Engine",
    lead: "Gaurav P Mukkannavar",
    subject: "Computer Networks",
    description: "Exposes HTTP search endpoints, validates client query parameters, and serializes results into JSON responses.",
  },
  {
    id: "E5",
    title: "Fault Recovery and Consistency Engine",
    lead: "Shared Team Responsibility",
    subject: "Systems Reliability",
    description: "Detects incomplete writes, truncates torn records, reconciles storage, and rebuilds corrupted index structures.",
  },
];

function CountUp({ target }) {
  const [value, setValue] = useState(0);

  useEffect(() => {
    let frame;
    let startTime;
    const duration = 800;

    const animate = (time) => {
      if (startTime === undefined) startTime = time;
      const progress = Math.min((time - startTime) / duration, 1);
      const eased = 1 - (1 - progress) ** 3;
      setValue(Math.round(target * eased));

      if (progress < 1) frame = window.requestAnimationFrame(animate);
    };

    frame = window.requestAnimationFrame(animate);
    return () => window.cancelAnimationFrame(frame);
  }, [target]);

  return <>{value}</>;
}

export default function LandingPage({ onNavigate }) {
  const [menuOpen, setMenuOpen] = useState(false);
  const [typedCommand, setTypedCommand] = useState("");
  const [showResults, setShowResults] = useState(false);
  const command = 'logsearch search "error"';

  useEffect(() => {
    let characterIndex = 0;
    let resultsTimer;
    const typingTimer = window.setInterval(() => {
      characterIndex += 1;
      setTypedCommand(command.slice(0, characterIndex));

      if (characterIndex >= command.length) {
        window.clearInterval(typingTimer);
        resultsTimer = window.setTimeout(() => setShowResults(true), 300);
      }
    }, 50);

    return () => {
      window.clearInterval(typingTimer);
      window.clearTimeout(resultsTimer);
    };
  }, [command]);

  const closeMenu = () => setMenuOpen(false);

  return (
    <div className="landing-page">
      <nav className="navbar">
        <div className="logo" onClick={() => onNavigate("landing")} style={{ cursor: "pointer" }}>
          <span className="logo-icon">LS</span>
          LogScope
        </div>

        <button
          type="button"
          className="nav-menu-toggle"
          aria-label={menuOpen ? "Close navigation" : "Open navigation"}
          aria-expanded={menuOpen}
          onClick={() => setMenuOpen(!menuOpen)}
        >
          <span></span>
          <span></span>
        </button>

        <div className={`nav-links${menuOpen ? " is-open" : ""}`}>
          <a href="#features" onClick={closeMenu}>Architecture</a>
          <a href="#about" onClick={closeMenu}>Engines</a>
          <button
            onClick={() => { closeMenu(); onNavigate("simulator"); }}
            className="nav-register"
            style={{ cursor: "pointer", background: "#0284c7", color: "white", border: "none", fontWeight: 600 }}
          >
            ⚡ Live Simulator
          </button>
          <button
            onClick={() => { closeMenu(); onNavigate("login"); }}
            className="nav-login"
            style={{ cursor: "pointer", background: "none", border: "none" }}
          >
            Login
          </button>
        </div>
      </nav>

      <main className="hero">
        <div className="hero-content">
          <div className="eyebrow hero-reveal hero-reveal-1">
            <span className="status-dot"></span>
            MULTIPROCESS LOG SEARCH SYSTEM — TEAM 01
          </div>

          <h1 className="hero-reveal hero-reveal-2">
            Search Logs.
            <br />
            <span>Simulate Real Backend OS Concurrency.</span>
          </h1>

          <p className="hero-description hero-reveal hero-reveal-3">
            A high-performance C++17 log engine designed for concurrent ingestion across 2 to 50 independent processes,
            Win32 file locking, persistent inverted indexing, and microsecond query retrieval.
          </p>

          <div className="hero-buttons hero-reveal hero-reveal-4" style={{ display: "flex", gap: "12px", flexWrap: "wrap", alignItems: "center" }}>
            <button
              onClick={() => onNavigate("simulator")}
              className="primary-button"
              style={{ cursor: "pointer", background: "#0284c7", color: "white", padding: "14px 28px", borderRadius: "10px", fontWeight: "700", display: "inline-flex", alignItems: "center", gap: "8px" }}
            >
              ⚡ Launch Live Simulator <span>→</span>
            </button>

            <button
              onClick={() => onNavigate("login")}
              className="secondary-button"
              style={{ cursor: "pointer", padding: "14px 24px", borderRadius: "10px", fontWeight: "600" }}
            >
              Sign In
            </button>

            <a href="#features" className="text-button" style={{ textDecoration: "none" }}>
              Explore Architecture <span>↓</span>
            </a>
          </div>

          <div className="hero-note hero-reveal hero-reveal-5">
            Demonstrates E1 (OS Concurrency), E2 (Persistent Inverted Index), E3 (Query Retrieval) for Dr. Sujata C.
          </div>
        </div>

        <div className="hero-visual">
          <div className="visual-glow"></div>

          <div className="terminal-card">
            <div className="terminal-header">
              <div className="terminal-dots" aria-hidden="true">
                <span></span>
                <span></span>
                <span></span>
              </div>
              <span>logsearch.exe — terminal verification</span>
              <span className="terminal-window-label">C++17</span>
            </div>

            <div className="terminal-body">
              <p className="terminal-muted">{"// Live multi-process execution"}</p>
              <p className="terminal-command">
                <span className="terminal-prompt">$</span>{" "}
                <span>{typedCommand}</span>
                <span className="cursor" aria-hidden="true">▍</span>
              </p>

              <div className={`terminal-output${showResults ? " is-visible" : ""}`}>
                <div className="terminal-divider"></div>
                <p className="terminal-success">
                  <span className="terminal-check">✓</span> 50 Concurrent Producers Synchronized
                </p>
                <p>
                  <span className="terminal-label">Records persisted:</span>
                  <span className="terminal-value"> <CountUp target={50000} /> records</span>
                </p>
                <p>
                  <span className="terminal-label">Throughput:</span>
                  <span className="terminal-value"> 1,462 records / sec</span>
                </p>
                <p>
                  <span className="terminal-label">Integrity:</span>
                  <span className="terminal-online"> 0 torn writes • 0 dropped lines</span>
                </p>
              </div>

              <div className="terminal-divider"></div>
              <p className="terminal-muted">{"// Win32 LockFileEx & IPC SetEvent active"}</p>
            </div>
          </div>

          <div className="floating-card floating-top" onClick={() => onNavigate("simulator")} style={{ cursor: "pointer" }}>
            <span className="floating-icon">⚡</span>
            <div>
              <strong>E1: OS Concurrency</strong>
              <small>Win32 LockFileEx & IPC</small>
            </div>
          </div>

          <div className="floating-card floating-bottom" onClick={() => onNavigate("simulator")} style={{ cursor: "pointer" }}>
            <span className="floating-icon">▤</span>
            <div>
              <strong>E2: Inverted Index</strong>
              <small>Checkpoint V2 & Postings</small>
            </div>
          </div>
        </div>
      </main>

      <section className="features-section" id="features">
        <div className="section-heading">
          <span className="section-tag">CORE ARCHITECTURE</span>
          <h2>Systematic Separation of Concerns</h2>
          <p>
            The project maps core Computer Science principles across distinct, cooperating engines.
          </p>
        </div>

        <div className="feature-grid">
          <article className="feature-card" onClick={() => onNavigate("simulator")} style={{ cursor: "pointer" }}>
            <span className="feature-number">E1 / OS</span>
            <span className="feature-icon">⇄</span>
            <h3>Concurrent Log Ingestion</h3>
            <p>Handles 2-50 parallel producer processes, Win32 exclusive locking, and non-colliding partitioned IDs.</p>
          </article>

          <article className="feature-card" onClick={() => onNavigate("simulator")} style={{ cursor: "pointer" }}>
            <span className="feature-number">E2 / DSA</span>
            <span className="feature-icon">▤</span>
            <h3>Persistent Inverted Indexing</h3>
            <p>Maintains lexical dictionary terms mapping to posting lists with Checkpoint V2 state preservation.</p>
          </article>

          <article className="feature-card" onClick={() => onNavigate("simulator")} style={{ cursor: "pointer" }}>
            <span className="feature-number">E3 / DBMS</span>
            <span className="feature-icon">⌕</span>
            <h3>Indexed Query Retrieval</h3>
            <p>Evaluates multi-field queries, filtering records by severity, component source, and UTC epoch ranges.</p>
          </article>

          <article className="feature-card">
            <span className="feature-number">E4 / NET</span>
            <span className="feature-icon">🌐</span>
            <h3>Network Query Service</h3>
            <p>Exposes HTTP JSON API on port 8080 to serve search queries to web clients.</p>
          </article>
        </div>
      </section>

      <section className="about-section" id="about">
        <div className="about-copy">
          <span className="section-tag">TEAM 01</span>
          <h2>Five engines. One cohesive system.</h2>
          <p>
            Project under the guidance of <strong>Dr. Sujata C</strong>.
          </p>
        </div>

        <div className="engine-map" aria-label="System engines">
          <div className="engine-connector" aria-hidden="true"></div>
          {engines.map((engine) => (
            <article className="engine-node" key={engine.id} onClick={() => onNavigate("simulator")} style={{ cursor: "pointer" }}>
              <span className="engine-id">{engine.id}</span>
              <h3>{engine.title}</h3>
              <p style={{ fontWeight: 600, color: "#795438", marginBottom: "6px" }}>{engine.lead} • {engine.subject}</p>
              <p>{engine.description}</p>
            </article>
          ))}
        </div>
      </section>

      <footer className="footer" style={{ display: "flex", justifyContent: "space-between", alignItems: "center", padding: "30px 48px" }}>
        <div className="logo" onClick={() => onNavigate("landing")} style={{ cursor: "pointer" }}>
          <span className="logo-icon">LS</span>
          LogScope
        </div>
        <p>Multiprocess Search Engine with Persistent Index • Team 01</p>
        <button
          onClick={() => onNavigate("simulator")}
          style={{ background: "#0284c7", color: "white", border: "none", padding: "8px 16px", borderRadius: "8px", fontWeight: 600, cursor: "pointer" }}
        >
          ⚡ Open Simulator
        </button>
      </footer>
    </div>
  );
}
