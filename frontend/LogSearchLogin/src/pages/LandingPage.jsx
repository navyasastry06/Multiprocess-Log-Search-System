import React, { useEffect, useState } from "react";
import { Link } from "react-router-dom";

const engines = [
  {
    id: "E1",
    title: "Concurrent Log Processing and Persistence Engine",
    description: "Processes records from multiple producers and persists them.",
  },
  {
    id: "E2",
    title: "Persistent Inverted Indexing Engine",
    description: "Builds an index that supports efficient term-based lookup.",
  },
  {
    id: "E3",
    title: "Indexed Query Retrieval and Evaluation Engine",
    description: "Evaluates queries against indexed log records.",
  },
  {
    id: "E4",
    title: "Network Query Service Engine",
    description: "Provides a network service for sending and receiving queries.",
  },
  {
    id: "E5",
    title: "Fault Recovery and Consistency Engine",
    description: "Checks consistency and supports recovery after interruption.",
  },
];

function CountUp({ target }) {
  const [value, setValue] = useState(0);

  useEffect(() => {
    if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) {
      setValue(target);
      return undefined;
    }

    let frame;
    let startTime;
    const duration = 900;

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

function LandingPage() {
  const [menuOpen, setMenuOpen] = useState(false);
  const [typedCommand, setTypedCommand] = useState("");
  const [showResults, setShowResults] = useState(false);
  const command = 'logscope search "database"';

  useEffect(() => {
    const elements = document.querySelectorAll(".reveal-on-scroll");
    const reducedMotion = window.matchMedia(
      "(prefers-reduced-motion: reduce)",
    ).matches;

    if (reducedMotion || !("IntersectionObserver" in window)) {
      elements.forEach((element) => element.classList.add("is-visible"));
      return undefined;
    }

    const observer = new IntersectionObserver(
      (entries) => {
        entries.forEach((entry) => {
          if (entry.isIntersecting) {
            entry.target.classList.add("is-visible");
            observer.unobserve(entry.target);
          }
        });
      },
      { threshold: 0.14 },
    );

    elements.forEach((element) => observer.observe(element));
    return () => observer.disconnect();
  }, []);

  useEffect(() => {
    if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) {
      setTypedCommand(command);
      setShowResults(true);
      return undefined;
    }

    let characterIndex = 0;
    let resultsTimer;
    const typingTimer = window.setInterval(() => {
      characterIndex += 1;
      setTypedCommand(command.slice(0, characterIndex));

      if (characterIndex >= command.length) {
        window.clearInterval(typingTimer);
        resultsTimer = window.setTimeout(() => setShowResults(true), 300);
      }
    }, 52);

    return () => {
      window.clearInterval(typingTimer);
      window.clearTimeout(resultsTimer);
    };
  }, [command]);

  const updateSpotlight = (event) => {
    if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) return;

    const bounds = event.currentTarget.getBoundingClientRect();
    event.currentTarget.style.setProperty(
      "--spot-x",
      `${event.clientX - bounds.left}px`,
    );
    event.currentTarget.style.setProperty(
      "--spot-y",
      `${event.clientY - bounds.top}px`,
    );
  };

  const magnetize = (event) => {
    if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) return;

    const bounds = event.currentTarget.getBoundingClientRect();
    const x = (event.clientX - bounds.left - bounds.width / 2) * 0.12;
    const y = (event.clientY - bounds.top - bounds.height / 2) * 0.12;
    event.currentTarget.style.setProperty("--magnet-x", `${x}px`);
    event.currentTarget.style.setProperty("--magnet-y", `${y}px`);
  };

  const releaseMagnet = (event) => {
    event.currentTarget.style.setProperty("--magnet-x", "0px");
    event.currentTarget.style.setProperty("--magnet-y", "0px");
  };

  const tiltCard = (event) => {
    if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) return;

    const bounds = event.currentTarget.getBoundingClientRect();
    const x = (event.clientX - bounds.left) / bounds.width;
    const y = (event.clientY - bounds.top) / bounds.height;
    event.currentTarget.style.setProperty("--tilt-x", `${(0.5 - y) * 5}deg`);
    event.currentTarget.style.setProperty("--tilt-y", `${(x - 0.5) * 5}deg`);
    event.currentTarget.style.setProperty("--glow-x", `${x * 100}%`);
    event.currentTarget.style.setProperty("--glow-y", `${y * 100}%`);
  };

  const resetTilt = (event) => {
    event.currentTarget.style.setProperty("--tilt-x", "0deg");
    event.currentTarget.style.setProperty("--tilt-y", "0deg");
  };

  const closeMenu = () => setMenuOpen(false);

  return (
    <div className="landing-page">
      <nav className="navbar">
        <Link to="/" className="logo" onClick={closeMenu}>
          <span className="logo-icon">L</span>
          LogScope
        </Link>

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
          <a href="#features" onClick={closeMenu}>Features</a>
          <a href="#about" onClick={closeMenu}>About</a>
          <Link to="/login" className="nav-login" onClick={closeMenu}>
            Login
          </Link>
          <Link
            to="/register"
            className="nav-register magnetic"
            onClick={closeMenu}
            onPointerMove={magnetize}
            onPointerLeave={releaseMagnet}
          >
            Register
          </Link>
        </div>
      </nav>

      <main className="hero" onPointerMove={updateSpotlight}>
        <div className="hero-content">
          <div className="eyebrow hero-reveal hero-reveal-1">
            <span className="status-dot"></span>
            MULTIPROCESS LOG SEARCH ENGINE
          </div>

          <h1 className="hero-reveal hero-reveal-2">
            Search Logs.
            <br />
            <span>Find Answers Faster.</span>
          </h1>

          <p className="hero-description hero-reveal hero-reveal-3">
            A powerful log search system designed to process multiple log
            streams concurrently, maintain a persistent inverted index,
            and retrieve relevant records efficiently.
          </p>

          <div className="hero-buttons hero-reveal hero-reveal-4">
            <Link
              to="/login"
              className="primary-button magnetic"
              onPointerMove={magnetize}
              onPointerLeave={releaseMagnet}
            >
              Login <span>→</span>
            </Link>

            <Link
              to="/register"
              className="secondary-button magnetic"
              onPointerMove={magnetize}
              onPointerLeave={releaseMagnet}
            >
              Create Account
            </Link>

            <a href="#features" className="text-button">
              Explore Features <span>↓</span>
            </a>
          </div>

          <div className="hero-note hero-reveal hero-reveal-5">
            Built for concurrent processing, indexed retrieval, and recovery.
          </div>
        </div>

        <div className="hero-visual">
          <div className="visual-glow"></div>
          <div className="data-stream data-stream-one"></div>
          <div className="data-stream data-stream-two"></div>

          <div className="terminal-card">
            <div className="terminal-header">
              <div className="terminal-dots" aria-hidden="true">
                <span></span>
                <span></span>
                <span></span>
              </div>
              <span>logscope — search terminal</span>
              <span className="terminal-window-label">DEMO</span>
            </div>

            <div className="terminal-body">
              <p className="terminal-muted">{"// Search log records"}</p>
              <p className="terminal-command">
                <span className="terminal-prompt">$</span>{" "}
                <span>{typedCommand}</span>
                <span className="cursor" aria-hidden="true">▍</span>
              </p>

              <div className={`terminal-output${showResults ? " is-visible" : ""}`}>
                <div className="terminal-divider"></div>
                <p className="terminal-success">
                  <span className="terminal-check">✓</span> Search completed
                </p>
                <p>
                  <span className="terminal-label">Records found:</span>
                  <span className="terminal-value"> <CountUp target={248} /></span>
                </p>
                <p>
                  <span className="terminal-label">Search time:</span>
                  <span className="terminal-value"> 0.42 seconds</span>
                </p>
                <p>
                  <span className="terminal-label">Index status:</span>
                  <span className="terminal-online"> Persistent</span>
                </p>
              </div>

              <div className="terminal-divider"></div>
              <p className="terminal-muted">{"// Ready for next query..."}</p>
              <p>
                <span className="terminal-prompt">$</span>
                <span className="cursor" aria-hidden="true">_</span>
              </p>
              <p className="terminal-disclaimer">
                Illustrative output — not live system metrics
              </p>
            </div>
          </div>

          <div className="floating-card floating-top">
            <span className="floating-icon">↗</span>
            <div>
              <strong>Concurrent Processing</strong>
              <small>Multiple log producers</small>
            </div>
          </div>

          <div className="floating-card floating-bottom">
            <span className="floating-icon">⌕</span>
            <div>
              <strong>Indexed Search</strong>
              <small>Fast record retrieval</small>
            </div>
          </div>
        </div>
      </main>

      <section className="features-section" id="features">
        <div className="section-heading reveal-on-scroll">
          <span className="section-tag">CORE CAPABILITIES</span>
          <h2>Purpose-built for searchable logs</h2>
          <p>
            A coordinated system built around the engines that make log
            ingestion, indexing, and retrieval work together.
          </p>
        </div>

        <div className="feature-grid">
          <article
            className="feature-card reveal-on-scroll"
            onPointerMove={tiltCard}
            onPointerLeave={resetTilt}
          >
            <span className="feature-number">01 / INGEST</span>
            <span className="feature-icon">⇄</span>
            <h3>Concurrent Log Ingestion</h3>
            <p>Process records from multiple independent producer processes.</p>
          </article>

          <article
            className="feature-card reveal-on-scroll"
            onPointerMove={tiltCard}
            onPointerLeave={resetTilt}
          >
            <span className="feature-number">02 / INDEX</span>
            <span className="feature-icon">▤</span>
            <h3>Persistent Inverted Indexing</h3>
            <p>Organize terms and records for efficient indexed lookup.</p>
          </article>

          <article
            className="feature-card reveal-on-scroll"
            onPointerMove={tiltCard}
            onPointerLeave={resetTilt}
          >
            <span className="feature-number">03 / QUERY</span>
            <span className="feature-icon">⌕</span>
            <h3>Indexed Query Retrieval</h3>
            <p>Evaluate queries against indexed log records.</p>
          </article>

          <article
            className="feature-card reveal-on-scroll"
            onPointerMove={tiltCard}
            onPointerLeave={resetTilt}
          >
            <span className="feature-number">04 / RECOVER</span>
            <span className="feature-icon">⟳</span>
            <h3>Fault Recovery and Consistency</h3>
            <p>Support consistency checks and recovery after interruption.</p>
          </article>
        </div>
      </section>

      <section className="about-section" id="about">
        <div className="about-copy reveal-on-scroll">
          <span className="section-tag">ABOUT LOGSCOPE</span>
          <h2>Five engines. One searchable system.</h2>
          <p>
            LogScope brings together processing, indexing, network queries,
            and recovery in a coordinated architecture. Each engine has a
            focused role in turning incoming records into searchable data.
          </p>
        </div>

        <div className="engine-map" aria-label="LogScope system engines">
          <div className="engine-connector" aria-hidden="true"></div>
          {engines.map((engine, index) => (
            <article
              className="engine-node reveal-on-scroll"
              key={engine.id}
              style={{ "--engine-order": index }}
            >
              <span className="engine-id">{engine.id}</span>
              <h3>{engine.title}</h3>
              <p>{engine.description}</p>
            </article>
          ))}
        </div>
      </section>

      <footer className="footer">
        <Link to="/" className="logo">
          <span className="logo-icon">L</span>
          LogScope
        </Link>
        <p>Multiprocess Search Engine with Persistent Index</p>
        <span>© 2026 LogScope Project</span>
      </footer>
    </div>
  );
}

export default LandingPage;
