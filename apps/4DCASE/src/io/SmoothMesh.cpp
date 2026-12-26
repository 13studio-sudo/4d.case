// Display of imported triangle meshes (STL, OBJ, FBX): corners are welded, normals are weighted by angle and area and
// split at sharp edges, and edges that run along a curve are divided on that curve, so a 36-sided wheel looks round.
// The mesh of the body itself is never changed: export, CFD and measuring use the original triangles.
#include "io/SceneIO.h"
#include "kernel/Model.h"
#include "core/Util.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace c4d {
namespace io {
namespace {
struct V { double x = 0, y = 0, z = 0; };
V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V operator*(V a, double k) { return {a.x * k, a.y * k, a.z * k}; }
double dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double len(V a) { return std::sqrt(dot(a, a)); }
V unit(V a) { double l = len(a); return l > 1e-300 ? a * (1 / l) : V{}; }
struct Tri { uint32_t v[3]; V n[3]; int src; };
struct Edge { int a = -1, b = -1; uint32_t mid = UINT32_MAX; std::vector<int> more; };   // a, b, more: 3 * triangle + side
uint64_t key(uint32_t a, uint32_t b) { return a < b ? ((uint64_t)a << 32) | b : ((uint64_t)b << 32) | a; }
struct H { size_t operator()(uint64_t k) const { k ^= k >> 33; k *= 0xff51afd7ed558ccdULL; k ^= k >> 33; return (size_t)k; } };
struct P3 { float x, y, z; bool operator==(const P3& o) const { return x == o.x && y == o.y && z == o.z; } };
struct HP { size_t operator()(const P3& p) const { uint32_t a[3]; std::memcpy(a, &p, 12); return H()(((uint64_t)a[0] << 32 | a[1]) * 31 + a[2]); } };
}

std::shared_ptr<MeshData> smoothDisplay(const MeshData& m, double deg) {
    std::vector<V> pos; std::vector<Tri> tris;
    std::vector<uint32_t> id(m.pos.size() / 3);
    {
        std::unordered_map<P3, uint32_t, HP> weld; weld.reserve(id.size());
        for (size_t i = 0; i < id.size(); i++) {
            P3 p{m.pos[3 * i] + 0.f, m.pos[3 * i + 1] + 0.f, m.pos[3 * i + 2] + 0.f};
            auto r = weld.emplace(p, (uint32_t)pos.size()); if (r.second) pos.push_back({p.x, p.y, p.z});
            id[i] = r.first->second;
        }
    }
    for (size_t t = 0; t + 2 < m.idx.size(); t += 3) {
        Tri q; for (int k = 0; k < 3; k++) q.v[k] = id[m.idx[t + k]]; q.src = (int)(t / 3);
        if (q.v[0] != q.v[1] && q.v[1] != q.v[2] && q.v[2] != q.v[0]) tris.push_back(q);
    }
    if (tris.empty()) return nullptr;
    // normals: at each corner the faces reached over edges flatter than deg, weighted by corner angle and area
    std::vector<V> fn(tris.size());
    for (size_t t = 0; t < tris.size(); t++) fn[t] = cross(pos[tris[t].v[1]] - pos[tris[t].v[0]], pos[tris[t].v[2]] - pos[tris[t].v[0]]);
    std::vector<uint32_t> start(pos.size() + 1, 0), list(tris.size() * 3);
    for (auto& t : tris) for (uint32_t v : t.v) start[v + 1]++;
    for (size_t i = 0; i < pos.size(); i++) start[i + 1] += start[i];
    { auto f = start; for (size_t t = 0; t < tris.size(); t++) for (int k = 0; k < 3; k++) list[f[tris[t].v[k]]++] = (uint32_t)(3 * t + k); }
    const double cs = std::cos(deg * 3.14159265358979 / 180);
    std::vector<int> grp; std::vector<double> wt; std::vector<V> un;
    for (size_t v = 0; v < pos.size(); v++) {
        uint32_t a = start[v], n = start[v + 1] - a; if (!n || n > 400) { for (uint32_t i = 0; i < n; i++) { uint32_t c = list[a + i]; tris[c / 3].n[c % 3] = unit(fn[c / 3]); } continue; }
        grp.resize(n); wt.resize(n); un.resize(n);
        for (uint32_t i = 0; i < n; i++) {
            uint32_t c = list[a + i]; Tri& t = tris[c / 3]; grp[i] = (int)i; un[i] = unit(fn[c / 3]);
            V e = unit(pos[t.v[(c + 1 - 3 * (c / 3)) % 3]] - pos[v]), g = unit(pos[t.v[(c + 2 - 3 * (c / 3)) % 3]] - pos[v]);
            wt[i] = std::acos(std::max(-1., std::min(1., dot(e, g)))) * len(fn[c / 3]);
        }
        auto root = [&](int i) { while (grp[i] != i) i = grp[i] = grp[grp[i]]; return i; };
        for (uint32_t i = 0; i < n; i++) for (uint32_t j = i + 1; j < n; j++) {
            if (dot(un[i], un[j]) < cs) continue;
            const Tri &p = tris[list[a + i] / 3], &q = tris[list[a + j] / 3]; int same = 0;
            for (uint32_t x : p.v) for (uint32_t y : q.v) same += x == y;
            if (same >= 2) grp[root(i)] = root(j);
        }
        for (uint32_t i = 0; i < n; i++) {
            V s; for (uint32_t j = 0; j < n; j++) if (root(i) == root(j) && dot(un[i], un[j]) > .1) s = s + un[j] * wt[j];
            V u = unit(s); if (dot(u, un[i]) < .2) u = un[i];
            uint32_t c = list[a + i]; tris[c / 3].n[c % 3] = u;
        }
    }
    double diag = std::sqrt(std::pow(m.bbMax[0] - m.bbMin[0], 2.) + std::pow(m.bbMax[1] - m.bbMin[1], 2.) + std::pow(m.bbMax[2] - m.bbMin[2], 2.));
    const double cap = diag * .004, turn = std::cos(4.5 * 3.14159265358979 / 180); const size_t most = 3000000;
    for (int pass = 0; pass < 4 && tris.size() < most; pass++) {
        std::unordered_map<uint64_t, Edge, H> ed; ed.reserve(tris.size() * 2);
        for (size_t t = 0; t < tris.size(); t++) for (int k = 0; k < 3; k++) {
            Edge& e = ed[key(tris[t].v[k], tris[t].v[(k + 1) % 3])]; int c = (int)(3 * t) + k;
            if (e.a < 0) e.a = c; else if (e.b < 0) e.b = c; else e.more.push_back(c);
        }
        auto fnow = [&](int c) { const Tri& t = tris[c / 3]; return cross(pos[t.v[1]] - pos[t.v[0]], pos[t.v[2]] - pos[t.v[0]]); };
        auto ridge = [&](const Edge& e, double lim = .94) { if (e.b < 0) return true; V n = unit(fnow(e.a)); if (std::abs(dot(n, unit(fnow(e.b)))) < lim) return true; for (int c : e.more) if (std::abs(dot(n, unit(fnow(c)))) < lim) return true; return false; };
        std::unordered_map<uint32_t, std::array<uint32_t, 3>> rim;   // borders and ridges: vertex -> neighbours along the line (0, 1), their number (2)
        std::vector<char> sharp(pos.size(), 0);   // 3 or more sharp edges meet: a corner, its edges leave it straight
        for (auto& it : ed) if (ridge(it.second)) {
            uint32_t v[2] = {(uint32_t)(it.first >> 32), (uint32_t)it.first};
            if (ridge(it.second, .906)) for (uint32_t x : v) if (sharp[x] < 3) sharp[x]++;
            for (int k = 0; k < 2; k++) { auto& r = rim.emplace(v[k], std::array<uint32_t, 3>{0, 0, 0}).first->second; if (r[2] < 2) r[r[2]] = v[1 - k]; r[2]++; }
        }
        size_t cut = 0;
        for (auto& it : ed) {
            Edge& e = it.second; if (e.more.size() > 10) continue;
            if (!e.more.empty()) {   // several sheets meet here (double faces, joined parts): the two that differ most make the line
                double w = std::abs(dot(unit(fnow(e.a)), unit(fnow(e.b)))); for (int& c : e.more) { double q = std::abs(dot(unit(fnow(e.a)), unit(fnow(c)))); if (q < w) { w = q; std::swap(e.b, c); } }
            }
            uint32_t i0 = (uint32_t)(it.first >> 32), i1 = (uint32_t)it.first; V p0 = pos[i0], p1 = pos[i1], d = p1 - p0; double L = len(d); if (L < diag * 2e-4) continue;
            V na[2], nb[2]; bool two = e.b >= 0;
            auto ends = [&](int c, V* o) { const Tri& t = tris[c / 3]; int k = c % 3; bool f = t.v[k] == i0; o[0] = t.n[f ? k : (k + 1) % 3]; o[1] = t.n[f ? (k + 1) % 3 : k]; };
            ends(e.a, na); if (two) ends(e.b, nb);
            V bt[2]; bool bow = false, on[2] = {false, false}, line = ridge(e);
            if (line) for (int i = 0; i < 2; i++) {   // border line: direction of the circle through the neighbours
                uint32_t me = i ? i1 : i0, ot = i ? i0 : i1; auto& r = rim[me]; bt[i] = d; if (r[2] != 2) continue;
                V w = pos[r[0] == ot ? r[1] : r[0]] - pos[me]; double lw = len(w); if (lw < 1e-12) continue; V in = i ? w * (1 / lw) : w * (-1 / lw), u = d * (1 / L); double c = dot(in, u); if (c > .8) on[i] = true; if (c > .8) bt[i] = unit(in * L + u * lw) * L;
                if (c > .8 && c < .9992) bow = true;
            }
            if (dot(na[0], na[1]) > turn && (!two || dot(nb[0], nb[1]) > turn) && !bow) continue;
            auto tangent = [&](int i) {   // direction of the curve at an end, length L
                if (sharp[i ? i1 : i0] > 2) return d; if (!two || on[i]) return bt[i]; V u = d * (1 / L), t;
                if (two && std::abs(dot(na[i], nb[i])) < .94) { V c = unit(cross(na[i], nb[i])); t = c * dot(u, c); }   // sharp edge: along it
                else { V n = unit(dot(na[i], nb[i]) < 0 ? na[i] - nb[i] : na[i] + nb[i]); t = u - n * dot(u, n); }
                double l = len(t); return l < .8 ? d : t * (L / l);   // more than 37 degrees off: a corner, not a curve
            };
            V off = (tangent(0) - tangent(1)) * .125; double o = len(off); if (o > cap || o > .09 * L) off = off * 0;
            V mid = (p0 + p1) * .5 + off;
            e.more.push_back(e.a); e.more.push_back(e.b);
            for (int c : e.more) if (c >= 0) {   // a moved point must not fold a thin triangle
                const Tri& t = tris[c / 3]; V q = pos[t.v[(c % 3 + 2) % 3]], a = pos[t.v[c % 3]], b = pos[t.v[(c % 3 + 1) % 3]], n = cross(b - a, q - a);
                double w = .2 * dot(n, n); if (dot(cross(mid - a, q - a), n) < w || dot(cross(b - mid, q - mid), n) < w) mid = (p0 + p1) * .5;
            }
            e.mid = (uint32_t)pos.size(); pos.push_back(mid); cut++;
        }
        if (!cut) break;
        std::vector<Tri> out; out.reserve(tris.size() + cut * 2);
        for (auto& t : tris) {
            uint32_t mv[3]; V mn[3]; int c = 0;
            for (int k = 0; k < 3; k++) {
                mv[k] = ed[key(t.v[k], t.v[(k + 1) % 3])].mid; if (mv[k] == UINT32_MAX) continue; c++;
                V a = t.n[k], b = t.n[(k + 1) % 3], s = a + b, d = pos[t.v[(k + 1) % 3]] - pos[t.v[k]]; double dd = dot(d, d);
                if (dot(a, b) > .7 && dd > 0) s = s - d * (2 * dot(s, d) / dd) * .5;   // half way to the reflected normal (Vlachos 2001)
                mn[k] = unit(s); if (len(s) < .2) mn[k] = unit(a + b);
            }
            auto add = [&](uint32_t a, V na, uint32_t b, V nb, uint32_t d, V nd) { Tri q; q.v[0] = a; q.v[1] = b; q.v[2] = d; q.n[0] = na; q.n[1] = nb; q.n[2] = nd; q.src = t.src; out.push_back(q); };
            if (!c) { out.push_back(t); continue; }
            if (c == 3) { for (int k = 0; k < 3; k++) add(t.v[k], t.n[k], mv[k], mn[k], mv[(k + 2) % 3], mn[(k + 2) % 3]); add(mv[0], mn[0], mv[1], mn[1], mv[2], mn[2]); continue; }
            int k = 0; if (c == 1) { while (mv[k] == UINT32_MAX) k++; int p = (k + 1) % 3, q = (k + 2) % 3; add(t.v[k], t.n[k], mv[k], mn[k], t.v[q], t.n[q]); add(mv[k], mn[k], t.v[p], t.n[p], t.v[q], t.n[q]); continue; }
            while (mv[k] != UINT32_MAX) k++;   // k: the side that stays whole; a = v[k], b = v[k+1], q = opposite
            int p = (k + 1) % 3, q = (k + 2) % 3;
            add(mv[p], mn[p], t.v[q], t.n[q], mv[q], mn[q]);
            if (len(pos[t.v[k]] - pos[mv[p]]) < len(pos[t.v[p]] - pos[mv[q]])) { add(t.v[k], t.n[k], t.v[p], t.n[p], mv[p], mn[p]); add(t.v[k], t.n[k], mv[p], mn[p], mv[q], mn[q]); }
            else { add(t.v[k], t.n[k], t.v[p], t.n[p], mv[q], mn[q]); add(t.v[p], t.n[p], mv[p], mn[p], mv[q], mn[q]); }
        }
        tris.swap(out);
    }
    auto r = std::make_shared<MeshData>();
    std::unordered_map<uint64_t, uint32_t, H> same; same.reserve(tris.size() * 2);
    for (auto& t : tris) {
        int f = t.src < (int)m.triFace.size() ? m.triFace[t.src] : 1;
        for (int k = 0; k < 3; k++) {
            auto q8 = [](double x) { return (uint64_t)(int)std::lround((x + 1) * 2000); };
            uint64_t h = ((uint64_t)t.v[k] * 0x9E3779B97F4A7C15ULL) ^ (q8(t.n[k].x) | q8(t.n[k].y) << 13 | q8(t.n[k].z) << 26) ^ ((uint64_t)f << 40);
            auto g = same.emplace(h, (uint32_t)(r->pos.size() / 3));
            if (g.second) { V p = pos[t.v[k]]; for (double x : {p.x, p.y, p.z}) r->pos.push_back((float)x); for (double x : {t.n[k].x, t.n[k].y, t.n[k].z}) r->nrm.push_back((float)x); }
            r->idx.push_back(g.first->second);
        }
        r->triFace.push_back(f);
    }
    r->nFaces = m.nFaces; r->edges = m.edges; r->verts = m.verts;
    for (int k = 0; k < 3; k++) { r->bbMin[k] = m.bbMin[k]; r->bbMax[k] = m.bbMax[k]; }
    return r;
}

const std::shared_ptr<MeshData>& shown(const std::shared_ptr<MeshData>& m, bool smooth, double deg) {
    if (!m || !smooth) return m;
    if (!m->fine || m->fineDeg != deg) { m->fine = smoothDisplay(*m, deg); m->fineDeg = deg; if (!m->fine) return m; }
    return m->fine;
}
} // namespace io
} // namespace c4d
