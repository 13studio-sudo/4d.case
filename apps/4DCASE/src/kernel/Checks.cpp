// 4D CASE - can it be made? See Checks.h
#include "kernel/Checks.h"
#include "kernel/Mesher.h"
#include "kernel/Part.h"
#include "api/AsmApi.h"
#include "core/Util.h"
#include <BRepAdaptor_Surface.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <algorithm>
#include <cmath>
#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>

namespace c4d {
static V3 vmin(const V3& a, const V3& b) { return V3(std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)); }
static V3 vmax(const V3& a, const V3& b) { return V3(std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)); }

TriTree::TriTree(const MeshData& m) {
    auto P = [&](uint32_t i) { return V3(m.pos[i * 3], m.pos[i * 3 + 1], m.pos[i * 3 + 2]); };
    tri.reserve(m.idx.size() / 3);
    for (size_t k = 0; k + 2 < m.idx.size(); k += 3) {
        Tri t{P(m.idx[k]), P(m.idx[k + 1]), P(m.idx[k + 2]), {}}; t.n = (t.b - t.a).cross(t.c - t.a);
        double l = t.n.len(); if (l < 1e-14) continue; t.n = t.n * (1 / l); tri.push_back({{(float)t.a.x, (float)t.a.y, (float)t.a.z, (float)t.b.x, (float)t.b.y, (float)t.b.z, (float)t.c.x, (float)t.c.y, (float)t.c.z, (float)t.n.x, (float)t.n.y, (float)t.n.z}});
    }
    if (tri.empty()) return;
    nd.reserve(tri.size() / 2); build(0, (int)tri.size()); lo = nd[0].lo; hi = nd[0].hi;
}
int TriTree::build(int a, int b) {
    int me = (int)nd.size(); nd.push_back({}); V3 l(1e300, 1e300, 1e300), h = l * -1.0, cl = l, ch = h;
    for (int i = a; i < b; i++) { const Tri t = tri[i].get(); l = vmin(l, vmin(t.a, vmin(t.b, t.c))); h = vmax(h, vmax(t.a, vmax(t.b, t.c))); V3 c = (t.a + t.b + t.c) * (1.0 / 3); cl = vmin(cl, c); ch = vmax(ch, c); }
    nd[me].lo = l; nd[me].hi = h; nd[me].a = a; nd[me].b = b; if (b - a <= 6) return me;
    V3 s = ch - cl; int ax = s.x >= s.y && s.x >= s.z ? 0 : s.y >= s.z ? 1 : 2; int mid = (a + b) / 2;
    std::nth_element(tri.begin() + a, tri.begin() + mid, tri.begin() + b, [&](const Small& p, const Small& q) { return p.v[ax] + p.v[ax + 3] + p.v[ax + 6] < q.v[ax] + q.v[ax + 3] + q.v[ax + 6]; });
    int L = build(a, mid), R = build(mid, b); nd[me].l = L; nd[me].r = R; return me;
}
static bool boxHit(const V3& o, const V3& inv, const V3& lo, const V3& hi, double len) {
    double x0 = (lo.x - o.x) * inv.x, x1 = (hi.x - o.x) * inv.x, y0 = (lo.y - o.y) * inv.y, y1 = (hi.y - o.y) * inv.y, z0 = (lo.z - o.z) * inv.z, z1 = (hi.z - o.z) * inv.z;
    double a = std::max({std::min(x0, x1), std::min(y0, y1), std::min(z0, z1)}), b = std::min({std::max(x0, x1), std::max(y0, y1), std::max(z0, z1)});
    return b >= std::max(0.0, a) - 1e-9 && a <= len;
}
static V3 invOf(const V3& d) { auto f = [](double v) { return 1 / (std::fabs(v) < 1e-12 ? 1e-12 : v); }; return V3(f(d.x), f(d.y), f(d.z)); }
template <class T> static double triHit(const T& t, const V3& o, const V3& d) {
    V3 e1 = t.b - t.a, e2 = t.c - t.a, h = d.cross(e2); double q = e1.dot(h); if (std::fabs(q) < 1e-14) return -1;
    V3 w = o - t.a; double u = w.dot(h) / q; if (u < -1e-9 || u > 1 + 1e-9) return -1; V3 z = w.cross(e1); double v = d.dot(z) / q; if (v < -1e-9 || u + v > 1 + 1e-9) return -1; return e2.dot(z) / q;
}
double TriTree::exit(const V3& o, const V3& d, double len, V3& n) const {
    if (nd.empty()) return -1; V3 inv = invOf(d); int st[96], k = 0; st[k++] = 0; double best = -1;
    while (k) { const Node& q = nd[st[--k]]; if (!boxHit(o, inv, q.lo, q.hi, best < 0 ? len : best)) continue;
        if (q.l < 0) { for (int i = q.a; i < q.b; i++) { const Tri T = tri[i].get(); if (T.n.dot(d) <= 1e-6) continue; double t = triHit(T, o, d); if (t > 0 && t <= len && (best < 0 || t < best)) { best = t; n = T.n; } } }
        else { st[k++] = q.l; st[k++] = q.r; } }
    return best;
}
bool TriTree::parity(const V3& p, const V3& d) const {
    V3 inv = invOf(d); int st[96], k = 0, c = 0; st[k++] = 0;
    while (k) { const Node& q = nd[st[--k]]; if (!boxHit(p, inv, q.lo, q.hi, 1e300)) continue; if (q.l < 0) { for (int i = q.a; i < q.b; i++) if (triHit(tri[i].get(), p, d) > 0) c++; } else { st[k++] = q.l; st[k++] = q.r; } }
    return c & 1;
}
bool TriTree::inside(const V3& p) const {
    if (nd.empty() || p.x < lo.x || p.y < lo.y || p.z < lo.z || p.x > hi.x || p.y > hi.y || p.z > hi.z) return false;
    bool a = parity(p, V3(0.5377, 0.2811, 0.7949)), b = parity(p, V3(-0.3193, 0.8711, 0.3733)); return a == b ? a : parity(p, V3(0.1731, -0.6127, 0.7711));
}

// ---------------------------------------------------------------- walls
std::vector<ThinSpot> thinWalls(const MeshData& m, double minT, double minArea) {
    std::vector<ThinSpot> out; TriTree T(m); if (T.empty()) return out;
    double area = 0; auto P = [&](uint32_t i) { return V3(m.pos[i * 3], m.pos[i * 3 + 1], m.pos[i * 3 + 2]); };
    for (size_t k = 0; k + 2 < m.idx.size(); k += 3) area += (P(m.idx[k + 1]) - P(m.idx[k])).cross(P(m.idx[k + 2]) - P(m.idx[k])).len() / 2;
    double step = std::max(std::min(0.3, minT * 0.4), std::sqrt(area / 400000));                   // sample distance, at most about 400 000 samples
    struct S { V3 p, n; double t, a; }; std::vector<S> thin;
    for (size_t k = 0; k + 2 < m.idx.size(); k += 3) {
        V3 a = P(m.idx[k]), b = P(m.idx[k + 1]), c = P(m.idx[k + 2]), n = (b - a).cross(c - a); double l = n.len(); if (l < 1e-12) continue; n = n * (1 / l);
        double la = (c - b).len(), lb = (a - c).len(), lc = (b - a).len(); if (la >= lb && la >= lc) { V3 t = a; a = b; b = c; c = t; } else if (lb >= la && lb >= lc) { V3 t = c; c = b; b = a; a = t; }   // a-b is the longest edge
        double e = (b - a).len(), h = l / e; int rows = std::max(1, std::min(600, (int)std::ceil(h / step)));                                                                                    // rows along it: long slivers need few samples
        for (int j = 0; j < rows; j++) { double v = (j + 0.5) / rows; V3 r0 = a + (c - a) * v, r1 = b + (c - b) * v; int q = std::max(1, std::min(2000, (int)std::ceil(e * (1 - v) / step))); double sa = e * (1 - v) * h / rows / q;
            for (int i = 0; i < q; i++) { V3 p = r0 + (r1 - r0) * ((i + 0.5) / q), nn; double t = T.exit(p - n * 1e-4, n * -1.0, minT, nn);
                if (t >= 0 && nn.dot(n) < -0.92) thin.push_back({p, n, t + 1e-4, sa}); } }              // the far side must look the other way: a corner or a cutting edge is no wall
    }
    if (thin.empty()) return out;
    // neighbours within a few sample steps make one place
    double cell = std::max(step * 2.5, 0.6); std::unordered_map<long long, std::vector<int>> g; auto K = [&](const V3& p, int dx, int dy, int dz) { return ((long long)(std::floor(p.x / cell) + dx + 100000) << 42) ^ ((long long)(std::floor(p.y / cell) + dy + 100000) << 21) ^ (long long)(std::floor(p.z / cell) + dz + 100000); };
    for (size_t i = 0; i < thin.size(); i++) g[K(thin[i].p, 0, 0, 0)].push_back((int)i);
    std::vector<int> id(thin.size(), -1);
    for (size_t i = 0; i < thin.size(); i++) { if (id[i] >= 0) continue; int me = (int)out.size(); ThinSpot s; s.t = 1e300; std::vector<int> todo{(int)i}; id[i] = me;
        while (!todo.empty()) { int k = todo.back(); todo.pop_back(); auto& q = thin[k]; s.area += q.a / 2; if (q.t < s.t) { s.t = q.t; s.at = q.p - q.n * (q.t / 2); s.n = q.n; }
            for (int x = -1; x <= 1; x++) for (int y = -1; y <= 1; y++) for (int z = -1; z <= 1; z++) { auto it = g.find(K(q.p, x, y, z)); if (it == g.end()) continue; auto& L = it->second; for (size_t w = 0; w < L.size();) { if (id[L[w]] < 0 && (thin[L[w]].p - q.p).len() < cell) { id[L[w]] = me; todo.push_back(L[w]); L[w] = L.back(); L.pop_back(); } else w++; } } }
        out.push_back(s); }
    out.erase(std::remove_if(out.begin(), out.end(), [&](const ThinSpot& s) { return s.area < minArea; }), out.end());
    std::sort(out.begin(), out.end(), [](const ThinSpot& a, const ThinSpot& b) { return a.t < b.t; }); return out;
}

double leastWall(const std::string& mat) {
    std::string s; for (char c : mat) s += (char)std::tolower((unsigned char)c); auto has = [&](const char* k) { return s.find(k) != std::string::npos; };
    if (has("rubber") || has("silicone") || has("foam") || has("tpu")) return 0.6;
    if (has("nylon") || has("pa12") || has("plastic") || has("abs") || has("pla") || has("pom") || has("resin") || has("petg")) return 1.0;
    if (has("carbon") || has("glass") || has("wood")) return 1.0;
    return 0.6;                                                                                     // metals, milled or turned
}

// ---------------------------------------------------------------- screws
static bool screwSize(const std::string& n, double& d, double& L) {                                 // "... screw ... M3x10"
    std::string s; for (char c : n) s += (char)std::tolower((unsigned char)c); if (s.find("screw") == std::string::npos && s.find("bolt") == std::string::npos) return false;
    for (size_t i = 0; i + 1 < s.size(); i++) if (s[i] == 'm' && std::isdigit((unsigned char)s[i + 1]) && (i == 0 || s[i - 1] == ' ')) { char* e = nullptr; d = std::strtod(s.c_str() + i + 1, &e); if (*e != 'x') return false; L = std::strtod(e + 1, nullptr); return d > 0.9 && d < 40 && L > 1; }
    return false;
}
ScrewReport checkScrews(const ModelState& st, double wall, double need, const std::vector<std::string>& skip) {
    ScrewReport R; std::map<int, std::shared_ptr<TriTree>> tree; std::vector<const Body*> job, solid; std::mutex mx;
    auto skipped = [&](const std::string& n) { for (auto& s : skip) if (s == n || asmGlob(s, n)) return true; return false; };
    for (auto& b : st.bodies) { if (b.shape.IsNull() || b.surface || skipped(b.name)) continue; ensureMesh(const_cast<Body&>(b)); if (!b.mesh) continue; double d, L; if (screwSize(b.name, d, L)) job.push_back(&b); else { solid.push_back(&b); tree[b.id]; } }
    auto many = [](size_t n, const std::function<void(size_t)>& f) { std::atomic<size_t> nx{0}; std::vector<std::thread> th; for (int k = 0; k < 6; k++) th.emplace_back([&] { for (;;) { size_t i = nx++; if (i >= n) break; f(i); } }); for (auto& t : th) t.join(); };
    many(solid.size(), [&](size_t i) { tree.at(solid[i]->id) = std::make_shared<TriTree>(*solid[i]->mesh); });
    many(job.size(), [&](size_t ji) { const Body& b = *job[ji]; double d = 0, L = 0; screwSize(b.name, d, L);
        gp_Ax1 ax; bool ok = false; for (TopExp_Explorer ex(b.shape, TopAbs_FACE); ex.More() && !ok; ex.Next()) { BRepAdaptor_Surface s(TopoDS::Face(ex.Current())); if (s.GetType() == GeomAbs_Cylinder) { ax = s.Cylinder().Axis(); ok = true; } else if (s.GetType() == GeomAbs_Cone) { ax = s.Cone().Axis(); ok = true; } } if (!ok) return; { std::lock_guard<std::mutex> l(mx); R.screws++; }
        V3 o(ax.Location().X(), ax.Location().Y(), ax.Location().Z()), z(ax.Direction().X(), ax.Direction().Y(), ax.Direction().Z()); double h0 = 1e300, h1 = -1e300, r0 = 0, r1 = 0; auto& pp = b.mesh->pos;
        for (size_t i = 0; i + 2 < pp.size(); i += 3) { double h = (V3(pp[i], pp[i + 1], pp[i + 2]) - o).dot(z); h0 = std::min(h0, h); h1 = std::max(h1, h); }
        for (size_t i = 0; i + 2 < pp.size(); i += 3) { V3 v = V3(pp[i], pp[i + 1], pp[i + 2]) - o; double h = v.dot(z), r = (v - z * h).len(); if (h < h0 + 0.6) r0 = std::max(r0, r); if (h > h1 - 0.6) r1 = std::max(r1, r); }
        bool headTop = r1 >= r0; V3 tip = o + z * (headTop ? h0 : h1), up = headTop ? z : z * -1.0;  // from the tip towards the head
        V3 x = std::fabs(up.x) < 0.8 ? V3(1, 0, 0) : V3(0, 1, 0); x = x - up * x.dot(up); x = x * (1 / x.len()); V3 y = up.cross(x); double rr = d / 2, hold = 0; bool nut = false; const int N = 24; const double ds = 0.4;
        std::vector<const Body*> near; for (auto* qp : solid) { auto& q = *qp; auto& t = *tree.at(q.id); if (t.empty()) continue; V3 lo = vmin(tip, tip + up * L) - V3(1, 1, 1) * (rr + 2), hi = vmax(tip, tip + up * L) + V3(1, 1, 1) * (rr + 2); if (t.lo.x > hi.x || t.hi.x < lo.x || t.lo.y > hi.y || t.hi.y < lo.y || t.lo.z > hi.z || t.hi.z < lo.z) continue; near.push_back(&q); }
        struct Bad { int n = 0; double best = 0; V3 at; }; std::map<std::string, Bad> open, thin;
        for (double h = ds / 2; h < L; h += ds) for (const Body* q : near) { auto& t = *tree.at(q->id); int in = 0, wl = 0, th = 0; V3 miss, missW; { int any = 0; for (int k = 0; k < N; k += 6) { double a = 2 * M_PI * k / N; any += t.inside(tip + up * h + (x * std::cos(a) + y * std::sin(a)) * (rr + 0.18)); } if (any < 2) continue; } 
            for (int k = 0; k < N; k++) { double a = 2 * M_PI * k / N; V3 u = x * std::cos(a) + y * std::sin(a), c = tip + up * h; if (t.inside(c + u * (rr - 0.12 * d / 3))) th++; if (t.inside(c + u * (rr + 0.18))) in++; else miss = c + u * rr; if (t.inside(c + u * (rr + wall))) wl++; else missW = c + u * rr; }
            if (th > N * 0.9) { hold += ds; std::string l = q->name; for (auto& ch : l) ch = (char)std::tolower((unsigned char)ch); if (l.find("nut") != std::string::npos) nut = true; }                                                            // the thread cuts into this part: it holds here
            if (in > N * 0.6 && in < N) { auto& e = open[q->name]; e.n++; if (N - in > e.best) { e.best = N - in; e.at = miss; } }
            else if (in == N && wl < N && wl > 1) { auto& e = thin[q->name]; e.n++; if (N - wl > e.best) { e.best = N - wl; e.at = missW; } } }
        std::lock_guard<std::mutex> l(mx); for (auto& kv : open) if (kv.second.n >= 2) R.spots.push_back({b.name, kv.first, "open", kv.second.at, kv.second.n * ds});
        for (auto& kv : thin) if (kv.second.n >= 2 && !open.count(kv.first)) R.spots.push_back({b.name, kv.first, "thin", kv.second.at, kv.second.n * ds});
        if (hold < (nut ? std::min(need, 0.7) : need) * d - 0.05) R.spots.push_back({b.name, "", "short", tip, hold});
    });
    std::sort(R.spots.begin(), R.spots.end(), [](const ScrewSpot& p, const ScrewSpot& q) { return p.what != q.what ? p.what < q.what : p.screw < q.screw; }); return R;
}
}
