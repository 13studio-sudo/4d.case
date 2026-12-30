#include "kernel/Model.h"
#include <cmath>
#include <algorithm>
#include <TopExp.hxx>
#include <TopoDS.hxx>
#include <BRep_Tool.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include "kernel/Measure.h"
#include <BRepGProp.hxx>
#include <BRepGProp_Face.hxx>
#include <GProp_GProps.hxx>
#include <BRepTools.hxx>

namespace c4d {

const char* pkName(PK k) {
    switch (k) {
    case PK::None: return "none"; case PK::Face: return "face"; case PK::Edge: return "edge"; case PK::Vertex: return "vertex";
    case PK::Body: return "body"; case PK::SkEnt: return "sketch curve"; case PK::SkPt: return "sketch point"; case PK::Profile: return "profile";
    case PK::CPlane: return "plane"; case PK::CAxis: return "axis"; case PK::CPoint: return "point"; case PK::FormVert: return "form vertex";
    case PK::FormEdge: return "form edge"; case PK::FormFace: return "form face"; case PK::Canvas: return "canvas"; case PK::SkDim: return "dimension"; case PK::Sketch: return "sketch";
    }
    return "?";
}

const TopoMaps& Body::topo() const {
    if (!maps) {
        auto m = std::make_shared<TopoMaps>();
        if (!shape.IsNull()) {
            TopExp::MapShapes(shape, TopAbs_FACE, m->faces);
            TopExp::MapShapes(shape, TopAbs_EDGE, m->edges);
            TopExp::MapShapes(shape, TopAbs_VERTEX, m->verts);
        }
        const_cast<Body*>(this)->maps = m;
    }
    return *maps;
}

void ModelState::removeBody(int id) {
    bodies.erase(std::remove_if(bodies.begin(), bodies.end(), [&](const Body& b) { return b.id == id; }), bodies.end());
}

ModelState ModelState::origin(bool frontUpZ) {
    ModelState s;
    auto add = [&](int id, CType t, const gp_Ax3& ax, const char* name) {
        Construct c; c.id = id; c.type = t; c.ax = ax; c.name = name; c.visible = (t != CType::Plane); s.constructs.push_back(c);
    };
    gp_Pnt O(0, 0, 0);
    add(-1, CType::Plane, gp_Ax3(O, gp_Dir(0, 0, 1), gp_Dir(1, 0, 0)), "XY");
    add(-2, CType::Plane, frontUpZ ? gp_Ax3(O, gp_Dir(0, -1, 0), gp_Dir(1, 0, 0)) : gp_Ax3(O, gp_Dir(0, 1, 0), gp_Dir(1, 0, 0)), "XZ");
    add(-3, CType::Plane, gp_Ax3(O, gp_Dir(1, 0, 0), gp_Dir(0, 1, 0)), "YZ");
    add(-4, CType::Axis, gp_Ax3(O, gp_Dir(1, 0, 0), gp_Dir(0, 1, 0)), "X");
    add(-5, CType::Axis, gp_Ax3(O, gp_Dir(0, 1, 0), gp_Dir(0, 0, 1)), "Y");
    add(-6, CType::Axis, gp_Ax3(O, gp_Dir(0, 0, 1), gp_Dir(1, 0, 0)), "Z");
    add(-7, CType::Point, gp_Ax3(O, gp_Dir(0, 0, 1), gp_Dir(1, 0, 0)), "O");
    for (auto& c : s.constructs) c.visible = false;   // origin constructs start hidden (Document applies the visible defaults)
    return s;
}

TopoDS_Shape subShape(const Body& b, PK kind, int index) {
    const TopoMaps& m = b.topo();
    if (kind == PK::Face && index >= 1 && index <= m.faces.Extent()) return m.faces(index);
    if (kind == PK::Edge && index >= 1 && index <= m.edges.Extent()) return m.edges(index);
    if (kind == PK::Vertex && index >= 1 && index <= m.verts.Extent()) return m.verts(index);
    if (kind == PK::Body) return b.shape;
    return {};
}

bool shapeSignature(const TopoDS_Shape& s, double sig[6]) {
    for (int i = 0; i < 6; i++) sig[i] = 0;
    if (s.IsNull()) return false;
    try {
        if (s.ShapeType() == TopAbs_FACE) {
            TopoDS_Face f = TopoDS::Face(s);
            GProp_GProps gp; measure::placeSurface(f, gp);
            gp_Pnt c = gp.CentreOfMass();
            double u0, u1, v0, v1; BRepTools::UVBounds(f, u0, u1, v0, v1);
            BRepGProp_Face bf(f); gp_Pnt p; gp_Vec n; bf.Normal((u0 + u1) / 2, (v0 + v1) / 2, p, n);
            if (n.Magnitude() > 1e-12) n.Normalize();
            sig[0] = c.X(); sig[1] = c.Y(); sig[2] = c.Z(); sig[3] = n.X(); sig[4] = n.Y(); sig[5] = n.Z();
            return true;
        }
        if (s.ShapeType() == TopAbs_EDGE) {
            BRepAdaptor_Curve c(TopoDS::Edge(s));
            double t = (c.FirstParameter() + c.LastParameter()) / 2; gp_Pnt p; gp_Vec d; c.D1(t, p, d);
            if (d.Magnitude() > 1e-12) d.Normalize();
            if (d.X() < 0 || (d.X() == 0 && d.Y() < 0)) d.Reverse();
            sig[0] = p.X(); sig[1] = p.Y(); sig[2] = p.Z(); sig[3] = d.X(); sig[4] = d.Y(); sig[5] = d.Z();
            return true;
        }
        if (s.ShapeType() == TopAbs_VERTEX) {
            gp_Pnt p = BRep_Tool::Pnt(TopoDS::Vertex(s)); sig[0] = p.X(); sig[1] = p.Y(); sig[2] = p.Z(); return true;
        }
    } catch (...) {}
    return false;
}

json GeomRef::toJson() const {
    return json{{"k", (int)kind}, {"b", body}, {"i", index}, {"s", std::vector<double>(sig, sig + 6)}};
}
GeomRef GeomRef::fromJson(const json& j) {
    GeomRef r;
    r.kind = (PK)jget(j, "k", 0); r.body = jget(j, "b", -1); r.index = jget(j, "i", -1);
    auto s = jget(j, "s", std::vector<double>());
    for (size_t i = 0; i < 6 && i < s.size(); i++) r.sig[i] = s[i];
    return r;
}

GeomRef GeomRef::make(const ModelState& st, const Sel& s) {
    GeomRef r; r.kind = s.kind; r.body = s.owner; r.index = s.sub;
    if (const Body* b = st.body(s.owner)) shapeSignature(subShape(*b, s.kind, s.sub), r.sig);
    return r;
}

TopoDS_Shape GeomRef::resolve(const ModelState& st, int* outIndex) const {
    const Body* b = st.body(body);
    if (!b) return {};
    if (kind == PK::Body) { if (outIndex) *outIndex = 0; return b->shape; }
    const TopoMaps& m = b->topo();
    const TopTools_IndexedMapOfShape* map = kind == PK::Face ? &m.faces : kind == PK::Edge ? &m.edges : kind == PK::Vertex ? &m.verts : nullptr;
    if (!map || map->IsEmpty()) return {};
    auto dist = [&](const TopoDS_Shape& s) {
        double q[6]; if (!shapeSignature(s, q)) return 1e300;
        double d = std::sqrt((q[0] - sig[0]) * (q[0] - sig[0]) + (q[1] - sig[1]) * (q[1] - sig[1]) + (q[2] - sig[2]) * (q[2] - sig[2]));
        double a = std::fabs(q[3] * sig[3] + q[4] * sig[4] + q[5] * sig[5]);
        return d + (kind == PK::Vertex ? 0.0 : (1.0 - a) * 10.0);
    };
    if (index >= 1 && index <= map->Extent()) {
        double d = dist(map->FindKey(index));
        if (d < 1e-4) { if (outIndex) *outIndex = index; return map->FindKey(index); }
    }
    int best = -1; double bd = 1e300;
    for (int i = 1; i <= map->Extent(); i++) { double d = dist(map->FindKey(i)); if (d < bd) { bd = d; best = i; } }
    if (best < 0) return {};
    if (outIndex) *outIndex = best;
    return map->FindKey(best);
}

} // namespace c4d
