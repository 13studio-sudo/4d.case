#include "kernel/Sketch.h"
#include "core/Log.h"
#include <cmath>
#include <map>
#include <set>
#include <algorithm>
#include <functional>

#include <gp_Circ.hxx>
#include <gp_Elips.hxx>
#include <gp_Pln.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepAlgoAPI_Splitter.hxx>
#include <GeomAPI_Interpolate.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_BezierCurve.hxx>
#include <TColgp_HArray1OfPnt.hxx>
#include <TColgp_Array1OfPnt.hxx>
#include <TColStd_Array1OfReal.hxx>
#include <TColStd_Array1OfInteger.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include "kernel/Measure.h"
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <Bnd_Box.hxx>
#include <BRepBndLib.hxx>
#include <TopTools_ListOfShape.hxx>

namespace c4d {

bool SkCon::isDim() const {
    return t == "distance" || t == "hdistance" || t == "vdistance" || t == "length" || t == "radius" ||
           t == "diameter" || t == "angle" || t == "pointLineDist";
}

SkPt* SketchData::pt(int id) { for (auto& p : pts) if (p.id == id) return &p; return nullptr; }
const SkPt* SketchData::pt(int id) const { for (auto& p : pts) if (p.id == id) return &p; return nullptr; }
SkEnt* SketchData::ent(int id) { for (auto& e : ents) if (e.id == id) return &e; return nullptr; }
const SkEnt* SketchData::ent(int id) const { for (auto& e : ents) if (e.id == id) return &e; return nullptr; }
SkCon* SketchData::con(int id) { for (auto& c : cons) if (c.id == id) return &c; return nullptr; }

int SketchData::addPt(double x, double y) { SkPt p; p.id = next++; p.x = x; p.y = y; pts.push_back(p); return p.id; }
int SketchData::addLine(int a, int b, bool c) { SkEnt e; e.id = next++; e.t = SkT::Line; e.p = {a, b}; e.cons = c; ents.push_back(e); return e.id; }
int SketchData::addCircle(int c, double r, bool cs) { SkEnt e; e.id = next++; e.t = SkT::Circle; e.p = {c}; e.r = r; e.cons = cs; ents.push_back(e); return e.id; }
int SketchData::addArc(int c, int s, int en, bool cs) { SkEnt e; e.id = next++; e.t = SkT::Arc; e.p = {c, s, en}; e.cons = cs; ents.push_back(e); return e.id; }
int SketchData::addEllipse(int c, int m, double minor, bool cs) { SkEnt e; e.id = next++; e.t = SkT::Ellipse; e.p = {c, m}; e.r2 = minor; e.cons = cs; ents.push_back(e); return e.id; }
int SketchData::addSpline(const std::vector<int>& p, bool ctrl, bool cs) { SkEnt e; e.id = next++; e.t = SkT::Spline; e.p = p; e.ctrl = ctrl; e.cons = cs; ents.push_back(e); return e.id; }
int SketchData::addPoint(int p) { SkEnt e; e.id = next++; e.t = SkT::Point; e.p = {p}; ents.push_back(e); return e.id; }
int SketchData::addConic(int s, int en, int apex, double rho) { SkEnt e; e.id = next++; e.t = SkT::Conic; e.p = {s, en, apex}; e.rho = rho; ents.push_back(e); return e.id; }
int SketchData::addCon(const std::string& t, std::vector<int> a, double v) { SkCon c; c.id = next++; c.t = t; c.a = std::move(a); c.v = v; cons.push_back(c); return c.id; }

void SketchData::removeCon(int id) { cons.erase(std::remove_if(cons.begin(), cons.end(), [&](const SkCon& c) { return c.id == id; }), cons.end()); }

void SketchData::removeOrphans() {
    std::set<int> used;
    for (auto& e : ents) for (int p : e.p) used.insert(p);
    pts.erase(std::remove_if(pts.begin(), pts.end(), [&](const SkPt& p) { return !used.count(p.id); }), pts.end());
    std::set<int> alive;
    for (auto& p : pts) alive.insert(p.id);
    for (auto& e : ents) alive.insert(e.id);
    cons.erase(std::remove_if(cons.begin(), cons.end(), [&](const SkCon& c) {
        for (int a : c.a) if (!alive.count(a)) return true; return false; }), cons.end());
}

void SketchData::removeEnt(int id) {
    ents.erase(std::remove_if(ents.begin(), ents.end(), [&](const SkEnt& e) { return e.id == id; }), ents.end());
    removeOrphans();
}

int SketchData::findPointNear(double x, double y, double tol, int exclude) const {
    int best = -1; double bd = tol;
    for (auto& p : pts) {
        if (p.id == exclude) continue;
        double d = std::hypot(p.x - x, p.y - y);
        if (d <= bd) { bd = d; best = p.id; }
    }
    return best;
}

double SketchData::radiusOf(const SkEnt& e) const {
    if (e.t == SkT::Circle) return e.r;
    if (e.t == SkT::Arc) return P(e.p[0]).Distance(P(e.p[1]));
    return 0;
}

static double arcSweep(const gp_Pnt2d& c, const gp_Pnt2d& s, const gp_Pnt2d& e) {
    double a0 = std::atan2(s.Y() - c.Y(), s.X() - c.X()), a1 = std::atan2(e.Y() - c.Y(), e.X() - c.X());
    double sw = a1 - a0; while (sw <= 1e-12) sw += 2 * M_PI; return sw;
}

double SketchData::entLength(const SkEnt& e) const {
    switch (e.t) {
    case SkT::Line: return P(e.p[0]).Distance(P(e.p[1]));
    case SkT::Circle: return 2 * M_PI * e.r;
    case SkT::Arc: return radiusOf(e) * arcSweep(P(e.p[0]), P(e.p[1]), P(e.p[2]));
    default: { auto t = tess(e, 128); double L = 0; for (size_t i = 1; i < t.size(); i++) L += t[i - 1].Distance(t[i]); return L; }
    }
}

// ---------------------------------------------------------------- tessellation
std::vector<gp_Pnt2d> SketchData::tess(const SkEnt& e, int seg) const {
    std::vector<gp_Pnt2d> out;
    auto ok = [&](int i) { return i < (int)e.p.size() && pt(e.p[i]); };
    switch (e.t) {
    case SkT::Line: if (ok(1)) { out.push_back(P(e.p[0])); out.push_back(P(e.p[1])); } break;
    case SkT::Point: if (ok(0)) out.push_back(P(e.p[0])); break;
    case SkT::Circle: if (ok(0)) { auto c = P(e.p[0]); for (int i = 0; i <= seg; i++) { double a = 2 * M_PI * i / seg; out.emplace_back(c.X() + e.r * cos(a), c.Y() + e.r * sin(a)); } } break;
    case SkT::Arc: if (ok(2)) {
        auto c = P(e.p[0]), s = P(e.p[1]); double r = c.Distance(s);
        double a0 = atan2(s.Y() - c.Y(), s.X() - c.X()), sw = arcSweep(c, s, P(e.p[2]));
        int n = std::max(4, (int)(seg * sw / (2 * M_PI)));
        for (int i = 0; i <= n; i++) { double a = a0 + sw * i / n; out.emplace_back(c.X() + r * cos(a), c.Y() + r * sin(a)); }
    } break;
    case SkT::Ellipse: if (ok(1)) {
        auto c = P(e.p[0]), m = P(e.p[1]); double R = c.Distance(m), rot = atan2(m.Y() - c.Y(), m.X() - c.X());
        for (int i = 0; i <= seg; i++) { double a = 2 * M_PI * i / seg; double x = R * cos(a), y = e.r2 * sin(a);
            out.emplace_back(c.X() + x * cos(rot) - y * sin(rot), c.Y() + x * sin(rot) + y * cos(rot)); }
    } break;
    case SkT::Conic: if (ok(2)) {
        auto s = P(e.p[0]), en = P(e.p[1]), a = P(e.p[2]); double w = e.rho / std::max(1e-6, 1 - e.rho);
        for (int i = 0; i <= seg; i++) { double t = (double)i / seg, b0 = (1 - t) * (1 - t), b1 = 2 * t * (1 - t) * w, b2 = t * t, d = b0 + b1 + b2;
            out.emplace_back((b0 * s.X() + b1 * a.X() + b2 * en.X()) / d, (b0 * s.Y() + b1 * a.Y() + b2 * en.Y()) / d); }
    } break;
    case SkT::Spline: {
        std::vector<gp_Pnt2d> cp; for (int id : e.p) if (pt(id)) cp.push_back(P(id));
        if (cp.size() < 2) break;
        if (cp.size() == 2) { out = cp; break; }
        if (e.ctrl) {
            // uniform clamped cubic B-spline (de Boor)
            int n = (int)cp.size(), k = std::min(3, n - 1), m = n + k + 1;
            std::vector<double> U(m);
            for (int i = 0; i < m; i++) U[i] = i <= k ? 0 : (i >= n ? 1 : double(i - k) / (n - k));
            int N = seg * 2;
            for (int s = 0; s <= N; s++) {
                double u = std::min(1.0 - 1e-12, (double)s / N);
                int span = k; while (span < n - 1 && U[span + 1] <= u) span++;
                std::vector<gp_Pnt2d> d(k + 1);
                for (int j = 0; j <= k; j++) d[j] = cp[span - k + j];
                for (int r = 1; r <= k; r++) for (int j = k; j >= r; j--) {
                    int i = span - k + j; double den = U[i + k - r + 1] - U[i]; double a = den > 0 ? (u - U[i]) / den : 0;
                    d[j] = gp_Pnt2d((1 - a) * d[j - 1].X() + a * d[j].X(), (1 - a) * d[j - 1].Y() + a * d[j].Y());
                }
                out.push_back(d[k]);
            }
        } else {
            // Catmull-Rom (centripetal-ish) through fit points — display approximation
            int n = (int)cp.size(), per = std::max(8, seg / (n - 1));
            for (int i = 0; i < n - 1; i++) {
                gp_Pnt2d p0 = i > 0 ? cp[i - 1] : cp[i], p1 = cp[i], p2 = cp[i + 1], p3 = i + 2 < n ? cp[i + 2] : cp[i + 1];
                for (int s = 0; s < per; s++) {
                    double t = (double)s / per, t2 = t * t, t3 = t2 * t;
                    double x = 0.5 * ((2 * p1.X()) + (-p0.X() + p2.X()) * t + (2 * p0.X() - 5 * p1.X() + 4 * p2.X() - p3.X()) * t2 + (-p0.X() + 3 * p1.X() - 3 * p2.X() + p3.X()) * t3);
                    double y = 0.5 * ((2 * p1.Y()) + (-p0.Y() + p2.Y()) * t + (2 * p0.Y() - 5 * p1.Y() + 4 * p2.Y() - p3.Y()) * t2 + (-p0.Y() + 3 * p1.Y() - 3 * p2.Y() + p3.Y()) * t3);
                    out.emplace_back(x, y);
                }
            }
            out.push_back(cp.back());
        }
    } break;
    }
    return out;
}

// ---------------------------------------------------------------- json
void ensureSketchOrigin(SketchData& d, const gp_Ax3& plane) {
    gp_Pnt2d o = toSketch(plane, gp_Pnt(0, 0, 0));
    if (SkPt* p = d.pt(d.originPt)) {
        p->x = o.X(); p->y = o.Y(); p->fixed = true;
        bool hasEnt = false; for (auto& e : d.ents) hasEnt |= (e.t == SkT::Point && !e.p.empty() && e.p[0] == d.originPt);
        if (!hasEnt) { int id = d.addPoint(d.originPt); if (SkEnt* e = d.ent(id)) e->proj = true; }
    } else {
        d.originPt = d.addPt(o.X(), o.Y());
        d.pt(d.originPt)->fixed = true;
        int id = d.addPoint(d.originPt);
        if (SkEnt* e = d.ent(id)) e->proj = true;   // drawn like projected geometry
    }
    // X / Y axes through the origin: long fixed construction lines, so a point or a curve can be dimensioned to them
    const double L = 1e5;
    auto axis = [&](int& id, double dx, double dy) {
        SkEnt* e = d.ent(id);
        if (e && e->t == SkT::Line && e->p.size() == 2 && d.pt(e->p[0]) && d.pt(e->p[1])) {
            SkPt* a = d.pt(e->p[0]); SkPt* b = d.pt(e->p[1]);
            a->x = o.X() - dx * L; a->y = o.Y() - dy * L; b->x = o.X() + dx * L; b->y = o.Y() + dy * L; a->fixed = b->fixed = true;
            e->cons = true; e->proj = true;
            return;
        }
        int a = d.addPt(o.X() - dx * L, o.Y() - dy * L), b = d.addPt(o.X() + dx * L, o.Y() + dy * L);
        d.pt(a)->fixed = true; d.pt(b)->fixed = true;
        id = d.addLine(a, b);
        if (SkEnt* n = d.ent(id)) { n->cons = true; n->proj = true; }
    };
    axis(d.axisX, 1, 0);
    axis(d.axisY, 0, 1);
}

json SketchData::toJson() const {
    json j; j["next"] = next; if (originPt >= 0) j["origin"] = originPt;
    if (axisX >= 0 || axisY >= 0) j["axes"] = {axisX, axisY};
    json P = json::array(); for (auto& p : pts) P.push_back({p.id, p.x, p.y, p.fixed});
    json E = json::array();
    for (auto& e : ents) {
        json o = {{"id", e.id}, {"t", (int)e.t}, {"p", e.p}};
        if (e.r) o["r"] = e.r; if (e.r2) o["r2"] = e.r2; if (e.t == SkT::Conic) o["rho"] = e.rho;
        if (e.cons) o["cons"] = true; if (e.ctrl) o["ctrl"] = true; if (e.proj) o["proj"] = true;
        E.push_back(o);
    }
    json C = json::array();
    for (auto& c : cons) { json o = {{"id", c.id}, {"t", c.t}, {"a", c.a}}; if (c.isDim()) { o["v"] = c.v; o["lx"] = c.lx; o["ly"] = c.ly; if (!c.expr.empty()) o["expr"] = c.expr; } C.push_back(o); }
    j["pts"] = P; j["ents"] = E; j["cons"] = C;
    return j;
}

void SketchData::fromJson(const json& j) {
    pts.clear(); ents.clear(); cons.clear();
    next = jget(j, "next", 1);
    originPt = jget(j, "origin", -1);
    axisX = axisY = -1;
    if (j.contains("axes") && j["axes"].is_array() && j["axes"].size() == 2) { axisX = j["axes"].at(0).get<int>(); axisY = j["axes"].at(1).get<int>(); }
    if (j.contains("pts")) for (auto& p : j["pts"]) { SkPt q; q.id = p[0]; q.x = p[1]; q.y = p[2]; q.fixed = p.size() > 3 ? p.at(3).get<bool>() : false; pts.push_back(q); }
    if (j.contains("ents")) for (auto& o : j["ents"]) {
        SkEnt e; e.id = o["id"]; e.t = (SkT)o["t"].get<int>(); e.p = o["p"].get<std::vector<int>>();
        e.r = jget(o, "r", 0.0); e.r2 = jget(o, "r2", 0.0); e.rho = jget(o, "rho", 0.5);
        e.cons = jget(o, "cons", false); e.ctrl = jget(o, "ctrl", false); e.proj = jget(o, "proj", false);
        ents.push_back(e);
    }
    if (j.contains("cons")) for (auto& o : j["cons"]) {
        SkCon c; c.id = o["id"]; c.t = o["t"]; c.a = o["a"].get<std::vector<int>>();
        c.v = jget(o, "v", 0.0); c.lx = jget(o, "lx", 0.0); c.ly = jget(o, "ly", 0.0); c.expr = jget(o, "expr", std::string());
        cons.push_back(c);
    }
    int mx = 0; for (auto& p : pts) mx = std::max(mx, p.id); for (auto& e : ents) mx = std::max(mx, e.id); for (auto& c : cons) mx = std::max(mx, c.id);
    next = std::max(next, mx + 1);
}

// ---------------------------------------------------------------- solver
namespace {
struct Sys {
    SketchData& sk;
    std::vector<double*> vars;          // pointers into sketch data
    std::map<int, int> ptIndex;         // point id -> var index of x (y = +1)
    Sys(SketchData& s) : sk(s) {}

    double X(int pid) const { const SkPt* p = sk.pt(pid); return p ? p->x : 0; }
    double Y(int pid) const { const SkPt* p = sk.pt(pid); return p ? p->y : 0; }
    double R(const SkEnt& e) const { return sk.radiusOf(e); }

    // line direction helpers
    bool lineUV(int eid, double& ax, double& ay, double& ux, double& uy) const {
        const SkEnt* e = sk.ent(eid); if (!e || e->t != SkT::Line) return false;
        ax = X(e->p[0]); ay = Y(e->p[0]); ux = X(e->p[1]) - ax; uy = Y(e->p[1]) - ay; return true;
    }
    bool center(int eid, double& cx, double& cy, double& r) const {
        const SkEnt* e = sk.ent(eid); if (!e || (e->t != SkT::Circle && e->t != SkT::Arc && e->t != SkT::Ellipse)) return false;
        cx = X(e->p[0]); cy = Y(e->p[0]); r = e->t == SkT::Ellipse ? 0 : R(*e); return true;
    }

    void residuals(std::vector<double>& r) const {
        r.clear();
        for (auto& e : sk.ents)  // implicit: arc ends on same radius
            if (e.t == SkT::Arc && e.p.size() == 3) {
                double cx = X(e.p[0]), cy = Y(e.p[0]);
                r.push_back(std::hypot(X(e.p[1]) - cx, Y(e.p[1]) - cy) - std::hypot(X(e.p[2]) - cx, Y(e.p[2]) - cy));
            }
        for (auto& c : sk.cons) eval(c, r);
    }

    void eval(const SkCon& c, std::vector<double>& r) const {
        const auto& a = c.a; const std::string& t = c.t;
        auto n = [&](size_t k) { return a.size() >= k; };
        double ax, ay, ux, uy, bx, by, vx, vy, cx, cy, cr, dx, dy, dr;
        if (t == "coincident" && n(2)) { r.push_back(X(a[0]) - X(a[1])); r.push_back(Y(a[0]) - Y(a[1])); }
        else if (t == "horizontal" && n(1)) {
            if (a.size() == 2 && sk.pt(a[0]) && sk.pt(a[1])) r.push_back(Y(a[0]) - Y(a[1]));
            else if (lineUV(a[0], ax, ay, ux, uy)) r.push_back(uy);
        } else if (t == "vertical" && n(1)) {
            if (a.size() == 2 && sk.pt(a[0]) && sk.pt(a[1])) r.push_back(X(a[0]) - X(a[1]));
            else if (lineUV(a[0], ax, ay, ux, uy)) r.push_back(ux);
        } else if ((t == "parallel" || t == "perpendicular") && n(2)) {
            if (lineUV(a[0], ax, ay, ux, uy) && lineUV(a[1], bx, by, vx, vy)) {
                double l = std::max(1e-9, std::hypot(ux, uy) * std::hypot(vx, vy));
                r.push_back((t == "parallel" ? (ux * vy - uy * vx) : (ux * vx + uy * vy)) / l);
            }
        } else if (t == "tangent" && n(2)) {
            int li = -1, ci = -1;
            for (int k = 0; k < 2; k++) { const SkEnt* e = sk.ent(a[k]); if (!e) continue; if (e->t == SkT::Line) li = a[k]; else ci = a[k]; }
            if (li >= 0 && ci >= 0 && lineUV(li, ax, ay, ux, uy) && center(ci, cx, cy, cr)) {
                double l = std::max(1e-9, std::hypot(ux, uy));
                r.push_back(std::fabs(((cx - ax) * uy - (cy - ay) * ux) / l) - cr);
            } else if (li < 0 && center(a[0], cx, cy, cr) && center(a[1], dx, dy, dr)) {
                double d = std::hypot(dx - cx, dy - cy);
                double ext = d - (cr + dr), in = d - std::fabs(cr - dr);
                r.push_back(std::fabs(ext) < std::fabs(in) ? ext : in);
            }
        } else if (t == "equal" && n(2)) {
            const SkEnt *e0 = sk.ent(a[0]), *e1 = sk.ent(a[1]);
            if (e0 && e1) {
                if (e0->t == SkT::Line && e1->t == SkT::Line) r.push_back(sk.entLength(*e0) - sk.entLength(*e1));
                else r.push_back(R(*e0) - R(*e1));
            }
        } else if (t == "concentric" && n(2)) {
            if (center(a[0], cx, cy, cr) && center(a[1], dx, dy, dr)) { r.push_back(cx - dx); r.push_back(cy - dy); }
        } else if (t == "midpoint" && n(2)) {
            const SkEnt* e = sk.ent(a[1]);
            if (e && e->t == SkT::Line) { r.push_back(X(a[0]) - 0.5 * (X(e->p[0]) + X(e->p[1]))); r.push_back(Y(a[0]) - 0.5 * (Y(e->p[0]) + Y(e->p[1]))); }
        } else if (t == "onCurve" && n(2)) {
            const SkEnt* e = sk.ent(a[1]); double px = X(a[0]), py = Y(a[0]);
            if (e && e->t == SkT::Line && lineUV(a[1], ax, ay, ux, uy)) r.push_back(((px - ax) * uy - (py - ay) * ux) / std::max(1e-9, std::hypot(ux, uy)));
            else if (e && center(a[1], cx, cy, cr) && e->t != SkT::Ellipse) r.push_back(std::hypot(px - cx, py - cy) - cr);
        } else if (t == "symmetric" && n(3)) {
            if (lineUV(a[2], ax, ay, ux, uy)) {
                double mx = 0.5 * (X(a[0]) + X(a[1])), my = 0.5 * (Y(a[0]) + Y(a[1])), l = std::max(1e-9, std::hypot(ux, uy));
                r.push_back(((mx - ax) * uy - (my - ay) * ux) / l);
                r.push_back(((X(a[1]) - X(a[0])) * ux + (Y(a[1]) - Y(a[0])) * uy) / l);
            }
        } else if (t == "distance" && n(2)) r.push_back(std::hypot(X(a[1]) - X(a[0]), Y(a[1]) - Y(a[0])) - c.v);
        else if (t == "hdistance" && n(2)) r.push_back((X(a[1]) - X(a[0])) - c.v);
        else if (t == "vdistance" && n(2)) r.push_back((Y(a[1]) - Y(a[0])) - c.v);
        else if (t == "length" && n(1)) { const SkEnt* e = sk.ent(a[0]); if (e) r.push_back(sk.entLength(*e) - c.v); }
        else if (t == "radius" && n(1)) { const SkEnt* e = sk.ent(a[0]); if (e) r.push_back(R(*e) - c.v); }
        else if (t == "diameter" && n(1)) { const SkEnt* e = sk.ent(a[0]); if (e) r.push_back(2 * R(*e) - c.v); }
        else if (t == "angle" && n(2)) {
            if (lineUV(a[0], ax, ay, ux, uy) && lineUV(a[1], bx, by, vx, vy)) {
                double ang = std::atan2(ux * vy - uy * vx, ux * vx + uy * vy) * 180.0 / M_PI;
                double d = ang - c.v; while (d > 180) d -= 360; while (d < -180) d += 360;
                r.push_back(d * M_PI / 180.0 * 10.0);
            }
        } else if (t == "pointLineDist" && n(2)) {
            if (lineUV(a[1], ax, ay, ux, uy)) r.push_back(((X(a[0]) - ax) * uy - (Y(a[0]) - ay) * ux) / std::max(1e-9, std::hypot(ux, uy)) - c.v);
        }
    }
};

// solve dense symmetric positive system A x = b (Cholesky with fallback)
bool solveSPD(std::vector<double>& A, std::vector<double>& b, int n) {
    for (int j = 0; j < n; j++) {
        double s = A[j * n + j];
        for (int k = 0; k < j; k++) s -= A[j * n + k] * A[j * n + k];
        if (s <= 1e-18) return false;
        double d = std::sqrt(s); A[j * n + j] = d;
        for (int i = j + 1; i < n; i++) {
            double t = A[i * n + j];
            for (int k = 0; k < j; k++) t -= A[i * n + k] * A[j * n + k];
            A[i * n + j] = t / d;
        }
    }
    for (int i = 0; i < n; i++) { double t = b[i]; for (int k = 0; k < i; k++) t -= A[i * n + k] * b[k]; b[i] = t / A[i * n + i]; }
    for (int i = n - 1; i >= 0; i--) { double t = b[i]; for (int k = i + 1; k < n; k++) t -= A[k * n + i] * b[k]; b[i] = t / A[i * n + i]; }
    return true;
}
} // namespace

double SketchData::solve(int dragPt, double tx, double ty, int maxIter) {
    Sys sys(*this);
    // variables: points referenced by constraints (or arcs), circle radii referenced by constraints
    std::set<int> usedPts, usedEnts;
    for (auto& e : ents) if (e.t == SkT::Arc) for (int p : e.p) usedPts.insert(p);
    for (auto& c : cons) for (int id : c.a) {
        if (pt(id)) usedPts.insert(id);
        else if (const SkEnt* e = ent(id)) { usedEnts.insert(id); for (int p : e->p) usedPts.insert(p); }
    }
    if (dragPt >= 0) usedPts.insert(dragPt);
    for (int pid : usedPts) { SkPt* p = pt(pid); if (!p || p->fixed) continue; sys.vars.push_back(&p->x); sys.vars.push_back(&p->y); }
    for (int eid : usedEnts) { SkEnt* e = ent(eid); if (e && e->t == SkT::Circle) sys.vars.push_back(&e->r); if (e && e->t == SkT::Ellipse) sys.vars.push_back(&e->r2); }
    const int n = (int)sys.vars.size();
    if (n == 0) return 0;
    SkPt* drag = dragPt >= 0 ? pt(dragPt) : nullptr;
    const double wDrag = 0.05;
    auto F = [&](std::vector<double>& r) {
        sys.residuals(r);
        if (drag) { r.push_back(wDrag * (drag->x - tx)); r.push_back(wDrag * (drag->y - ty)); }
    };
    std::vector<double> r, r2, J, A, g, x0(n);
    F(r);
    auto norm2 = [](const std::vector<double>& v) { double s = 0; for (double d : v) s += d * d; return s; };
    double f = norm2(r), lambda = 1e-3;
    for (int it = 0; it < maxIter && f > 1e-20; it++) {
        const int m = (int)r.size();
        J.assign((size_t)m * n, 0.0);
        for (int j = 0; j < n; j++) {
            double& xv = *sys.vars[j]; double h = 1e-7 * (1.0 + std::fabs(xv)), keep = xv;
            xv = keep + h; F(r2);
            xv = keep;
            for (int i = 0; i < m && i < (int)r2.size(); i++) J[(size_t)i * n + j] = (r2[i] - r[i]) / h;
        }
        A.assign((size_t)n * n, 0.0); g.assign(n, 0.0);
        for (int i = 0; i < m; i++) {
            const double* Ji = &J[(size_t)i * n];
            for (int a = 0; a < n; a++) { if (Ji[a] == 0) continue; g[a] += Ji[a] * r[i]; for (int b = 0; b <= a; b++) A[a * n + b] += Ji[a] * Ji[b]; }
        }
        for (int a = 0; a < n; a++) for (int b = a + 1; b < n; b++) A[a * n + b] = A[b * n + a];
        bool improved = false;
        for (int tries = 0; tries < 8 && !improved; tries++) {
            std::vector<double> M = A, d(n);
            for (int a = 0; a < n; a++) { M[a * n + a] += lambda * (A[a * n + a] + 1e-9); d[a] = -g[a]; }
            if (!solveSPD(M, d, n)) { lambda *= 10; continue; }
            for (int j = 0; j < n; j++) { x0[j] = *sys.vars[j]; *sys.vars[j] += d[j]; }
            F(r2);
            double f2 = norm2(r2);
            if (f2 < f) { f = f2; r = r2; lambda = std::max(1e-9, lambda / 3); improved = true;
                double step = 0; for (double v : d) step += v * v; if (step < 1e-24) it = maxIter; }
            else { for (int j = 0; j < n; j++) *sys.vars[j] = x0[j]; lambda *= 4; }
        }
        if (!improved) break;
    }
    for (auto& e : ents) if (e.t == SkT::Circle && e.r < 0) e.r = -e.r;
    std::vector<double> rr; sys.residuals(rr);
    double mx = 0; for (double v : rr) mx = std::max(mx, std::fabs(v));
    return mx;
}

int SketchData::dof() const {
    SketchData copy = *this;
    Sys sys(copy);
    for (auto& p : copy.pts) if (!p.fixed) { sys.vars.push_back(&p.x); sys.vars.push_back(&p.y); }
    for (auto& e : copy.ents) { if (e.t == SkT::Circle) sys.vars.push_back(&e.r); if (e.t == SkT::Ellipse) sys.vars.push_back(&e.r2); }
    const int n = (int)sys.vars.size();
    std::vector<double> r, r2; sys.residuals(r);
    const int m = (int)r.size();
    if (!m) return n;
    std::vector<double> J((size_t)m * n);
    for (int j = 0; j < n; j++) {
        double& xv = *sys.vars[j]; double h = 1e-6 * (1 + std::fabs(xv)), keep = xv; xv += h; sys.residuals(r2); xv = keep;
        for (int i = 0; i < m; i++) J[(size_t)i * n + j] = (r2[i] - r[i]) / h;
    }
    int rank = 0;
    std::vector<bool> used(m, false);
    for (int col = 0; col < n && rank < m; col++) {
        int piv = -1; double best = 1e-7;
        for (int i = 0; i < m; i++) if (!used[i] && std::fabs(J[(size_t)i * n + col]) > best) { best = std::fabs(J[(size_t)i * n + col]); piv = i; }
        if (piv < 0) continue;
        used[piv] = true; rank++;
        for (int i = 0; i < m; i++) if (i != piv) {
            double f = J[(size_t)i * n + col] / J[(size_t)piv * n + col];
            if (f != 0) for (int k = col; k < n; k++) J[(size_t)i * n + k] -= f * J[(size_t)piv * n + k];
        }
    }
    return n - rank;
}

double SketchData::measure(const SkCon& c) const {
    auto X = [&](int id) { auto* p = pt(id); return p ? p->x : 0.0; };
    auto Y = [&](int id) { auto* p = pt(id); return p ? p->y : 0.0; };
    const auto& a = c.a;
    if (c.t == "distance" && a.size() >= 2) return std::hypot(X(a[1]) - X(a[0]), Y(a[1]) - Y(a[0]));
    if (c.t == "hdistance" && a.size() >= 2) return X(a[1]) - X(a[0]);
    if (c.t == "vdistance" && a.size() >= 2) return Y(a[1]) - Y(a[0]);
    if ((c.t == "length" || c.t == "radius" || c.t == "diameter") && !a.empty()) {
        const SkEnt* e = ent(a[0]); if (!e) return 0;
        if (c.t == "length") return entLength(*e);
        return c.t == "radius" ? radiusOf(*e) : 2 * radiusOf(*e);
    }
    if (c.t == "angle" && a.size() >= 2) {
        const SkEnt *e0 = ent(a[0]), *e1 = ent(a[1]);
        if (!e0 || !e1 || e0->t != SkT::Line || e1->t != SkT::Line) return 0;
        double ux = X(e0->p[1]) - X(e0->p[0]), uy = Y(e0->p[1]) - Y(e0->p[0]), vx = X(e1->p[1]) - X(e1->p[0]), vy = Y(e1->p[1]) - Y(e1->p[0]);
        return std::atan2(ux * vy - uy * vx, ux * vx + uy * vy) * 180.0 / M_PI;
    }
    if (c.t == "pointLineDist" && a.size() >= 2) {
        const SkEnt* e = ent(a[1]); if (!e || e->t != SkT::Line) return 0;
        double ax = X(e->p[0]), ay = Y(e->p[0]), ux = X(e->p[1]) - ax, uy = Y(e->p[1]) - ay;
        return ((X(a[0]) - ax) * uy - (Y(a[0]) - ay) * ux) / std::max(1e-9, std::hypot(ux, uy));
    }
    return 0;
}

// ---------------------------------------------------------------- OCCT conversion
gp_Pnt2d toSketch(const gp_Ax3& a, const gp_Pnt& p) {
    gp_Vec v(a.Location(), p);
    return gp_Pnt2d(v.Dot(gp_Vec(a.XDirection())), v.Dot(gp_Vec(a.YDirection())));
}

TopoDS_Edge skEdge(const SketchData& sk, const SkEnt& e, const gp_Ax3& pl) {
    auto W = [&](int id) { auto p = sk.P(id); return toWorld(pl, p.X(), p.Y()); };
    gp_Dir N = pl.Direction();
    try {
        switch (e.t) {
        case SkT::Line: {
            gp_Pnt a = W(e.p[0]), b = W(e.p[1]);
            if (a.Distance(b) < 1e-7) return {};
            return BRepBuilderAPI_MakeEdge(a, b).Edge();
        }
        case SkT::Circle: {
            if (e.r < 1e-7) return {};
            gp_Ax2 ax(W(e.p[0]), N, pl.XDirection());
            return BRepBuilderAPI_MakeEdge(gp_Circ(ax, e.r)).Edge();
        }
        case SkT::Arc: {
            auto c = sk.P(e.p[0]), s = sk.P(e.p[1]), en = sk.P(e.p[2]);
            double r = c.Distance(s); if (r < 1e-7) return {};
            gp_Ax2 ax(W(e.p[0]), N, pl.XDirection());
            double a0 = atan2(s.Y() - c.Y(), s.X() - c.X()), sw = arcSweep(c, s, en);
            return BRepBuilderAPI_MakeEdge(gp_Circ(ax, r), a0, a0 + sw).Edge();
        }
        case SkT::Ellipse: {
            auto c = sk.P(e.p[0]), m = sk.P(e.p[1]);
            double R = c.Distance(m), r = e.r2; if (R < 1e-7 || r < 1e-7) return {};
            gp_Dir xd(gp_Vec(W(e.p[0]), W(e.p[1])));
            if (r > R) { std::swap(R, r); xd = gp_Dir(gp_Vec(N).Crossed(gp_Vec(xd))); }
            return BRepBuilderAPI_MakeEdge(gp_Elips(gp_Ax2(W(e.p[0]), N, xd), R, r)).Edge();
        }
        case SkT::Conic: {
            TColgp_Array1OfPnt poles(1, 3); poles(1) = W(e.p[0]); poles(2) = W(e.p[2]); poles(3) = W(e.p[1]);
            TColStd_Array1OfReal w(1, 3); w(1) = 1; w(2) = e.rho / std::max(1e-6, 1 - e.rho); w(3) = 1;
            Handle(Geom_BezierCurve) bz = new Geom_BezierCurve(poles, w);
            return BRepBuilderAPI_MakeEdge(bz).Edge();
        }
        case SkT::Spline: {
            std::vector<gp_Pnt> P3; for (int id : e.p) if (sk.pt(id)) P3.push_back(W(id));
            if (P3.size() < 2) return {};
            if (P3.size() == 2) return BRepBuilderAPI_MakeEdge(P3[0], P3[1]).Edge();
            if (e.ctrl) {
                int n = (int)P3.size(), k = std::min(3, n - 1), nk = n - k + 1;
                TColgp_Array1OfPnt poles(1, n); for (int i = 0; i < n; i++) poles(i + 1) = P3[i];
                TColStd_Array1OfReal knots(1, nk); TColStd_Array1OfInteger mult(1, nk);
                for (int i = 0; i < nk; i++) { knots(i + 1) = double(i) / (nk - 1); mult(i + 1) = (i == 0 || i == nk - 1) ? k + 1 : 1; }
                Handle(Geom_BSplineCurve) bs = new Geom_BSplineCurve(poles, knots, mult, k);
                return BRepBuilderAPI_MakeEdge(bs).Edge();
            }
            Handle(TColgp_HArray1OfPnt) arr = new TColgp_HArray1OfPnt(1, (int)P3.size());
            for (size_t i = 0; i < P3.size(); i++) arr->SetValue((int)i + 1, P3[i]);
            bool closed = P3.front().Distance(P3.back()) < 1e-6;
            if (closed) { arr = new TColgp_HArray1OfPnt(1, (int)P3.size() - 1); for (size_t i = 0; i + 1 < P3.size(); i++) arr->SetValue((int)i + 1, P3[i]); }
            GeomAPI_Interpolate interp(arr, closed, 1e-7);
            interp.Perform();
            if (!interp.IsDone()) return {};
            return BRepBuilderAPI_MakeEdge(interp.Curve()).Edge();
        }
        case SkT::Point: return {};
        }
    } catch (...) {}
    return {};
}

std::vector<TopoDS_Face> skProfiles(const SketchData& sk, const gp_Ax3& pl) {
    std::vector<TopoDS_Face> out;
    TopTools_ListOfShape tools;
    Bnd_Box bb;
    int count = 0;
    for (auto& e : sk.ents) {
        if (e.cons || e.t == SkT::Point) continue;
        TopoDS_Edge ed = skEdge(sk, e, pl);
        if (ed.IsNull()) continue;
        tools.Append(ed); BRepBndLib::Add(ed, bb); count++;
    }
    if (!count) return out;
    double xmin, ymin, zmin, xmax, ymax, zmax; bb.Get(xmin, ymin, zmin, xmax, ymax, zmax);
    double L = 10.0 + 2.0 * std::max({std::fabs(xmin), std::fabs(ymin), std::fabs(zmin), std::fabs(xmax), std::fabs(ymax), std::fabs(zmax)})
               + gp_Pnt(xmin, ymin, zmin).Distance(gp_Pnt(xmax, ymax, zmax));
    gp_Pln pln(pl);
    TopoDS_Face big = BRepBuilderAPI_MakeFace(pln, -L, L, -L, L).Face();
    try {
        BRepAlgoAPI_Splitter sp;
        TopTools_ListOfShape args; args.Append(big);
        sp.SetArguments(args); sp.SetTools(tools);
        sp.SetFuzzyValue(1e-6);
        sp.Build();
        if (!sp.IsDone()) return out;
        struct Item { TopoDS_Face f; double area; gp_Pnt2d c; };
        std::vector<Item> items;
        for (TopExp_Explorer ex(sp.Shape(), TopAbs_FACE); ex.More(); ex.Next()) {
            TopoDS_Face f = TopoDS::Face(ex.Current());
            Bnd_Box fb; BRepBndLib::Add(f, fb);
            double a0, b0, c0, a1, b1, c1; fb.Get(a0, b0, c0, a1, b1, c1);
            // discard the outer remainder (touches the big face boundary)
            gp_Pnt2d lo = toSketch(pl, gp_Pnt(a0, b0, c0)), hi = toSketch(pl, gp_Pnt(a1, b1, c1));
            double ext = std::max({std::fabs(lo.X()), std::fabs(lo.Y()), std::fabs(hi.X()), std::fabs(hi.Y())});
            if (ext > L * 0.98) continue;
            GProp_GProps gp; measure::placeSurface(f, gp);
            items.push_back({f, gp.Mass(), toSketch(pl, gp.CentreOfMass())});
        }
        std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
            if (std::fabs(a.c.X() - b.c.X()) > 1e-6) return a.c.X() < b.c.X();
            if (std::fabs(a.c.Y() - b.c.Y()) > 1e-6) return a.c.Y() < b.c.Y();
            return a.area < b.area; });
        for (auto& it : items) out.push_back(it.f);
    } catch (...) {
        Log::warn("profile detection failed");
    }
    return out;
}

json ax3ToJson(const gp_Ax3& a) {
    const gp_Pnt& o = a.Location(); const gp_Dir& z = a.Direction(); const gp_Dir& x = a.XDirection();
    return json::array({o.X(), o.Y(), o.Z(), z.X(), z.Y(), z.Z(), x.X(), x.Y(), x.Z()});
}
gp_Ax3 jsonToAx3(const json& j) {
    if (!j.is_array() || j.size() < 9) return gp_Ax3();
    try {
        return gp_Ax3(gp_Pnt(j[0], j[1], j[2]), gp_Dir(j[3], j[4], j[5]), gp_Dir(j[6], j[7], j[8]));
    } catch (...) { return gp_Ax3(); }
}

} // namespace c4d
