// 4D CASE — 2D sketch: points, curves, constraints/dimensions, a damped
// least-squares solver, and conversion to OCCT edges / planar profiles.
#pragma once
#include <string>
#include <vector>
#include "core/Json.h"
#include <gp_Ax3.hxx>
#include <gp_Pnt.hxx>
#include <gp_Pnt2d.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>

namespace c4d {

enum class SkT { Line = 0, Circle, Arc, Ellipse, Spline, Point, Conic };

struct SkPt { int id = 0; double x = 0, y = 0; bool fixed = false; };

struct SkEnt {
    int id = 0;
    SkT t = SkT::Line;
    // point ids: Line[a,b] Circle[c] Arc[c,s,e](ccw) Ellipse[c,majorEnd] Spline[fit..] or ctrl
    // Point[p] Conic[s,e,apex]
    std::vector<int> p;
    double r = 0;        // circle radius
    double r2 = 0;       // ellipse minor radius
    double rho = 0.5;    // conic
    bool cons = false;   // construction geometry
    bool ctrl = false;   // spline defined by control points
    bool proj = false;   // projected from model
};

struct SkCon {
    int id = 0;
    std::string t;        // coincident horizontal vertical parallel perpendicular tangent equal concentric
                          // midpoint onCurve symmetric | distance hdistance vdistance length radius diameter angle
    std::vector<int> a;   // referenced point / entity ids (see Sketch.cpp)
    double v = 0;         // dimension value (mm / degrees); signed where it matters
    double lx = 0, ly = 0;// dimension label offset (sketch units)
    std::string expr;     // optional typed expression
    bool isDim() const;
};

struct SketchData {
    std::vector<SkPt> pts;
    std::vector<SkEnt> ents;
    std::vector<SkCon> cons;
    int next = 1;
    int originPt = -1;    // fixed point at the world origin (projected onto the sketch plane); dimensions can use it
    int axisX = -1, axisY = -1;   // fixed construction lines along the sketch X / Y axes through the origin (pickable references)
    bool isAxis(int entId) const { return entId >= 0 && (entId == axisX || entId == axisY); }
    bool isOriginEnt(const SkEnt& e) const { return (e.t == SkT::Point && !e.p.empty() && e.p[0] == originPt && originPt >= 0) || isAxis(e.id); }
    int userEntCount() const { int n = 0; for (auto& e : ents) if (!isOriginEnt(e)) n++; return n; }

    SkPt* pt(int id);
    const SkPt* pt(int id) const;
    SkEnt* ent(int id);
    const SkEnt* ent(int id) const;
    SkCon* con(int id);
    gp_Pnt2d P(int id) const { auto* q = pt(id); return q ? gp_Pnt2d(q->x, q->y) : gp_Pnt2d(); }

    int addPt(double x, double y);
    int addLine(int a, int b, bool cons = false);
    int addCircle(int c, double r, bool cons = false);
    int addArc(int c, int s, int e, bool cons = false);
    int addEllipse(int c, int major, double minor, bool cons = false);
    int addSpline(const std::vector<int>& pts, bool ctrl, bool cons = false);
    int addPoint(int p);
    int addConic(int s, int e, int apex, double rho);
    int addCon(const std::string& t, std::vector<int> a, double v = 0);

    void removeEnt(int id);       // also removes orphan points & dangling constraints
    void removeCon(int id);
    void removeOrphans();
    int findPointNear(double x, double y, double tol, int exclude = -1) const;
    double radiusOf(const SkEnt& e) const;   // circle / arc
    double entLength(const SkEnt& e) const;

    // measured value of a dimension in current geometry
    double measure(const SkCon& c) const;

    json toJson() const;
    void fromJson(const json& j);

    // --- solver ---
    // dragPt >= 0 pulls that point towards (tx,ty). Returns max residual after solving.
    double solve(int dragPt = -1, double tx = 0, double ty = 0, int maxIter = 60);
    int dof() const;

    // --- geometry ---
    std::vector<gp_Pnt2d> tess(const SkEnt& e, int seg = 64) const;
};

// sketch-plane <-> 3D
inline gp_Pnt toWorld(const gp_Ax3& a, double x, double y) {
    return a.Location().Translated(gp_Vec(a.XDirection()) * x + gp_Vec(a.YDirection()) * y);
}
gp_Pnt2d toSketch(const gp_Ax3& a, const gp_Pnt& p);
void ensureSketchOrigin(SketchData& d, const gp_Ax3& plane);   // add / move the fixed origin point

TopoDS_Edge skEdge(const SketchData& sk, const SkEnt& e, const gp_Ax3& pl);
// closed planar regions formed by all non-construction curves
std::vector<TopoDS_Face> skProfiles(const SketchData& sk, const gp_Ax3& pl);

json ax3ToJson(const gp_Ax3& a);
gp_Ax3 jsonToAx3(const json& j);

} // namespace c4d
