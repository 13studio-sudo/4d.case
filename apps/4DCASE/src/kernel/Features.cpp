// 4D CASE — feature executors. Each feature type maps to a function that
// transforms a ModelState. Params are JSON so features are scriptable (cmd line,
// Python add-ins, MCP) and serialize into the timeline.
#include <algorithm>
#include "io/IO.h"
#include "io/SceneIO.h"
#include "kernel/Document.h"
#include "kernel/Features.h"
#include "kernel/Part.h"
#include "core/Log.h"
#include "core/Expr.h"
#include "core/Util.h"
#include <cmath>
#include <map>
#include <set>
#include <functional>
#include <sstream>

#include <gp_Pln.hxx>
#include <gp_Circ.hxx>
#include <gp_Lin.hxx>
#include <gp_Trsf.hxx>
#include <gp_GTrsf.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Wire.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Compound.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Iterator.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <BRepTools.hxx>
#include <BinTools.hxx>
#include <chrono>
#include <unordered_map>
#include <BRepLib.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepBuilderAPI_GTransform.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepBuilderAPI_MakeSolid.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRepOffsetAPI_MakePipe.hxx>
#include <BRepOffsetAPI_MakePipeShell.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRepOffsetAPI_MakeThickSolid.hxx>
#include <BRepOffsetAPI_MakeOffsetShape.hxx>
#include <BRepOffsetAPI_DraftAngle.hxx>
#include <BRepOffsetAPI_MakeOffset.hxx>
#include <BRepOffset_MakeOffset.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepFilletAPI_MakeChamfer.hxx>
#include <memory>
#include <Message_Report.hxx>
#include <Message_Alert.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepTopAdaptor_FClass2d.hxx>
#include <ShapeUpgrade_ShapeDivideClosed.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Splitter.hxx>
#include <TColStd_Array1OfInteger.hxx>
#include <TColStd_Array1OfReal.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BOPAlgo_MakerVolume.hxx>
#include <BRepFill.hxx>
#include <BRepFill_Filling.hxx>
#include <LocOpe_DPrism.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <ShapeAnalysis_FreeBounds.hxx>
#include <ShapeFix_Shape.hxx>
#include <BRepCheck_Analyzer.hxx>
#include "kernel/Measure.h"
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <Bnd_Box.hxx>
#include <BRepBndLib.hxx>
#include <Geom_Plane.hxx>
#include <GeomAPI_PointsToBSplineSurface.hxx>
#include <GeomAPI_Interpolate.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <TColgp_HArray1OfPnt.hxx>
#include <Geom_BSplineSurface.hxx>
#include <TColgp_Array2OfPnt.hxx>
#include <Geom_CylindricalSurface.hxx>
#include <Geom2d_Line.hxx>
#include <GeomAPI_ProjectPointOnSurf.hxx>
#include <TopTools_HSequenceOfShape.hxx>
#include <BRepClass3d_SolidClassifier.hxx>

namespace c4d {

// ================================================================ helpers
double fval(const json& p, const char* key, double def, ExprKind kind) {
    auto it = p.find(key);
    if (it == p.end() || it->is_null()) return def;
    auto fit = [&](double v) {      // beyond this the kernel loses its precision, and finding the areas of a sketch does not end
        if (kind == ExprKind::Length && !(std::fabs(v) <= 1e8)) throw std::runtime_error(std::string(key) + ": longer than 100 km (100000000 mm)");
        return v; };
    if (it->is_number()) return fit(it->get<double>());
    if (it->is_string()) { double v; std::string e; if (Expr::eval(it->get<std::string>(), kind, v, &e)) return fit(v); throw std::runtime_error(std::string(key) + ": " + e); }
    return def;
}
static double L(const json& p, const char* k, double d) { return fval(p, k, d, ExprKind::Length); }
static double A(const json& p, const char* k, double d) { return fval(p, k, d, ExprKind::Angle); }
static double N(const json& p, const char* k, double d) { return fval(p, k, d, ExprKind::Scalar); }

static TopoDS_Shape unify(const TopoDS_Shape& s) {
    try { ShapeUpgrade_UnifySameDomain u(s, Standard_True, Standard_True, Standard_False); u.Build(); return u.Shape(); }
    catch (...) { return s; }
}

static std::vector<TopoDS_Shape> solidsOf(const TopoDS_Shape& s) {
    std::vector<TopoDS_Shape> v;
    for (TopExp_Explorer ex(s, TopAbs_SOLID); ex.More(); ex.Next()) v.push_back(ex.Current());
    return v;
}

static bool isSolid(const TopoDS_Shape& s) { return !s.IsNull() && TopExp_Explorer(s, TopAbs_SOLID).More(); }

static TopoDS_Shape compound(const std::vector<TopoDS_Shape>& v) {
    if (v.size() == 1) return v[0];
    TopoDS_Compound c; BRep_Builder b; b.MakeCompound(c);
    for (auto& s : v) b.Add(c, s);
    return c;
}

static bool bboxOverlap(const TopoDS_Shape& a, const TopoDS_Shape& b) {
    Bnd_Box ba, bb; BRepBndLib::Add(a, ba); BRepBndLib::Add(b, bb);
    ba.Enlarge(1e-4); return !ba.IsOut(bb);
}

static TopoDS_Shape cleanTri(TopoDS_Shape s) {
    // copied shapes keep the source triangulation in source coordinates: drop it so the copy is re-meshed in place
    BRepTools::Clean(s);
    return s;
}
static TopoDS_Shape xformCopy(const TopoDS_Shape& s, const gp_Trsf& t) { return cleanTri(BRepBuilderAPI_Transform(s, t, true).Shape()); }

static void setShape(Body& b, const TopoDS_Shape& s) {
    b.shape = s; b.mesh.reset(); b.maps.reset();
    b.surface = !isSolid(s);
}

Body& newBody(ModelState& st, Document& doc, Feature& f, int k, const TopoDS_Shape& s, const std::string& name) {
    Body b; b.id = doc.bodyIdFor(f.id, k); b.ownerFeature = f.id;
    if (Body* ex = st.body(b.id)) if (ex->ownerFeature != f.id) b.id = Document::farBody + (f.id % 100000) * 10000 + k % 10000;      // never write over a body of another feature
    b.name = name.empty() ? strf("Body%d", ++st.bodyCounter) : name;
    setShape(b, s);
    // re-use slot if replay creates the same id twice
    if (Body* ex = st.body(b.id)) { *ex = b; return *ex; }
    st.bodies.push_back(b);
    return st.bodies.back();
}

// a copy (mirror, pattern "new") looks like its source until the user gives it its own appearance
static void inheritLook(Document& doc, int src, int dst) {
    auto it = doc.bodyProps.find(src); if (it == doc.bodyProps.end()) return;
    auto& d = doc.bodyProps[dst];
    if (d.color.a == 0) { d.color = it->second.color; d.material = it->second.material; d.opacity = it->second.opacity; }
}

// one boolean. The OCCT one-shot constructors already build, so the operands go in through SetArguments / SetTools
// (0.0.30 and older built every boolean twice).
static TopoDS_Shape boolOnce(const TopoDS_Shape& a, const TopoDS_Shape& b, const std::string& op, double fuzzy, bool parallel) {
    std::unique_ptr<BRepAlgoAPI_BooleanOperation> x;
    if (op == "join") x.reset(new BRepAlgoAPI_Fuse());
    else if (op == "cut") x.reset(new BRepAlgoAPI_Cut());
    else if (op == "intersect") x.reset(new BRepAlgoAPI_Common());
    else throw std::runtime_error("unknown boolean '" + op + "'");
    TopTools_ListOfShape la, lb; la.Append(a); lb.Append(b);
    x->SetArguments(la); x->SetTools(lb);
    x->SetFuzzyValue(fuzzy); x->SetRunParallel(parallel); x->SetNonDestructive(true);
    x->Build();
    if (!x->IsDone() || x->HasErrors() || x->Shape().IsNull()) {
        std::string why;
        if (x->HasErrors()) {
            const Message_ListOfAlert& al = x->GetReport()->GetAlerts(Message_Fail);
            if (!al.IsEmpty()) why = al.First()->DynamicType()->Name();   // e.g. BOPAlgo_AlertTooFewArguments
        }
        throw std::runtime_error(op + " failed" + (why.empty() ? std::string() : " (" + why + ")"));
    }
    return x->Shape();
}

static TopoDS_Shape fixed(const TopoDS_Shape& s) {
    // the repair ends the program on a shape with an empty part in it (a solid without a shell, a compound with nothing inside)
    for (TopoDS_Iterator it(s); it.More(); it.Next()) if (!TopExp_Explorer(it.Value(), TopAbs_EDGE).More()) return s;
    if (!TopExp_Explorer(s, TopAbs_FACE).More()) return s;
    Handle(ShapeFix_Shape) fx = new ShapeFix_Shape(s);
    fx->SetPrecision(1e-6); fx->SetMaxTolerance(1e-3); fx->Perform();
    return fx->Shape();
}

// The kernel misses a cut that runs all the way round a closed face (a tyre cut flat, a turned vase): it then answers "nothing to cut" or
// leaves half of the shape out, without an error. Points on the faces of both shapes show it: each must be inside, on or outside the result.
static bool goesRound(const TopoDS_Face& f) {
    BRepAdaptor_Surface q(f); const GeomAbs_SurfaceType t = q.GetType();
    return t != GeomAbs_Plane && t != GeomAbs_Cylinder && t != GeomAbs_Cone && t != GeomAbs_Sphere && (q.IsUClosed() || q.IsVClosed());
}
static bool closedFace(const TopoDS_Shape& s) { for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) if (goesRound(TopoDS::Face(ex.Current()))) return true; return false; }
static int faceCount(const TopoDS_Shape& s) { int n = 0; for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) n++; return n; }
static std::vector<gp_Pnt> facePoints(const TopoDS_Shape& s) {      // those of the closed faces first
    std::vector<gp_Pnt> out, rest; const int nf = faceCount(s), step = std::max(1, nf / 60), k = nf < 12 ? 3 : nf < 40 ? 2 : 1; int i = 0;
    for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face f = TopoDS::Face(ex.Current()); const bool round = goesRound(f); if (i++ % step && !round) continue; if (out.size() > 60) break;
        try { double u0, u1, v0, v1; BRepTools::UVBounds(f, u0, u1, v0, v1); if (!(u1 > u0) || !(v1 > v0) || u1 - u0 > 1e50 || v1 - v0 > 1e50) continue;
        BRepTopAdaptor_FClass2d in(f, 1e-7); BRepAdaptor_Surface q(f);
        for (int a = 0; a < k; a++) for (int b = 0; b < k; b++) { gp_Pnt2d c(u0 + (u1 - u0) * (a + 0.47) / k, v0 + (v1 - v0) * (b + 0.53) / k); if (in.Perform(c) == TopAbs_IN) (round ? out : rest).push_back(q.Value(c.X(), c.Y())); }
        } catch (...) {}
    }
    out.insert(out.end(), rest.begin(), rest.end()); return out;
}
static int wrongPoints(const TopoDS_Shape& a, const TopoDS_Shape& b, const std::string& op, const TopoDS_Shape& r, size_t most) {      // `most` points of each shape, spread over them. Never by the clock, so that a design always replays the same
    const double tol = 1e-3; int bad = 0; const bool none = faceCount(r) == 0; BRepClass3d_SolidClassifier ca(a), cb(b), cr; if (!none) cr.Load(r);
    auto at = [&](BRepClass3d_SolidClassifier& c, const gp_Pnt& p) { c.Perform(p, tol); return c.State(); };
    auto look = [&](const std::vector<gp_Pnt>& pts, BRepClass3d_SolidClassifier& other, bool tool) {
        for (size_t i = 0, n = std::min(most, pts.size()); i < n; i++) {
            const gp_Pnt& p = pts[(2 * i + 1) * pts.size() / (2 * n)];
            const TopAbs_State o = at(other, p); if (o != TopAbs_IN && o != TopAbs_OUT) continue;      // on both surfaces: says nothing
            const bool in = o == TopAbs_IN, stays = op == "join" ? !in : op == "intersect" ? in : tool ? in : !in; const TopAbs_State now = none ? TopAbs_OUT : at(cr, p);
            if ((now == TopAbs_ON) != stays) bad++;
        }
    };
    look(facePoints(a), cb, false); look(facePoints(b), ca, true);
    return bad;
}
static TopoDS_Shape boolTry(const TopoDS_Shape& a, const TopoDS_Shape& b, const std::string& op);
static TopoDS_Shape boolOp(const TopoDS_Shape& a, const TopoDS_Shape& b, const std::string& op) {
    TopoDS_Shape r = boolTry(a, b, op);
    try {
        const int na = faceCount(a), nb = faceCount(b); if (na + nb > 1200 || !bboxOverlap(a, b) || solidsOf(a).empty() || solidsOf(b).empty()) return r;
        if (!closedFace(a) && !closedFace(b) && !(op == "cut" && faceCount(r) == na)) return r;
        if (!wrongPoints(a, b, op, r, 5)) return r;      // a few points first: each one costs time on a freeform shape
        int bad = wrongPoints(a, b, op, r, 60); if (bad < 2) return r;
        auto split = [](const TopoDS_Shape& s) { ShapeUpgrade_ShapeDivideClosed d(s); d.SetNbSplitPoints(1); d.Perform(); Handle(ShapeFix_Shape) fx = new ShapeFix_Shape(d.Result()); fx->SetPrecision(1e-6); fx->SetMaxTolerance(1e-2); fx->Perform(); return fx->Shape(); };
        const TopoDS_Shape sa = split(a), sb = split(b), q = boolTry(sa, sb, op); const int left = wrongPoints(a, b, op, q, 60);
        if (left < bad) { Log::info("boolean %s: the first result was wrong at %d points, repeated with the closed faces split (%d left)", op.c_str(), bad, left); r = q; bad = left; }
        if (bad >= 2) Log::warn("boolean %s: the result may be wrong, check it. Moving the tool a little can help", op.c_str());
    } catch (const Standard_Failure&) {} catch (const std::exception&) {}
    return r;
}

static TopoDS_Shape boolTry(const TopoDS_Shape& a, const TopoDS_Shape& b, const std::string& op) {
    if (a.IsNull() || b.IsNull()) throw std::runtime_error(op + " failed: one of the two shapes is empty");      // the repair below ends the program on an empty shape
    TopoDS_Shape r;
    std::string first;
    try { r = boolOnce(a, b, op, 1e-6, true); }
    catch (const Standard_Failure& e) { first = std::string("OCCT: ") + (e.GetMessageString() ? e.GetMessageString() : "failure"); }
    catch (const std::exception& e) { first = e.what(); }
    if (r.IsNull()) {
        // second try: repaired operands, a looser fuzzy value, one thread
        Log::warn("boolean %s: %s - trying again with repaired operands", op.c_str(), first.c_str());
        try { r = boolOnce(fixed(a), fixed(b), op, 1e-5, false); }
        catch (...) {}
    }
    if (r.IsNull() && op != "intersect") {
        // third try: tool solid by tool solid. A solid that still fails (a hole exactly on a cut-open edge) is moved
        // 0.01, 0.05 or 0.2 mm along x, y or z, which the kernel can resolve; every such nudge is logged.
        auto tools = solidsOf(b);
        if (tools.empty()) tools.push_back(b);
        TopoDS_Shape acc = a;
        int nudged = 0;
        for (size_t i = 0; i < tools.size(); i++) {
            TopoDS_Shape next;
            for (double fz : {1e-6, 1e-4, 1e-3}) {
                if (!next.IsNull()) break;
                try { next = boolOnce(acc, tools[i], op, fz, false); } catch (...) {}
            }
            static const double step[3] = {0.01, 0.05, 0.2};
            for (int k = 0; k < 9 && next.IsNull(); k++) {
                double e = step[k / 3];
                gp_Trsf t; t.SetTranslation(gp_Vec(k % 3 == 0 ? e : 0, k % 3 == 1 ? e : 0, k % 3 == 2 ? e : 0));
                try { next = boolOnce(acc, BRepBuilderAPI_Transform(tools[i], t, true).Shape(), op, 1e-6, false); nudged++; } catch (...) {}
            }
            if (next.IsNull())
                throw std::runtime_error(strf("%s failed at tool solid %d of %d. It may touch an edge or face of the target exactly: move it a little.",
                                              op.c_str(), (int)i + 1, (int)tools.size()));
            acc = next;
        }
        if (nudged) Log::warn("boolean %s: %d tool solid(s) moved by 0.2 mm or less so the kernel could resolve them", op.c_str(), nudged);
        r = acc;
    }
    if (r.IsNull()) throw std::runtime_error(op + " failed (" + first + ")");
    double t0 = nowSec();
    int nf = 0; for (TopExp_Explorer ex(r, TopAbs_FACE); ex.More(); ex.Next()) nf++;
    if (nf > 2000) return r;                         // unify is superlinear in faces: a big detail cut keeps its faces as they are
    TopoDS_Shape u = unify(r);
    if (nowSec() - t0 > 1.0) Log::info("boolean %s: unify %.1fs over %d faces", op.c_str(), nowSec() - t0, nf);
    return u;
}

// new/join/cut/intersect a tool shape into the model
void applyOp(ModelState& st, Document& doc, Feature& f, const TopoDS_Shape& tool, const std::string& op, const json& targets) {
    if (tool.IsNull()) throw std::runtime_error("empty result");
    if (op != "new" && op != "join" && op != "cut" && op != "intersect") throw std::runtime_error("op '" + op + "': write new, join, cut or intersect");
    std::vector<int> tg;
    if (targets.is_array()) for (auto& t : targets) tg.push_back(t.get<int>());
    if (tg.empty() && op != "new") {
        for (auto& b : st.bodies) if (b.visible && !b.meshOnly && !b.surface && bboxOverlap(b.shape, tool)) tg.push_back(b.id);
    }
    if (op == "new" || tg.empty()) {
        if (op == "cut" || op == "intersect") throw std::runtime_error("no target body intersects the " + op);
        int k = 0;
        if (jget(f.p, "single", false)) { newBody(st, doc, f, 0, tool, ""); return; }   // many profiles, one body (louvres, cells)
        auto solids = solidsOf(tool);
        if (solids.empty()) newBody(st, doc, f, k++, tool, "");
        else for (auto& s : solids) newBody(st, doc, f, k++, s, "");
        return;
    }
    if (op == "join") {
        Body* first = st.body(tg[0]);
        if (!first) throw std::runtime_error("target body missing");
        TopoDS_Shape acc = boolOp(first->shape, tool, "join");
        for (size_t i = 1; i < tg.size(); i++) if (Body* b = st.body(tg[i])) { acc = boolOp(acc, b->shape, "join"); st.removeBody(tg[i]); first = st.body(tg[0]); }
        setShape(*first, acc);
        return;
    }
    for (int id : tg) if (Body* b = st.body(id)) {
        TopoDS_Shape r = boolOp(b->shape, tool, op);
        if (solidsOf(r).empty() && op == "intersect") { st.removeBody(id); continue; }
        setShape(*b, r);
    }
}

// ---------------------------------------------------------------- references
bool planeOf(const ModelState& st, const json& ref, gp_Ax3& out) {
    if (ref.is_null()) return false;
    if (ref.contains("c")) {
        const Construct* c = st.construct(ref["c"].get<int>());
        if (c && c->type == CType::Plane) { out = c->ax; return true; }
    }
    if (ref.contains("face")) {
        GeomRef g = GeomRef::fromJson(ref["face"]);
        TopoDS_Shape s = g.resolve(st);
        if (!s.IsNull() && s.ShapeType() == TopAbs_FACE) {
            BRepAdaptor_Surface sf(TopoDS::Face(s));
            if (sf.GetType() == GeomAbs_Plane) {
                gp_Pln pl = sf.Plane();
                gp_Ax3 ax = pl.Position();
                if (s.Orientation() == TopAbs_REVERSED) ax = gp_Ax3(ax.Location(), ax.Direction().Reversed(), ax.XDirection());
                // origin at face centre for nicer sketch coordinates
                GProp_GProps gp; measure::placeSurface(s, gp);
                gp_Pnt c = gp.CentreOfMass();
                gp_Vec v(ax.Location(), c);
                gp_Pnt o = c.Translated(-gp_Vec(ax.Direction()) * v.Dot(gp_Vec(ax.Direction())));
                out = gp_Ax3(o, ax.Direction(), ax.XDirection());
                return true;
            }
        }
    }
    if (ref.contains("ax3")) { out = jsonToAx3(ref["ax3"]); return true; }
    return false;
}

bool axisOf(const ModelState& st, const json& ref, gp_Ax1& out) {
    if (ref.is_null()) return false;
    if (ref.contains("c")) {
        const Construct* c = st.construct(ref["c"].get<int>());
        if (c && c->type == CType::Axis) { out = gp_Ax1(c->ax.Location(), c->ax.Direction()); return true; }
    }
    if (ref.contains("sk") && ref.contains("e")) {
        const SketchObj* so = st.sketch(ref["sk"].get<int>());
        if (so) if (const SkEnt* e = so->data.ent(ref["e"].get<int>())) {
            if (e->t == SkT::Line) {
                gp_Pnt a = toWorld(so->plane, so->data.P(e->p[0]).X(), so->data.P(e->p[0]).Y());
                gp_Pnt b = toWorld(so->plane, so->data.P(e->p[1]).X(), so->data.P(e->p[1]).Y());
                if (a.Distance(b) > 1e-9) { out = gp_Ax1(a, gp_Dir(gp_Vec(a, b))); return true; }
            }
            if (e->t == SkT::Circle || e->t == SkT::Arc) {
                out = gp_Ax1(toWorld(so->plane, so->data.P(e->p[0]).X(), so->data.P(e->p[0]).Y()), so->plane.Direction()); return true;
            }
        }
    }
    if (ref.contains("edge")) {
        TopoDS_Shape s = GeomRef::fromJson(ref["edge"]).resolve(st);
        if (!s.IsNull() && s.ShapeType() == TopAbs_EDGE) {
            BRepAdaptor_Curve c(TopoDS::Edge(s));
            if (c.GetType() == GeomAbs_Line) { out = gp_Ax1(c.Line().Location(), c.Line().Direction()); return true; }
            if (c.GetType() == GeomAbs_Circle) { out = c.Circle().Axis(); return true; }
            gp_Pnt a = c.Value(c.FirstParameter()), b = c.Value(c.LastParameter());
            if (a.Distance(b) > 1e-9) { out = gp_Ax1(a, gp_Dir(gp_Vec(a, b))); return true; }
        }
    }
    if (ref.contains("face")) {
        TopoDS_Shape s = GeomRef::fromJson(ref["face"]).resolve(st);
        if (!s.IsNull() && s.ShapeType() == TopAbs_FACE) {
            BRepAdaptor_Surface sf(TopoDS::Face(s));
            switch (sf.GetType()) {
            case GeomAbs_Cylinder: out = sf.Cylinder().Axis(); return true;
            case GeomAbs_Cone: out = sf.Cone().Axis(); return true;
            case GeomAbs_Torus: out = sf.Torus().Axis(); return true;
            case GeomAbs_Sphere: out = gp_Ax1(sf.Sphere().Location(), gp_Dir(0, 0, 1)); return true;
            default: break;
            }
        }
    }
    if (ref.contains("p") && ref.contains("d")) {
        auto p = ref["p"], d = ref["d"]; out = gp_Ax1(gp_Pnt(p[0], p[1], p[2]), gp_Dir(d[0], d[1], d[2])); return true;
    }
    return false;
}

bool pointOf(const ModelState& st, const json& ref, gp_Pnt& out) {
    if (ref.is_null()) return false;
    if (ref.is_array() && ref.size() >= 3) { out = gp_Pnt(ref[0], ref[1], ref[2]); return true; }
    if (ref.contains("c")) { const Construct* c = st.construct(ref["c"].get<int>()); if (c) { out = c->ax.Location(); return true; } }
    if (ref.contains("sk") && ref.contains("pt")) {
        const SketchObj* so = st.sketch(ref["sk"].get<int>());
        if (so && so->data.pt(ref["pt"].get<int>())) { auto q = so->data.P(ref["pt"].get<int>()); out = toWorld(so->plane, q.X(), q.Y()); return true; }
    }
    for (const char* k : {"vertex", "edge", "face"}) if (ref.contains(k)) {
        TopoDS_Shape s = GeomRef::fromJson(ref[k]).resolve(st);
        if (s.IsNull()) continue;
        if (s.ShapeType() == TopAbs_VERTEX) { out = BRep_Tool::Pnt(TopoDS::Vertex(s)); return true; }
        if (s.ShapeType() == TopAbs_EDGE) {
            BRepAdaptor_Curve c(TopoDS::Edge(s));
            if (c.GetType() == GeomAbs_Circle) { out = c.Circle().Location(); return true; }
            out = c.Value((c.FirstParameter() + c.LastParameter()) / 2); return true;
        }
        GProp_GProps gp; measure::placeSurface(s, gp); out = gp.CentreOfMass(); return true;
    }
    return false;
}

// profiles: [{sk, i, c:[x,y,z], a}] or [{face: GeomRef}]
std::vector<TopoDS_Face> profilesOf(const ModelState& st, const json& arr) {
    std::vector<TopoDS_Face> out;
    if (!arr.is_array()) return out;
    for (auto& it : arr) {
        if (it.contains("face")) {
            TopoDS_Shape s = GeomRef::fromJson(it["face"]).resolve(st);
            if (!s.IsNull() && s.ShapeType() == TopAbs_FACE) out.push_back(TopoDS::Face(s));
            continue;
        }
        const SketchObj* so = st.sketch(jget(it, "sk", -1));
        if (!so || so->profiles.empty()) continue;
        int i = jget(it, "i", -1);
        auto c = jget(it, "c", std::vector<double>());
        auto centre = [](const TopoDS_Face& f) { GProp_GProps gp; measure::placeSurface(f, gp); return gp.CentreOfMass(); };
        if (c.size() >= 3) {
            gp_Pnt want(c[0], c[1], c[2]);
            int best = -1; double bd = 1e300;
            for (size_t k = 0; k < so->profiles.size(); k++) { double d = centre(so->profiles[k]).Distance(want); if (d < bd) { bd = d; best = (int)k; } }
            if (i >= 0 && i < (int)so->profiles.size() && centre(so->profiles[i]).Distance(want) < 1e-6) best = i;
            if (best >= 0) out.push_back(so->profiles[best]);
        } else if (i >= 0 && i < (int)so->profiles.size()) out.push_back(so->profiles[i]);
    }
    return out;
}

json profileRef(const ModelState& st, int sketchFid, int idx) {
    json j = {{"sk", sketchFid}, {"i", idx}};
    const SketchObj* so = st.sketch(sketchFid);
    if (so && idx >= 0 && idx < (int)so->profiles.size()) {
        GProp_GProps gp; measure::placeSurface(so->profiles[idx], gp);
        gp_Pnt c = gp.CentreOfMass(); j["c"] = {c.X(), c.Y(), c.Z()}; j["a"] = gp.Mass();
    }
    return j;
}

gp_Dir faceNormal(const TopoDS_Face& f) {
    BRepAdaptor_Surface sf(f);
    if (sf.GetType() == GeomAbs_Plane) {
        gp_Dir d = sf.Plane().Axis().Direction();
        if (f.Orientation() == TopAbs_REVERSED) d.Reverse();
        return d;
    }
    double u = (sf.FirstUParameter() + sf.LastUParameter()) / 2, v = (sf.FirstVParameter() + sf.LastVParameter()) / 2;
    gp_Pnt p; gp_Vec du, dv; sf.D1(u, v, p, du, dv);
    gp_Vec n = du.Crossed(dv); if (n.Magnitude() < 1e-12) return gp_Dir(0, 0, 1);
    gp_Dir d(n); if (f.Orientation() == TopAbs_REVERSED) d.Reverse();
    return d;
}

// sketch curves/edges -> ordered wire
TopoDS_Wire wireOf(const ModelState& st, const json& arr) {
    Handle(TopTools_HSequenceOfShape) edges = new TopTools_HSequenceOfShape;
    if (arr.is_array()) for (auto& it : arr) {
        if (it.contains("sk")) {
            const SketchObj* so = st.sketch(it["sk"].get<int>());
            if (!so) continue;
            if (it.contains("e")) { if (const SkEnt* e = so->data.ent(it["e"].get<int>())) { TopoDS_Edge ed = skEdge(so->data, *e, so->plane); if (!ed.IsNull()) edges->Append(ed); } }
            else for (auto& e : so->data.ents) if (!e.cons && e.t != SkT::Point) { TopoDS_Edge ed = skEdge(so->data, e, so->plane); if (!ed.IsNull()) edges->Append(ed); }
        } else if (it.contains("edge")) {
            TopoDS_Shape s = GeomRef::fromJson(it["edge"]).resolve(st);
            if (!s.IsNull() && s.ShapeType() == TopAbs_EDGE) edges->Append(s);
        } else if (it.contains("pts")) {
            // 3D path: bent tube (lines + arcs of radius bend at each corner) or a smooth spline through the points
            std::vector<gp_Pnt> P;
            for (auto& q : it["pts"]) if (q.is_array() && q.size() >= 3) {
                gp_Pnt np(q.at(0).get<double>(), q.at(1).get<double>(), q.at(2).get<double>());
                if (P.empty() || P.back().Distance(np) > 1e-6) P.push_back(np);
            }
            if (P.size() < 2) continue;
            if (jget(it, "spline", false) && P.size() > 2) {
                Handle(TColgp_HArray1OfPnt) A = new TColgp_HArray1OfPnt(1, (int)P.size());
                for (size_t i = 0; i < P.size(); i++) A->SetValue((int)i + 1, P[i]);
                GeomAPI_Interpolate ip(A, Standard_False, 1e-6); ip.Perform();
                if (!ip.IsDone()) throw std::runtime_error("spline path failed");
                edges->Append(BRepBuilderAPI_MakeEdge(ip.Curve()).Edge());
                continue;
            }
            double R = it.contains("bend") ? it["bend"].get<double>() : 0.0;
            gp_Pnt cur = P[0];
            for (size_t i = 1; i + 1 < P.size(); i++) {
                gp_Vec d1(P[i - 1], P[i]), d2(P[i], P[i + 1]);
                double l1 = d1.Magnitude(), l2 = d2.Magnitude(); d1 /= l1; d2 /= l2;
                double th = d1.Angle(d2);
                if (R <= 0 || th < 1e-4) { if (cur.Distance(P[i]) > 1e-6) edges->Append(BRepBuilderAPI_MakeEdge(cur, P[i]).Edge()); cur = P[i]; continue; }
                double t = std::min({R * std::tan(th / 2), l1 * 0.49, l2 * 0.49});
                gp_Pnt a = P[i].Translated(-d1 * t), b = P[i].Translated(d2 * t);
                if (cur.Distance(a) > 1e-6) edges->Append(BRepBuilderAPI_MakeEdge(cur, a).Edge());
                GC_MakeArcOfCircle arc(a, d1, b);
                if (arc.IsDone()) edges->Append(BRepBuilderAPI_MakeEdge(arc.Value()).Edge());
                else edges->Append(BRepBuilderAPI_MakeEdge(a, b).Edge());
                cur = b;
            }
            if (cur.Distance(P.back()) > 1e-6) edges->Append(BRepBuilderAPI_MakeEdge(cur, P.back()).Edge());
        }
    }
    if (edges->IsEmpty()) throw std::runtime_error("no path curves");
    Handle(TopTools_HSequenceOfShape) wires;
    ShapeAnalysis_FreeBounds::ConnectEdgesToWires(edges, 1e-5, Standard_False, wires);
    if (wires.IsNull() || wires->IsEmpty()) throw std::runtime_error("path is not connected");
    return TopoDS::Wire(wires->Value(1));
}

static std::vector<int> intList(const json& p, const char* k) {
    std::vector<int> v; if (p.contains(k) && p[k].is_array()) for (auto& x : p[k]) v.push_back(x.get<int>()); return v;
}
// bodies of a feature: its "bodies" ids plus every body of its "groups" (found by name on each regenerate, so a group
// keeps moving as one when bodies are added to it)
static std::vector<int> bodiesAndGroups(const Document& doc, const ModelState& st, const json& p) {
    std::vector<int> v = intList(p, "bodies");
    if (p.contains("groups") && p["groups"].is_array()) for (auto& g : p["groups"]) {
        if (!g.is_string()) continue;
        for (auto& b : st.bodies) {
            auto it = doc.bodyProps.find(b.id);
            if (it != doc.bodyProps.end() && groupHas(it->second.group, g.get<std::string>()) && std::find(v.begin(), v.end(), b.id) == v.end()) v.push_back(b.id);
        }
    }
    return v;
}

// centre of the bounding box of some bodies ("center" pivots of group moves and scales, found on every regenerate)
static bool bodiesCentre(const ModelState& st, const std::vector<int>& ids, gp_Pnt& c) {
    Bnd_Box box; for (int id : ids) if (const Body* b = st.body(id)) if (!b->shape.IsNull()) BRepBndLib::Add(b->shape, box);
    if (box.IsVoid()) return false;
    double x0, y0, z0, x1, y1, z1; box.Get(x0, y0, z0, x1, y1, z1); c = gp_Pnt((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2); return true;
}

static std::vector<GeomRef> refList(const json& p, const char* k) {
    std::vector<GeomRef> v; if (p.contains(k) && p[k].is_array()) for (auto& x : p[k]) v.push_back(GeomRef::fromJson(x)); return v;
}
static gp_Trsf trsfOf(const json& m) {
    gp_Trsf t;
    if (m.is_array() && m.size() >= 12)
        t.SetValues(m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11]);
    return t;
}

// ================================================================ executors
using Exec = std::function<void(Document&, ModelState&, Feature&)>;

static void exSketch(Document& doc, ModelState& st, Feature& f) {
    SketchObj so; so.fid = f.id; so.name = f.name;
    gp_Ax3 ax;
    if (!planeOf(st, f.p.value("plane", json()), ax)) ax = jsonToAx3(f.p.value("ax3", json()));
    so.plane = ax;
    so.data.fromJson(f.p.value("data", json::object()));
    so.visible = jget(f.p, "visible", true);
    rebuildSketchObj(so);
    if (SketchObj* ex = st.sketch(f.id)) *ex = so; else st.sketches.push_back(so);
    // a sketch keeps the bodies visible; nothing else to do
    (void)doc;
}

void rebuildSketchObj(SketchObj& so) {
    so.profiles = skProfiles(so.data, so.plane);
    so.profMesh.reset();
}

static void exExtrude(Document& doc, ModelState& st, Feature& f) {
    auto faces = profilesOf(st, f.p.value("profiles", json::array()));
    double d1 = L(f.p, "dist", 10), d2 = L(f.p, "dist2", 0), taper = A(f.p, "taper", 0);
    std::string extent = jget(f.p, "extent", std::string("one"));
    std::string op = jget(f.p, "op", std::string("new"));
    bool surf = jget(f.p, "surface", false);
    std::vector<TopoDS_Shape> tools;
    // open curves -> surfaces
    if (f.p.contains("curves")) {
        TopoDS_Wire w = wireOf(st, f.p["curves"]);
        gp_Dir n(0, 0, 1);
        if (f.p["curves"].size() && f.p["curves"].at(0).contains("sk")) if (auto* so = st.sketch(f.p["curves"][0]["sk"].get<int>())) n = so->plane.Direction();
        gp_Vec v = gp_Vec(n) * d1;
        TopoDS_Shape base = w;
        if (extent == "sym") { gp_Trsf t; t.SetTranslation(-v); base = xformCopy(w, t); v *= 2; }
        tools.push_back(BRepPrimAPI_MakePrism(base, v).Shape());
        surf = true;
    }
    if (faces.empty() && tools.empty()) throw std::runtime_error("select a profile or face");
    for (auto& face : faces) {
        gp_Dir n = faceNormal(face);
        if (f.p.contains("dir")) { auto d = f.p["dir"]; n = gp_Dir(d[0], d[1], d[2]); }
        TopoDS_Shape base = face;
        if (surf) { // extrude the boundary into a surface
            TopoDS_Wire w = BRepTools::OuterWire(face); base = w;
        }
        double a = d1, b = 0;
        if (extent == "sym") { a = d1 / 2; b = d1 / 2; }
        else if (extent == "two") { a = d1; b = d2; }
        if (std::fabs(taper) > 1e-9 && !surf && extent == "one") {
            LocOpe_DPrism dp(face, a, taper * M_PI / 180.0);
            tools.push_back(dp.Shape());
            continue;
        }
        gp_Vec v = gp_Vec(n) * (a + b);
        if (b != 0) { gp_Trsf t; t.SetTranslation(-gp_Vec(n) * b); base = xformCopy(base, t); }
        if (std::fabs(a + b) < 1e-9) throw std::runtime_error("distance is zero");
        tools.push_back(BRepPrimAPI_MakePrism(base, v).Shape());
    }
    if (surf) { int k = 0; for (auto& t : tools) newBody(st, doc, f, k++, t, ""); return; }
    // fuse multiple profile prisms first
    TopoDS_Shape tool = tools[0];
    for (size_t i = 1; i < tools.size(); i++) tool = boolOp(tool, tools[i], "join");
    applyOp(st, doc, f, tool, op, f.p.value("targets", json::array()));
}

static void exRevolve(Document& doc, ModelState& st, Feature& f) {
    auto faces = profilesOf(st, f.p.value("profiles", json::array()));
    if (faces.empty()) throw std::runtime_error("select a profile");
    gp_Ax1 ax;
    if (!axisOf(st, f.p.value("axis", json()), ax)) throw std::runtime_error("select an axis");
    double ang = A(f.p, "angle", 360);
    bool sym = jget(f.p, "sym", false);
    std::vector<TopoDS_Shape> tools;
    for (auto& face : faces) {
        TopoDS_Shape base = face;
        if (sym && std::fabs(ang) < 360) { gp_Trsf t; t.SetRotation(ax, -ang * M_PI / 360.0); base = xformCopy(face, t); }
        double rad = std::fabs(ang) >= 360 ? 2 * M_PI : ang * M_PI / 180.0;
        BRepPrimAPI_MakeRevol rv(base, ax, rad, Standard_True);
        rv.Build(); if (!rv.IsDone()) throw std::runtime_error("revolve failed (profile crosses axis?)");
        tools.push_back(rv.Shape());
    }
    TopoDS_Shape tool = tools[0];
    for (size_t i = 1; i < tools.size(); i++) tool = boolOp(tool, tools[i], "join");
    applyOp(st, doc, f, tool, jget(f.p, "op", std::string("new")), f.p.value("targets", json::array()));
}

static void exSweep(Document& doc, ModelState& st, Feature& f) {
    auto faces = profilesOf(st, f.p.value("profiles", json::array()));
    if (faces.empty()) throw std::runtime_error("select a profile");
    TopoDS_Wire path = wireOf(st, f.p.value("path", json::array()));
    std::vector<TopoDS_Shape> tools;
    for (auto& face : faces) {
        BRepOffsetAPI_MakePipe mp(path, face);
        mp.Build(); if (!mp.IsDone()) throw std::runtime_error("sweep failed");
        tools.push_back(mp.Shape());
    }
    TopoDS_Shape tool = tools[0];
    for (size_t i = 1; i < tools.size(); i++) tool = boolOp(tool, tools[i], "join");
    applyOp(st, doc, f, tool, jget(f.p, "op", std::string("new")), f.p.value("targets", json::array()));
}

static void exLoft(Document& doc, ModelState& st, Feature& f) {
    auto faces = profilesOf(st, f.p.value("profiles", json::array()));
    if (faces.size() < 2) throw std::runtime_error("select at least two profiles");
    bool ruled = jget(f.p, "ruled", false), solid = !jget(f.p, "surface", false);
    BRepOffsetAPI_ThruSections ts(solid, ruled);
    ts.CheckCompatibility(Standard_False);
    for (auto& face : faces) ts.AddWire(BRepTools::OuterWire(face));
    ts.Build(); if (!ts.IsDone()) throw std::runtime_error("loft failed");
    if (!solid) { newBody(st, doc, f, 0, ts.Shape(), ""); return; }
    applyOp(st, doc, f, ts.Shape(), jget(f.p, "op", std::string("new")), f.p.value("targets", json::array()));
}

static gp_Ax3 placement(const ModelState& st, const json& p) {
    gp_Ax3 pl;
    if (!planeOf(st, p.value("plane", json()), pl)) pl = gp_Ax3(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1), gp_Dir(1, 0, 0));
    return pl;
}

static void exBox(Document& doc, ModelState& st, Feature& f) {
    gp_Ax3 pl = placement(st, f.p);
    double w = L(f.p, "w", 20), d = L(f.p, "d", 20), h = L(f.p, "h", 20);
    double x = L(f.p, "x", 0), y = L(f.p, "y", 0);
    bool center = jget(f.p, "center", true);
    if (std::fabs(w) < 1e-9 || std::fabs(d) < 1e-9 || std::fabs(h) < 1e-9) throw std::runtime_error("box size is zero");
    double x0 = center ? x - std::fabs(w) / 2 : std::min(x, x + w), y0 = center ? y - std::fabs(d) / 2 : std::min(y, y + d);
    double z0 = h < 0 ? h : 0;
    gp_Pnt o = toWorld(pl, x0, y0).Translated(gp_Vec(pl.Direction()) * z0);
    gp_Ax2 ax(o, pl.Direction(), pl.XDirection());
    TopoDS_Shape s = BRepPrimAPI_MakeBox(ax, std::fabs(w), std::fabs(d), std::fabs(h)).Shape();
    applyOp(st, doc, f, s, jget(f.p, "op", std::string("new")), f.p.value("targets", json::array()));
}

static void exCylinder(Document& doc, ModelState& st, Feature& f) {
    gp_Ax3 pl = placement(st, f.p);
    double r = L(f.p, "dia", 20) / 2, h = L(f.p, "h", 20);
    if (r <= 1e-9 || std::fabs(h) < 1e-9) throw std::runtime_error("cylinder size is zero");
    gp_Pnt c = toWorld(pl, L(f.p, "x", 0), L(f.p, "y", 0));
    gp_Dir n = pl.Direction(); if (h < 0) n.Reverse();
    TopoDS_Shape s = BRepPrimAPI_MakeCylinder(gp_Ax2(c, n), r, std::fabs(h)).Shape();
    applyOp(st, doc, f, s, jget(f.p, "op", std::string("new")), f.p.value("targets", json::array()));
}

static void exSphere(Document& doc, ModelState& st, Feature& f) {
    gp_Ax3 pl = placement(st, f.p);
    double r = L(f.p, "dia", 20) / 2;
    if (r <= 1e-9) throw std::runtime_error("sphere size is zero");
    gp_Pnt c = toWorld(pl, L(f.p, "x", 0), L(f.p, "y", 0)).Translated(gp_Vec(pl.Direction()) * L(f.p, "z", 0));
    applyOp(st, doc, f, BRepPrimAPI_MakeSphere(c, r).Shape(), jget(f.p, "op", std::string("new")), f.p.value("targets", json::array()));
}

static TopoDS_Shape pipeAlong(const TopoDS_Wire& path, double r) {
    BRepAdaptor_Curve c(TopoDS::Edge(TopExp_Explorer(path, TopAbs_EDGE).Current()));
    gp_Pnt p; gp_Vec t; c.D1(c.FirstParameter(), p, t);
    // the first edge may be reversed in the wire: use wire start vertex
    TopoDS_Vertex v1, v2; TopExp::Vertices(path, v1, v2);
    if (!v1.IsNull()) {
        gp_Pnt ws = BRep_Tool::Pnt(v1);
        if (ws.Distance(p) > 1e-6) { c.D1(c.LastParameter(), p, t); t.Reverse(); }
    }
    gp_Circ circ(gp_Ax2(p, gp_Dir(t)), r);
    TopoDS_Wire sec = BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(circ).Edge()).Wire();
    BRepOffsetAPI_MakePipeShell ps(path);
    ps.SetMode(Standard_True);
    ps.Add(sec);
    ps.Build();
    if (!ps.IsDone()) throw std::runtime_error("pipe failed");
    ps.MakeSolid();
    return ps.Shape();
}

static void exPipe(Document& doc, ModelState& st, Feature& f) {
    TopoDS_Wire path = wireOf(st, f.p.value("path", json::array()));
    double r = L(f.p, "dia", 5) / 2;
    TopoDS_Shape s = pipeAlong(path, r);
    if (jget(f.p, "hollow", false)) {
        double t = L(f.p, "thickness", 0.5);
        if (t < r) s = boolOp(s, pipeAlong(path, r - t), "cut");
    }
    applyOp(st, doc, f, s, jget(f.p, "op", std::string("new")), f.p.value("targets", json::array()));
}

static void exCoil(Document& doc, ModelState& st, Feature& f) {
    gp_Ax3 pl = placement(st, f.p);
    double R = L(f.p, "dia", 30) / 2, pitch = L(f.p, "pitch", 6), revs = N(f.p, "revs", 4), sec = L(f.p, "section", 3);
    if (R <= 0 || pitch <= 0 || revs <= 0 || sec <= 0) throw std::runtime_error("invalid coil size");
    gp_Pnt c = toWorld(pl, L(f.p, "x", 0), L(f.p, "y", 0));
    gp_Ax3 ax(c, pl.Direction(), pl.XDirection());
    Handle(Geom_CylindricalSurface) cyl = new Geom_CylindricalSurface(ax, R);
    gp_Dir2d dir(2 * M_PI * R, pitch);
    Handle(Geom2d_Line) ln = new Geom2d_Line(gp_Pnt2d(0, 0), gp_Dir2d(2 * M_PI, pitch));
    double len = revs * std::sqrt(4 * M_PI * M_PI + pitch * pitch);
    TopoDS_Edge e = BRepBuilderAPI_MakeEdge(ln, cyl, 0, len).Edge();
    BRepLib::BuildCurves3d(e);
    TopoDS_Wire w = BRepBuilderAPI_MakeWire(e).Wire();
    applyOp(st, doc, f, pipeAlong(w, sec / 2), jget(f.p, "op", std::string("new")), f.p.value("targets", json::array()));
    (void)dir;
}

static void exRib(Document& doc, ModelState& st, Feature& f) {
    // thickened open sketch curve extruded symmetrically along the sketch normal
    json cv = f.p.value("curves", json::array());
    if (!cv.size()) throw std::runtime_error("select a sketch curve");
    const SketchObj* so = st.sketch(cv[0]["sk"].get<int>());
    if (!so) throw std::runtime_error("sketch missing");
    TopoDS_Wire w = wireOf(st, cv);
    double t = L(f.p, "thickness", 2), depth = L(f.p, "depth", 20);
    BRepOffsetAPI_MakeOffset mo(BRepBuilderAPI_MakeFace(gp_Pln(so->plane)).Face(), GeomAbs_Arc);
    mo.Init(GeomAbs_Arc, Standard_True);
    mo.AddWire(w); mo.Perform(t / 2);
    if (!mo.IsDone()) throw std::runtime_error("rib offset failed");
    TopoDS_Face face = BRepBuilderAPI_MakeFace(gp_Pln(so->plane), TopoDS::Wire(TopExp_Explorer(mo.Shape(), TopAbs_WIRE).Current())).Face();
    gp_Vec v = gp_Vec(so->plane.Direction()) * depth;
    gp_Trsf tr; tr.SetTranslation(-v * 0.5);
    TopoDS_Shape base = xformCopy(face, tr);
    applyOp(st, doc, f, BRepPrimAPI_MakePrism(base, v).Shape(), "join", f.p.value("targets", json::array()));
}

static void exThread(Document& doc, ModelState& st, Feature& f) {
    // cosmetic thread: recorded in the timeline, geometry unchanged (modeled threads planned)
    auto faces = refList(f.p, "faces");
    if (faces.empty()) throw std::runtime_error("select a cylindrical face");
    TopoDS_Shape s = faces[0].resolve(st);
    if (s.IsNull()) throw std::runtime_error("face not found");
    BRepAdaptor_Surface sf(TopoDS::Face(s));
    if (sf.GetType() != GeomAbs_Cylinder) throw std::runtime_error("thread needs a cylindrical face");
    (void)doc;
}

static std::map<int, std::vector<TopoDS_Shape>> groupByBody(const ModelState& st, const std::vector<GeomRef>& refs) {
    std::map<int, std::vector<TopoDS_Shape>> g;
    for (auto& r : refs) { TopoDS_Shape s = r.resolve(st); if (!s.IsNull()) g[r.body].push_back(s); }
    return g;
}

static void exFillet(Document& doc, ModelState& st, Feature& f) {
    double r = L(f.p, "r", 2);
    auto g = groupByBody(st, refList(f.p, "edges"));
    if (g.empty()) throw std::runtime_error("select edges");
    for (auto& kv : g) {
        Body* b = st.body(kv.first); if (!b) continue;
        BRepFilletAPI_MakeFillet mf(b->shape);
        for (auto& e : kv.second) if (e.ShapeType() == TopAbs_EDGE) mf.Add(r, TopoDS::Edge(e));
        mf.Build(); if (!mf.IsDone()) throw std::runtime_error("fillet failed (radius too large?)");
        setShape(*b, mf.Shape());
    }
    (void)doc;
}

static void exChamfer(Document& doc, ModelState& st, Feature& f) {
    double d = L(f.p, "d", 1);
    auto g = groupByBody(st, refList(f.p, "edges"));
    if (g.empty()) throw std::runtime_error("select edges");
    for (auto& kv : g) {
        Body* b = st.body(kv.first); if (!b) continue;
        BRepFilletAPI_MakeChamfer mc(b->shape);
        for (auto& e : kv.second) if (e.ShapeType() == TopAbs_EDGE) mc.Add(d, TopoDS::Edge(e));
        mc.Build(); if (!mc.IsDone()) throw std::runtime_error("chamfer failed (distance too large?)");
        setShape(*b, mc.Shape());
    }
    (void)doc;
}

static void exShell(Document& doc, ModelState& st, Feature& f) {
    double t = L(f.p, "t", 1);
    if (!(t > 1e-4)) throw std::runtime_error("the wall must be thicker than 0");
    bool inside = jget(f.p, "inside", true);
    auto refs = refList(f.p, "faces");
    int bodyId = jget(f.p, "body", refs.empty() ? -1 : refs[0].body);
    Body* b = st.body(bodyId); if (!b) throw std::runtime_error("select faces or a body");
    TopTools_ListOfShape rm;
    for (auto& r : refs) { TopoDS_Shape s = r.resolve(st); if (!s.IsNull()) rm.Append(s); }
    TopoDS_Shape res;
    if (rm.IsEmpty()) {
        BRepOffsetAPI_MakeOffsetShape mo; mo.PerformByJoin(b->shape, inside ? -t : t, 1e-4);
        if (!mo.IsDone()) throw std::runtime_error("shell failed");
        TopoDS_Shape off = mo.Shape();
        const std::string noRoom = strf("no hollow space is left: walls of %g mm are too thick for this body", t);
        if (off.IsNull() || !TopExp_Explorer(off, TopAbs_FACE).More()) throw std::runtime_error(inside ? noRoom : "shell failed");
        BRepBuilderAPI_Sewing sw; sw.Add(off); sw.Perform();
        TopoDS_Shape inner = off;
        for (TopExp_Explorer ex(sw.SewedShape(), TopAbs_SHELL); ex.More(); ex.Next()) { BRepBuilderAPI_MakeSolid ms(TopoDS::Shell(ex.Current())); if (ms.IsDone()) { inner = ms.Solid(); break; } }
        if (inner.ShapeType() == TopAbs_SOLID) BRepLib::OrientClosedSolid(TopoDS::Solid(inner));
        if (inside) {                                    // twice the wall does not fit into the body: the offset has passed itself
            Bnd_Box bo; BRepBndLib::Add(b->shape, bo); double o[6]; bo.Get(o[0], o[1], o[2], o[3], o[4], o[5]);
            for (int k = 0; k < 3; k++) if (o[k + 3] - o[k] <= 2 * t) throw std::runtime_error(noRoom);
        }
        // A closed hollow touches nothing: the solid gets the second skin turned inwards. A boolean cut of a tool that lies
        // completely inside fails now and then (BOPAlgo_AlertBuilderFailed), so it is only used for bodies with several skins.
        const TopoDS_Shape &big = inside ? b->shape : inner, &small = inside ? inner : b->shape;
        TopTools_IndexedMapOfShape sb, ss, so; TopExp::MapShapes(big, TopAbs_SHELL, sb); TopExp::MapShapes(small, TopAbs_SHELL, ss); TopExp::MapShapes(b->shape, TopAbs_SOLID, so);
        if (sb.Extent() == 1 && ss.Extent() == 1 && so.Extent() == 1) {
            TopoDS_Solid o, i; BRep_Builder bb;
            bb.MakeSolid(o); bb.Add(o, sb(1)); BRepLib::OrientClosedSolid(o);
            bb.MakeSolid(i); bb.Add(i, ss(1)); BRepLib::OrientClosedSolid(i);
            GProp_GProps go, gi; measure::volume(o, go); measure::volume(i, gi);
            if (gi.Mass() < 1e-9 || gi.Mass() >= go.Mass()) throw std::runtime_error(inside ? noRoom : "shell failed");
            TopoDS_Solid two; bb.MakeSolid(two);
            for (TopoDS_Iterator it(o); it.More(); it.Next()) bb.Add(two, it.Value());
            for (TopoDS_Iterator it(i); it.More(); it.Next()) bb.Add(two, it.Value().Reversed());
            if (BRepCheck_Analyzer(two).IsValid()) res = two;
        }
        if (res.IsNull()) res = boolOp(big, small, "cut");
    } else {
        BRepOffsetAPI_MakeThickSolid ts;
        ts.MakeThickSolidByJoin(b->shape, rm, inside ? -t : t, 1e-4);
        ts.Build(); if (!ts.IsDone()) throw std::runtime_error("shell failed (thickness too large?)");
        res = ts.Shape();
    }
    setShape(*b, res);
    (void)doc;
}

static void exDraft(Document& doc, ModelState& st, Feature& f) {
    auto refs = refList(f.p, "faces");
    if (refs.empty()) throw std::runtime_error("select faces");
    gp_Ax3 pl; if (!planeOf(st, f.p.value("plane", json()), pl)) throw std::runtime_error("select a pull plane");
    double ang = A(f.p, "angle", 3) * M_PI / 180.0;
    auto g = groupByBody(st, refs);
    for (auto& kv : g) {
        Body* b = st.body(kv.first); if (!b) continue;
        BRepOffsetAPI_DraftAngle da(b->shape);
        for (auto& s : kv.second) da.Add(TopoDS::Face(s), pl.Direction(), ang, gp_Pln(pl));
        da.Build(); if (!da.IsDone()) throw std::runtime_error("draft failed");
        setShape(*b, da.Shape());
    }
    (void)doc;
}

static void exScale(Document& doc, ModelState& st, Feature& f) {
    gp_Pnt c(0, 0, 0);
    std::vector<int> ids = bodiesAndGroups(doc, st, f.p);
    if (f.p.value("point", json()) == json("center")) bodiesCentre(st, ids, c); else pointOf(st, f.p.value("point", json()), c);
    double s = N(f.p, "s", 1), sx = N(f.p, "sx", s), sy = N(f.p, "sy", s), sz = N(f.p, "sz", s);
    for (int id : ids) if (Body* b = st.body(id)) {
        if (std::fabs(sx - sy) < 1e-12 && std::fabs(sy - sz) < 1e-12) { gp_Trsf t; t.SetScale(c, sx); setShape(*b, xformCopy(b->shape, t)); }
        else {
            gp_GTrsf g; g.SetValue(1, 1, sx); g.SetValue(2, 2, sy); g.SetValue(3, 3, sz);
            g.SetTranslationPart(gp_XYZ(c.X() * (1 - sx), c.Y() * (1 - sy), c.Z() * (1 - sz)));
            setShape(*b, cleanTri(BRepBuilderAPI_GTransform(b->shape, g, true).Shape()));
        }
    }
    (void)doc;
}

// one named body (or several placed copies) from one list of operations (Part.cpp)
// A part depends on nothing but its own text and the bodies it refers to: the finished shapes are kept, so changing one part of a large
// design does not build and mesh the later ones again. The slow ones are also written into the .case file (partsToFile), so it opens at once.
namespace { struct KeptPart { std::vector<std::pair<TopoDS_Shape, std::string>> b; long used = 0; double ms = 0; std::string bin; };
std::map<std::string, KeptPart> partMemo; std::unordered_map<const void*, std::string> lasting; long partTick = 0;   // lasting: shape -> a name that is the same in the next session
std::string hash2(const std::string& s) { return strf("%016llx%016llx", (unsigned long long)std::hash<std::string>{}(s), (unsigned long long)std::hash<std::string>{}("2|" + s)); } }

// an imported body that nobody has changed since is known by its file (the blob name holds the checksum), not by its address: that name is the same in the next session
static std::string importedName(Document& doc, const Body& b) {
    auto& fs = doc.br().features; auto& done = doc.states(); for (size_t i = 0; i < fs.size() && i + 1 < done.size(); i++) if (fs[i].id == b.ownerFeature && startsWith(fs[i].type, "import")) for (auto& q : done[i + 1].bodies) if (q.id == b.id && q.shape.TShape() == b.shape.TShape()) return "file:" + hash2(fs[i].p.dump()) + strf(":%d", b.id);
    // a body made by plain steps (surfaces, stitch, extrude): known by the text of all steps up to the one that gave it this shape. Not when a part is
    // among them, because a part may refer to bodies by name
    std::string text; for (size_t i = 0; i < fs.size() && i + 1 < done.size() && fs[i].type != "part"; i++) { text += hash2(fs[i].toJson().dump());
        for (auto& q : done[i + 1].bodies) if (q.id == b.id && q.shape.TShape() == b.shape.TShape()) { for (auto& p : doc.params) text += p.first + strf("=%.17g;", p.second); return "steps:" + hash2(text) + strf(":%d", b.id); } }
    return strf("%p", (void*)b.shape.TShape().get());
}

// the key also names the present shape of every body the part refers to
static void keyRefs(Document& doc, const ModelState& st, const json& q, std::string& key) {
    if (q.is_array()) { for (auto& e : q) keyRefs(doc, st, e, key); return; } if (!q.is_object()) return;
    if (q.contains("body") && q["body"].is_string()) if (const Body* b = st.named(q["body"].get<std::string>())) { auto l = lasting.find(b->shape.TShape().get()); key += "|" + (l != lasting.end() ? l->second : importedName(doc, *b)); }
    if (q.contains("ops")) keyRefs(doc, st, q["ops"], key);
}
static void exPart(Document& doc, ModelState& st, Feature& f) {
    std::string nm = jget(f.p, "name", std::string()), key = "v1|" + f.p.dump(); int k = 0;
    keyRefs(doc, st, f.p, key); key = hash2(key); doc.partKey[f.id] = key;
    auto it = partMemo.find(key); if (it != partMemo.end()) { it->second.used = ++partTick; for (auto& q : it->second.b) newBody(st, doc, f, k++, q.first, q.second); return; }
    auto t0 = std::chrono::steady_clock::now(); const json& ops = f.p.at("ops"); bool made = false;
    if (ops.is_array() && ops.size() > 1 && ops.back().is_object() && jget(ops.back(), "k", std::string()) == "soft") {       // the last step only softens the edges: start from the finished part if it is still known
        json p0 = f.p; p0["ops"].erase(p0["ops"].size() - 1); std::string k0 = "v1|" + p0.dump(); keyRefs(doc, st, p0, k0); auto b0 = partMemo.find(hash2(k0));
        if (b0 != partMemo.end()) { b0->second.used = ++partTick; auto src = b0->second.b; TopoDS_Shape first; made = true; bool inst = f.p.contains("inst") && f.p["inst"].size() == src.size();      // copies: rounded once, then placed again
            for (auto& q : src) { TopoDS_Shape r = inst && k ? xformCopy(first, partPlace(f.p["inst"].at(k)) * partPlace(f.p["inst"].at(0)).Inverted()) : partSoft(q.first, ops.back(), q.second); if (!k) first = r; newBody(st, doc, f, k++, r, q.second); } }
    }
    if (!made) { TopoDS_Shape s = partShape(st, ops);
        if (f.p.contains("inst")) { const json& in = f.p["inst"]; if (in.size() > 100) throw std::runtime_error("at most 100 copies in one part");
            for (auto& q : in) { std::string n = jget(q, "name", in.size() > 1 ? nm + strf(" %d", k + 1) : nm); newBody(st, doc, f, k, xformCopy(s, partPlace(q)), n); k++; } }
        else newBody(st, doc, f, 0, f.p.contains("place") ? xformCopy(s, partPlace(f.p["place"])) : s, nm); }
    KeptPart c; c.used = ++partTick; c.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); int n = 0;
    for (auto& b : st.bodies) if (b.ownerFeature == f.id) { c.b.push_back({b.shape, b.name}); lasting[b.shape.TShape().get()] = key + strf(":%d", n++); }
    partMemo[key] = c;
    if (partMemo.size() > 1600) { auto o = partMemo.begin(); for (auto i = partMemo.begin(); i != partMemo.end(); ++i) if (i->second.used < o->second.used) o = i; for (auto& q : o->second.b) lasting.erase(q.first.TShape().get()); partMemo.erase(o); }
}

std::vector<std::pair<std::string, std::string>> partsToFile(const Document& doc, double minMs) {
    std::vector<std::pair<std::string, std::string>> out; std::set<std::string> done;
    for (auto& f : doc.br().features) { if (f.type != "part") continue; auto k = doc.partKey.find(f.id); if (k == doc.partKey.end() || !done.insert(k->second).second) continue; auto it = partMemo.find(k->second); if (it == partMemo.end() || it->second.ms < minMs) continue;
        KeptPart& c = it->second; if (c.bin.empty()) { std::ostringstream os(std::ios::binary); json h = {{"ms", c.ms}, {"names", json::array()}}; TopoDS_Compound all; BRep_Builder bb; bb.MakeCompound(all); for (auto& q : c.b) { h["names"].push_back(q.second); bb.Add(all, q.first); } os << h.dump() << "\n"; BinTools::Write(all, os, false, false, BinTools_FormatVersion_CURRENT); c.bin = os.str(); }
        out.push_back({k->second, c.bin}); }
    return out;
}
void partFromFile(const std::string& key, const std::string& data) {
    if (partMemo.count(key)) return; std::istringstream is(data, std::ios::binary); std::string l; std::getline(is, l); json h = json::parse(l, nullptr, false); if (h.is_discarded()) return;
    TopoDS_Shape all; BinTools::Read(all, is); if (all.IsNull()) return; KeptPart c; c.used = ++partTick; c.ms = jget(h, "ms", 1000.0); c.bin = data; int n = 0;
    for (TopoDS_Iterator i(all); i.More(); i.Next(), n++) { c.b.push_back({i.Value(), n < (int)h["names"].size() ? h["names"].at(n).get<std::string>() : std::string("part")}); lasting[i.Value().TShape().get()] = key + strf(":%d", n); }
    if (n == (int)h["names"].size() && n) partMemo[key] = c;
}

static void exCombine(Document& doc, ModelState& st, Feature& f) {
    int target = jget(f.p, "target", -1);
    auto tools = intList(f.p, "tools");
    std::string op = jget(f.p, "op", std::string("join"));
    bool keep = jget(f.p, "keep", false);
    Body* t = st.body(target); if (!t) throw std::runtime_error("select a target body");
    TopoDS_Shape acc = t->shape;
    for (int id : tools) if (Body* b = st.body(id)) if (id != target) acc = boolOp(acc, b->shape, op);
    t = st.body(target);
    setShape(*t, acc);
    if (!keep) for (int id : tools) if (id != target) st.removeBody(id);
    (void)doc;
}

static void exOffsetFace(Document& doc, ModelState& st, Feature& f) {
    double d = L(f.p, "d", 1);
    auto refs = refList(f.p, "faces");
    if (refs.empty()) throw std::runtime_error("select faces");
    for (auto& r : refs) {
        Body* b = st.body(r.body); if (!b) continue;
        TopoDS_Shape s = r.resolve(st); if (s.IsNull()) continue;
        TopoDS_Face face = TopoDS::Face(s);
        BRepAdaptor_Surface sf(face);
        if (sf.GetType() != GeomAbs_Plane) {
            // non-planar: offset the whole face set via thick solid
            BRepOffset_MakeOffset mo; mo.Initialize(b->shape, 0, 1e-4); mo.SetOffsetOnFace(face, d); mo.MakeOffsetShape();
            if (!mo.IsDone()) throw std::runtime_error("offset face failed");
            setShape(*b, mo.Shape());
            continue;
        }
        gp_Dir n = faceNormal(face);
        TopoDS_Shape prism = BRepPrimAPI_MakePrism(face, gp_Vec(n) * d).Shape();
        setShape(*b, boolOp(b->shape, prism, d > 0 ? "join" : "cut"));
    }
    (void)doc;
}

static TopoDS_Shape toolShape(const ModelState& st, const json& ref, const TopoDS_Shape& around) {
    gp_Ax3 pl;
    if (planeOf(st, ref, pl)) {
        Bnd_Box bb; BRepBndLib::Add(around, bb);
        double s = 10 + std::sqrt(bb.SquareExtent());
        return BRepBuilderAPI_MakeFace(gp_Pln(pl), -s, s, -s, s).Face();
    }
    if (ref.contains("body")) { if (const Body* b = st.body(ref["body"].get<int>())) return b->shape; }
    if (ref.contains("face")) return GeomRef::fromJson(ref["face"]).resolve(st);
    return {};
}

static void exSplitBody(Document& doc, ModelState& st, Feature& f) {
    Body* b = st.body(jget(f.p, "body", -1)); if (!b) throw std::runtime_error("select a body to split");
    TopoDS_Shape tool = toolShape(st, f.p.value("tool", json()), b->shape);
    if (tool.IsNull()) throw std::runtime_error("select a splitting tool");
    BRepAlgoAPI_Splitter sp; TopTools_ListOfShape a, t; a.Append(b->shape); t.Append(tool);
    sp.SetArguments(a); sp.SetTools(t); sp.Build();
    if (!sp.IsDone()) throw std::runtime_error("split failed");
    auto parts = solidsOf(sp.Shape());
    if (parts.size() < 2) throw std::runtime_error("tool does not split the body");
    std::string base = b->name;
    setShape(*b, parts[0]);
    for (size_t i = 1; i < parts.size(); i++) newBody(st, doc, f, (int)i, parts[i], base + strf("(%d)", (int)i));
}

static void exSplitFace(Document& doc, ModelState& st, Feature& f) {
    auto refs = refList(f.p, "faces");
    if (refs.empty()) throw std::runtime_error("select faces");
    Body* b = st.body(refs[0].body); if (!b) throw std::runtime_error("body missing");
    TopoDS_Shape tool = toolShape(st, f.p.value("tool", json()), b->shape);
    if (tool.IsNull()) throw std::runtime_error("select a splitting tool");
    BRepAlgoAPI_Splitter sp; TopTools_ListOfShape a, t; a.Append(b->shape); t.Append(tool);
    sp.SetArguments(a); sp.SetTools(t); sp.Build();
    if (!sp.IsDone()) throw std::runtime_error("split face failed");
    // keep one solid with the split faces (faces are split, the volume is unchanged)
    BRepBuilderAPI_Sewing sw; sw.Add(sp.Shape()); sw.Perform();
    TopoDS_Shape r = sw.SewedShape();
    for (TopExp_Explorer ex(r, TopAbs_SHELL); ex.More(); ex.Next()) { BRepBuilderAPI_MakeSolid ms(TopoDS::Shell(ex.Current())); if (ms.IsDone()) { r = ms.Solid(); break; } }
    setShape(*b, r);
    (void)doc;
}

static void exMove(Document& doc, ModelState& st, Feature& f) {
    gp_Trsf t = trsfOf(f.p.value("m", json()));
    if (jget(f.p, "param", false)) {   // parametric move: dx..rz are expressions of user parameters, evaluated on every regenerate
        double rx = A(f.p, "rx", 0), ry = A(f.p, "ry", 0), rz = A(f.p, "rz", 0);
        gp_Pnt pv(L(f.p, "px", 0), L(f.p, "py", 0), L(f.p, "pz", 0));   // rotation centre (default origin)
        if (f.p.value("pivot", json()) == json("center")) bodiesCentre(st, bodiesAndGroups(doc, st, f.p), pv);   // the bodies' centre before the move
        gp_Trsf tx, ty, tz, tt;
        tx.SetRotation(gp_Ax1(pv, gp_Dir(1, 0, 0)), rx * M_PI / 180); ty.SetRotation(gp_Ax1(pv, gp_Dir(0, 1, 0)), ry * M_PI / 180);
        tz.SetRotation(gp_Ax1(pv, gp_Dir(0, 0, 1)), rz * M_PI / 180);
        tt.SetTranslation(gp_Vec(L(f.p, "dx", 0), L(f.p, "dy", 0), L(f.p, "dz", 0)));
        t = tt * tz * ty * tx;
    }
    bool copy = jget(f.p, "copy", false);
    int k = 0;
    for (int id : bodiesAndGroups(doc, st, f.p)) if (Body* b = st.body(id)) {
        TopoDS_Shape s = b->meshOnly ? TopoDS_Shape() : xformCopy(b->shape, t);
        if (copy) { std::string nm = b->name + " copy"; newBody(st, doc, f, k++, s, nm); }
        else if (!b->meshOnly) setShape(*b, s);
    }
    for (int id : intList(f.p, "sketches")) if (SketchObj* so = st.sketch(id)) { so->plane.Transform(t); rebuildSketchObj(*so); }
    for (int id : intList(f.p, "constructs")) if (Construct* c = st.construct(id)) c->ax.Transform(t);
}

static void exAlign(Document& doc, ModelState& st, Feature& f) {
    gp_Pnt a, b;
    if (!pointOf(st, f.p.value("from", json()), a) || !pointOf(st, f.p.value("to", json()), b)) throw std::runtime_error("select from/to geometry");
    gp_Trsf t; t.SetTranslation(a, b);
    for (int id : intList(f.p, "bodies")) if (Body* bd = st.body(id)) setShape(*bd, xformCopy(bd->shape, t));
    (void)doc;
}

static void exDelete(Document& doc, ModelState& st, Feature& f) {
    for (int id : intList(f.p, "bodies")) st.removeBody(id);
    for (int id : intList(f.p, "sketches")) st.sketches.erase(std::remove_if(st.sketches.begin(), st.sketches.end(), [&](const SketchObj& s) { return s.fid == id; }), st.sketches.end());
    for (int id : intList(f.p, "constructs")) st.constructs.erase(std::remove_if(st.constructs.begin(), st.constructs.end(), [&](const Construct& c) { return c.id == id && c.id >= 0; }), st.constructs.end());
    for (int id : intList(f.p, "forms")) st.forms.erase(std::remove_if(st.forms.begin(), st.forms.end(), [&](const FormObj& c) { return c.id == id; }), st.forms.end());
    (void)doc;
}

static void exMirror(Document& doc, ModelState& st, Feature& f) {
    gp_Ax3 pl; if (!planeOf(st, f.p.value("plane", json()), pl)) throw std::runtime_error("select a mirror plane");
    gp_Trsf t; t.SetMirror(gp_Ax2(pl.Location(), pl.Direction(), pl.XDirection()));
    std::string op = jget(f.p, "op", std::string("new"));
    int k = 0;
    for (int id : bodiesAndGroups(doc, st, f.p)) if (Body* b = st.body(id)) {
        TopoDS_Shape s = xformCopy(b->shape, t);
        if (op == "join") { setShape(*st.body(id), boolOp(st.body(id)->shape, s, "join")); }
        else { int src = b->id; Body& nb = newBody(st, doc, f, k++, s, b->name + " mirror"); inheritLook(doc, src, nb.id); }
    }
    for (auto& fc : refList(f.p, "faces")) {
        TopoDS_Shape s = fc.resolve(st); if (s.IsNull()) continue;
        newBody(st, doc, f, k++, xformCopy(s, t), "Mirror face");
    }
}

static void exPattern(Document& doc, ModelState& st, Feature& f) {
    std::string kind = jget(f.p, "kind", std::string("circular"));
    std::vector<gp_Trsf> T;
    if (kind == "circular") {
        gp_Ax1 ax; if (!axisOf(st, f.p.value("axis", json()), ax)) throw std::runtime_error("select an axis");
        int n = (int)N(f.p, "count", 4); double tot = A(f.p, "angle", 360);
        if (n < 2 || n > 20000) throw std::runtime_error("count must be from 2 to 20000");
        double step = std::fabs(tot) >= 360 ? 360.0 / n : tot / (n - 1);
        for (int i = 1; i < n; i++) { gp_Trsf t; t.SetRotation(ax, step * i * M_PI / 180.0); T.push_back(t); }
    } else {
        gp_Ax1 a1, a2; bool has2 = axisOf(st, f.p.value("dir2", json()), a2);
        if (!axisOf(st, f.p.value("dir1", json()), a1)) a1 = gp_Ax1(gp_Pnt(), gp_Dir(1, 0, 0));
        int n1 = (int)N(f.p, "n1", 3), n2 = has2 ? (int)N(f.p, "n2", 1) : 1;
        if (n1 < 1 || n2 < 1 || double(n1) * n2 > 20000) throw std::runtime_error("the copies in the two directions must be 1 or more, and 20000 at most together");
        double d1 = L(f.p, "d1", 20), d2 = L(f.p, "d2", 20);
        for (int i = 0; i < n1; i++) for (int j = 0; j < n2; j++) {
            if (!i && !j) continue;
            gp_Vec v = gp_Vec(a1.Direction()) * (d1 * i); if (has2) v += gp_Vec(a2.Direction()) * (d2 * j);
            gp_Trsf t; t.SetTranslation(v); T.push_back(t);
        }
    }
    bool join = jget(f.p, "op", std::string("new")) == "join";
    bool comp = jget(f.p, "op", std::string("new")) == "compound";   // copies kept apart in one body: no booleans (a tool for one big cut)
    int k = 0;
    for (int id : intList(f.p, "bodies")) {
        Body* b = st.body(id); if (!b) continue;
        TopoDS_Shape src = b->shape; std::string nm = b->name;
        if (comp) { TopoDS_Compound c; BRep_Builder bb; bb.MakeCompound(c); bb.Add(c, src); for (auto& t : T) bb.Add(c, xformCopy(src, t)); setShape(*b, c); continue; }
        for (auto& t : T) {
            TopoDS_Shape s = xformCopy(src, t);
            if (join) setShape(*st.body(id), boolOp(st.body(id)->shape, s, "join"));
            else { int n = k + 1; Body& nb = newBody(st, doc, f, k++, s, nm + strf(" (%d)", n)); inheritLook(doc, id, nb.id); }
        }
    }
}

static void exThicken(Document& doc, ModelState& st, Feature& f) {
    double t = L(f.p, "t", 1);
    std::vector<TopoDS_Shape> src;
    for (auto& r : refList(f.p, "faces")) { TopoDS_Shape s = r.resolve(st); if (!s.IsNull()) src.push_back(s); }
    for (int id : intList(f.p, "bodies")) if (Body* b = st.body(id)) src.push_back(b->shape);
    if (src.empty()) throw std::runtime_error("select surfaces");
    BRepBuilderAPI_Sewing sw; for (auto& s : src) sw.Add(s); sw.Perform();
    TopoDS_Shape shell = sw.SewedShape();
    BRepOffset_MakeOffset mo;
    mo.Initialize(shell, t, 1e-4, BRepOffset_Skin, Standard_False, Standard_False, GeomAbs_Arc, Standard_True);
    mo.MakeOffsetShape();
    if (!mo.IsDone()) throw std::runtime_error("thicken failed");
    applyOp(st, doc, f, mo.Shape(), jget(f.p, "op", std::string("new")), f.p.value("targets", json::array()));
}

static void exBoundaryFill(Document& doc, ModelState& st, Feature& f) {
    TopTools_ListOfShape args;
    Bnd_Box bb;
    for (int id : intList(f.p, "bodies")) if (Body* b = st.body(id)) { args.Append(b->shape); BRepBndLib::Add(b->shape, bb); }
    if (args.IsEmpty()) throw std::runtime_error("select tool bodies / surfaces");
    double s = 10 + std::sqrt(bb.SquareExtent());
    if (f.p.contains("planes")) for (auto& pr : f.p["planes"]) { gp_Ax3 pl; if (planeOf(st, pr, pl)) args.Append(BRepBuilderAPI_MakeFace(gp_Pln(pl), -s, s, -s, s).Face()); }
    BOPAlgo_MakerVolume mv; mv.SetArguments(args); mv.SetIntersect(Standard_True); mv.Perform();
    if (mv.HasErrors()) throw std::runtime_error("boundary fill failed");
    auto cells = solidsOf(mv.Shape());
    auto keep = intList(f.p, "cells");
    std::vector<TopoDS_Shape> chosen;
    for (size_t i = 0; i < cells.size(); i++) if (keep.empty() || std::find(keep.begin(), keep.end(), (int)i) != keep.end()) chosen.push_back(cells[i]);
    if (chosen.empty()) throw std::runtime_error("no enclosed cells");
    applyOp(st, doc, f, compound(chosen), jget(f.p, "op", std::string("new")), f.p.value("targets", json::array()));
}

// ---------------------------------------------------------------- construction geometry
static Construct& newConstruct(ModelState& st, Feature& f, CType t, const gp_Ax3& ax) {
    Construct c; c.id = f.id * 100; c.fid = f.id; c.type = t; c.ax = ax; c.name = f.name; c.visible = jget(f.p, "visible", true);
    if (Construct* ex = st.construct(c.id)) { *ex = c; return *ex; }
    st.constructs.push_back(c); return st.constructs.back();
}

static void exCPlane(Document& doc, ModelState& st, Feature& f) {
    std::string mode = jget(f.p, "mode", std::string("offset"));
    gp_Ax3 out;
    json refs = f.p.value("refs", json::array());
    auto ref = [&](size_t i) { return i < refs.size() ? refs[i] : json(); };
    if (mode == "offset") {
        gp_Ax3 pl; if (!planeOf(st, ref(0), pl)) throw std::runtime_error("select a plane or planar face");
        double d = L(f.p, "d", 10);
        out = gp_Ax3(pl.Location().Translated(gp_Vec(pl.Direction()) * d), pl.Direction(), pl.XDirection());
    } else if (mode == "angle") {
        gp_Ax1 ax; if (!axisOf(st, ref(0), ax)) throw std::runtime_error("select a line / edge / axis");
        double a = A(f.p, "angle", 45) * M_PI / 180.0;
        gp_Ax3 base;
        if (!planeOf(st, ref(1), base)) {
            gp_Dir n = std::fabs(ax.Direction().Z()) < 0.9 ? gp_Dir(0, 0, 1) : gp_Dir(1, 0, 0);
            gp_Dir x = ax.Direction(); gp_Dir y = n.Crossed(x); base = gp_Ax3(ax.Location(), x.Crossed(y), x);
        }
        gp_Dir x = ax.Direction();
        gp_Dir n0 = base.Direction();
        gp_Vec nv = gp_Vec(n0) - gp_Vec(x) * gp_Vec(n0).Dot(gp_Vec(x));
        if (nv.Magnitude() < 1e-9) nv = gp_Vec(gp_Dir(x.Crossed(gp_Dir(0, 0, 1))));
        gp_Ax3 pl(ax.Location(), gp_Dir(nv), x);
        pl.Rotate(ax, a);
        out = pl;
    } else if (mode == "midplane") {
        gp_Ax3 a, b; if (!planeOf(st, ref(0), a) || !planeOf(st, ref(1), b)) throw std::runtime_error("select two planes");
        gp_Pnt m((a.Location().XYZ() + b.Location().XYZ()) / 2);
        gp_Vec n = gp_Vec(a.Direction()) + (gp_Vec(a.Direction()).Dot(gp_Vec(b.Direction())) >= 0 ? gp_Vec(b.Direction()) : -gp_Vec(b.Direction()));
        if (n.Magnitude() < 1e-9) n = gp_Vec(a.Direction());
        gp_Dir nd(n); gp_Dir xd = a.XDirection();
        gp_Vec xv = gp_Vec(xd) - gp_Vec(nd) * gp_Vec(xd).Dot(gp_Vec(nd)); if (xv.Magnitude() < 1e-9) xv = gp_Vec(gp_Dir(nd.Crossed(gp_Dir(0, 1, 0))));
        // project midpoint location onto the bisector: use the average of both origins
        out = gp_Ax3(m, nd, gp_Dir(xv));
    } else if (mode == "tangent") {
        TopoDS_Shape s = GeomRef::fromJson(ref(0).value("face", json())).resolve(st);
        if (s.IsNull()) throw std::runtime_error("select a cylindrical/conical face");
        gp_Pnt at; if (!pointOf(st, ref(1), at)) { GProp_GProps gp; measure::placeSurface(s, gp); at = gp.CentreOfMass(); }
        Handle(Geom_Surface) surf = BRep_Tool::Surface(TopoDS::Face(s));
        GeomAPI_ProjectPointOnSurf pp(at, surf);
        if (!pp.NbPoints()) throw std::runtime_error("projection failed");
        double u, v; pp.LowerDistanceParameters(u, v);
        gp_Pnt p; gp_Vec du, dv; surf->D1(u, v, p, du, dv);
        gp_Vec n = du.Crossed(dv); if (n.Magnitude() < 1e-12) throw std::runtime_error("degenerate surface");
        out = gp_Ax3(p, gp_Dir(n), gp_Dir(du));
    } else if (mode == "perpendicular" || mode == "alongPath") {
        TopoDS_Shape s;
        if (ref(0).contains("edge")) s = GeomRef::fromJson(ref(0)["edge"]).resolve(st);
        else if (ref(0).contains("sk")) s = wireOf(st, json::array({ref(0)}));
        if (s.IsNull()) throw std::runtime_error("select an edge / path");
        TopoDS_Edge e = TopoDS::Edge(TopExp_Explorer(s, TopAbs_EDGE).Current());
        BRepAdaptor_Curve c(e);
        double t = N(f.p, "t", mode == "perpendicular" ? 0.0 : 0.5);
        double par = c.FirstParameter() + t * (c.LastParameter() - c.FirstParameter());
        gp_Pnt p; gp_Vec d; c.D1(par, p, d); if (d.Magnitude() < 1e-12) throw std::runtime_error("degenerate edge");
        gp_Dir n(d); gp_Dir x = std::fabs(n.Z()) < 0.9 ? gp_Dir(gp_Vec(n).Crossed(gp_Vec(0, 0, 1))) : gp_Dir(gp_Vec(n).Crossed(gp_Vec(1, 0, 0)));
        out = gp_Ax3(p, n, x);
    } else if (mode == "twoEdges") {
        gp_Ax1 a, b; if (!axisOf(st, ref(0), a) || !axisOf(st, ref(1), b)) throw std::runtime_error("select two coplanar lines");
        gp_Vec n = gp_Vec(a.Direction()).Crossed(gp_Vec(a.Location(), b.Location()));
        if (n.Magnitude() < 1e-9) n = gp_Vec(a.Direction()).Crossed(gp_Vec(b.Direction()));
        if (n.Magnitude() < 1e-9) throw std::runtime_error("lines are colinear");
        out = gp_Ax3(a.Location(), gp_Dir(n), a.Direction());
    } else if (mode == "threePoints") {
        gp_Pnt a, b, c; if (!pointOf(st, ref(0), a) || !pointOf(st, ref(1), b) || !pointOf(st, ref(2), c)) throw std::runtime_error("select three points");
        gp_Vec n = gp_Vec(a, b).Crossed(gp_Vec(a, c)); if (n.Magnitude() < 1e-9) throw std::runtime_error("points are colinear");
        out = gp_Ax3(a, gp_Dir(n), gp_Dir(gp_Vec(a, b)));
    } else throw std::runtime_error("unknown plane mode " + mode);
    newConstruct(st, f, CType::Plane, out);
    (void)doc;
}

static void exCAxis(Document& doc, ModelState& st, Feature& f) {
    std::string mode = jget(f.p, "mode", std::string("twoPoints"));
    json refs = f.p.value("refs", json::array());
    auto ref = [&](size_t i) { return i < refs.size() ? refs[i] : json(); };
    gp_Ax1 ax;
    if (mode == "cylinder" || mode == "edge") { if (!axisOf(st, ref(0), ax)) throw std::runtime_error("select a cylinder/cone/torus face or edge"); }
    else if (mode == "perpFace") {
        TopoDS_Shape s = GeomRef::fromJson(ref(0).value("face", json())).resolve(st); if (s.IsNull()) throw std::runtime_error("select a face");
        gp_Pnt p; if (!pointOf(st, ref(1), p)) { GProp_GProps gp; measure::placeSurface(s, gp); p = gp.CentreOfMass(); }
        ax = gp_Ax1(p, faceNormal(TopoDS::Face(s)));
    } else if (mode == "twoPlanes") {
        gp_Ax3 a, b; if (!planeOf(st, ref(0), a) || !planeOf(st, ref(1), b)) throw std::runtime_error("select two planes");
        gp_Vec d = gp_Vec(a.Direction()).Crossed(gp_Vec(b.Direction())); if (d.Magnitude() < 1e-9) throw std::runtime_error("planes are parallel");
        // point on both planes: solve with least squares along d
        gp_Vec na(a.Direction()), nb(b.Direction());
        double da = na.Dot(gp_Vec(a.Location().XYZ())), db = nb.Dot(gp_Vec(b.Location().XYZ()));
        gp_Vec dn = d.Normalized();
        gp_Vec p = (nb.Crossed(dn) * da + dn.Crossed(na) * db) / d.Magnitude();
        ax = gp_Ax1(gp_Pnt(p.XYZ()), gp_Dir(d));
    } else if (mode == "twoPoints") {
        gp_Pnt a, b; if (!pointOf(st, ref(0), a) || !pointOf(st, ref(1), b) || a.Distance(b) < 1e-9) throw std::runtime_error("select two points");
        ax = gp_Ax1(a, gp_Dir(gp_Vec(a, b)));
    } else throw std::runtime_error("unknown axis mode " + mode);
    gp_Dir x = std::fabs(ax.Direction().Z()) < 0.9 ? gp_Dir(gp_Vec(ax.Direction()).Crossed(gp_Vec(0, 0, 1))) : gp_Dir(1, 0, 0);
    newConstruct(st, f, CType::Axis, gp_Ax3(ax.Location(), ax.Direction(), x));
    (void)doc;
}

static void exCPoint(Document& doc, ModelState& st, Feature& f) {
    std::string mode = jget(f.p, "mode", std::string("vertex"));
    json refs = f.p.value("refs", json::array());
    auto ref = [&](size_t i) { return i < refs.size() ? refs[i] : json(); };
    gp_Pnt p;
    if (mode == "vertex" || mode == "center") { if (!pointOf(st, ref(0), p)) throw std::runtime_error("select a vertex / circular edge / sphere"); }
    else if (mode == "twoEdges") {
        gp_Ax1 a, b; if (!axisOf(st, ref(0), a) || !axisOf(st, ref(1), b)) throw std::runtime_error("select two lines");
        gp_Lin la(a), lb(b);
        // closest point between lines
        gp_Vec u(a.Direction()), v(b.Direction()), w(b.Location(), a.Location());
        double aa = u.Dot(u), bb = u.Dot(v), cc = v.Dot(v), dd = u.Dot(w), ee = v.Dot(w), den = aa * cc - bb * bb;
        if (std::fabs(den) < 1e-12) throw std::runtime_error("lines are parallel");
        double s = (bb * ee - cc * dd) / den;
        p = a.Location().Translated(u * s);
    } else if (mode == "threePlanes") {
        gp_Ax3 a, b, c; if (!planeOf(st, ref(0), a) || !planeOf(st, ref(1), b) || !planeOf(st, ref(2), c)) throw std::runtime_error("select three planes");
        gp_Vec n1(a.Direction()), n2(b.Direction()), n3(c.Direction());
        double d1 = n1.Dot(gp_Vec(a.Location().XYZ())), d2 = n2.Dot(gp_Vec(b.Location().XYZ())), d3 = n3.Dot(gp_Vec(c.Location().XYZ()));
        double det = n1.Dot(n2.Crossed(n3)); if (std::fabs(det) < 1e-12) throw std::runtime_error("planes do not meet in a point");
        gp_Vec r = (n2.Crossed(n3) * d1 + n3.Crossed(n1) * d2 + n1.Crossed(n2) * d3) / det;
        p = gp_Pnt(r.XYZ());
    } else if (mode == "edgePlane") {
        gp_Ax1 a; gp_Ax3 pl; if (!axisOf(st, ref(0), a) || !planeOf(st, ref(1), pl)) throw std::runtime_error("select an edge and a plane");
        double den = gp_Vec(a.Direction()).Dot(gp_Vec(pl.Direction())); if (std::fabs(den) < 1e-12) throw std::runtime_error("edge is parallel to plane");
        double t = gp_Vec(a.Location(), pl.Location()).Dot(gp_Vec(pl.Direction())) / den;
        p = a.Location().Translated(gp_Vec(a.Direction()) * t);
    } else if (mode == "alongPath") {
        TopoDS_Shape s = GeomRef::fromJson(ref(0).value("edge", json())).resolve(st); if (s.IsNull()) throw std::runtime_error("select an edge");
        BRepAdaptor_Curve c(TopoDS::Edge(s)); double t = N(f.p, "t", 0.5);
        p = c.Value(c.FirstParameter() + t * (c.LastParameter() - c.FirstParameter()));
    } else throw std::runtime_error("unknown point mode " + mode);
    newConstruct(st, f, CType::Point, gp_Ax3(p, gp_Dir(0, 0, 1), gp_Dir(1, 0, 0)));
    (void)doc;
}

static void exUCS(Document& doc, ModelState& st, Feature& f) {
    gp_Pnt o(0, 0, 0); pointOf(st, f.p.value("origin", json()), o);
    auto z = jget(f.p, "z", std::vector<double>{0, 0, 1}), x = jget(f.p, "x", std::vector<double>{1, 0, 0});
    gp_Ax3 ax(o, gp_Dir(z[0], z[1], z[2]), gp_Dir(x[0], x[1], x[2]));
    Construct& pl = newConstruct(st, f, CType::Plane, ax); pl.name = f.name + " XY";
    (void)doc;
}

// ---------------------------------------------------------------- surface workspace
static void exPatch(Document& doc, ModelState& st, Feature& f) {
    auto faces = profilesOf(st, f.p.value("profiles", json::array()));
    int k = 0;
    for (auto& fc : faces) newBody(st, doc, f, k++, fc, "");
    if (f.p.contains("edges") || f.p.contains("curves")) {
        BRepFill_Filling fill;
        int n = 0;
        for (auto& r : refList(f.p, "edges")) { TopoDS_Shape s = r.resolve(st); if (!s.IsNull()) { fill.Add(TopoDS::Edge(s), GeomAbs_C0); n++; } }
        if (f.p.contains("curves")) {
            TopoDS_Wire w = wireOf(st, f.p["curves"]);
            for (TopExp_Explorer ex(w, TopAbs_EDGE); ex.More(); ex.Next()) { fill.Add(TopoDS::Edge(ex.Current()), GeomAbs_C0); n++; }
        }
        if (n) { fill.Build(); if (!fill.IsDone()) throw std::runtime_error("patch failed (boundary must be closed)"); newBody(st, doc, f, k++, fill.Face(), ""); }
    }
    if (!k) throw std::runtime_error("select a closed boundary or profile");
}

// a pole / grid coordinate: a number, or an expression of the user parameters ("712.3+0.84*POD_CROWN_DZ"), so a
// NURBS patch built from numbers can still follow the design parameters on every regenerate
static double coordOf(const json& v, const char* what) {
    if (v.is_number()) return v.get<double>();
    if (v.is_string()) { double r; std::string e; if (Expr::eval(v.get<std::string>(), ExprKind::Length, r, &e)) return r; throw std::runtime_error(std::string(what) + ": " + e); }
    throw std::runtime_error(std::string(what) + ": number or expression expected");
}

// NURBS patch through a grid of points (rows x cols, row-major x,y,z): one B-spline face, approximated to a tolerance.
// The NURBS surfacing style builds each panel as one such patch (packed: a single face per panel, Class-A style).
static void exGridSurf(Document& doc, ModelState& st, Feature& f) {
    int rows = jget(f.p, "rows", 0), cols = jget(f.p, "cols", 0);
    const json& pts = f.p.at("pts");
    if (rows < 2 || cols < 2 || (int)pts.size() != rows * cols * 3) throw std::runtime_error("grid: rows x cols x 3 numbers expected");
    TColgp_Array2OfPnt a(1, rows, 1, cols);
    for (int i = 0; i < rows; i++) for (int j = 0; j < cols; j++) {
        int k = 3 * (i * cols + j);
        a(i + 1, j + 1) = gp_Pnt(coordOf(pts[k], "grid"), coordOf(pts[k + 1], "grid"), coordOf(pts[k + 2], "grid"));
    }
    int dmax = std::clamp(jget(f.p, "deg", 3), 1, 8);
    GeomAPI_PointsToBSplineSurface fit;
    fit.Init(a, std::min(3, dmax), dmax, GeomAbs_C2, jget(f.p, "tol", 0.2));
    if (!fit.IsDone()) throw std::runtime_error("grid surface: fit failed");
    BRepBuilderAPI_MakeFace mf(fit.Surface(), Precision::Confusion());
    if (!mf.IsDone()) throw std::runtime_error("grid surface: face failed");
    newBody(st, doc, f, 0, mf.Face(), "");
}

// exact B-spline surface from poles and knots (designed in Python: what was designed is what the kernel holds)
static void exBSplSurf(Document& doc, ModelState& st, Feature& f) {
    int ud = jget(f.p, "udeg", 3), vd = jget(f.p, "vdeg", 3), nu = jget(f.p, "nu", 0), nv = jget(f.p, "nv", 0);
    const json& P = f.p.at("poles");
    if (nu < 2 || nv < 2 || (int)P.size() != nu * nv * 3) throw std::runtime_error("bspline: nu x nv x 3 pole numbers expected");
    auto arr = [&](const char* k, TColStd_Array1OfReal& out) { const json& a = f.p.at(k); out.Resize(1, (int)a.size(), false); for (size_t i = 0; i < a.size(); i++) out((int)i + 1) = a[i].get<double>(); };
    auto arri = [&](const char* k, TColStd_Array1OfInteger& out) { const json& a = f.p.at(k); out.Resize(1, (int)a.size(), false); for (size_t i = 0; i < a.size(); i++) out((int)i + 1) = a[i].get<int>(); };
    TColgp_Array2OfPnt poles(1, nu, 1, nv);
    for (int i = 0; i < nu; i++) for (int j = 0; j < nv; j++) { int k = 3 * (i * nv + j); poles(i + 1, j + 1) = gp_Pnt(coordOf(P[k], "bspline pole"), coordOf(P[k + 1], "bspline pole"), coordOf(P[k + 2], "bspline pole")); }
    TColStd_Array1OfReal UK(1, 1), VK(1, 1); TColStd_Array1OfInteger UM(1, 1), VM(1, 1);
    arr("uknots", UK); arr("vknots", VK); arri("umults", UM); arri("vmults", VM);
    Handle(Geom_BSplineSurface) bs = new Geom_BSplineSurface(poles, UK, VK, UM, VM, ud, vd);
    BRepBuilderAPI_MakeFace mf(bs, Precision::Confusion());
    if (!mf.IsDone()) throw std::runtime_error("bspline: face failed");
    newBody(st, doc, f, 0, mf.Face(), "");
}

// trim: split a surface body by tool bodies and keep the pieces nearest the keep points (or drop those nearest drop points)
static void exSplitKeep(Document& doc, ModelState& st, Feature& f) {
    Body* b = st.body(jget(f.p, "body", -1)); if (!b) throw std::runtime_error("trim: select a surface body");
    BRepAlgoAPI_Splitter sp;
    TopTools_ListOfShape args, tools; args.Append(b->shape);
    for (int id : intList(f.p, "tools")) if (Body* t = st.body(id)) tools.Append(t->shape);
    if (tools.IsEmpty()) throw std::runtime_error("trim: select tool bodies");
    sp.SetArguments(args); sp.SetTools(tools); sp.Build();
    if (!sp.IsDone()) throw std::runtime_error("trim: split failed");
    std::vector<TopoDS_Face> pieces;
    for (TopExp_Explorer ex(sp.Shape(), TopAbs_FACE); ex.More(); ex.Next()) pieces.push_back(TopoDS::Face(ex.Current()));
    auto pts = [&](const char* k) { std::vector<gp_Pnt> v; if (f.p.contains(k)) for (auto& q : f.p[k]) v.push_back(gp_Pnt(q.at(0).get<double>(), q.at(1).get<double>(), q.at(2).get<double>())); return v; };
    auto keepP = pts("keep"), dropP = pts("drop");
    auto nearest = [&](const gp_Pnt& p) { int best = -1; double bd = 1e300; BRepBuilderAPI_MakeVertex mv(p);
        for (size_t i = 0; i < pieces.size(); i++) { BRepExtrema_DistShapeShape d(mv.Vertex(), pieces[i]); if (d.IsDone() && d.Value() < bd) { bd = d.Value(); best = (int)i; } }
        return best; };
    if (pieces.size() <= 1) { if (!jget(f.p, "keepTools", false)) for (int id : intList(f.p, "tools")) st.removeBody(id); return; }   // the tool misses it: unchanged
    std::vector<char> on(pieces.size(), keepP.empty() ? 1 : 0);
    for (auto& p : keepP) { int i = nearest(p); if (i >= 0) on[i] = 1; }
    for (auto& p : dropP) { int i = nearest(p); if (i >= 0) on[i] = 0; }
    std::vector<TopoDS_Shape> kept; for (size_t i = 0; i < pieces.size(); i++) if (on[i]) kept.push_back(pieces[i]);
    if (kept.empty()) throw std::runtime_error("trim: nothing kept");
    BRepBuilderAPI_Sewing sw(1e-4); for (auto& k : kept) sw.Add(k); sw.Perform();
    setShape(*b, kept.size() == 1 ? kept[0] : sw.SewedShape());
    if (!jget(f.p, "keepTools", false)) for (int id : intList(f.p, "tools")) st.removeBody(id);
    (void)doc;
}

static void exRuled(Document& doc, ModelState& st, Feature& f) {
    auto refs = refList(f.p, "edges");
    if (refs.size() < 2) throw std::runtime_error("select two edges");
    TopoDS_Shape a = refs[0].resolve(st), b = refs[1].resolve(st);
    if (a.IsNull() || b.IsNull()) throw std::runtime_error("edges not found");
    newBody(st, doc, f, 0, BRepFill::Face(TopoDS::Edge(a), TopoDS::Edge(b)), "");
}

static void exSOffset(Document& doc, ModelState& st, Feature& f) {
    double d = L(f.p, "d", 5);
    int k = 0;
    std::vector<TopoDS_Shape> src;
    for (auto& r : refList(f.p, "faces")) { TopoDS_Shape s = r.resolve(st); if (!s.IsNull()) src.push_back(s); }
    for (int id : intList(f.p, "bodies")) if (Body* b = st.body(id)) src.push_back(b->shape);
    for (auto& s : src) {
        BRepOffsetAPI_MakeOffsetShape mo; mo.PerformBySimple(s, d);
        if (!mo.IsDone()) throw std::runtime_error("offset failed");
        newBody(st, doc, f, k++, mo.Shape(), "");
    }
    if (!k) throw std::runtime_error("select faces or bodies");
}

static void exStitch(Document& doc, ModelState& st, Feature& f) {
    auto ids = intList(f.p, "bodies");
    if (ids.empty()) throw std::runtime_error("select surface bodies");
    for (int id : ids) if (!st.body(id)) throw std::runtime_error(strf("stitch: body %d is not in the design", id));
    BRepBuilderAPI_Sewing sw(L(f.p, "tol", 0.01));
    for (int id : ids) if (Body* b = st.body(id)) sw.Add(b->shape);
    sw.Perform();
    TopoDS_Shape r = sw.SewedShape();
    if (r.IsNull()) throw std::runtime_error("stitch: nothing to sew");
    for (TopExp_Explorer ex(r, TopAbs_SHELL); ex.More(); ex.Next()) {
        TopoDS_Shell sh = TopoDS::Shell(ex.Current());
        BRepBuilderAPI_MakeSolid ms(sh);
        if (ms.IsDone() && BRepCheck_Analyzer(ms.Solid()).IsValid()) { r = ms.Solid(); break; }
    }
    Body* first = st.body(ids[0]);
    setShape(*first, r);
    for (size_t i = 1; i < ids.size(); i++) st.removeBody(ids[i]);
    (void)doc;
}

static void exUnstitch(Document& doc, ModelState& st, Feature& f) {
    int k = 0;
    for (int id : intList(f.p, "bodies")) if (Body* b = st.body(id)) {
        std::vector<TopoDS_Shape> faces;
        for (TopExp_Explorer ex(b->shape, TopAbs_FACE); ex.More(); ex.Next()) faces.push_back(ex.Current());
        std::string nm = b->name;
        st.removeBody(id);
        for (auto& fc : faces) { int kk = k++; newBody(st, doc, f, kk, fc, nm + strf(".%d", kk)); }   // same names as gcc made before (argument order)
    }
}

static void exReverse(Document& doc, ModelState& st, Feature& f) {
    for (int id : intList(f.p, "bodies")) if (Body* b = st.body(id)) setShape(*b, b->shape.Reversed());
    (void)doc;
}

static void exTrim(Document& doc, ModelState& st, Feature& f) {
    Body* b = st.body(jget(f.p, "body", -1)); if (!b) throw std::runtime_error("select a surface to trim");
    TopoDS_Shape tool = toolShape(st, f.p.value("tool", json()), b->shape);
    if (tool.IsNull()) throw std::runtime_error("select a trim tool");
    BRepAlgoAPI_Splitter sp; TopTools_ListOfShape a, t; a.Append(b->shape); t.Append(tool); sp.SetArguments(a); sp.SetTools(t); sp.Build();
    if (!sp.IsDone()) throw std::runtime_error("trim failed");
    // remove the faces nearest to the picked points
    std::vector<TopoDS_Shape> faces;
    for (TopExp_Explorer ex(sp.Shape(), TopAbs_FACE); ex.More(); ex.Next()) faces.push_back(ex.Current());
    std::set<int> drop;
    if (f.p.contains("remove")) for (auto& pp : f.p["remove"]) {
        gp_Pnt P(pp[0], pp[1], pp[2]); int best = -1; double bd = 1e300;
        for (size_t i = 0; i < faces.size(); i++) { GProp_GProps gp; measure::placeSurface(faces[i], gp); double d = gp.CentreOfMass().Distance(P); if (d < bd) { bd = d; best = (int)i; } }
        if (best >= 0) drop.insert(best);
    }
    std::vector<TopoDS_Shape> keep; for (size_t i = 0; i < faces.size(); i++) if (!drop.count((int)i)) keep.push_back(faces[i]);
    BRepBuilderAPI_Sewing sw; for (auto& s : keep) sw.Add(s); sw.Perform();
    setShape(*b, sw.SewedShape());
    (void)doc;
}

static void exUntrim(Document& doc, ModelState& st, Feature& f) {
    int k = 0;
    for (auto& r : refList(f.p, "faces")) {
        TopoDS_Shape s = r.resolve(st); if (s.IsNull()) continue;
        Handle(Geom_Surface) surf = BRep_Tool::Surface(TopoDS::Face(s));
        double u0, u1, v0, v1; BRepTools::UVBounds(TopoDS::Face(s), u0, u1, v0, v1);
        if (surf->IsKind(STANDARD_TYPE(Geom_Plane))) { double du = (u1 - u0) * 0.1, dv = (v1 - v0) * 0.1; u0 -= du; u1 += du; v0 -= dv; v1 += dv; }
        newBody(st, doc, f, k++, BRepBuilderAPI_MakeFace(surf, u0, u1, v0, v1, 1e-6).Face(), "");
    }
    if (!k) throw std::runtime_error("select a trimmed face");
}

static void exExtend(Document& doc, ModelState& st, Feature& f) {
    double d = L(f.p, "d", 5);
    int k = 0;
    for (auto& r : refList(f.p, "faces")) {
        TopoDS_Shape s = r.resolve(st); if (s.IsNull()) continue;
        TopoDS_Face face = TopoDS::Face(s);
        BRepAdaptor_Surface sf(face);
        if (sf.GetType() != GeomAbs_Plane) throw std::runtime_error("extend supports planar faces in 0.0.1");
        BRepOffsetAPI_MakeOffset mo(face, GeomAbs_Intersection); mo.Perform(d);
        if (!mo.IsDone()) throw std::runtime_error("extend failed");
        TopoDS_Wire w = TopoDS::Wire(TopExp_Explorer(mo.Shape(), TopAbs_WIRE).Current());
        newBody(st, doc, f, k++, BRepBuilderAPI_MakeFace(sf.Plane(), w).Face(), "");
    }
    if (!k) throw std::runtime_error("select faces");
}

// ---------------------------------------------------------------- data features
// import orientation: {"rot": {"axis": [x,y,z], "deg": a}} (0.0.3: {"rotX": deg})
static gp_Trsf importRotation(const json& p) {
    gp_Trsf r;
    if (p.contains("rot") && p["rot"].is_object()) {
        auto ax = p["rot"].value("axis", json::array({1, 0, 0}));
        gp_Vec v(ax.at(0).get<double>(), ax.at(1).get<double>(), ax.at(2).get<double>());
        double deg = p["rot"].value("deg", 0.0);
        if (v.Magnitude() > 1e-9 && deg != 0) r.SetRotation(gp_Ax1(gp::Origin(), gp_Dir(v)), deg * M_PI / 180);
    } else if (double rx = jget(p, "rotX", 0.0); rx != 0) r.SetRotation(gp::OX(), rx * M_PI / 180);
    return r;
}

// the same data with the same placing gives the same shape object again: parts made from an import stay in the memo of exPart
static std::map<std::string, TopoDS_Shape> importMemo;
std::string importKey(const json& p, const std::string& blob) { return hash2("import|" + p.dump() + "|" + hash2(blob)); }
TopoDS_Shape importShape(const json& p, const std::string& blob) {
    TopoDS_Shape s; std::istringstream is(blob); BRep_Builder bb;
    BRepTools::Read(s, is, bb);
    if (s.IsNull()) throw std::runtime_error("bad shape data");
    gp_Trsf r = importRotation(p); double sc = jget(p, "scale", 1.0);
    if (r.Form() != gp_Identity || sc != 1) {
        gp_Trsf k; k.SetScale(gp::Origin(), sc);
        s = xformCopy(s, k * r);
    }
    return s;
}
void adoptImport(const std::string& key, const TopoDS_Shape& s) { if (importMemo.size() > 40) importMemo.clear(); importMemo[key] = s; }
// the bodies an import gives: shape and name of each
std::vector<std::pair<TopoDS_Shape, std::string>> importBodies(const json& p, const TopoDS_Shape& s) {
    std::string nm = jget(p, "name", std::string("Import"));
    // pieces: solids, then shells outside any solid, then faces outside any shell (surface bodies are kept)
    auto pieces = [](const TopoDS_Shape& x) {
        std::vector<TopoDS_Shape> v = solidsOf(x);
        size_t ns = v.size();
        for (TopExp_Explorer ex(x, TopAbs_SHELL, TopAbs_SOLID); ex.More(); ex.Next()) v.push_back(ex.Current());
        for (TopExp_Explorer ex(x, TopAbs_FACE, TopAbs_SHELL); ex.More(); ex.Next()) v.push_back(ex.Current());
        return std::make_pair(v, ns);
    };
    std::vector<std::pair<TopoDS_Shape, std::string>> out;
    json names = p.value("names", json());
    if (names.is_array() && !names.empty() && s.ShapeType() == TopAbs_COMPOUND) {   // named STEP parts
        size_t i = 0;
        for (TopoDS_Iterator it(s); it.More(); it.Next(), i++) {
            std::string pn = i < names.size() && names[i].is_string() ? names[i].get<std::string>() : nm + strf(" %d", (int)i + 1);
            auto pr = pieces(it.Value()); auto& pc = pr.first;
            if (jget(p, "whole", false) && pc.size() > 1 && pr.second == pc.size()) { out.push_back({it.Value(), pn}); continue; }   // one named part of several solids (a blade row, a bolt circle) stays one body
            for (size_t j = 0; j < pc.size(); j++) out.push_back({pc[j], pc.size() > 1 ? pn + strf(" %d", (int)j + 1) : pn});
        }
    } else {
        auto pc = pieces(s);
        for (size_t j = 0; j < pc.first.size(); j++)
            out.push_back({pc.first[j], j < pc.second ? nm + strf(" %d", (int)j + 1) : nm + strf(" surface %d", (int)(j - pc.second) + 1)});
    }
    if (out.size() > 1 && jget(p, "split", true)) return out;
    return {{s, out.size() == 1 && names.is_array() && !names.empty() ? out[0].second : nm}};
}

static void exImport(Document& doc, ModelState& st, Feature& f) {
    std::string key = jget(f.p, "blob", std::string());
    auto it = doc.blobs.find(key);
    if (it == doc.blobs.end()) throw std::runtime_error("imported data missing");
    if (jget(f.p, "mesh", false)) {
        auto m = meshFromBlob(it->second);
        if (!m) throw std::runtime_error("bad mesh data");
        gp_Trsf R = importRotation(f.p); double sc = jget(f.p, "scale", 1.0);
        if (R.Form() != gp_Identity || sc != 1) {
            auto xf = [&](std::vector<float>& v, size_t i, bool scaleIt) {
                gp_XYZ q(v[i], v[i + 1], v[i + 2]); R.Transforms(q);
                double k = scaleIt ? sc : 1.0;
                v[i] = (float)(q.X() * k); v[i + 1] = (float)(q.Y() * k); v[i + 2] = (float)(q.Z() * k);
            };
            auto mm = std::make_shared<MeshData>(*m);
            for (size_t i = 0; i + 2 < mm->pos.size(); i += 3) xf(mm->pos, i, true);
            for (size_t i = 0; i + 2 < mm->nrm.size(); i += 3) xf(mm->nrm, i, false);
            for (auto& e : mm->edges) for (size_t i = 0; i + 2 < e.size(); i += 3) xf(e, i, true);
            for (size_t i = 0; i + 2 < mm->verts.size(); i += 3) xf(mm->verts, i, true);
            for (int a = 0; a < 3; a++) { mm->bbMin[a] = 1e30f; mm->bbMax[a] = -1e30f; }
            for (size_t i = 0; i + 2 < mm->pos.size(); i += 3) for (int a = 0; a < 3; a++) { mm->bbMin[a] = std::min(mm->bbMin[a], mm->pos[i + a]); mm->bbMax[a] = std::max(mm->bbMax[a], mm->pos[i + a]); }
            m = mm;
        }
        Body b; b.id = doc.bodyIdFor(f.id, 0); b.ownerFeature = f.id; b.name = jget(f.p, "name", std::string("Mesh")); b.meshOnly = true; b.mesh = m;
        st.bodies.push_back(b);
        return;
    }
    const std::string mk = importKey(f.p, it->second);
    TopoDS_Shape s; auto im = importMemo.find(mk);
    if (im != importMemo.end()) s = im->second; else { s = importShape(f.p, it->second); adoptImport(mk, s); }
    int k = 0; for (auto& o : importBodies(f.p, s)) newBody(st, doc, f, k++, o.first, o.second);
    int n = 0; for (auto& b : st.bodies) if (b.ownerFeature == f.id && !b.shape.IsNull()) lasting[b.shape.TShape().get()] = mk + strf(":%d", n++);
}

static void exCanvas(Document& doc, ModelState& st, Feature& f) {
    CanvasObj c; c.id = f.id * 100; c.fid = f.id; c.name = f.name; c.blob = jget(f.p, "blob", std::string());
    if (!planeOf(st, f.p.value("plane", json()), c.plane)) c.plane = jsonToAx3(f.p.value("ax3", json()));
    c.x = jget(f.p, "x", 0.0); c.y = jget(f.p, "y", 0.0); c.w = jget(f.p, "w", 100.0); c.h = jget(f.p, "h", 100.0);
    c.rot = jget(f.p, "rot", 0.0); c.flipX = jget(f.p, "flipX", false); c.flipY = jget(f.p, "flipY", false);
    c.alpha = jget(f.p, "alpha", 0.6f); c.visible = jget(f.p, "visible", true);
    st.canvases.push_back(c);
    (void)doc;
}

static void exForm(Document& doc, ModelState& st, Feature& f) {
    int k = 0;
    for (auto& cj : f.p.value("cages", json::array())) {
        FormObj fo; fo.id = f.id * 100 + k; fo.fid = f.id; fo.name = jget(cj, "name", strf("Form%d", f.id));
        fo.cage.fromJson(cj.value("cage", json::object()));
        fo.display = jget(cj, "disp", 2);
        st.forms.push_back(fo);
        k++;
    }
    (void)doc;
}

static void exFormConvert(Document& doc, ModelState& st, Feature& f) {
    int k = 0;
    for (int id : intList(f.p, "forms")) {
        FormObj* fo = st.form(id); if (!fo) continue;
        bool ca = jget(f.p, "classa", false);
        TopoDS_Shape s = ca ? fo->cage.toClassA() : fo->cage.toBRep((int)N(f.p, "levels", 2));
        if (ca) { const json& r = classAReport(); Log::info("Class-A %s: %s", fo->name.c_str(), r.dump().c_str()); }
        std::string nm = fo->name;
        newBody(st, doc, f, k++, s, nm);
        st.forms.erase(std::remove_if(st.forms.begin(), st.forms.end(), [&](const FormObj& x) { return x.id == id; }), st.forms.end());
    }
    if (!k) throw std::runtime_error("select a form body");
}

static void exMeshToBRep(Document& doc, ModelState& st, Feature& f) {
    int k = 0;
    for (int id : intList(f.p, "bodies")) {
        Body* b = st.body(id); if (!b || !b->meshOnly || !b->mesh) continue;
        TopoDS_Shape s = brepFromMesh(*b->mesh);
        std::string nm = b->name;
        st.removeBody(id);
        newBody(st, doc, f, k++, s, nm);
    }
    if (!k) throw std::runtime_error("select a mesh body");
}

static void exMeshSplit(Document& doc, ModelState& st, Feature& f) {
    int k = 0;
    for (int id : intList(f.p, "bodies")) {
        Body* b = st.body(id); if (!b || !b->meshOnly || !b->mesh) continue;
        auto parts = io::looseParts(*b->mesh); std::string nm = b->name; if (parts.size() > 400) throw std::runtime_error(strf("%s has %zu loose pieces, more than 400", nm.c_str(), parts.size()));
        if (parts.size() < 2) { Log::info("%s is one piece", nm.c_str()); k++; continue; }
        st.removeBody(id); int i = 0;
        for (auto& o : parts) { std::vector<float> p, n; std::vector<uint32_t> ix; io::creaseNormals(o.pos, o.idx, 40.f, p, n, ix); Body q; q.id = doc.bodyIdFor(f.id, k++); q.ownerFeature = f.id; q.name = strf("%s_%d", nm.c_str(), ++i); q.meshOnly = true; q.mesh = io::meshFromArrays(std::move(p), std::move(n), std::move(ix)); st.bodies.push_back(q); }
    }
    if (!k) throw std::runtime_error("select a mesh body");
}

// ================================================================ registry
static std::map<std::string, Exec>& registry() {
    static std::map<std::string, Exec> r = {
        {"sketch", exSketch}, {"extrude", exExtrude}, {"revolve", exRevolve}, {"sweep", exSweep}, {"loft", exLoft},
        {"part", exPart}, {"box", exBox}, {"cylinder", exCylinder}, {"sphere", exSphere}, {"coil", exCoil}, {"pipe", exPipe}, {"rib", exRib},
        {"thread", exThread}, {"fillet", exFillet}, {"chamfer", exChamfer}, {"shell", exShell}, {"draft", exDraft},
        {"scale", exScale}, {"combine", exCombine}, {"offsetface", exOffsetFace}, {"splitbody", exSplitBody},
        {"splitface", exSplitFace}, {"move", exMove}, {"align", exAlign}, {"delete", exDelete}, {"mirror", exMirror},
        {"pattern", exPattern}, {"thicken", exThicken}, {"boundaryfill", exBoundaryFill},
        {"cplane", exCPlane}, {"caxis", exCAxis}, {"cpoint", exCPoint}, {"ucs", exUCS},
        {"patch", exPatch}, {"ruled", exRuled}, {"soffset", exSOffset}, {"stitch", exStitch}, {"unstitch", exUnstitch},
        {"reverse", exReverse}, {"trim", exTrim}, {"untrim", exUntrim}, {"extend", exExtend},
        {"import", exImport}, {"canvas", exCanvas}, {"form", exForm}, {"formconvert", exFormConvert}, {"meshtobrep", exMeshToBRep}, {"meshsplit", exMeshSplit}, {"gridsurf", exGridSurf}, {"bsplsurf", exBSplSurf}, {"splitkeep", exSplitKeep},
    };
    return r;
}

std::vector<std::string> featureTypes() { std::vector<std::string> v; for (auto& kv : registry()) v.push_back(kv.first); return v; }

bool runFeature(Document& doc, ModelState& st, Feature& f, std::string& err) {
    auto it = registry().find(f.type);
    if (it == registry().end()) { err = "unknown feature type '" + f.type + "'"; return false; }
    try { it->second(doc, st, f); }
    catch (const std::exception& e) { err = e.what(); return false; }
    catch (const Standard_Failure& e) { err = std::string("OCCT: ") + (e.GetMessageString() ? e.GetMessageString() : "failure"); return false; }
    // apply stored appearance
    for (auto& b : st.bodies) { (void)b; }
    return true;
}

} // namespace c4d
