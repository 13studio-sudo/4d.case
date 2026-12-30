#include "kernel/Mesher.h"
#include "core/Log.h"
#include "core/Settings.h"
#include "core/Util.h"
#include "core/Work.h"
#include <cmath>
#include <atomic>
#include <thread>
#include <unordered_set>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <map>
#include <IMeshTools_Parameters.hxx>
#include <BRep_Tool.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepGProp_Face.hxx>
#include <GCPnts_TangentialDeflection.hxx>
#include <Poly_Triangulation.hxx>
#include <TopoDS.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <Bnd_Box.hxx>
#include <BRepBndLib.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <Message_ProgressIndicator.hxx>
#include <Message_ProgressScope.hxx>
#include <Geom_Surface.hxx>
#include <Geom_RectangularTrimmedSurface.hxx>
#include <Geom_OffsetSurface.hxx>
#include <Geom_SurfaceOfLinearExtrusion.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Geom_BezierSurface.hxx>
#include <BRepAdaptor_Surface.hxx>
#include "kernel/Measure.h"
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <BRepTopAdaptor_FClass2d.hxx>
#include <gp_Pnt2d.hxx>
#include <TopExp_Explorer.hxx>
#include <array>
#include <unordered_map>
#include <chrono>
#include <cstdint>
#include <algorithm>

namespace c4d {

static void deflections(const TopoDS_Shape& s, double q, double& lin, double& ang) {
    Bnd_Box bb; BRepBndLib::Add(s, bb);
    double diag = bb.IsVoid() ? 100 : std::sqrt(bb.SquareExtent());
    q = std::max(0.0, std::min(1.0, q));
    // geometric scale: q 0 -> 0.4 % of the diagonal / 0.5 rad, q 1 -> 0.02 % / 0.06 rad. Reflection shading (metal,
    // zebra) shows the triangle structure when the angular deflection is coarse: highlight bands turn into saw teeth.
    lin = std::max(diag < 60 ? 0.012 : 1e-4, diag * 0.004 * std::pow(0.05, q));    // small parts: 6 microns is finer than any screen shows
    ang = 0.5 * std::pow(0.12, q);
}

// stops BRepMesh once a time budget is spent (checked from the meshing threads)
struct MeshBudget : Message_ProgressIndicator {
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now(); double lim;
    explicit MeshBudget(double s) : lim(s) {}
    Standard_Boolean UserBreak() override { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() > lim; }
    void Show(const Message_ProgressScope&, const Standard_Boolean) override {}
};

// straight in one direction: extrusions, and B-spline / Bezier patches of degree 1 one way
static bool isRuled(const TopoDS_Face& f) {
    TopLoc_Location l; Handle(Geom_Surface) s = BRep_Tool::Surface(f, l);
    while (!s.IsNull() && s->IsKind(STANDARD_TYPE(Geom_RectangularTrimmedSurface))) s = Handle(Geom_RectangularTrimmedSurface)::DownCast(s)->BasisSurface();
    while (!s.IsNull() && s->IsKind(STANDARD_TYPE(Geom_OffsetSurface))) s = Handle(Geom_OffsetSurface)::DownCast(s)->BasisSurface();
    if (s.IsNull()) return false;
    if (s->IsKind(STANDARD_TYPE(Geom_SurfaceOfLinearExtrusion))) return true;
    if (auto b = Handle(Geom_BSplineSurface)::DownCast(s)) return b->UDegree() == 1 || b->VDegree() == 1;
    if (auto z = Handle(Geom_BezierSurface)::DownCast(s)) return z->UDegree() == 1 || z->VDegree() == 1;
    return false;
}

// OCC leaves long triangles along the flat direction of a curved face; normals interpolated across them step the
// zebra stripes and the metal highlights. Split every inner edge whose end normals differ by more than maxAng
// (and longer than minLen) at its exact UV midpoint, red-green, a few levels. Face boundary edges are never split,
// so the mesh stays watertight with the neighbours.
static void refineByNormals(BRepGProp_Face& gf, std::vector<gp_Pnt2d>& uv, std::vector<gp_Pnt>& p,
                            std::vector<gp_Vec>& n, std::vector<std::array<int, 3>>& t, double maxAng, double minLen) {
    const double cosMax = std::cos(maxAng);
    auto key = [](int a, int b) { return a < b ? ((uint64_t)a << 32) | (uint32_t)b : ((uint64_t)b << 32) | (uint32_t)a; };
    for (int level = 0; level < 3 && t.size() < 400000; level++) {
        std::unordered_map<uint64_t, int> use;
        for (auto& tt : t) for (int k = 0; k < 3; k++) use[key(tt[k], tt[(k + 1) % 3])]++;
        std::unordered_map<uint64_t, int> mid;
        for (auto& tt : t) for (int k = 0; k < 3; k++) {
            int a = tt[k], b = tt[(k + 1) % 3]; uint64_t e = key(a, b);
            if (use[e] != 2 || mid.count(e)) continue;
            if (n[a].Dot(n[b]) > cosMax || p[a].Distance(p[b]) < minLen) continue;
            gp_Pnt2d m2((uv[a].X() + uv[b].X()) * 0.5, (uv[a].Y() + uv[b].Y()) * 0.5);
            gp_Pnt q; gp_Vec nn; gf.Normal(m2.X(), m2.Y(), q, nn);
            if (nn.Magnitude() < 1e-12) continue;
            nn.Normalize();
            mid[e] = (int)p.size(); uv.push_back(m2); p.push_back(q); n.push_back(nn);   // BRepGProp_Face works in the global frame (location applied)
        }
        if (mid.empty()) break;
        std::vector<std::array<int, 3>> out; out.reserve(t.size() * 2);
        for (auto& tt : t) {
            int m3[3]; int cnt = 0;
            for (int k = 0; k < 3; k++) { auto it = mid.find(key(tt[k], tt[(k + 1) % 3])); m3[k] = it == mid.end() ? -1 : it->second; cnt += m3[k] >= 0; }
            if (cnt == 0) { out.push_back(tt); continue; }
            if (cnt == 3) {
                out.push_back({tt[0], m3[0], m3[2]}); out.push_back({m3[0], tt[1], m3[1]});
                out.push_back({m3[2], m3[1], tt[2]}); out.push_back({m3[0], m3[1], m3[2]}); continue;
            }
            // rotate so the split edges come first: edge k = (v[k], v[k+1]), its midpoint m3[k]
            int r = 0;
            if (cnt == 1) { while (m3[r] < 0) r++; }
            else { while (!(m3[r] >= 0 && m3[(r + 1) % 3] >= 0)) r++; }
            int a = tt[r], b = tt[(r + 1) % 3], c = tt[(r + 2) % 3], mab = m3[r], mbc = m3[(r + 1) % 3];
            if (cnt == 1) { out.push_back({a, mab, c}); out.push_back({mab, b, c}); }
            else { out.push_back({a, mab, mbc}); out.push_back({mab, b, mbc}); out.push_back({a, mbc, c}); }
        }
        t.swap(out);
    }
}

static double triArea(const TopoDS_Face& f) {
    TopLoc_Location l; Handle(Poly_Triangulation) t = BRep_Tool::Triangulation(f, l); if (t.IsNull()) return 0; double a = 0;
    for (int k = 1; k <= t->NbTriangles(); k++) { int i, j, h; t->Triangle(k).Get(i, j, h); a += 0.5 * gp_Vec(t->Node(i), t->Node(j)).Crossed(gp_Vec(t->Node(i), t->Node(h))).Magnitude(); }
    return a;
}
// Beside a very small radius the boundary points of a large face can touch: BRepMesh then leaves out a piece of the face (a black
// gap in the picture) or the whole face. Every face is measured against its true area, a wrong one is meshed again by itself.
static std::map<int, TopoDS_Face> healFaces(const TopTools_IndexedMapOfShape& faces, double lin, double ang, const char* who) {
    struct Bad { int fi; TopoDS_Face f; double A, tol, best; bool got = false; }; std::vector<Bad> bad;
    for (int fi = 1; fi <= faces.Extent(); fi++) {
        TopoDS_Face f = TopoDS::Face(faces(fi)); GProp_GProps g; try { measure::surface(f, g); } catch (...) { continue; }
        double A = std::fabs(g.Mass()), tol = A * (BRepAdaptor_Surface(f, false).GetType() == GeomAbs_Plane ? 0.004 : 0.03) + 0.01, e0 = std::fabs(triArea(f) - A); if (e0 <= tol) continue;
        // edges the file itself only knows to a tenth of a millimeter: the area is not known better than tolerance x length, meshing again does not help
        try { double strip = 0; for (TopExp_Explorer x(f, TopAbs_EDGE); x.More(); x.Next()) { const TopoDS_Edge& e = TopoDS::Edge(x.Current()); const double t = BRep_Tool::Tolerance(e); if (t < 1e-3 || BRep_Tool::Degenerated(e)) continue; GProp_GProps l; BRepGProp::LinearProperties(e, l); strip += t * l.Mass(); } tol += std::min(strip, 0.1 * A); if (e0 <= tol) continue; } catch (...) {}
        bad.push_back({fi, f, A, tol, e0});
    }
    if (bad.empty()) return {};
    // each on a copy of its own: several at the same time, as far as the machine has threads left
    std::vector<TopoDS_Face> own(bad.size()), fixed(bad.size()); for (size_t i = 0; i < bad.size(); i++) try { own[i] = TopoDS::Face(BRepBuilderAPI_Copy(bad[i].f, true, false).Shape()); } catch (...) {}
    std::atomic<size_t> nx{0}; auto run = [&] { for (size_t i; (i = nx++) < bad.size();) {
        static const double K[9][3] = {{1, 1, 0.02}, {0.5, 1, 0.02}, {0.25, 0.7, 0.02}, {1, 0.5, 0.05}, {0.1, 0.5, 0.05}, {2, 1.5, 0.02}, {0.05, 0.35, 0.1}, {4, 2, 0.02}, {8, 3, 0.02}};
        Bad& q = bad[i]; if (own[i].IsNull()) continue;
        for (auto& k : K) {
            if (work::stopped()) break;
            try {
                TopoDS_Face c = TopoDS::Face(BRepBuilderAPI_Copy(own[i], true, false).Shape()); IMeshTools_Parameters p; p.Deflection = p.DeflectionInterior = lin * k[0]; p.Angle = std::min(0.6, ang * k[1]); p.AngleInterior = p.Angle * 0.5;
                p.MinSize = lin * k[0] * k[2]; p.Relative = p.InParallel = Standard_False; p.InternalVerticesMode = Standard_True; p.ControlSurfaceDeflection = Standard_False; Handle(MeshBudget) b = new MeshBudget(2.0); BRepMesh_IncrementalMesh(c, p, b->Start());
                double e = std::fabs(triArea(c) - q.A); if (e < q.best) { q.best = e; q.got = true; fixed[i] = c; } if (e <= q.tol) break;
            } catch (...) {}
        }
    } };
    static std::atomic<int> helpers{0}; const int most = std::max(1, (int)std::thread::hardware_concurrency() / 2); std::vector<std::thread> th;
    for (size_t i = 1; i < bad.size(); i++) { if (helpers++ >= most) { helpers--; break; } th.emplace_back([&] { run(); helpers--; }); }
    run(); for (auto& t : th) t.join();
    std::map<int, TopoDS_Face> out; int left = 0; double lost = 0; for (size_t i = 0; i < bad.size(); i++) { if (bad[i].got) out[bad[i].fi] = fixed[i]; if (bad[i].best > bad[i].tol) { left++; lost += bad[i].best; } }
    Log::info("mesh: %s: %d faces were not complete, %d still not (%.2f mm2)", who, (int)bad.size(), left, lost);
    return out;
}

static void meshInto(MeshData& m, const TopoDS_Shape& s, const TopTools_IndexedMapOfShape& faces, const TopTools_IndexedMapOfShape& edges,
                     const TopTools_IndexedMapOfShape& verts, double q, const char* who = "", bool display = false) {
    double lin, ang; deflections(s, q, lin, ang);
    bool small = false; { Bnd_Box bb; BRepBndLib::Add(s, bb); small = !bb.IsVoid() && bb.SquareExtent() < 60 * 60; }   // springs, clips: no long tries
    // a coarser triangulation left from a lower display quality: start clean
    for (int fi = 1; fi <= faces.Extent(); fi++) {
        TopLoc_Location l; Handle(Poly_Triangulation) old = BRep_Tool::Triangulation(TopoDS::Face(faces(fi)), l);
        if (!old.IsNull() && old->Deflection() > lin * 1.5) { BRepTools::Clean(s); break; }
    }
    // fine discretization can make the wires of a holed trimmed face touch (a panel-line gap next to a window): BRepMesh then meshes the face
    // without its inner wires - the openings fill in. healFaces below finds such a face by its area and repairs it alone.
    {
        // interior angle finer than the boundary one: OCC fans long slivers out of trimmed edges otherwise, and
        // interpolated normals across slivers streak reflections (metal / zebra) on gently curved trimmed faces
        IMeshTools_Parameters mp;
        mp.Deflection = lin; mp.Angle = ang; mp.Relative = Standard_False; mp.InParallel = small ? Standard_False : Standard_True;   // a small part is done before the threads of a busy machine have woken up
        mp.DeflectionInterior = lin; mp.AngleInterior = ang * 0.5; mp.MinSize = lin * 0.5;
        mp.InternalVerticesMode = Standard_True; mp.ControlSurfaceDeflection = small ? Standard_False : Standard_True;
        // the surface-deflection control fills long ruled faces (an extruded many-knot spline) with an isotropic grid:
        // millions of triangles, GBs of memory. Ruled faces are exact between their boundary nodes - mesh them first
        // without it (the full pass keeps their triangulation), and stop any other runaway face after a few seconds.
        IMeshTools_Parameters plain = mp; plain.ControlSurfaceDeflection = Standard_False;
        auto meshRuled = [&]() {
            TopoDS_Compound ruled; BRep_Builder bb; bb.MakeCompound(ruled); bool any = false;
            for (int fi = 1; fi <= faces.Extent(); fi++)
                if (isRuled(TopoDS::Face(faces(fi)))) { bb.Add(ruled, faces(fi)); any = true; }
            if (!any) return;
            Handle(MeshBudget) budget = new MeshBudget(small ? 3.0 : 20.0);      // rounded gear teeth: thousands of narrow ruled faces took minutes
            BRepMesh_IncrementalMesh(ruled, plain, budget->Start());
            if (budget->UserBreak()) { Log::info("display mesh: %s ruled faces over the time budget - coarser", who); BRepTools::Clean(s); plain.Deflection *= 3.0; plain.DeflectionInterior *= 3.0; plain.MinSize *= 3.0; plain.Angle = std::min(0.5, plain.Angle * 2.0); }
        };
        meshRuled();
        // over the time budget: try again coarser with the surface control kept (without it a curved face keeps only
        // its boundary nodes inside - long flat triangles crumple the reflections along tight blends); plain last
        bool done = false;
        IMeshTools_Parameters mq = mp;
        for (int tries = 0; tries < 3 && !done; tries++) {
            Handle(MeshBudget) budget = new MeshBudget(small ? 0.8 : 8.0);
            BRepMesh_IncrementalMesh(s, mq, budget->Start());
            if (!budget->UserBreak()) { done = true; break; }
            Log::info("display mesh: %s over the time budget - re-meshing coarser", who);
            BRepTools::Clean(s); meshRuled();
            mq.Deflection *= 2.0; mq.DeflectionInterior *= 2.0; mq.MinSize *= 2.0;
            mq.Angle = std::min(0.5, mq.Angle * 1.5); mq.AngleInterior = mq.Angle * 0.5;
        }
        if (!done) { Log::warn("display mesh: %s exceeded the time budget - meshed without surface control", who); BRepMesh_IncrementalMesh(s, plain); }
    }
    const std::map<int, TopoDS_Face> heal = healFaces(faces, lin, ang, who);
    for (int fi = 1; fi <= faces.Extent(); fi++) {
        auto hf = heal.find(fi); TopoDS_Face f = hf == heal.end() ? TopoDS::Face(faces(fi)) : hf->second;
        TopLoc_Location loc;
        Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(f, loc);
        if (tri.IsNull()) continue;
        gp_Trsf tr = loc.Transformation();
        uint32_t base = (uint32_t)(m.pos.size() / 3);
        BRepGProp_Face gf(f);
        bool hasUV = tri->HasUVNodes();
        std::vector<gp_Pnt2d> uvs; std::vector<gp_Pnt> ps; std::vector<gp_Vec> ns; std::vector<std::array<int, 3>> ts;
        for (int i = 1; i <= tri->NbNodes(); i++) {
            ps.push_back(tri->Node(i).Transformed(tr));
            gp_Vec n(0, 0, 1);
            if (hasUV) { gp_Pnt2d uv = tri->UVNode(i); uvs.push_back(uv); gp_Pnt pp; gf.Normal(uv.X(), uv.Y(), pp, n); }
            if (n.Magnitude() > 1e-12) n.Normalize();
            ns.push_back(n);
        }
        for (int t = 1; t <= tri->NbTriangles(); t++) { int a, b, c; tri->Triangle(t).Get(a, b, c); ts.push_back({a - 1, b - 1, c - 1}); }
        if (hasUV && q >= 0.5 && BRepAdaptor_Surface(f, false).GetType() != GeomAbs_Plane)
            refineByNormals(gf, uvs, ps, ns, ts, std::max(0.012, ang * 0.15), lin * 2);
        for (size_t i = 0; i < ps.size(); i++) {
            m.pos.push_back((float)ps[i].X()); m.pos.push_back((float)ps[i].Y()); m.pos.push_back((float)ps[i].Z());
            m.nrm.push_back((float)ns[i].X()); m.nrm.push_back((float)ns[i].Y()); m.nrm.push_back((float)ns[i].Z());
        }
        bool rev = f.Orientation() == TopAbs_REVERSED;
        for (auto& t3 : ts) {
            int a = t3[0], b = t3[1], c = t3[2];
            if (rev) std::swap(b, c);
            // a thin triangle that folds over on a flat B-spline face winds against the surface normals: it was lit from
            // behind and showed as a dark hair on the face. The normals are exact, so they decide the winding (display only).
            if (display && hasUV) {
                gp_Vec g = gp_Vec(ps[a], ps[b]).Crossed(gp_Vec(ps[a], ps[c])), s3 = ns[a] + ns[b] + ns[c];
                if (g.Dot(s3) < 0) std::swap(b, c);
            }
            m.idx.push_back(base + a); m.idx.push_back(base + b); m.idx.push_back(base + c);
            m.triFace.push_back(fi);
        }
        // flat-face fallback normals when UVs are missing
        if (!hasUV) {
            for (int t = 1; t <= tri->NbTriangles(); t++) {
                int a, b, c; tri->Triangle(t).Get(a, b, c); if (rev) std::swap(b, c);
                gp_Pnt A = tri->Node(a).Transformed(tr), B = tri->Node(b).Transformed(tr), C = tri->Node(c).Transformed(tr);
                gp_Vec n = gp_Vec(A, B).Crossed(gp_Vec(A, C)); if (n.Magnitude() < 1e-15) continue; n.Normalize();
                for (int k : {a, b, c}) { size_t o = (base + k - 1) * 3; m.nrm[o] = (float)n.X(); m.nrm[o + 1] = (float)n.Y(); m.nrm[o + 2] = (float)n.Z(); }
            }
        }
    }
    m.nFaces = faces.Extent();
    m.edges.resize(edges.Extent());
    for (int ei = 1; ei <= edges.Extent(); ei++) {
        TopoDS_Edge e = TopoDS::Edge(edges(ei));
        if (BRep_Tool::Degenerated(e)) continue;
        try {
            BRepAdaptor_Curve c(e);
            GCPnts_TangentialDeflection d(c, ang * 0.6, lin * 0.5, 2);
            auto& out = m.edges[ei - 1];
            for (int i = 1; i <= d.NbPoints(); i++) { gp_Pnt p = d.Value(i); out.push_back((float)p.X()); out.push_back((float)p.Y()); out.push_back((float)p.Z()); }
        } catch (...) {}
    }
    for (int vi = 1; vi <= verts.Extent(); vi++) {
        gp_Pnt p = BRep_Tool::Pnt(TopoDS::Vertex(verts(vi)));
        m.verts.push_back((float)p.X()); m.verts.push_back((float)p.Y()); m.verts.push_back((float)p.Z());
    }
    for (int k = 0; k < 3; k++) { m.bbMin[k] = 1e30f; m.bbMax[k] = -1e30f; }
    for (size_t i = 0; i < m.pos.size(); i += 3) for (int k = 0; k < 3; k++) { m.bbMin[k] = std::min(m.bbMin[k], m.pos[i + k]); m.bbMax[k] = std::max(m.bbMax[k], m.pos[i + k]); }
    for (auto& e : m.edges) for (size_t i = 0; i < e.size(); i += 3) for (int k = 0; k < 3; k++) { m.bbMin[k] = std::min(m.bbMin[k], e[i + k]); m.bbMax[k] = std::max(m.bbMax[k], e[i + k]); }
}

std::shared_ptr<MeshData> meshShape(const TopoDS_Shape& s, double q) {
    auto m = std::make_shared<MeshData>();
    if (s.IsNull()) return m;
    TopTools_IndexedMapOfShape F, E, V;
    TopExp::MapShapes(s, TopAbs_FACE, F); TopExp::MapShapes(s, TopAbs_EDGE, E); TopExp::MapShapes(s, TopAbs_VERTEX, V);
    try { meshInto(*m, s, F, E, V, q); } catch (...) { Log::warn("meshing failed"); }
    return m;
}

std::shared_ptr<MeshData> meshFaces(const std::vector<TopoDS_Face>& faces, double q) {
    auto m = std::make_shared<MeshData>();
    TopTools_IndexedMapOfShape F, E, V;
    for (auto& f : faces) F.Add(f);
    if (faces.empty()) return m;
    TopoDS_Compound c; BRep_Builder b; b.MakeCompound(c); for (auto& f : faces) b.Add(c, f);
    try { meshInto(*m, c, F, E, V, q); } catch (...) {}
    return m;
}

namespace { struct Kept { TopoDS_Shape s; std::shared_ptr<MeshData> m; std::shared_ptr<TopoMaps> maps; long used; }; std::map<const void*, Kept> memo; long tick = 0; float quality = -1; }

void ensureMeshes(std::vector<Body>& bodies) {
    if (quality != (float)S().meshQuality) { memo.clear(); quality = (float)S().meshQuality; }
    std::vector<Body*> todo; for (auto& b : bodies) if (b.visible && !b.mesh && !b.meshOnly && !b.shape.IsNull() && !memo.count(b.shape.TShape().get())) todo.push_back(&b);
    if (todo.size() < 12) return;
    // a mesh is written into the faces and edges: two threads must not work on bodies that share some. Those wait for the single pass (ensureMesh)
    std::unordered_set<const void*> taken; std::vector<Body*> own;
    for (Body* b : todo) { const TopoMaps& t = b->topo(); bool free = true; std::vector<const void*> k; for (auto* m : {&t.faces, &t.edges}) for (int i = 1; i <= m->Extent() && free; i++) { const void* p = (*m)(i).TShape().get(); if (taken.count(p)) free = false; else k.push_back(p); }
        if (free) { taken.insert(k.begin(), k.end()); own.push_back(b); } }
    std::sort(own.begin(), own.end(), [](const Body* a, const Body* b) { return a->topo().faces.Extent() > b->topo().faces.Extent(); });
    Activity a(strf("Meshing %d parts", (int)own.size()));
    std::vector<std::shared_ptr<MeshData>> done(own.size()); std::atomic<size_t> nx{0}, nd{0}; std::vector<std::thread> th; const float q = quality;
    const int nt = std::max(2, std::min(8, (int)std::thread::hardware_concurrency() / 2));
    for (int k = 0; k < nt; k++) th.emplace_back([&] { for (;;) { size_t i = nx++; if (i >= own.size() || work::stopped()) break; work::Item line("Meshing " + own[i]->name); try { auto m = std::make_shared<MeshData>(); const TopoMaps& t = own[i]->topo(); meshInto(*m, own[i]->shape, t.faces, t.edges, t.verts, q, own[i]->name.c_str(), true); done[i] = m; } catch (...) { line.fail("tried again"); }
        const size_t d = ++nd; work::step(strf("Meshing part %d of %d", (int)d, (int)own.size()), 0.70f + 0.28f * d / own.size()); } });      // no answer: the single pass tries again
    for (auto& t : th) t.join();
    for (size_t i = 0; i < own.size(); i++) if (done[i]) { own[i]->mesh = done[i]; memo[own[i]->shape.TShape().get()] = {own[i]->shape, done[i], own[i]->maps, ++tick}; }
}

std::vector<ReadyMesh> meshBeside(const std::vector<std::pair<TopoDS_Shape, std::string>>& shapes, double q) {
    std::vector<Body> v; std::unordered_set<const void*> taken; std::vector<size_t> own;
    for (auto& s : shapes) { Body b; b.shape = s.first; b.name = s.second; v.push_back(b); }
    for (size_t i = 0; i < v.size(); i++) {      // bodies that share faces or edges are left to the single pass (ensureMesh)
        const TopoMaps& t = v[i].topo(); bool free = true;
        for (auto* m : {&t.faces, &t.edges}) for (int k = 1; k <= m->Extent(); k++) free = taken.insert((*m)(k).TShape().get()).second && free;
        if (free) own.push_back(i);
    }
    std::sort(own.begin(), own.end(), [&](size_t a, size_t b) { return v[a].topo().faces.Extent() > v[b].topo().faces.Extent(); });
    work::many(own.size(), [&](size_t k) {
        Body& b = v[own[k]]; const TopoMaps& t = b.topo(); work::Item line("Meshing " + b.name);
        try { auto m = std::make_shared<MeshData>(); meshInto(*m, b.shape, t.faces, t.edges, t.verts, q, b.name.c_str(), true); b.mesh = m; } catch (...) { line.fail("tried again when it is shown"); }      // no answer: the single pass tries again
    }, "Meshing part", 0.70f, 1.f);
    std::vector<ReadyMesh> r; for (size_t i : own) if (v[i].mesh) r.push_back({v[i].shape, v[i].mesh, v[i].maps});
    return r;
}
void adoptMeshes(const std::vector<ReadyMesh>& v, double q) {
    if (quality != (float)S().meshQuality) { memo.clear(); quality = (float)S().meshQuality; }
    if (quality != (float)q) return;      // the display quality was changed meanwhile
    for (auto& m : v) memo[m.shape.TShape().get()] = {m.shape, m.mesh, m.maps, ++tick};
}

static std::shared_ptr<MeshData> movedMesh(const MeshData& o, const gp_Trsf& T) {
    auto m = std::make_shared<MeshData>(); m->pos = o.pos; m->nrm = o.nrm; m->idx = o.idx; m->triFace = o.triFace; m->edges = o.edges; m->verts = o.verts; m->nFaces = o.nFaces;
    const gp_Mat R = T.VectorialPart(); const gp_XYZ d = T.TranslationPart();
    auto put = [&](std::vector<float>& v, bool point) { for (size_t i = 0; i + 2 < v.size(); i += 3) { gp_XYZ p(v[i], v[i + 1], v[i + 2]); p.Multiply(R); if (point) p += d; v[i] = (float)p.X(); v[i + 1] = (float)p.Y(); v[i + 2] = (float)p.Z(); } };
    put(m->pos, true); put(m->nrm, false); put(m->verts, true); for (auto& e : m->edges) put(e, true);
    for (int k = 0; k < 3; k++) { m->bbMin[k] = 1e30f; m->bbMax[k] = -1e30f; }
    auto box = [&](const std::vector<float>& v) { for (size_t i = 0; i + 2 < v.size(); i += 3) for (int k = 0; k < 3; k++) { m->bbMin[k] = std::min(m->bbMin[k], v[i + k]); m->bbMax[k] = std::max(m->bbMax[k], v[i + k]); } };
    box(m->pos); for (auto& e : m->edges) box(e);
    return m;
}

void ensureMesh(Body& b) {
    if (b.mesh || b.shape.IsNull()) return;
    // the same shape again (replay after a change elsewhere): the same display mesh
    if (quality != (float)S().meshQuality) { memo.clear(); quality = (float)S().meshQuality; }
    const void* key = b.shape.TShape().get(); auto it = memo.find(key);
    if (it != memo.end() && it->second.s.IsEqual(b.shape)) { b.mesh = it->second.m; b.maps = it->second.maps; it->second.used = ++tick; return; }
    // the same part in another place (forty screws of one kind): its mesh moved there
    if (it != memo.end() && it->second.s.Orientation() == b.shape.Orientation()) {
        const gp_Trsf T = b.shape.Location().Transformation() * it->second.s.Location().Transformation().Inverted();
        if (!T.IsNegative() && std::fabs(T.ScaleFactor() - 1) < 1e-9) { it->second.used = ++tick; b.mesh = movedMesh(*it->second.m, T); return; }
    }
    Activity a("Meshing " + b.name);
    auto m = std::make_shared<MeshData>();
    const TopoMaps& t = b.topo();
    try { meshInto(*m, b.shape, t.faces, t.edges, t.verts, S().meshQuality, b.name.c_str(), true); } catch (...) { Log::warn("meshing %s failed", b.name.c_str()); }
    b.mesh = m; memo[key] = {b.shape, m, b.maps, ++tick};
    if (memo.size() > 1500) { auto o = memo.begin(); for (auto i = memo.begin(); i != memo.end(); ++i) if (i->second.used < o->second.used) o = i; memo.erase(o); }
}

// Flow lines: each face's own U/V isoparms, clipped to its trimmed domain. sp <= 0 (default): the isoparms at the
// surface's knots (its span lines) - its real structure, as sparse as its spans, like the edge loops of a
// subdivision cage. sp > 0: isoparms about sp mm apart. Shows how a patch flows (bunching, twist, pinch).
static void flowFace(const TopoDS_Face& f, double sp, std::vector<float>& out) {
    double u0, u1, v0, v1; BRepTools::UVBounds(f, u0, u1, v0, v1);
    if (!(u1 > u0) || !(v1 > v0)) return;
    TopLoc_Location loc; Handle(Geom_Surface) sf = BRep_Tool::Surface(f, loc);
    if (sf.IsNull()) return;
    const gp_Trsf tr = loc.Transformation();
    const bool rev = f.Orientation() == TopAbs_REVERSED;
    auto len = [&](bool alongU) {                         // longest of three lines across the domain
        double best = 0;
        for (int k = 0; k < 3; k++) {
            double c = alongU ? v0 + (v1 - v0) * (0.1 + 0.4 * k) : u0 + (u1 - u0) * (0.1 + 0.4 * k), L = 0;
            gp_Pnt a;
            for (int i = 0; i <= 24; i++) {
                double t = alongU ? u0 + (u1 - u0) * i / 24 : v0 + (v1 - v0) * i / 24;
                gp_Pnt b = alongU ? sf->Value(t, c) : sf->Value(c, t);
                if (i) L += a.Distance(b);
                a = b;
            }
            best = std::max(best, L);
        }
        return best;
    };
    const double Lu = len(true), Lv = len(false);
    std::vector<double> us, vs;                           // constant-u lines, constant-v lines
    Handle(Geom_Surface) base = sf;
    if (auto rt = Handle(Geom_RectangularTrimmedSurface)::DownCast(base)) base = rt->BasisSurface();
    Handle(Geom_BSplineSurface) bs = Handle(Geom_BSplineSurface)::DownCast(base);
    if (sp <= 0 && !bs.IsNull()) {
        for (int i = 2; i < bs->NbUKnots(); i++) { double k = bs->UKnot(i); if (k > u0 + 1e-9 && k < u1 - 1e-9) us.push_back(k); }
        for (int i = 2; i < bs->NbVKnots(); i++) { double k = bs->VKnot(i); if (k > v0 + 1e-9 && k < v1 - 1e-9) vs.push_back(k); }
    } else {
        const double d = sp > 0 ? sp : 200.0;             // no CV net (planes, cylinders, sweeps): coarse even lines
        if (Lu < d * 0.5 && Lv < d * 0.5) return;
        const int mu = std::clamp((int)std::lround(Lu / d), 1, sp > 0 ? 400 : 12), mv = std::clamp((int)std::lround(Lv / d), 1, sp > 0 ? 400 : 12);
        for (int k = 1; k < mu; k++) us.push_back(u0 + (u1 - u0) * k / mu);
        for (int k = 1; k < mv; k++) vs.push_back(v0 + (v1 - v0) * k / mv);
    }
    if (us.empty() && vs.empty()) return;
    BRepTopAdaptor_FClass2d cls(f, 1e-7);
    auto in = [&](double u, double v) { TopAbs_State st = cls.Perform(gp_Pnt2d(u, v)); return st == TopAbs_IN || st == TopAbs_ON; };
    // 0.4 mm off the surface, on both sides (an open skin is seen from either side): the lines win over the
    // display mesh's chords and stay hidden behind other surfaces
    const double lift = 0.4;
    struct LP { gp_Pnt a, b; };
    auto pt = [&](double u, double v) {
        gp_Pnt p; gp_Vec du, dv; sf->D1(u, v, p, du, dv);
        gp_Vec n = du.Crossed(dv); double m = n.Magnitude();
        if (m > 1e-12) { n /= m; if (rev) n.Reverse(); } else n = gp_Vec(0, 0, 0);
        return LP{p.Translated(n * lift).Transformed(tr), p.Translated(n * -lift).Transformed(tr)};
    };
    auto seg = [&](const LP& a, const LP& b) {
        out.insert(out.end(), {(float)a.a.X(), (float)a.a.Y(), (float)a.a.Z(), (float)b.a.X(), (float)b.a.Y(), (float)b.a.Z(),
                               (float)a.b.X(), (float)a.b.Y(), (float)a.b.Z(), (float)b.b.X(), (float)b.b.Y(), (float)b.b.Z()});
    };
    // one isoparm: constant u (alongV) or constant v, marched in steps, ends found on the trim by bisection
    auto line = [&](bool alongV, double c, double t0, double t1, int n) {
        auto UV = [&](double t, double& u, double& v) { if (alongV) { u = c; v = t; } else { u = t; v = c; } };
        double pu, pv, prevT = t0; UV(t0, pu, pv);
        bool prevIn = in(pu, pv);
        for (int i = 1; i <= n; i++) {
            double t = t0 + (t1 - t0) * i / n, u, v; UV(t, u, v);
            bool nowIn = in(u, v);
            if (prevIn || nowIn) {
                double a = prevT, b = t;
                if (prevIn != nowIn) {                    // crosses the trim: find the boundary
                    double lo = prevIn ? prevT : t, hi = prevIn ? t : prevT;
                    for (int k = 0; k < 10; k++) { double mid = 0.5 * (lo + hi), mu, mv; UV(mid, mu, mv); (in(mu, mv) ? lo : hi) = mid; }
                    if (prevIn) b = lo; else a = lo;
                }
                double au, av, bu, bv; UV(a, au, av); UV(b, bu, bv);
                seg(pt(au, av), pt(bu, bv));
            }
            prevIn = nowIn; prevT = t;
        }
    };
    const int nv = std::clamp((int)std::ceil(Lv / 10.0), 24, 600), nu = std::clamp((int)std::ceil(Lu / 10.0), 24, 600);
    for (double u : us) line(true, u, v0, v1, nv);
    for (double v : vs) line(false, v, u0, u1, nu);
}

void ensureFlow(Body& b, double sp) {
    if (!b.mesh || b.shape.IsNull() || b.meshOnly) return;
    sp = sp > 0 ? std::max(2.0, sp) : 0.0;           // 0: the span lines (knots)
    if (std::fabs(b.mesh->flowSpacing - sp) < 1e-6) return;
    Activity a("Flow lines " + b.name);
    std::vector<float> out;
    const TopoMaps& t = b.topo();
    for (int i = 1; i <= t.faces.Extent() && out.size() < 12u * 600000u; i++) {
        try { flowFace(TopoDS::Face(t.faces(i)), sp, out); } catch (...) {}
    }
    b.mesh->flow.swap(out); b.mesh->flowSpacing = (float)sp;
}

void ensureProfileMeshes(SketchObj& s) {
    if (s.profMesh) return;
    auto v = std::make_shared<std::vector<std::shared_ptr<MeshData>>>();
    for (auto& f : s.profiles) v->push_back(meshFaces({f}, 0.4));
    s.profMesh = v;
}

} // namespace c4d
