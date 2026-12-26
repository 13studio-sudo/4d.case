// 4D CASE — FORM workspace tools: primitives, Edit Form (gizmo on cage
// vertices/edges/faces), topology edits, creases, symmetry, convert.
#include "tools/Tools.h"
#include "app/App.h"
#include "kernel/Features.h"
#include "core/Log.h"
#include "core/Util.h"
#include "ui/UI.h"
#include "ImGuizmo.h"
#include <cmath>
#include <map>
#include <BRepAdaptor_Curve.hxx>
#include <BRepTools.hxx>
#include <GCPnts_UniformAbscissa.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Wire.hxx>
#include <BRepAdaptor_CompCurve.hxx>

namespace c4d {

static int s_formCounter = 9000000;

static void ensureForm(App& app) { if (!app.inForm()) app.beginForm(-1); }

// cage generated Z-up; rotate it to the design's up axis
static void orient(App& app, FormCage& c) {
    char a = app.upAxis();
    if (a == 'Z') return;
    for (int i = 0; i < c.nv(); i++) {
        double x = c.v[3 * i], y = c.v[3 * i + 1], z = c.v[3 * i + 2];
        if (a == 'Y') { c.v[3 * i + 1] = z; c.v[3 * i + 2] = -y; }       // Z -> Y
        else { c.v[3 * i] = z; c.v[3 * i + 2] = -x; }                    // Z -> X
    }
}

static FormObj* formById(App& app, int id) { if (!app.inForm()) return nullptr; for (auto& f : app.form()->forms) if (f.id == id) return &f; return nullptr; }

// vertex indices selected on each form (from vertex / edge / face picks)
static std::map<int, std::set<int>> selectedVerts(App& app) {
    std::map<int, std::set<int>> out;
    for (auto& s : app.sel()) {
        FormObj* f = formById(app, s.owner); if (!f) continue;
        if (s.kind == PK::FormVert) out[f->id].insert(s.sub);
        else if (s.kind == PK::FormEdge) { auto E = f->cage.edges(); if (s.sub >= 0 && s.sub < (int)E.size()) { out[f->id].insert(E[s.sub].first); out[f->id].insert(E[s.sub].second); } }
        else if (s.kind == PK::FormFace && s.sub >= 0 && s.sub < (int)f->cage.f.size()) for (int v : f->cage.f[s.sub]) out[f->id].insert(v);
        else if (s.kind == PK::Body) for (int i = 0; i < f->cage.nv(); i++) out[f->id].insert(i);
    }
    return out;
}

// faces along world X / Y / Z -> generator counts (the cage is built Z-up, then turned to the design's up axis)
static void genCounts(App& app, int wx, int wy, int wz, int& gx, int& gy, int& gz) {
    char a = app.upAxis();
    if (a == 'Y') { gx = wx; gy = wz; gz = wy; }
    else if (a == 'X') { gx = wz; gy = wy; gz = wx; }
    else { gx = wx; gy = wy; gz = wz; }
}

static const std::vector<std::pair<std::string, std::string>>& symItems() {
    static const std::vector<std::pair<std::string, std::string>> v = {{"none", "None"}, {"X", "X  (YZ plane)"}, {"Y", "Y  (XZ plane)"}, {"Z", "Z  (XY plane)"}};
    return v;
}
static int symAxis(const json& p) { std::string s = jget(p, "sym", std::string("none")); return s == "X" ? 1 : s == "Y" ? 2 : s == "Z" ? 3 : 0; }

// ================================================================ primitives
class FormPrimTool : public Tool {
public:
    std::string kind;
    json p;
    int tempId = -1;
    explicit FormPrimTool(const std::string& k) : kind(k) {}
    void begin(App& app) override {
        ensureForm(app);
        if (kind == "box") p = {{"w", 40.0}, {"d", 40.0}, {"h", 40.0}, {"fx", 2}, {"fy", 2}, {"fz", 2}, {"sym", "none"}};
        else if (kind == "plane") p = {{"w", 60.0}, {"d", 60.0}, {"fx", 4}, {"fy", 4}, {"sym", "none"}};
        else if (kind == "cylinder") p = {{"dia", 40.0}, {"h", 50.0}, {"around", 8}, {"fz", 2}, {"sym", "none"}};
        else if (kind == "sphere") p = {{"dia", 40.0}, {"fx", 4}, {"fy", 4}, {"fz", 4}, {"sym", "none"}};
        else if (kind == "pipe") p = {{"dia", 8.0}, {"seg", 8}, {"samples", 12}};
        rebuild(app);
    }
    int cnt(const char* k, int def, int lo = 1) { return std::max(lo, std::min(64, (int)std::lround(fval(p, k, def, ExprKind::Scalar)))); }
    FormCage make(App& app) {
        FormCage c;
        int gx = 1, gy = 1, gz = 1;
        if (kind == "box") { genCounts(app, cnt("fx", 2), cnt("fy", 2), cnt("fz", 2), gx, gy, gz); c = FormCage::box(fval(p, "w", 40, ExprKind::Length), fval(p, "d", 40, ExprKind::Length), fval(p, "h", 40, ExprKind::Length), gx, gy, gz); }
        else if (kind == "plane") {
            // the plane lies on the ground plane: its two counts run along the two ground axes
            c = FormCage::plane(fval(p, "w", 60, ExprKind::Length), fval(p, "d", 60, ExprKind::Length), cnt("fx", 4), cnt("fy", 4));
        }
        else if (kind == "cylinder") c = FormCage::cylinder(fval(p, "dia", 40, ExprKind::Length) / 2, fval(p, "h", 50, ExprKind::Length), std::max(4, cnt("around", 8, 4) / 2 * 2), cnt("fz", 2));
        else if (kind == "sphere") { genCounts(app, cnt("fx", 4), cnt("fy", 4), cnt("fz", 4), gx, gy, gz); c = FormCage::sphere(fval(p, "dia", 40, ExprKind::Length) / 2, std::max(1, gx / 2), std::max(1, gy / 2), std::max(1, gz / 2)); }
        else if (kind == "pipe") {
            // ring cage swept along the selected sketch curves
            int seg = std::max(1, (int)fval(p, "seg", 8, ExprKind::Scalar));
            json path = json::array();
            for (auto& s : app.sel()) if (s.kind == PK::SkEnt) path.push_back({{"sk", s.owner}, {"e", s.sub}});
            if (path.empty()) { Log::warn("Pipe: select sketch curves first"); return c; }
            try {
                TopoDS_Wire w = wireOf(app.doc().state(), path);
                BRepAdaptor_CompCurve cc(w);
                int N = std::max(2, (int)fval(p, "samples", 12, ExprKind::Scalar)), S2 = std::max(4, seg);
                double r = fval(p, "dia", 8, ExprKind::Length) / 2;
                for (int i = 0; i <= N; i++) {
                    double t = cc.FirstParameter() + (cc.LastParameter() - cc.FirstParameter()) * i / N;
                    gp_Pnt o; gp_Vec d; cc.D1(t, o, d); if (d.Magnitude() < 1e-12) d = gp_Vec(0, 0, 1);
                    gp_Dir z(d); gp_Dir x = std::fabs(z.Z()) < 0.9 ? gp_Dir(gp_Vec(z).Crossed(gp_Vec(0, 0, 1))) : gp_Dir(1, 0, 0); gp_Dir y = z.Crossed(x);
                    for (int k = 0; k < S2; k++) { double a = 2 * M_PI * k / S2; c.addV(o.X() + r * (cos(a) * x.X() + sin(a) * y.X()), o.Y() + r * (cos(a) * x.Y() + sin(a) * y.Y()), o.Z() + r * (cos(a) * x.Z() + sin(a) * y.Z())); }
                }
                for (int i = 0; i < N; i++) for (int k = 0; k < S2; k++) { int a = i * S2 + k, b = i * S2 + (k + 1) % S2; c.f.push_back({a, b, b + S2, a + S2}); }
            } catch (std::exception& e) { Log::warn("Pipe: %s", e.what()); }
            return c;
        }
        orient(app, c);
        c.setSymmetry(symAxis(p));
        return c;
    }
    void rebuild(App& app) {
        FormSession* fs = app.form(); if (!fs) return;
        FormObj* o = formById(app, tempId);
        if (!o) { FormObj n; n.id = tempId = s_formCounter++; n.name = std::string(1, (char)toupper(kind[0])) + kind.substr(1); fs->forms.push_back(n); o = &fs->forms.back(); }
        o->cage = make(app); o->mesh.reset();
        app.requestRedraw();
    }
    void panel(App& app) override {
        bool ch = false;
        if (p.contains("w")) ch |= W::length("Width", p, "w");
        if (p.contains("d")) ch |= W::length("Depth", p, "d");
        if (p.contains("h")) ch |= W::length("Height", p, "h");
        if (p.contains("dia")) ch |= W::length("Diameter", p, "dia");
        if (p.contains("around")) ch |= W::number("Faces around", p, "around");
        if (kind == "plane") { ch |= W::number("Faces (width)", p, "fx"); ch |= W::number("Faces (depth)", p, "fy"); }
        else {
            if (p.contains("fx")) ch |= W::number("Faces X", p, "fx");
            if (p.contains("fy")) ch |= W::number("Faces Y", p, "fy");
            if (p.contains("fz")) ch |= W::number(kind == "cylinder" ? "Faces along height" : "Faces Z", p, "fz");
        }
        if (p.contains("seg")) ch |= W::number("Faces", p, "seg");
        if (p.contains("samples")) ch |= W::number("Sections", p, "samples");
        if (p.contains("sym")) ch |= W::combo("Symmetry", p, "sym", symItems());
        if (ch) rebuild(app);
    }
    void cancel(App& app) override {
        if (FormSession* fs = app.form()) fs->forms.erase(std::remove_if(fs->forms.begin(), fs->forms.end(), [&](const FormObj& f) { return f.id == tempId; }), fs->forms.end());
    }
    bool ok(App& app) override { app.formCheckpoint(tempId); return true; }
    std::string status() override { return "Set the size, the faces along X / Y / Z and the symmetry, then OK. Edit Form shapes it."; }
};

// ================================================================ profile based (extrude / revolve / sweep / loft)
class FormFromProfileTool : public Tool {
public:
    std::string kind; json p = {{"dist", 40.0}, {"n", 16}, {"angle", 360.0}, {"steps", 8}};
    std::vector<Sel> profiles; Sel axis; std::vector<Sel> path;
    explicit FormFromProfileTool(const std::string& k) : kind(k) {}
    void begin(App& app) override { ensureForm(app); }
    unsigned pickMask(App&) override { return PM_Profile | PM_SkEnt | PM_CAxis | PM_Edge; }
    bool showProfiles(App&) override { return true; }
    bool selects() override { return false; }
    bool onClick(App&, const ViewInput& in) override {
        Sel h = in.hover;
        if (h.kind == PK::Profile) { auto it = std::find(profiles.begin(), profiles.end(), h); if (it != profiles.end()) profiles.erase(it); else profiles.push_back(h); }
        else if (h.kind == PK::CAxis || (kind == "revolve" && (h.kind == PK::SkEnt || h.kind == PK::Edge))) axis = h;
        else if (h.kind == PK::SkEnt || h.kind == PK::Edge) path.push_back(h);
        return true;
    }
    std::vector<gp_Pnt> ring(App& app, const Sel& s, int n) {
        std::vector<gp_Pnt> pts;
        const SketchObj* so = app.displayState().sketch(s.owner); if (!so || s.sub >= (int)so->profiles.size()) return pts;
        TopoDS_Wire w = BRepTools::OuterWire(so->profiles[s.sub]);
        BRepAdaptor_CompCurve cc(w);
        for (int i = 0; i < n; i++) { double t = cc.FirstParameter() + (cc.LastParameter() - cc.FirstParameter()) * i / n; pts.push_back(cc.Value(t)); }
        return pts;
    }
    void panel(App&) override {
        W::selButton("Profiles", (int)profiles.size(), true);
        if (kind == "revolve") W::selButton("Axis", axis.valid() ? 1 : 0, false);
        if (kind == "sweep") W::selButton("Path", (int)path.size(), false);
        W::number("Faces around", p, "n");
        if (kind == "extrude") W::length("Distance", p, "dist");
        if (kind == "revolve") { W::angle("Angle", p, "angle"); W::number("Steps", p, "steps"); }
        if (kind == "sweep") W::number("Steps", p, "steps");
    }
    bool ok(App& app) override {
        if (profiles.empty()) { Log::warn("select a sketch profile"); return false; }
        int n = std::max(4, (int)fval(p, "n", 16, ExprKind::Scalar) / 4 * 4);
        FormCage c;
        std::vector<std::vector<gp_Pnt>> rings;
        if (kind == "extrude" || kind == "loft") {
            if (kind == "extrude") {
                auto r0 = ring(app, profiles[0], n); if (r0.empty()) return false;
                const SketchObj* so = app.displayState().sketch(profiles[0].owner);
                gp_Vec d = gp_Vec(so->plane.Direction()) * fval(p, "dist", 40, ExprKind::Length);
                auto r1 = r0; for (auto& q : r1) q.Translate(d);
                rings = {r0, r1};
            } else for (auto& s : profiles) { auto r = ring(app, s, n); if (!r.empty()) rings.push_back(r); }
        } else if (kind == "revolve") {
            gp_Ax1 ax; json ref = axis.kind == PK::CAxis ? json{{"c", axis.owner}} : axis.kind == PK::SkEnt ? json{{"sk", axis.owner}, {"e", axis.sub}} : json();
            if (!axisOf(app.displayState(), ref, ax)) { Log::warn("select an axis"); return false; }
            auto r0 = ring(app, profiles[0], n); int steps = std::max(3, (int)fval(p, "steps", 8, ExprKind::Scalar));
            double tot = fval(p, "angle", 360, ExprKind::Angle) * M_PI / 180; bool full = std::fabs(tot) >= 2 * M_PI - 1e-6;
            for (int k = 0; k < (full ? steps : steps + 1); k++) { gp_Trsf t; t.SetRotation(ax, tot * k / steps); auto r = r0; for (auto& q : r) q.Transform(t); rings.push_back(r); }
            if (full) { // close the loop
                int base = 0; (void)base;
            }
        } else if (kind == "sweep") {
            json pj = json::array(); for (auto& s : path) pj.push_back(s.kind == PK::SkEnt ? json{{"sk", s.owner}, {"e", s.sub}} : json{{"edge", GeomRef::make(app.doc().state(), s).toJson()}});
            if (pj.empty()) { Log::warn("select a path"); return false; }
            TopoDS_Wire w = wireOf(app.doc().state(), pj); BRepAdaptor_CompCurve cc(w);
            auto r0 = ring(app, profiles[0], n); int steps = std::max(2, (int)fval(p, "steps", 8, ExprKind::Scalar));
            gp_Pnt o0 = cc.Value(cc.FirstParameter());
            for (int k = 0; k <= steps; k++) { gp_Pnt o = cc.Value(cc.FirstParameter() + (cc.LastParameter() - cc.FirstParameter()) * k / steps); auto r = r0; gp_Trsf t; t.SetTranslation(o0, o); for (auto& q : r) q.Transform(t); rings.push_back(r); }
        }
        if (rings.size() < 2) { Log::warn("not enough sections"); return false; }
        for (auto& r : rings) for (auto& q : r) c.addV(q.X(), q.Y(), q.Z());
        bool loop = kind == "revolve" && std::fabs(fval(p, "angle", 360, ExprKind::Angle)) >= 360 - 1e-6;
        int R = (int)rings.size();
        for (int i = 0; i < (loop ? R : R - 1); i++) for (int k = 0; k < n; k++) {
            int i2 = (i + 1) % R;
            c.f.push_back({i * n + k, i * n + (k + 1) % n, i2 * n + (k + 1) % n, i2 * n + k});
        }
        if (!loop) {   // caps as n-gons
            std::vector<int> a, b; for (int k = 0; k < n; k++) { a.push_back(n - 1 - k); b.push_back((R - 1) * n + k); }
            c.f.push_back(a); c.f.push_back(b);
        }
        FormObj o; o.id = s_formCounter++; o.name = "Form " + kind; o.cage = c;
        app.formCheckpoint();
        app.form()->forms.push_back(o);
        return true;
    }
};

// ================================================================ edge loops / rings
void formSelectLoop(App& app, const Sel& e, bool ring, bool add) {
    FormObj* f = formById(app, e.owner); if (!f || e.kind != PK::FormEdge) return;
    std::vector<int> es = ring ? f->cage.edgeRing(e.sub) : f->cage.edgeLoop(e.sub);
    if (!add) app.tab().sel.clear();
    for (int i : es) app.tab().sel.insert(Sel{PK::FormEdge, f->id, i});
    if (app.tool) app.tool->onSelection(app);
    Log::info("%s: %d edges", ring ? "Edge ring" : "Edge loop", (int)es.size());
    app.requestRedraw();
}

// selected cage edges per form
static std::map<int, std::vector<std::pair<int, int>>> selectedEdges(App& app) {
    std::map<int, std::vector<std::pair<int, int>>> out;
    std::map<int, std::vector<std::pair<int, int>>> cache;
    for (auto& s : app.sel()) {
        if (s.kind != PK::FormEdge) continue;
        FormObj* f = formById(app, s.owner); if (!f) continue;
        auto& E = cache[f->id]; if (E.empty()) E = f->cage.edges();
        if (s.sub >= 0 && s.sub < (int)E.size()) out[f->id].push_back(E[s.sub]);
    }
    return out;
}

// crease (sharp) or smooth the given edges; mirrored partners follow
static int setCrease(App& app, const std::map<int, std::vector<std::pair<int, int>>>& edges, bool on) {
    int n = 0;
    for (auto& kv : edges) {
        FormObj* f = formById(app, kv.first); if (!f) continue;
        auto mm = f->cage.mirrorMap();
        for (auto e : kv.second) {
            std::vector<std::pair<int, int>> all{e};
            if (f->cage.symmetry && mm[e.first] >= 0 && mm[e.second] >= 0) all.push_back(FormCage::E(mm[e.first], mm[e.second]));
            for (auto x : all) { if (on) f->cage.crease.insert(x); else f->cage.crease.erase(x); }
            n++;
        }
        f->mesh.reset();
    }
    app.requestRedraw();
    return n;
}

// ================================================================ edit form
class EditFormTool : public Tool {
public:
    bool usesGizmo() override { return true; }
    bool undoKeepsTool() override { return true; }
    bool wantsDigits() override { return false; }
    float M[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    bool using_ = false;
    std::map<int, std::vector<double>> orig;   // form id -> vertex array at drag start
    std::map<int, std::vector<int>> mirror;    // form id -> mirror partner per vertex (drag start)
    std::map<int, std::set<int>> verts;
    std::vector<float> startM;
    V3 pivot;
    json p = {{"filter", "all"}, {"extrude", 10.0}};
    std::string filter() const { return jget(p, "filter", std::string("all")); }
    unsigned pickMask(App&) override {
        std::string f = filter();
        if (f == "vertex") return PM_FormVert;
        if (f == "edge") return PM_FormEdge;
        if (f == "face") return PM_FormFace;
        if (f == "body") return PM_Body;
        return PM_FormVert | PM_FormEdge | PM_FormFace;
    }
    // tangency handles: a border vertex's handle mirrors its inner neighbour across it; dragging the handle turns
    // the cross-border tangent (and its length, the tangent weight)
    struct TanH { int form, v, w; };
    std::vector<TanH> hs; int drag = -1;
    std::vector<int> dragMirror;
    bool handlePos(App& app, const TanH& h, V3& V, V3& H) {
        FormObj* f = formById(app, h.form); if (!f || h.v >= f->cage.nv() || h.w >= f->cage.nv()) return false;
        auto& c = f->cage.v; V = V3(c[3 * h.v], c[3 * h.v + 1], c[3 * h.v + 2]);
        H = V * 2 - V3(c[3 * h.w], c[3 * h.w + 1], c[3 * h.w + 2]); return true;
    }
    int hitHandle(App& app, double mx, double my) {
        Camera& c = app.tab().cam; int best = -1; double bd = 10.0 * S().uiScale;
        for (int i = 0; i < (int)hs.size(); i++) {
            V3 V, H; double x, y; if (!handlePos(app, hs[i], V, H) || !c.project(H, x, y)) continue;
            double d = std::hypot(x - mx, y - my); if (d < bd) { bd = d; best = i; }
        }
        return best;
    }
    void begin(App& app) override { ensureForm(app); onSelection(app); }
    void onSelection(App& app) override {
        verts = selectedVerts(app);
        hs.clear(); int nsel = 0; for (auto& kv : verts) nsel += (int)kv.second.size();
        if (nsel <= 64) for (auto& kv : verts) if (FormObj* f = formById(app, kv.first)) for (int v : kv.second) { int w = f->cage.tangentHandle(v); if (w >= 0) hs.push_back({kv.first, v, w}); }
        V3 c; int n = 0;
        for (auto& kv : verts) if (FormObj* f = formById(app, kv.first)) for (int v : kv.second) { c += V3(f->cage.v[3 * v], f->cage.v[3 * v + 1], f->cage.v[3 * v + 2]); n++; }
        pivot = n ? c / n : V3();
        float t[3] = {(float)pivot.x, (float)pivot.y, (float)pivot.z}, r[3] = {0, 0, 0}, sc[3] = {1, 1, 1};
        ImGuizmo::RecomposeMatrixFromComponents(t, r, sc, M);
    }
    bool onClick(App& app, const ViewInput& in) override { return hitHandle(app, in.mx, in.my) >= 0 || ImGuizmo::IsOver(); }
    bool onDrag(App& app, const ViewInput& in) override {
        if (in.dragStart && drag < 0) {
            drag = hitHandle(app, in.dragX0, in.dragY0);
            if (drag >= 0) { app.formCheckpoint(); if (FormObj* f = formById(app, hs[drag].form)) dragMirror = f->cage.mirrorMap(); }
        }
        if (drag >= 0 && drag < (int)hs.size()) {
            V3 V, H; FormObj* f = formById(app, hs[drag].form);
            if (f && handlePos(app, hs[drag], V, H)) {
                V3 n = app.tab().cam.forward(); double dn = in.rayD.dot(n);
                if (std::fabs(dn) > 1e-9) {
                    V3 q = in.rayO + in.rayD * ((H - in.rayO).dot(n) / dn), W = V * 2 - q;
                    FormCage& cg = f->cage; int w = hs[drag].w;
                    cg.v[3 * w] = W.x; cg.v[3 * w + 1] = W.y; cg.v[3 * w + 2] = W.z;
                    if (cg.symmetry >= 1 && cg.symmetry <= 3 && w < (int)dragMirror.size()) {
                        int ax = cg.symmetry - 1, pt = dragMirror[w];
                        if (pt == w) cg.v[3 * w + ax] = cg.symOff;
                        else if (pt >= 0) { for (int k = 0; k < 3; k++) cg.v[3 * pt + k] = cg.v[3 * w + k]; cg.v[3 * pt + ax] = 2 * cg.symOff - cg.v[3 * w + ax]; }
                    }
                    f->mesh.reset(); app.requestRedraw();
                }
            }
            if (in.dragEnd) drag = -1;
            return true;
        }
        return ImGuizmo::IsOver() || ImGuizmo::IsUsing();
    }
    void setFilter(App& app, const char* f) {
        p["filter"] = f;
        // keep only what the new filter can pick
        std::string k = f;
        for (auto it = app.tab().sel.begin(); it != app.tab().sel.end();) {
            bool keep = k == "all" ? it->kind != PK::Body : k == "vertex" ? it->kind == PK::FormVert : k == "edge" ? it->kind == PK::FormEdge
                      : k == "face" ? it->kind == PK::FormFace : it->kind == PK::Body;
            if (keep) ++it; else it = app.tab().sel.erase(it);
        }
        onSelection(app); app.requestRedraw();
    }
    void overlay(App& app, ImDrawList* dl, DrawCtx&) override {
        Camera& c = app.tab().cam;
        float us = S().uiScale;
        auto scr = [&](const V3& p, ImVec2& o) { double x, y; if (!c.project(p, x, y)) return false; o = ImVec2(app.vpX + (float)x, app.vpY + (float)y); return true; };
        // G marks: G0 red (sharp), G1 orange (tangent), G2 yellow (curvature); unmarked = G3 flow
        static const ImU32 gc[3] = {IM_COL32(230, 72, 72, 255), IM_COL32(255, 122, 24, 255), IM_COL32(242, 201, 76, 255)};
        if (app.form()) for (auto& o : app.form()->forms) {
            if (!o.visible) continue;
            auto line = [&](std::pair<int, int> e, int g) {
                if (e.first >= o.cage.nv() || e.second >= o.cage.nv()) return;
                auto& v = o.cage.v; ImVec2 a, b;
                if (scr(V3(v[3 * e.first], v[3 * e.first + 1], v[3 * e.first + 2]), a) && scr(V3(v[3 * e.second], v[3 * e.second + 1], v[3 * e.second + 2]), b)) dl->AddLine(a, b, gc[g], 2.5f * us);
            };
            for (auto& e : o.cage.crease) line(e, 0);
            for (auto& kv : o.cage.creaseW) if (kv.second > 0) line(kv.first, kv.second >= 1 ? 1 : 2);
        }
        for (int i = 0; i < (int)hs.size(); i++) {
            V3 V, H; ImVec2 a, b;
            if (!handlePos(app, hs[i], V, H) || !scr(V, a) || !scr(H, b)) continue;
            dl->AddLine(a, b, IM_COL32(230, 72, 72, 255), 1.6f * us);
            dl->AddCircleFilled(b, (i == drag ? 6.0f : 4.5f) * us, IM_COL32(59, 178, 115, 255));
            dl->AddCircle(b, 6.5f * us, IM_COL32(20, 20, 20, 200), 0, 1.0f);
        }
        if (verts.empty()) return;
        float view[16], proj[16]; c.view().toFloat(view); c.proj().toFloat(proj);
        ImGuizmo::SetDrawlist(dl); ImGuizmo::SetOrthographic(!c.persp); ImGuizmo::SetRect(app.vpX, app.vpY, app.vpW, app.vpH);
        float before[16]; memcpy(before, M, sizeof M);
        gizmoStyle();
        float snap[3];
        // one gizmo: arrows / planes move, rings rotate, the end boxes scale
        if (app.suppressGizmo) ImGuizmo::Enable(false);   // a double-click on an edge selects its loop, it does not drag
        bool changed = ImGuizmo::Manipulate(view, proj, ImGuizmo::OPERATION(ImGuizmo::TRANSLATE | ImGuizmo::ROTATE | ImGuizmo::SCALEU), ImGuizmo::WORLD, M, nullptr, gizmoSnap(snap));
        ImGuizmo::Enable(true);
        bool now = ImGuizmo::IsUsing();
        if (now && !using_) {   // drag start: undo step + snapshot
            app.formCheckpoint();
            orig.clear(); mirror.clear();
            for (auto& kv : verts) if (FormObj* f = formById(app, kv.first)) { orig[kv.first] = f->cage.v; mirror[kv.first] = f->cage.mirrorMap(); }
            startM = std::vector<float>(before, before + 16);
        }
        using_ = now;
        if (changed && !orig.empty() && startM.size() == 16) {
            M4 a, b; for (int i = 0; i < 16; i++) { a.m[i] = M[i]; b.m[i] = startM[i]; }
            M4 d = a * b.inverse();
            for (auto& kv : verts) {
                FormObj* f = formById(app, kv.first); if (!f || !orig.count(kv.first)) continue;
                auto& ov = orig[kv.first]; auto& mm = mirror[kv.first];
                FormCage& cg = f->cage;
                if ((int)ov.size() != (int)cg.v.size()) continue;
                for (int v : kv.second) {
                    V3 q = d.point(V3(ov[3 * v], ov[3 * v + 1], ov[3 * v + 2]));
                    cg.v[3 * v] = q.x; cg.v[3 * v + 1] = q.y; cg.v[3 * v + 2] = q.z;
                }
                if (cg.symmetry >= 1 && cg.symmetry <= 3) {
                    int ax = cg.symmetry - 1;
                    for (int v : kv.second) {
                        int pt = v < (int)mm.size() ? mm[v] : -1;
                        if (pt == v) cg.v[3 * v + ax] = cg.symOff;                    // stays on the mirror plane
                        else if (pt >= 0 && !kv.second.count(pt)) {
                            for (int k = 0; k < 3; k++) cg.v[3 * pt + k] = cg.v[3 * v + k];
                            cg.v[3 * pt + ax] = 2 * cg.symOff - cg.v[3 * v + ax];
                        }
                    }
                }
                f->mesh.reset();
            }
            app.requestRedraw();
        }
    }
    void panel(App& app) override {
        int n = 0; for (auto& kv : verts) n += (int)kv.second.size();
        // selection filter
        ImGui::TextUnformatted("Select");
        static const char* keys[] = {"vertex", "edge", "face", "body", "all"};
        static const char* labels[] = {"Vertex", "Edge", "Face", "Body", "All"};
        std::string cur = filter();
        float bw = (ImGui::GetContentRegionAvail().x - 4 * 2) / 5;
        for (int i = 0; i < 5; i++) {
            if (i) ImGui::SameLine(0, 2);
            bool on = cur == keys[i];
            if (on) ImGui::PushStyleColor(ImGuiCol_Button, ui::colv("accent", 0.55f));
            if (ImGui::Button(labels[i], ImVec2(bw, 0))) setFilter(app, keys[i]);
            if (on) ImGui::PopStyleColor();
        }
        W::selButton("Vertices", n, true);
        auto edges = selectedEdges(app);
        int ne = 0; for (auto& kv : edges) ne += (int)kv.second.size();
        if (ne) {
            Sel first; for (auto& s : app.sel()) if (s.kind == PK::FormEdge) { first = s; break; }
            if (ImGui::Button("Edge loop")) formSelectLoop(app, first, false, true);
            ImGui::SameLine(); if (ImGui::Button("Edge ring")) formSelectLoop(app, first, true, true);
            ImGui::SameLine(); if (ImGui::Button("Crease")) { app.formCheckpoint(); Log::info("Creased %d edges", setCrease(app, selectedEdges(app), true)); }
            ImGui::SameLine(); if (ImGui::Button("UnCrease")) { app.formCheckpoint(); Log::info("Smoothed %d edges", setCrease(app, selectedEdges(app), false)); }
        }
        std::map<int, std::vector<int>> faces;
        for (auto& s : app.sel()) if (s.kind == PK::FormFace) faces[s.owner].push_back(s.sub);
        if (ne || !faces.empty()) {
            // continuity of the marked edges, or of a marked area's border (G3 also fairs the area)
            ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Continuity"); ImGui::SameLine(ImGui::GetWindowWidth() * 0.42f);
            static const char* tip[4] = {"G0  sharp: position only (crease)", "G1  tangent: firm blend, curvature jumps", "G2  curvature continuous: soft blend",
                                         "G3  ultra-smooth: curvature rate continuous; fairs the vertices (Class-A conversion keeps it)"};
            for (int g = 0; g < 4; g++) {
                if (g) ImGui::SameLine(0, 2);
                if (ImGui::SmallButton(strf(" G%d ##gc%d", g, g).c_str())) {
                    app.formCheckpoint(); int n = 0;
                    for (auto& kv : edges) if (FormObj* f = formById(app, kv.first)) { f->cage.setContinuity(kv.second, g); n += (int)kv.second.size(); f->mesh.reset(); }
                    for (auto& kv : faces) if (FormObj* f = formById(app, kv.first)) {
                        std::map<std::pair<int, int>, int> cnt, all; std::vector<int> fv;
                        for (auto& q : f->cage.f) for (size_t k = 0; k < q.size(); k++) all[FormCage::E(q[k], q[(k + 1) % q.size()])]++;
                        for (int fi : kv.second) { if (fi < 0 || fi >= (int)f->cage.f.size()) continue; auto& q = f->cage.f[fi];
                            for (size_t k = 0; k < q.size(); k++) { cnt[FormCage::E(q[k], q[(k + 1) % q.size()])]++; fv.push_back(q[k]); } }
                        std::vector<std::pair<int, int>> es; for (auto& e : cnt) if (e.second == 1 && all[e.first] == 2) es.push_back(e.first);
                        f->cage.setContinuity(es, g); if (g == 3) f->cage.fair(fv);
                        n += (int)es.size(); f->mesh.reset();
                    }
                    Log::info("G%d on %d edges", g, n); onSelection(app); app.requestRedraw();
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip[g]);
            }
        }
        if (!faces.empty()) {
            W::length("Extrude distance", p, "extrude");
            if (ImGui::Button("Extrude selected faces")) {
                app.formCheckpoint();
                for (auto& kv : faces) if (FormObj* f = formById(app, kv.first)) { f->cage.extrudeFaces(kv.second, fval(p, "extrude", 10, ExprKind::Length)); f->mesh.reset(); }
                onSelection(app);
            }
        }
        ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Smooth preview"); ImGui::SameLine(ImGui::GetWindowWidth() * 0.42f);
        for (int lv = 1; lv <= 3; lv++) { if (lv > 1) ImGui::SameLine(0, 2); if (ImGui::SmallButton(strf(" %d ##sp%d", lv, lv).c_str())) app.setFormDisplay(lv); }
        if (!hs.empty()) W::hint("Green handles on border vertices: drag to set the tangent across the border (direction and weight).");
        W::hint("Arrows / planes move, rings rotate, end boxes scale. Shift = steps. Ctrl+Z undoes.");
    }
    bool ok(App&) override { return true; }
    std::string status() override { return "Edit Form: drag the gizmo. Double-click an edge = loop.  1 / 2 / 3 = cage / smooth + cage / smooth"; }
};

// ================================================================ one-shot topology tools
class FormOpTool : public Tool {
public:
    std::string kind; json p = {{"t", 0.5}, {"thick", 2.0}, {"count", 6}, {"axis", "X"}};
    explicit FormOpTool(const std::string& k) : kind(k) {}
    bool undoKeepsTool() override { return true; }
    bool wantsDigits() override { return kind == "insertedge" || kind == "thicken" || kind == "circi" || kind == "circd"; }
    void begin(App& app) override {
        ensureForm(app);
        if (kind == "fillhole") {
            app.formCheckpoint();
            for (auto& f : app.form()->forms) { size_t n = f.cage.f.size(); f.cage.fillHole(); if (f.cage.f.size() != n) { f.mesh.reset(); Log::info("Hole filled"); break; } }
            done = true;
        }
        if (kind == "clearsym") { app.formCheckpoint(); for (auto& f : app.form()->forms) { f.cage.symmetry = 0; f.cage.circular = 0; } Log::info("Symmetry cleared"); done = true; }
        if (kind == "crease" || kind == "uncrease") {
            auto e = selectedEdges(app);
            if (!e.empty()) {   // edges picked first: apply to them right away
                app.formCheckpoint();
                int n = setCrease(app, e, kind == "crease");
                Log::info("%s %d edges", kind == "crease" ? "Creased" : "Smoothed", n);
                done = true;
            }
        }
    }
    unsigned pickMask(App&) override {
        if (kind == "insertedge" || kind == "insertpoint" || kind == "bevel" || kind == "crease" || kind == "uncrease") return PM_FormEdge;
        if (kind == "weld") return PM_FormVert;
        if (kind == "subdivide" || kind == "bridge") return PM_FormFace;
        return PM_FormVert | PM_FormEdge | PM_FormFace | PM_Body;
    }
    bool onClick(App& app, const ViewInput& in) override {
        Sel h = in.hover; FormObj* f = formById(app, h.owner);
        if (!f) return false;
        auto E = f->cage.edges();
        bool edits = (h.kind == PK::FormEdge && (kind == "insertedge" || kind == "bevel" || kind == "insertpoint" || kind == "crease" || kind == "uncrease"))
                  || (h.kind == PK::FormFace && kind == "subdivide");
        if (edits) app.formCheckpoint();
        if (h.kind == PK::FormEdge && h.sub < (int)E.size()) {
            auto e = E[h.sub];
            if (kind == "crease" || kind == "uncrease") { setCrease(app, {{f->id, {e}}}, kind == "crease"); return true; }
            if (kind == "insertedge") { f->cage.insertEdgeLoop(e.first, e.second, fval(p, "t", 0.5, ExprKind::Scalar)); f->mesh.reset(); app.clearSelection(); return true; }
            if (kind == "bevel") { f->cage.bevelEdge(e.first, e.second, 0.2); f->mesh.reset(); app.clearSelection(); return true; }
            if (kind == "insertpoint") {
                int nv = f->cage.nv(); f->cage.addV((f->cage.v[3 * e.first] + f->cage.v[3 * e.second]) / 2, (f->cage.v[3 * e.first + 1] + f->cage.v[3 * e.second + 1]) / 2, (f->cage.v[3 * e.first + 2] + f->cage.v[3 * e.second + 2]) / 2);
                for (auto& poly : f->cage.f) for (size_t i = 0; i < poly.size(); i++) { int a = poly[i], b = poly[(i + 1) % poly.size()]; if (FormCage::E(a, b) == e) { poly.insert(poly.begin() + i + 1, nv); break; } }
                f->mesh.reset(); return true;
            }
        }
        if (h.kind == PK::FormFace && kind == "subdivide") { f->cage.subdivideFaces({h.sub}); f->mesh.reset(); app.clearSelection(); return true; }
        return false;
    }
    void panel(App& app) override {
        if (kind == "insertedge") W::number("Position 0..1", p, "t");
        if (kind == "thicken") W::length("Thickness", p, "thick");
        if (kind == "circi" || kind == "circd") W::number("Count", p, "count");
        if (kind == "mirrori" || kind == "mirrord") W::combo("Plane normal", p, "axis", {{"X", "X (YZ plane)"}, {"Y", "Y"}, {"Z", "Z"}});
        W::hint(status().c_str());
        (void)app;
    }
    std::string status() override {
        static const std::map<std::string, std::string> h = {{"insertedge", "Click an edge to insert an edge loop"}, {"subdivide", "Click faces (or select, then OK)"},
            {"insertpoint", "Click an edge to insert a point"}, {"bridge", "Select two faces with equal vertex count, OK"}, {"weld", "Select vertices, OK to merge"},
            {"crease", "Click edges to make them sharp (or select edges, then Crease)"}, {"uncrease", "Click edges to smooth them again"}, {"bevel", "Click an edge to bevel"},
            {"thicken", "OK thickens the selected (open) form"}, {"mirrori", "OK makes the form symmetric about the plane"}, {"circi", "OK sets circular symmetry"},
            {"mirrord", "OK adds a mirrored copy"}, {"circd", "OK adds rotated copies"}};
        auto it = h.find(kind); return it == h.end() ? "" : it->second;
    }
    FormObj* target(App& app) {
        for (auto& s : app.sel()) if (FormObj* f = formById(app, s.owner)) return f;
        return app.form() && !app.form()->forms.empty() ? &app.form()->forms.back() : nullptr;
    }
    bool ok(App& app) override {
        if (kind == "crease" || kind == "uncrease") {
            auto e = selectedEdges(app);
            if (!e.empty()) { app.formCheckpoint(); setCrease(app, e, kind == "crease"); }
            app.clearSelection();
            return true;
        }
        FormObj* f = target(app); if (!f) return true;
        if (kind != "fillhole" && kind != "clearsym") app.formCheckpoint();
        int ax = std::string(jget(p, "axis", std::string("X"))) == "Y" ? 1 : std::string(jget(p, "axis", std::string("X"))) == "Z" ? 2 : 0;
        if (kind == "subdivide") { std::vector<int> fs; for (auto& s : app.sel()) if (s.kind == PK::FormFace && s.owner == f->id) fs.push_back(s.sub); f->cage.subdivideFaces(fs); }
        else if (kind == "weld") {
            std::vector<int> vs; for (auto& s : app.sel()) if (s.kind == PK::FormVert && s.owner == f->id) vs.push_back(s.sub);
            if (vs.size() >= 2) {
                double c[3] = {0, 0, 0}; for (int v : vs) for (int k = 0; k < 3; k++) c[k] += f->cage.v[3 * v + k];
                for (int v : vs) for (int k = 0; k < 3; k++) f->cage.v[3 * v + k] = c[k] / vs.size();
                f->cage.weld(1e-9);
            } else f->cage.weld(0.01);
        } else if (kind == "bridge") {
            std::vector<int> fs; for (auto& s : app.sel()) if (s.kind == PK::FormFace && s.owner == f->id) fs.push_back(s.sub);
            if (fs.size() == 2 && f->cage.f[fs[0]].size() == f->cage.f[fs[1]].size()) {
                auto a = f->cage.f[fs[0]], b = f->cage.f[fs[1]]; size_t n = a.size();
                // align b to a by nearest start vertex, reversed orientation
                std::reverse(b.begin(), b.end());
                size_t best = 0; double bd = 1e300;
                for (size_t k = 0; k < n; k++) { double d = 0; for (int q = 0; q < 3; q++) d += std::pow(f->cage.v[3 * a[0] + q] - f->cage.v[3 * b[k] + q], 2); if (d < bd) { bd = d; best = k; } }
                std::rotate(b.begin(), b.begin() + best, b.end());
                f->cage.deleteFaces(fs);
                for (size_t k = 0; k < n; k++) f->cage.f.push_back({a[k], a[(k + 1) % n], b[(k + 1) % n], b[k]});
            } else Log::warn("Bridge needs two faces with the same number of vertices");
        } else if (kind == "thicken") {
            double t = fval(p, "thick", 2, ExprKind::Length);
            FormCage& c = f->cage; int n = c.nv();
            std::vector<double> N(n * 3, 0.0);
            for (auto& poly : c.f) for (size_t i = 0; i < poly.size(); i++) {
                int a = poly[i], b = poly[(i + 1) % poly.size()], d = poly[(i + poly.size() - 1) % poly.size()];
                double ux = c.v[3 * b] - c.v[3 * a], uy = c.v[3 * b + 1] - c.v[3 * a + 1], uz = c.v[3 * b + 2] - c.v[3 * a + 2];
                double vx = c.v[3 * d] - c.v[3 * a], vy = c.v[3 * d + 1] - c.v[3 * a + 1], vz = c.v[3 * d + 2] - c.v[3 * a + 2];
                N[3 * a] += uy * vz - uz * vy; N[3 * a + 1] += uz * vx - ux * vz; N[3 * a + 2] += ux * vy - uy * vx;
            }
            for (int i = 0; i < n; i++) { double l = std::sqrt(N[3 * i] * N[3 * i] + N[3 * i + 1] * N[3 * i + 1] + N[3 * i + 2] * N[3 * i + 2]); if (l < 1e-12) l = 1; c.addV(c.v[3 * i] - N[3 * i] / l * t, c.v[3 * i + 1] - N[3 * i + 1] / l * t, c.v[3 * i + 2] - N[3 * i + 2] / l * t); }
            std::map<std::pair<int, int>, int> cnt; for (auto& poly : c.f) for (size_t i = 0; i < poly.size(); i++) cnt[FormCage::E(poly[i], poly[(i + 1) % poly.size()])]++;
            size_t nf = c.f.size();
            for (size_t fi = 0; fi < nf; fi++) {
                auto poly = c.f[fi]; std::vector<int> inner; for (auto it = poly.rbegin(); it != poly.rend(); ++it) inner.push_back(*it + n);
                c.f.push_back(inner);
                for (size_t i = 0; i < poly.size(); i++) { int a = poly[i], b = poly[(i + 1) % poly.size()]; if (cnt[FormCage::E(a, b)] == 1) c.f.push_back({b, a, a + n, b + n}); }
            }
        } else if (kind == "mirrori") {
            f->cage.setSymmetry(ax + 1);
            // make it symmetric: mirror the positive half onto the negative half
            for (int i = 0; i < f->cage.nv(); i++) if (f->cage.v[3 * i + ax] > f->cage.symOff + 1e-6) f->cage.applySymmetry(i);
            Log::info("Mirror symmetry on — edits are mirrored");
        } else if (kind == "circi") { f->cage.circular = std::max(2, (int)fval(p, "count", 6, ExprKind::Scalar)); Log::info("Circular symmetry set to %d", f->cage.circular); }
        else if (kind == "mirrord") {
            FormObj o = *f; o.id = s_formCounter++; o.name = f->name + " mirror"; o.mesh.reset();
            for (int i = 0; i < o.cage.nv(); i++) o.cage.v[3 * i + ax] = -o.cage.v[3 * i + ax];
            for (auto& poly : o.cage.f) std::reverse(poly.begin(), poly.end());
            app.form()->forms.push_back(o);
        } else if (kind == "circd") {
            int n = std::max(2, (int)fval(p, "count", 6, ExprKind::Scalar));
            V3 up = app.worldUp(); FormObj base = *f;
            for (int k = 1; k < n; k++) {
                FormObj o = base; o.id = s_formCounter++; o.name = base.name + strf(" %d", k); o.mesh.reset();
                Quat q = Quat::axisAngle(up, 2 * M_PI * k / n);
                for (int i = 0; i < o.cage.nv(); i++) { V3 r = q.rotate(V3(o.cage.v[3 * i], o.cage.v[3 * i + 1], o.cage.v[3 * i + 2])); o.cage.v[3 * i] = r.x; o.cage.v[3 * i + 1] = r.y; o.cage.v[3 * i + 2] = r.z; }
                app.form()->forms.push_back(o);
            }
        }
        if (FormObj* t2 = target(app)) t2->mesh.reset();
        for (auto& fo : app.form()->forms) fo.mesh.reset();
        app.clearSelection();
        return true;
    }
};

// ================================================================ pencil: points on edges, new edges across a face
class PencilTool : public Tool {
public:
    struct Hit { int form = -1, a = -1, b = -1, vert = -1; double t = 0; V3 p; bool ok() const { return form >= 0; } };
    Hit start, cur; bool drawing = false;
    unsigned pickMask(App&) override { return PM_FormEdge | PM_FormVert; }
    bool selects() override { return false; }
    bool undoKeepsTool() override { return true; }
    bool wantsDigits() override { return false; }
    bool hasPanel() override { return true; }
    void begin(App& app) override { ensureForm(app); }
    static V3 vtx(const FormCage& c, int i) { return V3(c.v[3 * i], c.v[3 * i + 1], c.v[3 * i + 2]); }
    Hit hitAt(App& app, const Sel& h, double mx, double my) {
        Hit r; FormObj* f = formById(app, h.owner); if (!f) return r;
        if (h.kind == PK::FormVert && h.sub >= 0 && h.sub < f->cage.nv()) { r.form = f->id; r.vert = h.sub; r.p = vtx(f->cage, h.sub); return r; }
        if (h.kind != PK::FormEdge) return r;
        auto E = f->cage.edges(); if (h.sub < 0 || h.sub >= (int)E.size()) return r;
        V3 A = vtx(f->cage, E[h.sub].first), B = vtx(f->cage, E[h.sub].second), o, d;
        app.tab().cam.ray(mx, my, o, d);
        // closest point of the cursor ray to the edge
        V3 u = B - A, w0 = A - o;
        double a = u.dot(u), b = u.dot(d), c = d.dot(d), dd = u.dot(w0), e = d.dot(w0), den = a * c - b * b;
        double t = den > 1e-12 ? (b * e - c * dd) / den : 0.5;
        t = std::max(0.0, std::min(1.0, t));
        r.form = f->id; r.a = E[h.sub].first; r.b = E[h.sub].second;
        if (t < 0.03) { r.vert = r.a; r.p = A; return r; }
        if (t > 0.97) { r.vert = r.b; r.p = B; return r; }
        r.t = t; r.p = A + u * t;
        return r;
    }
    // the vertex for a hit (splits the edge when needed); mirrored when the form is symmetric
    int realize(FormCage& c, const Hit& h, const std::vector<int>& mm, int* partner) {
        *partner = -1;
        if (h.vert >= 0) { if (c.symmetry && h.vert < (int)mm.size()) *partner = mm[h.vert]; return h.vert; }
        int pa = c.symmetry && h.a < (int)mm.size() ? mm[h.a] : -1, pb = c.symmetry && h.b < (int)mm.size() ? mm[h.b] : -1;
        int v = c.splitEdge(h.a, h.b, h.t);
        if (pa >= 0 && pb >= 0 && FormCage::E(pa, pb) != FormCage::E(h.a, h.b)) *partner = c.splitEdge(pa, pb, h.t);
        else if (pa >= 0 && pb >= 0) *partner = v;
        return v;
    }
    void onMove(App& app, const ViewInput& in) override { if (!drawing) cur = hitAt(app, in.hover, in.mx, in.my); }
    bool onClick(App& app, const ViewInput& in) override {
        Hit h = hitAt(app, in.hover, in.mx, in.my);
        if (!h.ok() || h.vert >= 0) return h.ok();
        FormObj* f = formById(app, h.form); if (!f) return false;
        app.formCheckpoint();
        auto mm = f->cage.mirrorMap(); int partner;
        realize(f->cage, h, mm, &partner);
        f->mesh.reset(); app.requestRedraw();
        Log::info("Point added");
        return true;
    }
    bool onDrag(App& app, const ViewInput& in) override {
        if (in.dragStart) {
            Sel h0 = app.renderer.pickAt((int)in.dragX0, (int)in.dragY0, nullptr, std::max(3, (int)(5 * S().uiScale)));
            start = hitAt(app, h0, in.dragX0, in.dragY0);
            drawing = start.ok();
            cur = Hit();
            return drawing;
        }
        if (!drawing) return false;
        // the viewport does not refresh its hover while dragging: pick under the cursor here
        Sel hs = app.renderer.pickAt((int)in.mx, (int)in.my, nullptr, std::max(3, (int)(5 * S().uiScale)));
        Hit h = hitAt(app, hs, in.mx, in.my);
        cur = h.ok() && h.form == start.form ? h : Hit();
        if (!cur.ok()) { V3 o, d; app.tab().cam.ray(in.mx, in.my, o, d); double t = (start.p - o).dot(d); cur.p = o + d * t; cur.form = -1; }
        if (in.dragEnd) {
            drawing = false;
            if (!cur.ok()) { Log::warn("Pencil: end the stroke on an edge or a point of the same form"); return true; }
            FormObj* f = formById(app, start.form); if (!f) return true;
            if (start.vert >= 0 && start.vert == cur.vert) return true;
            if (start.vert < 0 && cur.vert < 0 && FormCage::E(start.a, start.b) == FormCage::E(cur.a, cur.b)) { Log::warn("Pencil: start and end are on the same edge"); return true; }
            std::string before = app.formSnapshot();
            app.formCheckpoint();
            FormCage& c = f->cage;
            auto mm = c.mirrorMap();
            int pa, pb;
            int va = realize(c, start, mm, &pa);
            Hit e2 = cur;
            int vb = realize(c, e2, mm, &pb);
            bool okk = c.splitFace(va, vb);
            if (okk && c.symmetry && pa >= 0 && pb >= 0 && !(pa == va && pb == vb)) c.splitFace(pa, pb);
            if (!okk) {
                app.formRestore(before); app.form()->undo.pop_back();
                Log::warn("Pencil: both ends must lie on the same face");
            } else Log::info("Edge added");
            if (FormObj* f2 = formById(app, start.form)) f2->mesh.reset();
            start = Hit(); app.requestRedraw();
        }
        return true;
    }
    void overlay(App& app, ImDrawList* dl, DrawCtx&) override {
        Camera& c = app.tab().cam;
        auto scr = [&](const V3& p, ImVec2& o) { double x, y; if (!c.project(p, x, y)) return false; o = ImVec2(app.vpX + (float)x, app.vpY + (float)y); return true; };
        ImU32 acc = ui::col("accent");
        ImVec2 a, b;
        if (drawing && start.ok() && scr(start.p, a)) {
            dl->AddCircleFilled(a, 4.5f * S().uiScale, acc);
            if (scr(cur.p, b)) { dl->AddLine(a, b, acc, 2.0f * S().uiScale); dl->AddCircleFilled(b, 4.5f * S().uiScale, cur.ok() ? acc : ui::col("textDim")); }
        } else if (cur.ok() && scr(cur.p, a)) {
            dl->AddCircle(a, 5.5f * S().uiScale, acc, 0, 2.0f);
            dl->AddCircleFilled(a, 2.5f * S().uiScale, acc);
        }
    }
    void panel(App&) override { W::hint("Click an edge to add a point. Press on an edge and drag to another edge (or point) of the same face to draw a new edge."); }
    bool ok(App&) override { return true; }
    std::string status() override { return "Pencil: click an edge = new point;  drag edge to edge = new edge"; }
};

std::unique_ptr<Tool> makeFormTool(const std::string& k) {
    if (k == "box" || k == "plane" || k == "cylinder" || k == "sphere" || k == "pipe") return std::make_unique<FormPrimTool>(k);
    if (k == "extrude" || k == "revolve" || k == "sweep" || k == "loft") return std::make_unique<FormFromProfileTool>(k);
    if (k == "face") return std::make_unique<FormPrimTool>("plane");
    if (k == "edit") return std::make_unique<EditFormTool>();
    if (k == "pencil") return std::make_unique<PencilTool>();
    return std::make_unique<FormOpTool>(k);
}

void formConvert(App& app, bool classA) {
    if (app.inForm()) app.finishForm(true);
    json ids = json::array();
    for (auto& s : app.sel()) if (s.kind == PK::Body) for (auto& f : app.doc().state().forms) if (f.id == s.owner) ids.push_back(f.id);
    if (ids.empty()) for (auto& f : app.doc().state().forms) ids.push_back(f.id);
    if (ids.empty()) { Log::warn("No form bodies to convert"); return; }
    app.addFeature("formconvert", app.doc().uniqueName(classA ? "Class-A" : "Convert"), {{"forms", ids}, {"levels", 2}, {"classa", classA}});
}

} // namespace c4d
