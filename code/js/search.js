/* search.js - the search box in the site map. The words of every page are in search-index.js, written by build.py and loaded at the first use.
   A plain script and no fetch, so it also works when a page is opened from a folder. Nothing leaves the browser. */
(function () {
  "use strict";
  var f = document.querySelector(".find"); if (!f) return;
  var q = f.querySelector("input"), box = f.querySelector(".find-r"), say = f.querySelector(".sr"), base = f.dataset.base, state = 0, at = -1, tick;
  function load(then) {
    if (state === 2) return then();
    var s = document.createElement("script"); if (state === 1) return; state = 1;
    s.src = base + "code/js/search-index.js"; s.onload = function () { state = 2; run(); }; s.onerror = function () { state = 0; say.textContent = "The search list did not load."; }; document.head.appendChild(s);
  }
  function fold(t) { return t.toLowerCase().normalize("NFD").replace(/[\u0300-\u036f]/g, ""); }
  function el(n, c, t) { var e = document.createElement(n); if (c) e.className = c; if (t) e.textContent = t; return e; }
  function mark(to, t, w) {      // the text with the found words marked, built from text nodes only
    var l = fold(t), i = 0, hit, k, j; if (l.length !== t.length) { to.textContent = t; return; }
    for (;;) {
      hit = -1; k = ""; w.forEach(function (x) { j = l.indexOf(x, i); if (j >= 0 && (hit < 0 || j < hit || (j === hit && x.length > k.length))) { hit = j; k = x; } });
      if (hit < 0) break; to.appendChild(document.createTextNode(t.slice(i, hit))); to.appendChild(el("mark", "", t.substr(hit, k.length))); i = hit + k.length;
    }
    to.appendChild(document.createTextNode(t.slice(i)));
  }
  function count(t, x) { var n = 0, i = t.indexOf(x); while (i >= 0 && n < 6) { n++; i = t.indexOf(x, i + x.length); } return n; }
  function find(w) {
    var I = window.C4D_SEARCH, o = [];
    I.forEach(function (e) {      // e: address, page, chapter, text
      if (!e.f) e.f = [fold(e[1]), fold(e[2]), fold(e[3])];
      var s = 0, ok = w.every(function (x) { var a = e.f[0].indexOf(x) >= 0, b = e.f[1].indexOf(x) >= 0, c = count(e.f[2], x); s += (a ? 6 : 0) + (b ? 10 : 0) + c; return a || b || c; });
      if (!ok) return;
      if (w.length > 1 && (e.f[1] + " " + e.f[2]).indexOf(w.join(" ")) >= 0) s += 8;
      if (e[2] === e[1]) s += e.f[0] === w.join(" ") ? 40 : 4;
      o.push([s, e]);
    });
    return o.sort(function (a, b) { return b[0] - a[0]; });
  }
  function close() { box.hidden = true; at = -1; q.setAttribute("aria-expanded", "false"); q.removeAttribute("aria-activedescendant"); }
  function run() {
    var w = fold(q.value).split(/\s+/).filter(Boolean); if (!w.length || w.join("").length < 2) { close(); say.textContent = ""; return; }
    if (state !== 2) return load(run);
    var R = find(w); box.textContent = ""; at = -1; q.removeAttribute("aria-activedescendant");
    R.slice(0, 12).forEach(function (r, n) {
      var e = r[1], a = el("a"), i = -1, t = e[3], h = el("strong"), p = el("span", "f-t"); a.href = base + e[0]; a.id = "find-" + n; a.setAttribute("role", "option"); a.tabIndex = -1;
      a.appendChild(el("span", "f-p", e[1])); mark(h, e[2], w); a.appendChild(h);
      w.some(function (x) { i = e.f[2].indexOf(x); return i >= 0; }); i = Math.max(0, i - 50); if (i) i = t.indexOf(" ", i) + 1;
      mark(p, (i ? "\u2026 " : "") + t.substr(i, 150) + (t.length > i + 150 ? " \u2026" : ""), w); a.appendChild(p); box.appendChild(a);
    });
    if (!R.length) box.appendChild(el("p", "", "Nothing found for \u201c" + q.value.trim() + "\u201d."));
    say.textContent = R.length > 12 ? R.length + " results, the best 12 are shown" : R.length + (R.length === 1 ? " result" : " results"); box.hidden = false; box.scrollTop = 0; q.setAttribute("aria-expanded", "true");
  }
  function move(d) {
    var A = box.querySelectorAll("a"); if (box.hidden || !A.length) return;
    if (at >= 0) A[at].removeAttribute("aria-selected"); at = (at + d + A.length + (at < 0 && d < 0 ? 1 : 0)) % A.length; A[at].setAttribute("aria-selected", "true"); q.setAttribute("aria-activedescendant", A[at].id); A[at].scrollIntoView({ block: "nearest" });
  }
  q.addEventListener("focus", function () { load(run); if (q.value) run(); });
  q.addEventListener("input", function () { clearTimeout(tick); tick = setTimeout(run, 80); });
  q.addEventListener("keydown", function (e) { if (e.key === "ArrowDown") { e.preventDefault(); move(1); } else if (e.key === "ArrowUp") { e.preventDefault(); move(-1); } else if (e.key === "Escape") close(); });
  f.addEventListener("submit", function (e) { e.preventDefault(); clearTimeout(tick); run(); var A = box.querySelectorAll("a"); if (A.length && !box.hidden) { var u = A[Math.max(0, at)]; u.click(); } });
  box.addEventListener("click", function (e) { if (e.target.closest("a")) setTimeout(close, 0); });
  document.addEventListener("pointerdown", function (e) { if (!f.contains(e.target)) close(); });
  f.addEventListener("focusout", function (e) { if (e.relatedTarget && !f.contains(e.relatedTarget)) close(); });
})();
