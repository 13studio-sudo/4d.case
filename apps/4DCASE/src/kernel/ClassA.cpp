// 4D CASE — FORM continuity: G marks on cage edges, curvature-rate fairing, tangency handles, and the Class-A
// conversion (one quintic B-spline per grid region: C4 inside, so G3 ultra-smooth flow; G0 / G1 / G2 marks lower
// the knot multiplicity along their isoparm line).
#include "kernel/Form.h"
#include <cmath>
#include <map>
#include <array>
#include <deque>
#include <climits>
#include <functional>
#include <algorithm>
#include <unordered_map>
#include <Geom_BSplineSurface.hxx>
#include <Geom2d_Line.hxx>
#include <TColgp_Array2OfPnt.hxx>
#include <TColStd_Array1OfReal.hxx>
#include <TColStd_Array1OfInteger.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepLib.hxx>
#include <ShapeFix_Face.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Pnt2d.hxx>
#include <gp_Dir2d.hxx>
#include <Precision.hxx>
#include <Standard_Failure.hxx>

namespace c4d {

static json g_report;
const json& classAReport() { return g_report; }

int FormCage::edgeClass(int a, int b) const {
    auto e = E(a, b);
    if (crease.count(e)) return 0;
    auto it = creaseW.find(e);
    if (it != creaseW.end() && it->second > 0) return it->second >= 1 ? 1 : 2;
    return 3;
}

static std::map<std::pair<int, int>, int> faceCount(const FormCage& c) {
    std::map<std::pair<int, int>, int> n;
    for (auto& p : c.f) for (size_t i = 0; i < p.size(); i++) n[FormCage::E(p[i], p[(i + 1) % p.size()])]++;
    return n;
}

void FormCage::setContinuity(const std::vector<std::pair<int, int>>& edges, int g) {
    auto mm = symmetry ? mirrorMap() : std::vector<int>();
    std::vector<int> fv;
    for (auto e : edges) {
        std::vector<std::pair<int, int>> all{E(e.first, e.second)};
        if (!mm.empty() && mm[e.first] >= 0 && mm[e.second] >= 0) all.push_back(E(mm[e.first], mm[e.second]));
        for (auto x : all) {
            crease.erase(x); creaseW.erase(x);
            if (g <= 0) crease.insert(x);
            else if (g == 1) creaseW[x] = 1.0;
            else if (g == 2) creaseW[x] = 0.5;
            else { fv.push_back(x.first); fv.push_back(x.second); }
        }
    }
    if (!fv.empty()) fair(fv);
}

// bi-Laplacian relaxation (removes curvature-rate bumps, the G3 defect); open-border vertices use only their border
// neighbours, so the border slides along itself; vertices on the mirror plane stay on it
void FormCage::fair(const std::vector<int>& verts, int iters) {
    int n = nv(); if (!n) return;
    auto fc = faceCount(*this);
    std::vector<std::vector<int>> nb(n), nbB(n);
    std::vector<char> border(n, 0);
    for (auto& kv : fc) {
        int a = kv.first.first, b = kv.first.second;
        nb[a].push_back(b); nb[b].push_back(a);
        if (kv.second == 1) { border[a] = border[b] = 1; nbB[a].push_back(b); nbB[b].push_back(a); }
    }
    auto N = [&](int i) -> const std::vector<int>& { return border[i] && nbB[i].size() >= 2 ? nbB[i] : nb[i]; };
    std::vector<int> mm = symmetry ? mirrorMap() : std::vector<int>();
    std::vector<char> on(n, 0);
    for (int i : verts) if (i >= 0 && i < n) { on[i] = 1; if (!mm.empty() && mm[i] >= 0) on[mm[i]] = 1; }
    std::vector<double> Lp(3 * n);
    for (int it = 0; it < iters; it++) {
        for (int i = 0; i < n; i++) {
            const auto& q = N(i); if (q.empty()) { Lp[3 * i] = Lp[3 * i + 1] = Lp[3 * i + 2] = 0; continue; }
            for (int k = 0; k < 3; k++) { double s = 0; for (int j : q) s += v[3 * j + k]; Lp[3 * i + k] = s / q.size() - v[3 * i + k]; }
        }
        for (int i = 0; i < n; i++) {
            if (!on[i]) continue;
            const auto& q = N(i); if (q.size() < 2 || (border[i] && nbB[i].size() < 2)) continue;   // corners stay
            for (int k = 0; k < 3; k++) { double s = 0; for (int j : q) s += Lp[3 * j + k]; v[3 * i + k] -= 0.25 * (s / q.size() - Lp[3 * i + k]); }
            if (symmetry >= 1 && symmetry <= 3 && !mm.empty() && mm[i] == i) v[3 * i + symmetry - 1] = symOff;
        }
    }
}

int FormCage::tangentHandle(int vtx) const {
    auto fc = faceCount(*this);
    std::vector<int> bnd, in;
    for (auto& kv : fc) {
        int o = kv.first.first == vtx ? kv.first.second : kv.first.second == vtx ? kv.first.first : -1;
        if (o < 0) continue;
        (kv.second == 1 ? bnd : in).push_back(o);
    }
    if (bnd.size() != 2 || in.empty()) return -1;
    if (in.size() == 1) return in[0];
    // more than one inner edge: the one most across the border
    double t[3]; for (int k = 0; k < 3; k++) t[k] = v[3 * bnd[1] + k] - v[3 * bnd[0] + k];
    double tl = std::sqrt(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]) + 1e-12;
    int best = -1; double bc = 2;
    for (int o : in) {
        double d[3], dl = 0, c = 0; for (int k = 0; k < 3; k++) { d[k] = v[3 * o + k] - v[3 * vtx + k]; dl += d[k] * d[k]; c += d[k] * t[k]; }
        c = std::fabs(c) / (tl * (std::sqrt(dl) + 1e-12));
        if (c < bc) { bc = c; best = o; }
    }
    return best;
}

bool FormCage::setTangent(int vtx, double dx, double dy, double dz, double len) {
    int w = tangentHandle(vtx); if (w < 0) return false;
    double l = std::sqrt(dx * dx + dy * dy + dz * dz); if (l < 1e-12) return false;
    if (len <= 0) { len = 0; for (int k = 0; k < 3; k++) len += (v[3 * w + k] - v[3 * vtx + k]) * (v[3 * w + k] - v[3 * vtx + k]); len = std::sqrt(len); }
    // the handle points out of the surface along the tangent; the inner neighbour sits opposite
    double d[3] = {dx / l, dy / l, dz / l};
    for (int k = 0; k < 3; k++) v[3 * w + k] = v[3 * vtx + k] - d[k] * len;
    if (symmetry >= 1 && symmetry <= 3) {
        auto mm = mirrorMap(); int ax = symmetry - 1, p = mm[w];
        if (p == w) v[3 * w + ax] = symOff;
        else if (p >= 0) { for (int k = 0; k < 3; k++) v[3 * p + k] = v[3 * w + k]; v[3 * p + ax] = 2 * symOff - v[3 * w + ax]; }
    }
    return true;
}

// ---------------------------------------------------------------- Class-A conversion
namespace {
const int P = 5;          // quintic: C4 between knots of multiplicity 1, so curvature and its rate flow on (G3)

int findSpan(int n, double u, const std::vector<double>& U) {   // n = poles - 1
    if (u >= U[n + 1]) return n;
    int lo = P, hi = n + 1, mid = (lo + hi) / 2;
    while (u < U[mid] || u >= U[mid + 1]) { if (u < U[mid]) hi = mid; else lo = mid; mid = (lo + hi) / 2; }
    return mid;
}
void basis(int i, double u, const std::vector<double>& U, double* N) {
    double left[P + 1], right[P + 1];
    N[0] = 1;
    for (int j = 1; j <= P; j++) {
        left[j] = u - U[i + 1 - j]; right[j] = U[i + j] - u;
        double saved = 0;
        for (int r = 0; r < j; r++) { double t = N[r] / (right[r + 1] + left[j - r]); N[r] = saved + right[r + 1] * t; saved = left[j - r] * t; }
        N[j] = saved;
    }
}
int multFor(int g) { return g <= 0 ? P : g == 1 ? P - 1 : g == 2 ? P - 2 : 1; }

// banded SPD (lower band of width bw, row-major: entry (i,k), i-bw <= k <= i, at i*(bw+1) + k-i+bw)
struct Band {
    int n, bw; std::vector<double> a;
    Band(int n_, int bw_) : n(n_), bw(bw_), a((size_t)n_ * (bw_ + 1), 0.0) {}
    double& at(int i, int k) { return a[(size_t)i * (bw + 1) + (k - i + bw)]; }   // k <= i
    void add(int i, int k, double v) { if (k > i) std::swap(i, k); if (i - k <= bw) at(i, k) += v; }
    bool factor() {
        for (int j = 0; j < n; j++) {
            int k0 = std::max(0, j - bw);
            double s = at(j, j); for (int k = k0; k < j; k++) s -= at(j, k) * at(j, k);
            if (s <= 0) return false;
            s = std::sqrt(s); at(j, j) = s;
            for (int i = j + 1; i <= std::min(n - 1, j + bw); i++) {
                int q0 = std::max(0, i - bw);
                double t = at(i, j); for (int k = std::max(k0, q0); k < j; k++) t -= at(i, k) * at(j, k);
                at(i, j) = t / s;
            }
        }
        return true;
    }
    void solve(double* b) {
        for (int i = 0; i < n; i++) { double t = b[i]; for (int k = std::max(0, i - bw); k < i; k++) t -= at(i, k) * b[k]; b[i] = t / at(i, i); }
        for (int i = n - 1; i >= 0; i--) { double t = b[i]; for (int k = i + 1; k <= std::min(n - 1, i + bw); k++) t -= at(k, i) * b[k]; b[i] = t / at(i, i); }
    }
};
}   // namespace

TopoDS_Shape FormCage::toClassA(json* rep) const {
    const int L = 3, NS = 1 << L;   // 8 x 8 limit samples per cage face
    json R = json::object();
    auto fall = [&](const std::string& why) { R["fallback"] = why; g_report = R; if (rep) *rep = R; return toBRep(2); };
    if (f.empty()) return fall("empty cage");
    for (auto& q : f) if (q.size() != 4) return fall("polygons other than quads: Class-A needs a quad grid");
    std::map<std::pair<int, int>, std::vector<int>> ef;
    for (int fi = 0; fi < (int)f.size(); fi++) for (int k = 0; k < 4; k++) ef[E(f[fi][k], f[fi][(k + 1) % 4])].push_back(fi);
    for (auto& kv : ef) if (kv.second.size() > 2) return fall("non-manifold edge");

    std::vector<double> V; std::vector<std::vector<int>> F; std::set<std::pair<int, int>> Cs;
    subdivide(L, V, F, &Cs);
    limitPositions(V, F, Cs);
    struct Pt { int x, y; };
    using Grid = std::vector<std::vector<int>>;
    std::function<void(long long, int, std::array<Pt, 4>, Grid&)> rec = [&](long long idx, int lv, std::array<Pt, 4> c, Grid& g) {
        if (lv == L) { for (int k = 0; k < 4; k++) g[c[k].y][c[k].x] = F[(size_t)idx][k]; return; }
        Pt m{(c[0].x + c[2].x) / 2, (c[0].y + c[2].y) / 2};
        for (int i = 0; i < 4; i++) {
            Pt a = c[i], b = c[(i + 1) % 4], z = c[(i + 3) % 4];
            rec(idx * 4 + i, lv + 1, {a, Pt{(a.x + b.x) / 2, (a.y + b.y) / 2}, m, Pt{(z.x + a.x) / 2, (z.y + a.y) / 2}}, g);
        }
    };

    std::vector<int> comp(f.size(), -1);
    std::vector<TopoDS_Face> faces;
    json parts = json::array();
    double devMax = 0, devSum = 0; long devN = 0;
    int lines[3] = {0, 0, 0};
    for (int s0 = 0; s0 < (int)f.size(); s0++) {
        if (comp[s0] >= 0) continue;
        // ---- lay the faces on an integer grid (fails on an extraordinary vertex or a wrap-around)
        std::unordered_map<int, std::array<int, 2>> vc;
        std::map<std::pair<int, int>, int> occ;
        std::vector<int> mine;
        std::string bad;
        auto put = [&](int vtx, std::array<int, 2> c) {
            auto it = vc.find(vtx);
            if (it != vc.end()) { if (it->second != c) bad = "not a single grid: an extraordinary vertex or a closed loop"; return; }
            auto o = occ.find({c[0], c[1]});
            if (o != occ.end() && o->second != vtx) { bad = "the grid overlaps itself"; return; }
            vc[vtx] = c; occ[{c[0], c[1]}] = vtx;
        };
        int cid = (int)parts.size();
        put(f[s0][0], {0, 0}); put(f[s0][1], {1, 0}); put(f[s0][2], {1, 1}); put(f[s0][3], {0, 1});
        comp[s0] = cid; mine.push_back(s0);
        std::deque<int> q{s0};
        while (!q.empty() && bad.empty()) {
            int fi = q.front(); q.pop_front();
            const auto& Fq = f[fi];
            for (int k = 0; k < 4 && bad.empty(); k++) {
                int a = Fq[k], b = Fq[(k + 1) % 4], c = Fq[(k + 2) % 4];
                std::array<int, 2> d = {vc[c][0] - vc[b][0], vc[c][1] - vc[b][1]};
                for (int gi : ef[E(a, b)]) {
                    if (gi == fi || comp[gi] >= 0) continue;
                    const auto& G = f[gi];
                    int p = -1; bool flip = false;
                    for (int t = 0; t < 4; t++) {
                        if (G[t] == b && G[(t + 1) % 4] == a) { p = t; break; }
                        if (G[t] == a && G[(t + 1) % 4] == b) { p = t; flip = true; break; }
                    }
                    if (p < 0) continue;
                    int x2 = G[(p + 2) % 4], x3 = G[(p + 3) % 4];
                    int n2 = flip ? b : a, n3 = flip ? a : b;   // x2 sits next to n2, x3 next to n3
                    put(x2, {vc[n2][0] - d[0], vc[n2][1] - d[1]});
                    put(x3, {vc[n3][0] - d[0], vc[n3][1] - d[1]});
                    comp[gi] = cid; mine.push_back(gi); q.push_back(gi);
                }
            }
        }
        if (!bad.empty()) return fall(bad);
        int i0 = INT_MAX, j0 = INT_MAX, i1 = INT_MIN, j1 = INT_MIN;
        for (auto& kv : vc) { i0 = std::min(i0, kv.second[0]); j0 = std::min(j0, kv.second[1]); i1 = std::max(i1, kv.second[0]); j1 = std::max(j1, kv.second[1]); }
        for (auto& kv : vc) { kv.second[0] -= i0; kv.second[1] -= j0; }
        int Nu = i1 - i0, Nv = j1 - j0;
        // ---- continuity class of each interior isoparm line: the lowest G mark on it
        std::vector<int> uc(Nu + 1, 3), vcl(Nv + 1, 3);
        std::set<std::pair<int, int>> cells;
        for (int fi : mine) {
            int ci = INT_MAX, cj = INT_MAX;
            for (int k = 0; k < 4; k++) {
                int a = f[fi][k], b = f[fi][(k + 1) % 4];
                auto A = vc[a], B = vc[b];
                ci = std::min(ci, A[0]); cj = std::min(cj, A[1]);
                int g = edgeClass(a, b);
                if (A[0] == B[0]) uc[A[0]] = std::min(uc[A[0]], g); else vcl[A[1]] = std::min(vcl[A[1]], g);
            }
            cells.insert({ci, cj});
        }
        for (int i = 1; i < Nu; i++) if (uc[i] < 3) lines[uc[i]]++;
        for (int j = 1; j < Nv; j++) if (vcl[j] < 3) lines[vcl[j]]++;
        // ---- limit samples on the (Nu*NS+1) x (Nv*NS+1) grid
        int SU = Nu * NS + 1, SV = Nv * NS + 1;
        std::vector<int> sid((size_t)SU * SV, -1);
        long long off = 0; std::vector<long long> offs(f.size() + 1, 0);
        for (size_t fi = 0; fi < f.size(); fi++) offs[fi + 1] = offs[fi] + (long long)f[fi].size();
        (void)off;
        for (int fi : mine) {
            Grid g(NS + 1, std::vector<int>(NS + 1, 0));
            std::array<Pt, 4> Rr = {Pt{0, 0}, Pt{NS, 0}, Pt{NS, NS}, Pt{0, NS}};
            Pt m{NS / 2, NS / 2};
            for (int k = 0; k < 4; k++) {
                Pt a = Rr[k], b = Rr[(k + 1) % 4], z = Rr[(k + 3) % 4];
                rec(offs[fi] + k, 1, {a, Pt{(a.x + b.x) / 2, (a.y + b.y) / 2}, m, Pt{(z.x + a.x) / 2, (z.y + a.y) / 2}}, g);
            }
            auto c0 = vc[f[fi][0]], c1 = vc[f[fi][1]], c3 = vc[f[fi][3]];
            for (int y = 0; y <= NS; y++) for (int x = 0; x <= NS; x++) {
                int I = c0[0] * NS + x * (c1[0] - c0[0]) + y * (c3[0] - c0[0]);
                int J = c0[1] * NS + x * (c1[1] - c0[1]) + y * (c3[1] - c0[1]);
                sid[(size_t)I * SV + J] = g[y][x];
            }
        }
        // ---- knots: a knot on every cage line; multiplicity from its G class
        // knots: every cage line (multiplicity from its G class) plus a mid knot per cell; a cell column / row with
        // missing cells (a trimmed opening) gets quarter knots, room to leap across the opening without pulling its rims
        std::vector<char> gapU(Nu, 0), gapV(Nv, 0);
        for (int i = 0; i < Nu; i++) for (int j = 0; j < Nv; j++) if (!cells.count({i, j})) { gapU[i] = 1; gapV[j] = 1; }
        auto knots = [&](int n, const std::vector<int>& cls, const std::vector<char>& gap, std::vector<double>& U, std::vector<double>& kv, std::vector<int>& km) {
            kv = {0.0}; km = {P + 1};
            for (int i = 0; i < n; i++) {
                if (i) { kv.push_back(i); km.push_back(multFor(cls[i])); }
                if (gap[i]) for (int r = 1; r < 4; r++) { kv.push_back(i + r / 4.0); km.push_back(1); }
                else { kv.push_back(i + 0.5); km.push_back(1); }
            }
            kv.push_back(n); km.push_back(P + 1);
            U.clear(); for (size_t i = 0; i < kv.size(); i++) for (int r = 0; r < km[i]; r++) U.push_back(kv[i]);
        };
        std::vector<double> Uu, Uv, ku, kv; std::vector<int> mu, mv;
        knots(Nu, uc, gapU, Uu, ku, mu); knots(Nv, vcl, gapV, Uv, kv, mv);
        int nu = (int)Uu.size() - P - 1, nvv = (int)Uv.size() - P - 1, n = nu * nvv;
        if (n > 20000) return fall("grid too large for one Class-A patch");
        // unknown order: the shorter direction inside, so the normal matrix is a narrow band
        bool vin = nvv <= nu;
        auto ix = [&](int a, int b) { return vin ? a * nvv + b : b * nu + a; };
        int bw = vin ? P * nvv + P : P * nu + P;
        std::vector<int> spU(SU), spV(SV);
        std::vector<std::array<double, P + 1>> BU(SU), BV(SV);
        for (int I = 0; I < SU; I++) { double u = (double)I / NS; spU[I] = findSpan(nu - 1, u, Uu); basis(spU[I], u, Uu, BU[I].data()); }
        for (int J = 0; J < SV; J++) { double w = (double)J / NS; spV[J] = findSpan(nvv - 1, w, Uv); basis(spV[J], w, Uv, BV[J].data()); }
        // ---- weighted least squares (border samples held tight) + a light third-difference fairness on the poles
        Band A(n, bw); std::vector<double> rhs((size_t)3 * n, 0.0);
        double wsum = 0;
        auto has = [&](int I, int J) { return I >= 0 && J >= 0 && I < SU && J < SV && sid[(size_t)I * SV + J] >= 0; };
        for (int I = 0; I < SU; I++) for (int J = 0; J < SV; J++) {
            int s = sid[(size_t)I * SV + J]; if (s < 0) continue;
            bool edge = !has(I - 1, J) || !has(I + 1, J) || !has(I, J - 1) || !has(I, J + 1);
            double w = edge ? 25.0 : 1.0; wsum += w;
            int idx[36]; double bf[36]; int t = 0;
            for (int a = 0; a <= P; a++) for (int b = 0; b <= P; b++) { idx[t] = ix(spU[I] - P + a, spV[J] - P + b); bf[t] = BU[I][a] * BV[J][b]; t++; }
            for (int x = 0; x < 36; x++) {
                if (bf[x] == 0) continue;
                double wx = w * bf[x];
                for (int y = 0; y < 36; y++) if (idx[y] <= idx[x]) A.at(idx[x], idx[y]) += wx * bf[y];
                for (int k = 0; k < 3; k++) rhs[(size_t)k * n + idx[x]] += wx * V[3 * s + k];
            }
        }
        double lam = 1e-6 * wsum / n;   // just enough to settle poles with little data (slits, notches); more costs shape
        auto add3 = [&](int p0, int p1, int p2, int p3) {
            int id[4] = {p0, p1, p2, p3}; double c[4] = {1, -3, 3, -1};
            for (int x = 0; x < 4; x++) for (int y = 0; y <= x; y++) A.add(id[x], id[y], lam * c[x] * c[y]);
        };
        for (int b = 0; b < nvv; b++) for (int a = 0; a + 3 < nu; a++) add3(ix(a, b), ix(a + 1, b), ix(a + 2, b), ix(a + 3, b));
        for (int a = 0; a < nu; a++) for (int b = 0; b + 3 < nvv; b++) add3(ix(a, b), ix(a, b + 1), ix(a, b + 2), ix(a, b + 3));
        for (int i = 0; i < n; i++) A.at(i, i) += 1e-9 * wsum / n;
        if (!A.factor()) return fall("least squares did not solve");
        for (int k = 0; k < 3; k++) A.solve(&rhs[(size_t)k * n]);
        // ---- the surface
        TColgp_Array2OfPnt poles(1, nu, 1, nvv);
        for (int a = 0; a < nu; a++) for (int b = 0; b < nvv; b++) { int i = ix(a, b); poles(a + 1, b + 1) = gp_Pnt(rhs[i], rhs[(size_t)n + i], rhs[(size_t)2 * n + i]); }
        TColStd_Array1OfReal UK(1, (int)ku.size()), VK(1, (int)kv.size());
        TColStd_Array1OfInteger UM(1, (int)mu.size()), VM(1, (int)mv.size());
        for (size_t i = 0; i < ku.size(); i++) { UK((int)i + 1) = ku[i]; UM((int)i + 1) = mu[i]; }
        for (size_t i = 0; i < kv.size(); i++) { VK((int)i + 1) = kv[i]; VM((int)i + 1) = mv[i]; }
        Handle(Geom_BSplineSurface) bs;
        try { bs = new Geom_BSplineSurface(poles, UK, VK, UM, VM, P, P); } catch (Standard_Failure&) { return fall("B-spline construction failed"); }
        double pdev = 0;
        for (int I = 0; I < SU; I++) for (int J = 0; J < SV; J++) {
            int s = sid[(size_t)I * SV + J]; if (s < 0) continue;
            gp_Pnt p; gp_Vec du, dv; bs->D1((double)I / NS, (double)J / NS, p, du, dv);
            gp_Vec nn = du.Crossed(dv), e(p, gp_Pnt(V[3 * s], V[3 * s + 1], V[3 * s + 2]));
            double d = nn.Magnitude() > 1e-12 ? std::fabs(e.Dot(nn) / nn.Magnitude()) : e.Magnitude();   // off the surface (sliding along it is no shape error)
            pdev = std::max(pdev, d); devSum += d * d; devN++;
        }
        devMax = std::max(devMax, pdev);
        // ---- the face: whole rectangle, or trimmed to the cells the cage covers (rectilinear loops in uv)
        TopoDS_Face face;
        if ((int)cells.size() == Nu * Nv) {
            BRepBuilderAPI_MakeFace mf(bs, 0, Nu, 0, Nv, Precision::Confusion());
            if (!mf.IsDone()) return fall("face failed");
            face = mf.Face();
        } else {
            std::multimap<std::pair<int, int>, std::pair<int, int>> seg;   // directed, the covered cell on the left
            for (auto& c : cells) {
                int i = c.first, j = c.second;
                if (!cells.count({i, j - 1})) seg.insert({{i, j}, {i + 1, j}});
                if (!cells.count({i + 1, j})) seg.insert({{i + 1, j}, {i + 1, j + 1}});
                if (!cells.count({i, j + 1})) seg.insert({{i + 1, j + 1}, {i, j + 1}});
                if (!cells.count({i - 1, j})) seg.insert({{i, j + 1}, {i, j}});
            }
            std::vector<std::vector<std::pair<int, int>>> loops;
            while (!seg.empty()) {
                auto it = seg.begin(); std::pair<int, int> start = it->first, cur = it->second;
                std::vector<std::pair<int, int>> lp{start}; seg.erase(it);
                while (cur != start) {
                    lp.push_back(cur);
                    auto nx = seg.find(cur); if (nx == seg.end()) break;
                    cur = nx->second; seg.erase(nx);
                }
                // drop collinear corners
                std::vector<std::pair<int, int>> c2;
                for (size_t k = 0; k < lp.size(); k++) {
                    auto a = lp[(k + lp.size() - 1) % lp.size()], b = lp[k], c = lp[(k + 1) % lp.size()];
                    if ((b.first - a.first) * (c.second - b.second) - (b.second - a.second) * (c.first - b.first) != 0) c2.push_back(b);
                }
                if (c2.size() >= 4) loops.push_back(c2);
            }
            auto area = [](const std::vector<std::pair<int, int>>& l) { long s = 0; for (size_t k = 0; k < l.size(); k++) { auto a = l[k], b = l[(k + 1) % l.size()]; s += (long)a.first * b.second - (long)b.first * a.second; } return s; };
            std::sort(loops.begin(), loops.end(), [&](auto& x, auto& y) { return area(x) > area(y); });
            auto wire = [&](const std::vector<std::pair<int, int>>& l) {
                BRepBuilderAPI_MakeWire mw;
                for (size_t k = 0; k < l.size(); k++) {
                    gp_Pnt2d a(l[k].first, l[k].second), b(l[(k + 1) % l.size()].first, l[(k + 1) % l.size()].second);
                    Handle(Geom2d_Line) ln = new Geom2d_Line(a, gp_Dir2d(b.X() - a.X(), b.Y() - a.Y()));
                    mw.Add(BRepBuilderAPI_MakeEdge(ln, bs, 0, a.Distance(b)).Edge());
                }
                return mw.Wire();
            };
            if (loops.empty()) return fall("no outline");
            try {
                BRepBuilderAPI_MakeFace mf(bs, wire(loops[0]), Standard_True);
                for (size_t k = 1; k < loops.size(); k++) mf.Add(wire(loops[k]));
                if (!mf.IsDone()) return fall("trimmed face failed");
                face = mf.Face();
                BRepLib::BuildCurves3d(face);
                ShapeFix_Face fix(face); fix.Perform(); face = fix.Face();
            } catch (Standard_Failure&) { return fall("trimmed face failed"); }
        }
        faces.push_back(face);
        parts.push_back({{"cells", (int)cells.size()}, {"grid", {Nu, Nv}}, {"poles", {nu, nvv}}, {"dev", std::round(pdev * 1000) / 1000}});
    }
    R["degree"] = P; R["parts"] = parts;
    R["dev_max"] = std::round(devMax * 1000) / 1000; R["dev_rms"] = devN ? std::round(std::sqrt(devSum / devN) * 1000) / 1000 : 0.0;
    R["lines"] = {{"G0", lines[0]}, {"G1", lines[1]}, {"G2", lines[2]}};
    R["inside"] = "C4 (G3)";
    g_report = R; if (rep) *rep = R;
    if (faces.size() == 1) return faces[0];
    TopoDS_Compound cp; BRep_Builder bb; bb.MakeCompound(cp);
    for (auto& fc : faces) bb.Add(cp, fc);
    return cp;
}

}   // namespace c4d
