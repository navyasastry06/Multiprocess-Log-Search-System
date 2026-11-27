import { useEffect, useRef } from "react";

function CursorEffects() {
  const ringRef = useRef(null);
  const dotRef = useRef(null);
  const trailRef = useRef(null);

  useEffect(() => {
    const finePointer = window.matchMedia("(pointer: fine)");
    const reducedMotion = window.matchMedia("(prefers-reduced-motion: reduce)");

    if (!finePointer.matches || reducedMotion.matches) {
      return undefined;
    }

    const ring = ringRef.current;
    const dot = dotRef.current;
    const trail = trailRef.current;
    if (!ring || !dot || !trail) return undefined;

    document.body.classList.add("custom-cursor-enabled");

    let frame = 0;
    let pointerX = -100;
    let pointerY = -100;

    const updatePointer = (event) => {
      pointerX = event.clientX;
      pointerY = event.clientY;

      if (frame) return;
      frame = window.requestAnimationFrame(() => {
        const position = `translate3d(${pointerX}px, ${pointerY}px, 0)`;
        ring.style.transform = position;
        dot.style.transform = position;
        trail.style.transform = position;
        frame = 0;
      });
    };

    const updateHover = (event) => {
      const hoveredTarget =
        event.type === "pointerout" ? event.relatedTarget : event.target;
      const target =
        hoveredTarget instanceof Element ? hoveredTarget : null;
      const interactive = target?.closest(
        "a, button, input, textarea, select, [role='button'], .feature-card, .floating-card",
      );
      ring.classList.toggle("is-active", Boolean(interactive));
      ring.classList.toggle(
        "is-accent",
        Boolean(interactive?.matches(".primary-button, .nav-register, .login-submit")),
      );
    };

    document.addEventListener("pointermove", updatePointer);
    document.addEventListener("pointerover", updateHover);
    document.addEventListener("pointerout", updateHover);

    return () => {
      document.removeEventListener("pointermove", updatePointer);
      document.removeEventListener("pointerover", updateHover);
      document.removeEventListener("pointerout", updateHover);
      document.body.classList.remove("custom-cursor-enabled");
      if (frame) window.cancelAnimationFrame(frame);
    };
  }, []);

  return (
    <div className="custom-cursor" aria-hidden="true">
      <span className="custom-cursor-trail" ref={trailRef}></span>
      <span className="custom-cursor-ring" ref={ringRef}></span>
      <span className="custom-cursor-dot" ref={dotRef}></span>
    </div>
  );
}

export default CursorEffects;
