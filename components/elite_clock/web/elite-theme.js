// CYD-Elite: restyles ESPHome's web page (web_server v3) as a retro space console.
// elite_clock adds this file as web_server's js_include (see __init__.py). The page is built from
// web components with their own shadow roots, so the style sheet is copied into every root.
(() => {
  const CYAN = "#2ee6e6", YELLOW = "#ffe14d", RED = "#ff4d4d", PANEL = "rgba(0, 12, 22, 0.82)";

  // Inside the page's components
  const INNER = `
    :host, button, select, input { --primary-color: ${CYAN}; font-family: "Courier New", ui-monospace, monospace !important; }
    header { border-bottom: 1px solid ${CYAN}; padding-bottom: 8px; margin-bottom: 4px; position: relative; }
    header h1 { color: ${YELLOW}; letter-spacing: 0.35em; text-transform: uppercase; font-weight: 700;
                text-shadow: 0 0 8px rgba(255, 225, 77, 0.5); }
    header > div { color: ${CYAN}; letter-spacing: 0.1em; }
    #logo, #scheme, esp-logo { display: none !important; }
    #beat { color: ${CYAN} !important; }
    .tab-header { background: ${PANEL}; color: ${YELLOW}; border: 1px solid ${CYAN}; border-bottom: none;
                  border-radius: 0; text-transform: uppercase; letter-spacing: 0.2em; font-weight: 700; }
    .tab-header::before { content: "\\25C6\\00a0\\00a0"; color: ${RED}; }
    .tab-container { background: ${PANEL}; border: 1px solid ${CYAN}; border-radius: 0;
                     box-shadow: 0 0 14px rgba(46, 230, 230, 0.18), inset 0 0 22px rgba(46, 230, 230, 0.06); }
    .entity-row { color: #d8f6ff; border-bottom: 1px dotted rgba(46, 230, 230, 0.15); }
    .entity-row:nth-child(2n) { background: rgba(46, 230, 230, 0.04); }
    .entity-row > :first-child { color: ${CYAN}; }
    .entity-row > :nth-child(2) { text-wrap: wrap !important; white-space: normal !important; }
    .entity-row > :nth-child(3) { color: ${YELLOW}; }
    button, .btn, .abutton { color: ${CYAN} !important; border: 1px solid ${CYAN} !important; border-radius: 0 !important;
                             background: transparent; margin: 2px 0 2px 4px; letter-spacing: 0.15em; }
    button:hover, .btn:hover, .abutton:hover { background: rgba(46, 230, 230, 0.18) !important; color: #fff !important; }
    select, input[type=text], input[type=number] { background: #000 !important; color: ${YELLOW} !important;
                             border: 1px solid ${CYAN} !important; border-radius: 0 !important; }
    input[type=range]::-webkit-slider-runnable-track { background: ${CYAN}; border-radius: 0; }
    input[type=range]::-moz-range-track { background: ${CYAN}; border-radius: 0; }
    input[type=range]::-webkit-slider-thumb { background: ${YELLOW}; border-radius: 0; }
    input[type=range]::-moz-range-thumb { background: ${YELLOW}; border-radius: 0; }
    /* no log column, so use the whole width: the groups flow into two columns on wide screens */
    main.flex-grid-half { display: block !important; }
    #col_entities { width: auto !important; max-width: 1180px; margin: 0 auto !important; float: none !important; }
    #col_entities ~ section { max-width: 1180px; margin: 0 auto !important; }
    :host > div { columns: 2 520px; column-gap: 28px; }
    :host > div > .tab-header { break-after: avoid; break-inside: avoid; }
    :host > div > .tab-container { break-inside: avoid; margin-bottom: 4px; }
    .lever { border-radius: 0 !important; }
    .lever::after, .lever::before { border-radius: 0 !important; }
  `;

  // The page itself: black space with two drifting layers of stars
  const OUTER = `
    html { color-scheme: dark; }
    html { background: #000 !important; }
    body { background: transparent !important; color: #d8f6ff; min-height: 100vh; }
    body::before, body::after { content: ""; position: fixed; inset: -100vh 0 0 0; z-index: -1; pointer-events: none;
      background-repeat: repeat; animation: cyd-stars 120s linear infinite; }
    body::before { background-size: 220px 220px; background-image:
      radial-gradient(1px 1px at 20px 30px, #fff, transparent), radial-gradient(1px 1px at 140px 90px, #cff, transparent),
      radial-gradient(1px 1px at 80px 170px, #fff, transparent), radial-gradient(1.5px 1.5px at 190px 150px, #ffe, transparent),
      radial-gradient(1px 1px at 60px 110px, #9ff, transparent); opacity: 0.8; }
    body::after { background-size: 370px 370px; animation-duration: 60s; background-image:
      radial-gradient(2px 2px at 50px 300px, #fff, transparent), radial-gradient(1.5px 1.5px at 300px 60px, #ffd, transparent),
      radial-gradient(1.5px 1.5px at 210px 230px, #cff, transparent); }
    @keyframes cyd-stars { from { transform: translateY(0); } to { transform: translateY(100vh); } }
    .cyd-scanner { position: fixed; right: 18px; top: 14px; width: 96px; height: 40px; z-index: 10; pointer-events: none; }
    @media (max-width: 600px) { .cyd-scanner { display: none; } }
    @media (prefers-reduced-motion: reduce) { body::before, body::after { animation: none; } .cyd-scanner * { animation: none !important; } }
  `;

  // A little radar scanner in the corner, like the clock's own
  const SCANNER = `<svg class="cyd-scanner" viewBox="0 0 96 40" xmlns="http://www.w3.org/2000/svg">
    <style>.b{animation:cyd-blip 3s ease-in-out infinite}.b2{animation-delay:1s}.b3{animation-delay:2s}
    @keyframes cyd-blip{0%,100%{opacity:.25}50%{opacity:1}}</style>
    <ellipse cx="48" cy="20" rx="46" ry="18" fill="rgba(0,20,30,.6)" stroke="${CYAN}" stroke-width="1"/>
    <ellipse cx="48" cy="20" rx="23" ry="9" fill="none" stroke="${CYAN}" stroke-width="0.6" opacity="0.6"/>
    <line x1="2" y1="20" x2="94" y2="20" stroke="${CYAN}" stroke-width="0.5" opacity="0.5"/>
    <line x1="48" y1="2" x2="48" y2="38" stroke="${CYAN}" stroke-width="0.5" opacity="0.5"/>
    <g class="b"><line x1="30" y1="24" x2="30" y2="15" stroke="${YELLOW}"/><rect x="28" y="13" width="4" height="2" fill="${YELLOW}"/></g>
    <g class="b b2"><line x1="66" y1="17" x2="66" y2="25" stroke="${RED}"/><rect x="64" y="25" width="4" height="2" fill="${RED}"/></g>
    <g class="b b3"><line x1="55" y1="29" x2="55" y2="23" stroke="#fff"/><rect x="53" y="21" width="4" height="2" fill="#fff"/></g>
  </svg>`;

  const add = (root, css) => {
    if ([...root.children].some((c) => c.dataset && c.dataset.cyd)) return;
    const s = document.createElement("style");
    s.dataset.cyd = "1";
    s.textContent = css;
    root.appendChild(s);
  };
  // Lit puts each component's own styles in adoptedStyleSheets, which win over <style> tags in
  // the same root, so ours go there too, after them
  let sheet = null;
  try {
    sheet = new CSSStyleSheet();
    sheet.replaceSync(INNER);
  } catch (e) {
    sheet = null;
  }
  const addInner = (sr) => {
    if (sheet && "adoptedStyleSheets" in sr) {
      if (!sr.adoptedStyleSheets.includes(sheet)) sr.adoptedStyleSheets = [...sr.adoptedStyleSheets, sheet];
    } else {
      add(sr, INNER);
    }
  };

  // Walk every shadow root (they appear as the page renders) and give each the style sheet
  const seen = new WeakSet();
  const visit = (root) => {
    if (!root || !root.querySelectorAll) return;
    for (const el of root.querySelectorAll("*")) {
      const sr = el.shadowRoot;
      if (sr && !seen.has(sr)) {
        seen.add(sr);
        addInner(sr);
        new MutationObserver(() => visit(sr)).observe(sr, { childList: true, subtree: true });
      }
      if (sr) {
        addInner(sr);  // a component may reset its sheets when it first renders
        visit(sr);
      }
    }
  };

  const start = () => {
    add(document.head, OUTER);
    if (!document.querySelector(".cyd-scanner")) document.body.insertAdjacentHTML("beforeend", SCANNER);
    const app = document.querySelector("esp-app");
    if (app) app.scheme = "dark";  // the theme is dark only
    visit(document);
  };
  new MutationObserver(() => visit(document)).observe(document.documentElement, { childList: true, subtree: true });
  if (document.readyState === "loading") document.addEventListener("DOMContentLoaded", start);
  else start();
  // the app sets itself up after this script, so look again a few times while it settles
  let n = 0;
  const t = setInterval(() => {
    start();
    if (++n > 20) clearInterval(t);
  }, 250);
})();
