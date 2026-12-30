// 4D CASE - parts from one description (see Part.h, docs/PART.md)
#include <TColStd_HArray1OfInteger.hxx>
#include <TColStd_HArray1OfReal.hxx>
#include <BRep_Tool.hxx>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <BinTools.hxx>
#include <Poly_Triangulation.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <memory>
#include <mutex>
#include <thread>
#include "kernel/Part.h"
#include "kernel/Features.h"
#include "core/Util.h"
#include "core/Log.h"
#include "core/Crash.h"
#include <cmath>
#include <algorithm>
#include <functional>
#include <sstream>
#include <set>
#include <gp_Circ.hxx>
#include <gp_Elips.hxx>
#include <gp_Pln.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Wire.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Edge.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <BRep_Builder.hxx>
#include <BRepLib.hxx>
#include <TColStd_Array1OfReal.hxx>
#include <TColStd_Array1OfInteger.hxx>
#include <Geom_BSplineSurface.hxx>
#include <TColgp_Array2OfPnt.hxx>
#include <BRepBuilderAPI_FindPlane.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <ShapeFix_Face.hxx>
#include <Geom_Plane.hxx>
#include <BRepTools.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepBuilderAPI_MakeSolid.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRepPrimAPI_MakeTorus.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRepOffsetAPI_MakePipeShell.hxx>
#include <BRepOffsetAPI_MakeOffsetShape.hxx>
#include <BRepLib.hxx>
#include <BRepOffsetAPI_MakeThickSolid.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepFilletAPI_MakeChamfer.hxx>
#include <BRepCheck_Analyzer.hxx>
#include "kernel/Measure.h"
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <BRepLProp_SLProps.hxx>
#include <GCPnts_AbscissaPoint.hxx>
#include <Geom2d_Curve.hxx>
#include <chrono>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepGProp.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <Bnd_Box.hxx>
#include <BRepBndLib.hxx>
#include <GProp_GProps.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <ShapeFix_Shape.hxx>
#include <GeomAPI_Interpolate.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_CylindricalSurface.hxx>
#include <Geom2d_Line.hxx>
#include <TColgp_HArray1OfPnt.hxx>
#include <Standard_Failure.hxx>

namespace c4d {
using std::vector; using std::string;
static double N(const json& j, const char* k, double d) { return fval(j, k, d, ExprKind::Length); }
static double num(const json& v) { if (v.is_number()) return v.get<double>(); json t = {{"v", v}}; return fval(t, "v", 0, ExprKind::Length); }
static gp_Pnt pnt(const json& v) { return gp_Pnt(num(v.at(0)), num(v.at(1)), v.size() > 2 ? num(v.at(2)) : 0); }
static gp_Dir dirOf(const json& v) {
    if (v.is_string()) { string s = v.get<string>(); double k = 1; if (!s.empty() && s[0] == '-') { k = -1; s = s.substr(1); }
        if (s == "x" || s == "X") return gp_Dir(k, 0, 0); if (s == "y" || s == "Y") return gp_Dir(0, k, 0); if (s == "z" || s == "Z") return gp_Dir(0, 0, k);
        throw std::runtime_error("direction: x y z -x -y -z or [dx,dy,dz]"); }
    return gp_Dir(num(v.at(0)), num(v.at(1)), num(v.at(2)));
}
gp_Ax2 partFrame(const json& j) {
    gp_Pnt o = j.contains("at") ? pnt(j["at"]) : gp_Pnt(0, 0, 0);
    gp_Dir z = j.contains("ax") ? dirOf(j["ax"]) : gp_Dir(0, 0, 1);
    gp_Dir x = j.contains("x") && !j["x"].is_number() ? dirOf(j["x"]) : std::fabs(z.X()) < 0.9 ? gp_Dir(1, 0, 0) : gp_Dir(0, 1, 0);
    return gp_Ax2(o, z, x);
}
gp_Trsf partPlace(const json& j) {
    gp_Ax2 f = partFrame(j); gp_Trsf t; t.SetTransformation(gp_Ax3(f), gp_Ax3()); 
    if (j.contains("rot")) { auto r = j["rot"]; const gp_Dir d[3] = {gp_Dir(1, 0, 0), gp_Dir(0, 1, 0), gp_Dir(0, 0, 1)}; gp_Trsf all;
        for (int i = 0; i < 3; i++) { gp_Trsf q; q.SetRotation(gp_Ax1(gp_Pnt(), d[i]), num(r.at(i)) * M_PI / 180); all = q * all; } t = t * all; }
    if (j.contains("mirror")) { string m = j["mirror"]; gp_Trsf q; q.SetMirror(gp_Ax2(gp_Pnt(), m == "xz" ? gp_Dir(0, 1, 0) : m == "yz" ? gp_Dir(1, 0, 0) : gp_Dir(0, 0, 1))); t = q * t; }
    return t;
}

// ---------------------------------------------------------------- shapes
static TopoDS_Shape moved(const TopoDS_Shape& s, const gp_Trsf& t) { TopoDS_Shape r = BRepBuilderAPI_Transform(s, t, true).Shape(); BRepTools::Clean(r); return r; }
static TopoDS_Shape unify(const TopoDS_Shape& s) {
    int nf = 0; for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) nf++;
    if (nf > 3000) return s;
    try { ShapeUpgrade_UnifySameDomain u(s, true, true, false); u.Build(); return u.Shape(); } catch (...) { return s; }
}
// OCCT can answer "done, no errors" and hand back the body with cuts missing (seen with 17 cutters on a free-form body, 22 Dec 2026).
// Test: a point just inside a cutter that was inside the body must not be inside the result.
// the quick measure on purpose: it gives the same number for the same shape, so "nothing changed" can be told; the exact one differs in the fifth digit
static double volumeOf(const TopoDS_Shape& s) { GProp_GProps g; BRepGProp::VolumeProperties(s, g); return g.Mass(); }
static int lostCut(const TopoDS_Shape& a, const TopoDS_Shape& r, const vector<TopoDS_Shape>& tools) {
    bool free = false; for (TopExp_Explorer ex(a, TopAbs_FACE); ex.More() && !free; ex.Next()) { auto t = BRepAdaptor_Surface(TopoDS::Face(ex.Current()), false).GetType(); free = t == GeomAbs_BSplineSurface || t == GeomAbs_BezierSurface; }
    if (!free && tools.size() < 6) { double vt = 0; for (auto& t : tools) vt += std::fabs(volumeOf(t)); if (volumeOf(a) - volumeOf(r) > 0.01 * vt) return -1; }      // simple bodies with few cuts: tested only when next to nothing was taken away; large batches are tested cut by cut
    Bnd_Box box; BRepBndLib::Add(a, box, false);      // the kernel can call a point far outside a freeform body "inside": such points are left out
    BRepClass3d_SolidClassifier ca(a), cr(r); auto in = [](BRepClass3d_SolidClassifier& c, const gp_Pnt& p) { c.Perform(p, 1e-6); return c.State() == TopAbs_IN; };
    for (size_t i = 0; i < tools.size(); i++) { BRepClass3d_SolidClassifier ct(tools[i]); int n = 0;
        for (TopExp_Explorer ex(tools[i], TopAbs_FACE); ex.More() && n < 24; ex.Next()) { const TopoDS_Face f = TopoDS::Face(ex.Current()); double u0, u1, v0, v1; BRepTools::UVBounds(f, u0, u1, v0, v1); BRepAdaptor_Surface sf(f);
            for (double k : {0.5, 0.23, 0.97, 0.1}) {      // the last two: near the ends of a wall, a long cutter often reaches into the body with its end only
                gp_Pnt q; gp_Vec du, dv; sf.D1(u0 + (u1 - u0) * k, v0 + (v1 - v0) * (1 - k * 0.9), q, du, dv); gp_Vec nn = du.Crossed(dv); if (nn.Magnitude() < 1e-12) continue; nn.Normalize();
                for (double d : {0.15, -0.15}) { gp_Pnt w = q.Translated(nn * d); if (box.IsOut(w) || !in(ct, w)) continue; n++; if (!in(ca, w) || !in(cr, w)) continue;
                    const gp_Pnt w2 = w.Translated(gp_Vec(0.031, -0.047, 0.023)); if (in(ct, w2) && in(ca, w2) && in(cr, w2)) return (int)i; } } } }
    return -1;
}
static TopoDS_Shape boolMany(const TopoDS_Shape& a, const vector<TopoDS_Shape>& tools, int op, bool last = false) {
    if (tools.empty()) return a;
    if (op == 1) {                                        // cutters that cannot reach the body are left out: on free-form bodies each of them costs seconds
        Bnd_Box ba; BRepBndLib::Add(a, ba, false); vector<TopoDS_Shape> reach; for (auto& t : tools) { Bnd_Box bt; BRepBndLib::Add(t, bt, false); if (!ba.IsOut(bt)) reach.push_back(t); }
        if (reach.empty()) return a; if (reach.size() < tools.size()) return boolMany(a, reach, op, last); }
    std::string why;
    int round = 0;
    for (double fz : {1e-6, 1e-5, 1e-4}) {
        if (round++ == 1) {
            if (tools.size() > 1) break;                  // a batch fails when one tool is bad: go on one by one
            if (op == 1 && tools.size() == 1) {                  // a tool that touches no face: OCCT gives up; it is either outside (nothing to do) or a closed cavity
                try { TopoDS_Compound sh; BRep_Builder bb; bb.MakeCompound(sh); for (TopExp_Explorer ex(a, TopAbs_SHELL); ex.More(); ex.Next()) bb.Add(sh, ex.Current()); TopExp_Explorer ts(tools[0], TopAbs_SHELL); BRepExtrema_DistShapeShape d(sh, ts.Current());
                    if (d.IsDone() && d.Value() > 1e-4) { gp_Pnt q = BRep_Tool::Pnt(TopoDS::Vertex(TopExp_Explorer(tools[0], TopAbs_VERTEX).Current())); TopTools_ListOfShape keep; bool in = false; TopoDS_Compound out; bb.MakeCompound(out);
                        for (TopExp_Explorer ex(a, TopAbs_SOLID); ex.More(); ex.Next()) { BRepClass3d_SolidClassifier c(ex.Current(), q, 1e-6); if (c.State() == TopAbs_IN) { in = true; TopoDS_Solid s = TopoDS::Solid(ex.Current().EmptyCopied()); for (TopExp_Explorer q2(ex.Current(), TopAbs_SHELL); q2.More(); q2.Next()) bb.Add(s, q2.Current()); bb.Add(s, ts.Current().Reversed()); bb.Add(out, s); } else bb.Add(out, ex.Current()); }
                        if (!in) return a; Log::warn("part: a cut lies fully inside the body (closed cavity)"); return out; } } catch (const Standard_Failure&) {} }
        }

        try {
            std::unique_ptr<BRepAlgoAPI_BooleanOperation> x;
            if (op == 0) x.reset(new BRepAlgoAPI_Fuse()); else if (op == 1) x.reset(new BRepAlgoAPI_Cut()); else x.reset(new BRepAlgoAPI_Common());
            TopTools_ListOfShape la, lb; la.Append(a); for (auto& t : tools) lb.Append(t);
            x->SetArguments(la); x->SetTools(lb); x->SetFuzzyValue(fz); x->SetRunParallel(tools.size() > 8); x->SetNonDestructive(true); x->Build();
            if (x->IsDone() && !x->HasErrors() && !x->Shape().IsNull()) {
                int lost = -1; if (op == 1 && !Crash::guard("cut test", [&] { lost = lostCut(a, x->Shape(), tools); })) { lost = -1; Log::warn("part: a cut could not be tested"); } if (lost < 0) return x->Shape();
                why = "a cut was lost"; Log::warn("part: cut %d of %d was lost by the kernel, trying again", lost + 1, (int)tools.size()); continue; }
            std::ostringstream os; x->DumpErrors(os); why = os.str();
        } catch (const Standard_Failure& e) { why = e.GetMessageString() ? e.GetMessageString() : ""; }
    }
    if (tools.size() > 1 && op < 2) {                    // one tool after the other, so a bad one can be named
        TopoDS_Shape r = a; string bad; if (!BRepCheck_Analyzer(a).IsValid()) bad = "body not valid before"; for (size_t i = 0; i < tools.size(); i++) { try { r = boolMany(r, {tools[i]}, op); if (bad.empty() && !BRepCheck_Analyzer(r).IsValid()) bad = strf("body not valid after tool %d", (int)i + 1); } catch (const std::exception& e) { Bnd_Box b; BRepBndLib::Add(tools[i], b); double x[6] = {0}; if (!b.IsVoid()) b.Get(x[0], x[1], x[2], x[3], x[4], x[5]);
            throw std::runtime_error(strf("%s of tool %d failed (%s %s), box %.1f %.1f %.1f .. %.1f %.1f %.1f", op ? "cut" : "join", (int)i + 1, bad.c_str(), e.what(), x[0], x[1], x[2], x[3], x[4], x[5])); } } return r; }
    if (!last) {                                         // heal the body, then move the tool by a fraction of a micron or two
        try { ShapeFix_Shape fx(a); fx.Perform(); return boolMany(fx.Shape(), tools, op, true); } catch (const std::exception&) {}
        for (double e : {2e-4, -3e-4, 9e-4}) { gp_Trsf t; t.SetTranslation(gp_Vec(e, e * 0.7, -e * 1.3)); try { return boolMany(a, {moved(tools[0], t)}, op, true); } catch (const std::exception&) {} } }
    throw std::runtime_error("boolean failed " + why);
}

// ---------------------------------------------------------------- 2D profiles (in the xy plane)
static TopoDS_Edge arc3(const gp_Pnt& a, const gp_Pnt& m, const gp_Pnt& b) { GC_MakeArcOfCircle g(a, m, b); if (!g.IsDone()) return BRepBuilderAPI_MakeEdge(a, b).Edge(); return BRepBuilderAPI_MakeEdge(g.Value()).Edge(); }
static gp_Pnt pol(double r, double a, double cx = 0, double cy = 0) { return gp_Pnt(cx + r * cos(a), cy + r * sin(a), 0); }
static TopoDS_Edge splineEdge(const vector<gp_Pnt>& P, bool closed) {
    Handle(TColgp_HArray1OfPnt) A = new TColgp_HArray1OfPnt(1, (int)P.size()); for (size_t i = 0; i < P.size(); i++) A->SetValue((int)i + 1, P[i]);
    GeomAPI_Interpolate ip(A, closed, 1e-7); ip.Perform(); if (!ip.IsDone()) throw std::runtime_error("spline failed"); return BRepBuilderAPI_MakeEdge(ip.Curve()).Edge();
}
static TopoDS_Wire wireFrom(const vector<TopoDS_Edge>& E) {
    BRepBuilderAPI_MakeWire mw; TopTools_ListOfShape l; for (auto& e : E) l.Append(e); mw.Add(l);
    if (!mw.IsDone()) throw std::runtime_error("profile is not one closed line"); return mw.Wire();
}
// polygon with optional corner radius per point [x, y, r]; {arc:[xm,ym]} between two points: an arc through that point
static TopoDS_Wire polyWire(const json& pts) {
    struct P { double x, y, r; bool via; }; vector<P> v;
    for (auto& q : pts) { if (q.is_object()) { auto a = q.at("arc"); v.push_back({num(a.at(0)), num(a.at(1)), 0, true}); } else v.push_back({num(q.at(0)), num(q.at(1)), q.size() > 2 ? num(q.at(2)) : 0, false}); }
    size_t n = v.size(); if (n < 2) throw std::runtime_error("a profile needs points");
    size_t s0 = 0; while (s0 < n && v[s0].via) s0++; std::rotate(v.begin(), v.begin() + s0, v.end());
    vector<TopoDS_Edge> E; vector<gp_Pnt> in(n), out(n);
    for (size_t i = 0; i < n; i++) { if (v[i].via) continue;
        gp_Pnt c(v[i].x, v[i].y, 0); in[i] = out[i] = c; const P &a = v[(i + n - 1) % n], &b = v[(i + 1) % n];
        if (v[i].r > 0 && !a.via && !b.via) { gp_Vec d1(c, gp_Pnt(a.x, a.y, 0)), d2(c, gp_Pnt(b.x, b.y, 0)); double l1 = d1.Magnitude(), l2 = d2.Magnitude(); d1 /= l1; d2 /= l2; double th = d1.Angle(d2);
            if (th < M_PI - 1e-4) { double t = v[i].r / tan(th / 2); double r = v[i].r; double lim = std::min(l1, l2) * 0.4999; if (t > lim) { t = lim; r = t * tan(th / 2); }
                in[i] = c.Translated(d1 * t); out[i] = c.Translated(d2 * t); gp_Vec bi = d1 + d2; bi.Normalize(); double q = r / sin(th / 2); gp_Pnt m = c.Translated(bi * (q - r)); E.push_back(arc3(in[i], m, out[i])); } }
    }
    for (size_t i = 0; i < n; i++) { if (v[i].via) continue; size_t j = (i + 1) % n; if (v[j].via) { size_t k = (j + 1) % n; E.push_back(arc3(out[i], gp_Pnt(v[j].x, v[j].y, 0), in[k])); } else if (out[i].Distance(in[j]) > 1e-7) E.push_back(BRepBuilderAPI_MakeEdge(out[i], in[j]).Edge()); }
    return wireFrom(E);
}
static TopoDS_Wire circleWire(double x, double y, double r) { return BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(gp_Circ(gp_Ax2(gp_Pnt(x, y, 0), gp_Dir(0, 0, 1)), r)).Edge()).Wire(); }
static TopoDS_Wire slotWire(double x1, double y1, double x2, double y2, double w) {
    gp_Vec d(x2 - x1, y2 - y1, 0); double r = w / 2; if (d.Magnitude() < 1e-9) return circleWire(x1, y1, r); d.Normalize(); gp_Vec n(-d.Y() * r, d.X() * r, 0), e = d * r; gp_Pnt a(x1, y1, 0), b(x2, y2, 0);
    return wireFrom({BRepBuilderAPI_MakeEdge(a.Translated(-n), b.Translated(-n)).Edge(), arc3(b.Translated(-n), b.Translated(e), b.Translated(n)), BRepBuilderAPI_MakeEdge(b.Translated(n), a.Translated(n)).Edge(), arc3(a.Translated(n), a.Translated(-e), a.Translated(-n))});
}
// involute spur gear, full depth: addendum 1 m, dedendum 1.25 m; back: backlash taken off the tooth thickness at the pitch circle
static TopoDS_Wire gearWire(double m, int z, double pa, double shift, double back, double scale = 1, double turn = 0, double ha = 1, double hf = 1.25) {
    double a = pa * M_PI / 180, rp = m * z / 2, rb = rp * cos(a), ra = rp + m * (ha + shift), rf = rp - m * (hf - shift); auto inv = [](double t) { return tan(t) - t; };
    double half = (M_PI / 2 + 2 * shift * tan(a)) / z - back / (2 * rp) + inv(a);                       // half tooth angle on the base circle
    double rs = std::max(rb, rf + 0.02 * m), tip = half - inv(acos(std::min(1.0, rb / ra))); if (tip < 0.05 * m / ra) { throw std::runtime_error("gear teeth come to a point: fewer shift or more teeth"); }
    vector<TopoDS_Edge> E; const int K = 7; double step = 2 * M_PI / z; auto P = [&](double r, double t) { return pol(r * scale, t + turn); };
    auto ang = [&](double r) { return half - inv(acos(std::min(1.0, rb / r))); };
    for (int i = 0; i < z; i++) { double c = i * step; vector<gp_Pnt> L, R; for (int k = 0; k <= K; k++) { double q = double(k) / K, r = rs + (ra - rs) * q * q * 0.35 + (ra - rs) * q * 0.65; double t = ang(r); L.push_back(P(r, c + t)); R.push_back(P(r, c - t)); }
        double t0 = ang(rs); if (rs > rf + 1e-6) E.push_back(BRepBuilderAPI_MakeEdge(P(rf, c - t0), R.front()).Edge()); E.push_back(splineEdge(R, false)); E.push_back(arc3(R.back(), P(ra, c), L.back()));
        std::reverse(L.begin(), L.end()); E.push_back(splineEdge(L, false)); if (rs > rf + 1e-6) E.push_back(BRepBuilderAPI_MakeEdge(L.back(), P(rf, c + t0)).Edge());
        E.push_back(arc3(P(rf, c + t0), P(rf, c + step / 2), P(rf, c + step - t0))); }
    return wireFrom(E);
}
// toothed-belt pulley, pitch p: round grooves; the outside is 0.38 mm (3 mm pitch) inside the pitch line
static double pld(double p) { return 0.127 * p; }
static TopoDS_Wire pulleyWire(double p, int z, double turn) {
    double ro = p * z / (2 * M_PI) - pld(p), g = 0.31 * p, dep = 0.41 * p; vector<TopoDS_Edge> E; double st = 2 * M_PI / z, w = asin(g / ro);
    for (int i = 0; i < z; i++) { double c = i * st + turn; gp_Pnt a = pol(ro, c - w), b = pol(ro, c + w); E.push_back(arc3(a, pol(ro - dep, c), b)); E.push_back(arc3(b, pol(ro, c + st / 2), pol(ro, c + st - w))); }
    return wireFrom(E);
}
// belt around pulleys [[x, y, teeth], ...]
BeltPath::BeltPath(const json& j) {
    p = N(j, "p", 3); for (auto& q : j.at("pul")) c.push_back({num(q.at(0)), num(q.at(1)), num(q.at(2)) * p / (2 * M_PI)});
    size_t n = c.size(); a0.resize(n); a1.resize(n); segL.resize(n); arcL.resize(n);
    for (size_t i = 0; i < n; i++) { auto &A = c[i], &B = c[(i + 1) % n]; double d = hypot(B.x - A.x, B.y - A.y), t = atan2(B.y - A.y, B.x - A.x), k = acos((A.r - B.r) / d); a1[i] = t - k; a0[(i + 1) % n] = t - k; segL[i] = sqrt(d * d - (A.r - B.r) * (A.r - B.r)); }
    for (size_t i = 0; i < n; i++) { while (a1[i] < a0[i] - 1e-9) a1[i] += 2 * M_PI; while (a1[i] - a0[i] > 2 * M_PI) a1[i] -= 2 * M_PI; arcL[i] = (a1[i] - a0[i]) * c[i].r; L += arcL[i] + segL[i]; }
    teeth = (int)std::lround(L / p); pp = L / teeth;                                                    // the tooth pitch closes exactly on the loop
}
gp_Pnt BeltPath::at(double s, double off, double* dir) const {
    s = fmod(fmod(s, L) + L, L);
    for (size_t i = 0; i < c.size(); i++) { if (s <= arcL[i]) { double a = a0[i] + s / c[i].r; if (dir) *dir = a + M_PI / 2; return pol(c[i].r + off, a, c[i].x, c[i].y); } s -= arcL[i];
        if (s <= segL[i]) { gp_Pnt a = pol(c[i].r + off, a1[i], c[i].x, c[i].y); double t = a1[i] + M_PI / 2; if (dir) *dir = t; return gp_Pnt(a.X() + cos(t) * s, a.Y() + sin(t) * s, 0); } s -= segL[i]; }
    if (dir) *dir = a0[0] + M_PI / 2; return pol(c[0].r + off, a0[0], c[0].x, c[0].y);
}
void BeltPath::nearest(double x, double y, double& s, double& off) const {
    double acc = 0, best = 1e300; s = off = 0;
    for (size_t i = 0; i < c.size(); i++) { double a = atan2(y - c[i].y, x - c[i].x); while (a < a0[i]) a += 2 * M_PI; while (a - 2 * M_PI >= a0[i]) a -= 2 * M_PI;
        if (a <= a1[i]) { double o = hypot(x - c[i].x, y - c[i].y) - c[i].r; if (fabs(o) < best) { best = fabs(o); off = o; s = acc + (a - a0[i]) * c[i].r; } } acc += arcL[i];
        double t = a1[i] + M_PI / 2; gp_Pnt q = pol(c[i].r, a1[i], c[i].x, c[i].y); double u = (x - q.X()) * cos(t) + (y - q.Y()) * sin(t), o = (x - q.X()) * cos(a1[i]) + (y - q.Y()) * sin(a1[i]);
        if (u >= 0 && u <= segL[i] && fabs(o) < best) { best = fabs(o); off = o; s = acc + u; } acc += segL[i]; }
}
// cubic surface through every point of a grid: averaged chord parameters, averaged knots, one linear system per direction
static Handle(Geom_BSplineSurface) gridSurface(const json& R) {
    const int nr = (int)R.size(), nc = nr ? (int)R[0].size() : 0; if (nr < 4 || nc < 4) throw std::runtime_error("grid: at least 4 rows of 4 points");
    vector<vector<gp_XYZ>> P(nr, vector<gp_XYZ>(nc)); for (int r = 0; r < nr; r++) { if ((int)R[r].size() != nc) throw std::runtime_error("grid: rows of different length"); for (int c = 0; c < nc; c++) P[r][c] = pnt(R[r][c]).XYZ(); }
    auto params = [](int n, int m, const std::function<gp_XYZ(int, int)>& at) { vector<double> t(n, 0.0); int used = 0; for (int k = 0; k < m; k++) { vector<double> d(n, 0.0); for (int i = 1; i < n; i++) d[i] = d[i - 1] + (at(i, k) - at(i - 1, k)).Modulus(); if (d[n - 1] < 1e-9) continue; used++; for (int i = 0; i < n; i++) t[i] += d[i] / d[n - 1]; } for (auto& x : t) x /= std::max(1, used); t[n - 1] = 1; for (int i = 1; i < n; i++) if (t[i] <= t[i - 1] + 1e-9) throw std::runtime_error("grid: two rows of points coincide"); return t; };
    auto tr = params(nr, nc, [&](int i, int k) { return P[i][k]; }), tc = params(nc, nr, [&](int i, int k) { return P[k][i]; });
    auto knots = [](const vector<double>& t) { int n = (int)t.size(); vector<double> k(n + 4, 0.0); for (int i = 0; i < 4; i++) k[n + i] = 1; for (int j = 1; j <= n - 4; j++) k[j + 3] = (t[j] + t[j + 1] + t[j + 2]) / 3; return k; };
    auto solve = [](const vector<double>& t, const vector<double>& k, vector<vector<gp_XYZ>>& B) {       // B[i][m]: values at t[i] become poles
        int n = (int)t.size(); vector<vector<double>> A(n, vector<double>(n, 0.0)); for (int i = 0; i < n; i++) { int s = 3; while (s < n - 1 && t[i] >= k[s + 1]) s++; double N[4] = {1, 0, 0, 0}, l[4], r[4]; for (int d = 1; d <= 3; d++) { l[d] = t[i] - k[s + 1 - d]; r[d] = k[s + d] - t[i]; double sv = 0; for (int q = 0; q < d; q++) { double w = N[q] / (r[q + 1] + l[d - q]); N[q] = sv + r[q + 1] * w; sv = l[d - q] * w; } N[d] = sv; } for (int q = 0; q < 4; q++) A[i][s - 3 + q] = N[q]; }
        for (int c = 0; c < n; c++) { int p = c; for (int i = c + 1; i < std::min(n, c + 5); i++) if (std::fabs(A[i][c]) > std::fabs(A[p][c])) p = i; std::swap(A[c], A[p]); std::swap(B[c], B[p]); if (std::fabs(A[c][c]) < 1e-14) throw std::runtime_error("grid: no solution"); for (int i = c + 1; i < std::min(n, c + 5); i++) { double f = A[i][c] / A[c][c]; if (f == 0) continue; for (int q = c; q < std::min(n, c + 9); q++) A[i][q] -= f * A[c][q]; for (size_t m = 0; m < B[i].size(); m++) B[i][m] -= B[c][m] * f; } }
        for (int c = n - 1; c >= 0; c--) { for (int q = c + 1; q < std::min(n, c + 9); q++) if (A[c][q] != 0) for (size_t m = 0; m < B[c].size(); m++) B[c][m] -= B[q][m] * A[c][q]; for (auto& v : B[c]) v /= A[c][c]; } };
    auto kr = knots(tr), kc = knots(tc); solve(tr, kr, P); vector<vector<gp_XYZ>> Q(nc, vector<gp_XYZ>(nr)); for (int r = 0; r < nr; r++) for (int c = 0; c < nc; c++) Q[c][r] = P[r][c]; solve(tc, kc, Q);
    TColgp_Array2OfPnt poles(1, nr, 1, nc); for (int r = 0; r < nr; r++) for (int c = 0; c < nc; c++) poles.SetValue(r + 1, c + 1, gp_Pnt(Q[c][r]));
    auto pack = [](const vector<double>& k, int n) { TColStd_Array1OfReal u(1, n - 2); TColStd_Array1OfInteger m(1, n - 2); m.Init(1); m(1) = m(n - 2) = 4; for (int i = 0; i < n - 2; i++) u(i + 1) = k[i + 3]; return std::make_pair(u, m); };
    auto a = pack(kr, nr), b = pack(kc, nc); return new Geom_BSplineSurface(poles, a.first, b.first, a.second, b.second, 3, 3);
}
static TopoDS_Shape beltShape(const json& j) {
    BeltPath B(j); double p = B.p, h = N(j, "h", 5), back = N(j, "back", 0.32 * p), u = pld(p), L = B.L, pp = B.pp; int nt = B.teeth; auto &c = B.c; auto &a0 = B.a0, &a1 = B.a1; size_t n = c.size(); auto at = [&](double s, double off) { return B.at(s, off); };
    vector<TopoDS_Edge> O, I; for (size_t i = 0; i < n; i++) { size_t k = (i + 1) % n; double r = c[i].r + back - u; O.push_back(arc3(pol(r, a0[i], c[i].x, c[i].y), pol(r, (a0[i] + a1[i]) / 2, c[i].x, c[i].y), pol(r, a1[i], c[i].x, c[i].y)));
        O.push_back(BRepBuilderAPI_MakeEdge(pol(r, a1[i], c[i].x, c[i].y), pol(c[k].r + back - u, a0[k], c[k].x, c[k].y)).Edge()); }
    double g = 0.27 * p, ph = N(j, "phase", 0);
    for (int i = 0; i < nt; i++) { double s = i * pp + ph; gp_Pnt a = at(s - g, -u), m = at(s, -u - 0.37 * p), b = at(s + g, -u), e = at(s + pp - g, -u), q = at(s + pp / 2, -u); I.push_back(arc3(a, m, b)); I.push_back(q.Distance(gp_Pnt((b.X() + e.X()) / 2, (b.Y() + e.Y()) / 2, 0)) > 1e-5 ? arc3(b, q, e) : BRepBuilderAPI_MakeEdge(b, e).Edge()); }
    BRepBuilderAPI_MakeFace f(gp_Pln(), wireFrom(O)), g2(gp_Pln(), wireFrom(I)); 
    return boolMany(BRepPrimAPI_MakePrism(f.Face(), gp_Vec(0, 0, h)).Shape(), {moved(BRepPrimAPI_MakePrism(g2.Face(), gp_Vec(0, 0, h + 2)).Shape(), [] { gp_Trsf t; t.SetTranslation(gp_Vec(0, 0, -1)); return t; }())}, 1);
}
static TopoDS_Wire profileWire(const json& j) {
    if (j.contains("pts")) return polyWire(j["pts"]);
    if (j.contains("spline")) { vector<gp_Pnt> P; for (auto& q : j["spline"]) P.push_back(gp_Pnt(num(q.at(0)), num(q.at(1)), 0)); return BRepBuilderAPI_MakeWire(splineEdge(P, true)).Wire(); }
    if (j.contains("slot")) { auto s = j["slot"]; return slotWire(num(s.at(0)), num(s.at(1)), num(s.at(2)), num(s.at(3)), num(s.at(4))); }
    if (j.contains("rect")) { auto s = j["rect"]; double w = num(s.at(0)) / 2, d = num(s.at(1)) / 2, r = s.size() > 2 ? num(s.at(2)) : 0; return polyWire(json::array({{-w, -d, r}, {w, -d, r}, {w, d, r}, {-w, d, r}})); }
    if (j.contains("ell")) { auto s = j["ell"]; double a = num(s.at(0)) / 2, b = num(s.at(1)) / 2; bool sw = b > a; gp_Elips e(gp_Ax2(gp_Pnt(), gp_Dir(0, 0, 1), sw ? gp_Dir(0, 1, 0) : gp_Dir(1, 0, 0)), std::max(a, b), std::min(a, b)); return BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(e).Edge()).Wire(); }
    if (j.contains("d")) return circleWire(0, 0, N(j, "d", 10) / 2);
    throw std::runtime_error("profile: pts, spline, slot, rect, ell or d");
}
static TopoDS_Face faceOf(const TopoDS_Wire& w) { BRepBuilderAPI_MakeFace f(gp_Pln(), w, true); if (!f.IsDone()) throw std::runtime_error("profile gives no face"); return f.Face(); }
static TopoDS_Shape prism(const TopoDS_Wire& w, double h) { TopoDS_Face f = faceOf(w); BRepAdaptor_Surface s(f); return BRepPrimAPI_MakePrism(f, gp_Vec(0, 0, h)).Shape(); }

static TopoDS_Wire pathWire(const json& j) {
    vector<gp_Pnt> P; for (auto& q : j.at("pts")) P.push_back(pnt(q));
    if (jget(j, "spline", false)) return BRepBuilderAPI_MakeWire(splineEdge(P, false)).Wire();
    double R = N(j, "bend", 0); vector<TopoDS_Edge> E; gp_Pnt cur = P[0];
    for (size_t i = 1; i + 1 < P.size(); i++) { gp_Vec d1(P[i - 1], P[i]), d2(P[i], P[i + 1]); double l1 = d1.Magnitude(), l2 = d2.Magnitude(); d1 /= l1; d2 /= l2; double th = d1.Angle(d2);
        if (R <= 0 || th < 1e-4) { E.push_back(BRepBuilderAPI_MakeEdge(cur, P[i]).Edge()); cur = P[i]; continue; }
        double t = std::min({R * tan(th / 2), l1 * 0.499, l2 * 0.499}); gp_Pnt a = P[i].Translated(-d1 * t), b = P[i].Translated(d2 * t); if (cur.Distance(a) > 1e-6) E.push_back(BRepBuilderAPI_MakeEdge(cur, a).Edge());
        GC_MakeArcOfCircle arc(a, d1, b); E.push_back(BRepBuilderAPI_MakeEdge(arc.Value()).Edge()); cur = b; }
    if (cur.Distance(P.back()) > 1e-6) E.push_back(BRepBuilderAPI_MakeEdge(cur, P.back()).Edge());
    return wireFrom(E);
}
static double meshVol(const TopoDS_Shape& s);
// gear with a radius on the edges of its teeth: one tooth is rounded and repeated around a rounded disc. On the finished gear the search for some hundred radii takes too long
static TopoDS_Shape gearSoft(double m, int z, double pa, double shift, double back, double turn, double ha, double hf, double h, double r, double sc, int part) {
    double a = pa * M_PI / 180, rp = m * z / 2, rb = rp * cos(a), ra = rp + m * (ha + shift), rf = rp - m * (hf - shift), ri = std::max(0.3 * rf, rf - 0.8 * m); auto inv = [](double t) { return tan(t) - t; };
    double half = (M_PI / 2 + 2 * shift * tan(a)) / z - back / (2 * rp) + inv(a), rs = std::max(rb, rf + 0.02 * m); const int K = 7; auto ang = [&](double q) { return half - inv(acos(std::min(1.0, rb / q))); };
    auto wire = [&](double c) { auto P = [&](double q, double t) { return pol(q * c, turn + t); }; vector<gp_Pnt> L, R; for (int k = 0; k <= K; k++) { double q = double(k) / K, x = rs + (ra - rs) * q * q * 0.35 + (ra - rs) * q * 0.65, t = ang(x); L.push_back(P(x, t)); R.push_back(P(x, -t)); }
        double t0 = ang(rs); gp_Pnt i0 = P(ri, -t0), i1 = P(ri, t0), l0 = L.front(); vector<TopoDS_Edge> E; E.push_back(BRepBuilderAPI_MakeEdge(i0, R.front()).Edge()); E.push_back(splineEdge(R, false)); E.push_back(arc3(R.back(), P(ra, 0), L.back()));
        std::reverse(L.begin(), L.end()); E.push_back(splineEdge(L, false)); E.push_back(BRepBuilderAPI_MakeEdge(l0, i1).Edge()); E.push_back(BRepBuilderAPI_MakeEdge(i1, i0).Edge()); return wireFrom(E); };
    TopoDS_Shape tooth, disc;
    if (sc == 1) { tooth = prism(wire(1), h); disc = BRepPrimAPI_MakeCylinder(rf, h).Shape(); }
    else { gp_Trsf t; t.SetTranslation(gp_Vec(0, 0, h)); BRepOffsetAPI_ThruSections ts(true, true); ts.CheckCompatibility(false); ts.AddWire(wire(1)); ts.AddWire(TopoDS::Wire(moved(wire(sc), t))); ts.Build(); if (!ts.IsDone()) throw std::runtime_error("tooth loft"); tooth = ts.Shape(); disc = BRepPrimAPI_MakeCone(rf, rf * sc, h).Shape(); }
    TopTools_IndexedMapOfShape M; TopExp::MapShapes(tooth, TopAbs_EDGE, M); BRepFilletAPI_MakeFillet fi(tooth); auto unit = [&](const gp_Pnt& p) { return hypot(p.X(), p.Y()) / (1 + (sc - 1) * p.Z() / h); };          // radius as on the lower end
    for (int i = 1; i <= M.Extent(); i++) { BRepAdaptor_Curve c(TopoDS::Edge(M(i))); gp_Pnt p = c.Value(c.FirstParameter()), q = c.Value(c.LastParameter()); double d0 = unit(p), d1 = unit(q); bool along = fabs(p.Z() - q.Z()) > h / 2;
        if (part == 1 && !along) continue; if (part == 2 && !along && p.Z() > h / 2) continue; if (along ? d0 > ra - 1e-3 : !(d0 < ri + 1e-3 && d1 < ri + 1e-3)) fi.Add(r, TopoDS::Edge(M(i))); }
    fi.Build(); if (!fi.IsDone()) throw std::runtime_error("tooth edges"); tooth = fi.Shape();
    BRepFilletAPI_MakeFillet fd(disc); TopTools_IndexedMapOfShape D; TopExp::MapShapes(disc, TopAbs_EDGE, D); for (int i = 1; i <= D.Extent(); i++) if (!BRep_Tool::Degenerated(TopoDS::Edge(D(i))) && BRepAdaptor_Curve(TopoDS::Edge(D(i))).GetType() == GeomAbs_Circle) fd.Add(r, TopoDS::Edge(D(i)));
    fd.Build(); if (!fd.IsDone()) throw std::runtime_error("disc edges");
    vector<TopoDS_Shape> T; for (int i = 0; i < z; i++) { gp_Trsf t; t.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), i * 2 * M_PI / z); T.push_back(i ? moved(tooth, t) : tooth); }
    TopoDS_Shape b = boolMany(fd.Shape(), T, 0), u = unify(b); if (BRepCheck_Analyzer(u).IsValid()) return u;
    bool vt = BRepCheck_Analyzer(tooth).IsValid(), vb = BRepCheck_Analyzer(b).IsValid(); Log::info("gear: tooth %s, union %s", vt ? "sound" : "not sound", vb ? "sound" : "not sound"); if (vb) return b;
    Handle(ShapeFix_Shape) fx = new ShapeFix_Shape(b); fx->Perform(); return fx->Shape();
}
static TopoDS_Shape sweepRound(const TopoDS_Wire& path, const vector<std::pair<gp_Pnt, gp_Vec>>& at, double r) {
    BRepOffsetAPI_MakePipeShell ps(path); ps.SetMode(Standard_True); ps.Add(BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(gp_Circ(gp_Ax2(at[0].first, gp_Dir(at[0].second)), r)).Edge()).Wire());
    ps.Build(); if (!ps.IsDone()) throw std::runtime_error("sweep failed"); ps.MakeSolid(); return ps.Shape();
}
static std::pair<gp_Pnt, gp_Vec> startOf(const TopoDS_Wire& w) {
    TopoDS_Vertex a, b; TopExp::Vertices(w, a, b); gp_Pnt s = BRep_Tool::Pnt(a); gp_Pnt p; gp_Vec t;
    for (TopExp_Explorer ex(w, TopAbs_EDGE); ex.More(); ex.Next()) { BRepAdaptor_Curve c(TopoDS::Edge(ex.Current())); c.D1(c.FirstParameter(), p, t); if (p.Distance(s) < 1e-6) return {p, t}; c.D1(c.LastParameter(), p, t); if (p.Distance(s) < 1e-6) { t.Reverse(); return {p, t}; } }
    throw std::runtime_error("path has no start");
}

// ---------------------------------------------------------------- primitives (local frame)
static TopoDS_Shape prim(const ModelState& st, const json& j) {
    string k = j.at("k"); bool mid = jget(j, "c", false); double h = N(j, "h", 0); TopoDS_Shape s;
    auto up = [&](TopoDS_Shape q, double z) { if (std::fabs(z) < 1e-12) return q; gp_Trsf t; t.SetTranslation(gp_Vec(0, 0, z)); return moved(q, t); };
    if (k == "box") { auto z = j.at("s"); double w = num(z.at(0)), d = num(z.at(1)); h = num(z.at(2)); double r = N(j, "r", 0);
        s = r > 0 ? prism(profileWire({{"rect", {w, d, r}}}), h) : BRepPrimAPI_MakeBox(gp_Pnt(-w / 2, -d / 2, std::min(0.0, h)), w, d, std::fabs(h)).Shape(); }
    else if (k == "cyl") { double d = N(j, "d", 10), d2 = N(j, "d2", d); gp_Ax2 ax(gp_Pnt(), gp_Dir(0, 0, h < 0 ? -1 : 1)); s = std::fabs(d - d2) < 1e-9 ? BRepPrimAPI_MakeCylinder(ax, d / 2, std::fabs(h)).Shape() : BRepPrimAPI_MakeCone(ax, d / 2, d2 / 2, std::fabs(h)).Shape();
        if (j.contains("di")) s = boolMany(s, {BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, h < 0 ? 1 : -1), ax.Direction()), N(j, "di", 1) / 2, std::fabs(h) + 2).Shape()}, 1); }
    else if (k == "sph") { s = BRepPrimAPI_MakeSphere(N(j, "d", 10) / 2).Shape(); mid = false; }
    else if (k == "tor") { s = BRepPrimAPI_MakeTorus(N(j, "D", 20) / 2, N(j, "d", 2) / 2).Shape(); mid = false; }
    else if (k == "ext") { s = prism(profileWire(j), h); vector<TopoDS_Shape> cut; if (j.contains("holes")) for (auto& q : j["holes"]) cut.push_back(up(prism(q.is_object() ? profileWire(q) : circleWire(num(q.at(0)), num(q.at(1)), num(q.at(2)) / 2), h + (h < 0 ? -2 : 2)), h < 0 ? 1 : -1)); if (!cut.empty()) s = boolMany(s, cut, 1); }
    else if (k == "rev") { TopoDS_Wire w = profileWire(j); gp_Trsf t; t.SetTransformation(gp_Ax3(gp_Pnt(), gp_Dir(0, -1, 0), gp_Dir(1, 0, 0)), gp_Ax3()); double a = fval(j, "ang", 360, ExprKind::Angle);   // profile x = radius, y = height
        TopoDS_Shape f = moved(faceOf(w), t); BRepPrimAPI_MakeRevol rv(f, gp_Ax1(gp_Pnt(), gp_Dir(0, 0, 1)), a >= 360 ? 2 * M_PI : a * M_PI / 180, true); rv.Build(); if (!rv.IsDone()) throw std::runtime_error("revolve failed"); s = rv.Shape(); mid = false; }
    else if (k == "hex") { double r = N(j, "af", 5.5) / sqrt(3.0); json p = json::array(); int n = jget(j, "n", 6); if (n != 6) r = N(j, "af", 5.5) / 2 / cos(M_PI / n); for (int i = 0; i < n; i++) p.push_back({r * cos(2 * M_PI * i / n), r * sin(2 * M_PI * i / n), N(j, "r", 0)}); s = prism(polyWire(p), h); }
    else if (k == "gear") { double m = N(j, "m", 1), sc = N(j, "scale2", 1); int z = j.at("z"); double hx = fval(j, "helix", 0, ExprKind::Angle), sh = N(j, "shift", 0), bk = N(j, "back", 0), pa = fval(j, "pa", 20, ExprKind::Angle), tr = fval(j, "turn", 0, ExprKind::Angle) * M_PI / 180; double ha = jget(j, "ha", 1.0), hf = jget(j, "hf", 1.25); TopoDS_Wire w = gearWire(m, z, pa, sh, bk, 1, tr, ha, hf);
        if (sc == 1 && hx == 0) s = prism(w, h);
        else { double tw = tan(hx * M_PI / 180) * h / (m * z / 2); gp_Trsf t; t.SetTranslation(gp_Vec(0, 0, h)); BRepOffsetAPI_ThruSections ts(true, true); ts.CheckCompatibility(false); ts.AddWire(w); ts.AddWire(TopoDS::Wire(moved(gearWire(m, z, pa, sh, bk, sc, tr + tw, ha, hf), t))); ts.Build(); if (!ts.IsDone()) throw std::runtime_error("gear loft failed"); s = ts.Shape(); }
        double er = N(j, "edge", 0); if (er > 0 && hx == 0) for (int part : {0, 2, 1}) { double e = er; if (part && sc == 1) break; try { TopoDS_Shape q = gearSoft(m, z, pa, sh, bk, tr, ha, hf, h, e, sc, part); double v0 = meshVol(s), v1 = meshVol(q); if (BRepCheck_Analyzer(q).IsValid() && v1 < v0 * 1.003 && v1 > v0 * 0.92) { s = q; if (part) Log::info("gear: %s rounded", part == 2 ? "tips and large end" : "tips"); break; } Log::warn("gear: rounding %d refused, volume %.2f of %.2f", part, v1, v0); }
            catch (const Standard_Failure& e) { Log::warn("gear: teeth stay sharp: %s", e.GetMessageString()); } catch (const std::exception& e) { Log::warn("gear: teeth stay sharp: %s", e.what()); } } }
    else if (k == "pulley") s = prism(pulleyWire(N(j, "p", 3), j.at("z"), fval(j, "turn", 0, ExprKind::Angle) * M_PI / 180), h);
    else if (k == "belt") s = beltShape(j);
    else if (k == "pipe") { TopoDS_Wire w = pathWire(j); auto a = startOf(w); double r = N(j, "d", 3) / 2; s = sweepRound(w, {a}, r); if (j.contains("di")) s = boolMany(s, {sweepRound(w, {a}, N(j, "di", 1) / 2)}, 1); mid = false; }
    else if (k == "coil") { double R = N(j, "D", 8) / 2, d = N(j, "d", 1), H = N(j, "h", 20); double n = N(j, "n", 6), dead = N(j, "dead", 1); mid = false;       // closed ends: dead coils lie d apart
        double tot = n + 2 * dead; double free = H - d - 2 * dead * d, pitch = free / n; auto z = [&](double t) { return d / 2 + (t < dead ? t * d : t < dead + n ? dead * d + (t - dead) * pitch : dead * d + free + (t - dead - n) * d); };
        for (double split : {2.0, 1.0, 3.0, 1.5, 0.0}) for (int per : {12, 14, 11, 16, 10, 18}) { if (!s.IsNull()) break; vector<gp_Pnt> P; int K = (int)std::ceil(tot * per);                    // some point counts defeat the sweep: try the next
            for (int i = 0; i <= K; i++) { double t = tot * i / K; double zz = 0; for (int q = -4; q <= 4; q++) zz += z(std::clamp(t + q * 0.05, 0.0, tot)) / 9; P.push_back(gp_Pnt(R * cos(2 * M_PI * t), R * sin(2 * M_PI * t), zz)); }
            try { TopoDS_Edge one = splineEdge(P, false); TopoDS_Wire w; { double u0, u1; Handle(Geom_Curve) cv = BRep_Tool::Curve(one, u0, u1); BRepBuilderAPI_MakeWire mw; int parts = split > 0 ? std::max(1, (int)std::ceil(tot * split)) : 1;   // one face per half turn: a single face over all coils takes 12 s to mesh
                for (int q = 0; q < parts; q++) mw.Add(BRepBuilderAPI_MakeEdge(cv, u0 + (u1 - u0) * q / parts, u0 + (u1 - u0) * (q + 1) / parts).Edge()); w = mw.Wire(); }
                BRepOffsetAPI_MakePipeShell ps(w); ps.SetMode(gp_Dir(0, 0, 1)); auto a = startOf(w); ps.Add(BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(gp_Circ(gp_Ax2(a.first, gp_Dir(a.second)), d / 2)).Edge()).Wire()); ps.Build(); if (!ps.IsDone()) continue; ps.MakeSolid(); if (split > 0 && !BRepCheck_Analyzer(ps.Shape()).IsValid()) continue; s = ps.Shape(); break; } catch (Standard_Failure&) {} }
        if (s.IsNull()) throw std::runtime_error("coil failed"); }
    else if (k == "loft") { BRepOffsetAPI_ThruSections ts(true, jget(j, "ruled", false)); ts.CheckCompatibility(jget(j, "fit", true)); for (auto& q : j.at("sec")) ts.AddWire(TopoDS::Wire(moved(profileWire(q), partPlace(q)))); ts.Build(); if (!ts.IsDone()) throw std::runtime_error("loft failed"); s = ts.Shape(); mid = false; }
    else if (k == "grid") {                                              // one smooth surface through rows of points; down: thick block below it, else closed by flat ends (first and last row, and the two lines of end points)
        Handle(Geom_BSplineSurface) S = gridSurface(j.at("pts")); TopoDS_Face F = BRepBuilderAPI_MakeFace(S, 1e-6).Face();
        if (j.contains("down")) s = BRepPrimAPI_MakePrism(F, gp_Vec(0, 0, -N(j, "down", 10))).Shape();
        else { double u0, u1, v0, v1; S->Bounds(u0, u1, v0, v1); auto ed = [](const Handle(Geom_Curve)& c) { return BRepBuilderAPI_MakeEdge(c).Edge(); }; auto ln = [](const gp_Pnt& a, const gp_Pnt& b) { return BRepBuilderAPI_MakeEdge(a, b).Edge(); }; gp_Pnt a = S->Value(u0, v0), b = S->Value(u0, v1), c = S->Value(u1, v0), d = S->Value(u1, v1);
            auto cap = [&](vector<TopoDS_Edge> E) { TopTools_ListOfShape l; for (auto& e : E) l.Append(e); BRepBuilderAPI_MakeWire w; w.Add(l); BRepBuilderAPI_FindPlane fp(w.Wire(), 0.2); if (!fp.Found()) throw std::runtime_error("the ends of the grid must be flat"); BRepBuilderAPI_MakeFace f(fp.Plane(), w.Wire(), true); TopoDS_Face r = f.Face(); ShapeFix_Face x(r); x.Perform(); return x.Face(); };
            BRepBuilderAPI_Sewing sw(0.05); sw.Add(F); sw.Add(cap({ed(S->UIso(u0)), ln(a, b)})); sw.Add(cap({ed(S->UIso(u1)), ln(c, d)})); sw.Add(cap({ed(S->VIso(v0)), ed(S->VIso(v1)), ln(a, b), ln(c, d)})); sw.Perform(); TopoDS_Shape q = sw.SewedShape(); TopExp_Explorer ex(q, TopAbs_SHELL); if (!ex.More()) throw std::runtime_error("the grid does not close");
            TopoDS_Solid so = BRepBuilderAPI_MakeSolid(TopoDS::Shell(ex.Current())).Solid(); BRepLib::OrientClosedSolid(so); s = so; }
        mid = false; }
    else if (k == "nurbs") {                                             // a closed tube shaped surface from control points: rows along the body, every row starts and ends at the same point (seam). First / last row may be one point (closed tip), else a flat end
        const json& R = j.at("cv"); const int nu = (int)R.size(), nv = (int)R.at(0).size(), du = std::min(nu - 1, (int)N(j, "du", 3)), dv = std::min(nv - 1, (int)N(j, "dv", 3));
        TColgp_Array2OfPnt P(1, nu, 1, nv); for (int i = 0; i < nu; i++) { if ((int)R[i].size() != nv) throw std::runtime_error("nurbs: every row needs the same number of points"); for (int q = 0; q < nv; q++) P(i + 1, q + 1) = pnt(R[i][q]); }
        auto knots = [&](const char* key, int n, int d, Handle(TColStd_HArray1OfReal)& K, Handle(TColStd_HArray1OfInteger)& M) { vector<double> v; if (j.contains(key)) for (auto& q : j[key]) v.push_back(num(q)); else for (int i = 0; i <= n - d; i++) v.push_back((double)i / (n - d));
            if ((int)v.size() != n - d + 1) throw std::runtime_error("nurbs: wrong number of knots"); K = new TColStd_HArray1OfReal(1, (int)v.size()); M = new TColStd_HArray1OfInteger(1, (int)v.size()); for (int i = 1; i <= (int)v.size(); i++) { K->SetValue(i, v[i - 1]); M->SetValue(i, i == 1 || i == (int)v.size() ? d + 1 : 1); } };
        Handle(TColStd_HArray1OfReal) KU, KV; Handle(TColStd_HArray1OfInteger) MU, MV; knots("ku", nu, du, KU, MU); knots("kv", nv, dv, KV, MV);
        Handle(Geom_BSplineSurface) S = new Geom_BSplineSurface(P, KU->Array1(), KV->Array1(), MU->Array1(), MV->Array1(), du, dv); double u0, u1, v0, v1; S->Bounds(u0, u1, v0, v1);
        BRepBuilderAPI_Sewing sw(0.01); sw.Add(BRepBuilderAPI_MakeFace(S, 1e-6).Face());
        for (int e = 0; e < 2; e++) { bool tip = true; for (int q = 2; q <= nv; q++) if (P(e ? nu : 1, q).Distance(P(e ? nu : 1, 1)) > 1e-6) tip = false; if (tip) continue;
            BRepBuilderAPI_MakeWire w(BRepBuilderAPI_MakeEdge(S->UIso(e ? u1 : u0)).Edge()); BRepBuilderAPI_MakeFace f(w.Wire(), true); if (!f.IsDone()) throw std::runtime_error("nurbs: the first and last row must be flat"); sw.Add(f.Face()); }
        sw.Perform(); TopExp_Explorer ex(sw.SewedShape(), TopAbs_SHELL); if (!ex.More()) throw std::runtime_error("nurbs: the surface does not close"); TopoDS_Shell sh = TopoDS::Shell(ex.Current()); TopoDS_Solid so = BRepBuilderAPI_MakeSolid(sh).Solid();
        // the outside is found by the sign of the volume. OrientClosedSolid sends a line through the surface, that failed on a side pod with a steep lip: the hollow then counted as material
        { GProp_GProps g; BRepGProp::VolumeProperties(so, g); if (g.Mass() < 0) { sh = TopoDS::Shell(sh.Reversed()); so = BRepBuilderAPI_MakeSolid(sh).Solid(); } } s = so; mid = false;
        // inner: a second closed surface completely inside the first one becomes a hollow space. Nothing is intersected, so a thin skin with a constant wall takes no time
        if (j.contains("inner")) { json q = j["inner"]; q["k"] = "nurbs"; TopoDS_Shape in = prim(st, q); TopExp_Explorer e1(so, TopAbs_SHELL), e2(in, TopAbs_SHELL); BRep_Builder bb; TopoDS_Solid h; bb.MakeSolid(h); bb.Add(h, e1.Current()); bb.Add(h, e2.Current().Reversed()); s = h; } }
    else if (k == "ref") { string nm = j.at("body"); const Body* b = st.named(nm); if (!b || b->shape.IsNull()) throw std::runtime_error("no body named " + nm); s = b->shape; mid = false; }
    else if (k == "group") { s = partShape(st, j.at("ops")); mid = false; }
    else throw std::runtime_error("unknown kind '" + k + "'");
    if (mid) s = up(s, -h / 2);
    return s;
}

// ---------------------------------------------------------------- edge selection
static double edgeAngle(const TopoDS_Edge& e, const TopoDS_Face& a, const TopoDS_Face& b, double t);
static bool innerCorner(const TopoDS_Edge& e, const TopoDS_Face& a, const TopoDS_Face& b);
static vector<TopoDS_Edge> pickEdges(const TopoDS_Shape& s, const json& j) {
    TopTools_IndexedMapOfShape M; TopExp::MapShapes(s, TopAbs_EDGE, M); TopTools_IndexedDataMapOfShapeListOfShape F; TopExp::MapShapesAndAncestors(s, TopAbs_EDGE, TopAbs_FACE, F);
    vector<TopoDS_Edge> out; const json sel = j.value("sel", json("all")); double tol = N(j, "tol", 0.05);
    if (sel.is_object() && sel.contains("near")) { for (auto& q : sel["near"]) { TopoDS_Vertex v = BRepBuilderAPI_MakeVertex(pnt(q)); double bd = 1e300; int bi = 0; for (int i = 1; i <= M.Extent(); i++) { if (BRep_Tool::Degenerated(TopoDS::Edge(M(i)))) continue; BRepExtrema_DistShapeShape d(v, M(i)); if (d.IsDone() && d.Value() < bd) { bd = d.Value(); bi = i; } } if (!bi || bd > std::max(tol, 1.0)) throw std::runtime_error(strf("no edge near a chosen point (%.2f mm away)", bd)); out.push_back(TopoDS::Edge(M(bi))); }
        vector<TopoDS_Edge> u; for (auto& e : out) { bool has = false; for (auto& x : u) has |= x.IsSame(e); if (!has) u.push_back(e); } return u; }
    for (int i = 1; i <= M.Extent(); i++) { TopoDS_Edge e = TopoDS::Edge(M(i)); if (BRep_Tool::Degenerated(e)) continue; if (F.Contains(e)) { auto& l = F.FindFromKey(e); if (l.Extent() < 2 || l.First().IsSame(l.Last())) continue; }   // seams stay
        BRepAdaptor_Curve c(e); gp_Pnt a = c.Value(c.FirstParameter()), b = c.Value(c.LastParameter()), m = c.Value((c.FirstParameter() + c.LastParameter()) / 2); bool ok = true;
        if (sel.is_object()) {
            if (sel.contains("dir")) { gp_Dir d = dirOf(sel["dir"]); ok &= c.GetType() == GeomAbs_Line && a.Distance(b) > 1e-6 && gp_Dir(gp_Vec(a, b)).IsParallel(d, 1e-3); }
            const char* nm[3] = {"x", "y", "z"}; for (int q = 0; q < 3; q++) if (sel.contains(nm[q])) { double lo, hi; if (sel[nm[q]].is_array()) { lo = num(sel[nm[q]][0]); hi = num(sel[nm[q]][1]); } else lo = hi = num(sel[nm[q]]); for (auto& p : {a, b, m}) { double v = q == 0 ? p.X() : q == 1 ? p.Y() : p.Z(); ok &= v >= lo - tol && v <= hi + tol; } }
            if (sel.contains("circ")) { ok &= c.GetType() == GeomAbs_Circle; if (ok && !sel["circ"].is_boolean()) { bool one = false; json l = sel["circ"].is_array() ? sel["circ"] : json::array({sel["circ"]}); for (auto& d : l) one |= std::fabs(2 * c.Circle().Radius() - num(d)) < 0.02; ok &= one; } }
            // corner: "inner" (material turns inwards, as a milling cutter leaves it) or "outer"; only where the faces meet at an angle, tangent joins stay
            if (ok && (sel.contains("corner") || sel.contains("ang"))) { auto& l = F.FindFromKey(e); if (l.Extent() != 2) continue; TopoDS_Face fa = TopoDS::Face(l.First()), fb = TopoDS::Face(l.Last()); double lo = 12, hi = 168; if (sel.contains("ang")) { lo = num(sel["ang"].at(0)); hi = num(sel["ang"].at(1)); }
                for (double t : {.5, .06, .94}) { double w = edgeAngle(e, fa, fb, t); ok &= w >= lo && w <= hi; } if (ok && sel.contains("corner")) ok = innerCorner(e, fa, fb) == (sel["corner"] == "inner"); }
            if (ok && sel.contains("len")) ok = GCPnts_AbscissaPoint::Length(c, 1e-3) >= num(sel["len"]);
        }
        if (ok) out.push_back(e); }
    return out;
}

// ---------------------------------------------------------------- soft edges
// Every edge where two faces meet at about a right angle gets a small radius. Edges that cannot take it are found by halving the list and are left sharp.
static double edgeAngle(const TopoDS_Edge& e, const TopoDS_Face& a, const TopoDS_Face& b, double t) {
    gp_Vec n[2]; int i = 0;
    for (auto* f : {&a, &b}) { double u0, u1; Handle(Geom2d_Curve) c = BRep_Tool::CurveOnSurface(e, *f, u0, u1); if (c.IsNull()) return -1; gp_Pnt2d q = c->Value(u0 + (u1 - u0) * t); BRepAdaptor_Surface S(*f); BRepLProp_SLProps P(S, q.X(), q.Y(), 1, 1e-7); if (!P.IsNormalDefined()) return -1; n[i] = P.Normal(); if (f->Orientation() == TopAbs_REVERSED) n[i].Reverse(); i++; }
    return n[0].Angle(n[1]) * 180 / M_PI;
}
// does the material turn inwards here (an inner corner)?
static bool innerCorner(const TopoDS_Edge& e, const TopoDS_Face& a, const TopoDS_Face& b) {
    gp_Vec n[2]; int i = 0; for (auto* f : {&a, &b}) { double u0, u1; Handle(Geom2d_Curve) c = BRep_Tool::CurveOnSurface(e, *f, u0, u1); if (c.IsNull()) return false; gp_Pnt2d q = c->Value((u0 + u1) / 2); BRepLProp_SLProps P(BRepAdaptor_Surface(*f), q.X(), q.Y(), 1, 1e-7); if (!P.IsNormalDefined()) return false; n[i] = P.Normal(); if (f->Orientation() == TopAbs_REVERSED) n[i].Reverse(); i++; }
    TopAbs_Orientation o = TopAbs_FORWARD; for (TopExp_Explorer x(a, TopAbs_EDGE); x.More(); x.Next()) if (x.Current().IsSame(e)) { o = x.Current().Orientation(); break; }
    BRepAdaptor_Curve c(e); gp_Pnt p; gp_Vec t; c.D1((c.FirstParameter() + c.LastParameter()) / 2, p, t); if (o == TopAbs_REVERSED) t.Reverse(); return n[0].Crossed(t).Dot(n[1]) > 0;
}
static bool heavyFace(const TopoDS_Face& f) { BRepAdaptor_Surface a(f, false); return a.GetType() == GeomAbs_BSplineSurface && a.NbUPoles() * a.NbVPoles() > 2500; }
static double volOf(const TopoDS_Shape& s) { GProp_GProps g; BRepGProp::VolumeProperties(s, g, 1e-5); return g.Mass(); }      // with a limit for the error: without it a curved profile is wrong by 15 percent
// The integrals of the kernel are far off on a profile that is one closed curve (a wing: 14000 or 35000 instead of 9000 mm3). The mesh is always right.
static double meshVol(const TopoDS_Shape& s) {
    TopoDS_Shape c = BRepBuilderAPI_Copy(s, true, false).Shape(); BRepMesh_IncrementalMesh(c, .05, false, .35); double v = 0;
    for (TopExp_Explorer x(c, TopAbs_FACE); x.More(); x.Next()) { TopLoc_Location L; auto t = BRep_Tool::Triangulation(TopoDS::Face(x.Current()), L); if (t.IsNull()) return -1; double sg = x.Current().Orientation() == TopAbs_REVERSED ? -1 : 1;
        for (int i = 1; i <= t->NbTriangles(); i++) { int a, b, d; t->Triangle(i).Get(a, b, d); gp_Trsf T = L.Transformation(); gp_XYZ A = t->Node(a).Transformed(T).XYZ(), B = t->Node(b).Transformed(T).XYZ(), C = t->Node(d).Transformed(T).XYZ(); v += sg * A.Dot(B.Crossed(C)) / 6; } }
    return v;
}
static TopoDS_Shape softEdges(const TopoDS_Shape& s, double r, double lo, double hi, double limit, int mode, int& done, int& left, const json& cfg = json::object()) {      // mode 0: straight inner corners stay, 1: every edge, 2: inner corners only, 3: outer corners only
    TopTools_IndexedDataMapOfShapeListOfShape F; TopExp::MapShapesAndAncestors(s, TopAbs_EDGE, TopAbs_FACE, F); vector<std::pair<TopoDS_Edge, double>> E; vector<TopoDS_Edge> slow; done = left = 0;
    for (int i = 1; i <= F.Extent(); i++) {
        TopoDS_Edge e = TopoDS::Edge(F.FindKey(i)); auto& l = F(i); if (l.Extent() != 2 || l.First().IsSame(l.Last()) || BRep_Tool::Degenerated(e)) continue;
        try { BRepAdaptor_Curve c(e); double len = GCPnts_AbscissaPoint::Length(c, 1e-3); if (len < (mode > 1 ? 1.2 : 2.5) * r) continue; TopoDS_Face a = TopoDS::Face(l.First()), b = TopoDS::Face(l.Last()); bool ok = true; for (double t : {.5, .1, .9}) { double w = edgeAngle(e, a, b, t); ok &= w >= lo && w <= hi; } if (ok && !mode && c.GetType() == GeomAbs_Line && innerCorner(e, a, b)) ok = false; if (ok && mode > 1) ok = innerCorner(e, a, b) == (mode == 2);
            if (ok && cfg.contains("skip")) for (auto& z : cfg["skip"]) { gp_Pnt o = pnt(z.at("at")); gp_Dir ax = dirOf(z.at("ax")); double R = num(z.at("d")) / 2; bool all = true; for (double t : {0.02, .25, .5, .75, .98}) { gp_Pnt q = c.Value(c.FirstParameter() + (c.LastParameter() - c.FirstParameter()) * t); all &= gp_Vec(o, q).Crossed(gp_Vec(ax)).Magnitude() < R; } if (all) { ok = false; break; } } if (ok) { E.push_back({e, len}); if (heavyFace(a) || heavyFace(b)) slow.push_back(e); } } catch (const Standard_Failure&) {}
    }
    if (E.empty()) return s;
    auto t0 = std::chrono::steady_clock::now(); auto late = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() > limit; };
    const int faults = cfg.value("faults", 5); int told = 0; double v0 = volOf(s); bool sound = BRepCheck_Analyzer(s).IsValid(); int why[5] = {0, 0, 0, 0, 0}; int solids = 0; for (TopExp_Explorer x(s, TopAbs_SOLID); x.More(); x.Next()) solids++; if (!sound) { Log::warn("soft: the part is not sound before rounding, its edges stay sharp"); return s; }
    vector<TopoDS_Edge> good; vector<double> rad; TopoDS_Shape best = s;
    // One try runs in its own thread: on some edges between free-form faces the fillet search of the kernel never ends. After 15 s the try is given up.
    struct Job { std::mutex m; std::condition_variable cv; bool end = false; int why = 5; double dv = 0; TopoDS_Shape out; }; auto vm = std::make_shared<std::once_flag>(); auto v1 = std::make_shared<double>(0); int hung = 0; double worst = 0;
    auto attempt = [&](const vector<TopoDS_Edge>& add, double ra) {
        if (hung > 3 || why[4] > faults) return false;      // one fault in the kernel costs only the edges of that try
        auto job = std::make_shared<Job>(); vector<TopoDS_Edge> on = good; on.insert(on.end(), add.begin(), add.end()); vector<double> rs = rad; rs.resize(on.size(), ra);
        std::thread([job, on, rs, vm, v1, s, E, r, v0, solids, sound] { int why = 4; double dv = 0; TopoDS_Shape t; Crash::guard("soft edges", [&] { try {
                BRepFilletAPI_MakeFillet f(s); double len = 0; for (size_t i = 0; i < on.size(); i++) if (!f.Contour(on[i])) f.Add(rs[i], on[i]); for (auto& q : E) if (f.Contour(q.first)) len += q.second;
                f.Build(); if (!f.IsDone()) { why = 0; return; } t = f.Shape(); int n = 0; for (TopExp_Explorer x(t, TopAbs_SOLID); x.More(); x.Next()) n++; if (n != solids) { why = 1; return; }
                dv = volOf(t) - v0; if (std::fabs(dv) > len * r * r + 1e-4 * std::fabs(v0) + .01) { std::call_once(*vm, [&] { *v1 = meshVol(s); }); dv = meshVol(t) - *v1; if (std::fabs(dv) > len * r * r + 2e-3 * *v1 + .01) { why = 2; return; } } if (sound && !BRepCheck_Analyzer(t).IsValid()) { why = 3; return; } why = -1; } catch (const Standard_Failure&) {} catch (...) {} });
            std::lock_guard<std::mutex> g(job->m); job->why = why; job->dv = dv; job->out = t; job->end = true; job->cv.notify_all(); }).detach();
        std::unique_lock<std::mutex> g(job->m); if (!job->cv.wait_for(g, std::chrono::seconds(15), [&] { return job->end; })) { hung++; return false; }
        if (job->why >= 0) { why[job->why]++; if (job->why == 2 && std::fabs(job->dv) > std::fabs(worst)) worst = job->dv; return false; } best = job->out; return true; };
    std::function<void(vector<TopoDS_Edge>)> go = [&](vector<TopoDS_Edge> q) { if (q.empty() || late()) return; if (attempt(q, r)) { good.insert(good.end(), q.begin(), q.end()); rad.resize(good.size(), r); return; } if (q.size() == 1) { if (told++ < 24) { BRepAdaptor_Curve c(q[0]); gp_Pnt a = c.Value(c.FirstParameter()), b = c.Value(c.LastParameter()), m = c.Value((c.FirstParameter() + c.LastParameter()) / 2); Log::info("soft: edge stays, %.1f %.1f %.1f | %.1f %.1f %.1f | %.1f %.1f %.1f", a.X(), a.Y(), a.Z(), m.X(), m.Y(), m.Z(), b.X(), b.Y(), b.Z()); } return; } size_t h = q.size() / 2; go({q.begin(), q.begin() + h}); go({q.begin() + h, q.end()}); };
    vector<TopoDS_Edge> all, hard; for (auto& q : E) { bool sl = false; for (auto& w : slow) sl |= w.IsSame(q.first); if (!sl) all.push_back(q.first); }
    for (int round = 0; round < 25 && !all.empty() && !late(); round++) {       // first without the edges the kernel itself reports as impossible together
        if (attempt(all, r)) { good = all; rad.assign(good.size(), r); all.clear(); break; }
        vector<TopoDS_Edge> keep; try { BRepFilletAPI_MakeFillet f(s); for (auto& e : all) if (!f.Contour(e)) f.Add(r, e); f.Build(); if (f.IsDone() || !f.NbFaultyContours()) break; std::set<int> bad; for (int i = 1; i <= f.NbFaultyContours(); i++) bad.insert(f.FaultyContour(i)); for (auto& e : all) (bad.count(f.Contour(e)) ? hard : keep).push_back(e); } catch (const Standard_Failure&) { break; }
        if (keep.size() == all.size()) break; all = keep;
    }
    go(all); go(hard); if (!late()) go(slow);
    // what is left: edges that meet in a corner only work together, and narrow places only take a smaller radius
    auto rest = [&] { vector<TopoDS_Edge> q; for (auto& w : E) { bool in = false; for (auto& g : good) in |= g.IsSame(w.first); if (!in) q.push_back(w.first); } return q; };
    int small = 0;
    for (double k : {1.0, 0.6, 0.35}) {
        auto q = rest(); if (q.empty() || late()) break; vector<vector<TopoDS_Edge>> C; vector<bool> used(q.size(), false);
        for (size_t i = 0; i < q.size(); i++) if (!used[i]) { vector<size_t> g = {i}; used[i] = true; for (size_t a = 0; a < g.size(); a++) for (size_t b = 0; b < q.size(); b++) if (!used[b]) { TopoDS_Vertex v; if (TopExp::CommonVertex(q[g[a]], q[b], v)) { used[b] = true; g.push_back(b); } } vector<TopoDS_Edge> c; for (size_t a : g) c.push_back(q[a]); C.push_back(c); }
        for (auto& c : C) { if (late()) break; auto take = [&](const vector<TopoDS_Edge>& t) { if (!attempt(t, k * r)) return false; good.insert(good.end(), t.begin(), t.end()); rad.resize(good.size(), k * r); if (k < 1) small += (int)t.size(); return true; };
            if ((k < 1 || c.size() > 1) && take(c)) continue; if (k < 1 && c.size() > 1) for (auto& e : c) { if (late()) break; take({e}); } }
    }
    if (small) Log::info("soft: %d edges with a smaller radius", small);
    if (good.size() < E.size()) Log::info("soft: %d edges, %d on skin faces, base %s; tries failed: %d not built, %d bodies, %d volume (%.3f of %.1f), %d check, %d fault, %d without end", (int)E.size(), (int)slow.size(), sound ? "sound" : "not sound", why[0], why[1], why[2], worst, v0, why[3], why[4], hung);
    done = (int)good.size(); left = (int)E.size() - done; return best;
}

// Edges that failed get another chance on the part that is already rounded: there the corners beside them look different and many go through.
static int softMode(const json& j) { string c = j.value("corner", string()); return c == "inner" ? 2 : c == "outer" ? 3 : j.value("inner", true) ? 1 : 0; }
static void softAgain(TopoDS_Shape& r, const json& j, double lo, double hi, const string& name, int& n, int& l) {
    for (int pass = 2; pass < 5 && l > 0; pass++) { int a = 0, b = 0; TopoDS_Shape t = softEdges(r, N(j, "r", 0.1), lo, hi, N(j, "limit", 60), softMode(j), a, b, j); if (!a) break; Log::info("soft %s: pass %d rounded %d more edges, %d left", name.c_str(), pass, a, b); r = t; n += a; l = b; }
}

// Rounding a part can take a minute. With C4D_SOFT_CACHE=<folder> the result is kept there under a key made of the shape before rounding and the settings:
// a part that did not change is read, and several programs can fill the folder side by side.
TopoDS_Shape partSoft(const TopoDS_Shape& s, const json& j, const string& name) {
    int n = 0, l = 0; auto g = j.value("ang", json::array({70, 110})); auto t0 = std::chrono::steady_clock::now(); const char* dir = getenv("C4D_SOFT_CACHE"); string file; if (dir && !c4dfolder::mayWrite(dir)) dir = nullptr;
    if (dir) { std::ostringstream o; BinTools::Write(s, o, false, false, BinTools_FormatVersion_CURRENT); string b = o.str(); json q = j; q.erase("limit"); b += q.dump() + "v3"; uint64_t h1 = 14695981039346656037ull, h2 = 1099511628211ull; for (unsigned char c : b) { h1 = (h1 ^ c) * 1099511628211ull; h2 = (h2 + c) * 6364136223846793005ull + 1; }
        char t[40]; snprintf(t, sizeof t, "%016llx%016llx", (unsigned long long)h1, (unsigned long long)h2); file = string(dir) + "/" + t;
        std::ifstream m(file + ".txt"); if (m >> n >> l) { std::ifstream in(file + ".bin", std::ios::binary); TopoDS_Shape r; if (in) { try { BinTools::Read(r, in); } catch (const Standard_Failure&) { r.Nullify(); } } if (!r.IsNull()) { std::ifstream d(file + ".p"); if (l > 0 && !d) { int n0 = n; softAgain(r, j, num(g[0]), num(g[1]), name, n, l); if (n > n0) { std::ofstream o(file + ".bin", std::ios::binary); BinTools::Write(r, o, false, false, BinTools_FormatVersion_CURRENT); std::ofstream(file + ".txt") << n << " " << l << " " << name << "\n"; } std::ofstream(file + ".p") << 1; } Log::info("soft %s: %d edges, %d left sharp, kept", name.c_str(), n, l); return r; } n = l = 0; } }
    TopoDS_Shape r = softEdges(s, N(j, "r", 0.1), num(g[0]), num(g[1]), N(j, "limit", 60), softMode(j), n, l, j); softAgain(r, j, num(g[0]), num(g[1]), name, n, l);
    if (dir) { string tmp = file + "." + std::to_string((long long)std::chrono::steady_clock::now().time_since_epoch().count()); { std::ofstream o(tmp, std::ios::binary); BinTools::Write(r, o, false, false, BinTools_FormatVersion_CURRENT); } std::error_code ec; std::filesystem::rename(tmp, file + ".bin", ec); if (!ec) std::ofstream(file + ".txt") << n << " " << l << " " << name << "\n", std::ofstream(file + ".p") << 1; }
    Log::info("soft %s: %d edges, %d left sharp, %.1f s", name.c_str(), n, l, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()); return r;
}

// ---------------------------------------------------------------- evaluation
TopoDS_Shape partShape(const ModelState& st, const json& ops) {
    if (!ops.is_array() || ops.empty()) throw std::runtime_error("ops: a list of operations");
    TopoDS_Shape acc; vector<TopoDS_Shape> run; int runOp = -1; int idx = 0; bool raw = false;
    auto flush = [&] { if (run.empty()) return; if (acc.IsNull()) { acc = run[0]; run.erase(run.begin()); } if (!run.empty()) { acc = boolMany(acc, run, runOp); raw = true; } run.clear(); };
    auto clean = [&] { flush(); if (raw) acc = unify(acc); raw = false; };       // faces are merged only where it matters: merged faces make later cuts fail more often
    for (auto& j : ops) {
        string k = jget(j, "k", string("?")); 
        try {
            if (k == "fillet" || k == "chamfer") { clean(); auto E = pickEdges(acc, j); if (E.empty()) throw std::runtime_error("no edge chosen"); double r = N(j, k == "fillet" ? "r" : "d", 0.5); TopoDS_Shape res; bool ok = false;
                for (int round = 0; round < 2 && !ok; round++) { try { if (k == "fillet") { BRepFilletAPI_MakeFillet f(acc); for (auto& e : E) f.Add(round ? r * 0.93 : r, e); f.Build(); if (f.IsDone()) { res = f.Shape(); ok = true; } } else { BRepFilletAPI_MakeChamfer f(acc); for (auto& e : E) f.Add(round ? r * 0.93 : r, e); f.Build(); if (f.IsDone()) { res = f.Shape(); ok = true; } } } catch (const Standard_Failure&) {} }
                if (!ok) { TopoDS_Shape cur = acc; int bad = 0, good = 0;       // one after the other: edges that cannot take the radius are left out and reported
                    for (int guard = 0; guard < (int)E.size(); guard++) { gp_Pnt mid; { BRepAdaptor_Curve c(E[guard]); mid = c.Value((c.FirstParameter() + c.LastParameter()) / 2); }
                        try { json q = {{"sel", {{"near", json::array({json::array({mid.X(), mid.Y(), mid.Z()})})}}}, {"tol", 0.02}}; auto e1 = pickEdges(cur, q); TopoDS_Shape t; if (k == "fillet") { BRepFilletAPI_MakeFillet f(cur); f.Add(r, e1[0]); f.Build(); if (!f.IsDone()) throw 1; t = f.Shape(); } else { BRepFilletAPI_MakeChamfer f(cur); f.Add(r, e1[0]); f.Build(); if (!f.IsDone()) throw 1; t = f.Shape(); } cur = t; good++; } catch (...) { bad++; } }
                    if (!good) throw std::runtime_error("radius too large for these edges"); Log::warn("part: %s %.2f left out %d of %d edges", k.c_str(), r, bad, (int)E.size()); res = cur; }
                acc = res; idx++; continue; }
            if (k == "soft") { clean(); acc = partSoft(acc, j, ""); idx++; continue; }
            if (k == "shell") { clean(); TopTools_ListOfShape rm; TopTools_IndexedMapOfShape M; TopExp::MapShapes(acc, TopAbs_FACE, M); for (auto& q : j.at("open")) { TopoDS_Vertex v = BRepBuilderAPI_MakeVertex(pnt(q)); double bd = 1e300; int bi = 0; for (int i = 1; i <= M.Extent(); i++) { BRepExtrema_DistShapeShape d(v, M(i)); if (d.IsDone() && d.Value() < bd) { bd = d.Value(); bi = i; } } rm.Append(M(bi)); }
                BRepOffsetAPI_MakeThickSolid ts; ts.MakeThickSolidByJoin(acc, rm, -N(j, "t", 1), 1e-4); ts.Build(); if (!ts.IsDone()) throw std::runtime_error("shell failed"); acc = ts.Shape(); idx++; continue; }
            if (k == "offset") { clean(); double d = N(j, "d", -1); BRepOffsetAPI_MakeOffsetShape of; of.PerformByJoin(acc, d, 1e-3, BRepOffset_Skin, false, false, jget(j, "round", false) ? GeomAbs_Arc : GeomAbs_Intersection); if (!of.IsDone()) throw std::runtime_error("offset failed"); TopoDS_Shape r = of.Shape();       // the whole skin moved in (-) or out (+)
                if (r.ShapeType() == TopAbs_SHELL) r = BRepBuilderAPI_MakeSolid(TopoDS::Shell(r)).Shape(); BRepLib::OrientClosedSolid(TopoDS::Solid(r)); acc = r; idx++; continue; }
            if (k == "mirror") { flush(); gp_Trsf t; string m = j.at("p"); t.SetMirror(gp_Ax2(j.contains("at") ? pnt(j["at"]) : gp_Pnt(), m == "xz" ? gp_Dir(0, 1, 0) : m == "yz" ? gp_Dir(1, 0, 0) : gp_Dir(0, 0, 1))); acc = unify(boolMany(acc, {moved(acc, t)}, 0)); idx++; continue; }
            if (k == "all") { flush(); acc = moved(acc, partPlace(j)); idx++; continue; }                      // move everything made so far
            string o = jget(j, "op", string("add")); int op = o == "add" ? 0 : o == "cut" ? 1 : o == "int" ? 2 : -1; if (op < 0) throw std::runtime_error("op: add, cut or int");
            TopoDS_Shape s = prim(st, j); if (j.contains("scale") && k == "ref") { gp_Trsf t; t.SetScale(gp_Pnt(), N(j, "scale", 1)); s = moved(s, t); } if (k == "ref" ? (j.contains("at") || j.contains("ax") || j.contains("rot") || j.contains("mirror")) : true) s = moved(s, partPlace(j));
            vector<TopoDS_Shape> copies{s};
            if (j.contains("circ")) { auto c = j["circ"]; int n = c.at("n"); double a = fval(c, "ang", 360.0 / n, ExprKind::Angle); gp_Ax2 f = partFrame(c); copies.clear(); for (int i = 0; i < n; i++) { gp_Trsf t; t.SetRotation(f.Axis(), (i * a + fval(c, "from", 0, ExprKind::Angle)) * M_PI / 180); copies.push_back(moved(s, t)); } }
            if (j.contains("lin")) { auto c = j["lin"]; vector<TopoDS_Shape> b; auto d = c.at("d"); int n = c.at("n"); for (auto& q : copies) for (int i = 0; i < n; i++) { gp_Trsf t; t.SetTranslation(gp_Vec(num(d[0]) * i, num(d[1]) * i, num(d[2]) * i)); b.push_back(moved(q, t)); } copies = b; }
            if (j.contains("to")) { vector<TopoDS_Shape> b; for (auto& q : copies) for (auto& p : j["to"]) { gp_Trsf t; gp_Pnt v = pnt(p); t.SetTranslation(gp_Vec(v.X(), v.Y(), v.Z())); b.push_back(moved(q, t)); } copies = b; }
            if (jget(j, "sym", string()) != "") { string m = j["sym"]; size_t n = copies.size(); for (size_t i = 0; i < n; i++) { gp_Trsf t; t.SetMirror(gp_Ax2(gp_Pnt(), m == "xz" ? gp_Dir(0, 1, 0) : m == "yz" ? gp_Dir(1, 0, 0) : gp_Dir(0, 0, 1))); copies.push_back(moved(copies[i], t)); } }
            if (op != runOp || op == 2) { flush(); runOp = op; }
            if (acc.IsNull() && run.empty() && op) throw std::runtime_error("the first operation must add material");
            for (auto& q : copies) run.push_back(q);
            if (op == 2) flush();
        } catch (const Standard_Failure& e) { throw std::runtime_error(strf("op %d (%s): OCCT %s", idx, k.c_str(), e.GetMessageString() ? e.GetMessageString() : "failure")); }
        catch (const json::exception& e) { throw std::runtime_error(strf("op %d (%s): %s", idx, k.c_str(), e.what())); }
        catch (const std::exception& e) { string w = e.what(); throw std::runtime_error(w.rfind("op ", 0) == 0 ? strf("op %d > ", idx) + w : strf("op %d (%s): ", idx, k.c_str()) + w); }
        idx++;
    }
    clean();
    if (acc.IsNull()) throw std::runtime_error("empty part");
    // a compound of one solid is that solid
    vector<TopoDS_Shape> so; for (TopExp_Explorer ex(acc, TopAbs_SOLID); ex.More(); ex.Next()) so.push_back(ex.Current());
    if (so.empty()) throw std::runtime_error("nothing is left of the part");
    return so.size() == 1 ? so[0] : acc;
}
} // namespace c4d
