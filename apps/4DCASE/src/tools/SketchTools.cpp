// 4D CASE — sketch tools. Click-to-place with point snapping and horizontal /
// vertical inference; a heads-up display next to the cursor takes typed
// values (start typing or press Tab; Tab cycles fields; Enter places).
#include "tools/Tools.h"
#include "app/App.h"
#include "kernel/Features.h"
#include "core/Log.h"
#include "core/Util.h"
#include "ui/UI.h"
#include "core/Settings.h"
#include "stb_image.h"
#include <cmath>
#include <map>
#include <BRepAdaptor_Curve.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepOffsetAPI_MakeOffset.hxx>
#include <BRep_Tool.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>
#include <GCPnts_UniformDeflection.hxx>
#include <GeomProjLib.hxx>
#include <Geom_Plane.hxx>
#include <Geom_Line.hxx>
#include <Geom_Circle.hxx>
#include <Geom_TrimmedCurve.hxx>
#include <ShapeAnalysis_FreeBounds.hxx>
#include <TopTools_HSequenceOfShape.hxx>
#include <gp_Pln.hxx>

namespace c4d {

typedef gp_Pnt2d P2;
static P2 add(P2 a, double x, double y) { return P2(a.X() + x, a.Y() + y); }
static double dist(P2 a, P2 b) { return a.Distance(b); }

// ---------------------------------------------------------------- helpers
static bool planePoint(App& app, double mx, double my, P2& out) {
    SketchSession* s = app.sketch(); if (!s) return false;
    V3 o, d; app.tab().cam.ray(mx, my, o, d);
    gp_Dir n = s->plane.Direction(); gp_Pnt q = s->plane.Location();
    double den = d.x * n.X() + d.y * n.Y() + d.z * n.Z();
    if (std::fabs(den) < 1e-12) return false;
    double t = ((q.X() - o.x) * n.X() + (q.Y() - o.y) * n.Y() + (q.Z() - o.z) * n.Z()) / den;
    out = toSketch(s->plane, gp_Pnt(o.x + d.x * t, o.y + d.y * t, o.z + d.z * t));
    return true;
}
static double pxSize(App& app) { return app.tab().cam.pixelSize(app.tab().cam.target); }

static bool circle3(P2 a, P2 b, P2 c, P2& ctr, double& r) {
    double d = 2 * (a.X() * (b.Y() - c.Y()) + b.X() * (c.Y() - a.Y()) + c.X() * (a.Y() - b.Y()));
    if (std::fabs(d) < 1e-12) return false;
    double a2 = a.X() * a.X() + a.Y() * a.Y(), b2 = b.X() * b.X() + b.Y() * b.Y(), c2 = c.X() * c.X() + c.Y() * c.Y();
    ctr = P2((a2 * (b.Y() - c.Y()) + b2 * (c.Y() - a.Y()) + c2 * (a.Y() - b.Y())) / d, (a2 * (c.X() - b.X()) + b2 * (a.X() - c.X()) + c2 * (b.X() - a.X())) / d);
    r = ctr.Distance(a);
    return true;
}
static double ang(P2 c, P2 p) { return std::atan2(p.Y() - c.Y(), p.X() - c.X()); }
static double norm2pi(double a) { while (a < 0) a += 2 * M_PI; while (a >= 2 * M_PI) a -= 2 * M_PI; return a; }

// merge a draft sketch into the live sketch, re-using snapped point ids
static std::map<int, int> mergeDraft(SketchData& live, const SketchData& draft, const std::vector<std::pair<P2, int>>& snaps) {
    std::map<int, int> m;
    for (auto& p : draft.pts) {
        int id = -1;
        for (auto& s : snaps) if (s.second >= 0 && dist(s.first, P2(p.x, p.y)) < 1e-9 && live.pt(s.second)) { id = s.second; break; }
        if (id < 0) id = live.findPointNear(p.x, p.y, 1e-9);
        if (id < 0) id = live.addPt(p.x, p.y);
        m[p.id] = id;
    }
    for (auto e : draft.ents) { int old = e.id; for (auto& q : e.p) q = m[q]; e.id = live.next++; live.ents.push_back(e); m[old] = e.id; }
    for (auto c : draft.cons) { for (auto& a : c.a) { auto it = m.find(a); if (it != m.end()) a = it->second; } c.id = live.next++; live.cons.push_back(c); }
    return m;
}

// ---------------------------------------------------------------- intersections
struct Hit { double t; P2 p; };   // t: param along target (line 0..1, arc/circle angle)
static void lineLine(P2 a, P2 b, P2 c, P2 d, double& t, double& u, bool& ok) {
    double rx = b.X() - a.X(), ry = b.Y() - a.Y(), sx = d.X() - c.X(), sy = d.Y() - c.Y();
    double den = rx * sy - ry * sx; ok = std::fabs(den) > 1e-12; if (!ok) return;
    t = ((c.X() - a.X()) * sy - (c.Y() - a.Y()) * sx) / den; u = ((c.X() - a.X()) * ry - (c.Y() - a.Y()) * rx) / den;
}
static std::vector<P2> segCircle(P2 a, P2 b, P2 c, double r, bool infinite = false) {
    std::vector<P2> out;
    double dx = b.X() - a.X(), dy = b.Y() - a.Y(), fx = a.X() - c.X(), fy = a.Y() - c.Y();
    double A = dx * dx + dy * dy, B = 2 * (fx * dx + fy * dy), C = fx * fx + fy * fy - r * r, D = B * B - 4 * A * C;
    if (A < 1e-18 || D < 0) return out;
    double s = std::sqrt(D);
    for (double t : {(-B - s) / (2 * A), (-B + s) / (2 * A)}) if (infinite || (t >= -1e-9 && t <= 1 + 1e-9)) out.push_back(P2(a.X() + t * dx, a.Y() + t * dy));
    return out;
}
static std::vector<P2> circleCircle(P2 c1, double r1, P2 c2, double r2) {
    std::vector<P2> out; double d = dist(c1, c2);
    if (d < 1e-12 || d > r1 + r2 + 1e-9 || d < std::fabs(r1 - r2) - 1e-9) return out;
    double a = (r1 * r1 - r2 * r2 + d * d) / (2 * d), h = std::sqrt(std::max(0.0, r1 * r1 - a * a));
    P2 m(c1.X() + a * (c2.X() - c1.X()) / d, c1.Y() + a * (c2.Y() - c1.Y()) / d);
    out.push_back(P2(m.X() + h * (c2.Y() - c1.Y()) / d, m.Y() - h * (c2.X() - c1.X()) / d));
    if (h > 1e-9) out.push_back(P2(m.X() - h * (c2.Y() - c1.Y()) / d, m.Y() + h * (c2.X() - c1.X()) / d));
    return out;
}
static bool onArc(const SketchData& d, const SkEnt& e, P2 p) {
    if (e.t != SkT::Arc) return true;
    P2 c = d.P(e.p[0]); double a0 = ang(c, d.P(e.p[1])), a1 = ang(c, d.P(e.p[2])), a = ang(c, p);
    double sw = norm2pi(a1 - a0); if (sw < 1e-12) sw = 2 * M_PI;
    return norm2pi(a - a0) <= sw + 1e-7;
}
// all intersection points of entity e with every other entity
static std::vector<P2> intersections(const SketchData& d, const SkEnt& e, bool infiniteLine = false) {
    std::vector<P2> out;
    auto isCirc = [](const SkEnt& x) { return x.t == SkT::Circle || x.t == SkT::Arc; };
    for (auto& o : d.ents) {
        if (o.id == e.id || o.t == SkT::Point || d.isAxis(o.id)) continue;
        std::vector<P2> pts;
        if (e.t == SkT::Line && o.t == SkT::Line) {
            double t, u; bool ok; lineLine(d.P(e.p[0]), d.P(e.p[1]), d.P(o.p[0]), d.P(o.p[1]), t, u, ok);
            if (ok && u >= -1e-9 && u <= 1 + 1e-9 && (infiniteLine || (t >= -1e-9 && t <= 1 + 1e-9))) pts.push_back(P2(d.P(e.p[0]).X() + t * (d.P(e.p[1]).X() - d.P(e.p[0]).X()), d.P(e.p[0]).Y() + t * (d.P(e.p[1]).Y() - d.P(e.p[0]).Y())));
        } else if (e.t == SkT::Line && isCirc(o)) {
            for (auto& p : segCircle(d.P(e.p[0]), d.P(e.p[1]), d.P(o.p[0]), d.radiusOf(o), infiniteLine)) if (onArc(d, o, p)) pts.push_back(p);
        } else if (isCirc(e) && o.t == SkT::Line) {
            for (auto& p : segCircle(d.P(o.p[0]), d.P(o.p[1]), d.P(e.p[0]), d.radiusOf(e))) if (onArc(d, e, p)) pts.push_back(p);
        } else if (isCirc(e) && isCirc(o)) {
            for (auto& p : circleCircle(d.P(e.p[0]), d.radiusOf(e), d.P(o.p[0]), d.radiusOf(o))) if (onArc(d, e, p) && onArc(d, o, p)) pts.push_back(p);
        } else {
            // generic: polyline intersections
            auto A = d.tess(e, 96), B = d.tess(o, 96);
            for (size_t i = 1; i < A.size(); i++) for (size_t j = 1; j < B.size(); j++) {
                double t, u; bool ok; lineLine(A[i - 1], A[i], B[j - 1], B[j], t, u, ok);
                if (ok && t >= 0 && t <= 1 && u >= 0 && u <= 1) pts.push_back(P2(A[i - 1].X() + t * (A[i].X() - A[i - 1].X()), A[i - 1].Y() + t * (A[i].Y() - A[i - 1].Y())));
            }
        }
        for (auto& p : pts) out.push_back(p);
    }
    return out;
}

// ---------------------------------------------------------------- distances to the origin / axes
// They are horizontal / vertical dimensions from the sketch origin point. The dimension line runs through `at` (from the
// axis to the item), which is how a distance to an axis reads.
static void placeThrough(SketchData& d, int conId, P2 at) {
    SkCon* c = d.con(conId); if (!c || c->a.size() < 2) return;
    P2 a = d.P(c->a[0]), b = d.P(c->a[1]);
    double mx = (a.X() + b.X()) / 2, my = (a.Y() + b.Y()) / 2;
    if (c->t == "hdistance") { c->lx = 0; c->ly = at.Y() - my; }
    else if (c->t == "vdistance") { c->ly = 0; c->lx = at.X() - mx; }
    else return;
    if (c->lx == 0 && c->ly == 0) c->ly = 1e-9;   // (0,0) means "default placement"
}
// What a pick of the X / Y axis together with another item dimensions: type ("hdistance" to the Y axis, "vdistance" to
// the X axis, "angle" for a line that is not parallel), the point measured and where the dimension line runs.
struct AxisDim { std::string type; int pid = -1; P2 at; int lineEnt = -1; };
static bool axisDim(const SketchData& d, int axisEnt, PK otherKind, int other, AxisDim& out) {
    out = AxisDim{};
    out.type = axisEnt == d.axisY ? "hdistance" : "vdistance";
    if (otherKind == PK::SkPt) { if (!d.pt(other) || other == d.originPt) return false; out.pid = other; out.at = d.P(other); return true; }
    const SkEnt* e = d.ent(other); if (!e || d.isAxis(e->id)) return false;
    if (e->t == SkT::Point && !e->p.empty()) { if (e->p[0] == d.originPt) return false; out.pid = e->p[0]; out.at = d.P(out.pid); return true; }
    if (e->t == SkT::Circle || e->t == SkT::Arc || e->t == SkT::Ellipse) { out.pid = e->p[0]; out.at = d.P(out.pid); return true; }
    if (e->t == SkT::Line) {
        P2 p0 = d.P(e->p[0]), p1 = d.P(e->p[1]);
        double len = std::hypot(p1.X() - p0.X(), p1.Y() - p0.Y()) + 1e-12;
        bool par = out.type == "hdistance" ? std::fabs(p1.X() - p0.X()) < 1e-6 * len : std::fabs(p1.Y() - p0.Y()) < 1e-6 * len;
        if (!par) { out.type = "angle"; out.lineEnt = e->id; return true; }
        out.pid = e->p[0]; out.at = P2((p0.X() + p1.X()) / 2, (p0.Y() + p1.Y()) / 2);
        return true;
    }
    return false;
}

// ================================================================ base sketch tool
class SketchTool : public Tool {
public:
    std::string kind;
    std::vector<P2> pts; std::vector<int> ptIds;
    P2 cur; int curSnap = -1; bool curValid = false; bool hInf = false, vInf = false;
    std::vector<int> entPicks;                 // for tools that pick entities
    struct Hud { std::string label; ExprKind kind; double val = 0; bool locked = false; char buf[40] = ""; };
    std::vector<Hud> hud; int hudFocus = 0; bool hudEdit = false; bool hudStartChar = false; bool focusPending = false; bool caretToEnd = false; char firstChar = 0; bool freshFocus = false; bool stolen = false;
    json opts = json::object();
    SketchData draft;
    bool chainClosed = false;

    explicit SketchTool(const std::string& k) : kind(k) {}
    unsigned pickMask(App&) override {
        if (kind == "project") return PM_Edge | PM_Vertex | PM_Face | PM_SkPt;
        if (kind == "dim" || kind == "trim" || kind == "extend" || kind == "break" || kind == "circlet2" || kind == "circlet3" || kind == "blend" || kind == "mirror") return PM_SkEnt | PM_SkPt;
        if (kind == "fillet" || kind == "chamfer") return PM_SkPt | PM_SkEnt;
        return PM_SkPt | PM_SkEnt;
    }
    bool selects() override { return kind == "offset" || kind == "mirror" || kind == "cpattern" || kind == "rpattern" || kind == "scale" || kind == "move"; }
    bool hasPanel() override {
        static const std::set<std::string> p = {"polyc", "polyi", "polye", "conic", "fillet", "chamfer", "offset", "mirror", "cpattern", "rpattern", "scale", "move", "splinefit", "splinectrl", "dim", "line", "project"};
        return p.count(kind) > 0;
    }

    void begin(App& app) override {
        if (kind == "line") hud = {{"Length", ExprKind::Length}, {"Angle", ExprKind::Angle}};
        else if (kind == "midline") hud = {{"Length", ExprKind::Length}, {"Angle", ExprKind::Angle}};
        else if (kind == "rect2" || kind == "rectc" || kind == "rect3") hud = {{"Width", ExprKind::Length}, {"Height", ExprKind::Length}};
        else if (kind == "circle" || kind == "circle2") hud = {{"Diameter", ExprKind::Length}};
        else if (kind == "polyc" || kind == "polyi") { hud = {{"Diameter", ExprKind::Length}}; opts["sides"] = 6; }
        else if (kind == "polye") { hud = {{"Edge length", ExprKind::Length}}; opts["sides"] = 6; }
        else if (kind == "arct" || kind == "arc3") hud = {{"Radius", ExprKind::Length}};
        else if (kind == "slotcc" || kind == "sloto" || kind == "slotcp") hud = {{"Length", ExprKind::Length}, {"Width", ExprKind::Length}};
        else if (kind == "ellipse") hud = {{"Major radius", ExprKind::Length}, {"Minor radius", ExprKind::Length}};
        else if (kind == "arcc") hud = {{"Radius", ExprKind::Length}};
        else if (kind == "conic") opts["rho"] = 0.5;
        else if (kind == "fillet") opts["r"] = 5.0;
        else if (kind == "chamfer") opts["d"] = 3.0;
        else if (kind == "offset") opts["d"] = 5.0;
        else if (kind == "cpattern") { opts["count"] = 6; opts["angle"] = 360.0; }
        else if (kind == "rpattern") { opts["nx"] = 3; opts["ny"] = 1; opts["dx"] = 20.0; opts["dy"] = 20.0; }
        else if (kind == "scale") opts["s"] = 2.0;
        else if (kind == "move") { opts["dx"] = 0.0; opts["dy"] = 0.0; opts["angle"] = 0.0; opts["copy"] = false; }
        if (!app.inSketch()) { Log::warn("Start a sketch first (Create Sketch)"); done = true; return; }
        // drawing tools: before the first click, typed values place the start point from the origin
        if (isDraw() && kind != "circlet2" && kind != "circlet3") { shapeHud = hud; hud = startHud(); hudIsStart = true; }
        // Sketch Dimension with curves / points already selected: dimension them right away
        if (kind == "dim") {
            std::vector<Sel> pre;
            for (auto& s : app.sel()) if (s.kind == PK::SkEnt || s.kind == PK::SkPt) pre.push_back(s);
            if (!pre.empty() && sketchQuickDim(app, pre)) { app.clearSelection(); }
        }
    }
    bool idle() override { return pts.empty() && dimRefs.empty(); }

    // ---- start point from the origin (X / Y distances become dimensions to the sketch origin point)
    std::vector<Hud> shapeHud;
    bool hudIsStart = false;
    struct { bool lx = false, ly = false, pending = false; P2 p; } startLock;
    // A = distance to the X axis (Y from origin), B = distance to the Y axis (X from origin): typed A then B
    static std::vector<Hud> startHud() { return {{"Y from origin", ExprKind::Length}, {"X from origin", ExprKind::Length}}; }
    // Tab order. Before the first click: A, B. After it: the size field along the mouse direction (a rectangle's width
    // when the mouse moves sideways, its height when it moves up / down), the other size fields, then A, B.
    std::vector<int> tabOrder() const {
        std::vector<int> o;
        if (!startFields) { for (int i = 0; i < (int)hud.size(); i++) o.push_back(i); return o; }
        int first = 0;
        if ((kind == "rect2" || kind == "rectc") && nShape >= 2 && pts.size() == 1 && curValid)
            first = std::fabs(cur.Y() - pts[0].Y()) > std::fabs(cur.X() - pts[0].X()) ? 1 : 0;
        o.push_back(first);
        for (int i = 0; i < nShape; i++) if (i != first) o.push_back(i);
        for (int i = nShape; i < (int)hud.size(); i++) o.push_back(i);
        return o;
    }
    int nextField(int i) const {
        auto o = tabOrder(); if (o.empty()) return 0;
        for (size_t k = 0; k < o.size(); k++) if (o[k] == i) return o[(k + 1) % o.size()];
        return o[0];
    }
    P2 originXY(App& app) const {
        SketchSession* s = app.sketch();
        if (s) if (const SkPt* o = s->data.pt(s->data.originPt)) return P2(o->x, o->y);
        return P2(0, 0);
    }
    // after the first click the start distances stay in the HUD behind the shape fields (Tab: size fields, then X / Y
    // from the origin), so every value of the shape can be typed in one go; editing them moves the first point
    bool startFields = false; int nShape = 0;
    void toShapeHud() {
        if (!hudIsStart) return;
        std::vector<Hud> st = hud;
        hud = shapeHud; nShape = (int)hud.size();
        for (auto& h : st) hud.push_back(h);
        startFields = true; hudIsStart = false; hudEdit = false; hudFocus = 0;
    }
    void dropStartFields() { if (startFields) { hud.resize(nShape); startFields = false; } }
    void toStartHud() {
        if (shapeHud.empty() && hud.empty()) return;
        dropStartFields();
        if (!hudIsStart) { shapeHud = hud; for (auto& h : shapeHud) h.locked = false; }
        hud = startHud(); hudIsStart = true; hudEdit = false; hudFocus = 0;
    }
    // drawing tools: the first click of a double-click may have placed a start point - that is dropped
    bool allowDblDim() override { return isDraw() ? pts.size() <= 1 : kind == "dim"; }
    void resetDraft(App& app) override { pts.clear(); ptIds.clear(); dimRefs.clear(); app.requestRedraw(); }

    int needed() const {
        static const std::map<std::string, int> n = {{"line", 2}, {"midline", 2}, {"rect2", 2}, {"rect3", 3}, {"rectc", 2}, {"ellipse", 3}, {"arc3", 3}, {"arcc", 3},
            {"arct", 2}, {"circle", 2}, {"circle2", 2}, {"circle3", 3}, {"circlet2", 1}, {"circlet3", 0}, {"polyc", 2}, {"polyi", 2}, {"polye", 3},
            {"slotcc", 3}, {"sloto", 3}, {"slotcp", 3}, {"conic", 3}, {"point", 1}, {"cpattern", 1}, {"scale", 1}};
        auto it = n.find(kind); return it == n.end() ? 999 : it->second;
    }
    bool isDraw() const { return needed() < 999 || kind == "splinefit" || kind == "splinectrl"; }

    // ---------------------------------------------------------- cursor
    void updateCursor(App& app, const ViewInput& in) {
        SketchSession* s = app.sketch(); if (!s) return;
        P2 q; if (!planePoint(app, in.mx, in.my, q)) { curValid = false; return; }
        double px = pxSize(app);
        curSnap = -1; hInf = vInf = false;
        if (in.hover.kind == PK::SkPt && s->data.pt(in.hover.sub)) { auto* p = s->data.pt(in.hover.sub); q = P2(p->x, p->y); curSnap = p->id; }
        else {
            int nearPt = s->data.findPointNear(q.X(), q.Y(), 9 * px);
            if (nearPt >= 0) { auto* p = s->data.pt(nearPt); q = P2(p->x, p->y); curSnap = nearPt; }
            // midpoint of hovered line
            if (curSnap < 0 && in.hover.kind == PK::SkEnt) if (const SkEnt* e = s->data.ent(in.hover.sub)) if (e->t == SkT::Line) {
                P2 a = s->data.P(e->p[0]), b = s->data.P(e->p[1]), m((a.X() + b.X()) / 2, (a.Y() + b.Y()) / 2);
                if (dist(m, q) < 9 * px) q = m;
            }
            if (!ImGui::GetIO().KeyAlt && !pts.empty() && curSnap < 0) {
                P2 l = pts.back();
                if (std::fabs(q.Y() - l.Y()) < 6 * px) { q.SetY(l.Y()); hInf = true; }
                else if (std::fabs(q.X() - l.X()) < 6 * px) { q.SetX(l.X()); vInf = true; }
            }
        }
        cur = q; curValid = true;
        applyLocks();
    }

    P2 originCache{0, 0};
    void applyLocks() {
        if (hudIsStart && pts.empty() && hud.size() >= 2) {
            // typed distances from the origin; positive values follow the cursor's side, a minus sign is literal
            P2 o = originCache;
            auto put = [&](double typed, double curv, double ov) { return typed < 0 ? ov + typed : ov + (curv >= ov ? 1 : -1) * typed; };
            if (hud[1].locked) cur.SetX(put(hud[1].val, cur.X(), o.X()));
            if (hud[0].locked) cur.SetY(put(hud[0].val, cur.Y(), o.Y()));
            return;
        }
        if (pts.empty() || hud.empty()) return;
        if (startFields && (int)hud.size() >= nShape + 2) {
            // X / Y from the origin typed after the first click: move the first point there
            P2 o = originCache, p0 = pts[0];
            auto put = [&](double typed, double cv, double ov) { return typed < 0 ? ov + typed : ov + (cv >= ov ? 1 : -1) * typed; };
            Hud &hy = hud[nShape], &hx = hud[nShape + 1];
            if (hx.locked) p0.SetX(put(hx.val, p0.X(), o.X()));
            if (hy.locked) p0.SetY(put(hy.val, p0.Y(), o.Y()));
            if (hx.locked || hy.locked) {
                if (dist(p0, pts[0]) > 1e-12) { pts[0] = p0; if (!ptIds.empty()) ptIds[0] = -1; }
                startLock.lx = hx.locked; startLock.ly = hy.locked; startLock.pending = true; startLock.p = pts[0];
            }
        }
        P2 a = pts.back();
        auto L = [&](int i) { return i < (int)hud.size() && hud[i].locked; };
        if (kind == "line" || kind == "midline") {
            double dx = cur.X() - a.X(), dy = cur.Y() - a.Y(), len = std::hypot(dx, dy), an = std::atan2(dy, dx);
            if (L(1)) an = hud[1].val * M_PI / 180;
            if (L(0)) len = hud[0].val / (kind == "midline" ? 2 : 1);
            else if (L(1)) len = dx * std::cos(an) + dy * std::sin(an);
            cur = add(a, len * std::cos(an), len * std::sin(an));
        } else if ((kind == "rect2") && pts.size() == 1) {
            double sx = cur.X() >= a.X() ? 1 : -1, sy = cur.Y() >= a.Y() ? 1 : -1;
            if (L(0)) cur.SetX(a.X() + sx * hud[0].val); if (L(1)) cur.SetY(a.Y() + sy * hud[1].val);
        } else if (kind == "rectc" && pts.size() == 1) {
            double sx = cur.X() >= a.X() ? 1 : -1, sy = cur.Y() >= a.Y() ? 1 : -1;
            if (L(0)) cur.SetX(a.X() + sx * hud[0].val / 2); if (L(1)) cur.SetY(a.Y() + sy * hud[1].val / 2);
        } else if (kind == "rect3" && pts.size() == 1 && L(0)) {
            double an = ang(a, cur); cur = add(a, hud[0].val * std::cos(an), hud[0].val * std::sin(an));
        } else if ((kind == "circle" || kind == "polyc" || kind == "polyi") && pts.size() == 1 && L(0)) {
            double an = ang(a, cur); cur = add(a, hud[0].val / 2 * std::cos(an), hud[0].val / 2 * std::sin(an));
        } else if (kind == "circle2" && pts.size() == 1 && L(0)) {
            double an = ang(a, cur); cur = add(a, hud[0].val * std::cos(an), hud[0].val * std::sin(an));
        } else if ((kind == "slotcc" || kind == "sloto" || kind == "slotcp") && pts.size() == 1 && L(0)) {
            double an = ang(a, cur), l = hud[0].val * (kind == "slotcp" ? 0.5 : 1);
            cur = add(a, l * std::cos(an), l * std::sin(an));
        } else if (kind == "ellipse" && pts.size() == 1 && L(0)) {
            double an = ang(a, cur); cur = add(a, hud[0].val * std::cos(an), hud[0].val * std::sin(an));
        } else if (kind == "arcc" && pts.size() == 1 && L(0)) {
            double an = ang(a, cur); cur = add(a, hud[0].val * std::cos(an), hud[0].val * std::sin(an));
        } else if (kind == "polye" && pts.size() == 1 && L(0)) {
            double an = ang(a, cur); cur = add(a, hud[0].val * std::cos(an), hud[0].val * std::sin(an));
        } else if (kind == "arct" && pts.size() == 1 && L(0) && hud[0].val > 1e-9) {
            // circle of the typed radius tangent at the start point, on the side of the cursor
            double nx = -arcTy, ny = arcTx, side = ((cur.X() - a.X()) * nx + (cur.Y() - a.Y()) * ny) >= 0 ? 1 : -1;
            P2 c = add(a, nx * side * hud[0].val, ny * side * hud[0].val);
            double an = ang(c, cur); cur = add(c, hud[0].val * std::cos(an), hud[0].val * std::sin(an));
        } else if (kind == "arc3" && pts.size() == 2 && L(0)) {
            // arc through both end points with the typed radius, bulging towards the cursor
            P2 p0 = pts[0], p1 = pts[1]; double hc = dist(p0, p1) / 2; if (hc < 1e-9) return;
            double r = std::max(hud[0].val, hc), k = std::sqrt(std::max(0.0, r * r - hc * hc));
            P2 m((p0.X() + p1.X()) / 2, (p0.Y() + p1.Y()) / 2);
            double ux = (p1.X() - p0.X()) / (2 * hc), uy = (p1.Y() - p0.Y()) / (2 * hc), nx = -uy, ny = ux;
            double side = ((cur.X() - m.X()) * nx + (cur.Y() - m.Y()) * ny) >= 0 ? 1 : -1;
            P2 c = add(m, -nx * side * k, -ny * side * k);
            cur = add(c, nx * side * r, ny * side * r);
        }
    }
    double arcTx = 1, arcTy = 0;   // tangent direction at the start of a tangent arc (set by build)

    void liveHud() {
        if (hudIsStart && pts.empty() && curValid && hud.size() >= 2) {
            if (!hud[0].locked) hud[0].val = std::fabs(cur.Y() - originCache.Y());
            if (!hud[1].locked) hud[1].val = std::fabs(cur.X() - originCache.X());
            return;
        }
        if (pts.empty() || !curValid) return;
        if (startFields && (int)hud.size() >= nShape + 2) {
            if (!hud[nShape].locked) hud[nShape].val = std::fabs(pts[0].Y() - originCache.Y());
            if (!hud[nShape + 1].locked) hud[nShape + 1].val = std::fabs(pts[0].X() - originCache.X());
        }
        P2 a = pts.back();
        auto set = [&](int i, double v) { if (i < (int)hud.size() && !hud[i].locked) hud[i].val = v; };
        if (kind == "line") { set(0, dist(a, cur)); set(1, ang(a, cur) * 180 / M_PI); }
        else if (kind == "midline") { set(0, 2 * dist(a, cur)); set(1, ang(a, cur) * 180 / M_PI); }
        else if (kind == "rect2") { set(0, std::fabs(cur.X() - a.X())); set(1, std::fabs(cur.Y() - a.Y())); }
        else if (kind == "rectc") { set(0, 2 * std::fabs(cur.X() - a.X())); set(1, 2 * std::fabs(cur.Y() - a.Y())); }
        else if (kind == "rect3") { if (pts.size() == 1) set(0, dist(a, cur)); else { set(0, dist(pts[0], pts[1])); } }
        else if (kind == "circle" || kind == "polyc" || kind == "polyi") set(0, 2 * dist(a, cur));
        else if (kind == "circle2") set(0, dist(a, cur));
        else if (kind == "slotcc" || kind == "sloto") { if (pts.size() == 1) set(0, dist(a, cur)); }
        else if (kind == "slotcp") { if (pts.size() == 1) set(0, 2 * dist(a, cur)); }
        else if (kind == "ellipse") { if (pts.size() == 1) set(0, dist(a, cur)); }
        else if (kind == "arcc") { if (pts.size() == 1) set(0, dist(a, cur)); }
        else if (kind == "polye") { if (pts.size() == 1) set(0, dist(a, cur)); }
        else if (kind == "arct" && pts.size() == 1) {
            double nx = -arcTy, ny = arcTx, ex = cur.X() - a.X(), ey = cur.Y() - a.Y(), den = 2 * (ex * nx + ey * ny);
            if (std::fabs(den) > 1e-9) set(0, std::fabs((ex * ex + ey * ey) / den));
        }
        else if (kind == "arc3" && pts.size() == 2) { P2 c; double r; if (circle3(pts[0], pts[1], cur, c, r)) set(0, r); }
    }

    // ---------------------------------------------------------- geometry builder
    // builds draft entities from points P (clicked + cursor); returns false if degenerate
    bool build(App& app, SketchData& d, const std::vector<P2>& P, bool final) {
        d = SketchData();
        SketchSession* s = app.sketch();
        auto pt = [&](P2 p) { return d.addPt(p.X(), p.Y()); };
        size_t n = P.size();
        if (kind == "line" && n >= 2) {
            if (dist(P[0], P[1]) < 1e-9) return false;
            int l = d.addLine(pt(P[0]), pt(P[1]));
            if (std::fabs(P[0].Y() - P[1].Y()) < 1e-9) d.addCon("horizontal", {l});
            else if (std::fabs(P[0].X() - P[1].X()) < 1e-9) d.addCon("vertical", {l});
            if (final && hud.size() > 0 && hud[0].locked) d.addCon("length", {l}, hud[0].val);
            return true;
        }
        if (kind == "midline" && n >= 2) {
            P2 a(2 * P[0].X() - P[1].X(), 2 * P[0].Y() - P[1].Y());
            if (dist(a, P[1]) < 1e-9) return false;
            int l = d.addLine(pt(a), pt(P[1])); int m = pt(P[0]); d.addPoint(m); d.addCon("midpoint", {m, l});
            if (std::fabs(a.Y() - P[1].Y()) < 1e-9) d.addCon("horizontal", {l}); else if (std::fabs(a.X() - P[1].X()) < 1e-9) d.addCon("vertical", {l});
            return true;
        }
        if ((kind == "rect2" || kind == "rectc") && n >= 2) {
            P2 a = P[0], b = P[1];
            if (kind == "rectc") a = P2(2 * P[0].X() - P[1].X(), 2 * P[0].Y() - P[1].Y());
            if (std::fabs(a.X() - b.X()) < 1e-9 || std::fabs(a.Y() - b.Y()) < 1e-9) return false;
            int p0 = pt(a), p1 = pt(P2(b.X(), a.Y())), p2 = pt(b), p3 = pt(P2(a.X(), b.Y()));
            int l0 = d.addLine(p0, p1), l1 = d.addLine(p1, p2), l2 = d.addLine(p2, p3), l3 = d.addLine(p3, p0);
            d.addCon("horizontal", {l0}); d.addCon("horizontal", {l2}); d.addCon("vertical", {l1}); d.addCon("vertical", {l3});
            if (final && hud[0].locked) d.addCon("length", {l0}, hud[0].val);
            if (final && hud[1].locked) d.addCon("length", {l1}, hud[1].val);
            if (kind == "rectc") { int c = pt(P[0]); d.addPoint(c); int dg = d.addLine(p0, p2, true); d.addCon("midpoint", {c, dg}); }
            return true;
        }
        if (kind == "rect3") {
            if (n == 2) { if (dist(P[0], P[1]) < 1e-9) return false; d.addLine(pt(P[0]), pt(P[1])); return true; }
            if (n >= 3) {
                double ux = P[1].X() - P[0].X(), uy = P[1].Y() - P[0].Y(), L = std::hypot(ux, uy); if (L < 1e-9) return false;
                double nx = -uy / L, ny = ux / L, h = (P[2].X() - P[1].X()) * nx + (P[2].Y() - P[1].Y()) * ny;
                if (hud.size() > 1 && hud[1].locked) h = (h >= 0 ? 1 : -1) * hud[1].val;
                if (!hud[1].locked) hud[1].val = std::fabs(h);
                if (std::fabs(h) < 1e-9) return false;
                int p0 = pt(P[0]), p1 = pt(P[1]), p2 = pt(add(P[1], nx * h, ny * h)), p3 = pt(add(P[0], nx * h, ny * h));
                int l0 = d.addLine(p0, p1), l1 = d.addLine(p1, p2), l2 = d.addLine(p2, p3), l3 = d.addLine(p3, p0);
                d.addCon("perpendicular", {l0, l1}); d.addCon("parallel", {l0, l2}); d.addCon("parallel", {l1, l3});
                if (final && hud[0].locked) d.addCon("length", {l0}, hud[0].val);
                if (final && hud[1].locked) d.addCon("length", {l1}, hud[1].val);
                return true;
            }
        }
        if (kind == "circle" && n >= 2) {
            double r = dist(P[0], P[1]); if (r < 1e-9) return false;
            int c = d.addCircle(pt(P[0]), r); if (final && hud[0].locked) d.addCon("diameter", {c}, hud[0].val); return true;
        }
        if (kind == "circle2" && n >= 2) {
            double r = dist(P[0], P[1]) / 2; if (r < 1e-9) return false;
            d.addCircle(pt(P2((P[0].X() + P[1].X()) / 2, (P[0].Y() + P[1].Y()) / 2)), r); return true;
        }
        if (kind == "circle3") {
            if (n == 2) { d.addLine(pt(P[0]), pt(P[1]), true); return true; }
            if (n >= 3) { P2 c; double r; if (!circle3(P[0], P[1], P[2], c, r)) return false; d.addCircle(pt(c), r); return true; }
        }
        if (kind == "arc3") {
            if (n == 2) { d.addLine(pt(P[0]), pt(P[1]), true); return true; }
            if (n >= 3) {
                P2 c; double r; if (!circle3(P[0], P[1], P[2], c, r)) return false;
                // CCW from start to end must pass the third point
                double a0 = ang(c, P[0]), a1 = ang(c, P[1]), am = ang(c, P[2]);
                bool ccw = norm2pi(am - a0) < norm2pi(a1 - a0);
                int cc = pt(c), s0 = pt(P[0]), s1 = pt(P[1]);
                int arc = ccw ? d.addArc(cc, s0, s1) : d.addArc(cc, s1, s0);
                if (final && hud.size() && hud[0].locked) d.addCon("radius", {arc}, r);
                return true;
            }
        }
        if (kind == "arcc") {
            if (n == 2) { d.addLine(pt(P[0]), pt(P[1]), true); return true; }
            if (n >= 3) {
                double r = dist(P[0], P[1]); if (r < 1e-9) return false;
                double a1 = ang(P[0], P[2]);
                P2 e = add(P[0], r * std::cos(a1), r * std::sin(a1));
                d.addArc(pt(P[0]), pt(P[1]), pt(e)); return true;
            }
        }
        if (kind == "arct" && n >= 2) {
            // tangent to the line ending at the first point (if any)
            P2 s0 = P[0], e = P[1]; double tx = 1, ty = 0; int lineId = -1;
            if (!ptIds.empty() && ptIds[0] >= 0 && s) for (auto& en : s->data.ents) if (en.t == SkT::Line && (en.p[0] == ptIds[0] || en.p[1] == ptIds[0])) {
                P2 other = s->data.P(en.p[0] == ptIds[0] ? en.p[1] : en.p[0]); double L = dist(other, s0); if (L < 1e-9) continue;
                tx = (s0.X() - other.X()) / L; ty = (s0.Y() - other.Y()) / L; lineId = en.id; break;
            }
            double nx = -ty, ny = tx, ex = e.X() - s0.X(), ey = e.Y() - s0.Y(), den = 2 * (ex * nx + ey * ny);
            if (std::fabs(den) < 1e-9) { d.addLine(pt(s0), pt(e)); return true; }
            double r = (ex * ex + ey * ey) / den;
            P2 c = add(s0, nx * r, ny * r);
            int cc = pt(c), a = pt(s0), b = pt(e);
            int arc = r > 0 ? d.addArc(cc, a, b) : d.addArc(cc, b, a);
            if (final && lineId >= 0) { d.addCon("tangent", {lineId, arc}); }
            if (final && hud.size() && hud[0].locked) d.addCon("radius", {arc}, hud[0].val);
            arcTx = tx; arcTy = ty;
            return true;
        }
        if (kind == "ellipse") {
            if (n == 2) { d.addLine(pt(P[0]), pt(P[1]), true); return true; }
            if (n >= 3) {
                double R = dist(P[0], P[1]); if (R < 1e-9) return false;
                double ux = (P[1].X() - P[0].X()) / R, uy = (P[1].Y() - P[0].Y()) / R;
                double r = std::fabs(-(P[2].X() - P[0].X()) * uy + (P[2].Y() - P[0].Y()) * ux);
                if (hud.size() > 1) { if (hud[1].locked) r = hud[1].val; else hud[1].val = r; }
                if (r < 1e-9) return false;
                d.addEllipse(pt(P[0]), pt(P[1]), r); return true;
            }
        }
        if ((kind == "polyc" || kind == "polyi") && n >= 2) {
            int sides = std::max(3, jget(opts, "sides", 6));
            double rq = dist(P[0], P[1]); if (rq < 1e-9) return false;
            double R = kind == "polyi" ? rq : rq / std::cos(M_PI / sides), a0 = ang(P[0], P[1]) + (kind == "polyc" ? M_PI / sides : 0);
            std::vector<int> v; for (int i = 0; i < sides; i++) v.push_back(pt(add(P[0], R * std::cos(a0 + 2 * M_PI * i / sides), R * std::sin(a0 + 2 * M_PI * i / sides))));
            std::vector<int> ls; for (int i = 0; i < sides; i++) ls.push_back(d.addLine(v[i], v[(i + 1) % sides]));
            for (int i = 1; i < sides; i++) d.addCon("equal", {ls[0], ls[i]});
            int c = pt(P[0]); int cc = d.addCircle(c, rq, true);
            for (int i = 0; i < sides; i++) { if (kind == "polyi") d.addCon("onCurve", {v[i], cc}); }
            if (final && hud[0].locked) d.addCon("diameter", {cc}, hud[0].val);
            return true;
        }
        if (kind == "polye") {
            if (n == 2) { if (dist(P[0], P[1]) < 1e-9) return false; d.addLine(pt(P[0]), pt(P[1])); return true; }
            if (n >= 3) {
                int sides = std::max(3, jget(opts, "sides", 6));
                double ux = P[1].X() - P[0].X(), uy = P[1].Y() - P[0].Y(), L = std::hypot(ux, uy); if (L < 1e-9) return false;
                double side = (-(P[2].X() - P[0].X()) * uy + (P[2].Y() - P[0].Y()) * ux) >= 0 ? 1 : -1;
                double ext = 2 * M_PI / sides * side;
                std::vector<P2> v = {P[0], P[1]};
                double a = std::atan2(uy, ux);
                for (int i = 2; i < sides; i++) { a += ext; v.push_back(add(v.back(), L * std::cos(a), L * std::sin(a))); }
                std::vector<int> ids; for (auto& q : v) ids.push_back(pt(q));
                std::vector<int> ls; for (int i = 0; i < sides; i++) ls.push_back(d.addLine(ids[i], ids[(i + 1) % sides]));
                for (int i = 1; i < sides; i++) d.addCon("equal", {ls[0], ls[i]});
                if (final && hud.size() && hud[0].locked) d.addCon("length", {ls[0]}, hud[0].val);
                return true;
            }
        }
        if ((kind == "slotcc" || kind == "sloto" || kind == "slotcp")) {
            if (n == 2) { d.addLine(pt(P[0]), pt(P[1]), true); return true; }
            if (n >= 3) {
                P2 c1 = P[0], c2 = P[1];
                if (kind == "slotcp") c1 = P2(2 * P[0].X() - P[1].X(), 2 * P[0].Y() - P[1].Y());
                double L = dist(c1, c2); if (L < 1e-9) return false;
                double ux = (c2.X() - c1.X()) / L, uy = (c2.Y() - c1.Y()) / L;
                double r = std::fabs(-(P[2].X() - P[1].X()) * uy + (P[2].Y() - P[1].Y()) * ux);
                if (hud.size() > 1) { if (hud[1].locked) r = hud[1].val / 2; else hud[1].val = 2 * r; }
                if (kind == "sloto") { if (L <= 2 * r) return false; c1 = add(c1, ux * r, uy * r); c2 = add(c2, -ux * r, -uy * r); }
                if (r < 1e-9) return false;
                double nx = -uy * r, ny = ux * r;
                int k1 = pt(c1), k2 = pt(c2), a1 = pt(add(c1, nx, ny)), b1 = pt(add(c2, nx, ny)), a2 = pt(add(c1, -nx, -ny)), b2 = pt(add(c2, -nx, -ny));
                int l1 = d.addLine(a2, b2), arc2 = d.addArc(k2, b2, b1), l2 = d.addLine(b1, a1), arc1 = d.addArc(k1, a1, a2);
                d.addCon("tangent", {l1, arc2}); d.addCon("tangent", {l2, arc2}); d.addCon("tangent", {l2, arc1}); d.addCon("tangent", {l1, arc1}); d.addCon("equal", {arc1, arc2});
                int axis = d.addLine(k1, k2, true);
                if (final && hud.size() > 1 && hud[1].locked) d.addCon("radius", {arc1}, hud[1].val / 2);
                if (final && hud.size() && hud[0].locked && kind != "sloto") d.addCon("length", {axis}, L);
                return true;
            }
        }
        if ((kind == "splinefit" || kind == "splinectrl") && n >= 2) {
            std::vector<int> ids; for (auto& q : P) ids.push_back(pt(q));
            d.addSpline(ids, kind == "splinectrl");
            if (kind == "splinectrl") for (size_t i = 1; i < ids.size(); i++) d.addLine(ids[i - 1], ids[i], true);
            return true;
        }
        if (kind == "conic") {
            if (n == 2) { d.addLine(pt(P[0]), pt(P[1]), true); return true; }
            if (n >= 3) { d.addConic(pt(P[0]), pt(P[1]), pt(P[2]), std::max(0.05, std::min(0.95, jget(opts, "rho", 0.5)))); return true; }
        }
        if (kind == "point" && n >= 1) { d.addPoint(pt(P[0])); return true; }
        return false;
    }

    void commit(App& app, std::vector<P2> P, std::vector<int> ids) {
        SketchSession* s = app.sketch(); if (!s) return;
        SketchData d;
        if (!build(app, d, P, true)) return;
        app.sketchCheckpoint();
        std::vector<std::pair<P2, int>> snaps;
        for (size_t i = 0; i < P.size() && i < ids.size(); i++) snaps.push_back({P[i], ids[i]});
        auto m = mergeDraft(s->data, d, snaps);
        // locked dims solve exactly
        bool hasDims = false; for (auto& c : d.cons) if (c.isDim()) hasDims = true;
        if (startLock.pending && s->data.pt(s->data.originPt)) {
            int pid = s->data.findPointNear(startLock.p.X(), startLock.p.Y(), 1e-7, s->data.originPt);
            if (pid >= 0) {
                const SkPt* o = s->data.pt(s->data.originPt); const SkPt* q = s->data.pt(pid);
                P2 at(q->x, q->y);
                if (startLock.lx) placeThrough(s->data, s->data.addCon("hdistance", {s->data.originPt, pid}, q->x - o->x), at);
                if (startLock.ly) placeThrough(s->data, s->data.addCon("vdistance", {s->data.originPt, pid}, q->y - o->y), at);
                hasDims = true;
            }
            startLock.pending = false;
        }
        if (hasDims) s->data.solve();
        app.sketchChanged();
        for (auto& h : hud) h.locked = false;
        (void)m;
    }

    // ---------------------------------------------------------- input
    void onMove(App& app, const ViewInput& in) override { originCache = originXY(app); updateCursor(app, in); liveHud(); }

    bool onClick(App& app, const ViewInput& in) override {
        SketchSession* s = app.sketch(); if (!s) return true;
        if (!isDraw()) return clickModify(app, in);
        updateCursor(app, in);
        if (!curValid) return true;
        if (kind == "circlet2" || kind == "circlet3") return clickTangentCircle(app, in);
        place(app);
        return true;
    }

    void place(App& app) {
        SketchSession* s = app.sketch(); if (!s) return;
        if (hudIsStart && pts.empty()) {
            originCache = originXY(app);
            applyLocks();
            startLock.ly = hud.size() > 0 && hud[0].locked; startLock.lx = hud.size() > 1 && hud[1].locked;
            startLock.pending = startLock.lx || startLock.ly; startLock.p = cur;
            toShapeHud();
            for (int i = 0; i < nShape && i < (int)hud.size(); i++) hud[i].locked = false;
        }
        pts.push_back(cur); ptIds.push_back(curSnap);
        if (kind == "line") {
            if (pts.size() >= 2) {
                bool closes = ptIds.size() >= 2 && ptIds.back() >= 0 && chainStart >= 0 && ptIds.back() == chainStart;
                commit(app, {pts[0], pts[1]}, {ptIds[0], ptIds[1]});
                int endId = s->data.findPointNear(pts[1].X(), pts[1].Y(), 1e-9);
                if (chainStart < 0) chainStart = s->data.findPointNear(pts[0].X(), pts[0].Y(), 1e-9);
                if (closes) { pts.clear(); ptIds.clear(); chainStart = -1; toStartHud(); return; }
                pts = {pts[1]}; ptIds = {endId};
                dropStartFields();   // the chain goes on from a committed point
            } else chainStart = curSnap;
            return;
        }
        if (kind == "splinefit" || kind == "splinectrl") return;
        if ((int)pts.size() >= needed()) {
            commit(app, pts, ptIds);
            pts.clear(); ptIds.clear();
            toStartHud();
        }
    }
    int chainStart = -1;

    bool onKey(App& app, ImGuiKey k) override {
        if (k == ImGuiKey_Enter || k == ImGuiKey_KeypadEnter) {
            if ((kind == "splinefit" || kind == "splinectrl") && pts.size() >= 2) { commit(app, pts, ptIds); pts.clear(); ptIds.clear(); return true; }
            if (kind == "line") { pts.clear(); ptIds.clear(); chainStart = -1; toStartHud(); return true; }
            return false;
        }
        if (hud.empty() || (pts.empty() && !hudIsStart)) return false;
        bool digit = (k >= ImGuiKey_0 && k <= ImGuiKey_9) || (k >= ImGuiKey_Keypad0 && k <= ImGuiKey_Keypad9) || k == ImGuiKey_Period || k == ImGuiKey_Minus || k == ImGuiKey_KeypadDecimal;
        if (digit && hudEdit) {   // typed before the field became active: keep the characters
            char c = k == ImGuiKey_Period || k == ImGuiKey_KeypadDecimal ? '.' : k == ImGuiKey_Minus ? '-' : (char)('0' + ((k >= ImGuiKey_Keypad0) ? (k - ImGuiKey_Keypad0) : (k - ImGuiKey_0)));
            Hud& h = hud[hudFocus];
            if (freshFocus) { h.buf[0] = c; h.buf[1] = 0; freshFocus = false; }   // tabbed here, field not active yet: replace like a selection
            else { size_t n = strlen(h.buf); if (n + 1 < sizeof h.buf) { h.buf[n] = c; h.buf[n + 1] = 0; } }
            double v; if (Expr::eval(h.buf, h.kind, v)) { h.val = v; h.locked = true; }
            caretToEnd = true; focusPending = true;
            return true;
        }
        if (k == ImGuiKey_Tab || digit) {
            int f0 = tabOrder().empty() ? 0 : tabOrder()[0];
            hudEdit = true; hudFocus = f0; hudStartChar = digit; focusPending = true;
            if (digit) {
                char c = k == ImGuiKey_Period || k == ImGuiKey_KeypadDecimal ? '.' : k == ImGuiKey_Minus ? '-' : (char)('0' + ((k >= ImGuiKey_Keypad0) ? (k - ImGuiKey_Keypad0) : (k - ImGuiKey_0)));
                firstChar = c;
            }
            for (auto& h : hud) snprintf(h.buf, sizeof h.buf, "%s", h.kind == ExprKind::Angle ? strf("%.2f", h.val).c_str() : fmtLen(h.val, false).c_str());
            if (digit) { Hud& h0 = hud[f0]; snprintf(h0.buf, sizeof h0.buf, "%c", firstChar); double v; if (Expr::eval(h0.buf, h0.kind, v)) { h0.val = v; h0.locked = true; } caretToEnd = true; }
            return true;
        }
        return false;
    }

    // ---------------------------------------------------------- HUD + overlay
    void drawHud(App& app) {
        if (hud.empty() || (pts.empty() && !hudIsStart) || !curValid) return;
        ImVec2 m = ImGui::GetIO().MousePos;
        // the HUD sits on the cursor's far side from the first point, so it does not cover the live dimensions
        ImVec2 piv(0, 0);
        if (!pts.empty()) if (SketchSession* ss = app.sketch()) {
            gp_Pnt w = toWorld(ss->plane, pts[0].X(), pts[0].Y()); ImVec2 a;
            if (app.toScreen(V3(w.X(), w.Y(), w.Z()), a)) { piv.x = m.x < a.x ? 1.f : 0.f; piv.y = m.y < a.y ? 1.f : 0.f; }
        }
        ImGui::SetNextWindowPos(ImVec2(m.x + (piv.x > 0 ? -22.f : 22.f), m.y + (piv.y > 0 ? -18.f : 18.f)), ImGuiCond_Always, piv);
        ImGui::SetNextWindowBgAlpha(0.92f);
        ImGuiWindowFlags fl = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoDocking;
        if (!hudEdit) fl |= ImGuiWindowFlags_NoInputs;
        ImGui::Begin("##hud", nullptr, fl);
        bool commitNow = false, edited = false;
        // Tab moves focus one frame late: characters typed in between go to the next field, not the old one
        if (hudEdit && freshFocus && hudFocus < (int)hud.size()) {
            ImGuiIO& io = ImGui::GetIO();
            if (io.InputQueueCharacters.Size > 0) {
                Hud& h = hud[hudFocus];
                if (!stolen) h.buf[0] = 0;
                for (ImWchar ch : io.InputQueueCharacters) { size_t n = strlen(h.buf); if (ch >= 32 && ch < 127 && n + 1 < sizeof h.buf) { h.buf[n] = (char)ch; h.buf[n + 1] = 0; } }
                io.InputQueueCharacters.resize(0);
                stolen = true; caretToEnd = true;
                double v; if (Expr::eval(h.buf, h.kind, v)) { h.val = v; h.locked = true; }
            }
        }
        for (int i = 0; i < (int)hud.size(); i++) {
            Hud& h = hud[i];
            ImGui::PushID(i);
            ImGui::TextDisabled("%s", h.label.c_str()); ImGui::SameLine(90 * S().uiScale);
            if (hudEdit) {
                if (i == hudFocus && focusPending) {
                    ImGui::SetKeyboardFocusHere();
                    focusPending = false;
                }
                ImGui::SetNextItemWidth(90 * S().uiScale);
                struct CbData { bool tab = false; bool* caret = nullptr; };
                CbData cbd; cbd.caret = &caretToEnd;
                auto cb = [](ImGuiInputTextCallbackData* d) -> int {
                    if (d->EventFlag == ImGuiInputTextFlags_CallbackCompletion) ((CbData*)d->UserData)->tab = true;
                    if (d->EventFlag == ImGuiInputTextFlags_CallbackAlways && *((CbData*)d->UserData)->caret) { d->ClearSelection(); d->CursorPos = d->BufTextLen; *((CbData*)d->UserData)->caret = false; }
                    return 0; };
                bool enter = ImGui::InputText("##h", h.buf, sizeof h.buf, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackCompletion | ImGuiInputTextFlags_CallbackAlways, cb, &cbd);
                bool tab = cbd.tab;
                if (ImGui::IsItemEdited()) { double v; if (Expr::eval(h.buf, h.kind, v)) { h.val = v; h.locked = true; edited = true; } }
                if (tab) { hudFocus = nextField(hudFocus); focusPending = true; freshFocus = true; stolen = false; }
                if (i == hudFocus && ImGui::IsItemActive() && !focusPending) freshFocus = false;
                if (enter) commitNow = true;
                if (ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape)) hudEdit = false;
                if (ImGui::IsItemActive()) hudFocus = std::max(hudFocus, -1);
            } else {
                std::string v = h.kind == ExprKind::Angle ? strf("%.2f deg", h.val) : fmtLen(h.val);
                ImGui::TextColored(h.locked ? ui::colv("accent") : ui::colv("text"), "%s", v.c_str());
            }
            ImGui::PopID();
        }
        if (!hudEdit) ImGui::TextDisabled("type a value or Tab");
        ImGui::End();
        if (edited) { applyLocks(); app.requestRedraw(); }   // the preview follows typed values without moving the mouse
        if (commitNow) {
            hudEdit = false;
            applyLocks();
            place(app);
        }
    }

    // ---- live dimensions while drawing: each HUD value is shown where it measures - dashed extension / path lines and an
    // arrowed dimension line with the value. The field being typed is in the accent colour, typed (locked) values are
    // bright, the others dim.
    void liveDims(App& app, ImDrawList* dl) {
        SketchSession* s = app.sketch(); if (!s || !curValid || hud.empty()) return;
        float sc = S().uiScale;
        auto S2 = [&](P2 p, ImVec2& o) { gp_Pnt w = toWorld(s->plane, p.X(), p.Y()); return app.toScreen(V3(w.X(), w.Y(), w.Z()), o); };
        auto colFor = [&](int idx) {
            if (idx < 0 || idx >= (int)hud.size()) return ui::col("textDim");
            if (hudEdit && hudFocus == idx) return ui::col("accent");
            return hud[idx].locked ? ui::col("text") : ui::col("textDim");
        };
        auto dashed = [&](ImVec2 a, ImVec2 b, ImU32 c) {
            float dx = b.x - a.x, dy = b.y - a.y, L = std::sqrt(dx * dx + dy * dy); if (L < 1) return;
            float on = 5 * sc, off = 4 * sc;
            for (float t = 0; t < L; t += on + off) {
                float t1 = std::min(L, t + on);
                dl->AddLine(ImVec2(a.x + dx * t / L, a.y + dy * t / L), ImVec2(a.x + dx * t1 / L, a.y + dy * t1 / L), c, 1.2f);
            }
        };
        auto arrowLine = [&](ImVec2 a, ImVec2 b, ImU32 c) {
            float dx = b.x - a.x, dy = b.y - a.y, L = std::sqrt(dx * dx + dy * dy); if (L < 2) return;
            float ux = dx / L, uy = dy / L, al = std::min(8.f * sc, L * 0.4f), aw = al * 0.45f;
            dl->AddLine(a, b, c, 1.4f);
            auto head = [&](ImVec2 tip, float sx, float sy) {
                ImVec2 bb(tip.x + sx * al, tip.y + sy * al);
                dl->AddTriangleFilled(tip, ImVec2(bb.x - sy * aw, bb.y + sx * aw), ImVec2(bb.x + sy * aw, bb.y - sx * aw), c);
            };
            head(a, ux, uy); head(b, -ux, -uy);
        };
        auto label = [&](ImVec2 at, const std::string& t, ImU32 c) {
            ImVec2 ts = ImGui::CalcTextSize(t.c_str());
            ImVec2 a(at.x - ts.x / 2 - 3, at.y - ts.y / 2 - 1), b(at.x + ts.x / 2 + 3, at.y + ts.y / 2 + 1);
            dl->AddRectFilled(a, b, ui::col("panel", 0.85f));
            dl->AddText(ImVec2(at.x - ts.x / 2, at.y - ts.y / 2), c, t.c_str());
        };
        // dimension of the segment p-q (sketch coords), drawn offset by `off` pixels to the side `side` (+1 / -1)
        auto dim = [&](P2 p, P2 q, int idx, const std::string& tag, double value, float off, ImVec2 dir) {
            ImVec2 a, b; if (!S2(p, a) || !S2(q, b)) return;
            ImU32 c = colFor(idx);
            ImVec2 a2(a.x + dir.x * off, a.y + dir.y * off), b2(b.x + dir.x * off, b.y + dir.y * off);
            if (off != 0) { dashed(a, a2, c); dashed(b, b2, c); }
            arrowLine(a2, b2, c);
            std::string t = tag + " " + fmtLen(value);
            ImVec2 mid((a2.x + b2.x) / 2, (a2.y + b2.y) / 2);
            // labels of upright dimensions sit beside the line (outside), so short X / Y pairs do not overlap
            if (std::fabs(b2.y - a2.y) > std::fabs(b2.x - a2.x) && (dir.x != 0 || dir.y != 0)) {
                float half = ImGui::CalcTextSize(t.c_str()).x / 2 + 6 * sc;
                mid.x += (dir.x >= 0 ? 1 : -1) * half;
            }
            label(mid, t, c);
        };
        // perpendicular (screen) of p->q, pointing away from `away`
        auto awayDir = [&](P2 p, P2 q, P2 away) {
            ImVec2 a, b, w; if (!S2(p, a) || !S2(q, b) || !S2(away, w)) return ImVec2(0, 0);
            float dx = b.x - a.x, dy = b.y - a.y, L = std::sqrt(dx * dx + dy * dy); if (L < 1e-3) return ImVec2(0, 0);
            ImVec2 n(-dy / L, dx / L);
            float m = (w.x - (a.x + b.x) / 2) * n.x + (w.y - (a.y + b.y) / 2) * n.y;
            return m > 0 ? ImVec2(-n.x, -n.y) : n;
        };
        float gap = 16 * sc;
        P2 o = originCache;
        // A / B: distances of the first point (the cursor before the first click) to the X and Y axes
        int iy = -1, ix = -1; P2 p0 = cur;
        if (hudIsStart && pts.empty() && hud.size() >= 2) { iy = 0; ix = 1; }
        else if (startFields && (int)hud.size() >= nShape + 2 && !pts.empty()) { iy = nShape; ix = nShape + 1; p0 = pts[0]; }
        if (iy >= 0) {
            P2 inside = pts.empty() ? P2(p0.X() + 1, p0.Y() + 1) : cur;   // keep the dimensions off the shape
            P2 fy(p0.X(), o.Y()), fx(o.X(), p0.Y());
            if (std::fabs(p0.Y() - o.Y()) > 1e-9) {   // A: vertical, down / up to the X axis
                ImVec2 d = awayDir(p0, fy, inside); dim(p0, fy, iy, "Y", std::fabs(p0.Y() - o.Y()), gap, d);
            }
            if (std::fabs(p0.X() - o.X()) > 1e-9) {   // B: horizontal, across to the Y axis
                ImVec2 d = awayDir(p0, fx, inside); dim(p0, fx, ix, "X", std::fabs(p0.X() - o.X()), gap, d);
            }
        }
        if (pts.size() != 1) return;
        P2 a = pts[0], q = cur;
        if (kind == "rect2" || kind == "rectc") {
            double x0 = kind == "rectc" ? 2 * a.X() - q.X() : a.X(), y0 = kind == "rectc" ? 2 * a.Y() - q.Y() : a.Y();
            P2 c0(x0, q.Y()), c1(q.X(), q.Y()), c2(q.X(), y0);
            // C: width on the far edge, D: height on the far side
            dim(c0, c1, 0, "W", std::fabs(q.X() - x0), gap, awayDir(c0, c1, P2(x0, y0)));
            dim(c1, c2, 1, "H", std::fabs(q.Y() - y0), gap, awayDir(c1, c2, P2(x0, y0)));
        } else if (kind == "circle" || kind == "polyc" || kind == "polyi") {
            double r = dist(a, q); if (r < 1e-9) return;
            P2 b(2 * a.X() - q.X(), 2 * a.Y() - q.Y());
            dim(b, q, 0, kind == "circle" ? "D" : "D", 2 * r, 0, ImVec2(0, 0));
        } else if (kind == "line") {
            if (dist(a, q) < 1e-9) return;
            P2 side(a.X() - (q.Y() - a.Y()), a.Y() + (q.X() - a.X()));
            dim(a, q, 0, "L", dist(a, q), gap, awayDir(a, q, side));
        }
    }

    void overlay(App& app, ImDrawList* dl, DrawCtx& ctx) override {
        SketchSession* s = app.sketch(); if (!s) return;
        Col acc = S().pal().get("accent"), sk = S().pal().get("sketch");
        auto W = [&](P2 p) { gp_Pnt w = toWorld(s->plane, p.X(), p.Y()); return V3(w.X(), w.Y(), w.Z()); };
        if (isDraw() && curValid && !pts.empty()) {
            std::vector<P2> P = pts; P.push_back(cur);
            if (build(app, draft, P, false)) {
                for (auto& e : draft.ents) {
                    auto t = draft.tess(e, 72);
                    for (size_t i = 1; i < t.size(); i++) ctx.lines.push_back({W(t[i - 1]), W(t[i]), e.cons ? S().pal().get("construction") : acc, 2});
                }
                for (auto& p : draft.pts) ctx.points.push_back({W(P2(p.x, p.y)), acc, 6});
            }
        }
        if (isDraw() && curValid) liveDims(app, dl);
        if (isDraw() && curValid) {
            ctx.points.push_back({W(cur), curSnap >= 0 ? S().pal().get("hover") : acc, curSnap >= 0 ? 11.f : 7.f});
            ImVec2 sc; if (app.toScreen(W(cur), sc)) {
                if (hInf) dl->AddText(ImVec2(sc.x + 10, sc.y - 22), ui::col("accent"), "H");
                if (vInf) dl->AddText(ImVec2(sc.x + 10, sc.y - 22), ui::col("accent"), "V");
            }
        }
        // modify-tool hover feedback
        if (kind == "trim" || kind == "extend" || kind == "break") (void)sk;
        // two-point dimension preview: horizontal / vertical / aligned by cursor position
        if (kind == "dim" && curValid) {
            std::string t = twoPointType(s->data, cur);
            if (!t.empty()) {
                P2 a = s->data.P(dimRefs[0].sub), b = s->data.P(dimRefs[1].sub);
                P2 a2 = a, b2 = b;
                if (t == "hdistance") { a2.SetY(cur.Y()); b2.SetY(cur.Y()); }
                else if (t == "vdistance") { a2.SetX(cur.X()); b2.SetX(cur.X()); }
                else {
                    double dx = b.X() - a.X(), dy = b.Y() - a.Y(), L = std::hypot(dx, dy);
                    double nx = L > 1e-9 ? -dy / L : 0, ny = L > 1e-9 ? dx / L : 1;
                    double o = (cur.X() - (a.X() + b.X()) / 2) * nx + (cur.Y() - (a.Y() + b.Y()) / 2) * ny;
                    a2 = P2(a.X() + nx * o, a.Y() + ny * o); b2 = P2(b.X() + nx * o, b.Y() + ny * o);
                }
                ctx.lines.push_back({W(a), W(a2), acc, 1}); ctx.lines.push_back({W(b), W(b2), acc, 1}); ctx.lines.push_back({W(a2), W(b2), acc, 2});
                double v = t == "hdistance" ? std::fabs(b.X() - a.X()) : t == "vdistance" ? std::fabs(b.Y() - a.Y()) : std::hypot(b.X() - a.X(), b.Y() - a.Y());
                ImVec2 sc; if (app.toScreen(W(cur), sc)) dl->AddText(ImVec2(sc.x + 12, sc.y - 20), ui::col("accent"), fmtLen(v).c_str());
            }
        }
        drawHud(app);
    }

    std::string status() override {
        static const std::map<std::string, std::string> h = {
            {"line", "Click points; click the start to close; Enter / Esc ends the chain"}, {"rect2", "Click two corners"}, {"rect3", "Click base start, base end, then height"},
            {"rectc", "Click center, then a corner"}, {"circle", "Click center, then the rim"}, {"circle2", "Click both ends of the diameter"}, {"circle3", "Click three points"},
            {"circlet2", "Click two lines, then the circle position"}, {"circlet3", "Click three lines"}, {"arc3", "Click start, end, then a point on the arc"},
            {"arcc", "Click center, start, end"}, {"arct", "Click a line endpoint, then the arc end"}, {"polyc", "Click center, then the edge midpoint"},
            {"polyi", "Click center, then a vertex"}, {"polye", "Click edge start, edge end, then the side"}, {"slotcc", "Click both arc centers, then the width"},
            {"sloto", "Click both slot ends, then the width"}, {"slotcp", "Click center, an arc center, then the width"}, {"splinefit", "Click fit points, Enter to finish"},
            {"splinectrl", "Click control points, Enter to finish"}, {"conic", "Click start, end, then the apex"}, {"point", "Click to place points"}, {"ellipse", "Click center, major axis end, then minor radius"},
            {"dim", "Click a line, circle, arc, or two points / lines (the sketch origin counts); two points: click to place - above/below horizontal, left/right vertical"}, {"trim", "Click the curve segment to remove"}, {"extend", "Click near a line end"},
            {"break", "Click a curve to split it at its intersections"}, {"fillet", "Click a corner point shared by two lines"}, {"chamfer", "Click a corner point shared by two lines"},
            {"offset", "Select connected curves, set the distance, OK"}, {"mirror", "Select curves, then click the mirror line"}, {"cpattern", "Select curves, then click the center"},
            {"rpattern", "Select curves, set counts and spacing, OK"}, {"scale", "Select curves, then click the base point"}, {"move", "Select curves, type dx/dy/angle, OK"},
            {"project", "Click model edges, faces or vertices to project them"}, {"blend", "Click two curves near the ends to connect"}, {"midline", "Click the midpoint, then an end"}};
        auto it = h.find(kind); return it == h.end() ? "" : it->second;
    }

    void panel(App& app) override {
        if (kind == "polyc" || kind == "polyi" || kind == "polye") W::number("Sides", opts, "sides", 6);
        if (kind == "conic") W::number("Rho (0..1)", opts, "rho", 0.5);
        if (kind == "fillet") W::length("Radius", opts, "r", 5);
        if (kind == "chamfer") W::length("Distance", opts, "d", 3);
        if (kind == "offset") { W::length("Distance", opts, "d", 5); W::selButton("Curves", (int)selEnts(app).size(), true); }
        if (kind == "cpattern") { W::number("Count", opts, "count", 6); W::angle("Total angle", opts, "angle", 360); W::selButton("Curves", (int)selEnts(app).size(), true); }
        if (kind == "rpattern") { W::number("Count X", opts, "nx", 3); W::number("Count Y", opts, "ny", 1); W::length("Spacing X", opts, "dx", 20); W::length("Spacing Y", opts, "dy", 20); W::selButton("Curves", (int)selEnts(app).size(), true); }
        if (kind == "scale") { W::number("Factor", opts, "s", 2); W::selButton("Curves", (int)selEnts(app).size(), true); }
        if (kind == "move") { W::length("dX", opts, "dx", 0); W::length("dY", opts, "dy", 0); W::angle("Angle", opts, "angle", 0); W::check("Copy", opts, "copy", false); W::selButton("Curves", (int)selEnts(app).size(), true); }
        if (kind == "mirror") W::selButton("Curves", (int)selEnts(app).size(), true);
    }

    std::vector<int> selEnts(App& app) {
        std::vector<int> v; SketchSession* s = app.sketch(); if (!s) return v;
        int fid = s->fid >= 0 ? s->fid : -2;
        for (auto& sel : app.sel()) if (sel.kind == PK::SkEnt && sel.owner == fid && s->data.ent(sel.sub) && !s->data.isOriginEnt(*s->data.ent(sel.sub))) v.push_back(sel.sub);
        return v;
    }

    bool ok(App& app) override {
        SketchSession* s = app.sketch(); if (!s) return true;
        SketchData& d = s->data;
        auto ents = selEnts(app);
        auto copyXf = [&](std::function<P2(P2)> xf, bool keepOriginal) {
            std::map<int, int> pm;
            std::vector<SkEnt> add;
            for (int id : ents) {
                const SkEnt* e = d.ent(id); if (!e) continue;
                SkEnt ne = *e;
                for (auto& p : ne.p) {
                    if (!keepOriginal) { P2 q = xf(d.P(p)); d.pt(p)->x = q.X(); d.pt(p)->y = q.Y(); continue; }
                    auto it = pm.find(p); if (it == pm.end()) { P2 q = xf(d.P(p)); pm[p] = d.addPt(q.X(), q.Y()); }
                    p = pm[p];
                }
                if (keepOriginal) { ne.id = d.next++; ne.proj = false; add.push_back(ne); }
            }
            for (auto& e : add) d.ents.push_back(e);
            return pm;
        };
        if (kind == "offset" && !ents.empty()) {
            app.sketchCheckpoint();
            double off = fval(opts, "d", 5, ExprKind::Length);
            Handle(TopTools_HSequenceOfShape) seq = new TopTools_HSequenceOfShape;
            for (int id : ents) { const SkEnt* e = d.ent(id); if (e) { TopoDS_Edge ed = skEdge(d, *e, s->plane); if (!ed.IsNull()) seq->Append(ed); } }
            Handle(TopTools_HSequenceOfShape) wires;
            ShapeAnalysis_FreeBounds::ConnectEdgesToWires(seq, 1e-6, Standard_False, wires);
            int made = 0;
            for (int w = 1; !wires.IsNull() && w <= wires->Length(); w++) {
                try {
                    BRepOffsetAPI_MakeOffset mo(BRepBuilderAPI_MakeFace(gp_Pln(s->plane)).Face(), GeomAbs_Arc);
                    mo.Init(GeomAbs_Arc, !TopoDS::Wire(wires->Value(w)).Closed());
                    mo.AddWire(TopoDS::Wire(wires->Value(w)));
                    mo.Perform(off);
                    if (!mo.IsDone()) continue;
                    for (TopExp_Explorer ex(mo.Shape(), TopAbs_EDGE); ex.More(); ex.Next()) {
                        BRepAdaptor_Curve c(TopoDS::Edge(ex.Current()));
                        P2 a = toSketch(s->plane, c.Value(c.FirstParameter())), b = toSketch(s->plane, c.Value(c.LastParameter()));
                        auto P = [&](P2 q) { int id = d.findPointNear(q.X(), q.Y(), 1e-6); return id >= 0 ? id : d.addPt(q.X(), q.Y()); };
                        if (c.GetType() == GeomAbs_Line) d.addLine(P(a), P(b));
                        else if (c.GetType() == GeomAbs_Circle) {
                            gp_Circ ci = c.Circle(); P2 cc = toSketch(s->plane, ci.Location());
                            bool sameDir = ci.Axis().Direction().Dot(s->plane.Direction()) > 0;
                            if (a.Distance(b) < 1e-7) d.addCircle(d.addPt(cc.X(), cc.Y()), ci.Radius());
                            else if (sameDir) d.addArc(P(cc), P(a), P(b)); else d.addArc(P(cc), P(b), P(a));
                        } else {
                            std::vector<int> fp; for (int i = 0; i <= 8; i++) { P2 q = toSketch(s->plane, c.Value(c.FirstParameter() + (c.LastParameter() - c.FirstParameter()) * i / 8)); fp.push_back(i == 0 || i == 8 ? P(q) : d.addPt(q.X(), q.Y())); }
                            d.addSpline(fp, false);
                        }
                        made++;
                    }
                } catch (...) {}
            }
            app.sketchChanged();
            Log::info("Offset: %d curve(s)", made);
            return true;
        }
        if (kind == "rpattern" && !ents.empty()) {
            app.sketchCheckpoint();
            int nx = std::max(1, (int)fval(opts, "nx", 3, ExprKind::Scalar)), ny = std::max(1, (int)fval(opts, "ny", 1, ExprKind::Scalar));
            double dx = fval(opts, "dx", 20, ExprKind::Length), dy = fval(opts, "dy", 20, ExprKind::Length);
            for (int i = 0; i < nx; i++) for (int j = 0; j < ny; j++) if (i || j) copyXf([&](P2 p) { return add(p, dx * i, dy * j); }, true);
            app.sketchChanged(); return true;
        }
        if (kind == "move" && !ents.empty()) {
            app.sketchCheckpoint();
            double dx = fval(opts, "dx", 0, ExprKind::Length), dy = fval(opts, "dy", 0, ExprKind::Length), a = fval(opts, "angle", 0, ExprKind::Angle) * M_PI / 180;
            double cx = 0, cy = 0; int n = 0;
            for (int id : ents) if (const SkEnt* e = d.ent(id)) for (int p : e->p) { cx += d.P(p).X(); cy += d.P(p).Y(); n++; }
            if (n) { cx /= n; cy /= n; }
            auto xf = [&](P2 p) { double x = p.X() - cx, y = p.Y() - cy; return P2(cx + x * std::cos(a) - y * std::sin(a) + dx, cy + x * std::sin(a) + y * std::cos(a) + dy); };
            if (jget(opts, "copy", false)) copyXf(xf, true);
            else { std::set<int> moved; for (int id : ents) if (const SkEnt* e = d.ent(id)) for (int p : e->p) if (!moved.count(p)) { moved.insert(p); P2 q = xf(d.P(p)); d.pt(p)->x = q.X(); d.pt(p)->y = q.Y(); } }
            app.sketchChanged(); return true;
        }
        if (kind == "splinefit" || kind == "splinectrl") { if (pts.size() >= 2) commit(app, pts, ptIds); return true; }
        return true;
    }

    // ---------------------------------------------------------- modify tools (click-driven)
    bool clickModify(App& app, const ViewInput& in) {
        SketchSession* s = app.sketch(); SketchData& d = s->data;
        int fid = s->fid >= 0 ? s->fid : -2;
        P2 q; planePoint(app, in.mx, in.my, q);
        Sel h = in.hover;
        bool isEnt = h.kind == PK::SkEnt && h.owner == fid && d.ent(h.sub);
        bool isPt = h.kind == PK::SkPt && h.owner == fid && d.pt(h.sub);
        // the origin point and axes are references: only dimensions (and a mirror line) may use them
        if (isEnt && d.isOriginEnt(*d.ent(h.sub)) && kind != "dim" && kind != "mirror") { isEnt = false; h = Sel{}; }
        if (kind == "dim") return clickDim(app, h, isEnt, isPt, q);
        if (kind == "project") { projectSel(app, h); return true; }
        if ((kind == "trim" || kind == "break" || kind == "extend") && isEnt) {
            app.sketchCheckpoint();
            int eid = h.sub; double before = d.entLength(*d.ent(eid));
            if (kind == "trim") trim(d, eid, q); else if (kind == "break") breakEnt(d, eid); else extend(d, eid, q);
            // a length dimension on a resized curve is stale: the next solve would stretch the curve back
            if (const SkEnt* e = d.ent(eid)) if (std::fabs(d.entLength(*e) - before) > 1e-9)
                d.cons.erase(std::remove_if(d.cons.begin(), d.cons.end(), [&](const SkCon& c) { return c.t == "length" && c.a.size() == 1 && c.a[0] == eid; }), d.cons.end());
            app.sketchChanged(); return true;
        }
        if ((kind == "fillet" || kind == "chamfer") && (isPt || isEnt)) {
            int pid = isPt ? h.sub : -1;
            if (!isPt) { const SkEnt* e = d.ent(h.sub); if (e && e->t == SkT::Line) pid = dist(d.P(e->p[0]), q) < dist(d.P(e->p[1]), q) ? e->p[0] : e->p[1]; }
            if (pid >= 0) { app.sketchCheckpoint(); corner(d, pid, kind == "fillet"); app.sketchChanged(); }
            return true;
        }
        if (kind == "mirror" && isEnt) {
            const SkEnt* ml = d.ent(h.sub);
            auto ents = selEnts(app);
            ents.erase(std::remove(ents.begin(), ents.end(), h.sub), ents.end());
            if (ml && ml->t == SkT::Line && !ents.empty()) {
                app.sketchCheckpoint();
                P2 a = d.P(ml->p[0]), b = d.P(ml->p[1]); double ux = b.X() - a.X(), uy = b.Y() - a.Y(), L2 = ux * ux + uy * uy;
                auto xf = [&](P2 p) { double t = ((p.X() - a.X()) * ux + (p.Y() - a.Y()) * uy) / L2; P2 f(a.X() + t * ux, a.Y() + t * uy); return P2(2 * f.X() - p.X(), 2 * f.Y() - p.Y()); };
                std::map<int, int> pm;
                std::vector<SkEnt> add;
                for (int id : ents) { const SkEnt* e = d.ent(id); if (!e) continue; SkEnt ne = *e; for (auto& p : ne.p) { if (!pm.count(p)) { P2 r = xf(d.P(p)); pm[p] = d.addPt(r.X(), r.Y()); } p = pm[p]; }
                    if (ne.t == SkT::Arc) std::swap(ne.p[1], ne.p[2]); ne.id = d.next++; add.push_back(ne); }
                for (auto& e : add) d.ents.push_back(e);
                for (auto& kv : pm) d.addCon("symmetric", {kv.first, kv.second, h.sub});
                app.sketchChanged(); app.clearSelection();
                Log::info("Mirrored %d curve(s)", (int)ents.size());
            } else Log::warn("Mirror: select curves first, then click a mirror line");
            return true;
        }
        if (kind == "cpattern") {
            auto ents = selEnts(app); if (ents.empty()) { Log::warn("Select curves first"); return false; }
            app.sketchCheckpoint();
            P2 c = isPt ? d.P(h.sub) : q;
            int n = std::max(2, (int)fval(opts, "count", 6, ExprKind::Scalar)); double tot = fval(opts, "angle", 360, ExprKind::Angle);
            double step = (std::fabs(tot) >= 360 ? 360.0 / n : tot / (n - 1)) * M_PI / 180;
            for (int i = 1; i < n; i++) {
                double a = step * i; std::map<int, int> pm; std::vector<SkEnt> add;
                for (int id : ents) { const SkEnt* e = d.ent(id); if (!e) continue; SkEnt ne = *e;
                    for (auto& p : ne.p) { if (!pm.count(p)) { P2 r = d.P(p); double x = r.X() - c.X(), y = r.Y() - c.Y(); pm[p] = d.addPt(c.X() + x * std::cos(a) - y * std::sin(a), c.Y() + x * std::sin(a) + y * std::cos(a)); } p = pm[p]; }
                    ne.id = d.next++; add.push_back(ne); }
                for (auto& e : add) d.ents.push_back(e);
            }
            app.sketchChanged(); return true;
        }
        if (kind == "scale") {
            auto ents = selEnts(app); if (ents.empty()) { Log::warn("Select curves first"); return false; }
            app.sketchCheckpoint();
            P2 c = isPt ? d.P(h.sub) : q; double f = fval(opts, "s", 2, ExprKind::Scalar);
            std::set<int> done2;
            for (int id : ents) if (SkEnt* e = d.ent(id)) { for (int p : e->p) if (!done2.count(p)) { done2.insert(p); SkPt* pp = d.pt(p); pp->x = c.X() + (pp->x - c.X()) * f; pp->y = c.Y() + (pp->y - c.Y()) * f; } if (e->t == SkT::Circle) e->r *= f; if (e->t == SkT::Ellipse) e->r2 *= f; }
            for (auto& cn : d.cons) if (cn.isDim() && cn.t != "angle") { bool mine = false; for (int a : cn.a) if (std::find(ents.begin(), ents.end(), a) != ents.end() || done2.count(a)) mine = true; if (mine) cn.v *= f; }
            app.sketchChanged(); return true;
        }
        if (kind == "blend" && isEnt) {
            entPicks.push_back(h.sub); pickPts.push_back(q);
            if (entPicks.size() == 2) {
                app.sketchCheckpoint();
                auto endNear = [&](int eid, P2 c, P2& p, P2& t, int& pid) {
                    const SkEnt* e = d.ent(eid); auto tp = d.tess(*e, 64);
                    bool first = dist(tp.front(), c) < dist(tp.back(), c);
                    p = first ? tp.front() : tp.back(); P2 in2 = first ? tp[1] : tp[tp.size() - 2];
                    double L = std::max(1e-9, dist(p, in2)); t = P2((p.X() - in2.X()) / L, (p.Y() - in2.Y()) / L);
                    pid = d.findPointNear(p.X(), p.Y(), 1e-7);
                };
                P2 p0, t0, p1, t1; int i0, i1;
                endNear(entPicks[0], pickPts[0], p0, t0, i0); endNear(entPicks[1], pickPts[1], p1, t1, i1);
                double L = dist(p0, p1) / 3;
                int a = i0 >= 0 ? i0 : d.addPt(p0.X(), p0.Y()), b = d.addPt(p0.X() + t0.X() * L, p0.Y() + t0.Y() * L), c2 = d.addPt(p1.X() + t1.X() * L, p1.Y() + t1.Y() * L), e2 = i1 >= 0 ? i1 : d.addPt(p1.X(), p1.Y());
                d.addSpline({a, b, c2, e2}, true);
                app.sketchChanged(); entPicks.clear(); pickPts.clear();
            }
            return true;
        }
        return true;
    }
    std::vector<P2> pickPts;

    bool clickTangentCircle(App& app, const ViewInput& in) {
        SketchSession* s = app.sketch(); SketchData& d = s->data;
        int fid = s->fid >= 0 ? s->fid : -2;
        Sel h = in.hover;
        bool need3 = kind == "circlet3";
        if ((int)entPicks.size() < (need3 ? 3 : 2)) {
            if (h.kind == PK::SkEnt && h.owner == fid) if (const SkEnt* e = d.ent(h.sub)) if (e->t == SkT::Line && std::find(entPicks.begin(), entPicks.end(), h.sub) == entPicks.end()) entPicks.push_back(h.sub);
            if (!need3 || entPicks.size() < 3) return true;
        }
        auto lineOf = [&](int id, P2& a, P2& b) { const SkEnt* e = d.ent(id); a = d.P(e->p[0]); b = d.P(e->p[1]); };
        auto distLine = [&](P2 p, P2 a, P2 b) { double ux = b.X() - a.X(), uy = b.Y() - a.Y(); return ((p.X() - a.X()) * uy - (p.Y() - a.Y()) * ux) / std::max(1e-12, std::hypot(ux, uy)); };
        P2 c; double r = 0;
        if (need3) {
            P2 a[3], b[3]; for (int i = 0; i < 3; i++) lineOf(entPicks[i], a[i], b[i]);
            P2 v[3]; bool okAll = true;
            for (int i = 0; i < 3; i++) { double t, u; bool ok; lineLine(a[i], b[i], a[(i + 1) % 3], b[(i + 1) % 3], t, u, ok); okAll &= ok; if (ok) v[i] = P2(a[i].X() + t * (b[i].X() - a[i].X()), a[i].Y() + t * (b[i].Y() - a[i].Y())); }
            if (!okAll) { Log::warn("lines must not be parallel"); entPicks.clear(); return true; }
            double la = dist(v[1], v[2]), lb = dist(v[0], v[2]), lc = dist(v[0], v[1]), per = la + lb + lc;
            c = P2((la * v[0].X() + lb * v[1].X() + lc * v[2].X()) / per, (la * v[0].Y() + lb * v[1].Y() + lc * v[2].Y()) / per);
            r = std::fabs(distLine(c, a[0], b[0]));
        } else {
            P2 a0, b0, a1, b1; lineOf(entPicks[0], a0, b0); lineOf(entPicks[1], a1, b1);
            // centre: cursor projected so that distances to both lines are equal
            P2 q = cur;
            double d0 = distLine(q, a0, b0), d1 = distLine(q, a1, b1);
            // iterate projection onto bisector
            for (int it = 0; it < 30; it++) {
                double e = std::fabs(d0) - std::fabs(d1);
                if (std::fabs(e) < 1e-9) break;
                double ux0 = b0.X() - a0.X(), uy0 = b0.Y() - a0.Y(), l0 = std::hypot(ux0, uy0), ux1 = b1.X() - a1.X(), uy1 = b1.Y() - a1.Y(), l1 = std::hypot(ux1, uy1);
                P2 g((d0 >= 0 ? 1 : -1) * uy0 / l0 - (d1 >= 0 ? 1 : -1) * uy1 / l1, -(d0 >= 0 ? 1 : -1) * ux0 / l0 + (d1 >= 0 ? 1 : -1) * ux1 / l1);
                double gg = g.X() * g.X() + g.Y() * g.Y(); if (gg < 1e-12) break;
                q = P2(q.X() - e * g.X() / gg, q.Y() - e * g.Y() / gg);
                d0 = distLine(q, a0, b0); d1 = distLine(q, a1, b1);
            }
            c = q; r = std::fabs(d0);
        }
        if (r < 1e-9) { entPicks.clear(); return true; }
        app.sketchCheckpoint();
        int ci = d.addCircle(d.addPt(c.X(), c.Y()), r);
        for (int id : entPicks) d.addCon("tangent", {id, ci});
        d.solve(); app.sketchChanged();
        entPicks.clear();
        return true;
    }

    // two points picked: where the placing click lands picks the type (above/below = horizontal, left/right = vertical)
    std::string twoPointType(SketchData& d, P2 q) const {
        if (dimRefs.size() != 2 || dimRefs[0].kind != PK::SkPt || dimRefs[1].kind != PK::SkPt) return "";
        P2 a = d.P(dimRefs[0].sub), b = d.P(dimRefs[1].sub);
        double x0 = std::min(a.X(), b.X()), x1 = std::max(a.X(), b.X()), y0 = std::min(a.Y(), b.Y()), y1 = std::max(a.Y(), b.Y());
        if (y1 - y0 < 1e-6) return "hdistance";
        if (x1 - x0 < 1e-6) return "vdistance";
        bool inX = q.X() >= x0 && q.X() <= x1, inY = q.Y() >= y0 && q.Y() <= y1;
        if (inX && !inY) return "hdistance";
        if (inY && !inX) return "vdistance";
        return "distance";
    }
    bool clickDim(App& app, Sel h, bool isEnt, bool isPt, P2 q) {
        SketchData& d = app.sketch()->data;
        if (isEnt) if (const SkEnt* e = d.ent(h.sub)) if (e->t == SkT::Point && !e->p.empty()) { h.kind = PK::SkPt; h.sub = e->p[0]; isEnt = false; isPt = true; }
        auto finish = [&](const std::string& t, std::vector<int> a) {
            app.sketchCheckpoint();
            SkCon c; c.t = t; c.a = a; c.id = d.next;
            double v = d.measure(c);
            int id = d.addCon(t, a, v);
            // the placing click sets where the label sits
            if ((t == "hdistance" || t == "vdistance" || t == "distance") && a.size() == 2) if (SkCon* k = d.con(id)) {
                P2 p0 = d.P(a[0]), p1 = d.P(a[1]);
                double ox = q.X() - (p0.X() + p1.X()) / 2, oy = q.Y() - (p0.Y() + p1.Y()) / 2;
                if (t == "distance") {   // keep the label on the perpendicular through the click
                    double dx = p1.X() - p0.X(), dy = p1.Y() - p0.Y(), L = std::hypot(dx, dy);
                    if (L > 1e-9) { double nx = -dy / L, ny = dx / L, o = ox * nx + oy * ny; ox = nx * o; oy = ny * o; }
                }
                if (std::hypot(ox, oy) > 1e-9) { k->lx = ox; k->ly = oy; }
            }
            if (t == "length" && a.size() == 1) if (const SkEnt* e = d.ent(a[0])) if (e->t == SkT::Line) if (SkCon* k = d.con(id)) {
                P2 p0 = d.P(e->p[0]), p1 = d.P(e->p[1]);
                double ox = q.X() - (p0.X() + p1.X()) / 2, oy = q.Y() - (p0.Y() + p1.Y()) / 2;
                if (std::hypot(ox, oy) > 1e-9) { k->lx = ox; k->ly = oy; }
            }
            app.sketchChanged(); app.pendingDimEdit = id; dimRefs.clear();
        };
        if (dimRefs.size() == 2) {   // two points waiting: this click places the dimension
            std::string t = twoPointType(d, q);
            if (!t.empty()) { finish(t, {dimRefs[0].sub, dimRefs[1].sub}); return true; }
            dimRefs.clear();
        }
        if (!isEnt && !isPt) {
            // a single line picked, then a click in empty space places its length dimension
            if (dimRefs.size() == 1 && dimRefs[0].kind == PK::SkEnt) if (const SkEnt* e = d.ent(dimRefs[0].sub)) if (e->t == SkT::Line) { finish("length", {e->id}); return true; }
            dimRefs.clear(); return true;
        }
        dimRefs.push_back(h);
        if (dimRefs.size() == 1 && isEnt) {
            const SkEnt* e = d.ent(h.sub);
            if (e->t == SkT::Circle) { finish("diameter", {e->id}); return true; }
            if (e->t == SkT::Arc) { finish("radius", {e->id}); return true; }
            return true;   // a line: wait for a second pick (another line -> angle / distance) or confirm by clicking it again
        }
        if (dimRefs.size() == 2) {
            Sel a = dimRefs[0], b = dimRefs[1];
            // one pick is the X or Y axis: distance of the other item to it (or the angle of a line to it)
            bool aAx = a.kind == PK::SkEnt && d.isAxis(a.sub), bAx = b.kind == PK::SkEnt && d.isAxis(b.sub);
            if (aAx != bAx) {
                Sel ax = aAx ? a : b, ot = aAx ? b : a;
                AxisDim r;
                if (!axisDim(d, ax.sub, ot.kind, ot.sub, r)) { dimRefs.clear(); return true; }
                if (r.type == "angle") { finish("angle", {r.lineEnt, ax.sub}); return true; }
                finish(r.type, {d.originPt, r.pid});
                placeThrough(d, app.pendingDimEdit, r.at);
                return true;
            }
            if (aAx && bAx) { dimRefs.clear(); return true; }
            if (a.kind == PK::SkEnt && b.kind == PK::SkEnt && a.sub == b.sub) { finish("length", {a.sub}); return true; }
            if (a.kind == PK::SkPt && b.kind == PK::SkPt) {
                if (a.sub == b.sub) { dimRefs.pop_back(); return true; }
                return true;   // wait for the placing click (preview follows the cursor)
            }
            if (a.kind == PK::SkEnt && b.kind == PK::SkEnt) {
                const SkEnt *e0 = d.ent(a.sub), *e1 = d.ent(b.sub);
                if (e0->t == SkT::Line && e1->t == SkT::Line) {
                    P2 u(d.P(e0->p[1]).X() - d.P(e0->p[0]).X(), d.P(e0->p[1]).Y() - d.P(e0->p[0]).Y()), v(d.P(e1->p[1]).X() - d.P(e1->p[0]).X(), d.P(e1->p[1]).Y() - d.P(e1->p[0]).Y());
                    double cr = u.X() * v.Y() - u.Y() * v.X();
                    if (std::fabs(cr) > 1e-6 * std::hypot(u.X(), u.Y()) * std::hypot(v.X(), v.Y())) finish("angle", {a.sub, b.sub});
                    else finish("pointLineDist", {e0->p[0], b.sub});
                    return true;
                }
            }
            if (a.kind == PK::SkPt && b.kind == PK::SkEnt) { if (d.ent(b.sub)->t == SkT::Line) finish("pointLineDist", {a.sub, b.sub}); else dimRefs.clear(); return true; }
            if (a.kind == PK::SkEnt && b.kind == PK::SkPt) { if (d.ent(a.sub)->t == SkT::Line) finish("pointLineDist", {b.sub, a.sub}); else dimRefs.clear(); return true; }
            dimRefs.clear();
        }
        return true;
    }
    std::vector<Sel> dimRefs;

    void projectSel(App& app, const Sel& h) {
        SketchSession* s = app.sketch(); SketchData& d = s->data;
        const ModelState& st = app.doc().state();
        const Body* b = st.body(h.owner);
        if (!b || (h.kind != PK::Edge && h.kind != PK::Face && h.kind != PK::Vertex)) return;
        app.sketchCheckpoint();
        Handle(Geom_Plane) pl = new Geom_Plane(s->plane);
        auto P = [&](gp_Pnt w) { P2 q = toSketch(s->plane, w); int id = d.findPointNear(q.X(), q.Y(), 1e-6); return id >= 0 ? id : d.addPt(q.X(), q.Y()); };
        auto projEdge = [&](const TopoDS_Edge& e) {
            double f, l; Handle(Geom_Curve) c = BRep_Tool::Curve(e, f, l);
            if (c.IsNull()) return;
            Handle(Geom_Curve) pc = GeomProjLib::ProjectOnPlane(new Geom_TrimmedCurve(c, f, l), pl, s->plane.Direction(), Standard_True);
            if (pc.IsNull()) return;
            gp_Pnt a = pc->Value(pc->FirstParameter()), bb = pc->Value(pc->LastParameter());
            BRepAdaptor_Curve ac(e);
            int id = -1;
            if (ac.GetType() == GeomAbs_Line) { if (a.Distance(bb) > 1e-7) id = d.addLine(P(a), P(bb)); }
            else if (ac.GetType() == GeomAbs_Circle && std::fabs(ac.Circle().Axis().Direction().Dot(s->plane.Direction())) > 1 - 1e-6) {
                gp_Circ ci = ac.Circle(); gp_Pnt cc = ci.Location(); P2 c2 = toSketch(s->plane, cc);
                if (a.Distance(bb) < 1e-7) id = d.addCircle(d.addPt(c2.X(), c2.Y()), ci.Radius());
                else { bool same = ci.Axis().Direction().Dot(s->plane.Direction()) > 0; bool rev = e.Orientation() == TopAbs_REVERSED;
                    gp_Pnt s0 = ac.Value(ac.FirstParameter()), s1 = ac.Value(ac.LastParameter());
                    id = (same != rev) || true ? d.addArc(d.addPt(c2.X(), c2.Y()), same ? P(s0) : P(s1), same ? P(s1) : P(s0)) : -1; }
            } else {
                std::vector<int> fp; int N = 12;
                for (int i = 0; i <= N; i++) { gp_Pnt w = pc->Value(pc->FirstParameter() + (pc->LastParameter() - pc->FirstParameter()) * i / N); fp.push_back(i == 0 || i == N ? P(w) : d.addPt(toSketch(s->plane, w).X(), toSketch(s->plane, w).Y())); }
                id = d.addSpline(fp, false);
            }
            if (id >= 0) d.ent(id)->proj = true;
        };
        try {
            if (h.kind == PK::Vertex) { gp_Pnt w = BRep_Tool::Pnt(TopoDS::Vertex(subShape(*b, PK::Vertex, h.sub))); int e = d.addPoint(P(w)); d.ent(e)->proj = true; }
            else if (h.kind == PK::Edge) projEdge(TopoDS::Edge(subShape(*b, PK::Edge, h.sub)));
            else for (TopExp_Explorer ex(subShape(*b, PK::Face, h.sub), TopAbs_EDGE); ex.More(); ex.Next()) projEdge(TopoDS::Edge(ex.Current()));
        } catch (...) { Log::warn("projection failed"); }
        // projected geometry is fixed (it follows the source, it is not dragged by the solver)
        for (auto& e : d.ents) if (e.proj) for (int pid : e.p) if (SkPt* q = d.pt(pid)) q->fixed = true;
        app.sketchChanged();
    }

    // ---------------------------------------------------------- trim / break / extend / corners
    static double paramOn(const SketchData& d, const SkEnt& e, P2 p) {
        if (e.t == SkT::Line) { P2 a = d.P(e.p[0]), b = d.P(e.p[1]); double ux = b.X() - a.X(), uy = b.Y() - a.Y(); return ((p.X() - a.X()) * ux + (p.Y() - a.Y()) * uy) / std::max(1e-18, ux * ux + uy * uy); }
        if (e.t == SkT::Arc) { P2 c = d.P(e.p[0]); return norm2pi(ang(c, p) - ang(c, d.P(e.p[1]))); }
        if (e.t == SkT::Circle) return norm2pi(ang(d.P(e.p[0]), p));
        return 0;
    }
    static void trim(SketchData& d, int eid, P2 click) {
        SkEnt e = *d.ent(eid);
        auto hits = intersections(d, e);
        // new end points snap onto an existing point at the same spot (keeps trimmed curves connected)
        auto mk = [&](double x, double y) { int f = d.findPointNear(x, y, 1e-7, -1); return f >= 0 ? f : d.addPt(x, y); };
        std::vector<double> ts;
        double tc = paramOn(d, e, click);
        for (auto& h : hits) ts.push_back(paramOn(d, e, h));
        if (e.t == SkT::Line) {
            double lo = 0, hi = 1; P2 a = d.P(e.p[0]), b = d.P(e.p[1]);
            for (double t : ts) { if (t > 1e-7 && t < tc && t > lo) lo = t; if (t < 1 - 1e-7 && t > tc && t < hi) hi = t; }
            auto at = [&](double t) { return P2(a.X() + t * (b.X() - a.X()), a.Y() + t * (b.Y() - a.Y())); };
            if (lo <= 1e-7 && hi >= 1 - 1e-7) { d.removeEnt(eid); return; }
            if (lo <= 1e-7) { P2 q = at(hi); int np = mk(q.X(), q.Y()); d.ent(eid)->p[0] = np; d.removeOrphans(); return; }
            if (hi >= 1 - 1e-7) { P2 q = at(lo); int np = mk(q.X(), q.Y()); d.ent(eid)->p[1] = np; d.removeOrphans(); return; }
            P2 q1 = at(lo), q2 = at(hi); int end = e.p[1];
            int n1 = mk(q1.X(), q1.Y()), n2 = mk(q2.X(), q2.Y());
            d.ent(eid)->p[1] = n1; d.addLine(n2, end);
            d.cons.erase(std::remove_if(d.cons.begin(), d.cons.end(), [&](const SkCon& c) { return c.isDim() && std::find(c.a.begin(), c.a.end(), eid) != c.a.end(); }), d.cons.end());
            return;
        }
        if (e.t == SkT::Circle) {
            if (ts.size() < 2) { d.removeEnt(eid); return; }
            std::sort(ts.begin(), ts.end());
            double lo = ts.back() - 2 * M_PI, hi = ts.front();
            for (size_t i = 0; i < ts.size(); i++) { if (ts[i] <= tc) lo = ts[i]; if (ts[i] > tc) { hi = ts[i]; break; } }
            if (tc > ts.back()) { lo = ts.back(); hi = ts.front() + 2 * M_PI; }
            P2 c = d.P(e.p[0]); double r = e.r;
            int s0 = mk(c.X() + r * std::cos(hi), c.Y() + r * std::sin(hi)), s1 = mk(c.X() + r * std::cos(lo), c.Y() + r * std::sin(lo));
            // drop the circle without orphan cleanup first: s0/s1 are not referenced until the arc exists
            d.ents.erase(std::remove_if(d.ents.begin(), d.ents.end(), [&](const SkEnt& x) { return x.id == eid; }), d.ents.end());
            d.addArc(e.p[0], s0, s1);   // keep the remaining part: from hi CCW back to lo
            d.removeOrphans();
            return;
        }
        if (e.t == SkT::Arc) {
            P2 c = d.P(e.p[0]); double r = d.radiusOf(e), a0 = ang(c, d.P(e.p[1])), sw = norm2pi(ang(c, d.P(e.p[2])) - a0);
            double lo = 0, hi = sw;
            for (double t : ts) { if (t > 1e-7 && t < tc && t > lo) lo = t; if (t < sw - 1e-7 && t > tc && t < hi) hi = t; }
            auto at = [&](double t) { return P2(c.X() + r * std::cos(a0 + t), c.Y() + r * std::sin(a0 + t)); };
            if (lo <= 1e-7 && hi >= sw - 1e-7) { d.removeEnt(eid); return; }
            if (lo <= 1e-7) { P2 q = at(hi); d.ent(eid)->p[1] = mk(q.X(), q.Y()); d.removeOrphans(); return; }
            if (hi >= sw - 1e-7) { P2 q = at(lo); d.ent(eid)->p[2] = mk(q.X(), q.Y()); d.removeOrphans(); return; }
            P2 q1 = at(lo), q2 = at(hi); int end = e.p[2], cp = e.p[0];
            d.ent(eid)->p[2] = mk(q1.X(), q1.Y());
            d.addArc(cp, mk(q2.X(), q2.Y()), end);
            return;
        }
        d.removeEnt(eid);   // splines / ellipses / conics: remove whole curve in 0.0.1
    }
    static void breakEnt(SketchData& d, int eid) {
        SkEnt e = *d.ent(eid);
        auto hits = intersections(d, e);
        if (e.t == SkT::Line) {
            std::vector<double> ts; for (auto& h : hits) { double t = paramOn(d, e, h); if (t > 1e-6 && t < 1 - 1e-6) ts.push_back(t); }
            std::sort(ts.begin(), ts.end());
            P2 a = d.P(e.p[0]), b = d.P(e.p[1]); int prev = e.p[0], end = e.p[1];
            if (ts.empty()) return;
            for (size_t i = 0; i < ts.size(); i++) {
                int np = d.addPt(a.X() + ts[i] * (b.X() - a.X()), a.Y() + ts[i] * (b.Y() - a.Y()));
                if (i == 0) d.ent(eid)->p[1] = np; else d.addLine(prev, np);
                prev = np;
            }
            d.addLine(prev, end);
        } else if (e.t == SkT::Arc) {
            P2 c = d.P(e.p[0]); double r = d.radiusOf(e), a0 = ang(c, d.P(e.p[1])), sw = norm2pi(ang(c, d.P(e.p[2])) - a0);
            std::vector<double> ts; for (auto& h : hits) { double t = paramOn(d, e, h); if (t > 1e-6 && t < sw - 1e-6) ts.push_back(t); }
            std::sort(ts.begin(), ts.end()); if (ts.empty()) return;
            int prev = e.p[1], end = e.p[2], cp = e.p[0];
            for (size_t i = 0; i < ts.size(); i++) { int np = d.addPt(c.X() + r * std::cos(a0 + ts[i]), c.Y() + r * std::sin(a0 + ts[i])); if (i == 0) d.ent(eid)->p[2] = np; else d.addArc(cp, prev, np); prev = np; }
            d.addArc(cp, prev, end);
        } else if (e.t == SkT::Circle) {
            std::vector<double> ts; for (auto& h : hits) ts.push_back(paramOn(d, e, h));
            std::sort(ts.begin(), ts.end()); if (ts.size() < 2) return;
            P2 c = d.P(e.p[0]); double r = e.r; int cp = e.p[0];
            std::vector<int> ps; for (double t : ts) ps.push_back(d.addPt(c.X() + r * std::cos(t), c.Y() + r * std::sin(t)));
            d.ents.erase(std::remove_if(d.ents.begin(), d.ents.end(), [&](const SkEnt& x) { return x.id == eid; }), d.ents.end());
            for (size_t i = 0; i < ps.size(); i++) d.addArc(cp, ps[i], ps[(i + 1) % ps.size()]);
            d.removeOrphans();   // constraints on the replaced circle go with it
        }
    }
    static void extend(SketchData& d, int eid, P2 click) {
        SkEnt e = *d.ent(eid);
        if (e.t != SkT::Line) { Log::warn("Extend supports lines in 0.0.1"); return; }
        P2 a = d.P(e.p[0]), b = d.P(e.p[1]);
        bool atEnd = dist(click, b) < dist(click, a);
        auto hits = intersections(d, e, true);
        double best = 1e300; P2 bp; bool found = false;
        for (auto& h : hits) {
            double t = paramOn(d, e, h);
            if (atEnd && t > 1 + 1e-7 && t - 1 < best) { best = t - 1; bp = h; found = true; }
            if (!atEnd && t < -1e-7 && -t < best) { best = -t; bp = h; found = true; }
        }
        if (!found) { Log::info("nothing to extend to"); return; }
        // the end moves onto a new point (as in trim): constraints on the old end would pull it back on the next solve
        int np = d.findPointNear(bp.X(), bp.Y(), 1e-7, -1);
        d.ent(eid)->p[atEnd ? 1 : 0] = np >= 0 ? np : d.addPt(bp.X(), bp.Y());
        d.removeOrphans();
    }
    void corner(SketchData& d, int pid, bool fillet) {
        std::vector<int> lines;
        for (auto& e : d.ents) if (e.t == SkT::Line && (e.p[0] == pid || e.p[1] == pid)) lines.push_back(e.id);
        if (lines.size() != 2) { Log::warn("pick a corner shared by exactly two lines"); return; }
        SkEnt* l0 = d.ent(lines[0]); SkEnt* l1 = d.ent(lines[1]);
        P2 c = d.P(pid);
        P2 o0 = d.P(l0->p[0] == pid ? l0->p[1] : l0->p[0]), o1 = d.P(l1->p[0] == pid ? l1->p[1] : l1->p[0]);
        double L0 = dist(c, o0), L1 = dist(c, o1);
        P2 u0((o0.X() - c.X()) / L0, (o0.Y() - c.Y()) / L0), u1((o1.X() - c.X()) / L1, (o1.Y() - c.Y()) / L1);
        double th = std::acos(std::max(-1.0, std::min(1.0, u0.X() * u1.X() + u0.Y() * u1.Y())));
        if (th < 1e-6 || th > M_PI - 1e-6) { Log::warn("lines are parallel"); return; }
        double tdist;
        if (fillet) { double r = fval(opts, "r", 5, ExprKind::Length); tdist = r / std::tan(th / 2); }
        else tdist = fval(opts, "d", 3, ExprKind::Length);
        if (tdist >= L0 || tdist >= L1) { Log::warn("too large for these lines"); return; }
        P2 t0 = add(c, u0.X() * tdist, u0.Y() * tdist), t1 = add(c, u1.X() * tdist, u1.Y() * tdist);
        int p0 = d.addPt(t0.X(), t0.Y()), p1 = d.addPt(t1.X(), t1.Y());
        if (l0->p[0] == pid) l0->p[0] = p0; else l0->p[1] = p0;
        if (l1->p[0] == pid) l1->p[0] = p1; else l1->p[1] = p1;
        if (fillet) {
            double r = fval(opts, "r", 5, ExprKind::Length);
            P2 bis((u0.X() + u1.X()), (u0.Y() + u1.Y())); double bl = std::hypot(bis.X(), bis.Y()); bis = P2(bis.X() / bl, bis.Y() / bl);
            double cd = r / std::sin(th / 2);
            P2 cc = add(c, bis.X() * cd, bis.Y() * cd);
            int cp = d.addPt(cc.X(), cc.Y());
            double cross = u0.X() * u1.Y() - u0.Y() * u1.X();
            int arc = cross > 0 ? d.addArc(cp, p1, p0) : d.addArc(cp, p0, p1);
            d.addCon("tangent", {lines[0], arc}); d.addCon("tangent", {lines[1], arc}); d.addCon("radius", {arc}, r);
        } else d.addLine(p0, p1);
        // constraints on the removed corner point go away
        d.removeOrphans();
    }
};

std::unique_ptr<Tool> makeSketchTool(const std::string& kind) { return std::make_unique<SketchTool>(kind); }

// Dimension picked sketch items now (double-click a curve, or D with a selection; Shift / Ctrl add to the selection):
//   line -> length, circle -> diameter, arc -> radius, one point -> its X and Y distances to the origin,
//   item + X / Y axis -> distance to that axis (a circle / arc by its centre, a parallel line by its position, other
//   lines -> angle), point + point -> distance (the origin with a point -> both X and Y), two lines -> angle or distance,
//   point / circle + line -> distance from the line. An existing dimension on the same items is opened instead.
bool sketchQuickDim(App& app, const std::vector<Sel>& refs) {
    SketchSession* s = app.sketch(); if (!s) return false;
    SketchData& d = s->data;
    bool checkpoint = false;
    auto make = [&](const std::string& t, std::vector<int> a) {
        for (auto& c : d.cons) if (c.t == t && c.a == a) return c.id;
        if (!checkpoint) { app.sketchCheckpoint(); checkpoint = true; }
        SkCon c; c.t = t; c.a = a;
        return d.addCon(t, a, d.measure(c));
    };
    auto open = [&](int id) { app.sketchChanged(); app.pendingDimEdit = id; return true; };
    // both distances of a point to the origin, dimension lines through the point
    auto toOrigin = [&](int pid) {
        P2 p = d.P(pid), o = d.P(d.originPt);
        int h = -1, v = -1;
        if (std::fabs(p.X() - o.X()) > 1e-9) { bool fresh = true; for (auto& c : d.cons) if (c.t == "hdistance" && c.a == std::vector<int>{d.originPt, pid}) fresh = false;
            h = make("hdistance", {d.originPt, pid}); if (fresh) placeThrough(d, h, p); }
        if (std::fabs(p.Y() - o.Y()) > 1e-9) { bool fresh = true; for (auto& c : d.cons) if (c.t == "vdistance" && c.a == std::vector<int>{d.originPt, pid}) fresh = false;
            v = make("vdistance", {d.originPt, pid}); if (fresh) placeThrough(d, v, p); }
        if (h < 0 && v < 0) return false;
        return open(h >= 0 ? h : v);
    };
    std::vector<Sel> r;
    for (auto x : refs) {
        if (x.kind == PK::SkEnt) if (const SkEnt* e = d.ent(x.sub)) if (e->t == SkT::Point && !e->p.empty()) { x.kind = PK::SkPt; x.sub = e->p[0]; }
        if ((x.kind == PK::SkEnt && d.ent(x.sub)) || (x.kind == PK::SkPt && d.pt(x.sub))) r.push_back(x);
    }
    auto isAx = [&](const Sel& x) { return x.kind == PK::SkEnt && d.isAxis(x.sub); };
    if (r.size() == 1) {
        if (r[0].kind == PK::SkPt) return r[0].sub != d.originPt && d.pt(d.originPt) && toOrigin(r[0].sub);
        if (isAx(r[0])) return false;
        const SkEnt* e = d.ent(r[0].sub);
        if (e->t == SkT::Line) return open(make("length", {e->id}));
        if (e->t == SkT::Circle) return open(make("diameter", {e->id}));
        if (e->t == SkT::Arc) return open(make("radius", {e->id}));
        return false;
    }
    if (r.size() != 2) return false;
    Sel a = r[0], b = r[1];
    if (isAx(a) != isAx(b)) {
        Sel ax = isAx(a) ? a : b, ot = isAx(a) ? b : a;
        AxisDim q;
        if (!axisDim(d, ax.sub, ot.kind, ot.sub, q)) return false;
        if (q.type == "angle") return open(make("angle", {q.lineEnt, ax.sub}));
        bool fresh = true; for (auto& c : d.cons) if (c.t == q.type && c.a == std::vector<int>{d.originPt, q.pid}) fresh = false;
        int id = make(q.type, {d.originPt, q.pid});
        if (fresh) placeThrough(d, id, q.at);
        return open(id);
    }
    if (isAx(a) && isAx(b)) return false;
    // circles / arcs paired with something else count by their centre
    auto centre = [&](Sel& x) { if (x.kind == PK::SkEnt) if (const SkEnt* e = d.ent(x.sub)) if (e->t == SkT::Circle || e->t == SkT::Arc) { x.kind = PK::SkPt; x.sub = e->p[0]; } };
    centre(a); centre(b);
    if (a.kind == PK::SkPt && b.kind == PK::SkPt) {
        if (a.sub == b.sub) return false;
        if (a.sub == d.originPt) return toOrigin(b.sub);
        if (b.sub == d.originPt) return toOrigin(a.sub);
        P2 p = d.P(a.sub), q = d.P(b.sub);
        if (std::fabs(p.Y() - q.Y()) < 1e-6) return open(make("hdistance", {a.sub, b.sub}));
        if (std::fabs(p.X() - q.X()) < 1e-6) return open(make("vdistance", {a.sub, b.sub}));
        return open(make("distance", {a.sub, b.sub}));
    }
    if (a.kind == PK::SkEnt && b.kind == PK::SkEnt) {
        const SkEnt *e0 = d.ent(a.sub), *e1 = d.ent(b.sub);
        if (e0->t != SkT::Line || e1->t != SkT::Line) return false;
        double ux = d.P(e0->p[1]).X() - d.P(e0->p[0]).X(), uy = d.P(e0->p[1]).Y() - d.P(e0->p[0]).Y();
        double vx = d.P(e1->p[1]).X() - d.P(e1->p[0]).X(), vy = d.P(e1->p[1]).Y() - d.P(e1->p[0]).Y();
        double cr = ux * vy - uy * vx;
        if (std::fabs(cr) > 1e-6 * std::hypot(ux, uy) * std::hypot(vx, vy)) return open(make("angle", {a.sub, b.sub}));
        return open(make("pointLineDist", {e0->p[0], b.sub}));
    }
    Sel pt = a.kind == PK::SkPt ? a : b, ln = a.kind == PK::SkPt ? b : a;
    if (d.ent(ln.sub)->t == SkT::Line) return open(make("pointLineDist", {pt.sub, ln.sub}));
    return false;
}

void sketchToggleConstruction(App& app) {
    SketchSession* s = app.sketch(); if (!s) return;
    app.sketchCheckpoint();
    int n = 0;
    for (auto& sel : app.sel()) if (sel.kind == PK::SkEnt) if (SkEnt* e = s->data.ent(sel.sub)) if (!s->data.isOriginEnt(*e)) { e->cons = !e->cons; n++; }
    if (n) app.sketchChanged(); else Log::info("Select sketch curves to toggle construction");
}

// the closed shape under a point: curves joined by shared points form a shape; the smallest shape around q wins
// (a circle drawn over a rectangle is picked inside the circle, the rectangle elsewhere)
static std::vector<int> shapeAt(const SketchData& d, P2 q) {
    std::map<int, int> parent;
    std::function<int(int)> root = [&](int x) { while (parent[x] != x) x = parent[x] = parent[parent[x]]; return x; };
    std::map<int, int> ptOwner;
    for (auto& e : d.ents) {
        if (e.t == SkT::Point || d.isOriginEnt(e)) continue;
        parent[e.id] = e.id;
        for (int p : e.p) { auto it = ptOwner.find(p); if (it == ptOwner.end()) ptOwner[p] = e.id; else parent[root(e.id)] = root(it->second); }
    }
    std::map<int, std::vector<int>> groups;
    for (auto& kv : parent) groups[root(kv.first)].push_back(kv.first);
    std::vector<int> best; double bestArea = 1e300;
    for (auto& g : groups) {
        // closed only: every free end is shared (circles / ellipses close themselves)
        std::map<int, int> ends; bool closed = true;
        for (int id : g.second) {
            const SkEnt* e = d.ent(id); if (!e) continue;
            if (e->t == SkT::Line && e->p.size() >= 2) { ends[e->p[0]]++; ends[e->p[1]]++; }
            else if (e->t == SkT::Arc && e->p.size() >= 3) { ends[e->p[1]]++; ends[e->p[2]]++; }
            else if ((e->t == SkT::Spline || e->t == SkT::Conic) && e->p.size() >= 2) { ends[e->p.front()]++; ends[e->p.back()]++; }
        }
        for (auto& kv : ends) if (kv.second < 2) closed = false;
        if (!closed) continue;
        int cross = 0; double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
        for (int id : g.second) {
            const SkEnt* e = d.ent(id); if (!e) continue;
            auto t = d.tess(*e, 72);
            for (size_t i = 0; i < t.size(); i++) {
                x0 = std::min(x0, t[i].X()); x1 = std::max(x1, t[i].X()); y0 = std::min(y0, t[i].Y()); y1 = std::max(y1, t[i].Y());
                if (!i) continue;
                P2 a = t[i - 1], b = t[i];
                if ((a.Y() > q.Y()) != (b.Y() > q.Y()) && q.X() < a.X() + (q.Y() - a.Y()) * (b.X() - a.X()) / (b.Y() - a.Y())) cross++;
            }
        }
        double area = (x1 - x0) * (y1 - y0);
        if ((cross & 1) && area < bestArea) { bestArea = area; best = g.second; }
    }
    return best;
}

// drag sketch points / curves with the solver (no active tool); dragging inside a closed shape (its shaded area) moves
// the whole shape
bool sketchDragHandler(App& app, const ViewInput& in) {
    static int dragPt = -1; static int dragEnt = -1; static P2 last;
    static std::vector<int> dragShape;
    SketchSession* s = app.sketch(); if (!s) return false;
    int fid = s->fid >= 0 ? s->fid : -2;
    P2 q; if (!planePoint(app, in.mx, in.my, q)) return false;
    if (in.dragStart) {
        dragPt = dragEnt = -1; dragShape.clear();
        if (in.hover.kind == PK::SkPt && in.hover.owner == fid) dragPt = in.hover.sub;
        else if (in.hover.kind == PK::SkEnt && in.hover.owner == fid && !s->data.isAxis(in.hover.sub)) dragEnt = in.hover.sub;
        else {
            // inside a closed shape (its shaded area): move the shape. The press point picks it.
            P2 q0;
            if (!planePoint(app, in.dragX0, in.dragY0, q0)) q0 = q;
            dragShape = shapeAt(s->data, q0);
            if (dragShape.empty()) return false;
            app.sketchCheckpoint(); last = q0;
            return true;
        }
        app.sketchCheckpoint(); last = q;
        return true;
    }
    if (dragPt < 0 && dragEnt < 0 && dragShape.empty()) return false;
    SketchData& d = s->data;
    if (!dragShape.empty()) {
        double dx = q.X() - last.X(), dy = q.Y() - last.Y();
        std::set<int> moved; int first = -1;
        for (int id : dragShape) if (const SkEnt* e = d.ent(id)) for (int p : e->p) if (moved.insert(p).second) if (SkPt* pp = d.pt(p)) if (!pp->fixed) { pp->x += dx; pp->y += dy; if (first < 0) first = p; }
        if (first >= 0) d.solve(first, d.P(first).X(), d.P(first).Y(), 30);
        last = q;
    } else if (dragPt >= 0 && d.pt(dragPt)) {
        if (!d.pt(dragPt)->fixed) { d.pt(dragPt)->x = q.X(); d.pt(dragPt)->y = q.Y(); }
        d.solve(dragPt, q.X(), q.Y(), 30);
    } else if (dragEnt >= 0 && d.ent(dragEnt)) {
        double dx = q.X() - last.X(), dy = q.Y() - last.Y();
        SkEnt* e = d.ent(dragEnt);
        if (e->t == SkT::Circle && ImGui::GetIO().KeyShift) e->r = std::max(1e-3, dist(d.P(e->p[0]), q));
        else for (int p : e->p) if (SkPt* pp = d.pt(p)) if (!pp->fixed) { pp->x += dx; pp->y += dy; }
        if (!e->p.empty()) d.solve(e->p[0], d.P(e->p[0]).X(), d.P(e->p[0]).Y(), 30);
        last = q;
    }
    s->rev++;
    app.requestRedraw();
    if (in.dragEnd) { dragPt = dragEnt = -1; dragShape.clear(); d.solve(); app.sketchChanged(); }
    return true;
}

// ================================================================ Canvas (reference image)
// Insert on any plane / planar face (browser: right-click a plane), or on the sketch plane.
// Opacity, centre, size by % or width / height (aspect lock), rotation, flip; drag it in the viewport to move.
class CanvasTool : public Tool {
public:
    json p;
    int fid = -1;
    bool havePlane = false;
    bool dragging = false; P2 dragOff;
    std::string fname;
    // two-point calibration: pick two points of known distance on the image (e.g. the front and rear axle = the
    // wheelbase), type the real distance and where point 1 belongs; the image scales about point 1 and moves there
    int calStage = 0;                 // 0 off, 1 waiting for point 1, 2 for point 2, 3 both picked
    P2 calA, calB;
    double calDist = 0, calAX = 0, calAY = 0;

    static double num(const json& p, const char* k, double d) { auto it = p.find(k); return it != p.end() && it->is_number() ? it->get<double>() : d; }
    gp_Ax3 plane() const { return jsonToAx3(p.value("ax3", json())); }

    void begin(App& app) override {
        fid = app.tab().editFeature;
        if (fid >= 0) {
            if (Feature* f = app.doc().feature(fid)) p = f->p;
            if (!p.contains("baseW")) { p["baseW"] = num(p, "w", 100); p["baseH"] = num(p, "h", 100); }
            havePlane = true; return;
        }
        if (SketchSession* s = app.sketch()) { p["ax3"] = ax3ToJson(s->plane); p["plane"] = s->planeRef; havePlane = true; }
        else for (auto& sel : app.sel()) if (usePlane(app, sel)) break;
        if (havePlane) { if (!loadImage(app)) done = true; }
        else Log::info("Canvas: select a plane (browser or viewport) or a planar face");
    }
    bool usePlane(App& app, const Sel& s) {
        json ref;
        if (s.kind == PK::CPlane) ref = {{"c", s.owner}};
        else if (s.kind == PK::Face) ref = {{"face", GeomRef::make(app.doc().state(), s).toJson()}};
        else return false;
        gp_Ax3 ax;
        if (!planeOf(app.doc().state(), ref, ax)) { Log::warn("Canvas: select a plane or a planar face"); return false; }
        p["ax3"] = ax3ToJson(ax); p["plane"] = ref; havePlane = true;
        return true;
    }
    bool loadImage(App& app) {
        std::string path = plat::openDialog("Images|*.png;*.jpg;*.jpeg;*.bmp", "Insert canvas image");
        if (path.empty()) return false;
        std::string data; if (!readFile(path, data)) { Log::error("cannot read %s", path.c_str()); return false; }
        int iw = 0, ih = 0, comp = 0; double aspect = 1;
        if (stbi_info_from_memory((const unsigned char*)data.data(), (int)data.size(), &iw, &ih, &comp) && iw > 0) aspect = (double)ih / iw;
        double W = std::max(50.0, app.tab().cam.dist * 0.6);
        p["blob"] = app.doc().addBlob("img", data);
        p["x"] = -W / 2; p["y"] = -W * aspect / 2; p["w"] = W; p["h"] = W * aspect; p["baseW"] = W; p["baseH"] = W * aspect;
        p["rot"] = 0.0; p["flipX"] = false; p["flipY"] = false; p["alpha"] = 0.6; p["keepAspect"] = true;
        fname = fileName(path);
        Log::info("Canvas %s (%dx%d px) - set opacity, size, position, flip; drag it to move; OK to place", fname.c_str(), iw, ih);
        app.requestRedraw();
        return true;
    }

    unsigned pickMask(App&) override { return havePlane ? 0u : (unsigned)(PM_CPlane | PM_Face); }
    bool selects() override { return false; }
    bool onClick(App& app, const ViewInput& in) override {
        if (havePlane && (calStage == 1 || calStage == 2)) {
            P2 q; if (!hit(app, in, q)) return true;
            if (calStage == 1) { calA = q; calStage = 2; }
            else { calB = q; calStage = 3; calDist = std::hypot(calB.X() - calA.X(), calB.Y() - calA.Y()); calAX = calA.X(); calAY = calA.Y(); }
            app.requestRedraw(); return true;
        }
        if (havePlane) return true;
        if (in.hover.valid() && usePlane(app, in.hover) && !loadImage(app)) done = true;
        return true;
    }
    void onSelection(App& app) override {   // a plane picked in the browser while waiting
        if (havePlane) return;
        for (auto& sel : app.sel()) if (usePlane(app, sel)) { if (!loadImage(app)) done = true; break; }
    }

    // ---- geometry in plane coordinates: (x, y) is the corner, the image rotates about it
    bool hit(App& app, const ViewInput& in, P2& out) const {
        gp_Ax3 ax = plane(); V3 o, d; app.tab().cam.ray(in.mx, in.my, o, d);
        gp_Dir n = ax.Direction(); gp_Pnt q = ax.Location();
        double den = d.x * n.X() + d.y * n.Y() + d.z * n.Z(); if (std::fabs(den) < 1e-12) return false;
        double t = ((q.X() - o.x) * n.X() + (q.Y() - o.y) * n.Y() + (q.Z() - o.z) * n.Z()) / den;
        out = toSketch(ax, gp_Pnt(o.x + d.x * t, o.y + d.y * t, o.z + d.z * t));
        return true;
    }
    P2 centre() const {
        double r = num(p, "rot", 0) * M_PI / 180, w = num(p, "w", 100), h = num(p, "h", 100);
        return P2(num(p, "x", 0) + w / 2 * std::cos(r) - h / 2 * std::sin(r), num(p, "y", 0) + w / 2 * std::sin(r) + h / 2 * std::cos(r));
    }
    void setCentre(P2 c) {
        double r = num(p, "rot", 0) * M_PI / 180, w = num(p, "w", 100), h = num(p, "h", 100);
        p["x"] = c.X() - (w / 2 * std::cos(r) - h / 2 * std::sin(r)); p["y"] = c.Y() - (w / 2 * std::sin(r) + h / 2 * std::cos(r));
    }
    bool inside(P2 q) const {
        double r = num(p, "rot", 0) * M_PI / 180, dx = q.X() - num(p, "x", 0), dy = q.Y() - num(p, "y", 0);
        double u = dx * std::cos(r) + dy * std::sin(r), v = -dx * std::sin(r) + dy * std::cos(r);
        return u >= 0 && v >= 0 && u <= num(p, "w", 100) && v <= num(p, "h", 100);
    }
    bool onDrag(App& app, const ViewInput& in) override {
        if (!havePlane || !p.contains("blob")) return false;
        if (calStage == 1 || calStage == 2) return true;   // picking calibration points, not moving the image
        P2 q; if (!hit(app, in, q)) return false;
        if (in.dragStart) {
            P2 q0; ViewInput i0 = in; i0.mx = in.dragX0; i0.my = in.dragY0;
            if (!hit(app, i0, q0) || !inside(q0)) return false;
            dragging = true; dragOff = P2(q0.X() - num(p, "x", 0), q0.Y() - num(p, "y", 0));
        }
        if (!dragging) return false;
        p["x"] = q.X() - dragOff.X(); p["y"] = q.Y() - dragOff.Y();
        if (in.dragEnd) dragging = false;
        app.requestRedraw();
        return true;
    }

    std::unique_ptr<ModelState> prev;
    bool inPreview = false;
    const ModelState* preview() override {
        if (!havePlane || !p.contains("blob") || inPreview) return nullptr;
        inPreview = true;   // displayState() asks the tool for its preview: without the guard this recursed forever
        prev = std::make_unique<ModelState>(App::get().displayState());
        inPreview = false;
        CanvasObj c; c.id = -99; c.blob = jget(p, "blob", std::string()); c.plane = plane();
        c.name = "Canvas"; if (fid >= 0) if (Feature* f = App::get().doc().feature(fid)) c.name = f->name;
        c.x = num(p, "x", 0); c.y = num(p, "y", 0); c.w = num(p, "w", 100); c.h = num(p, "h", 100); c.rot = num(p, "rot", 0);
        c.flipX = jget(p, "flipX", false); c.flipY = jget(p, "flipY", false); c.alpha = (float)num(p, "alpha", 0.6);
        if (fid >= 0) prev->canvases.erase(std::remove_if(prev->canvases.begin(), prev->canvases.end(), [&](const CanvasObj& o) { return o.fid == fid; }), prev->canvases.end());
        prev->canvases.push_back(c);
        return prev.get();
    }

    // typed field (expressions / parameters allowed) on a plain number
    static bool field(const char* label, double& v, ExprKind k) {
        json t = {{"v", v}};
        ImGui::PushID(label);   // every field edits key "v": the label keeps their widget ids apart
        bool ch = k == ExprKind::Length ? W::length(label, t, "v") : k == ExprKind::Angle ? W::angle(label, t, "v") : W::number(label, t, "v");
        ImGui::PopID();
        if (!ch) return false;
        if (t["v"].is_number()) v = t["v"].get<double>();
        else { double r; if (!Expr::eval(t["v"].get<std::string>(), k, r)) return false; v = r; }
        return true;
    }
    void panel(App&) override {
        if (!havePlane) { W::hint("Select a plane in the browser or the viewport, or a planar face."); return; }
        if (!p.contains("blob")) return;
        if (!fname.empty()) ImGui::TextDisabled("%s", fname.c_str());
        float a = (float)num(p, "alpha", 0.6) * 100.f;
        ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Opacity"); ImGui::SameLine(ImGui::GetWindowWidth() * 0.42f); ImGui::SetNextItemWidth(-1);
        if (ImGui::SliderFloat("##alpha", &a, 2.f, 100.f, "%.0f %%")) p["alpha"] = a / 100.0;
        P2 c = centre();
        double w = num(p, "w", 100), h = num(p, "h", 100), bw = num(p, "baseW", w);
        bool lock = jget(p, "keepAspect", true);
        double pct = bw > 1e-9 ? w / bw * 100 : 100;
        if (field("Scale %", pct, ExprKind::Scalar) && pct > 1e-6) {
            double f = pct / 100 * bw / w; w *= f; h *= f;
            p["w"] = w; p["h"] = h; setCentre(c);
        }
        double nw = w, nh = h;
        if (field("Width", nw, ExprKind::Length) && nw > 1e-9) { if (lock) nh = h * nw / w; p["w"] = nw; p["h"] = nh; setCentre(c); }
        else if (field("Height", nh, ExprKind::Length) && nh > 1e-9) { if (lock) nw = w * nh / h; p["w"] = nw; p["h"] = nh; setCentre(c); }
        if (ImGui::Checkbox("Lock aspect ratio", &lock)) p["keepAspect"] = lock;
        double cx = c.X(), cy = c.Y();
        if (field("Centre X", cx, ExprKind::Length)) setCentre(P2(cx, cy));
        if (field("Centre Y", cy, ExprKind::Length)) setCentre(P2(cx, cy));
        double rot = num(p, "rot", 0);
        if (field("Rotation", rot, ExprKind::Angle)) { p["rot"] = rot; setCentre(c); }
        W::check("Flip horizontal", p, "flipX"); W::check("Flip vertical", p, "flipY");
        W::hint("Drag the image in the viewport to move it. PNG transparency is kept.");
        // ---- calibrate with two points (wheelbase, overall length, any known distance)
        ImGui::Separator();
        ImGui::TextColored(ui::colv("accent"), "CALIBRATE");
        if (calStage == 0) {
            if (ImGui::Button("Pick 2 points##cal", ImVec2(-1, 0))) calStage = 1;
            ui::uiMark("canvas:calibrate");
            W::hint("Scale and place the image by a known distance: click two points on it (e.g. the front and rear axle - the wheelbase), then type the real distance.");
        } else if (calStage < 3) {
            ImGui::TextWrapped("%s", calStage == 1 ? "Click point 1 on the image (e.g. the front axle centre)" : "Click point 2 (e.g. the rear axle centre)");
            if (ImGui::Button("Cancel##cal")) calStage = 0;
        } else {
            double cur = std::hypot(calB.X() - calA.X(), calB.Y() - calA.Y());
            ImGui::TextDisabled("Picked: %s apart", fmtLen(cur, true).c_str());
            field("Known distance", calDist, ExprKind::Length);
            field("Point 1 X", calAX, ExprKind::Length);
            field("Point 1 Y", calAY, ExprKind::Length);
            if (ImGui::Button("Apply##cal") && cur > 1e-9 && calDist > 1e-9) {
                double f = calDist / cur, x = num(p, "x", 0), y = num(p, "y", 0);
                double dx = calAX - calA.X(), dy = calAY - calA.Y();
                p["x"] = calA.X() + (x - calA.X()) * f + dx; p["y"] = calA.Y() + (y - calA.Y()) * f + dy;
                p["w"] = num(p, "w", 100) * f; p["h"] = num(p, "h", 100) * f;
                calB = P2(calA.X() + (calB.X() - calA.X()) * f + dx, calA.Y() + (calB.Y() - calA.Y()) * f + dy);
                calA = P2(calAX, calAY);
                App::get().requestRedraw();
            }
            ui::uiMark("canvas:apply");
            ImGui::SameLine(); if (ImGui::Button("Pick again##cal")) calStage = 1;
            ImGui::SameLine(); if (ImGui::Button("Done##cal")) calStage = 0;
        }
    }
    void overlay(App& app, ImDrawList* dl, DrawCtx&) override {
        if (!havePlane || calStage < 2) return;
        gp_Ax3 ax = plane();
        auto S2 = [&](P2 q, ImVec2& o) { gp_Pnt w = toWorld(ax, q.X(), q.Y()); return app.toScreen(V3(w.X(), w.Y(), w.Z()), o); };
        ImVec2 a, b; bool ha = S2(calA, a), hb = calStage >= 3 && S2(calB, b);
        ImU32 c = ui::col("accent");
        if (ha && hb) dl->AddLine(a, b, c, 2.0f);
        float r = 7 * S().uiScale;
        if (ha) { dl->AddCircle(a, r, c, 20, 2.5f); dl->AddText(ImVec2(a.x + r + 2, a.y - r - 12), c, "1"); }
        if (hb) { dl->AddCircle(b, r, c, 20, 2.5f); dl->AddText(ImVec2(b.x + r + 2, b.y - r - 12), c, "2"); }
    }
    bool ok(App& app) override {
        if (!havePlane || !p.contains("blob")) return true;
        if (fid >= 0) { app.doc().updateFeature(fid, p); app.doc().state(); app.afterModelChange(); return true; }
        // finishing the sketch ends (deletes) this tool, so it happens next frame with a copy of the canvas parameters
        // (0.0.11 fix: the canvas used to be added with empty parameters - an invisible canvas - when inserted from a sketch)
        json pp = p; std::string name = app.doc().uniqueName("Canvas"); App* a = &app;
        if (app.inSketch()) { app.deferred.push_back([a, pp, name] { if (a->inSketch()) a->finishSketch(true); a->addFeature("canvas", name, pp); }); return true; }
        app.addFeature("canvas", name, pp);
        return true;
    }
    std::string status() override {
        if (calStage == 1) return "Calibrate: click point 1 on the image";
        if (calStage == 2) return "Calibrate: click point 2 on the image";
        return havePlane ? "Adjust the reference image (drag to move), then OK" : "Select a plane or a planar face for the image";
    }
};

std::unique_ptr<Tool> makeCanvasTool() { return std::make_unique<CanvasTool>(); }

} // namespace c4d
