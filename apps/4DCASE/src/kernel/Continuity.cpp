// 4D CASE — continuity analysis of a B-rep: inside each face (B-spline degree and knot multiplicities give C^k) and
// across each edge two faces share (position gap G0, normal angle G1, cross curvature G2, sampled).
#include "kernel/Form.h"
#include <cmath>
#include <algorithm>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Edge.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <BRep_Tool.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <Geom_Surface.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Geom_RectangularTrimmedSurface.hxx>
#include <Geom2d_Curve.hxx>
#include <GeomLProp_SLProps.hxx>
#include <Standard_Failure.hxx>

namespace c4d {

namespace {
struct Pr { gp_Pnt p; gp_Vec n; double k; bool ok = false; };
// position, normal and the normal curvature across the edge (direction d in the tangent plane)
Pr probe(const Handle(Geom_Surface)& s, double u, double v, const gp_Vec& t) {
    Pr r;
    GeomLProp_SLProps pr(s, u, v, 2, 1e-9);
    if (!pr.IsNormalDefined()) return r;
    gp_Vec n(pr.Normal()), Su = pr.D1U(), Sv = pr.D1V();
    gp_Vec d = n.Crossed(t); if (d.Magnitude() < 1e-12) return r; d.Normalize();
    double E = Su.Dot(Su), F = Su.Dot(Sv), G = Sv.Dot(Sv), det = E * G - F * F; if (std::fabs(det) < 1e-18) return r;
    double b1 = Su.Dot(d), b2 = Sv.Dot(d), du = (G * b1 - F * b2) / det, dv = (E * b2 - F * b1) / det;
    double L = pr.D2U().Dot(n), M = pr.DUV().Dot(n), N = pr.D2V().Dot(n);
    double I = E * du * du + 2 * F * du * dv + G * dv * dv;
    r.p = pr.Value(); r.n = n; r.k = I > 1e-18 ? (L * du * du + 2 * M * du * dv + N * dv * dv) / I : 0; r.ok = true;
    return r;
}
}   // namespace

json analyzeContinuity(const TopoDS_Shape& sh, double tolGap, double tolDeg, double tolK) {
    json faces = json::array();
    int inner[5] = {0, 0, 0, 0, 0};   // faces by inside class G0..G3, analytic
    for (TopExp_Explorer ex(sh, TopAbs_FACE); ex.More(); ex.Next()) {
        Handle(Geom_Surface) s = BRep_Tool::Surface(TopoDS::Face(ex.Current()));
        if (auto tr = Handle(Geom_RectangularTrimmedSurface)::DownCast(s)) s = tr->BasisSurface();
        auto bs = Handle(Geom_BSplineSurface)::DownCast(s);
        if (bs.IsNull()) { inner[4]++; faces.push_back({{"type", s.IsNull() ? "?" : s->DynamicType()->Name()}, {"inside", "analytic"}}); continue; }
        int mu = 0, mv = 0;
        for (int i = 2; i < bs->NbUKnots(); i++) mu = std::max(mu, bs->UMultiplicity(i));
        for (int i = 2; i < bs->NbVKnots(); i++) mv = std::max(mv, bs->VMultiplicity(i));
        int cu = mu ? bs->UDegree() - mu : 99, cv = mv ? bs->VDegree() - mv : 99, c = std::min(cu, cv);
        inner[std::clamp(c, 0, 3)]++;
        faces.push_back({{"type", "bspline"}, {"deg", {bs->UDegree(), bs->VDegree()}}, {"poles", {bs->NbUPoles(), bs->NbVPoles()}},
                         {"inside", c >= 99 ? "C-inf (one span)" : "C" + std::to_string(c)}, {"g", "G" + std::to_string(std::clamp(c, 0, 3))}});
    }
    // edges shared by two faces
    TopTools_IndexedDataMapOfShapeListOfShape ef;
    TopExp::MapShapesAndAncestors(sh, TopAbs_EDGE, TopAbs_FACE, ef);
    int cls[5] = {0, 0, 0, 0, 0};   // gap, G0, G1, G2 (= G2 or better), border
    double wGap = 0, wDeg = 0, wK = 0;
    for (int i = 1; i <= ef.Extent(); i++) {
        TopoDS_Edge e = TopoDS::Edge(ef.FindKey(i));
        const TopTools_ListOfShape& fl = ef.FindFromIndex(i);
        if (fl.Extent() < 2 || BRep_Tool::Degenerated(e)) { cls[4]++; continue; }
        TopoDS_Face fa = TopoDS::Face(fl.First()), fb = TopoDS::Face(fl.Last());
        if (fa.IsSame(fb)) continue;   // seam
        try {
            Handle(Geom_Surface) sa = BRep_Tool::Surface(fa), sb = BRep_Tool::Surface(fb);
            double a0, a1, b0, b1;
            Handle(Geom2d_Curve) ca = BRep_Tool::CurveOnSurface(e, fa, a0, a1), cb = BRep_Tool::CurveOnSurface(e, fb, b0, b1);
            if (ca.IsNull() || cb.IsNull()) continue;
            BRepAdaptor_Curve c3(e);
            double gap = 0, deg = 0, dk = 0;
            for (int k = 1; k < 10; k++) {
                double t = c3.FirstParameter() + (c3.LastParameter() - c3.FirstParameter()) * k / 10.0;
                gp_Pnt q; gp_Vec tg; c3.D1(t, q, tg); if (tg.Magnitude() < 1e-12) continue; tg.Normalize();
                gp_Pnt2d ua = ca->Value(a0 + (a1 - a0) * k / 10.0), ub = cb->Value(b0 + (b1 - b0) * k / 10.0);
                Pr A = probe(sa, ua.X(), ua.Y(), tg), B = probe(sb, ub.X(), ub.Y(), tg);
                if (!A.ok || !B.ok) continue;
                if (fa.Orientation() == TopAbs_REVERSED) { A.n.Reverse(); A.k = -A.k; }
                if (fb.Orientation() == TopAbs_REVERSED) { B.n.Reverse(); B.k = -B.k; }
                gap = std::max(gap, A.p.Distance(B.p));
                deg = std::max(deg, A.n.Angle(B.n) * 180.0 / M_PI);
                dk = std::max(dk, std::fabs(A.k - B.k));
            }
            wGap = std::max(wGap, gap); wDeg = std::max(wDeg, deg); wK = std::max(wK, dk);
            cls[gap > tolGap ? 0 : deg > tolDeg ? 1 : dk > tolK ? 2 : 3]++;
        } catch (Standard_Failure&) {}
    }
    json r;
    r["faces"] = faces;
    r["inside"] = {{"G0", inner[0]}, {"G1", inner[1]}, {"G2", inner[2]}, {"G3", inner[3]}, {"analytic", inner[4]}};
    r["edges"] = {{"gap", cls[0]}, {"G0", cls[1]}, {"G1", cls[2]}, {"G2", cls[3]}, {"border", cls[4]}};
    r["worst"] = {{"gap_mm", std::round(wGap * 1e4) / 1e4}, {"angle_deg", std::round(wDeg * 1e3) / 1e3}, {"dk_per_mm", wK}};
    r["tol"] = {{"gap_mm", tolGap}, {"angle_deg", tolDeg}, {"dk_per_mm", tolK}};
    return r;
}

}   // namespace c4d
