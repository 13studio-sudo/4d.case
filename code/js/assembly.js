/* assembly.js - the viewer with the assembly slider (project pages MANTA RC and NAUTILUS). WebGL 2, no library.
   One file (code/models/manta_rc.js by rcv_pack.py, code/models/nautilus.js by e2v_pack.py) holds the parts, their materials, the camera and the way of every part into its place.
   The slider is the time of the assembly film: all parts move by that one time, on the ways that were tested on the real shapes, so no part passes through another.
   Drag to turn, middle or right button or two fingers to move, wheel or pinch to zoom, click a part to read its name.
   Drawing: depth, then colour with ambient occlusion; when nothing moves, the picture is refined for a few frames and then rests. MIT License, 13STUDIO. */
(function () {
  "use strict";
  var box = document.getElementById("assembly"); if (!box) return;
  var $ = function (s) { return box.querySelector(s); };
  var cv = $("canvas"), go = $(".v-load"), bar = $(".v-bar"), note = $(".v-note"), info = document.getElementById("v-info"), seek = $(".a-seek"), out = $(".a-out"), plays = [].slice.call(box.querySelectorAll(".play")), tag = $(".a-part");
  var WHAT = box.dataset.what || "car", KEY = box.dataset.model, MB = box.dataset.mb, RAD = Math.PI / 180, FOV = 20 * RAD, TH = Math.tan(FOV / 2);
  var gl = null, H = null, P = {}, F = {}, geo = null, N = 0, END = 18, mode = "metal", pickId = -1;
  var tm = 0, want = 0, playing = 0, last = 0;                       /* time shown, time the slider asks for, direction of play */
  var yaw = 0, pitch = 0, zoom = 1, pan = [0, 0, 0], vy = 0, vp = 0, still = 0, raf = 0, slow = 0, fine = true;
  var calm = window.matchMedia && matchMedia("(prefers-reduced-motion: reduce)").matches;

  // ---------------------------------------------------------------- shaders
  var OCT = "vec3 oct(vec2 e){ vec3 v = vec3(e, 1.0 - abs(e.x) - abs(e.y)); if (v.z < 0.0) v.xy = (1.0 - abs(v.yx)) * vec2(v.x >= 0.0 ? 1.0 : -1.0, v.y >= 0.0 ? 1.0 : -1.0); return normalize(v); }\n";
  var VS = "#version 300 es\nprecision highp float; precision highp sampler2D; layout(location=0) in vec3 p; layout(location=1) in vec2 o; layout(location=2) in uint id;\n" +
    "uniform mat4 VP; uniform sampler2D T; out vec3 wp; out vec3 wn; flat out int mi; flat out int pid; flat out int bid;\n" + OCT +
    /* row 0: box corner and material, row 1: box size, row 2: place and size now (0 = not there yet) */
    "void main(){ int i = int(id); vec4 a = texelFetch(T, ivec2(i, 0), 0), b = texelFetch(T, ivec2(i, 1), 0), c = texelFetch(T, ivec2(i, 2), 0);\n" +
    "  vec3 m = a.xyz + b.xyz * .5; wp = m + (p - .5) * b.xyz * c.w + c.xyz; wn = oct(o); mi = int(a.w + .5); pid = i; bid = int(b.w + .5); gl_Position = c.w > 0.0 ? VP * vec4(wp, 1.0) : vec4(2.0, 2.0, 2.0, 1.0); }";
  var FD = "#version 300 es\nprecision highp float; void main(){}";
  var FI = "#version 300 es\nprecision highp float; flat in int pid; out vec4 c; void main(){ int i = pid + 1; c = vec4(float(i & 255) / 255.0, float(i >> 8) / 255.0, 0.0, 1.0); }";
  var FS = "#version 300 es\nprecision highp float; precision highp sampler2D; in vec3 wp; in vec3 wn; flat in int mi; flat in int pid; flat in int bid; out vec4 c;\n" +
    "uniform float big; uniform vec3 eye, right, upv, fwd; uniform int mode, sel, ao; uniform vec4 col[32]; uniform vec4 par[32]; uniform sampler2D D; uniform vec2 res; uniform vec3 cam; uniform float seed; uniform sampler2D K; uniform vec3 kp, kn, kr, ku; uniform vec3 kd;\n" +
    /* a dark studio with one long soft light above, one on each side and a low one in front */
    "float soft(float x, float w){ return exp(-x * x / (w * w)); }\n" +
    "vec3 env(vec3 d, float r){ float k = .12 + r * .9; vec3 e = vec3(.016) + vec3(.030, .033, .034) * (.5 + .5 * d.z);\n" +
    "  float s = dot(d, right), f = -dot(d, fwd), z = d.z;\n" +
    "  e += vec3(1.0, .99, .97) * 3.4 * soft(z - 1.0, .03 + k * .72) / (1.0 + 2.2 * r);\n" +
    "  e += vec3(.93, .97, 1.0) * 1.9 * soft(s + .86, .06 + k * .5) * soft(z - .28, .32 + k * .4) / (1.0 + 1.6 * r);\n" +
    "  e += vec3(1.0, .97, .93) * 1.35 * soft(s - .9, .05 + k * .5) * soft(z - .34, .30 + k * .4) / (1.0 + 1.6 * r);\n" +
    "  e += vec3(1.0) * .34 * soft(f - .8, .3 + k * .4) * soft(z - .5, .3 + k * .3); return e; }\n" +
    "vec3 envd(vec3 n){ float s = dot(n, right), f = -dot(n, fwd); return vec3(.10) + vec3(.62, .62, .61) * pow(max(.5 + .5 * n.z, 0.0), 2.6) + vec3(.20, .21, .22) * max(-s, 0.0) + vec3(.15, .145, .14) * max(s, 0.0) + vec3(.13) * max(f, 0.0); }\n" +
    "vec3 aces(vec3 x){ return clamp((x * (2.51 * x + .03)) / (x * (2.43 * x + .59) + .14), 0.0, 1.0); }\n" +
    "float h1(vec2 q){ return fract(52.9829189 * fract(dot(q, vec2(.06711056, .00583715)))); }\n" +
    "float hs(vec3 q){ q = fract(q * .3183099 + .1); q *= 17.0; return fract(q.x * q.y * q.z * (q.x + q.y + q.z)); }\n" +
    "float lin(vec2 uv){ float z = texture(D, uv).r * 2.0 - 1.0; return 2.0 * cam.x * cam.y / (cam.y + cam.x - z * (cam.y - cam.x)); }\n" +
    "float occ(vec3 n){ vec2 uv = gl_FragCoord.xy / res; float z0 = dot(wp - eye, fwd), asp = res.x / res.y; vec3 nv = vec3(dot(n, right), dot(n, upv), -dot(n, fwd)); vec2 nd = uv * 2.0 - 1.0; vec3 p0 = vec3(nd.x * asp * cam.z * z0, nd.y * cam.z * z0, -z0);\n" +
    "  float a0 = h1(gl_FragCoord.xy + seed * 5.588238) * 6.2831853, s = 0.0; const int C = 14;\n" +
    "  for (int i = 0; i < C; i++) { float k = (float(i) + fract(seed * .618 + .5)) / float(C), a = a0 + float(i) * 2.399963, R = mix(1.2, 26.0, k * k) * big, q = min(R / (cam.z * z0) * .5, .16);\n" +
    "    vec2 u = uv + vec2(cos(a) / asp, sin(a)) * q; if (u.x < 0.0 || u.y < 0.0 || u.x > 1.0 || u.y > 1.0) continue; float z = lin(u); vec2 m = u * 2.0 - 1.0; vec3 v = vec3(m.x * asp * cam.z * z, m.y * cam.z * z, -z) - p0; float l = dot(v, v);\n" +
    "    s += max(0.0, dot(v, nv) / sqrt(l + .02 * big) - .06) * (1.0 / (1.0 + l / (R * R + 4.0))); }\n" +
    "  return pow(clamp(1.0 - s * 2.1 / float(C), 0.0, 1.0), 1.35); }\n" +
    "void main(){ vec3 n = normalize(wn), v = normalize(eye - wp); float f = dot(n, v); if (f < 0.0) n = normalize(n - v * f * 1.02); vec3 r = reflect(-v, n); float nv = max(dot(n, v), 0.0); float A = ao == 1 ? occ(n) : .85; vec3 o;\n" +
    "  if (mode == 2) { o = vec3(.5, .5, .51) * envd(n) * 1.5 * A; }\n" +
    "  else { vec3 a = col[mi].rgb; float me = par[mi].x, ro = par[mi].y, cc = par[mi].z, kind = par[mi].w;\n" +
    "    if (float(pid) == kd.x && dot(n, kn) > .3) { vec3 q = wp - kp; vec2 k = vec2(dot(q, kr) / kd.y, dot(q, ku) / kd.z) + .5; if (k.x > 0.0 && k.x < 1.0 && k.y > 0.0 && k.y < 1.0) { float g = texture(K, vec2(k.x, 1.0 - k.y)).r; ro = mix(ro, .16, g); a = mix(a, vec3(.010), g); cc = max(cc, g); } }\n" +
    "    if (kind > .5) { vec3 q = floor(wp * 7.0), j = vec3(hs(q), hs(q + 3.1), hs(q + 7.7)) - .5; float t = pow(nv, 2.0); a = mix(a * .55, a * 1.5 + vec3(.004, .010, .008), t); a *= 1.0 + .5 * j.x * smoothstep(.0, .25, 1.0 / (.02 + length(fwidth(wp)) * 7.0) - 1.0); }\n" +
    "    vec3 f0 = mix(vec3(.04), a, me), fr = f0 + (max(vec3(1.0 - ro), f0) - f0) * pow(1.0 - nv, 5.0); float so = clamp(A + .25 * A * nv, 0.0, 1.0);\n" +
    "    o = a * (1.0 - me) * envd(n) * A + fr * env(r, ro) * mix(so, 1.0, .12);\n" +
    "    if (cc > 0.0) { float fc = .04 + .96 * pow(1.0 - nv, 5.0); o = o * (1.0 - cc * fc) + cc * fc * env(r, .03) * so * 1.9; } }\n" +
    "  if (bid == sel) o = mix(o, vec3(1.0, .33, .02) * (.18 + 1.1 * dot(o, vec3(.33)) + .25 * nv), .82);\n" +
    "  c = vec4(pow(aces(o * 1.18), vec3(1.0 / 2.2)), 1.0); }";
  var VQ = "#version 300 es\nout vec2 u; void main(){ vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)); u = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }";
  var FQ = "#version 300 es\nprecision highp float; in vec2 u; uniform sampler2D S; out vec4 c; void main(){ c = texture(S, u); }";

  function sh(t, s) { var x = gl.createShader(t); gl.shaderSource(x, s); gl.compileShader(x); if (!gl.getShaderParameter(x, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(x)); return x; }
  function prog(v, f) {
    var p = gl.createProgram(), u = {}; gl.attachShader(p, sh(gl.VERTEX_SHADER, v)); gl.attachShader(p, sh(gl.FRAGMENT_SHADER, f)); gl.linkProgram(p); if (!gl.getProgramParameter(p, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(p));
    for (var i = 0, n = gl.getProgramParameter(p, gl.ACTIVE_UNIFORMS); i < n; i++) { var a = gl.getActiveUniform(p, i).name.replace("[0]", ""); u[a] = gl.getUniformLocation(p, a); } return { p: p, u: u };
  }
  function fail(t) { note.textContent = t; box.classList.add("v-fail"); }
  function init() {
    gl = cv.getContext("webgl2", { antialias: false, alpha: true, premultipliedAlpha: true, preserveDrawingBuffer: true, powerPreference: "high-performance" });
    if (!gl) { fail("This browser has no WebGL 2, so the live model cannot be shown. The film above shows the same assembly."); return false; }
    try { P.main = prog(VS, FS); P.depth = prog(VS, FD); P.id = prog(VS, FI); P.quad = prog(VQ, FQ); } catch (e) { fail("The viewer could not start on this graphics card."); if (window.console) console.warn(e.message); return false; }
    gl.enable(gl.DEPTH_TEST); return true;
  }

  // ---------------------------------------------------------------- the file: gzip, base64 in a script, so that it also opens from a folder
  function load(done) {
    if (!("DecompressionStream" in window)) return fail("This browser cannot unpack the model. Please try a newer version.");
    var sc = document.createElement("script"); sc.src = (box.dataset.base || "") + "code/models/" + KEY + ".js"; sc.async = true; sc.onerror = function () { fail("The model file did not load."); };
    sc.onload = function () {
      setTimeout(function () {
        var s = atob(window.C3DM[KEY]), u = new Uint8Array(s.length); for (var i = 0; i < s.length; i++) u[i] = s.charCodeAt(i); delete window.C3DM[KEY]; s = null;
        new Response(new Blob([u]).stream().pipeThrough(new DecompressionStream("gzip"))).arrayBuffer().then(function (b) { unpack(b); done(); }).catch(function (e) { fail("The model could not be opened."); if (window.console) console.warn(e.message); });
      }, 0);
    }; document.head.appendChild(sc);
  }
  function unpack(b) {
    var u = new Uint8Array(b), h = new Uint32Array(b, 0, 2), o = 8 + h[1]; H = JSON.parse(new TextDecoder().decode(u.subarray(8, o))); END = H.seconds; N = H.parts.length; var nv = H.nv, ni = H.ni, M = H.meshes, i, j, k, c;
    var V = new Uint16Array(nv * 3), O = new Int8Array(nv * 2), I = new Uint32Array(ni), v;
    for (c = 0; c < 3; c++) { for (j = 0; j < M.length; j++) for (v = 0, i = M[j][0], k = i + M[j][1]; i < k; i++) { v = (v + u[o + i] + (u[o + nv + i] << 8)) & 65535; V[i * 3 + c] = v; } o += nv * 2; }
    for (c = 0; c < 2; c++) { for (j = 0; j < M.length; j++) for (v = 0, i = M[j][0], k = i + M[j][1]; i < k; i++) { v = (v + u[o + i]) & 255; O[i * 2 + c] = v > 127 ? v - 256 : v; } o += nv; }
    function z32(at, n, i) { var z = (u[at + i] | u[at + n + i] << 8 | u[at + 2 * n + i] << 16 | u[at + 3 * n + i] << 24) >>> 0; return (z >>> 1) ^ -(z & 1); }
    for (j = 0; j < M.length; j++) for (v = 0, i = M[j][2], k = i + M[j][3]; i < k; i++) { v += z32(o, ni, i); I[i] = v; } o += ni * 4;
    /* the ways: time and shift of every key, exactly as in the film */
    var off = H.keys, nk = off[N]; H.K = new Float32Array(nk * 4);
    for (c = 0; c < 4; c++) { for (j = 0; j < N; j++) for (v = 0, i = off[j]; i < off[j + 1]; i++) { v += z32(o, nk, i); H.K[i * 4 + c] = c ? v / 1e3 : v / 1e5 - 1; } o += nk * 4; }
    /* parts that share a shape get their own copy of the points on the graphics card, so that everything is one drawing call */
    var tv = 0, ti = 0; H.parts.forEach(function (p) { tv += M[p[2]][1]; ti += M[p[2]][3]; }); var A = new ArrayBuffer(tv * 12), a16 = new Uint16Array(A), a8 = new Int8Array(A), X = new Uint32Array(ti), av = 0, ai = 0;
    H.parts.forEach(function (p, n) { var m = M[p[2]]; for (i = 0; i < m[1]; i++) { var q = (av + i) * 6, w = (m[0] + i); a16[q] = V[w * 3]; a16[q + 1] = V[w * 3 + 1]; a16[q + 2] = V[w * 3 + 2]; a8[q * 2 + 6] = O[w * 2]; a8[q * 2 + 7] = O[w * 2 + 1]; a16[q + 4] = n; } for (i = 0; i < m[3]; i++) X[ai + i] = I[m[2] + i] + av; av += m[1]; ai += m[3]; });
    geo = { n: ti, vao: gl.createVertexArray() }; gl.bindVertexArray(geo.vao); gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer()); gl.bufferData(gl.ARRAY_BUFFER, A, gl.STATIC_DRAW);
    gl.enableVertexAttribArray(0); gl.vertexAttribPointer(0, 3, gl.UNSIGNED_SHORT, true, 12, 0); gl.enableVertexAttribArray(1); gl.vertexAttribPointer(1, 2, gl.BYTE, true, 12, 6); gl.enableVertexAttribArray(2); gl.vertexAttribIPointer(2, 1, gl.UNSIGNED_SHORT, 12, 8);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, gl.createBuffer()); gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, X, gl.STATIC_DRAW); gl.bindVertexArray(null);
    H.T = new Float32Array(N * 12); H.at = new Uint32Array(N); H.parts.forEach(function (p, n) { H.T.set([p[3], p[4], p[5], p[1]], n * 4); H.T.set([p[6] - p[3], p[7] - p[4], p[8] - p[5], bodyOf(n)], (N + n) * 4); H.at[n] = off[n]; });
    F.T = tex(gl.NEAREST); gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA32F, N, 3, 0, gl.RGBA, gl.FLOAT, H.T);
    /* look of the materials: colour, metal, roughness, clear coat, flakes. Dark ones are lifted a little, a screen shows less than a print */
    var C = new Float32Array(128), Q = new Float32Array(128);
    H.mats.forEach(function (m, n) {
      var x = parseInt(m[1].slice(1), 16), g = [x >> 16, x >> 8 & 255, x & 255].map(function (e) { return Math.pow(e / 255, 2.2); }), me = m[3], ro = m[2], cc = 0, fl = 0, nm = m[0];
      if (/Moss Green/.test(nm)) { g = [.009, .024, .018]; me = .7; ro = .36; cc = 1; fl = 1; } else if (/Twill, Gloss/.test(nm)) { cc = .8; } else if (/Gloss Turned/.test(nm)) { cc = .35; }
      if (me < .5) g = g.map(function (e) { return e * .9 + .010; }); C.set([g[0], g[1], g[2], 1], n * 4); Q.set([me, Math.max(.16, ro), cc, fl], n * 4);
    });
    gl.useProgram(P.main.p); gl.uniform4fv(P.main.u.col, C); gl.uniform4fv(P.main.u.par, Q); gl.uniform1i(P.main.u.T, 0); gl.uniform1i(P.main.u.D, 1); gl.uniform1i(P.main.u.K, 3); mark(); gl.useProgram(P.depth.p); gl.uniform1i(P.depth.u.T, 0); gl.useProgram(P.id.p); gl.uniform1i(P.id.u.T, 0); gl.useProgram(P.quad.p); gl.uniform1i(P.quad.u.S, 2);
  }
  function bodyOf(i) { return H.body ? H.body[i] : i; }                    /* a row of blades is one body: a click shows the whole row */
  function mark() {                                                      /* the lettering on the flap: its shine only, tone on tone */
    var k = H.mark, u = P.main.u; gl.uniform1f(u.big, H.big || 1); if (!k) { gl.uniform3f(u.kd, -1, 1, 1); return; } gl.uniform3f(u.kd, k.part, k.w, k.h); gl.uniform3fv(u.kn, k.n); gl.uniform3fv(u.kr, k.right); gl.uniform3fv(u.ku, k.up); gl.activeTexture(gl.TEXTURE3); var t = tex(gl.LINEAR); gl.texImage2D(gl.TEXTURE_2D, 0, gl.R8, 1, 1, 0, gl.RED, gl.UNSIGNED_BYTE, new Uint8Array([0])); gl.activeTexture(gl.TEXTURE0);
    var im = new Image(); im.onload = function () { gl.activeTexture(gl.TEXTURE3); gl.bindTexture(gl.TEXTURE_2D, t); gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1); gl.texImage2D(gl.TEXTURE_2D, 0, gl.R8, gl.RED, gl.UNSIGNED_BYTE, im); gl.generateMipmap(gl.TEXTURE_2D); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR); gl.pixelStorei(gl.UNPACK_ALIGNMENT, 4); gl.activeTexture(gl.TEXTURE0); kick(); }; im.src = "data:image/png;base64," + k.img;
  }
  function tex(f) { var t = gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D, t); [gl.TEXTURE_MIN_FILTER, gl.TEXTURE_MAG_FILTER].forEach(function (k) { gl.texParameteri(gl.TEXTURE_2D, k, f); }); [gl.TEXTURE_WRAP_S, gl.TEXTURE_WRAP_T].forEach(function (k) { gl.texParameteri(gl.TEXTURE_2D, k, gl.CLAMP_TO_EDGE); }); return t; }

  // ---------------------------------------------------------------- where every part is at time t: straight lines between the keys, nothing is smoothed
  var GROW = .16;                                                       /* far outside, a part grows to its size in its first moments; smaller than itself it cannot touch more */
  function place(t) {
    var K = H.K, off = H.keys, T = H.T, seen = 0, home = 0;
    for (var n = 0; n < N; n++) {
      var a = off[n], b = off[n + 1] - 1, i = H.at[n], q = (2 * N + n) * 4, p = H.parts[n], x, y, z;
      if (t >= K[b * 4]) { x = y = z = 0; i = b; } else if (t <= K[a * 4]) { i = a; x = K[a * 4 + 1]; y = K[a * 4 + 2]; z = K[a * 4 + 3]; }
      else { if (i >= b) i = b - 1; while (K[i * 4] > t) i--; while (K[i * 4 + 4] <= t) i++; var u = (t - K[i * 4]) / (K[i * 4 + 4] - K[i * 4]), k = i * 4; x = K[k + 1] + (K[k + 5] - K[k + 1]) * u; y = K[k + 2] + (K[k + 6] - K[k + 2]) * u; z = K[k + 3] + (K[k + 7] - K[k + 3]) * u; }
      H.at[n] = i; var s = Math.max(0, Math.min(1, (t - p[9]) / GROW)); s = s * s * (3 - 2 * s); if (t >= END) s = 1; T[q] = x; T[q + 1] = y; T[q + 2] = z; T[q + 3] = s; if (s > 0) seen++; if (t >= p[10] - 1e-3) home++;
    }
    H.seen = seen; H.home = home; return T;
  }
  function camera(t) {
    var C = H.cam, x = Math.max(0, Math.min(C.length - 1.001, t / (C[1][0] - C[0][0]))), i = Math.floor(x), u = x - i, L = function (k) { return C[i][k] + (C[i + 1][k] - C[i][k]) * u; };
    var asp = cv.clientWidth / Math.max(1, cv.clientHeight), h = L(4) * 1.04, w = h * 1.78 * (asp < 1.3 ? .8 + .16 * t / END : 1), y = L(5) * RAD + yaw, p = Math.max(-1.5, Math.min(1.5, L(6) * RAD + pitch)), d = Math.max(h, w / asp) / TH * zoom, g = [L(1) + pan[0], L(2) + pan[1], L(3) + pan[2]];
    var e = [g[0] + d * Math.cos(p) * Math.sin(y), g[1] - d * Math.cos(p) * Math.cos(y), g[2] + d * Math.sin(p)], f = norm(sub(g, e)), s = norm(cross(f, [0, 0, 1])), up = cross(s, f);
    return { e: e, f: f, s: s, u: up, d: d, n: Math.max(4, d * .08), z: d + 2600 };
  }
  function sub(a, b) { return [a[0] - b[0], a[1] - b[1], a[2] - b[2]]; } function dot(a, b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
  function cross(a, b) { return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]; } function norm(a) { var l = Math.hypot(a[0], a[1], a[2]) || 1; return [a[0] / l, a[1] / l, a[2] / l]; }
  function matrix(c, asp, jx, jy) {
    var t = 1 / TH, n = c.n, f = c.z, a = (f + n) / (n - f), b = 2 * f * n / (n - f), V = [c.s, c.u, [-c.f[0], -c.f[1], -c.f[2]]], q = [-dot(c.s, c.e), -dot(c.u, c.e), dot(c.f, c.e)], o = new Float32Array(16);
    for (var j = 0; j < 4; j++) { var x = j < 3 ? V[0][j] : q[0], y = j < 3 ? V[1][j] : q[1], z = j < 3 ? V[2][j] : q[2], w = j < 3 ? 0 : 1; o[j * 4] = x * t / asp - jx * z; o[j * 4 + 1] = y * t - jy * z; o[j * 4 + 2] = z * a + w * b; o[j * 4 + 3] = -z; } return o;
  }

  // ---------------------------------------------------------------- drawing
  function size() {
    var dpr = Math.min(window.devicePixelRatio || 1, 2) * (fine ? 1 : .7), w = Math.max(2, Math.round(cv.clientWidth * dpr)), h = Math.max(2, Math.round(cv.clientHeight * dpr)); if (F.w === w && F.h === h) return; cv.width = w; cv.height = h; F.w = w; F.h = h;
    [F.fb1, F.fb2, F.fb3].forEach(function (x) { if (x) gl.deleteFramebuffer(x); }); [F.D, F.C].forEach(function (x) { if (x) gl.deleteTexture(x); }); [F.r1, F.r2].forEach(function (x) { if (x) gl.deleteRenderbuffer(x); });
    F.D = tex(gl.NEAREST); gl.texImage2D(gl.TEXTURE_2D, 0, gl.DEPTH_COMPONENT24, w, h, 0, gl.DEPTH_COMPONENT, gl.UNSIGNED_INT, null); F.fb1 = gl.createFramebuffer(); gl.bindFramebuffer(gl.FRAMEBUFFER, F.fb1); gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.TEXTURE_2D, F.D, 0); gl.drawBuffers([gl.NONE]); gl.readBuffer(gl.NONE);
    var ms = Math.min(4, gl.getParameter(gl.MAX_SAMPLES)); F.r1 = gl.createRenderbuffer(); gl.bindRenderbuffer(gl.RENDERBUFFER, F.r1); gl.renderbufferStorageMultisample(gl.RENDERBUFFER, ms, gl.RGBA8, w, h); F.r2 = gl.createRenderbuffer(); gl.bindRenderbuffer(gl.RENDERBUFFER, F.r2); gl.renderbufferStorageMultisample(gl.RENDERBUFFER, ms, gl.DEPTH_COMPONENT24, w, h);
    F.fb2 = gl.createFramebuffer(); gl.bindFramebuffer(gl.FRAMEBUFFER, F.fb2); gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.RENDERBUFFER, F.r1); gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.RENDERBUFFER, F.r2);
    F.C = tex(gl.NEAREST); gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, w, h, 0, gl.RGBA, gl.UNSIGNED_BYTE, null); F.fb3 = gl.createFramebuffer(); gl.bindFramebuffer(gl.FRAMEBUFFER, F.fb3); gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, F.C, 0); gl.bindFramebuffer(gl.FRAMEBUFFER, null);
  }
  function bind(p, m) { gl.useProgram(p.p); gl.uniformMatrix4fv(p.u.VP, false, m); gl.bindVertexArray(geo.vao); }
  function shapes() { gl.drawElements(gl.TRIANGLES, geo.n, gl.UNSIGNED_INT, 0); }
  function upload() { place(tm); gl.activeTexture(gl.TEXTURE0); gl.bindTexture(gl.TEXTURE_2D, F.T); gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 2, N, 1, gl.RGBA, gl.FLOAT, H.T, N * 8); }
  var REST = 12;
  function draw(k) {                                                     /* k: how many pictures of this same view are on the screen already */
    size(); if (!k) upload(); var c = camera(tm), asp = F.w / F.h, r = function (b) { var x = 0, f = 1, i = k + 1; while (i) { f /= b; x += f * (i % b); i = Math.floor(i / b); } return x - .5; }, m = matrix(c, asp, k ? r(2) * 2 / F.w : 0, k ? r(3) * 2 / F.h : 0), ao = fine || !moving();
    gl.viewport(0, 0, F.w, F.h); gl.disable(gl.BLEND); gl.activeTexture(gl.TEXTURE0); gl.bindTexture(gl.TEXTURE_2D, F.T);
    if (ao) { gl.bindFramebuffer(gl.FRAMEBUFFER, F.fb1); gl.activeTexture(gl.TEXTURE1); gl.bindTexture(gl.TEXTURE_2D, null); gl.clear(gl.DEPTH_BUFFER_BIT); bind(P.depth, m); shapes(); }
    gl.bindFramebuffer(gl.FRAMEBUFFER, F.fb2); gl.clearColor(0, 0, 0, 0); gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT); gl.activeTexture(gl.TEXTURE1); gl.bindTexture(gl.TEXTURE_2D, F.D); bind(P.main, m); var u = P.main.u;
    gl.uniform3fv(u.eye, c.e); gl.uniform3fv(u.right, c.s); gl.uniform3fv(u.upv, c.u); gl.uniform3fv(u.fwd, c.f); gl.uniform2f(u.res, F.w, F.h); gl.uniform3f(u.cam, c.n, c.z, TH); gl.uniform1f(u.seed, k); if (H.mark) { var o = (2 * N + H.mark.part) * 4, h = H.mark.pos; gl.uniform3f(u.kp, h[0] + H.T[o], h[1] + H.T[o + 1], h[2] + H.T[o + 2]); } gl.uniform1i(u.mode, mode === "clay" ? 2 : 0); gl.uniform1i(u.sel, pickId < 0 ? -1 : bodyOf(pickId)); gl.uniform1i(u.ao, ao ? 1 : 0); shapes();
    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, F.fb2); gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, F.fb3); gl.blitFramebuffer(0, 0, F.w, F.h, 0, 0, F.w, F.h, gl.COLOR_BUFFER_BIT, gl.NEAREST); gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    gl.activeTexture(gl.TEXTURE2); gl.bindTexture(gl.TEXTURE_2D, F.C); gl.useProgram(P.quad.p); gl.disable(gl.DEPTH_TEST); if (k) { gl.enable(gl.BLEND); gl.blendColor(0, 0, 0, 1 / (k + 1)); gl.blendFunc(gl.CONSTANT_ALPHA, gl.ONE_MINUS_CONSTANT_ALPHA); } gl.drawArrays(gl.TRIANGLES, 0, 3); gl.enable(gl.DEPTH_TEST); gl.disable(gl.BLEND);
  }
  function moving() { return playing || Math.abs(want - tm) > 1e-4 || Math.abs(vy) + Math.abs(vp) > 1e-4 || held; }
  function kick() { still = 0; if (!raf && geo) { last = 0; raf = requestAnimationFrame(tick); } }
  function tick(now) {
    raf = 0; var dt = last ? Math.min(.05, (now - last) / 1000) : 1 / 60, real = last ? now - last : 16; last = now; if (!cv.clientWidth) return;
    if (playing) { want = tm = Math.max(0, Math.min(END, tm + playing * dt)); seek.value = Math.round(tm * 100); if (tm <= 0 || tm >= END) stop(); }
    else if (want !== tm) { var g = (want - tm) * (calm ? 1 : 1 - Math.exp(-dt * 16)); tm = Math.abs(want - tm) < .002 ? want : tm + g; }
    if (!held && (vy || vp)) { yaw += vy; pitch = lim(pitch + vp); vy *= .9; vp *= .9; if (Math.abs(vy) + Math.abs(vp) < 1e-4) vy = vp = 0; }
    var m = moving(); if (m) { still = 0; if (last && real > 45) { if (++slow > 8 && fine) { fine = false; slow = 0; } } else if (slow) slow--; } draw(still); if (!m) still++; say();
    if (m || still < REST) raf = requestAnimationFrame(tick);
  }
  function stop() { playing = 0; label(); }
  function label() { plays.forEach(function (b) { var d = +b.dataset.dir, on = playing === d; b.setAttribute("aria-pressed", on ? "true" : "false"); b.setAttribute("aria-label", on ? "Pause" : d > 0 ? "Play: apart to assembled" : "Play backwards: assembled to apart"); }); }
  function run(d) {                                                     /* the same button again: pause. At the end of its way it starts from the other end */
    if (playing === d) { stop(); kick(); return; } if (d > 0 && tm >= END - .01) tm = want = 0; if (d < 0 && tm <= .01) tm = want = END; playing = H.dir = d; label(); kick();
  }

  // ---------------------------------------------------------------- words below the picture
  var said = "";
  function say() {
    var S = H.steps, n = 0, cur = null; for (var i = 0; i < S.length; i++) { if (S[i].b <= tm + 1e-3) { n = i + 1; } if (S[i].a <= tm && S[i].b > tm && (!cur || S[i].b < cur.b)) cur = S[i]; }
    if (tm >= END) n = S.length; var s = S[Math.max(0, Math.min(S.length - 1, n))] || S[S.length - 1], t = tm >= END ? "The " + WHAT + " is complete: " + H.count + " parts, " + S.length + " steps." : (cur || s).g + ": " + (cur || s).t.charAt(0).toLowerCase() + (cur || s).t.slice(1) + ".";
    if (pickId >= 0) { var p = H.parts[pickId]; t = p[0] + (H.plain ? "" : ", " + H.mats[p[1]][0]) + "."; }
    var o = "Step " + n + " / " + S.length; if (o !== out.textContent) out.textContent = o; if (t !== said) { said = t; info.textContent = t; seek.setAttribute("aria-valuetext", o + ". " + t); }
  }

  // ---------------------------------------------------------------- input
  var held = false, pts = {}, lx = 0, ly = 0, sx = 0, sy = 0, pinch = 0, panning = false;
  function lim(p) { var t = H ? camAngle(tm) : 0; return Math.max(-1.45 - t, Math.min(1.45 - t, p)); } function camAngle(t) { var C = H.cam, i = Math.min(C.length - 1, Math.round(t / (C[1][0] - C[0][0]))); return C[i][6] * RAD; }
  function spread() { var k = Object.keys(pts); return Math.hypot(pts[k[0]][0] - pts[k[1]][0], pts[k[0]][1] - pts[k[1]][1]) || 1; }
  function zoomBy(f) { zoom = Math.max(.08, Math.min(6, zoom * f)); kick(); }
  cv.addEventListener("contextmenu", function (e) { e.preventDefault(); }); cv.addEventListener("mousedown", function (e) { if (e.button === 1) e.preventDefault(); }); cv.addEventListener("auxclick", function (e) { e.preventDefault(); });
  cv.addEventListener("pointerdown", function (e) {
    if (!geo) return; cv.setPointerCapture(e.pointerId); pts[e.pointerId] = [e.clientX, e.clientY]; held = true; lx = sx = e.clientX; ly = sy = e.clientY; vy = vp = 0; var n = Object.keys(pts).length;
    panning = e.button === 1 || e.button === 2 || e.shiftKey || n === 2; if (n === 2) { pinch = spread(); sx = -1e4; } box.classList.add("v-used"); kick();
  });
  cv.addEventListener("pointermove", function (e) {
    if (!pts[e.pointerId]) return; pts[e.pointerId] = [e.clientX, e.clientY]; var n = Object.keys(pts).length; if (n === 2) { var s = spread(); if (pinch) zoom = Math.max(.08, Math.min(6, zoom * pinch / s)); pinch = s; }
    var dx = e.clientX - lx, dy = e.clientY - ly; lx = e.clientX; ly = e.clientY;
    if (panning) { var c = camera(tm), k = 2 * c.d * TH / Math.max(1, cv.clientHeight) / n; for (var i = 0; i < 3; i++) pan[i] += (-c.s[i] * dx + c.u[i] * dy) * k; } else { vy = -dx * .006; vp = dy * .006; yaw += vy; pitch = lim(pitch + vp); } kick();
  });
  function up(e) { if (!pts[e.pointerId]) return; delete pts[e.pointerId]; if (Object.keys(pts).length) return; held = panning = false; pinch = 0; if (calm) vy = vp = 0; if (e.type === "pointerup" && Math.hypot(e.clientX - sx, e.clientY - sy) < 5 && e.button === 0) { vy = vp = 0; pick(e); } kick(); }
  cv.addEventListener("pointerup", up); cv.addEventListener("pointercancel", up);
  function partAt(x, y) {
    if (!F.f4) { F.f4 = gl.createFramebuffer(); F.t4 = tex(gl.NEAREST); gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, null); F.r4 = gl.createRenderbuffer(); gl.bindRenderbuffer(gl.RENDERBUFFER, F.r4); gl.renderbufferStorage(gl.RENDERBUFFER, gl.DEPTH_COMPONENT24, 1, 1); gl.bindFramebuffer(gl.FRAMEBUFFER, F.f4); gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, F.t4, 0); gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.RENDERBUFFER, F.r4); }
    var m = matrix(camera(tm), F.w / F.h, 0, 0), w = cv.clientWidth, h = cv.clientHeight, a = 2 * x / w - 1, b = 1 - 2 * y / h; /* only the pixel under the pointer: that point of the picture fills a picture of 1 x 1 */
    for (var j = 0; j < 4; j++) { m[j * 4] = (m[j * 4] - a * m[j * 4 + 3]) * w; m[j * 4 + 1] = (m[j * 4 + 1] - b * m[j * 4 + 3]) * h; }
    gl.bindFramebuffer(gl.FRAMEBUFFER, F.f4); gl.viewport(0, 0, 1, 1); gl.clearColor(0, 0, 0, 0); gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT); gl.activeTexture(gl.TEXTURE0); gl.bindTexture(gl.TEXTURE_2D, F.T); bind(P.id, m); shapes(); var o = new Uint8Array(4); gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, o); gl.bindFramebuffer(gl.FRAMEBUFFER, null); return o[0] + o[1] * 256 - 1;
  }
  function pick(e) { var r = cv.getBoundingClientRect(), i = partAt(e.clientX - r.left, e.clientY - r.top); choose(i === pickId ? -1 : i); }
  function choose(i) { if (H.deco && H.deco[i] !== undefined) i = H.deco[i]; pickId = i; tag.textContent = i < 0 ? "" : H.parts[i][0]; tag.hidden = i < 0; kick(); }
  cv.addEventListener("wheel", function (e) { if (!geo) return; e.preventDefault(); box.classList.add("v-used"); zoomBy(Math.exp(e.deltaY * .0012)); }, { passive: false });
  function home() { yaw = pitch = vy = vp = 0; zoom = 1; pan = [0, 0, 0]; choose(-1); }
  cv.addEventListener("dblclick", home);
  cv.addEventListener("keydown", function (e) {
    if (!geo) return; var k = { ArrowLeft: [-.08, 0], ArrowRight: [.08, 0], ArrowUp: [0, -.06], ArrowDown: [0, .06] }[e.key];
    if (k) { e.preventDefault(); yaw += k[0]; pitch = lim(pitch + k[1]); kick(); } else if (e.key === "+" || e.key === "=") zoomBy(.9); else if (e.key === "-") zoomBy(1 / .9); else if (e.key === "Escape") choose(-1); else if (e.key === " ") { e.preventDefault(); if (playing) run(playing); else run(tm >= END - .01 ? -1 : tm <= .01 ? 1 : H.dir || 1); }
  });
  seek.addEventListener("input", function () { if (!geo) return; stop(); want = seek.value / 100; kick(); });
  plays.forEach(function (b) { b.addEventListener("click", function () { var d = +b.dataset.dir; if (geo) run(d); else start(function () { run(d); }); }); });
  box.querySelectorAll("[data-mode]").forEach(function (b) { b.addEventListener("click", function () { mode = b.dataset.mode; box.querySelectorAll("[data-mode]").forEach(function (x) { x.setAttribute("aria-pressed", x === b ? "true" : "false"); }); kick(); }); });
  $(".v-home").addEventListener("click", home);
  $(".v-full").addEventListener("click", function () { var s = $(".a-screen"); if (document.fullscreenElement) document.exitFullscreen(); else if (s.requestFullscreen) s.requestFullscreen().catch(function () {}); });
  document.addEventListener("fullscreenchange", function () { setTimeout(kick, 60); });
  if ("ResizeObserver" in window) new ResizeObserver(function () { kick(); }).observe(cv);

  var busy = false;
  function start(then) {
    if (busy || geo) return; if (!gl && !init()) return; busy = true; box.classList.add("v-on", "v-busy"); bar.hidden = false;
    load(function () { box.classList.remove("v-busy"); box.classList.add("v-live"); bar.hidden = true; seek.disabled = false; tm = want = END; seek.value = END * 100; H.dir = -1; stop(); draw(0); kick(); if (then) then(); });
  }
  go.addEventListener("click", function () { start(function () { cv.focus({ preventScroll: true }); }); });
  go.querySelector("span").textContent = "Load the 3D model (" + MB + " MB)";
  window.C3DAssembly = { start: start, time: function (t) { stop(); tm = want = t; seek.value = t * 100; kick(); }, state: function () { return { t: tm, seen: H && H.seen, home: H && H.home, T: H && H.T, H: H, busy: raf !== 0, fine: fine, still: still }; }, look: function (y, p, z) { yaw = y * RAD; pitch = p * RAD; zoom = z; kick(); }, partAt: function (x, y) { var i = partAt(x, y); return i < 0 ? null : H.parts[i][0]; }, place: function (t) { return place(t).slice(N * 8); } };
})();
