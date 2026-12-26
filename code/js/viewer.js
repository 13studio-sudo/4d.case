/* viewer.js - the live 3D viewer : real 4D CASE models in the page, no library.
   WebGL2. A model is a <script> file (code/models/<k>.js, written by viewer_pack8.py), so it also loads from a folder (file://).
   Modes: metal (the studio light of the renders), zebra (stripes of a light room, read in the mirror direction), clay.
   Drag to turn; hold the middle or right button, or use two fingers, to move; wheel or pinch to zoom, double-click to frame again.
   It draws only while something moves. MIT License, 13STUDIO. */
(function () {
  "use strict";
  var box = document.getElementById("viewer"); if (!box) return;
  var cv = box.querySelector("canvas"), poster = box.querySelector(".v-poster"), go = box.querySelector(".v-load"),
      bar = box.querySelector(".v-bar"), note = box.querySelector(".v-note"), info = document.getElementById("v-info");
  var MODELS = JSON.parse(box.dataset.models), cur = MODELS[0].k, mode = "metal", gl = null, prog = null, mesh = null, cache = {};
  // material table: base colour (linear), metalness, roughness, clear coat - the same names as the Cycles renders
  var MAT = { paint: [.40, .405, .42, .75, .24, 1], accent: [.80, .17, .015, .3, .32, .6], rubber: [.025, .025, .027, 0, .65, 0], rim: [.09, .09, .095, .9, .42, 0],
    alu: [.60, .61, .63, 1, .38, 0], dark: [.06, .06, .065, .8, .45, .3], ti: [.46, .44, .42, 1, .33, 0], hot: [.50, .30, .17, 1, .36, 0], white: [.62, .63, .65, .15, .34, .7],
    steel: [.33, .34, .36, 1, .36, 0], iron: [.16, .145, .135, .7, .55, 0], carbon: [.035, .035, .038, .25, .42, .6], brass: [.50, .36, .16, 1, .34, 0] };
  var ORDER = ["paint", "accent", "rubber", "rim", "alu", "dark", "ti", "hot", "white", "steel", "iron", "carbon", "brass"];

  var VS = "#version 300 es\nlayout(location=0) in vec3 p; layout(location=1) in vec2 o; layout(location=2) in float m;\n" +
    "uniform mat4 VP; uniform vec3 lo, hi; out vec3 wp; out vec3 wn; flat out int mi;\n" +
    "vec3 oct(vec2 e){ vec3 v = vec3(e, 1.0 - abs(e.x) - abs(e.y)); if (v.z < 0.0) v.xy = (1.0 - abs(v.yx)) * sign(v.xy); return normalize(v); }\n" +
    "void main(){ wp = mix(lo, hi, p); wn = oct(o); mi = int(m + .5); gl_Position = VP * vec4(wp, 1.0); }";
  var FS = "#version 300 es\nprecision highp float; in vec3 wp; in vec3 wn; flat in int mi; out vec4 c;\n" +
    "uniform vec3 eye; uniform int mode; uniform vec3 col[13]; uniform vec3 mrc[13];\n" +
    // the light dome of tt5.py: overhead, soft left and right, a little from behind, a dark floor; smooth everywhere, so no flash
    "vec3 env(vec3 d){ float up = pow(max(d.z, 0.0), 5.0) * 2.6; float s = pow(abs(d.x), 3.0) * exp(-9.0 * (d.z - .25) * (d.z - .25)) * .75;\n" +
    "  float b = pow(max(d.y, 0.0), 2.0) * exp(-8.0 * (d.z - .35) * (d.z - .35)) * .55; float fl = smoothstep(0.0, -.25, d.z) * .015; return vec3(up + s + b + .02 + fl) * 1.1; }\n" +
    "vec3 envd(vec3 n){ return vec3(.05 + .42 * pow(max(n.z, 0.0), 1.3) + .16 * (1.0 - abs(n.z)) * (.4 + .6 * abs(n.x))); }\n" +
    "vec3 aces(vec3 x){ return clamp((x * (2.51 * x + .03)) / (x * (2.43 * x + .59) + .14), 0.0, 1.0); }\n" +
    "void main(){ vec3 n = normalize(wn); vec3 v = normalize(eye - wp); float f = dot(n, v); if (!gl_FrontFacing && f < -.2) n = -n; else if (f < .0) n = normalize(n - v * f * 1.02); vec3 r = reflect(-v, n); float nv = max(dot(n, v), 0.0);\n" +
    "  vec3 o;\n" +
    "  if (mode == 1) { float a = atan(r.z, length(r.xy)); float s = sin(a * 15.0); float t = smoothstep(-.18, .18, s);\n" +
    "    o = mix(vec3(.006), vec3(.82), t) * (.35 + .65 * nv) + vec3(.02); c = vec4(pow(o, vec3(1.0 / 2.2)), 1.0); return; }\n" +
    "  if (mode == 2) { vec3 a = vec3(.5, .5, .51); o = a * envd(n) * 1.6 + .06 * pow(1.0 - nv, 3.0) * env(r); }\n" +
    "  else { vec3 a = col[mi]; float me = mrc[mi].x, ro = mrc[mi].y, cc = mrc[mi].z;\n" +
    "    vec3 f0 = mix(vec3(.04), a, me); vec3 fr = f0 + (max(vec3(1.0 - ro), f0) - f0) * pow(1.0 - nv, 5.0);\n" +
    "    vec3 sp = mix(env(r), envd(r) * .9, clamp(ro * 1.6, 0.0, 1.0));\n" +
    "    o = a * (1.0 - me) * envd(n) * .85 + fr * sp;\n" +
    "    float fc = .04 + .96 * pow(1.0 - nv, 5.0); o = o * (1.0 - cc * fc) + cc * fc * env(r);\n" +
    "    vec3 l = normalize(vec3(.3, -.5, 1.0)); vec3 h = normalize(l + v); o += (a * (1.0 - me) * .25 * max(dot(n, l), 0.0)) + f0 * .6 * pow(max(dot(n, h), 0.0), 2.0 / max(ro * ro * ro * ro, .002)) * max(dot(n, l), 0.0); }\n" +
    "  c = vec4(pow(aces(o * .9), vec3(1.0 / 2.2)), 1.0); }";

  function sh(t, s) { var x = gl.createShader(t); gl.shaderSource(x, s); gl.compileShader(x); if (!gl.getShaderParameter(x, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(x)); return x; }
  function init() {
    gl = cv.getContext("webgl2", { antialias: true, alpha: true, premultipliedAlpha: true, powerPreference: "high-performance" });
    if (!gl) { fail("This browser has no WebGL 2, so the live model cannot be shown. The turntables above show the same parts."); return false; }
    prog = gl.createProgram(); gl.attachShader(prog, sh(gl.VERTEX_SHADER, VS)); gl.attachShader(prog, sh(gl.FRAGMENT_SHADER, FS)); gl.linkProgram(prog);
    if (!gl.getProgramParameter(prog, gl.LINK_STATUS)) { fail("The viewer could not start on this graphics card."); return false; }
    gl.useProgram(prog); gl.enable(gl.DEPTH_TEST);
    var c = [], m = []; ORDER.forEach(function (k) { var t = MAT[k]; c.push(t[0], t[1], t[2]); m.push(t[3], t[4], t[5]); });
    gl.uniform3fv(U("col"), c); gl.uniform3fv(U("mrc"), m);
    return true;
  }
  function U(n) { return gl.getUniformLocation(prog, n); }
  function fail(t) { note.textContent = t; box.classList.add("v-fail"); }

  // ---------------------------------------------------------------- model data (base64 in a script file)
  var waits = {};
  function fetchModel(k, done) {
    if (cache[k]) return done(cache[k]);
    var C = (window.C3DM = window.C3DM || {});
    if (waits[k]) { waits[k].push(done); return; } waits[k] = [done];      /* a second press while it loads waits for the same file */
    function ready() {
      var s = atob(C[k]), u = new Uint8Array(s.length); for (var i = 0; i < s.length; i++) u[i] = s.charCodeAt(i);
      delete C[k];
      new Response(new Blob([u]).stream().pipeThrough(new DecompressionStream("gzip"))).arrayBuffer().then(function (b) { open(b); }, function () { delete waits[k]; fail("This browser cannot unpack the model. Please try a newer version."); });
    }
    function open(b) {
      var f = new Float32Array(b, 0, 6), h = new Uint32Array(b, 24, 2), nv = h[0], ni = h[1], o = 32;
      var d = { lo: [f[0], f[1], f[2]], hi: [f[3], f[4], f[5]], nv: nv, ni: ni };
      d.p = new Uint16Array(b, o, nv * 3); o += nv * 6; d.n = new Int16Array(b, o, nv * 2); o += nv * 4; d.m = new Uint8Array(b, o, nv); o += nv; o += (4 - o % 4) % 4;
      d.i = new Uint32Array(b, o, ni); cache[k] = d; var q = waits[k]; delete waits[k]; q.forEach(function (f) { f(d); });
    }
    if (!("DecompressionStream" in window)) { delete waits[k]; fail("This browser cannot unpack the model. Please try a newer version."); return; }
    if (C[k]) return ready();
    var sc = document.createElement("script"); sc.src = (box.dataset.base || "") + "code/models/" + k + ".js"; sc.async = true;
    sc.onload = function () { setTimeout(ready, 0); }; sc.onerror = function () { delete waits[k]; fail("The model file did not load."); };
    document.head.appendChild(sc);
  }
  function upload(d) {
    if (mesh) { gl.deleteVertexArray(mesh.vao); mesh.bufs.forEach(function (x) { gl.deleteBuffer(x); }); }
    var vao = gl.createVertexArray(); gl.bindVertexArray(vao); var bufs = [];
    function attr(loc, data, n, type, norm) { var b = gl.createBuffer(); bufs.push(b); gl.bindBuffer(gl.ARRAY_BUFFER, b); gl.bufferData(gl.ARRAY_BUFFER, data, gl.STATIC_DRAW); gl.enableVertexAttribArray(loc); gl.vertexAttribPointer(loc, n, type, norm, 0, 0); }
    attr(0, d.p, 3, gl.UNSIGNED_SHORT, true); attr(1, d.n, 2, gl.SHORT, true); attr(2, d.m, 1, gl.UNSIGNED_BYTE, false);
    var ib = gl.createBuffer(); bufs.push(ib); gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, ib); gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, d.i, gl.STATIC_DRAW);
    gl.bindVertexArray(null); mesh = { vao: vao, bufs: bufs, n: d.ni, lo: d.lo, hi: d.hi };
    var sz = [d.hi[0] - d.lo[0], d.hi[1] - d.lo[1], d.hi[2] - d.lo[2]]; R = Math.hypot(sz[0], sz[1], sz[2]) / 2;
    home(); draw();
  }

  // ---------------------------------------------------------------- camera: orbit about the part's centre, z up
  var yaw = 0, pitch = 0, dist = 1, R = 1, tgt = [0, 0, 0], vy = 0, vp = 0, raf = 0;
  function home() {
    var m = MODELS.filter(function (x) { return x.k === cur; })[0] || {};
    yaw = (m.yaw != null ? m.yaw : -35) * Math.PI / 180; pitch = (m.pitch != null ? m.pitch : 14) * Math.PI / 180; vy = vp = 0;
    tgt = [(mesh.lo[0] + mesh.hi[0]) / 2, (mesh.lo[1] + mesh.hi[1]) / 2, (mesh.lo[2] + mesh.hi[2]) / 2]; dist = R / Math.tan(15 * Math.PI / 180) * (m.zoom || .8) / Math.min(1, Math.max(.45, cv.clientWidth / Math.max(1, cv.clientHeight) / 1.25));      /* a tall phone stage steps back so the whole part fits */
  }
  function mul(a, b) { var o = new Float32Array(16); for (var i = 0; i < 4; i++) for (var j = 0; j < 4; j++) { var s = 0; for (var k = 0; k < 4; k++) s += a[k * 4 + j] * b[i * 4 + k]; o[i * 4 + j] = s; } return o; }
  function eyeP() { return [tgt[0] + dist * Math.cos(pitch) * Math.sin(yaw), tgt[1] - dist * Math.cos(pitch) * Math.cos(yaw), tgt[2] + dist * Math.sin(pitch)]; }
  function view(e) {
    var f = norm([tgt[0] - e[0], tgt[1] - e[1], tgt[2] - e[2]]), s = norm(cross(f, [0, 0, 1])), u = cross(s, f);
    return new Float32Array([s[0], u[0], -f[0], 0, s[1], u[1], -f[1], 0, s[2], u[2], -f[2], 0, -dot(s, e), -dot(u, e), dot(f, e), 1]);
  }
  function persp(fov, a, n, f) { var t = 1 / Math.tan(fov / 2); return new Float32Array([t / a, 0, 0, 0, 0, t, 0, 0, 0, 0, (f + n) / (n - f), -1, 0, 0, 2 * f * n / (n - f), 0]); }
  function cross(a, b) { return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]; }
  function dot(a, b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
  function norm(a) { var l = Math.hypot(a[0], a[1], a[2]) || 1; return [a[0] / l, a[1] / l, a[2] / l]; }
  function size() {
    var dpr = Math.min(window.devicePixelRatio || 1, 2), w = Math.round(cv.clientWidth * dpr), h = Math.round(cv.clientHeight * dpr);
    if (cv.width !== w || cv.height !== h) { cv.width = w; cv.height = h; }
  }
  function draw() {
    if (!gl || !mesh) return; size(); gl.viewport(0, 0, cv.width, cv.height); gl.clearColor(0, 0, 0, 0); gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    var e = eyeP(); gl.uniformMatrix4fv(U("VP"), false, mul(persp(30 * Math.PI / 180, cv.width / cv.height, dist / 50, dist + R * 4), view(e)));
    gl.uniform3fv(U("eye"), e); gl.uniform3fv(U("lo"), mesh.lo); gl.uniform3fv(U("hi"), mesh.hi); gl.uniform1i(U("mode"), { metal: 0, zebra: 1, clay: 2 }[mode]);
    gl.bindVertexArray(mesh.vao); gl.drawElements(gl.TRIANGLES, mesh.n, gl.UNSIGNED_INT, 0);
  }
  function kick() { if (!raf) raf = requestAnimationFrame(tick); }
  function tick() {
    raf = 0; yaw += vy; pitch = Math.max(-1.45, Math.min(1.45, pitch + vp)); vy *= .9; vp *= .9; draw();
    if (Math.abs(vy) + Math.abs(vp) > 1e-4 && !held) kick();
  }

  // ---------------------------------------------------------------- input
  var held = false, pts = {}, lx = 0, ly = 0, pinch = 0, panMode = false;
  cv.addEventListener("contextmenu", function (e) { e.preventDefault(); });
  cv.addEventListener("pointerdown", function (e) {
    cv.setPointerCapture(e.pointerId); pts[e.pointerId] = [e.clientX, e.clientY]; held = true; lx = e.clientX; ly = e.clientY;
    panMode = e.button === 1 || e.button === 2 || e.shiftKey || Object.keys(pts).length === 2; if (Object.keys(pts).length === 2) pinch = spread(); box.classList.add("v-used");
  });
  cv.addEventListener("mousedown", function (e) { if (e.button === 1) e.preventDefault(); });      /* no autoscroll on the middle button */
  cv.addEventListener("auxclick", function (e) { e.preventDefault(); });
  cv.addEventListener("pointermove", function (e) {
    if (!pts[e.pointerId]) return; pts[e.pointerId] = [e.clientX, e.clientY]; var n = Object.keys(pts).length;
    if (n === 2) { var s = spread(); if (pinch) dist = clampD(dist * pinch / s); pinch = s; }
    var dx = e.clientX - lx, dy = e.clientY - ly; lx = e.clientX; ly = e.clientY;
    if (panMode) pan(dx / (n || 1), dy / (n || 1)); else { vy = -dx * .006; vp = dy * .006; /* 0.0.8: left and right as in 0.0.6, up and down inverted again */ yaw += vy; pitch = Math.max(-1.45, Math.min(1.45, pitch + vp)); }
    draw();
  });
  var still = window.matchMedia && matchMedia("(prefers-reduced-motion: reduce)").matches;
  function up(e) { delete pts[e.pointerId]; if (!Object.keys(pts).length) { held = false; panMode = false; pinch = 0; if (still) vy = vp = 0; kick(); } }
  cv.addEventListener("pointerup", up); cv.addEventListener("pointercancel", up);
  function spread() { var k = Object.keys(pts); return Math.hypot(pts[k[0]][0] - pts[k[1]][0], pts[k[0]][1] - pts[k[1]][1]) || 1; }
  function clampD(d) { return Math.max(R * .25, Math.min(R * 12, d)); }
  function pan(dx, dy) {
    var e = eyeP(), f = norm([tgt[0] - e[0], tgt[1] - e[1], tgt[2] - e[2]]), s = norm(cross(f, [0, 0, 1])), u = cross(s, f), k = 2 * dist * Math.tan(15 * Math.PI / 180) / Math.max(1, cv.clientHeight);      /* the model stays under the pointer */
    for (var i = 0; i < 3; i++) tgt[i] += (-s[i] * dx + u[i] * dy) * k;
  }
  cv.addEventListener("wheel", function (e) { if (!mesh) return; e.preventDefault(); dist = clampD(dist * Math.exp(e.deltaY * .0012)); box.classList.add("v-used"); draw(); }, { passive: false });
  cv.addEventListener("dblclick", function () { if (mesh) { home(); draw(); } });
  cv.addEventListener("keydown", function (e) {
    var k = { ArrowLeft: [-.08, 0], ArrowRight: [.08, 0], ArrowUp: [0, -.06], ArrowDown: [0, .06] }[e.key];
    if (k) { e.preventDefault(); yaw += k[0]; pitch = Math.max(-1.45, Math.min(1.45, pitch + k[1])); draw(); }
    else if (e.key === "+" || e.key === "=") { dist = clampD(dist * .9); draw(); } else if (e.key === "-") { dist = clampD(dist / .9); draw(); }
  });
  if ("ResizeObserver" in window) new ResizeObserver(function () { draw(); }).observe(cv);

  // ---------------------------------------------------------------- toolbar
  function show(k) {
    cur = k; var m = MODELS.filter(function (x) { return x.k === k; })[0];
    box.querySelectorAll("[data-model]").forEach(function (b) { b.setAttribute("aria-pressed", b.dataset.model === k ? "true" : "false"); });
    if (info) info.textContent = m.info;
    poster.src = m.poster; go.querySelector("span").textContent = "Load the 3D model (" + m.mb + " MB)";
    if (!gl) return;
    box.classList.add("v-busy"); bar.hidden = false;
    fetchModel(k, function (d) { if (k !== cur) return; upload(d); box.classList.remove("v-busy"); box.classList.add("v-live"); bar.hidden = true; cv.setAttribute("aria-label", m.name + ", live 3D model. Drag to turn it."); });
  }
  box.querySelectorAll("[data-model]").forEach(function (b) { b.addEventListener("click", function () { show(b.dataset.model); }); });
  box.querySelectorAll("[data-mode]").forEach(function (b) {
    b.addEventListener("click", function () { mode = b.dataset.mode; box.querySelectorAll("[data-mode]").forEach(function (x) { x.setAttribute("aria-pressed", x === b ? "true" : "false"); }); draw(); });
  });
  go.addEventListener("click", function () { if (!gl && !init()) return; box.classList.add("v-on"); show(cur); cv.focus({ preventScroll: true }); });
  var homeB = box.querySelector(".v-home"); if (homeB) homeB.addEventListener("click", function () { if (mesh) { home(); draw(); } });
  var fsB = box.querySelector(".v-full");
  if (fsB) fsB.addEventListener("click", function () {
    var st = box.querySelector(".v-stage");
    if (document.fullscreenElement) document.exitFullscreen(); else if (st.requestFullscreen) st.requestFullscreen().catch(function () {});
  });
  document.addEventListener("fullscreenchange", function () { setTimeout(draw, 60); });
  go.querySelector("span").textContent = "Load the 3D model (" + MODELS[0].mb + " MB)"; if (info) info.textContent = MODELS[0].info;
  window.C3DViewer = { show: show, draw: draw };
})();
