/* 4D CASE website - plain JavaScript, no library, works from file:// */
(function () {
  "use strict";
  var $ = function (s, r) { return (r || document).querySelector(s); };
  var $$ = function (s, r) { return Array.prototype.slice.call((r || document).querySelectorAll(s)); };
  var still = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
  document.documentElement.classList.add("js");

  /* palette, kept like 13studio.co */
  var pal = null; try { pal = localStorage.getItem("4dcase-palette"); } catch (e) {}
  function setPal(p) {
    if (p === "mono-dark" || !p) document.documentElement.removeAttribute("data-palette"); else document.documentElement.setAttribute("data-palette", p);
    $$(".swatches button").forEach(function (b) { b.setAttribute("aria-pressed", String(b.dataset.pal === (p || "mono-dark"))); });
    var n = $("#palname"); if (n) n.textContent = (p || "mono-dark").replace("-", " ");
    try { localStorage.setItem("4dcase-palette", p || "mono-dark"); } catch (e) {}
  }
  setPal(pal);
  $$(".swatches button").forEach(function (b) { b.addEventListener("click", function () { setPal(b.dataset.pal); }); });

  /* top bar and drawer */
  var bar = $(".bar");
  function onScroll() { if (bar) bar.classList.toggle("solid", window.scrollY > 40); }
  window.addEventListener("scroll", onScroll, { passive: true }); onScroll();
  var dr = $("#drawer"), scrim = $(".scrim"), mb = $(".menu-b"), last = null;
  function openDr(o) {
    if (!dr) return;
    dr.classList.toggle("open", o); scrim.classList.toggle("open", o); mb.setAttribute("aria-expanded", String(o)); dr.setAttribute("aria-hidden", String(!o));
    if (o) { last = document.activeElement; setTimeout(function () { $(".dr-x").focus(); }, 30); } else if (last) last.focus();
  }
  if (mb) mb.addEventListener("click", function () { openDr(true); });
  if (scrim) scrim.addEventListener("click", function () { openDr(false); });
  $$(".dr-x, .dr-links a").forEach(function (a) { a.addEventListener("click", function () { openDr(false); }); });
  document.addEventListener("keydown", function (e) { if (e.key === "Escape" && dr && dr.classList.contains("open")) openDr(false); });

  /* a film shows at most ~65 percent of the window: windows under 1900 device pixels get the 1280 encodes and posters, which stay sharp there */
  var SMALL = window.innerWidth * Math.min(window.devicePixelRatio || 1, 2) < 1900;
  // phones: 1280 x 720 at 60 fps; AV1 (WebM) where the device decodes it in hardware, H.264 elsewhere
  var AV1 = false;
  try { navigator.mediaCapabilities.decodingInfo({ type: "file", video: { contentType: 'video/webm; codecs="av01.0.08M.08"', width: 1280, height: 720, bitrate: 1500000, framerate: 60 } })
    .then(function (r) { AV1 = r.supported && r.powerEfficient; }, function () {}); } catch (e) {}
  function V(u) { return SMALL ? u.replace(/\.mp4$/, AV1 ? "-1280.webm" : "-1280.mp4") : u; }
  function PO(u) { return SMALL ? u.replace(/\.(webp|jpg)$/, "-1280.webp") : u.replace(/\.jpg$/, ".webp"); }
  /* posters wait until their film is near the viewport (browsers fetch every poster at once otherwise) */
  var pio = "IntersectionObserver" in window ? new IntersectionObserver(function (es) {
    es.forEach(function (e) { if (e.isIntersecting) { e.target.poster = PO(e.target.dataset.poster); pio.unobserve(e.target); } });
  }, { rootMargin: "800px 0px" }) : null;
  $$("video").forEach(function (v) {
    if (v.dataset.poster) { if (pio) pio.observe(v); else v.poster = PO(v.dataset.poster); }
    var s = v.getAttribute("src"); if (s && SMALL) v.src = V(s);
  });

  /* sliders: --v is the passed part of the line, painted dark amber in site.css */
  function fill(r) { r.style.setProperty("--v", (r.value - r.min) / ((r.max - r.min) || 1)); }
  $$("input[type=range]").forEach(function (r) { fill(r); r.addEventListener("input", function () { fill(r); }); });

  /* drag-to-turn, 0.0.5: frames are painted on one canvas and never swapped in the page.
     A frame is loaded and fully decoded before it is painted over the last one, so there is no moment without a picture: nothing can blink.
     Frames load only near the viewport, spread evenly first (every 8th, 4th, 2nd, then all), so an early drag moves in even steps.
     data-wrap="0" makes a sequence with two ends (the engine coming apart) instead of a ring. */
  function Turn(el) {
    var img = $("img", el), n = +el.dataset.n || 120, step = +el.dataset.step || 6, way = +el.dataset.way || 1, wrap = el.dataset.wrap !== "0";
    var meter = el.dataset.meter ? $(el.dataset.meter) : null, base = el.dataset.turn, sets = (el.dataset.sets || "2560").split(",").map(Number);
    var cv = document.createElement("canvas"), cx = cv.getContext("2d", { alpha: false }), self = this;
    var pos = 0, goal = 0, vel = 0, raf = 0, x0 = null, g0 = 0, lastX = 0, lastT = 0, near = false, gen = 0, set = null, busyDecode = false, want = -1, shown = null;
    cv.setAttribute("aria-hidden", "true"); el.insertBefore(cv, img.nextSibling); this.onmove = null;
    function pad(k) { return (k < 10 ? "0" : "") + k; }
    function idx(p) { var k = Math.round(p); return wrap ? ((k % n) + n) % n : Math.max(0, Math.min(n - 1, k)); }
    function pick() {
      var r = el.getBoundingClientRect(), w = Math.max(r.width, el.dataset.cover ? r.height * 16 / 9 : 0) * Math.min(window.devicePixelRatio || 1, 3);
      for (var j = 0; j < sets.length; j++) if (sets[j] >= w * .98) return sets[j];
      return sets[sets.length - 1];
    }
    function best(s, k) {
      for (var d = 0; d <= n; d++) { var a = wrap ? (k + d) % n : k + d, b = wrap ? ((k - d) % n + n) % n : k - d; if (s.ok[a]) return a; if (s.ok[b]) return b; }
      return -1;
    }
    function paint(s, k) {
      var im = s.im[k];
      if (cv.width !== im.naturalWidth || cv.height !== im.naturalHeight) { cv.width = im.naturalWidth; cv.height = im.naturalHeight; }
      cx.drawImage(im, 0, 0); shown = s.key + "/" + k; el.dataset.frame = k; el.dataset.shown = s.key; if (!el.classList.contains("live")) el.classList.add("live");
    }
    function render() {
      if (!set) return; var s = set, k = best(s, idx(pos)); if (k < 0) return;
      want = k; if (busyDecode || shown === s.key + "/" + k) return;
      busyDecode = true;
      var done = function () { busyDecode = false; if (s === set) paint(s, k); if (s !== set || want !== k) render(); };
      (s.im[k].decode ? s.im[k].decode() : Promise.resolve()).then(done, done);
    }
    function tick() {
      raf = 0; if (x0 === null && Math.abs(vel) > .02) { goal += vel; vel *= .93; } else if (x0 === null) vel = 0;
      if (!wrap) goal = Math.max(0, Math.min(n - 1, goal));
      pos += (goal - pos) * (still ? 1 : .38); if (Math.abs(goal - pos) < .02) pos = goal;
      render(); if (self.onmove) self.onmove(pos / (n - 1)); if (pos !== goal || vel) wake();
    }
    function wake() { if (!raf) raf = requestAnimationFrame(tick); }
    function load() {
      var g = ++gen, w = pick(), s = { key: base + "/" + w, w: w, im: [], ok: {}, loaded: 0 }, q = [], seen = {}, busy = 0, c = idx(goal);
      [8, 4, 2, 1].forEach(function (st) { for (var d = 0; d < n; d += st) { var k = (c + d) % n; if (!seen[k]) { seen[k] = 1; q.push(k); } } });
      function pump() {
        while (busy < 6 && q.length && g === gen) (function (k) {
          var im = new Image(); busy++; im.decoding = "async";
          im.onload = im.onerror = function () {
            busy--; if (g !== gen) return; if (im.naturalWidth) { s.im[k] = im; s.ok[k] = true; } s.loaded++;
            if (meter) meter.style.setProperty("--p", (s.loaded / n).toFixed(3));
            if (s.loaded === 1) set = s;          /* the old set stays on the canvas until here */
            if (s.loaded === n) el.classList.add("full"); render(); pump();
          };
          im.src = s.key + "/" + pad(k) + ".webp";
        })(q.shift());
      }
      self.w = w; pump();
    }
    this.set = function (b, alt) { base = b; img.alt = alt || img.alt; if (near) load(); };
    this.to = function (p) { vel = 0; goal = p * (n - 1); wake(); };
    el.addEventListener("pointerdown", function (e) { if (e.button) return; x0 = lastX = e.clientX; lastT = e.timeStamp; goal = pos; g0 = goal; vel = 0; el.classList.add("drag"); try { el.setPointerCapture(e.pointerId); } catch (x) {} });
    el.addEventListener("pointermove", function (e) {
      if (x0 === null) return; goal = g0 + (wrap ? way * (x0 - e.clientX) : (e.clientX - x0)) / step;
      var dt = Math.max(1, e.timeStamp - lastT); vel = .6 * vel + .4 * (wrap ? way * (lastX - e.clientX) : e.clientX - lastX) / step / dt * 16; lastX = e.clientX; lastT = e.timeStamp; wake();
    });
    function up(e) { if (x0 === null) return; x0 = null; if (still || e.timeStamp - lastT > 90) vel = 0; vel = Math.max(-3, Math.min(3, vel)); el.classList.remove("drag"); wake(); }
    el.addEventListener("pointerup", up); el.addEventListener("pointercancel", up);
    el.addEventListener("keydown", function (e) { if (e.key === "ArrowLeft" || e.key === "ArrowRight") { vel = 0; goal = Math.round(goal) + (e.key === "ArrowRight" ? 1 : -1) * way; wake(); e.preventDefault(); } });
    var rz = null; window.addEventListener("resize", function () { clearTimeout(rz); rz = setTimeout(function () { if (near && pick() > self.w) load(); }, 400); });
    if ("IntersectionObserver" in window) new IntersectionObserver(function (es) { if (es[0].isIntersecting && !near) { near = true; load(); } }, { rootMargin: "700px 0px" }).observe(el);
    else { near = true; load(); }
  }
  var heroEl = $("#heroturn"), hero = heroEl ? new Turn(heroEl) : null;
  var heroSec = $(".hero");
  if (heroSec) requestAnimationFrame(function () { heroSec.classList.add("ready"); });
  /* the car stays still until someone drags it */
  /* the video tool: start, pause and a timeline to drag. A build film rests on its last frame; a flow film (data-loop) runs while it is seen, until someone takes the timeline or pauses it */
  function mmss(t) { t = Math.max(0, Math.round(t)); return Math.floor(t / 60) + ":" + (t % 60 < 10 ? "0" : "") + t % 60; }
  function Film(box) {
    var film = $("video", box), seek = $(".seek", box), out = $(".pct", box), playB = $(".play", box), loop = film.hasAttribute("data-loop"), first = null, next = null;      // first: share of the film asked for before its length is known; next: the time to go to when the running seek ends
    function upd() { if (!film.duration) return; out.textContent = mmss(film.currentTime) + " / " + mmss(film.duration); seek.setAttribute("aria-valuetext", mmss(film.currentTime) + " of " + mmss(film.duration)); }
    function handle() { seek.value = Math.round(film.currentTime * 20); fill(seek); upd(); }
    function load() { if (!film.getAttribute("src")) { film.preload = "metadata"; film.src = V(film.dataset.src); } else if (film.preload === "none") film.preload = "metadata"; }
    function meta() { seek.max = Math.floor(film.duration * 20); if (first !== null) film.currentTime = first * film.duration; else if (!loop) film.currentTime = film.duration - .05; first = null; handle(); }
    if (film.readyState > 0) meta(); film.addEventListener("loadedmetadata", meta);
    film.addEventListener("seeked", function () { if (next !== null) { var t = next; next = null; film.currentTime = t; return; } if (!seek.dataset.busy) handle(); upd(); }); /* a server without byte ranges sends the film back to 0: the handle goes with it */
    function run() { if (!film.paused) { if (!seek.dataset.busy) handle(); requestAnimationFrame(run); } }
    film.addEventListener("play", function () { playB.setAttribute("aria-pressed", "true"); run(); });
    film.addEventListener("pause", function () { playB.setAttribute("aria-pressed", "false"); });
    function hold() { film.dataset.held = "1"; film.pause(); }
    seek.addEventListener("pointerdown", function () { seek.dataset.busy = "1"; hold(); });
    ["pointerup", "pointercancel", "change", "blur"].forEach(function (e) { seek.addEventListener(e, function () { delete seek.dataset.busy; }); });
    seek.addEventListener("input", function () {
      load(); hold(); if (!film.duration) { first = seek.value / seek.max; return; }
      var t = seek.value / 20; if (film.seeking) next = t; else film.currentTime = t; out.textContent = mmss(t) + " / " + mmss(film.duration);
    });
    function toggle() {
      load(); if (film.paused) { delete film.dataset.held; if (film.duration && film.currentTime >= film.duration - .2) film.currentTime = 0; film.play().catch(function () {}); } else hold();
    }
    playB.addEventListener("click", toggle); film.addEventListener("click", toggle);
    if ("IntersectionObserver" in window) new IntersectionObserver(function (es, o) { if (es[0].isIntersecting) { load(); o.disconnect(); } }, { rootMargin: "400px 0px" }).observe(film); else load();
  }
  $$(".film-box").forEach(function (b) { if ($("video", b)) Film(b); });
  /* a film on YouTube: the player comes with the click, not before. A page opened from the disk has no address and YouTube refuses to play there: the link opens YouTube then */
  function Tube(a) {
    a.addEventListener("click", function (e) {
      if (!a.dataset.yt) { e.preventDefault(); return; }      /* not on YouTube yet: only the still */
      if (e.ctrlKey || e.metaKey || e.shiftKey || !/^http/.test(location.protocol)) return; e.preventDefault();
      var f = document.createElement("iframe"); f.className = "yt-f"; f.title = a.dataset.label; f.allow = "autoplay; encrypted-media; fullscreen; picture-in-picture"; f.allowFullscreen = true; f.referrerPolicy = "strict-origin-when-cross-origin";
      f.src = "https://www.youtube-nocookie.com/embed/" + a.dataset.yt + "?autoplay=1&rel=0&playsinline=1"; a.hidden = true; a.parentNode.insertBefore(f, a); f.focus();
    });
  }
  $$(".ytv").forEach(Tube);
  /* a strip of thumbnails changes the film in its box. Every film comes from YouTube; one without an address yet shows its still */
  function tubeTo(box, b, name) {
    var a = $(".ytv", box), f = $(".yt-f", box), y = b.dataset.yt || "", im = $("img", a); if (f) f.parentNode.removeChild(f);
    a.hidden = false; a.dataset.yt = y; a.dataset.label = name; a.classList.toggle("wait", !y);
    if (y) { a.href = "https://youtu.be/" + y; a.setAttribute("aria-label", "Play the film from YouTube: " + name); } else { a.removeAttribute("href"); a.setAttribute("aria-label", name + ", film follows on YouTube"); }
    $(".yt-n", a).textContent = y ? "Plays from YouTube" : "Film follows on YouTube"; im.removeAttribute("srcset"); im.src = PO(b.dataset.poster);
  }
  $$(".turn").forEach(function (t) { if (!t.id) new Turn(t); });

  /* galleries: one big picture and a line of thumbnails. The next picture is decoded before it is shown, so nothing blinks */
  $$(".gal[data-gal]").forEach(function (g) {
    var D = JSON.parse(g.dataset.gal), big = $(".g-big", g), img = $("img", big), cap = $(".g-cap", g), th = $$(".g-line a", g), look = D.looks[0] || "", at = Math.max(0, th.findIndex(function (a) { return a.hasAttribute("aria-current"); })), job = 0;
    function show() {
      var a = th[at], u = a.dataset.b + look, me = ++job, im = new Image();
      th.forEach(function (x, i) { if (i === at) x.setAttribute("aria-current", "true"); else x.removeAttribute("aria-current"); });
      cap.innerHTML = "<b>" + a.dataset.n + "</b> " + a.dataset.t; big.href = u + ".webp";
      im.sizes = img.sizes; im.srcset = D.w.map(function (w) { return u + "-" + w + ".webp " + w + "w"; }).concat([u + ".webp " + D.full + "w"]).join(", "); im.src = u + ".webp";
      im.decode().then(function () { if (me === job) { img.srcset = im.srcset; img.src = im.src; img.alt = D.alt + ", " + cap.firstChild.textContent; } }, function () {});
    }
    th.forEach(function (a, i) {
      a.addEventListener("click", function (e) { if (e.ctrlKey || e.metaKey || e.shiftKey) return; e.preventDefault(); at = i; show(); });
      a.addEventListener("keydown", function (e) { var d = e.key === "ArrowRight" ? 1 : e.key === "ArrowLeft" ? -1 : 0; if (d) { e.preventDefault(); at = (i + d + th.length) % th.length; th[at].focus(); show(); } });
    });
    $$("[data-look]", g).forEach(function (b) { b.addEventListener("click", function () { look = b.dataset.look; $$("[data-look]", g).forEach(function (x) { x.setAttribute("aria-pressed", String(x === b)); }); th.forEach(function (a) { $("img", a).src = a.dataset.b + look + "-320.webp"; a.href = a.dataset.b + look + ".webp"; }); show(); }); });
  });
  var zt = $("#zturn"); if (zt) new Turn(zt);

  /* the engine comes apart: a slider and a drag move the same sequence */
  var ap = $("#apart");
  if (ap) {
    var at = new Turn(ap), ar = $("#apart-r");
    at.onmove = function (p) { if (document.activeElement !== ar || ap.classList.contains("drag")) ar.value = Math.round(p * 1000); fill(ar); ar.setAttribute("aria-valuetext", Math.round(p * 100) + " percent apart"); };
    ar.addEventListener("input", function () { at.to(ar.value / 1000); });
  }

  /* social icons open in a window of their own; without script or on a phone the link opens a new tab */
  $$(".social a").forEach(function (a) {
    a.addEventListener("click", function (e) {
      if (e.ctrlKey || e.metaKey || e.shiftKey || window.innerWidth < 760) return;
      var w = Math.min(1240, screen.availWidth - 80), h = Math.min(860, screen.availHeight - 80);
      e.preventDefault(); window.open(a.href, "_blank", "popup=yes,noopener,noreferrer,width=" + w + ",height=" + h + ",left=" + Math.round((screen.availWidth - w) / 2) + ",top=" + Math.round((screen.availHeight - h) / 2));
    });
  });

  $$(".fgal").forEach(function (g) {
    var cap = $(".g-cap", g), bs = $$(".g-line button", g);
    bs.forEach(function (b) {
      b.addEventListener("click", function () {
        bs.forEach(function (x) { x.setAttribute("aria-pressed", String(x === b)); });
        cap.innerHTML = "<b>" + b.dataset.n + "</b> " + b.dataset.t; tubeTo(g, b, b.dataset.n);
      });
    });
  });
  /* looping films play only while seen; one switch pauses them all */
  var loops = $$("video[data-loop]"), paused = still;
  var io = "IntersectionObserver" in window ? new IntersectionObserver(function (es) {
    es.forEach(function (e) { var v = e.target; if (e.isIntersecting && !paused && !v.dataset.held) { if (v.preload === "none") v.preload = "auto"; v.play().catch(function () {}); } else v.pause(); });
  }, { threshold: .25 }) : null;
  loops.forEach(function (v) { if (io) io.observe(v); });
  $$("[data-loops-toggle]").forEach(function (b) {
    b.textContent = paused ? "Play loops" : "Pause loops";
    b.addEventListener("click", function () {
      paused = !paused; $$("[data-loops-toggle]").forEach(function (x) { x.textContent = paused ? "Play loops" : "Pause loops"; });
      loops.forEach(function (v) { if (paused) v.pause(); else { var r = v.getBoundingClientRect(); if (r.bottom > 0 && r.top < innerHeight && !v.dataset.held) v.play().catch(function () {}); } });
    });
  });

  /* studios: one turntable per room; a new one keeps the angle */
  var rEl = $("#rturn"), rturn = rEl ? new Turn(rEl) : null, rooms = $$(".rooms-line [data-room]");
  rooms.forEach(function (b) {
    b.addEventListener("click", function () {
      var n = b.dataset.name, name = "LMP-012 in the " + n;
      rooms.forEach(function (x) { x.setAttribute("aria-pressed", String(x === b)); });
      $(".room-cap").innerHTML = "<b>" + n + "</b> " + b.dataset.t;
      rEl.setAttribute("aria-label", name + ". Drag, or use the arrow keys, to turn it.");
      rturn.set(b.dataset.turn, name);
    });
  });

  /* copy the install line */
  var cp = $("#copy");
  if (cp) cp.addEventListener("click", function () {
    var t = $("#cmd").textContent;
    (navigator.clipboard ? navigator.clipboard.writeText(t) : Promise.reject()).then(function () { cp.textContent = "Copied"; }, function () {
      var r = document.createRange(); r.selectNodeContents($("#cmd")); var s = getSelection(); s.removeAllRanges(); s.addRange(r); cp.textContent = "Selected";
    });
    setTimeout(function () { cp.textContent = "Copy"; }, 1800);
  });

  /* the one reveal */
  var rv = $$(".rv");
  if (!still && "IntersectionObserver" in window) {
    var ro = new IntersectionObserver(function (es) { es.forEach(function (e) { if (e.isIntersecting) { e.target.classList.add("in"); ro.unobserve(e.target); } }); }, { rootMargin: "0px 0px -8% 0px" });
    rv.forEach(function (x) { ro.observe(x); });
  } else rv.forEach(function (x) { x.classList.add("in"); });
})();
