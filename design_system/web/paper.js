/* paper.js - charts of the project pages: drawn as SVG at the width of the column, so the 12 px labels stay 12 px on every screen.
   A chart is <div class="chart" data-chart='{...}'>; every chart has its numbers in a table under it, which also works without script. */
(function () {
  "use strict";
  var NS = "http://www.w3.org/2000/svg", tip = null;
  function el(p, n, a, t) { var e = document.createElementNS(NS, n); for (var k in a) e.setAttribute(k, a[k]); if (t != null) e.textContent = t; p.appendChild(e); return e; }
  function num(v, d) { return (v < 0 ? "\u2212" : "") + Math.abs(v).toFixed(d); }
  function ticks(a, b, n) { var s = Math.pow(10, Math.floor(Math.log10((b - a) / n))), q = (b - a) / n / s; s *= q > 5 ? 10 : q > 2 ? 5 : q > 1 ? 2 : 1; var o = []; for (var v = Math.ceil(a / s - 1e-9) * s; v <= b + 1e-9; v += s) o.push(Math.abs(v) < 1e-9 ? 0 : v); return { v: o, d: Math.max(0, -Math.floor(Math.log10(s) + 1e-9)) }; }
  function showTip(box, x, y, rows, head) {
    if (!tip) { tip = document.createElement("div"); tip.className = "c-tip"; tip.setAttribute("role", "status"); }
    if (tip.parentNode !== box) box.appendChild(tip); tip.textContent = "";
    var h = document.createElement("b"); h.textContent = head; tip.appendChild(h);
    rows.forEach(function (r) { var d = document.createElement("div"), i = document.createElement("i"); i.className = r[2] || ""; d.appendChild(i); d.appendChild(document.createTextNode(r[0] + " " + r[1])); tip.appendChild(d); });
    tip.style.display = "block"; var w = tip.offsetWidth, W = box.clientWidth; tip.style.left = Math.max(0, Math.min(W - w, x + 14 + w > W ? x - w - 14 : x + 14)) + "px"; tip.style.top = Math.max(0, y - tip.offsetHeight - 10) + "px";
  }
  function hide() { if (tip) tip.style.display = "none"; }
  function lines(box, C, svg, W) {
    var H = W < 560 ? 300 : C.h || 380, m = { l: 50, r: 14, t: 22, b: 44 }, X = C.x, Y = C.y, pw = W - m.l - m.r, ph = H - m.t - m.b;
    svg.setAttribute("viewBox", "0 0 " + W + " " + H); svg.setAttribute("height", H);
    var fx = function (v) { return m.l + (v - X[0]) / (X[1] - X[0]) * pw; }, fy = function (v) { return m.t + (v - Y[0]) / (Y[1] - Y[0]) * ph; };      /* Y = [value at the top, value at the bottom] */
    (C.bands || []).forEach(function (b) { el(svg, "rect", { x: fx(b[0]), y: m.t, width: fx(b[1]) - fx(b[0]), height: ph, "class": "band" }); if (fx(b[1]) - fx(b[0]) > b[2].length * 7.4) el(svg, "text", { x: (fx(b[0]) + fx(b[1])) / 2, y: m.t - 7, "text-anchor": "middle", "class": "lab" }, b[2]); });
    var ty = ticks(Math.min(Y[0], Y[1]), Math.max(Y[0], Y[1]), W < 560 ? 4 : 6), tx = ticks(X[0], X[1], W < 560 ? 4 : 9);
    ty.v.forEach(function (v) { el(svg, "line", { x1: m.l, x2: W - m.r, y1: fy(v), y2: fy(v), "class": v === 0 ? "axis" : "grid" }); el(svg, "text", { x: m.l - 8, y: fy(v) + 4, "text-anchor": "end", "class": "lab" }, num(v, ty.d)); });
    tx.v.forEach(function (v) { el(svg, "text", { x: fx(v), y: H - m.b + 18, "text-anchor": "middle", "class": "lab" }, num(v, tx.d)); });
    el(svg, "text", { x: m.l + pw / 2, y: H - 6, "text-anchor": "middle", "class": "lab" }, C.xl);
    C.s.forEach(function (s) { var d = ""; s.p.forEach(function (p, i) { if (p[1] == null) return; d += (d === "" || s.p[i - 1][1] == null ? "M" : "L") + fx(p[0]).toFixed(1) + " " + fy(p[1]).toFixed(1); }); el(svg, "path", { d: d, "class": "ln " + s.c }); if (s.dots) s.p.forEach(function (p) { el(svg, "circle", { cx: fx(p[0]), cy: fy(p[1]), r: 4.5, "class": "dot " + s.c }); }); });
    var cr = el(svg, "line", { y1: m.t, y2: m.t + ph, "class": "cross", visibility: "hidden" }), hit = el(svg, "rect", { x: m.l, y: m.t, width: pw, height: ph, fill: "transparent" });
    function move(e) {
      var r = svg.getBoundingClientRect(), v = X[0] + (e.clientX - r.left - m.l) / pw * (X[1] - X[0]), q = C.s[0].p, b = 0; q.forEach(function (p, i) { if (Math.abs(p[0] - v) < Math.abs(q[b][0] - v)) b = i; });
      var xx = q[b][0]; cr.setAttribute("x1", fx(xx)); cr.setAttribute("x2", fx(xx)); cr.setAttribute("visibility", "visible");
      showTip(box, fx(xx), e.clientY - r.top, C.s.map(function (s) { var p = s.p.filter(function (p) { return Math.abs(p[0] - xx) < 1e-6; })[0]; return p && p[1] != null ? [s.n, num(p[1], (C.d == null ? 3 : C.d)), s.c] : null; }).filter(Boolean), C.xn + " " + num(xx, C.xd == null ? 2 : C.xd) + (C.xu || ""));
    }
    hit.addEventListener("pointermove", move); hit.addEventListener("pointerdown", move); hit.addEventListener("pointerleave", function () { cr.setAttribute("visibility", "hidden"); hide(); });
  }
  function bars(box, C, svg, W) {
    var n = C.s.length, bh = 12, gap = 2, rowH = n * (bh + gap) + 16, narrow = W < 560, lw = narrow ? 0 : Math.min(W * .34, C.lw || 250), top = 8, H = top + C.r.length * (rowH + (narrow ? 18 : 0)) + 30, m = { l: lw + 10, r: 62 }, X = C.x;
    svg.setAttribute("viewBox", "0 0 " + W + " " + H); svg.setAttribute("height", H);
    var pad = X[0] < 0 ? 52 : 0, fx = function (v) { return m.l + pad + (v - X[0]) / (X[1] - X[0]) * (W - m.l - m.r - pad); }, tx = ticks(X[0], X[1], narrow ? 3 : 6);
    tx.v.forEach(function (v) {
      if (narrow) C.r.forEach(function (r, i) { var q = top + i * (rowH + 18) + 24; el(svg, "line", { x1: fx(v), x2: fx(v), y1: q, y2: i === C.r.length - 1 ? H - 26 : q + n * (bh + gap) + 2, "class": v === 0 ? "axis" : "grid" }); });   /* on a phone the names stand above the bars: the lines stop there */
      else el(svg, "line", { x1: fx(v), x2: fx(v), y1: top, y2: H - 26, "class": v === 0 ? "axis" : "grid" });
      el(svg, "text", { x: fx(v), y: H - 8, "text-anchor": "middle", "class": "lab" }, num(v, tx.d)); });
    C.r.forEach(function (r, i) {
      var y = top + i * (rowH + (narrow ? 18 : 0)) + 8; if (narrow) { el(svg, "text", { x: 0, y: y + 8, "class": "lab ink" }, r[0]); y += 18; } else el(svg, "text", { x: 0, y: y + n * (bh + gap) / 2 + 3, "class": "lab ink" }, r[0]);
      C.s.forEach(function (s, j) {
        var v = r[1][j]; if (v == null) return; var a = fx(Math.min(0, v)), b = fx(Math.max(0, v)), w = Math.max(b - a, 1), yy = y + j * (bh + gap), rr = Math.min(4, w), d = v >= 0 ? "M" + a + " " + yy + "h" + (w - rr) + "q" + rr + " 0 " + rr + " " + rr + "v" + (bh - 2 * rr) + "q0 " + rr + " " + -rr + " " + rr + "h" + -(w - rr) + "z" : "M" + b + " " + yy + "h" + -(w - rr) + "q" + -rr + " 0 " + -rr + " " + rr + "v" + (bh - 2 * rr) + "q0 " + rr + " " + rr + " " + rr + "h" + (w - rr) + "z";
        el(svg, "path", { d: d, "class": "bar " + s.c }); el(svg, "text", { x: v >= 0 ? b + 6 : a - 6, y: yy + bh - 2, "text-anchor": v >= 0 ? "start" : "end", "class": "lab" }, num(v, (C.d == null ? 3 : C.d)));
      });
      var hit = el(svg, "rect", { x: 0, y: y - 6, width: W, height: rowH, fill: "transparent" });
      function mv(e) { var q = svg.getBoundingClientRect(); showTip(box, e.clientX - q.left, e.clientY - q.top, C.s.map(function (s, j) { return r[1][j] == null ? null : [s.n, num(r[1][j], (C.d == null ? 3 : C.d)), s.c]; }).filter(Boolean), r[2] || r[0]); }
      hit.addEventListener("pointermove", mv); hit.addEventListener("pointerdown", mv); hit.addEventListener("pointerleave", hide);
    });
  }
  document.querySelectorAll(".chart").forEach(function (box) {
    var C = JSON.parse(box.dataset.chart), w0 = 0;
    function go() { var W = Math.round(box.clientWidth); if (!W || W === w0) return; w0 = W; var o = box.querySelector("svg"); if (o) o.remove(); var svg = document.createElementNS(NS, "svg"); svg.setAttribute("role", "img"); svg.setAttribute("aria-label", C.alt); svg.setAttribute("width", "100%"); box.insertBefore(svg, box.firstChild); (C.t === "bars" ? bars : lines)(box, C, svg, W); }
    go(); if ("ResizeObserver" in window) new ResizeObserver(go).observe(box);
  });
  /* contents list: mark the section being read */
  var links = [].slice.call(document.querySelectorAll(".paper-nav a[href^='#']")), heads = links.map(function (a) { return document.getElementById(a.getAttribute("href").slice(1)); });
  function spy() { var k = 0; heads.forEach(function (h, i) { if (h && h.getBoundingClientRect().top < 140) k = i; }); links.forEach(function (a, i) { if (i === k) a.setAttribute("aria-current", "true"); else a.removeAttribute("aria-current"); }); }
  if (links.length) { window.addEventListener("scroll", spy, { passive: true }); spy(); }
})();
