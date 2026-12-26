// part of Sheet.cpp: one view. Depth buffer, cut faces, visible lines, hatching, centre lines, shaded picture
struct Ctx { const std::vector<DrawBody>* bodies = nullptr; std::vector<Geo> geo; Font mono, head; char up = 'Z'; json warn = json::array(); unsigned threads = 8; };
template <class F> void parallel(unsigned n, size_t count, F f) {
    std::atomic<size_t> nx{0}; std::vector<std::thread> T;
    for (unsigned t = 0; t < n; t++) T.emplace_back([&] { for (size_t i; (i = nx++) < count;) f(i); });
    for (auto& t : T) t.join();
}

struct Plane3 { V3 p, n; };                                  // material on the side of +n is removed
struct Region { std::vector<Plane3> pl; bool cap = true; };  // the removed space is where every plane is positive
struct View {
    std::string id; V3 r, u, d; double s = 1; P2 at; V3 ref; std::vector<int> body; std::vector<Region> reg; std::set<int> uncut;
    P2 lo{1e300, 1e300}, hi{-1e300, -1e300}; std::vector<P2> snap, exact; std::set<int> seen;   // corners for dimensions; exact: computed on the true curves
    bool round = false; P2 cc; double cr = 0;                // detail: circle in sheet mm
    int W = 0, H = 0; double res = 1, ox = 0, oy = 0; std::vector<float> z; std::vector<int> id2;
    P2 proj(V3 p) const { V3 q = p - ref; return {at.x + dot(q, r) * s, at.y + dot(q, u) * s}; }
    V3 world(double X, double Y, double depth) const { return ref + r * ((X - at.x) / s) + u * ((Y - at.y) / s) + d * (depth - dot(ref, d)); }   // sheet mm + depth -> model
};
void dirOf(const json& j, char up, View& v) {
    OrientFrame f = orientFrame(up); V3 U{f.up[0], f.up[1], f.up[2]}, R{f.right[0], f.right[1], f.right[2]}, B{f.back[0], f.back[1], f.back[2]};
    std::string t = lower(gets(j, "type", j.contains("dir") ? "custom" : "front")); v.u = U;
    if (t == "front") v.d = B * -1; else if (t == "back") v.d = B; else if (t == "right") v.d = R; else if (t == "left") v.d = R * -1;
    else if (t == "top") { v.d = U; v.u = B; } else if (t == "bottom") { v.d = U * -1; v.u = B * -1; } else if (t == "iso") v.d = unit(R - B + U);
    else if (t == "custom") v.d = unit(v3(j.at("dir"))); else throw std::runtime_error("view type: front back left right top bottom iso custom");
    if (j.contains("up")) v.u = v3(j["up"]);
    v.u = v.u - v.d * dot(v.u, v.d);
    if (len(v.u) < 1e-6) { v.u = B - v.d * dot(B, v.d); if (len(v.u) < 1e-6) v.u = R; }
    v.u = unit(v.u); v.r = unit(cross(v.u, v.d));
}

struct Cap { int body; const Region* reg; int plane; std::vector<std::array<V3, 2>> s; };
void slice(const Geo& g, const Plane3& pl, std::vector<std::array<V3, 2>>& out) {
    for (auto& t : g.t) {
        double h[3]; for (int k = 0; k < 3; k++) h[k] = dot(g.v[t[k]] - pl.p, pl.n);
        if ((h[0] >= 0) == (h[1] >= 0) && (h[1] >= 0) == (h[2] >= 0)) continue;
        std::array<V3, 2> q; int n = 0;
        for (int k = 0; k < 3 && n < 2; k++) {
            int a = t[k], b = t[(k + 1) % 3]; double p = h[k], r = h[(k + 1) % 3]; if ((p >= 0) == (r >= 0)) continue;
            if (p > r) { std::swap(a, b); std::swap(p, r); }   // ordered ends: both triangles of an edge give the same point
            q[n++] = g.v[a] + (g.v[b] - g.v[a]) * (p / (p - r));
        }
        if (n == 2) out.push_back(q);
    }
}
// is this point of the body cut away? Points of a cut face (region, plane) exist only inside the other planes of that region.
bool removed(const View& v, int body, V3 p, double tol, const Region* face = nullptr, int plane = -1) {
    if (v.uncut.count(body)) return false;
    for (auto& R : v.reg) {
        bool in = true;
        for (int i = 0; i < (int)R.pl.size() && in; i++) if (&R != face || i != plane) in = dot(p - R.pl[i].p, R.pl[i].n) > (&R == face ? -tol : tol);
        if (&R == face ? !in : in) return true;
    }
    return false;
}

void joinLines(std::vector<Line>& L) {   // chain pieces that share an end point: long strokes, small files, clean dashes
    auto key = [](P2 p) { return ((uint64_t)(uint32_t)std::llround(p.x * 400) << 32) | (uint32_t)std::llround(p.y * 400); };
    std::vector<Line> out; std::vector<char> used(L.size(), 0);
    for (int lay = 0; lay < LAYERS; lay++) {
        std::vector<int> id; std::unordered_multimap<uint64_t, int> E;
        for (int i = 0; i < (int)L.size(); i++) if (L[i].layer == lay && L[i].p.size() > 1) { id.push_back(i); E.emplace(key(L[i].p.front()), i); E.emplace(key(L[i].p.back()), i); }
        for (int i : id) {
            if (used[i]) continue;
            used[i] = 1; std::vector<P2> p = L[i].p;
            for (int side = 0; side < 2; side++) {
                for (;;) {
                    auto rg = E.equal_range(key(p.back())); int best = -1; bool flip = false; double bc = .5;
                    for (auto k = rg.first; k != rg.second; ++k) {
                        int j = k->second; if (used[j]) continue;
                        auto& q = L[j].p; bool f = key(q.front()) != key(p.back()); P2 a = p[p.size() - 2], b = p.back(), c = f ? q[q.size() - 2] : q[1];
                        double cs = ((b.x - a.x) * (c.x - b.x) + (b.y - a.y) * (c.y - b.y)) / std::max(1e-18, dist(a, b) * dist(b, c));
                        if (cs > bc) { bc = cs; best = j; flip = f; }
                    }
                    if (best < 0) break;
                    used[best] = 1; auto q = L[best].p; if (flip) std::reverse(q.begin(), q.end());
                    p.insert(p.end(), q.begin() + 1, q.end());
                }
                std::reverse(p.begin(), p.end());
            }
            // Douglas-Peucker, 0.008 mm on paper, distance to the piece and not to its line (a ring seen edge-on folds back on itself)
            std::vector<char> keep(p.size(), 0); keep[0] = keep[p.size() - 1] = 1; std::vector<std::pair<int, int>> st{{0, (int)p.size() - 1}};
            while (!st.empty()) {
                auto [a, b] = st.back(); st.pop_back(); double m = .008, l = dist(p[a], p[b]); int w = -1;
                for (int k = a + 1; k < b; k++) { double q = l > 1e-9 ? std::clamp(((p[k].x - p[a].x) * (p[b].x - p[a].x) + (p[k].y - p[a].y) * (p[b].y - p[a].y)) / (l * l), 0., 1.) : 0, e = dist(p[k], P2{p[a].x + (p[b].x - p[a].x) * q, p[a].y + (p[b].y - p[a].y) * q}); if (e > m) { m = e; w = k; } }
                if (w > 0) { keep[w] = 1; st.push_back({a, w}); st.push_back({w, b}); }
            }
            Line n; n.layer = lay; for (size_t k = 0; k < p.size(); k++) if (keep[k]) n.p.push_back(p[k]);
            out.push_back(n);
        }
    }
    L.swap(out);
}

struct Painter {
    Ctx& c; Sheet& sh; View& v; const json& j; const std::vector<DrawBody>& B;
    bool hidden, tangent, shaded, hatch, lines; double zlo = 1e300, zhi = -1e300, eps = 0;
    std::vector<float> light; std::vector<unsigned char> onCap; std::vector<Cap> caps;
    struct PV { float x, y, z; }; std::vector<std::vector<PV>> pv;
    Painter(Ctx& c_, Sheet& s_, View& v_, const json& j_) : c(c_), sh(s_), v(v_), j(j_), B(*c_.bodies) { hidden = get(j, "hidden", false); tangent = get(j, "tangent", true); shaded = get(j, "shaded", false); hatch = get(j, "hatch", true); lines = get(j, "lines", true); }

    float shade(V3 n) const {
        static const double a = .92; V3 L1 = unit(v.d * .75 + v.u * .7 - v.r * .55), L2 = unit(v.d * .5 - v.u * .35 + v.r * .8); if (dot(n, v.d) < 0) n = n * -1;
        return (float)(.28 + .62 * a * std::max(0., dot(n, L1)) + .2 * std::max(0., dot(n, L2)) + .25 * std::pow(std::max(0., dot(n, unit(L1 + v.d))), 40.));
    }
    bool setup() {
        double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
        for (int b : v.body) { auto& g = c.geo[b]; for (int k = 0; k < 8; k++) { V3 p{k & 1 ? g.hi.x : g.lo.x, k & 2 ? g.hi.y : g.lo.y, k & 4 ? g.hi.z : g.lo.z}; P2 q = v.proj(p); double z = dot(p, v.d); x0 = std::min(x0, q.x); y0 = std::min(y0, q.y); x1 = std::max(x1, q.x); y1 = std::max(y1, q.y); zlo = std::min(zlo, z); zhi = std::max(zhi, z); } }
        if (v.round) { x0 = std::max(x0, v.cc.x - v.cr); y0 = std::max(y0, v.cc.y - v.cr); x1 = std::min(x1, v.cc.x + v.cr); y1 = std::min(y1, v.cc.y + v.cr); }
        x0 -= .5; y0 -= .5; x1 += .5; y1 += .5;
        if (v.body.empty() || x1 <= x0 + 1 || y1 <= y0 + 1) { c.warn.push_back("view " + v.id + ": nothing to draw"); return false; }
        v.res = std::min(get(j, "res", 24.), std::sqrt(1.6e8 / ((x1 - x0) * (y1 - y0)))); v.ox = x0; v.oy = y0; v.W = (int)std::ceil((x1 - x0) * v.res) + 2; v.H = (int)std::ceil((y1 - y0) * v.res) + 2;
        size_t n = (size_t)v.W * v.H; v.z.assign(n, -1e30f); v.id2.assign(n, -1); if (shaded) { light.assign(n, 0); onCap.assign(n, 0); }
        eps = .9 / (v.res * v.s) + (zhi - zlo) * 2e-6;
        for (auto& R : v.reg) if (R.cap) for (int i = 0; i < (int)R.pl.size(); i++) for (int b : v.body) if (!v.uncut.count(b)) { Cap k{b, &R, i, {}}; slice(c.geo[b], R.pl[i], k.s); if (!k.s.empty()) caps.push_back(std::move(k)); }
        pv.resize(v.body.size());
        parallel(c.threads, v.body.size(), [&](size_t i) { auto& g = c.geo[v.body[i]]; pv[i].resize(g.v.size()); for (size_t k = 0; k < g.v.size(); k++) { P2 q = v.proj(g.v[k]); pv[i][k] = {(float)((q.x - v.ox) * v.res), (float)((q.y - v.oy) * v.res), (float)dot(g.v[k], v.d)}; } });
        return true;
    }
    V3 px(double X, double Y, double z) const { return v.world(X / v.res + v.ox, Y / v.res + v.oy, z); }
    void band(int y0, int y1) {
        for (size_t i = 0; i < v.body.size(); i++) {
            int b = v.body[i]; auto& g = c.geo[b]; auto& p = pv[i]; bool cut = !v.reg.empty() && !v.uncut.count(b);
            for (auto& t : g.t) {
                PV a = p[t[0]], e = p[t[1]], f = p[t[2]]; float ymn = std::min({a.y, e.y, f.y}), ymx = std::max({a.y, e.y, f.y});
                if (ymx < y0 || ymn > y1 || std::max({a.x, e.x, f.x}) < 0 || std::min({a.x, e.x, f.x}) > v.W) continue;
                double A = (double)(e.x - a.x) * (f.y - a.y) - (double)(f.x - a.x) * (e.y - a.y); if (std::abs(A) < 1e-7) continue;
                float s0 = 0, s1 = 0, s2 = 0; bool lit = false; const PV* q[3] = {&a, &e, &f};
                for (int Y = std::max(y0, (int)std::ceil(ymn - .5f)), Y1 = std::min(y1 - 1, (int)std::floor(ymx - .5f)); Y <= Y1; Y++) {
                    double cy = Y + .5, lo = 1e30, hi = -1e30;
                    for (int k = 0; k < 3; k++) { auto &m = *q[k], &n = *q[(k + 1) % 3]; if ((m.y <= cy) == (n.y <= cy)) continue; double x = m.x + (cy - m.y) * (n.x - m.x) / (double)(n.y - m.y); lo = std::min(lo, x); hi = std::max(hi, x); }
                    for (int X = std::max(0, (int)std::ceil(lo - .5)), X1 = (int)std::min(v.W - 1., std::floor(hi - .5)); X <= X1; X++) {
                        double cx = X + .5, w1 = ((cx - a.x) * (f.y - a.y) - (f.x - a.x) * (cy - a.y)) / A, w2 = ((e.x - a.x) * (cy - a.y) - (cx - a.x) * (e.y - a.y)) / A, z = a.z + w1 * (e.z - a.z) + w2 * (f.z - a.z);
                        size_t o = (size_t)Y * v.W + X; if (z <= v.z[o] || (cut && removed(v, b, px(cx, cy, z), 0))) continue;
                        v.z[o] = (float)z; v.id2[o] = b;
                        if (shaded) { if (!lit) { s0 = shade(g.n[t[0]]); s1 = shade(g.n[t[1]]); s2 = shade(g.n[t[2]]); lit = true; } light[o] = (float)(s0 + w1 * (s1 - s0) + w2 * (s2 - s0)); onCap[o] = 0; }
                    }
                }
            }
        }
        for (auto& k : caps) {
            const Plane3& pl = k.reg->pl[k.plane]; double nd = dot(pl.n, v.d), z0 = dot(pl.p, v.d); if (std::abs(nd) < 1e-4) continue;
            std::vector<std::vector<double>> X(y1 - y0);
            for (auto& s : k.s) {
                P2 a = v.proj(s[0]), e = v.proj(s[1]); double ax = (a.x - v.ox) * v.res, ay = (a.y - v.oy) * v.res, ex = (e.x - v.ox) * v.res, ey = (e.y - v.oy) * v.res;
                for (int Y = std::max(y0, (int)std::floor(std::min(ay, ey) - .5)); Y < y1 && Y + .5 <= std::max(ay, ey) + 1; Y++) { double cy = Y + .5; if ((ay <= cy) != (ey <= cy)) X[Y - y0].push_back(ax + (cy - ay) * (ex - ax) / (ey - ay)); }
            }
            float lc = shaded ? .5f + .5f * (float)std::abs(nd) : 0;
            for (int Y = y0; Y < y1; Y++) {
                auto& x = X[Y - y0]; std::sort(x.begin(), x.end());
                for (size_t q = 0; q + 1 < x.size(); q += 2) for (int Xp = std::max(0, (int)std::ceil(x[q] - .5)), Xe = (int)std::min(v.W - 1., std::floor(x[q + 1] - .5)); Xp <= Xe; Xp++) {
                    double z = z0 - dot(px(Xp + .5, Y + .5, z0) - pl.p, pl.n) / nd; size_t o = (size_t)Y * v.W + Xp; if (z < v.z[o] - eps * .4) continue;
                    if (removed(v, k.body, px(Xp + .5, Y + .5, z), 0, k.reg, k.plane)) continue;
                    v.z[o] = (float)z; v.id2[o] = k.body; if (shaded) { light[o] = lc; onCap[o] = 1; }
                }
            }
        }
    }
    std::vector<std::array<float, 3>> paints() const {   // own colours, or those of the view: colors: [{bodies, color:[r,g,b]}]
        std::vector<std::array<float, 3>> C; for (auto& b : B) C.push_back({b.color[0], b.color[1], b.color[2]});
        for (auto& q : j.value("colors", json::array())) for (size_t i = 0; i < B.size(); i++) if (listed(q, "bodies", B[i].name)) for (int m = 0; m < 3; m++) C[i][m] = q.at("color").at(m).get<float>();
        return C;
    }
    void picture() {   // studio light, contact shadow from the depth buffer, half of the buffer size
        Image im; im.pw = v.W / 2; im.ph = v.H / 2; im.x = v.ox; im.y = v.oy; im.w = im.pw * 2 / v.res; im.h = im.ph * 2 / v.res; im.rgb.assign((size_t)im.pw * im.ph * 3, 255);
        auto col = paints(); double gain = get(j, "light", 1.0), bgc = sh.dark ? 9 : 255, rad = std::max(6., 1.6 * v.res), zs = v.res * v.s / rad;
        parallel(c.threads, im.ph, [&](size_t y) {
            for (int x = 0; x < im.pw; x++) {
                double R[3] = {0, 0, 0}; int bg = 0;
                for (int q = 0; q < 4; q++) {
                    int X = 2 * x + (q & 1), Y = 2 * (int)y + (q >> 1); size_t o = (size_t)Y * v.W + X; int b = v.id2[o];
                    if (b < 0 || (v.round && std::hypot(v.ox + X / v.res - v.cc.x, v.oy + Y / v.res - v.cc.y) > v.cr)) { bg++; continue; }
                    double oc = 0;
                    if (!onCap[o]) {
                        for (int a = 0; a < 12; a++) { double an = a * PI / 6 + q * .26, rr = rad * (a % 3 + 1) / 3; int X2 = X + (int)(rr * std::cos(an)), Y2 = Y + (int)(rr * std::sin(an)); if (X2 < 0 || Y2 < 0 || X2 >= v.W || Y2 >= v.H) continue; double dz = (v.z[(size_t)Y2 * v.W + X2] - v.z[o]) * zs; if (dz > .25) oc += std::min(1., dz) / (1 + dz * .25); }
                        oc = std::min(.62, oc / 12 * 1.1);
                    }
                    double k = light[o] * (1 - oc) * gain; for (int m = 0; m < 3; m++) R[m] += std::min(1., (double)col[b][m] * k);
                }
                for (int m = 0; m < 3; m++) im.rgb[((im.ph - 1 - y) * im.pw + x) * 3 + m] = (unsigned char)std::min(255., (R[m] * 255 + bg * bgc) / 4);
            }
        });
        sh.images.push_back(std::move(im));
    }
    bool visible(double X, double Y, double z, int w = 1) const {
        int x = (int)X, y = (int)Y; if (x < w || y < w || x >= v.W - w || y >= v.H - w) return true;
        float m = 1e30f; for (int a = -w; a <= w; a++) for (int b = -w; b <= w; b++) m = std::min(m, v.z[(size_t)(y + a) * v.W + x + b]);
        return z + eps >= m;
    }
    // split a model polyline into visible and hidden runs on the sheet
    void trace(const std::vector<V3>& P, int body, int lay, std::vector<Line>& out, std::vector<P2>* snap, const Region* reg = nullptr, int plane = -1, int wide = 1) const {
        std::vector<P2> run; int cur = 2; bool tiny = P.size() > 2;
        auto flush = [&] { if (run.size() > 1 && cur < 2) { double q = 0; for (size_t i = 1; i < run.size(); i++) q += dist(run[i], run[i - 1]); if (q > 2.5 / v.res || !tiny) out.push_back({run, cur ? (int)HIDDEN : lay}); } run.clear(); };
        for (size_t i = 0; i + 1 < P.size(); i++) {
            P2 a = v.proj(P[i]), b = v.proj(P[i + 1]); double za = dot(P[i], v.d), zb = dot(P[i + 1], v.d); int n = std::max(1, (int)std::ceil(dist(a, b) * v.res * .9)); std::vector<char> st(n);
            for (int k = 0; k < n; k++) {
                double f = (k + .5) / n; P2 q{a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f};
                st[k] = removed(v, body, P[i] + (P[i + 1] - P[i]) * f, 1e-6, reg, plane) || (v.round && dist(q, v.cc) > v.cr) ? 2 : visible((q.x - v.ox) * v.res, (q.y - v.oy) * v.res, za + (zb - za) * f, wide) ? 0 : 1;
            }
            for (int k = 0; k < n;) { int e = k; while (e < n && st[e] == st[k]) e++; if (st[k] == 1 && e - k < 3 && k > 0 && e < n && st[k - 1] == 0) std::fill(st.begin() + k, st.begin() + e, 0); k = e; }   // close pinholes
            for (int k = 0; k < n;) {
                int e = k; while (e < n && st[e] == st[k]) e++;
                P2 p{a.x + (b.x - a.x) * k / n, a.y + (b.y - a.y) * k / n}, q{a.x + (b.x - a.x) * e / n, a.y + (b.y - a.y) * e / n};
                if (st[k] != cur) { flush(); cur = st[k]; }
                if (cur < 2) { if (run.empty()) run.push_back(p); run.push_back(q); }
                if (cur == 0 && snap) { if (k == 0 && i == 0) snap->push_back(p); if (e == n && i + 2 == P.size()) snap->push_back(q); }
                k = e;
            }
        }
        flush();
    }
    void strokes() {
        size_t nb = v.body.size(); std::vector<std::vector<Line>> out(nb + caps.size()); std::vector<std::vector<P2>> sn(nb + caps.size());
        parallel(c.threads, nb, [&](size_t i) {
            int b = v.body[i]; auto& g = c.geo[b]; auto& o = out[i];
            for (auto& e : g.e) {
                bool sm = e.smooth; if (sm && !e.n.empty()) { double q = 0; for (auto& n : e.n) q = std::max(q, std::abs(dot(n, v.d))); if (q < 4e-3) sm = false; }   // a rounding that ends edge-on is the outline
                if (!sm || tangent) trace(e.p, b, sm ? TANGENT : VISIBLE, o, &sn[i]);
            }
            for (size_t ti = 0; ti < g.t.size(); ti++) {   // silhouettes: where the surface normal turns away from the viewer
                if (g.flat[ti]) continue;
                auto& t = g.t[ti]; double s[3]; for (int k = 0; k < 3; k++) s[k] = dot(g.n[t[k]], v.d);
                if (((s[0] > 0) == (s[1] > 0) && (s[1] > 0) == (s[2] > 0)) || std::max({std::abs(s[0]), std::abs(s[1]), std::abs(s[2])}) < 2e-3) continue;
                std::vector<V3> q; for (int k = 0; k < 3; k++) { int a = t[k], e = t[(k + 1) % 3]; double p = s[k], r = s[(k + 1) % 3]; if ((p > 0) != (r > 0)) q.push_back(g.v[a] + (g.v[e] - g.v[a]) * (p / (p - r))); }
                if (q.size() == 2) trace(q, b, VISIBLE, o, nullptr, nullptr, -1, 2);   // the surface falls away steeply here: look one pixel further
            }
            joinLines(o);
        });
        std::map<int, int> hn; for (auto& k : caps) hn.emplace(k.body, (int)hn.size());
        parallel(c.threads, caps.size(), [&](size_t i) { section(caps[i], hn[caps[i].body], out[nb + i], sn[nb + i]); });
        for (auto& o : out) for (auto& l : o) {
            if (l.layer == HIDDEN && !hidden) continue;
            for (auto& p : l.p) { v.lo = {std::min(v.lo.x, p.x), std::min(v.lo.y, p.y)}; v.hi = {std::max(v.hi.x, p.x), std::max(v.hi.y, p.y)}; }
            sh.lines.push_back(std::move(l));
        }
        for (auto& s : sn) v.snap.insert(v.snap.end(), s.begin(), s.end());
    }
    // corners that dimensions may take: where the true edge curves meet a cutting plane, and the outermost points of circles
    void corners() {
        std::vector<std::vector<P2>> out(v.body.size());
        parallel(c.threads, v.body.size(), [&](size_t i) {
            int b = v.body[i]; auto& g = c.geo[b]; bool cut = !v.uncut.count(b);
            auto add = [&](V3 p, const Region* R, int k) { if (removed(v, b, p, 1e-5, R, k)) return; P2 q = v.proj(p); if (v.round && dist(q, v.cc) > v.cr) return; if (visible((q.x - v.ox) * v.res, (q.y - v.oy) * v.res, dot(p, v.d), 2)) out[i].push_back(q); };
            for (auto& e : g.e) {
                if (e.edge.IsNull()) continue;
                try {
                    BRepAdaptor_Curve C(e.edge); auto at = [&](double t) { gp_Pnt q = C.Value(t); return V3{q.X(), q.Y(), q.Z()}; };
                    if (C.GetType() == GeomAbs_Circle && C.LastParameter() - C.FirstParameter() > 6.28) { gp_Circ o = C.Circle(); V3 m{o.Location().X(), o.Location().Y(), o.Location().Z()}, a{o.Axis().Direction().X(), o.Axis().Direction().Y(), o.Axis().Direction().Z()}; for (V3 w : {v.r, v.u}) { V3 z = w - a * dot(w, a); if (len(z) > 1e-6) { z = unit(z) * o.Radius(); add(m + z, nullptr, -1); add(m - z, nullptr, -1); } } }
                    if (cut && e.t.size() == e.p.size()) for (auto& R : v.reg) if (R.cap) for (int k = 0; k < (int)R.pl.size(); k++) for (size_t s = 0; s + 1 < e.p.size(); s++) {
                        auto& pl = R.pl[k]; double t0 = e.t[s], t1 = e.t[s + 1], h0 = dot(at(t0) - pl.p, pl.n), h1 = dot(at(t1) - pl.p, pl.n); if ((h0 > 0) == (h1 > 0)) continue;
                        for (int q = 0; q < 48; q++) { double t = (t0 + t1) / 2, h = dot(at(t) - pl.p, pl.n); if ((h > 0) == (h0 > 0)) t0 = t; else t1 = t; } add(at((t0 + t1) / 2), &R, k);
                    }
                } catch (...) {}
            }
        });
        for (auto& o : out) v.exact.insert(v.exact.end(), o.begin(), o.end());
    }
    void section(const Cap& k, int no, std::vector<Line>& o, std::vector<P2>& sn) const {   // outline and hatching of one cut face
        const Plane3& pl = k.reg->pl[k.plane]; double nd = dot(pl.n, v.d), z0 = dot(pl.p, v.d); if (std::abs(nd) < .05) return;
        std::vector<Line> ol; for (auto& s : k.s) trace({s[0], s[1]}, k.body, VISIBLE, ol, nullptr, k.reg, k.plane);
        joinLines(ol);
        for (auto& l : ol) if (l.layer == VISIBLE) {
            for (size_t q = 0; q < l.p.size(); q++) { bool corner = q == 0 || q + 1 == l.p.size(); if (!corner) { P2 a = l.p[q - 1], b = l.p[q], e = l.p[q + 1]; corner = ((b.x - a.x) * (e.x - b.x) + (b.y - a.y) * (e.y - b.y)) / std::max(1e-12, dist(a, b) * dist(b, e)) < .94; } if (corner) sn.push_back(l.p[q]); }
            o.push_back(l);
        }
        if (!hatch || listed(j, "nohatch", B[k.body].name)) return;
        std::vector<std::array<P2, 2>> S; double per = 0, ar = 0; for (auto& s : k.s) { S.push_back({v.proj(s[0]), v.proj(s[1])}); per += dist(S.back()[0], S.back()[1]); }
        auto runs = [&](double ang, double pit, double off, bool draw) {
            double cx = std::cos(ang), sx = std::sin(ang), tot = 0; std::map<long, std::vector<double>> R;
            for (auto& s : S) {
                double u0 = s[0].x * cx + s[0].y * sx, w0 = -s[0].x * sx + s[0].y * cx - off, u1 = s[1].x * cx + s[1].y * sx, w1 = -s[1].x * sx + s[1].y * cx - off;
                for (long n = (long)std::floor(std::min(w0, w1) / pit); n * pit <= std::max(w0, w1) + pit; n++) { double W = n * pit; if ((w0 <= W) != (w1 <= W)) R[n].push_back(u0 + (W - w0) * (u1 - u0) / (w1 - w0)); }
            }
            for (auto& kv : R) {
                auto& x = kv.second; std::sort(x.begin(), x.end()); double W = kv.first * pit + off;
                auto w3 = [&](double U) { V3 g = v.world(U * cx - W * sx, U * sx + W * cx, z0); return g - v.d * (dot(g - pl.p, pl.n) / nd); };
                for (size_t q = 0; q + 1 < x.size(); q += 2) { tot += (x[q + 1] - x[q]) * pit; if (draw && x[q + 1] - x[q] > .02) trace({w3(x[q]), w3(x[q + 1])}, k.body, HATCH, o, nullptr, k.reg, k.plane); }
            }
            return tot;
        };
        ar = runs(PI / 4, .4, 0, false); double thick = per > 0 ? 2 * ar / per : 1; static const double SP[] = {1, 1.35, .8, 1.6, 1.15};   // neighbours differ in direction and spacing (ISO 128-3)
        if (thick < .4) runs(PI / 4, sh.thin * .8, 0, true);   // thin walls are filled
        else runs((no & 1 ? -1 : 1) * PI / 4 + ((no / 2) % 3 == 2 ? PI / 12 : 0), std::max(.7, std::min(std::min(3.2, std::max(1., std::sqrt(ar) * .13)), thick * .9) * SP[(no / 2) % 5]), .37 * no, true);
    }
    void axes() {   // centre lines of the round faces that can be seen
        struct A2 { P2 a, b; double r; bool dot; }; std::vector<A2> M;
        for (int b : v.body) if (v.seen.count(b)) for (auto& x : c.geo[b].ax) {
            double q = std::abs(dot(x.d, v.d)); if (!x.full || x.r * v.s < .8) continue;
            A2 a{v.proj(x.p + x.d * x.a), v.proj(x.p + x.d * x.b), x.r * v.s, q > .9999}; if (!a.dot && q > 1e-3) continue;
            bool m = false;
            for (auto& o : M) {
                if (o.dot != a.dot) continue;
                if (a.dot) { if (dist(a.a, o.a) < .15) { o.r = std::max(o.r, a.r); m = true; } }
                else {
                    double l = dist(o.a, o.b), dx = (o.b.x - o.a.x) / l, dy = (o.b.y - o.a.y) / l; auto off = [&](P2 p) { return std::abs((p.x - o.a.x) * dy - (p.y - o.a.y) * dx); };
                    if (l > 1e-6 && off(a.a) < .12 && off(a.b) < .12) { double t0 = 0, t1 = l; for (P2 p : {a.a, a.b}) { double t = (p.x - o.a.x) * dx + (p.y - o.a.y) * dy; t0 = std::min(t0, t); t1 = std::max(t1, t); } P2 z = o.a; o.a = {z.x + dx * t0, z.y + dy * t0}; o.b = {z.x + dx * t1, z.y + dy * t1}; o.r = std::max(o.r, a.r); m = true; }
                }
                if (m) break;
            }
            if (!m && (a.dot || dist(a.a, a.b) > 1e-6)) M.push_back(a);
        }
        for (auto& o : M) {
            if (v.round && dist(o.a, v.cc) > v.cr) continue;
            double e = std::min(3., 1 + o.r * .12);
            if (o.dot) { seg(sh, o.a.x - o.r - e, o.a.y, o.a.x + o.r + e, o.a.y, CENTER); seg(sh, o.a.x, o.a.y - o.r - e, o.a.x, o.a.y + o.r + e, CENTER); }
            else { double l = dist(o.a, o.b), dx = (o.b.x - o.a.x) / l * e, dy = (o.b.y - o.a.y) / l * e; seg(sh, o.a.x - dx, o.a.y - dy, o.b.x + dx, o.b.y + dy, CENTER); }
        }
    }
    void run() {
        if (!setup()) return;
        int N = (int)c.threads * 3, st = v.H / N + 1; parallel(c.threads, N, [&](size_t i) { if ((int)i * st < v.H) band((int)i * st, std::min(v.H, ((int)i + 1) * st)); });
        std::vector<size_t> n(B.size(), 0); for (int i : v.id2) if (i >= 0) n[i]++;
        for (size_t i = 0; i < n.size(); i++) if (n[i] > 6) v.seen.insert((int)i);
        if (shaded) picture();
        if (lines) { strokes(); corners(); }
        if (v.lo.x > v.hi.x) { v.lo = {v.ox, v.oy}; v.hi = {v.ox + v.W / v.res, v.oy + v.H / v.res}; }
        if (v.round) { sh.lines.push_back(arcLine(v.cc.x, v.cc.y, v.cr, DIM)); v.lo = {v.cc.x - v.cr, v.cc.y - v.cr}; v.hi = {v.cc.x + v.cr, v.cc.y + v.cr}; }
        if (get(j, "axes", false)) axes();
    }
};
