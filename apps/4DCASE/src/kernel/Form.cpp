#include "kernel/Form.h"
#include "kernel/Model.h"
#include <cmath>
#include <map>
#include <algorithm>
#include <array>
#include <unordered_map>
#include <unordered_set>
#include <numeric>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepBuilderAPI_MakeSolid.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Wire.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopExp_Explorer.hxx>
#include <ShapeFix_Solid.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <functional>
#include <GeomAPI_PointsToBSplineSurface.hxx>
#include <Geom_BSplineSurface.hxx>
#include <TColgp_Array2OfPnt.hxx>
#include <Approx_ParametrizationType.hxx>
#include <Precision.hxx>
#include <Standard_Failure.hxx>

namespace c4d {

std::vector<std::pair<int, int>> FormCage::edges() const {
    std::set<std::pair<int, int>> s;
    for (auto& p : f) for (size_t i = 0; i < p.size(); i++) s.insert(E(p[i], p[(i + 1) % p.size()]));
    return std::vector<std::pair<int, int>>(s.begin(), s.end());
}

FormCage FormCage::box(double w, double d, double h, int sx, int sy, int sz) {
    // build each side as a grid and weld
    FormCage c;
    auto side = [&](double ox, double oy, double oz, double ux, double uy, double uz, double vx, double vy, double vz, int nu, int nv) {
        int base = c.nv();
        for (int j = 0; j <= nv; j++) for (int i = 0; i <= nu; i++) {
            double a = (double)i / nu, b = (double)j / nv;
            c.addV(ox + ux * a + vx * b, oy + uy * a + vy * b, oz + uz * a + vz * b);
        }
        for (int j = 0; j < nv; j++) for (int i = 0; i < nu; i++) {
            int a = base + j * (nu + 1) + i;
            c.f.push_back({a, a + 1, a + nu + 2, a + nu + 1});
        }
    };
    double x0 = -w / 2, y0 = -d / 2, z0 = 0;
    side(x0, y0, z0, 0, d, 0, w, 0, 0, sy, sx);            // bottom (normal -z)
    side(x0, y0, z0 + h, w, 0, 0, 0, d, 0, sx, sy);        // top
    side(x0, y0, z0, w, 0, 0, 0, 0, h, sx, sz);            // front (-y)
    side(x0 + w, y0 + d, z0, -w, 0, 0, 0, 0, h, sx, sz);   // back
    side(x0, y0 + d, z0, 0, -d, 0, 0, 0, h, sy, sz);       // left (-x)
    side(x0 + w, y0, z0, 0, d, 0, 0, 0, h, sy, sz);        // right
    c.weld(1e-6);
    return c;
}

FormCage FormCage::plane(double w, double d, int sx, int sy) {
    FormCage c;
    for (int j = 0; j <= sy; j++) for (int i = 0; i <= sx; i++) c.addV(-w / 2 + w * i / sx, -d / 2 + d * j / sy, 0);
    for (int j = 0; j < sy; j++) for (int i = 0; i < sx; i++) { int a = j * (sx + 1) + i; c.f.push_back({a, a + 1, a + sx + 2, a + sx + 1}); }
    return c;
}

FormCage FormCage::cylinder(double r, double h, int seg, int rings) {
    FormCage c;
    for (int j = 0; j <= rings; j++) for (int i = 0; i < seg; i++) {
        double a = 2 * M_PI * i / seg; c.addV(r * cos(a), r * sin(a), h * j / rings);
    }
    for (int j = 0; j < rings; j++) for (int i = 0; i < seg; i++) {
        int a = j * seg + i, b = j * seg + (i + 1) % seg;
        c.f.push_back({a, b, b + seg, a + seg});
    }
    // caps as quad fans around a centre
    int cb = c.nv(); c.addV(0, 0, 0); int ct = c.nv(); c.addV(0, 0, h);
    for (int i = 0; i < seg; i += 2) {
        int a = i, b = (i + 1) % seg, d = (i + 2) % seg;
        c.f.push_back({cb, d, b, a});
        int o = rings * seg; c.f.push_back({ct, o + a, o + b, o + d});
    }
    return c;
}

FormCage FormCage::sphere(double r, int seg) { int k = std::max(1, seg / 2); return sphere(r, k, k, k); }

FormCage FormCage::sphere(double r, int sx, int sy, int sz) {
    // quad ball: cube projected to the sphere
    FormCage c = box(2, 2, 2, std::max(1, sx), std::max(1, sy), std::max(1, sz));
    for (int i = 0; i < c.nv(); i++) {
        double x = c.v[3 * i], y = c.v[3 * i + 1], z = c.v[3 * i + 2] - 1;
        double l = std::sqrt(x * x + y * y + z * z);
        c.v[3 * i] = x / l * r; c.v[3 * i + 1] = y / l * r; c.v[3 * i + 2] = z / l * r;
    }
    return c;
}

void FormCage::translate(const std::vector<int>& verts, double dx, double dy, double dz) {
    for (int i : verts) if (i >= 0 && i < nv()) { v[3 * i] += dx; v[3 * i + 1] += dy; v[3 * i + 2] += dz; applySymmetry(i); }
}

void FormCage::applySymmetry(int i) {
    if (symmetry < 1 || symmetry > 3) return;
    int ax = symmetry - 1;
    double tol = 1e-4;
    double m[3] = {v[3 * i], v[3 * i + 1], v[3 * i + 2]}; m[ax] = 2 * symOff - m[ax];
    if (std::fabs(v[3 * i + ax] - symOff) < tol) return;
    // the mirror partner is the vertex nearest the mirrored position, on the other side
    int best = -1; double bd = 1e300;
    for (int k = 0; k < nv(); k++) {
        if (k == i) continue;
        if ((v[3 * k + ax] > symOff) == (m[ax] > symOff)) {
            double d = std::hypot(std::hypot(v[3 * k] - m[0], v[3 * k + 1] - m[1]), v[3 * k + 2] - m[2]);
            if (d < bd) { bd = d; best = k; }
        }
    }
    if (best >= 0) { v[3 * best] = m[0]; v[3 * best + 1] = m[1]; v[3 * best + 2] = m[2]; }
}

void FormCage::setSymmetry(int axis1) {
    symmetry = axis1 >= 1 && axis1 <= 3 ? axis1 : 0;
    if (!symmetry || !nv()) { symOff = 0; return; }
    int ax = symmetry - 1; double lo = 1e300, hi = -1e300;
    for (int i = 0; i < nv(); i++) { lo = std::min(lo, v[3 * i + ax]); hi = std::max(hi, v[3 * i + ax]); }
    symOff = std::fabs((lo + hi) / 2) < 1e-9 ? 0 : (lo + hi) / 2;
}

std::vector<int> FormCage::mirrorMap(double tol) const {
    std::vector<int> m(nv(), -1);
    if (symmetry < 1 || symmetry > 3) return m;
    int ax = symmetry - 1;
    double lo[3] = {1e300, 1e300, 1e300}, hi[3] = {-1e300, -1e300, -1e300};
    for (int i = 0; i < nv(); i++) for (int k = 0; k < 3; k++) { lo[k] = std::min(lo[k], v[3 * i + k]); hi[k] = std::max(hi[k], v[3 * i + k]); }
    double t = tol * std::max(1.0, std::max(hi[0] - lo[0], std::max(hi[1] - lo[1], hi[2] - lo[2])));
    // bucket by the two in-plane coordinates
    int a1 = (ax + 1) % 3, a2 = (ax + 2) % 3;
    std::map<std::pair<long long, long long>, std::vector<int>> grid;
    auto key = [&](double x, double y) { return std::make_pair((long long)std::floor(x / (2 * t)), (long long)std::floor(y / (2 * t))); };
    for (int i = 0; i < nv(); i++) grid[key(v[3 * i + a1], v[3 * i + a2])].push_back(i);
    for (int i = 0; i < nv(); i++) {
        double mx = 2 * symOff - v[3 * i + ax];
        if (std::fabs(v[3 * i + ax] - symOff) < t) { m[i] = i; continue; }
        auto k0 = key(v[3 * i + a1], v[3 * i + a2]); double bd = 1e300;
        for (long long dx = -1; dx <= 1; dx++) for (long long dy = -1; dy <= 1; dy++) {
            auto it = grid.find({k0.first + dx, k0.second + dy}); if (it == grid.end()) continue;
            for (int j : it->second) {
                if (j == i) continue;
                double d = std::fabs(v[3 * j + ax] - mx) + std::fabs(v[3 * j + a1] - v[3 * i + a1]) + std::fabs(v[3 * j + a2] - v[3 * i + a2]);
                if (d < 3 * t && d < bd) { bd = d; m[i] = j; }
            }
        }
    }
    return m;
}

namespace {
struct Topo {
    std::vector<std::pair<int, int>> E;
    std::map<std::pair<int, int>, int> idx;
    std::vector<std::vector<int>> ef;          // faces per edge
    std::vector<std::vector<int>> ve;          // edges per vertex
    explicit Topo(const FormCage& c) {
        E = c.edges();
        for (int i = 0; i < (int)E.size(); i++) idx[E[i]] = i;
        ef.resize(E.size()); ve.resize(c.nv());
        for (int fi = 0; fi < (int)c.f.size(); fi++) { auto& p = c.f[fi]; for (size_t i = 0; i < p.size(); i++) ef[idx[FormCage::E(p[i], p[(i + 1) % p.size()])]].push_back(fi); }
        for (int i = 0; i < (int)E.size(); i++) { ve[E[i].first].push_back(i); ve[E[i].second].push_back(i); }
    }
    int at(int a, int b) const { auto it = idx.find(FormCage::E(a, b)); return it == idx.end() ? -1 : it->second; }
};
}

std::vector<int> FormCage::edgeLoop(int edge) const {
    Topo T(*this);
    if (edge < 0 || edge >= (int)T.E.size()) return {};
    std::vector<int> out{edge}; std::set<int> seen{edge};
    for (int dir = 0; dir < 2; dir++) {
        int ce = edge, cur = dir == 0 ? T.E[edge].second : T.E[edge].first;
        for (int guard = 0; guard < 100000; guard++) {
            int next = -1;
            const auto& inc = T.ve[cur];
            if (T.ef[ce].size() == 1) {   // boundary: follow the boundary
                int nb = 0, cand = -1;
                for (int e : inc) if (T.ef[e].size() == 1) { nb++; if (e != ce) cand = e; }
                if (nb == 2) next = cand;
            } else if (inc.size() == 4 && T.ef[ce].size() == 2) {   // regular vertex: the edge sharing no face with ce
                std::set<int> touching{ce};
                for (int fi : T.ef[ce]) {
                    auto& p = f[fi]; size_t n = p.size();
                    for (size_t i = 0; i < n; i++) if (p[i] == cur) { touching.insert(T.at(cur, p[(i + 1) % n])); touching.insert(T.at(cur, p[(i + n - 1) % n])); }
                }
                std::vector<int> rest; for (int e : inc) if (!touching.count(e)) rest.push_back(e);
                if (rest.size() == 1) next = rest[0];
            }
            if (next < 0 || seen.count(next)) break;
            out.push_back(next); seen.insert(next);
            cur = T.E[next].first == cur ? T.E[next].second : T.E[next].first; ce = next;
        }
    }
    return out;
}

std::vector<int> FormCage::edgeRing(int edge) const {
    Topo T(*this);
    if (edge < 0 || edge >= (int)T.E.size()) return {};
    std::vector<int> out{edge}; std::set<int> seen{edge}; std::set<int> usedF;
    std::vector<int> work{edge};
    while (!work.empty()) {
        int e = work.back(); work.pop_back();
        for (int fi : T.ef[e]) {
            if (usedF.count(fi) || f[fi].size() != 4) continue;
            usedF.insert(fi);
            auto& p = f[fi];
            for (int i = 0; i < 4; i++) {
                if (T.at(p[i], p[(i + 1) % 4]) != e) continue;
                int o = T.at(p[(i + 2) % 4], p[(i + 3) % 4]);
                if (o >= 0 && !seen.count(o)) { seen.insert(o); out.push_back(o); work.push_back(o); }
            }
        }
    }
    return out;
}

int FormCage::splitEdge(int a, int b, double t) {
    int m = nv();
    addV(v[3 * a] + (v[3 * b] - v[3 * a]) * t, v[3 * a + 1] + (v[3 * b + 1] - v[3 * a + 1]) * t, v[3 * a + 2] + (v[3 * b + 2] - v[3 * a + 2]) * t);
    for (auto& p : f) {
        for (size_t i = 0; i < p.size(); i++) {
            int u = p[i], w = p[(i + 1) % p.size()];
            if ((u == a && w == b) || (u == b && w == a)) { p.insert(p.begin() + i + 1, m); break; }
        }
    }
    if (crease.erase(E(a, b))) { crease.insert(E(a, m)); crease.insert(E(m, b)); }
    return m;
}

bool FormCage::dissolveEdge(int a, int b) {
    int f1 = -1, f2 = -1, i1 = -1, i2 = -1;
    for (int fi = 0; fi < (int)f.size(); fi++) {
        auto& p = f[fi]; int n = (int)p.size();
        for (int i = 0; i < n; i++) {
            if (p[i] == a && p[(i + 1) % n] == b && f1 < 0) { f1 = fi; i1 = i; }
            else if (p[i] == b && p[(i + 1) % n] == a && f2 < 0) { f2 = fi; i2 = i; }
        }
    }
    if (f1 < 0 || f2 < 0 || f1 == f2) return false;
    auto& p1 = f[f1]; auto& p2 = f[f2]; int n1 = (int)p1.size(), n2 = (int)p2.size();
    std::vector<int> m;
    for (int k = 1; k < n1; k++) m.push_back(p1[(i1 + k) % n1]);    // b .. back to just before a, then a
    for (int k = 2; k < n2; k++) m.push_back(p2[(i2 + k) % n2]);    // after a .. just before b
    // m = b, x1..xk, a, y1..ym
    f[f1] = m;
    f.erase(f.begin() + f2);
    crease.erase(E(a, b));
    return true;
}

bool FormCage::splitFace(int va, int vb) {
    if (va == vb) return false;
    for (size_t fi = 0; fi < f.size(); fi++) {
        auto p = f[fi]; int n = (int)p.size(), i = -1, j = -1;
        for (int k = 0; k < n; k++) { if (p[k] == va) i = k; if (p[k] == vb) j = k; }
        if (i < 0 || j < 0) continue;
        if ((i + 1) % n == j || (j + 1) % n == i) continue;   // already an edge
        std::vector<int> a1, a2;
        for (int k = i; ; k = (k + 1) % n) { a1.push_back(p[k]); if (k == j) break; }
        for (int k = j; ; k = (k + 1) % n) { a2.push_back(p[k]); if (k == i) break; }
        f[fi] = a1; f.push_back(a2);
        return true;
    }
    return false;
}

void FormCage::weld(double tol) {
    std::vector<int> remap(nv(), -1);
    std::vector<double> nvv;
    for (int i = 0; i < nv(); i++) {
        int found = -1;
        for (int k = 0; k < (int)nvv.size() / 3; k++)
            if (std::fabs(nvv[3 * k] - v[3 * i]) < tol && std::fabs(nvv[3 * k + 1] - v[3 * i + 1]) < tol && std::fabs(nvv[3 * k + 2] - v[3 * i + 2]) < tol) { found = k; break; }
        if (found < 0) { found = (int)nvv.size() / 3; nvv.push_back(v[3 * i]); nvv.push_back(v[3 * i + 1]); nvv.push_back(v[3 * i + 2]); }
        remap[i] = found;
    }
    v = nvv;
    for (auto& p : f) for (auto& i : p) i = remap[i];
    std::set<std::pair<int, int>> nc;
    for (auto& e : crease) nc.insert(E(remap[e.first], remap[e.second]));
    crease = nc;
    // drop degenerate faces
    f.erase(std::remove_if(f.begin(), f.end(), [](std::vector<int>& p) {
        p.erase(std::unique(p.begin(), p.end()), p.end()); if (p.size() > 1 && p.front() == p.back()) p.pop_back(); return p.size() < 3; }), f.end());
}

void FormCage::subdivideFaces(const std::vector<int>& faces) {
    // split selected faces at centroid (quad-split), inserting edge midpoints shared with neighbours as T-junction free n-gons
    std::map<std::pair<int, int>, int> mid;
    std::set<int> sel(faces.begin(), faces.end());
    auto midpoint = [&](int a, int b) {
        auto k = E(a, b); auto it = mid.find(k); if (it != mid.end()) return it->second;
        int id = nv(); addV((v[3 * a] + v[3 * b]) / 2, (v[3 * a + 1] + v[3 * b + 1]) / 2, (v[3 * a + 2] + v[3 * b + 2]) / 2);
        mid[k] = id; return id;
    };
    std::vector<std::vector<int>> nf;
    for (int fi = 0; fi < (int)f.size(); fi++) {
        if (!sel.count(fi)) continue;
        auto& p = f[fi];
        double cx = 0, cy = 0, cz = 0; for (int i : p) { cx += v[3 * i]; cy += v[3 * i + 1]; cz += v[3 * i + 2]; }
        int c = nv(); addV(cx / p.size(), cy / p.size(), cz / p.size());
        for (size_t i = 0; i < p.size(); i++) {
            int a = p[i], b = p[(i + 1) % p.size()], z = p[(i + p.size() - 1) % p.size()];
            nf.push_back({a, midpoint(a, b), c, midpoint(z, a)});
        }
    }
    // neighbours of split faces get the midpoints inserted into their edges
    std::vector<std::vector<int>> keep;
    for (int fi = 0; fi < (int)f.size(); fi++) {
        if (sel.count(fi)) continue;
        std::vector<int> q;
        auto& p = f[fi];
        for (size_t i = 0; i < p.size(); i++) {
            int a = p[i], b = p[(i + 1) % p.size()];
            q.push_back(a);
            auto it = mid.find(E(a, b)); if (it != mid.end()) q.push_back(it->second);
        }
        keep.push_back(q);
    }
    for (auto& q : nf) keep.push_back(q);
    f = keep;
}

void FormCage::insertEdgeLoop(int a, int b, double t) {
    // walk the quad ring crossing edge (a,b) and split each quad
    std::map<std::pair<int, int>, std::vector<int>> edgeFaces;
    for (int fi = 0; fi < (int)f.size(); fi++) { auto& p = f[fi]; for (size_t i = 0; i < p.size(); i++) edgeFaces[E(p[i], p[(i + 1) % p.size()])].push_back(fi); }
    std::map<std::pair<int, int>, int> cut;   // edge -> new vertex
    auto cutAt = [&](int u, int w, double tt) {
        auto k = E(u, w); auto it = cut.find(k); if (it != cut.end()) return it->second;
        int id = nv(); addV(v[3 * u] + (v[3 * w] - v[3 * u]) * tt, v[3 * u + 1] + (v[3 * w + 1] - v[3 * u + 1]) * tt, v[3 * u + 2] + (v[3 * w + 2] - v[3 * u + 2]) * tt);
        cut[k] = id; return id;
    };
    std::set<int> visited;
    std::vector<std::pair<int, std::pair<int, int>>> work;  // face, entry edge (directed u->w)
    for (int fi : edgeFaces[E(a, b)]) work.push_back({fi, {a, b}});
    std::vector<std::vector<int>> added;
    std::set<int> removed;
    while (!work.empty()) {
        auto [fi, ed] = work.back(); work.pop_back();
        if (visited.count(fi)) continue;
        auto& p = f[fi];
        if (p.size() != 4) { visited.insert(fi); continue; }
        visited.insert(fi);
        // locate entry edge in quad
        int k = -1; bool rev = false;
        for (int i = 0; i < 4; i++) {
            if (p[i] == ed.first && p[(i + 1) % 4] == ed.second) { k = i; break; }
            if (p[i] == ed.second && p[(i + 1) % 4] == ed.first) { k = i; rev = true; break; }
        }
        if (k < 0) continue;
        int q0 = p[k], q1 = p[(k + 1) % 4], q2 = p[(k + 2) % 4], q3 = p[(k + 3) % 4];
        double tt = rev ? 1 - t : t;
        int m01 = cutAt(q0, q1, tt), m32 = cutAt(q3, q2, tt);
        added.push_back({q0, m01, m32, q3});
        added.push_back({m01, q1, q2, m32});
        removed.insert(fi);
        for (int nf : edgeFaces[E(q3, q2)]) if (!visited.count(nf)) work.push_back({nf, {q3, q2}});
    }
    std::vector<std::vector<int>> keep;
    for (int fi = 0; fi < (int)f.size(); fi++) {
        if (removed.count(fi)) continue;
        std::vector<int> q; auto& p = f[fi];
        for (size_t i = 0; i < p.size(); i++) {
            int u = p[i], w = p[(i + 1) % p.size()]; q.push_back(u);
            auto it = cut.find(E(u, w)); if (it != cut.end()) q.push_back(it->second);
        }
        keep.push_back(q);
    }
    for (auto& q : added) keep.push_back(q);
    f = keep;
}

void FormCage::bevelEdge(int a, int b, double t) {
    // approximation: two parallel loops close to the edge sharpen it into a bevel
    int ra = -1, rb = -1;
    // pick a ring edge adjacent to (a,b): any quad containing a-b, take edge a->next
    for (auto& p : f) {
        if (p.size() != 4) continue;
        for (int i = 0; i < 4; i++) if ((p[i] == a && p[(i + 1) % 4] == b) || (p[i] == b && p[(i + 1) % 4] == a)) {
            ra = p[(i + 1) % 4]; rb = p[(i + 2) % 4]; break;
        }
        if (ra >= 0) break;
    }
    if (ra < 0) return;
    insertEdgeLoop(ra, rb, t);
}

void FormCage::fillHole() {
    std::map<std::pair<int, int>, int> cnt; std::map<int, int> nextOf;
    for (auto& p : f) for (size_t i = 0; i < p.size(); i++) cnt[E(p[i], p[(i + 1) % p.size()])]++;
    for (auto& p : f) for (size_t i = 0; i < p.size(); i++) { int u = p[i], w = p[(i + 1) % p.size()]; if (cnt[E(u, w)] == 1) nextOf[w] = u; }
    if (nextOf.empty()) return;
    int start = nextOf.begin()->first, cur = start; std::vector<int> loop;
    for (int guard = 0; guard < 100000; guard++) { loop.push_back(cur); auto it = nextOf.find(cur); if (it == nextOf.end()) break; cur = it->second; if (cur == start) break; }
    if (loop.size() >= 3) f.push_back(loop);
}

void FormCage::deleteFaces(const std::vector<int>& faces) {
    std::set<int> s(faces.begin(), faces.end()); std::vector<std::vector<int>> k;
    for (int i = 0; i < (int)f.size(); i++) if (!s.count(i)) k.push_back(f[i]);
    f = k;
}

void FormCage::extrudeFaces(const std::vector<int>& faces, double dist) {
    std::set<int> s(faces.begin(), faces.end());
    std::map<int, int> dup;
    std::map<std::pair<int, int>, int> cnt;
    for (int fi : s) { auto& p = f[fi]; for (size_t i = 0; i < p.size(); i++) cnt[E(p[i], p[(i + 1) % p.size()])]++; }
    // normal average for direction
    std::map<int, std::array<double, 3>> vn;
    for (int fi : s) {
        auto& p = f[fi]; double nx = 0, ny = 0, nz = 0;
        for (size_t i = 0; i < p.size(); i++) {
            int a = p[i], b = p[(i + 1) % p.size()];
            nx += (v[3 * a + 1] - v[3 * b + 1]) * (v[3 * a + 2] + v[3 * b + 2]);
            ny += (v[3 * a + 2] - v[3 * b + 2]) * (v[3 * a] + v[3 * b]);
            nz += (v[3 * a] - v[3 * b]) * (v[3 * a + 1] + v[3 * b + 1]);
        }
        double l = std::sqrt(nx * nx + ny * ny + nz * nz); if (l < 1e-12) continue;
        for (int i : p) { auto& n = vn[i]; n[0] += nx / l; n[1] += ny / l; n[2] += nz / l; }
    }
    for (auto& kv : vn) {
        auto n = kv.second; double l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]); if (l < 1e-12) l = 1;
        int id = nv(); addV(v[3 * kv.first] + n[0] / l * dist, v[3 * kv.first + 1] + n[1] / l * dist, v[3 * kv.first + 2] + n[2] / l * dist);
        dup[kv.first] = id;
    }
    std::vector<std::vector<int>> side;
    for (int fi : s) {
        auto& p = f[fi];
        for (size_t i = 0; i < p.size(); i++) {
            int a = p[i], b = p[(i + 1) % p.size()];
            if (cnt[E(a, b)] == 1) side.push_back({a, b, dup[b], dup[a]});
        }
        for (auto& i : p) i = dup[i];
    }
    for (auto& q : side) f.push_back(q);
}

// ---------------------------------------------------------------- Catmull-Clark
static inline uint64_t ekey(int a, int b) { if (a > b) std::swap(a, b); return ((uint64_t)(uint32_t)a << 32) | (uint32_t)b; }

void FormCage::subdivide(int levels, std::vector<double>& V, std::vector<std::vector<int>>& F, std::set<std::pair<int, int>>* outC) const {
    V = v; F = f;
    std::unordered_set<uint64_t> C; for (auto& e : crease) C.insert(ekey(e.first, e.second));
    std::unordered_map<uint64_t, double> W; for (auto& kv : creaseW) if (kv.second > 0) W[ekey(kv.first.first, kv.first.second)] = kv.second;
    for (int L = 0; L < levels; L++) {
        int n = (int)V.size() / 3;
        // edges, numbered in face order (deterministic)
        std::unordered_map<uint64_t, int> eid; eid.reserve(F.size() * 4);
        std::vector<int> ea, eb, ef0, ef1, efn;
        std::vector<std::vector<int>> fe(F.size());
        for (size_t fi = 0; fi < F.size(); fi++) {
            auto& p = F[fi]; size_t s = p.size(); fe[fi].resize(s);
            for (size_t i = 0; i < s; i++) {
                int a = p[i], b = p[(i + 1) % s]; uint64_t k = ekey(a, b);
                auto it = eid.find(k);
                if (it == eid.end()) { int id = (int)ea.size(); eid.emplace(k, id); ea.push_back(a); eb.push_back(b); ef0.push_back((int)fi); ef1.push_back(-1); efn.push_back(1); fe[fi][i] = id; }
                else { int id = it->second; efn[id]++; if (ef1[id] < 0) ef1[id] = (int)fi; fe[fi][i] = id; }
            }
        }
        int ne = (int)ea.size();
        std::vector<char> sharp(ne), crs(ne);
        std::vector<double> sw(ne, 0.0);   // semi-sharp weight of the edge at this level (1 = sharp rule for this step)
        for (int e = 0; e < ne; e++) {
            uint64_t k = ekey(ea[e], eb[e]);
            crs[e] = C.count(k) ? 1 : 0; sharp[e] = crs[e] || efn[e] != 2;
            if (!sharp[e]) { auto it = W.find(k); if (it != W.end()) sw[e] = it->second; }
        }
        std::vector<double> FP(F.size() * 3, 0.0);
        for (size_t fi = 0; fi < F.size(); fi++) {
            for (int i : F[fi]) for (int k = 0; k < 3; k++) FP[3 * fi + k] += V[3 * i + k];
            for (int k = 0; k < 3; k++) FP[3 * fi + k] /= (double)F[fi].size();
        }
        // per-vertex sums
        std::vector<int> val(n, 0), nfac(n, 0), ns(n, 0), nw(n, 0);
        std::vector<double> R(n * 3, 0.0), Fa(n * 3, 0.0), Sh(n * 3, 0.0), Swp(n * 3, 0.0), wsum(n, 0.0);
        for (int e = 0; e < ne; e++) {
            int a = ea[e], b = eb[e];
            val[a]++; val[b]++;
            for (int k = 0; k < 3; k++) { double mid = (V[3 * a + k] + V[3 * b + k]) / 2; R[3 * a + k] += mid; R[3 * b + k] += mid; }
            if (sharp[e]) { ns[a]++; ns[b]++; for (int k = 0; k < 3; k++) { Sh[3 * a + k] += V[3 * b + k]; Sh[3 * b + k] += V[3 * a + k]; } }
            else if (sw[e] > 0) { nw[a]++; nw[b]++; wsum[a] += sw[e]; wsum[b] += sw[e]; for (int k = 0; k < 3; k++) { Swp[3 * a + k] += V[3 * b + k]; Swp[3 * b + k] += V[3 * a + k]; } }
        }
        for (size_t fi = 0; fi < F.size(); fi++) for (int i : F[fi]) { nfac[i]++; for (int k = 0; k < 3; k++) Fa[3 * i + k] += FP[3 * fi + k]; }
        std::vector<double> NV((size_t)(n + ne + F.size()) * 3);
        for (int i = 0; i < n; i++) {
            double* o = &NV[3 * i]; const double* p = &V[3 * i];
            if (val[i] == 0 || ns[i] > 2 || (ns[i] == 2 && val[i] == 2)) { for (int k = 0; k < 3; k++) o[k] = p[k]; continue; }   // corner
            if (ns[i] == 2) { for (int k = 0; k < 3; k++) o[k] = (6 * p[k] + Sh[3 * i + k]) / 8; continue; }                   // crease / boundary
            int m = val[i];
            for (int k = 0; k < 3; k++) o[k] = (Fa[3 * i + k] / nfac[i] + 2 * R[3 * i + k] / m + (m - 3) * p[k]) / m;
            if (ns[i] == 0 && nw[i] >= 2) {   // on a semi-sharp line: towards the crease rule (corner rule where 3+ meet), by the mean weight
                double t = std::min(1.0, wsum[i] / nw[i]);
                for (int k = 0; k < 3; k++) {
                    double c = nw[i] == 2 ? (6 * p[k] + Swp[3 * i + k]) / 8 : p[k];
                    o[k] = (1 - t) * o[k] + t * c;
                }
            }
        }
        for (int e = 0; e < ne; e++) {
            double* o = &NV[3 * (size_t)(n + e)]; int a = ea[e], b = eb[e];
            if (sharp[e]) for (int k = 0; k < 3; k++) o[k] = (V[3 * a + k] + V[3 * b + k]) / 2;
            else {
                double t = std::min(1.0, sw[e]);   // semi-sharp: between the smooth and the sharp edge point
                for (int k = 0; k < 3; k++) {
                    double smooth = (V[3 * a + k] + V[3 * b + k] + FP[3 * ef0[e] + k] + FP[3 * ef1[e] + k]) / 4, hard = (V[3 * a + k] + V[3 * b + k]) / 2;
                    o[k] = (1 - t) * smooth + t * hard;
                }
            }
        }
        for (size_t fi = 0; fi < F.size(); fi++) for (int k = 0; k < 3; k++) NV[3 * (n + ne + fi) + k] = FP[3 * fi + k];
        std::unordered_set<uint64_t> NC;
        for (int e = 0; e < ne; e++) if (crs[e]) { NC.insert(ekey(ea[e], n + e)); NC.insert(ekey(n + e, eb[e])); }
        std::unordered_map<uint64_t, double> NW;   // the child edges keep the weight less one level (the line softens as it refines)
        for (int e = 0; e < ne; e++) if (sw[e] > 1) { NW[ekey(ea[e], n + e)] = sw[e] - 1; NW[ekey(n + e, eb[e])] = sw[e] - 1; }
        W.swap(NW);
        std::vector<std::vector<int>> NF; NF.reserve(F.size() * 4);
        for (size_t fi = 0; fi < F.size(); fi++) {
            auto& p = F[fi]; size_t s = p.size();
            for (size_t i = 0; i < s; i++) NF.push_back({p[i], n + fe[fi][i], n + ne + (int)fi, n + fe[fi][(i + s - 1) % s]});
        }
        V.swap(NV); F.swap(NF); C.swap(NC);
    }
    if (outC) { outC->clear(); for (uint64_t k : C) outC->insert({(int)(k >> 32), (int)(k & 0xffffffffu)}); }
}

void FormCage::limitPositions(std::vector<double>& V, const std::vector<std::vector<int>>& F, const std::set<std::pair<int, int>>& Cs) const {
    for (auto& p : F) if (p.size() != 4) return;   // needs an all-quad mesh (one subdivision step at least)
    int n = (int)V.size() / 3;
    std::unordered_set<uint64_t> C; for (auto& e : Cs) C.insert(ekey(e.first, e.second));
    std::unordered_map<uint64_t, int> cnt; cnt.reserve(F.size() * 4);
    for (auto& p : F) for (int i = 0; i < 4; i++) cnt[ekey(p[i], p[(i + 1) % 4])]++;
    std::vector<int> val(n, 0), ns(n, 0), nf(n, 0);
    std::vector<double> Es(n * 3, 0.0), Fs(n * 3, 0.0), Sh(n * 3, 0.0);
    for (auto& kv : cnt) {
        int a = (int)(kv.first >> 32), b = (int)(kv.first & 0xffffffffu);
        bool sh = kv.second != 2 || C.count(kv.first);
        val[a]++; val[b]++;
        for (int k = 0; k < 3; k++) { Es[3 * a + k] += V[3 * b + k]; Es[3 * b + k] += V[3 * a + k]; }
        if (sh) { ns[a]++; ns[b]++; for (int k = 0; k < 3; k++) { Sh[3 * a + k] += V[3 * b + k]; Sh[3 * b + k] += V[3 * a + k]; } }
    }
    for (auto& p : F) for (int i = 0; i < 4; i++) { int c = p[i], d = p[(i + 2) % 4]; nf[c]++; for (int k = 0; k < 3; k++) Fs[3 * c + k] += V[3 * d + k]; }
    std::vector<double> L(V);
    for (int i = 0; i < n; i++) {
        if (val[i] == 0 || ns[i] > 2 || (ns[i] == 2 && val[i] == 2)) continue;
        if (ns[i] == 2) { for (int k = 0; k < 3; k++) L[3 * i + k] = (4 * V[3 * i + k] + Sh[3 * i + k]) / 6; continue; }
        if (ns[i] == 1 || nf[i] != val[i]) continue;   // dart or odd neighbourhood: keep the refined point
        double m = val[i];
        for (int k = 0; k < 3; k++) L[3 * i + k] = (m * m * V[3 * i + k] + 4 * Es[3 * i + k] + Fs[3 * i + k]) / (m * (m + 5));
    }
    V.swap(L);
}

int FormCage::smoothLevels() const { size_t nf = f.size(); return nf <= 300 ? 3 : nf <= 2500 ? 2 : 1; }

std::shared_ptr<MeshData> FormCage::displayMesh(int display) const {
    return display == 1 ? buildMesh(0, false, true) : buildMesh(smoothLevels(), true, false);
}

std::shared_ptr<MeshData> FormCage::buildMesh(int levels, bool limit, bool flat) const {
    std::vector<double> V; std::vector<std::vector<int>> F; std::set<std::pair<int, int>> Cs;
    subdivide(levels, V, F, &Cs);
    if (limit && levels > 0) limitPositions(V, F, Cs);
    auto m = std::make_shared<MeshData>();
    // face normals (Newell, area weighted)
    std::vector<double> FN(F.size() * 3, 0.0);
    for (size_t fi = 0; fi < F.size(); fi++) {
        auto& p = F[fi]; double* nn = &FN[3 * fi];
        for (size_t i = 0; i < p.size(); i++) {
            const double* a = &V[3 * p[i]]; const double* b = &V[3 * p[(i + 1) % p.size()]];
            nn[0] += (a[1] - b[1]) * (a[2] + b[2]); nn[1] += (a[2] - b[2]) * (a[0] + b[0]); nn[2] += (a[0] - b[0]) * (a[1] + b[1]);
        }
    }
    // corners: one output vertex per group of corners joined across smooth edges
    std::vector<int> off(F.size() + 1, 0);
    for (size_t fi = 0; fi < F.size(); fi++) off[fi + 1] = off[fi] + (int)F[fi].size();
    std::vector<int> par(off.back()); std::iota(par.begin(), par.end(), 0);
    std::function<int(int)> find = [&](int x) { while (par[x] != x) { par[x] = par[par[x]]; x = par[x]; } return x; };
    if (!flat) {
        std::unordered_set<uint64_t> C; for (auto& e : Cs) C.insert(ekey(e.first, e.second));
        std::unordered_map<uint64_t, std::vector<std::pair<int, int>>> ec; ec.reserve(F.size() * 4);
        for (size_t fi = 0; fi < F.size(); fi++) for (size_t i = 0; i < F[fi].size(); i++) ec[ekey(F[fi][i], F[fi][(i + 1) % F[fi].size()])].push_back({(int)fi, (int)i});
        for (auto& kv : ec) {
            if (kv.second.size() != 2 || C.count(kv.first)) continue;
            int f1 = kv.second[0].first, f2 = kv.second[1].first;
            for (int x : {(int)(kv.first >> 32), (int)(kv.first & 0xffffffffu)}) {
                int c1 = -1, c2 = -1;
                for (size_t i = 0; i < F[f1].size(); i++) if (F[f1][i] == x) c1 = off[f1] + (int)i;
                for (size_t i = 0; i < F[f2].size(); i++) if (F[f2][i] == x) c2 = off[f2] + (int)i;
                if (c1 >= 0 && c2 >= 0) { int r1 = find(c1), r2 = find(c2); if (r1 != r2) par[r1] = r2; }
            }
        }
    }
    std::vector<int> outOf(par.size(), -1), cornerOut(par.size());
    std::vector<double> N;
    for (size_t fi = 0; fi < F.size(); fi++) for (size_t i = 0; i < F[fi].size(); i++) {
        int c = off[fi] + (int)i, r = find(c);
        if (outOf[r] < 0) {
            outOf[r] = (int)m->pos.size() / 3;
            for (int k = 0; k < 3; k++) m->pos.push_back((float)V[3 * F[fi][i] + k]);
            N.push_back(0); N.push_back(0); N.push_back(0);
        }
        cornerOut[c] = outOf[r];
        for (int k = 0; k < 3; k++) N[3 * outOf[r] + k] += FN[3 * fi + k];
    }
    int nOut = (int)m->pos.size() / 3;
    m->nrm.resize(nOut * 3);
    for (int i = 0; i < nOut; i++) {
        double l = std::sqrt(N[3 * i] * N[3 * i] + N[3 * i + 1] * N[3 * i + 1] + N[3 * i + 2] * N[3 * i + 2]); if (l < 1e-20) l = 1;
        for (int k = 0; k < 3; k++) m->nrm[3 * i + k] = (float)(N[3 * i + k] / l);
    }
    // origin face of each subdivided quad
    std::vector<int> origin;
    { std::vector<int> cur; for (size_t fi = 0; fi < f.size(); fi++) cur.push_back((int)fi);
      std::vector<int> sizes; for (auto& p : f) sizes.push_back((int)p.size());
      for (int L = 0; L < levels; L++) { std::vector<int> nx; for (size_t i = 0; i < cur.size(); i++) { int s = L == 0 ? sizes[i] : 4; for (int k = 0; k < s; k++) nx.push_back(cur[i]); } cur.swap(nx); }
      origin = cur; }
    for (size_t fi = 0; fi < F.size(); fi++) {
        auto& p = F[fi]; int o = off[fi];
        // quads: split along the shorter diagonal
        if (p.size() == 4) {
            auto d2 = [&](int a, int b) { double s2 = 0; for (int k = 0; k < 3; k++) s2 += (V[3 * p[a] + k] - V[3 * p[b] + k]) * (V[3 * p[a] + k] - V[3 * p[b] + k]); return s2; };
            int s0 = d2(0, 2) <= d2(1, 3) ? 0 : 1;
            int q[6] = {s0, s0 + 1, s0 + 2, s0, s0 + 2, (s0 + 3) % 4};
            for (int t = 0; t < 6; t++) m->idx.push_back(cornerOut[o + q[t]]);
            for (int t = 0; t < 2; t++) m->triFace.push_back(fi < origin.size() ? origin[fi] + 1 : 0);
            continue;
        }
        for (size_t i = 1; i + 1 < p.size(); i++) {
            m->idx.push_back(cornerOut[o]); m->idx.push_back(cornerOut[o + i]); m->idx.push_back(cornerOut[o + i + 1]);
            m->triFace.push_back(fi < origin.size() ? origin[fi] + 1 : 0);
        }
    }
    m->nFaces = (int)f.size();
    for (int k = 0; k < 3; k++) { m->bbMin[k] = 1e30f; m->bbMax[k] = -1e30f; }
    for (int i = 0; i < nOut; i++) for (int k = 0; k < 3; k++) { m->bbMin[k] = std::min(m->bbMin[k], m->pos[3 * i + k]); m->bbMax[k] = std::max(m->bbMax[k], m->pos[3 * i + k]); }
    return m;
}

// smooth conversion: one B-spline face per cage quad (one per corner of other polygons), interpolating
// the Catmull-Clark limit surface on a regular grid. Shared borders use the same points and the same
// uniform parameters, so neighbouring faces meet exactly; creases stay sharp edges.
TopoDS_Shape FormCage::toBRep(int levels) const {
    int L = std::max(3, std::min(f.size() > 300 ? 3 : 4, levels + 2));   // 9 x 9 or 17 x 17 samples per face
    try {
        std::vector<double> V; std::vector<std::vector<int>> F; std::set<std::pair<int, int>> Cs;
        subdivide(L, V, F, &Cs);
        limitPositions(V, F, Cs);
        double lo[3] = {1e300, 1e300, 1e300}, hi[3] = {-1e300, -1e300, -1e300};
        for (size_t i = 0; i < V.size() / 3; i++) for (int k = 0; k < 3; k++) { lo[k] = std::min(lo[k], V[3 * i + k]); hi[k] = std::max(hi[k], V[3 * i + k]); }
        double size = std::max(hi[0] - lo[0], std::max(hi[1] - lo[1], hi[2] - lo[2]));
        auto P = [&](int i) { return gp_Pnt(V[3 * i], V[3 * i + 1], V[3 * i + 2]); };
        std::vector<long long> off(f.size() + 1, 0);
        for (size_t fi = 0; fi < f.size(); fi++) off[fi + 1] = off[fi] + (long long)f[fi].size();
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
        BRepBuilderAPI_Sewing sew(std::max(1e-4, size * 1e-5));
        int nFaces = 0;
        auto triangles = [&](const Grid& g) {   // fallback for a patch that cannot be interpolated
            int n = (int)g.size() - 1;
            for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
                gp_Pnt q[4] = {P(g[j][i]), P(g[j][i + 1]), P(g[j + 1][i + 1]), P(g[j + 1][i])};
                for (int t = 0; t < 2; t++) {
                    gp_Pnt a = q[0], b = q[t + 1], c = q[t + 2];
                    if (a.Distance(b) < 1e-9 || b.Distance(c) < 1e-9 || a.Distance(c) < 1e-9) continue;
                    BRepBuilderAPI_MakePolygon poly(a, b, c, Standard_True);
                    if (poly.IsDone()) { BRepBuilderAPI_MakeFace mf(poly.Wire(), Standard_True); if (mf.IsDone()) sew.Add(mf.Face()); }
                }
            }
        };
        auto patch = [&](const Grid& g) {
            int n = (int)g.size();
            TColgp_Array2OfPnt pts(1, n, 1, n);
            for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) pts(i + 1, j + 1) = P(g[j][i]);
            try {
                GeomAPI_PointsToBSplineSurface fit;
                fit.Interpolate(pts, Approx_IsoParametric);
                if (!fit.IsDone()) { triangles(g); return; }
                BRepBuilderAPI_MakeFace mf(fit.Surface(), Precision::Confusion());
                if (!mf.IsDone()) { triangles(g); return; }
                sew.Add(mf.Face()); nFaces++;
            } catch (Standard_Failure&) { triangles(g); }
        };
        int S1 = 1 << (L - 1);
        for (size_t fi = 0; fi < f.size(); fi++) {
            int sdeg = (int)f[fi].size();
            if (sdeg == 4) {
                int N = 2 * S1;
                Grid g(N + 1, std::vector<int>(N + 1, 0));
                std::array<Pt, 4> R = {Pt{0, 0}, Pt{N, 0}, Pt{N, N}, Pt{0, N}};
                Pt m{N / 2, N / 2};
                for (int k = 0; k < 4; k++) {
                    Pt a = R[k], b = R[(k + 1) % 4], z = R[(k + 3) % 4];
                    rec(off[fi] + k, 1, {a, Pt{(a.x + b.x) / 2, (a.y + b.y) / 2}, m, Pt{(z.x + a.x) / 2, (z.y + a.y) / 2}}, g);
                }
                patch(g);
            } else {
                for (int k = 0; k < sdeg; k++) {
                    Grid g(S1 + 1, std::vector<int>(S1 + 1, 0));
                    rec(off[fi] + k, 1, {Pt{0, 0}, Pt{S1, 0}, Pt{S1, S1}, Pt{0, S1}}, g);
                    patch(g);
                }
            }
        }
        if (!nFaces) return toBRepFaceted(levels);
        sew.Perform();
        TopoDS_Shape sh = sew.SewedShape();
        for (TopExp_Explorer ex(sh, TopAbs_SHELL); ex.More(); ex.Next()) {
            TopoDS_Shell shell = TopoDS::Shell(ex.Current());
            if (!shell.Closed()) continue;
            BRepBuilderAPI_MakeSolid ms(shell);
            if (!ms.IsDone()) continue;
            ShapeFix_Solid fix(ms.Solid()); fix.Perform();
            TopoDS_Shape solid = fix.Solid();
            if (BRepCheck_Analyzer(solid).IsValid()) return solid;
        }
        if (!sh.IsNull() && BRepCheck_Analyzer(sh).IsValid()) return sh;   // open forms stay surfaces
    } catch (Standard_Failure&) {}
    return toBRepFaceted(levels);
}

TopoDS_Shape FormCage::toBRepFaceted(int levels) const {
    std::vector<double> V; std::vector<std::vector<int>> F; std::set<std::pair<int, int>> Cs;
    subdivide(levels, V, F, &Cs);
    if (levels > 0) limitPositions(V, F, Cs);
    BRepBuilderAPI_Sewing sew(1e-4);
    auto P = [&](int i) { return gp_Pnt(V[3 * i], V[3 * i + 1], V[3 * i + 2]); };
    for (auto& p : F) {
        for (size_t i = 1; i + 1 < p.size(); i++) {
            gp_Pnt a = P(p[0]), b = P(p[i]), c = P(p[i + 1]);
            if (a.Distance(b) < 1e-9 || b.Distance(c) < 1e-9 || a.Distance(c) < 1e-9) continue;
            BRepBuilderAPI_MakePolygon poly(a, b, c, Standard_True);
            if (!poly.IsDone()) continue;
            BRepBuilderAPI_MakeFace mf(poly.Wire(), Standard_True);
            if (mf.IsDone()) sew.Add(mf.Face());
        }
    }
    sew.Perform();
    TopoDS_Shape s = sew.SewedShape();
    for (TopExp_Explorer ex(s, TopAbs_SHELL); ex.More(); ex.Next()) {
        TopoDS_Shell sh = TopoDS::Shell(ex.Current());
        if (sh.Closed()) {
            BRepBuilderAPI_MakeSolid ms(sh);
            if (ms.IsDone()) {
                ShapeFix_Solid fix(ms.Solid()); fix.Perform();
                return fix.Solid();
            }
        }
    }
    return s;
}

json FormCage::toJson() const {
    json j; j["v"] = v; j["f"] = f;
    json c = json::array(); for (auto& e : crease) c.push_back({e.first, e.second});
    for (auto& kv : creaseW) c.push_back({kv.first.first, kv.first.second, kv.second});
    j["crease"] = c; j["sym"] = symmetry; j["symOff"] = symOff; j["circ"] = circular;
    return j;
}
void FormCage::fromJson(const json& j) {
    v = jget(j, "v", std::vector<double>()); f = jget(j, "f", std::vector<std::vector<int>>());
    crease.clear(); creaseW.clear();
    // [a, b] a sharp crease; [a, b, w] a semi-sharp one of weight w (w >= 8 counts as sharp)
    if (j.contains("crease")) for (auto& e : j["crease"]) {
        if (e.size() >= 3 && e.at(2).get<double>() < 8) { if (e.at(2).get<double>() > 0) creaseW[E(e.at(0), e.at(1))] = e.at(2).get<double>(); }
        else crease.insert(E(e.at(0), e.at(1)));
    }
    const int np = (int)(v.size() / 3);
    for (auto& face : f) for (int i : face) if (i < 0 || i >= np) throw std::runtime_error("form: a face names point " + std::to_string(i) + ", the cage has " + std::to_string(np) + " points");
    for (auto it = crease.begin(); it != crease.end();) if (it->first < 0 || it->second < 0 || it->first >= np || it->second >= np) it = crease.erase(it); else ++it;
    for (auto it = creaseW.begin(); it != creaseW.end();) if (it->first.first < 0 || it->first.second < 0 || it->first.first >= np || it->first.second >= np) it = creaseW.erase(it); else ++it;
    symmetry = jget(j, "sym", 0); symOff = jget(j, "symOff", 0.0); circular = jget(j, "circ", 0);
}

} // namespace c4d
