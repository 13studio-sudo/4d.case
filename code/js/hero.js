/* hero.js - the car of the start page. It stands still as one picture until someone drags it (mouse, finger or arrow keys), then it turns through 120 pictures.
   The page never waits for them: they load after everything else, first every 8th, then the rest. A canvas shows only pictures that are ready, so nothing blinks. */
(function () {
  "use strict";
  var el = document.getElementById("herospin"); if (!el) return;
  var n = +el.dataset.n, WAY = +el.dataset.way || 1, cv = document.createElement("canvas"), cx = cv.getContext("2d", { alpha: false }), tall = window.matchMedia(el.dataset.narrow), calm = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
  var set = null, pos = 0, goal = 0, vel = 0, raf = 0, x0 = null, g0 = 0, lastX = 0, lastT = 0, want = -1, shown = "", busy = false, sharp = 0, touched = false, rs = 0;
  cv.setAttribute("aria-hidden", "true"); el.appendChild(cv);
  function mod(k) { return ((k % n) + n) % n; }
  function pick(max) {
    var kind = tall.matches ? "tall" : "wide", W = el.dataset[kind].split(",").map(Number).filter(function (x) { return x <= max; }), r = el.getBoundingClientRect(), w = Math.max(r.width, kind === "wide" ? r.height * 16 / 9 : 0) * Math.min(window.devicePixelRatio || 1, 3) * .96;
    return { kind: kind, w: W.find(function (x) { return x >= w; }) || W[W.length - 1] };
  }
  function url(p, k) { return "img/hero/" + p.kind + "/" + p.w + "/" + ("00" + k).slice(-3) + ".webp"; }
  function load() {
    var p = pick(2560), key = p.kind + p.w; if (set && set.key === key) return;
    var s = { key: key, p: p, im: [], ok: [], q: [] }, c = mod(Math.round(goal)), seen = {};
    [8, 4, 2, 1].forEach(function (st) { for (var d = 0; d < n; d += st) { var k = (c + d) % n; if (!seen[k]) { seen[k] = 1; s.q.push(k); } } });
    set = s; for (var i = 0; i < 6; i++) next(s);
  }
  function next(s) {
    if (s !== set || !s.q.length) return; var k = s.q.shift(), im = new Image(); im.decoding = "async";
    im.onload = function () { s.im[k] = im; s.ok[k] = 1; if (touched) draw(); next(s); }; im.onerror = function () { next(s); }; im.src = url(s.p, k);
  }
  function near(s, k) { for (var d = 0; d <= n / 2; d++) { if (s.ok[mod(k + d)]) return mod(k + d); if (s.ok[mod(k - d)]) return mod(k - d); } return -1; }
  function paint(im, key, k) { if (cv.width !== im.naturalWidth || cv.height !== im.naturalHeight) { cv.width = im.naturalWidth; cv.height = im.naturalHeight; } cx.drawImage(im, 0, 0); shown = key; el.classList.add("live"); el.dataset.frame = k; }
  function draw() {
    if (!set) return; var s = set, k = near(s, Math.round(pos)); if (k < 0) return; want = k; if (busy || shown.split("+")[0] === s.key + "/" + k) return;
    busy = true; var im = s.im[k], done = function () { busy = false; if (s === set) paint(im, s.key + "/" + k, k); if (s !== set || want !== k) draw(); }; (im.decode ? im.decode() : Promise.resolve()).then(done, done);
  }
  function rest() {      // it stands again: on a large screen the same picture once more in full size
    var p = pick(9999), k = mod(Math.round(pos)); if (!set || p.w <= set.p.w || x0 !== null) return; var s = set, im = new Image(), me = ++sharp; im.src = url(p, k);
    im.decode().then(function () { if (me === sharp && s === set && x0 === null && !raf) paint(im, s.key + "/" + k + "+", k); }, function () {});
  }
  function tick() {
    raf = 0; if (x0 === null) { if (Math.abs(vel) > .02) { goal += vel; vel *= .91; } else { vel = 0; goal = Math.round(goal); } }
    pos += (goal - pos) * (calm ? 1 : .38); if (Math.abs(goal - pos) < .02) pos = goal; draw(); if (pos !== goal || vel) wake(); else rest();
  }
  function wake() { sharp++; if (!raf) raf = requestAnimationFrame(tick); }
  function begin() { touched = true; load(); }
  function step() { return Math.max(3, el.getBoundingClientRect().width / 170); }      // a drag over 70 percent of the width is one full turn
  el.addEventListener("pointerdown", function (e) { if (e.button) return; begin(); x0 = lastX = e.clientX; lastT = e.timeStamp; goal = pos; g0 = goal; vel = 0; el.classList.add("drag"); try { el.setPointerCapture(e.pointerId); } catch (x) {} });
  el.addEventListener("pointermove", function (e) {
    if (x0 === null) return; var s = step(), dt = Math.max(1, e.timeStamp - lastT);
    goal = g0 + (x0 - e.clientX) * WAY / s; vel = .6 * vel + .4 * (lastX - e.clientX) * WAY / s / dt * 16; lastX = e.clientX; lastT = e.timeStamp; wake();
  });
  function up(e) { if (x0 === null) return; x0 = null; el.classList.remove("drag"); vel = calm || e.timeStamp - lastT > 90 ? 0 : Math.max(-2, Math.min(2, vel)); wake(); }
  ["pointerup", "pointercancel", "lostpointercapture"].forEach(function (t) { el.addEventListener(t, up); });
  el.addEventListener("dragstart", function (e) { e.preventDefault(); });
  el.addEventListener("keydown", function (e) { var d = e.key === "ArrowRight" ? -3 : e.key === "ArrowLeft" ? 3 : 0; if (!d) return; e.preventDefault(); begin(); goal = Math.round(goal) + d * WAY; wake(); });
  window.addEventListener("resize", function () { clearTimeout(rs); rs = setTimeout(function () { if (!set) return; load(); if (touched) { shown = ""; draw(); } }, 200); });
  function later() { if (navigator.connection && navigator.connection.saveData) return; (window.requestIdleCallback || function (f) { setTimeout(f, 300); })(load, { timeout: 2500 }); }
  if (document.readyState === "complete") later(); else window.addEventListener("load", later);
})();
