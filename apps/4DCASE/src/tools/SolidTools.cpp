// 4D CASE — declarative feature tools (selection slots + typed fields + live
// preview + drag manipulators), Press Pull, Move/Copy (gizmo), Appearance,
// Inspect tools, Create Sketch, Delete, Derive.
#include "tools/Tools.h"
#include "app/App.h"
#include "kernel/Features.h"
#include "kernel/Mesher.h"
#include "core/Log.h"
#include "core/Util.h"
#include "core/Crash.h"
#include "io/IO.h"
#include "ui/UI.h"
#include "ImGuizmo.h"
#include <cmath>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <TopoDS_Compound.hxx>
#include <BRep_Builder.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepLProp_CLProps.hxx>
#include <GCPnts_UniformAbscissa.hxx>
#include <Adaptor3d_IsoCurve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <GeomAdaptor_Surface.hxx>
#include <Geom_Surface.hxx>
#include <BRep_Tool.hxx>
#include <BRepTools.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <Bnd_Box.hxx>
#include <BRepBndLib.hxx>

namespace c4d {

static V3 v3(const gp_Pnt& p) { return V3(p.X(), p.Y(), p.Z()); }
static V3 v3(const gp_Dir& p) { return V3(p.X(), p.Y(), p.Z()); }

// reference JSON for a selection, by the conversion a slot wants
static json selRef(App& app, const ModelState& st, const Sel& s) {
    switch (s.kind) {
    case PK::CPlane: case PK::CAxis: case PK::CPoint: return {{"c", s.owner}};
    case PK::Face: return {{"face", GeomRef::make(st, s).toJson()}};
    case PK::Edge: return {{"edge", GeomRef::make(st, s).toJson()}};
    case PK::Vertex: return {{"vertex", GeomRef::make(st, s).toJson()}};
    case PK::SkEnt: return {{"sk", s.owner}, {"e", s.sub}};
    case PK::SkPt: return {{"sk", s.owner}, {"pt", s.sub}};
    case PK::Body: return {{"body", s.owner}};
    default: return json();
    }
    (void)app;
}

// ================================================================ specs
struct Slot { std::string key, label; unsigned mask; int minN, maxN; std::string conv; };
struct Field { std::string key, label; char type; double def; std::vector<std::pair<std::string, std::string>> items; std::string showIf; };
struct Spec {
    std::string ftype, name;
    std::vector<Slot> slots;
    std::vector<Field> fields;
    json fixed = json::object();
    std::string manip; int manipSlot = 0;
    std::string help;
};

static const std::vector<std::pair<std::string, std::string>> OPS = {{"new", "New Body"}, {"join", "Join"}, {"cut", "Cut"}, {"intersect", "Intersect"}};
static const unsigned PM_LINE = PM_Edge | PM_CAxis | PM_SkEnt;
static const unsigned PM_PT = PM_Vertex | PM_CPoint | PM_SkPt;
static const unsigned PM_PL = PM_CPlane | PM_Face;

static Spec specFor(const std::string& k) {
    Spec s; s.ftype = k;
    Field op{"op", "Operation", 'C', 0, OPS};
    if (k == "extrude" || k == "su.extrude") {
        s.ftype = "extrude"; s.name = "Extrude";
        s.slots = {{"profiles", "Profiles", PM_Profile | PM_Face, 1, 99, "profiles"}};
        s.fields = {{"extent", "Extent", 'C', 0, {{"one", "One side"}, {"sym", "Symmetric"}, {"two", "Two sides"}}}, {"dist", "Distance", 'L', 10}, {"dist2", "Distance 2", 'L', 0, {}, "extent=two"}, {"taper", "Taper angle", 'A', 0}};
        if (k == "extrude") s.fields.push_back(op); else s.fixed = {{"surface", true}};
        s.manip = "dist";
        s.help = "Select profiles or planar faces, drag the arrow or type a distance.";
    } else if (k == "revolve" || k == "su.revolve") {
        s.ftype = "revolve"; s.name = "Revolve";
        s.slots = {{"profiles", "Profile", PM_Profile | PM_Face, 1, 99, "profiles"}, {"axis", "Axis", PM_LINE | PM_Face, 1, 1, "ref"}};
        s.fields = {{"angle", "Angle", 'A', 360}, {"sym", "Symmetric", 'B', 0}, op};
    } else if (k == "sweep" || k == "su.sweep") {
        s.ftype = "sweep"; s.name = "Sweep";
        s.slots = {{"profiles", "Profile", PM_Profile | PM_Face, 1, 99, "profiles"}, {"path", "Path", PM_SkEnt | PM_Edge, 1, 99, "curves"}};
        s.fields = {op};
    } else if (k == "loft" || k == "su.loft") {
        s.ftype = "loft"; s.name = "Loft";
        s.slots = {{"profiles", "Profiles (in order)", PM_Profile | PM_Face, 2, 99, "profiles"}};
        s.fields = {{"ruled", "Ruled", 'B', 0}};
        if (k == "loft") s.fields.push_back(op); else s.fixed = {{"surface", true}};
    } else if (k == "rib") {
        s.name = "Rib"; s.slots = {{"curves", "Curve", PM_SkEnt, 1, 99, "curves"}};
        s.fields = {{"thickness", "Thickness", 'L', 2}, {"depth", "Depth", 'L', 20}};
    } else if (k == "thread") {
        s.name = "Thread"; s.slots = {{"faces", "Face", PM_Face, 1, 1, "faces"}};
        s.fields = {{"pitch", "Pitch", 'L', 1.5}};
        s.help = "0.0.1 records a cosmetic thread; modeled threads come later.";
    } else if (k == "box" || k == "cylinder" || k == "sphere" || k == "coil") {
        s.name = std::string(1, (char)toupper(k[0])) + k.substr(1);
        s.slots = {{"plane", "Plane", PM_PL, 0, 1, "plane"}};
        if (k == "box") s.fields = {{"w", "Width", 'L', 40}, {"d", "Depth", 'L', 30}, {"h", "Height", 'L', 20}, {"x", "Center X", 'L', 0}, {"y", "Center Y", 'L', 0}, op}, s.manip = "h";
        if (k == "cylinder") s.fields = {{"dia", "Diameter", 'L', 30}, {"h", "Height", 'L', 40}, {"x", "Center X", 'L', 0}, {"y", "Center Y", 'L', 0}, op}, s.manip = "h";
        if (k == "sphere") s.fields = {{"dia", "Diameter", 'L', 40}, {"x", "Center X", 'L', 0}, {"y", "Center Y", 'L', 0}, {"z", "Offset", 'L', 0}, op};
        if (k == "coil") s.fields = {{"dia", "Diameter", 'L', 30}, {"pitch", "Pitch", 'L', 6}, {"revs", "Revolutions", 'N', 4}, {"section", "Section size", 'L', 3}, {"x", "Center X", 'L', 0}, {"y", "Center Y", 'L', 0}, op};
        s.help = "Pick a plane or planar face (default: ground plane), then type sizes.";
    } else if (k == "pipe") {
        s.name = "Pipe"; s.slots = {{"path", "Path", PM_SkEnt | PM_Edge, 1, 99, "curves"}};
        s.fields = {{"dia", "Diameter", 'L', 6}, {"hollow", "Hollow", 'B', 0}, {"thickness", "Thickness", 'L', 1, {}, "hollow=true"}, op};
    } else if (k == "mirror") {
        s.name = "Mirror"; s.slots = {{"bodies", "Objects", PM_Body | PM_Face, 1, 99, "bodies"}, {"plane", "Mirror plane", PM_PL, 1, 1, "plane"}};
        s.fields = {{"op", "Operation", 'C', 0, {{"new", "New Body"}, {"join", "Join"}}}};
    } else if (k == "thicken") {
        s.name = "Thicken"; s.slots = {{"faces", "Faces", PM_Face | PM_Body, 1, 99, "facesOrBodies"}};
        s.fields = {{"t", "Thickness", 'L', 2}, op}; s.manip = "t";
    } else if (k == "boundaryfill") {
        s.name = "BoundaryFill"; s.slots = {{"bodies", "Tools", PM_Body | PM_Face, 1, 99, "bodies"}, {"planes", "Planes", PM_CPlane, 0, 99, "planes"}};
        s.fields = {op};
    } else if (k == "fillet" || k == "chamfer") {
        s.name = k == "fillet" ? "Fillet" : "Chamfer";
        s.slots = {{"edges", "Edges", PM_Edge | PM_Face, 1, 999, "edges"}};
        s.fields = {k == "fillet" ? Field{"r", "Radius", 'L', 2} : Field{"d", "Distance", 'L', 1}};
        s.manip = k == "fillet" ? "r" : "d";
        s.help = "Select edges (or faces for all their edges).";
    } else if (k == "shell") {
        s.name = "Shell"; s.slots = {{"faces", "Faces / body", PM_Face | PM_Body, 1, 99, "shell"}};
        s.fields = {{"t", "Thickness", 'L', 2}, {"inside", "Inside", 'B', 1}};
    } else if (k == "draft") {
        s.name = "Draft"; s.slots = {{"faces", "Faces", PM_Face, 1, 99, "faces"}, {"plane", "Pull direction", PM_PL, 1, 1, "plane"}};
        s.fields = {{"angle", "Angle", 'A', 3}};
    } else if (k == "scale") {
        s.name = "Scale"; s.slots = {{"bodies", "Bodies", PM_Body | PM_Face, 1, 99, "bodies"}, {"point", "Point", PM_PT, 0, 1, "ref"}};
        s.fields = {{"s", "Scale factor", 'N', 1}};
    } else if (k == "combine") {
        s.name = "Combine"; s.slots = {{"target", "Target body", PM_Body | PM_Face, 1, 1, "bodyId"}, {"tools", "Tool bodies", PM_Body | PM_Face, 1, 99, "bodies"}};
        s.fields = {{"op", "Operation", 'C', 0, {{"join", "Join"}, {"cut", "Cut"}, {"intersect", "Intersect"}}}, {"keep", "Keep tools", 'B', 0}};
    } else if (k == "offsetface") {
        s.name = "OffsetFace"; s.slots = {{"faces", "Faces", PM_Face, 1, 99, "faces"}};
        s.fields = {{"d", "Distance", 'L', 2}}; s.manip = "d";
    } else if (k == "splitface" || k == "splitbody") {
        s.name = k == "splitface" ? "SplitFace" : "SplitBody";
        if (k == "splitface") s.slots = {{"faces", "Faces", PM_Face, 1, 99, "faces"}, {"tool", "Splitting tool", PM_PL | PM_Body, 1, 1, "toolref"}};
        else s.slots = {{"body", "Body", PM_Body | PM_Face, 1, 1, "bodyId"}, {"tool", "Splitting tool", PM_PL | PM_Body, 1, 1, "toolref"}};
    } else if (k == "align") {
        s.name = "Align"; s.slots = {{"bodies", "Bodies", PM_Body | PM_Face, 1, 99, "bodies"}, {"from", "From", PM_PT | PM_Face | PM_Edge, 1, 1, "ref"}, {"to", "To", PM_PT | PM_Face | PM_Edge, 1, 1, "ref"}};
    } else if (k == "ucs") {
        s.name = "UCS"; s.slots = {{"origin", "Origin", PM_PT, 0, 1, "ref"}};
    } else if (startsWith(k, "cs.")) {
        std::string m = k.substr(3);
        bool plane = m.find("plane") != std::string::npos, axis = startsWith(m, "axis");
        s.ftype = plane ? "cplane" : axis ? "caxis" : "cpoint";
        s.name = plane ? "Plane" : axis ? "Axis" : "Point";
        auto refs = [&](std::vector<Slot> v) { s.slots = v; };
        if (m == "offsetplane") { s.fixed = {{"mode", "offset"}}; refs({{"r0", "Plane", PM_PL, 1, 1, "refs"}}); s.fields = {{"d", "Distance", 'L', 10}}; s.manip = "d"; }
        else if (m == "angleplane") { s.fixed = {{"mode", "angle"}}; refs({{"r0", "Line", PM_LINE, 1, 1, "refs"}, {"r1", "Reference plane", PM_PL, 0, 1, "refs"}}); s.fields = {{"angle", "Angle", 'A', 45}}; }
        else if (m == "tangentplane") { s.fixed = {{"mode", "tangent"}}; refs({{"r0", "Face", PM_Face, 1, 1, "refs"}, {"r1", "Point", PM_PT, 0, 1, "refs"}}); }
        else if (m == "midplane") { s.fixed = {{"mode", "midplane"}}; refs({{"r0", "Plane 1", PM_PL, 1, 1, "refs"}, {"r1", "Plane 2", PM_PL, 1, 1, "refs"}}); }
        else if (m == "perpplane") { s.fixed = {{"mode", "perpendicular"}}; refs({{"r0", "Edge / curve", PM_Edge | PM_SkEnt, 1, 1, "refs"}}); s.fields = {{"t", "Position 0..1", 'N', 0}}; }
        else if (m == "plane2e") { s.fixed = {{"mode", "twoEdges"}}; refs({{"r0", "Line 1", PM_LINE, 1, 1, "refs"}, {"r1", "Line 2", PM_LINE, 1, 1, "refs"}}); }
        else if (m == "plane3p") { s.fixed = {{"mode", "threePoints"}}; refs({{"r0", "Point 1", PM_PT, 1, 1, "refs"}, {"r1", "Point 2", PM_PT, 1, 1, "refs"}, {"r2", "Point 3", PM_PT, 1, 1, "refs"}}); }
        else if (m == "planepath") { s.fixed = {{"mode", "alongPath"}}; refs({{"r0", "Path", PM_Edge | PM_SkEnt, 1, 1, "refs"}}); s.fields = {{"t", "Position 0..1", 'N', 0.5}}; }
        else if (m == "axiscyl") { s.fixed = {{"mode", "cylinder"}}; refs({{"r0", "Face", PM_Face, 1, 1, "refs"}}); }
        else if (m == "axisperp") { s.fixed = {{"mode", "perpFace"}}; refs({{"r0", "Face", PM_Face, 1, 1, "refs"}, {"r1", "Point", PM_PT, 0, 1, "refs"}}); }
        else if (m == "axis2pl") { s.fixed = {{"mode", "twoPlanes"}}; refs({{"r0", "Plane 1", PM_PL, 1, 1, "refs"}, {"r1", "Plane 2", PM_PL, 1, 1, "refs"}}); }
        else if (m == "axis2p") { s.fixed = {{"mode", "twoPoints"}}; refs({{"r0", "Point 1", PM_PT, 1, 1, "refs"}, {"r1", "Point 2", PM_PT, 1, 1, "refs"}}); }
        else if (m == "axisedge") { s.fixed = {{"mode", "edge"}}; refs({{"r0", "Edge", PM_Edge | PM_SkEnt, 1, 1, "refs"}}); }
        else if (m == "ptvertex") { s.fixed = {{"mode", "vertex"}}; refs({{"r0", "Vertex", PM_PT, 1, 1, "refs"}}); }
        else if (m == "pt2e") { s.fixed = {{"mode", "twoEdges"}}; refs({{"r0", "Line 1", PM_LINE, 1, 1, "refs"}, {"r1", "Line 2", PM_LINE, 1, 1, "refs"}}); }
        else if (m == "pt3pl") { s.fixed = {{"mode", "threePlanes"}}; refs({{"r0", "Plane 1", PM_PL, 1, 1, "refs"}, {"r1", "Plane 2", PM_PL, 1, 1, "refs"}, {"r2", "Plane 3", PM_PL, 1, 1, "refs"}}); }
        else if (m == "ptcenter") { s.fixed = {{"mode", "center"}}; refs({{"r0", "Circle / sphere", PM_Edge | PM_Face, 1, 1, "refs"}}); }
        else if (m == "ptedgeplane") { s.fixed = {{"mode", "edgePlane"}}; refs({{"r0", "Edge", PM_LINE, 1, 1, "refs"}, {"r1", "Plane", PM_PL, 1, 1, "refs"}}); }
        else if (m == "ptpath") { s.fixed = {{"mode", "alongPath"}}; refs({{"r0", "Edge", PM_Edge, 1, 1, "refs"}}); s.fields = {{"t", "Position 0..1", 'N', 0.5}}; }
    } else if (k == "patch") {
        s.name = "Patch"; s.slots = {{"profiles", "Profiles", PM_Profile | PM_Face, 0, 99, "profiles"}, {"edges", "Boundary edges", PM_Edge | PM_SkEnt, 0, 99, "curvesOrEdges"}};
    } else if (k == "ruled") {
        s.name = "Ruled"; s.slots = {{"edges", "Two edges", PM_Edge, 2, 2, "edges"}};
    } else if (k == "soffset") {
        s.name = "Offset"; s.slots = {{"faces", "Faces / bodies", PM_Face | PM_Body, 1, 99, "facesOrBodies"}}; s.fields = {{"d", "Distance", 'L', 5}}; s.manip = "d";
    } else if (k == "pattern") {
        s.name = "Pattern"; s.slots = {{"bodies", "Bodies", PM_Body | PM_Face, 1, 99, "bodies"}, {"axis", "Axis / direction", PM_LINE, 1, 1, "ref"}};
        s.fields = {{"kind", "Type", 'C', 0, {{"circular", "Circular"}, {"rect", "Rectangular"}}}, {"count", "Count", 'N', 4, {}, "kind=circular"}, {"angle", "Total angle", 'A', 360, {}, "kind=circular"},
                    {"n1", "Count", 'N', 3, {}, "kind=rect"}, {"d1", "Spacing", 'L', 30, {}, "kind=rect"}};
    } else if (k == "trim") {
        s.name = "Trim"; s.slots = {{"body", "Surface (click the piece to remove)", PM_Body | PM_Face, 1, 1, "bodyRemove"}, {"tool", "Trim tool", PM_PL | PM_Body, 1, 1, "toolref"}};
    } else if (k == "untrim") {
        s.name = "Untrim"; s.slots = {{"faces", "Faces", PM_Face, 1, 99, "faces"}};
    } else if (k == "extend") {
        s.name = "Extend"; s.slots = {{"faces", "Faces", PM_Face, 1, 99, "faces"}}; s.fields = {{"d", "Distance", 'L', 5}};
    } else if (k == "stitch" || k == "unstitch" || k == "reverse") {
        s.name = k == "stitch" ? "Stitch" : k == "unstitch" ? "Unstitch" : "ReverseNormal";
        s.slots = {{"bodies", "Surface bodies", PM_Body | PM_Face, 1, 99, "bodies"}};
        if (k == "stitch") s.fields = {{"tol", "Tolerance", 'L', 0.01}};
    }
    return s;
}

std::string toolForFeature(const std::string& type, const json& p) {
    std::string mode = jget(p, "mode", std::string());
    static const std::map<std::string, std::string> cp = {{"offset", "offsetplane"}, {"angle", "angleplane"}, {"tangent", "tangentplane"}, {"midplane", "midplane"},
        {"perpendicular", "perpplane"}, {"twoEdges", "plane2e"}, {"threePoints", "plane3p"}, {"alongPath", "planepath"}};
    static const std::map<std::string, std::string> ca = {{"cylinder", "axiscyl"}, {"perpFace", "axisperp"}, {"twoPlanes", "axis2pl"}, {"twoPoints", "axis2p"}, {"edge", "axisedge"}};
    static const std::map<std::string, std::string> cpt = {{"vertex", "ptvertex"}, {"twoEdges", "pt2e"}, {"threePlanes", "pt3pl"}, {"center", "ptcenter"}, {"edgePlane", "ptedgeplane"}, {"alongPath", "ptpath"}};
    if (type == "cplane" && cp.count(mode)) return "cs." + cp.at(mode);
    if (type == "caxis" && ca.count(mode)) return "cs." + ca.at(mode);
    if (type == "cpoint" && cpt.count(mode)) return "cs." + cpt.at(mode);
    static const std::map<std::string, std::string> m = {{"patch", "su.patch"}, {"ruled", "su.ruled"}, {"soffset", "su.offset"}, {"stitch", "su.stitch"}, {"unstitch", "su.unstitch"},
        {"reverse", "su.reverse"}, {"trim", "su.trim"}, {"untrim", "su.untrim"}, {"extend", "su.extend"}, {"ucs", "cs.ucs"}, {"move", "so.move"}, {"canvas", "sk.canvas"}};
    auto it = m.find(type); if (it != m.end()) return it->second;
    if (findTool("so." + type)) return "so." + type;
    return "";
}

// ================================================================ FeatureTool
class FeatureTool : public Tool {
public:
    Spec spec;
    json p = json::object();
    std::vector<std::vector<Sel>> picks;
    std::vector<std::vector<V3>> pickPos;
    int active = 0;
    std::unique_ptr<ModelState> prev;
    std::string err;
    bool dirty = true;
    int editFid = -1;
    // manipulator
    bool hasAnchor = false; V3 anchorO, anchorD; ImVec2 tipScr{-1e6f, -1e6f}; bool manipDrag = false; double manipStart = 0; ImVec2 dragMouse0;
    bool hoverHandle = false;

    explicit FeatureTool(const Spec& s) : spec(s) {}

    void begin(App& app) override {
        picks.assign(spec.slots.size(), {}); pickPos.assign(spec.slots.size(), {});
        for (auto& f : spec.fields) if (!p.contains(f.key)) {
            if (f.type == 'C') p[f.key] = f.items.empty() ? "" : f.items[0].first;
            else if (f.type == 'B') p[f.key] = f.def != 0;
            else p[f.key] = f.def;
        }
        for (auto& kv : spec.fixed.items()) p[kv.key()] = kv.value();
        editFid = app.tab().editFeature;
        if (editFid >= 0) if (Feature* f = app.doc().feature(editFid)) { for (auto& kv : f->p.items()) p[kv.key()] = kv.value(); }
        // preselection fills matching slots
        if (editFid < 0) {
            for (auto& s : app.sel()) for (size_t i = 0; i < spec.slots.size(); i++) if (accepts(i, s) && (int)picks[i].size() < spec.slots[i].maxN) { picks[i].push_back(s); pickPos[i].push_back(V3()); break; }
            for (size_t i = 0; i < picks.size(); i++) if (!picks[i].empty()) apply(app, (int)i);
            active = 0; while (active < (int)picks.size() - 1 && !picks[active].empty() && (int)picks[active].size() >= spec.slots[active].maxN) active++;
        }
        sync(app);
    }
    void end(App& app) override { app.sel().clear(); }

    static unsigned maskOf(const Sel& s) {
        switch (s.kind) { case PK::Face: return PM_Face; case PK::Edge: return PM_Edge; case PK::Vertex: return PM_Vertex; case PK::Body: return PM_Body;
            case PK::SkEnt: return PM_SkEnt; case PK::SkPt: return PM_SkPt; case PK::Profile: return PM_Profile; case PK::CPlane: return PM_CPlane;
            case PK::CAxis: return PM_CAxis; case PK::CPoint: return PM_CPoint; default: return 0; }
    }
    bool accepts(size_t i, const Sel& s) const { return i < spec.slots.size() && (spec.slots[i].mask & maskOf(s)); }

    unsigned pickMask(App&) override {
        if (spec.slots.empty()) return PM_Model;
        unsigned m = spec.slots[std::min(active, (int)spec.slots.size() - 1)].mask;
        return m;
    }
    bool showProfiles(App&) override {
        for (auto& s : spec.slots) if (s.mask & (PM_Profile | PM_CPlane)) return true;
        return false;
    }
    bool selects() override { return false; }

    void sync(App& app) {
        app.sel().clear();
        for (auto& v : picks) for (auto& s : v) app.sel().insert(s);
    }

    // convert slot picks into params
    void apply(App& app, int i) {
        const ModelState& st = app.doc().state();
        const Slot& sl = spec.slots[i];
        auto& v = picks[i];
        const std::string& c = sl.conv;
        if (c == "profiles") {
            json a = json::array();
            for (auto& s : v) {
                if (s.kind == PK::Profile) a.push_back(profileRef(app.displayState(), s.owner, s.sub));
                else if (s.kind == PK::Face) a.push_back({{"face", GeomRef::make(st, s).toJson()}});
            }
            p[sl.key] = a;
        } else if (c == "faces") { json a = json::array(); for (auto& s : v) if (s.kind == PK::Face) a.push_back(GeomRef::make(st, s).toJson()); p[sl.key] = a; }
        else if (c == "edges") {
            json a = json::array();
            for (auto& s : v) {
                if (s.kind == PK::Edge) a.push_back(GeomRef::make(st, s).toJson());
                else if (s.kind == PK::Face) {
                    const Body* b = st.body(s.owner); if (!b) continue;
                    TopoDS_Shape f = subShape(*b, PK::Face, s.sub);
                    for (TopExp_Explorer ex(f, TopAbs_EDGE); ex.More(); ex.Next()) { int idx = b->topo().edges.FindIndex(ex.Current()); if (idx > 0) a.push_back(GeomRef::make(st, Sel{PK::Edge, s.owner, idx}).toJson()); }
                }
            }
            p[sl.key] = a;
        } else if (c == "bodies") { json a = json::array(); std::set<int> ids; for (auto& s : v) if (s.kind == PK::Body || s.kind == PK::Face) ids.insert(s.owner); for (int id : ids) a.push_back(id); p[sl.key] = a; }
        else if (c == "bodyId") { if (!v.empty()) p[sl.key] = v[0].owner; else p.erase(sl.key); }
        else if (c == "bodyRemove") {
            if (!v.empty()) { p[sl.key] = v[0].owner; V3 q = pickPos[i].empty() ? V3() : pickPos[i][0]; p["remove"] = json::array({{q.x, q.y, q.z}}); }
        }
        else if (c == "plane" || c == "ref") { if (!v.empty()) p[sl.key] = selRef(app, st, v[0]); else if (sl.minN == 0) p.erase(sl.key); }
        else if (c == "planes") { json a = json::array(); for (auto& s : v) a.push_back(selRef(app, st, s)); p[sl.key] = a; }
        else if (c == "toolref") {
            if (!v.empty()) { const Sel& s = v[0]; if (s.kind == PK::Body) p[sl.key] = {{"body", s.owner}}; else p[sl.key] = selRef(app, st, s); }
        } else if (c == "curves") {
            json a = json::array();
            for (auto& s : v) { if (s.kind == PK::SkEnt) a.push_back({{"sk", s.owner}, {"e", s.sub}}); else if (s.kind == PK::Edge) a.push_back({{"edge", GeomRef::make(st, s).toJson()}}); }
            p[sl.key] = a;
        } else if (c == "curvesOrEdges") {
            json cv = json::array(), ed = json::array();
            for (auto& s : v) { if (s.kind == PK::SkEnt) cv.push_back({{"sk", s.owner}, {"e", s.sub}}); else if (s.kind == PK::Edge) ed.push_back(GeomRef::make(st, s).toJson()); }
            if (!cv.empty()) p["curves"] = cv; else p.erase("curves");
            if (!ed.empty()) p["edges"] = ed; else p.erase("edges");
        } else if (c == "facesOrBodies") {
            json f = json::array(), b = json::array();
            for (auto& s : v) { if (s.kind == PK::Face) f.push_back(GeomRef::make(st, s).toJson()); else if (s.kind == PK::Body) b.push_back(s.owner); }
            p["faces"] = f; p["bodies"] = b;
        } else if (c == "shell") {
            json f = json::array(); int body = -1;
            for (auto& s : v) { if (s.kind == PK::Face) f.push_back(GeomRef::make(st, s).toJson()); body = s.owner; }
            p["faces"] = f; if (body >= 0) p["body"] = body;
        } else if (c == "refs") {
            json r = p.value("refs", json::array());
            int idx = i; while ((int)r.size() <= idx) r.push_back(json());
            r[idx] = v.empty() ? json() : selRef(app, st, v[0]);
            // drop trailing optional nulls
            while (!r.empty() && r.back().is_null()) r.erase(r.size() - 1);
            p["refs"] = r;
        }
        dirty = true;
    }

    bool ready(std::string* why = nullptr) const {
        for (size_t i = 0; i < spec.slots.size(); i++) {
            const Slot& sl = spec.slots[i];
            int n = (int)picks[i].size();
            if (n == 0 && editFid >= 0) continue;   // keep stored refs when editing
            if (n < sl.minN) { if (why) *why = "Select " + sl.label; return false; }
        }
        return true;
    }

    bool onClick(App& app, const ViewInput& in) override {
        if (hoverHandle) return true;
        Sel h = in.hover;
        if (!h.valid()) return false;
        if (h.kind == PK::Body) h.sub = 0;
        int slot = -1;
        if (accepts(active, h)) slot = active;
        else for (size_t i = 0; i < spec.slots.size(); i++) if (accepts(i, h)) { slot = (int)i; break; }
        if (slot < 0) return true;
        auto& v = picks[slot];
        auto it = std::find(v.begin(), v.end(), h);
        if (it != v.end()) { pickPos[slot].erase(pickPos[slot].begin() + (it - v.begin())); v.erase(it); }
        else {
            if (spec.slots[slot].maxN == 1) { v.clear(); pickPos[slot].clear(); }
            if ((int)v.size() < spec.slots[slot].maxN) { v.push_back(h); pickPos[slot].push_back(in.hasPos ? in.pos : V3()); }
        }
        apply(app, slot);
        if ((int)v.size() >= spec.slots[slot].maxN && slot == active && active + 1 < (int)spec.slots.size()) active++;
        sync(app);
        return true;
    }
    void onSelection(App& app) override {
        // window selection while the tool is active adds to the active slot
        if (spec.slots.empty()) return;
        auto& v = picks[active];
        for (auto& s : app.sel()) if (accepts(active, s) && std::find(v.begin(), v.end(), s) == v.end() && (int)v.size() < spec.slots[active].maxN) { v.push_back(s); pickPos[active].push_back(V3()); }
        apply(app, active);
        sync(app);
    }

    bool fieldVisible(const Field& f) const {
        if (f.showIf.empty()) return true;
        auto eq = f.showIf.find('=');
        std::string k = f.showIf.substr(0, eq), v = f.showIf.substr(eq + 1);
        auto it = p.find(k); if (it == p.end()) return false;
        if (it->is_boolean()) return (it->get<bool>() ? "true" : "false") == v;
        if (it->is_string()) return it->get<std::string>() == v;
        return false;
    }

    void panel(App& app) override {
        for (size_t i = 0; i < spec.slots.size(); i++) {
            int n = (int)picks[i].size();
            if (n == 0 && editFid >= 0) n = -1;
            ImGui::PushID((int)i);
            if (W::selButton(spec.slots[i].label.c_str(), n < 0 ? 0 : n, active == (int)i)) active = (int)i;
            if (n < 0) { ImGui::SameLine(); ImGui::TextDisabled("(kept)"); }
            ImGui::PopID();
        }
        for (auto& f : spec.fields) {
            if (!fieldVisible(f)) continue;
            bool ch = false;
            switch (f.type) {
            case 'L': ch = W::length(f.label.c_str(), p, f.key.c_str(), f.def); break;
            case 'A': ch = W::angle(f.label.c_str(), p, f.key.c_str(), f.def); break;
            case 'N': ch = W::number(f.label.c_str(), p, f.key.c_str(), f.def); break;
            case 'B': ch = W::check(f.label.c_str(), p, f.key.c_str(), f.def != 0); break;
            case 'C': ch = W::combo(f.label.c_str(), p, f.key.c_str(), f.items); break;
            }
            if (ch) dirty = true;
        }
        if (!err.empty()) { ImGui::PushTextWrapPos(300 * S().uiScale); ImGui::TextColored(ui::colv("error"), "%s", err.c_str()); ImGui::PopTextWrapPos(); }
        updatePreview(app);
    }

    std::string status() override {
        std::string why;
        if (!ready(&why)) return why;
        if (!spec.help.empty()) return spec.help;
        return "Enter = OK, Esc = cancel";
    }

    void updatePreview(App& app) {
        if (!dirty) return;
        dirty = false;
        prev.reset(); err.clear(); hasAnchor = false;
        computeAnchor(app);
        if (!ready()) return;
        auto st = std::make_unique<ModelState>(app.doc().state());
        Feature f; f.id = 99999; f.type = spec.ftype; f.name = "preview"; f.p = p;
        std::string e;
        bool ok = false;
        Crash::guard("preview", [&] { ok = runFeature(app.doc(), *st, f, e); }, &e);
        if (ok) prev = std::move(st); else err = e;
        app.requestRedraw();
    }
    const ModelState* preview() override { return prev.get(); }
    std::set<int> tinted() override {
        std::set<int> t;
        if (!prev) return t;
        App& app = App::get();
        const ModelState& base = app.doc().state();
        for (auto& b : prev->bodies) { const Body* o = base.body(b.id); if (!o || !o->shape.IsSame(b.shape) || o->shape.IsNull() != b.shape.IsNull()) t.insert(b.id); }
        return t;
    }

    void computeAnchor(App& app) {
        if (spec.manip.empty()) return;
        const ModelState& st = app.displayState();
        const Slot& sl = spec.slots.empty() ? Slot{} : spec.slots[spec.manipSlot];
        if (spec.slots.empty()) return;
        auto& v = picks[spec.manipSlot];
        try {
            if (sl.conv == "edges" && !v.empty() && v[0].kind == PK::Edge) {
                // edge midpoint, arrow along the bisector of the adjacent face normals
                const Body* b = st.body(v[0].owner); if (!b) return;
                TopoDS_Edge e = TopoDS::Edge(subShape(*b, PK::Edge, v[0].sub)); if (e.IsNull()) return;
                BRepAdaptor_Curve c(e); double tm = (c.FirstParameter() + c.LastParameter()) / 2; gp_Pnt pm = c.Value(tm);
                TopTools_IndexedDataMapOfShapeListOfShape anc; TopExp::MapShapesAndAncestors(b->shape, TopAbs_EDGE, TopAbs_FACE, anc);
                V3 n{0, 0, 0};
                if (anc.Contains(e)) for (const TopoDS_Shape& f : anc.FindFromKey(e)) n = n + v3(faceNormal(TopoDS::Face(f)));
                if (n.len() < 1e-9) return;
                anchorO = v3(pm); anchorD = n.norm(); hasAnchor = true;
            } else if (sl.conv == "profiles" || sl.conv == "faces" || sl.conv == "edges" || sl.conv == "facesOrBodies") {
                if (v.empty()) return;
                TopoDS_Face face;
                if (v[0].kind == PK::Profile) { const SketchObj* so = st.sketch(v[0].owner); if (so && v[0].sub < (int)so->profiles.size()) face = so->profiles[v[0].sub]; }
                else if (v[0].kind == PK::Face) { const Body* b = st.body(v[0].owner); if (b) face = TopoDS::Face(subShape(*b, PK::Face, v[0].sub)); }
                if (face.IsNull()) return;
                GProp_GProps g; BRepGProp::SurfaceProperties(face, g);
                anchorO = v3(g.CentreOfMass()); anchorD = v3(faceNormal(face));
                if (spec.ftype == "extrude" && jget(p, "extent", std::string("one")) == "sym") anchorO = anchorO - anchorD * (fval(p, "dist", 10, ExprKind::Length) / 2);
                hasAnchor = true;
            } else if (sl.conv == "plane") {
                gp_Ax3 ax(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1), gp_Dir(1, 0, 0));
                if (!v.empty()) planeOf(st, selRef(app, st, v[0]), ax);
                anchorO = v3(toWorld(ax, fval(p, "x", 0, ExprKind::Length), fval(p, "y", 0, ExprKind::Length))); anchorD = v3(ax.Direction()); hasAnchor = true;
            } else if (sl.conv == "refs") {
                gp_Ax3 ax; if (!v.empty() && planeOf(st, selRef(app, st, v[0]), ax)) { anchorO = v3(ax.Location()); anchorD = v3(ax.Direction()); hasAnchor = true; }
            }
        } catch (...) { hasAnchor = false; }
    }

    void overlay(App& app, ImDrawList* dl, DrawCtx& ctx) override {
        updatePreview(app);
        if (!hasAnchor) { hoverHandle = false; return; }
        double val = 0; try { val = fval(p, spec.manip.c_str(), 0, ExprKind::Length); } catch (...) {}
        V3 tip = anchorO + anchorD * val;
        ImVec2 a, b;
        if (!app.toScreen(anchorO, a) || !app.toScreen(tip, b)) return;
        ImVec2 m = ImGui::GetIO().MousePos;
        tipScr = b;
        hoverHandle = std::hypot(m.x - b.x, m.y - b.y) < 11 * S().uiScale || manipDrag;
        ImU32 c = ui::col("accent");
        dl->AddLine(a, b, c, 2.5f);
        // arrow head
        V3 ref = anchorO + anchorD * (val + (val >= 0 ? 1 : -1) * app.tab().cam.pixelSize(tip) * 18);
        ImVec2 hdir; app.toScreen(ref, hdir);
        ImVec2 d(hdir.x - b.x, hdir.y - b.y); float L = std::max(1.f, std::hypot(d.x, d.y)); d.x /= L; d.y /= L;
        ImVec2 n(-d.y, d.x); float s = 9 * S().uiScale;
        dl->AddTriangleFilled(ImVec2(b.x + d.x * s * 1.6f, b.y + d.y * s * 1.6f), ImVec2(b.x + n.x * s * 0.7f, b.y + n.y * s * 0.7f), ImVec2(b.x - n.x * s * 0.7f, b.y - n.y * s * 0.7f), c);
        dl->AddCircleFilled(b, hoverHandle ? 7.f * S().uiScale : 5.f * S().uiScale, hoverHandle ? ui::col("hover") : c);
        std::string t = fmtLen(val);
        dl->AddRectFilled(ImVec2(b.x + 12, b.y - 10), ImVec2(b.x + 18 + ImGui::CalcTextSize(t.c_str()).x, b.y + 10), ui::col("panel", 0.9f));
        dl->AddText(ImVec2(b.x + 15, b.y - 8), ui::col("text"), t.c_str());
        (void)ctx;
    }
    bool onDrag(App& app, const ViewInput& in) override {
        if (in.dragStart) {
            // test the press position: the drag threshold may already have carried the cursor off the handle
            ImVec2 pr = ImGui::GetIO().MouseClickedPos[0];
            if (!hasAnchor || std::hypot(pr.x - tipScr.x, pr.y - tipScr.y) > 11 * S().uiScale) return false;
            manipDrag = true; manipStart = fval(p, spec.manip.c_str(), 0, ExprKind::Length); dragMouse0 = pr;
        }
        if (!manipDrag) return false;
        ImVec2 a, b; app.toScreen(anchorO, a); app.toScreen(anchorO + anchorD, b);
        ImVec2 u(b.x - a.x, b.y - a.y); double uu = u.x * u.x + u.y * u.y;
        if (uu < 1e-9) return true;
        ImVec2 m = ImGui::GetIO().MousePos;
        double delta = ((m.x - dragMouse0.x) * u.x + (m.y - dragMouse0.y) * u.y) / uu;
        double v = manipStart + delta;
        // snap to display precision steps
        double step = std::pow(10.0, -std::min(3, S().displayPrecision)) * unitToMM(S().units);
        if (!ImGui::GetIO().KeyAlt) step = std::max(step, unitToMM(S().units) * 0.5);
        v = std::round(v / step) * step;
        p[spec.manip] = v; dirty = true;
        if (in.dragEnd) manipDrag = false;
        return true;
    }

    bool ok(App& app) override {
        std::string why;
        if (!ready(&why)) { Log::warn("%s: %s", spec.name.c_str(), why.c_str()); return false; }
        if (editFid >= 0) {
            app.doc().updateFeature(editFid, p);
            int idx = app.doc().indexOf(editFid);
            app.doc().setMarker(std::max(app.tab().savedMarker, idx + 1));
            app.tab().savedMarker = -1;
            app.doc().state();
            Feature* f = app.doc().feature(editFid);
            if (f && !f->error.empty()) Log::error("%s: %s", f->name.c_str(), f->error.c_str());
            app.afterModelChange();
        } else {
            app.addFeature(spec.ftype, app.doc().uniqueName(spec.name), p);
        }
        return true;
    }
};

// ================================================================ Press Pull
class PressPullTool : public FeatureTool {
public:
    PressPullTool() : FeatureTool(specFor("offsetface")) {
        // keep the executor's slot key ("faces"); only widen the pick mask
        spec.slots[0].label = "Face / edge / profile"; spec.slots[0].mask = PM_Face | PM_Edge | PM_Profile;
        spec.help = "Face: offset  ·  Edge: fillet  ·  Profile: extrude. Drag the arrow or type.";
    }
    std::string mode = "face";
    bool onClick(App& app, const ViewInput& in) override {
        Sel h = in.hover;
        if (h.valid() && picks[0].empty()) {
            std::string m = h.kind == PK::Edge ? "edge" : h.kind == PK::Profile ? "profile" : "face";
            if (m != mode) {
                mode = m;
                json keep = p;
                if (m == "edge") spec = specFor("fillet");
                else if (m == "profile") spec = specFor("extrude");
                else spec = specFor("offsetface");
                spec.slots[0].mask = PM_Face | PM_Edge | PM_Profile; spec.slots[0].label = "Face / edge / profile";
                picks.assign(spec.slots.size(), {}); pickPos.assign(spec.slots.size(), {});
                p = json::object();
                for (auto& f : spec.fields) p[f.key] = f.type == 'C' ? json(f.items[0].first) : f.type == 'B' ? json(f.def != 0) : json(f.def);
                if (m == "profile") p["op"] = "join";
            }
        }
        if (h.valid() && !picks[0].empty()) {
            // keep one kind per operation
            PK want = picks[0][0].kind; if (h.kind != want) return true;
        }
        return FeatureTool::onClick(app, in);
    }
    unsigned pickMask(App&) override { return PM_Face | PM_Edge | PM_Profile; }
    bool showProfiles(App&) override { return true; }
};

// ================================================================ Move / Copy (gizmo)
// ---------------------------------------------------------------- gizmo look and Shift steps
void gizmoStyle() {
    ImGuizmo::Style& g = ImGuizmo::GetStyle();
    float sc = S().uiScale;
    g.TranslationLineThickness = 2.2f * sc; g.TranslationLineArrowSize = 7.f * sc;
    g.RotationLineThickness = 2.2f * sc; g.RotationOuterLineThickness = 1.5f * sc;
    g.ScaleLineThickness = 2.2f * sc; g.ScaleLineCircleSize = 5.f * sc;
    g.HatchedAxisLineThickness = 0; g.CenterCircleSize = 4.f * sc;
    auto c = [](const char* k, float a = 1.f) { return ui::colv(k, a); };
    using namespace ImGuizmo;
    g.Colors[DIRECTION_X] = c("axisX"); g.Colors[DIRECTION_Y] = c("axisY"); g.Colors[DIRECTION_Z] = c("axisZ");
    g.Colors[PLANE_X] = c("axisX", 0.32f); g.Colors[PLANE_Y] = c("axisY", 0.32f); g.Colors[PLANE_Z] = c("axisZ", 0.32f);
    g.Colors[SELECTION] = c("accent"); g.Colors[INACTIVE] = c("textDim", 0.6f);
    g.Colors[TRANSLATION_LINE] = c("textDim", 0.7f); g.Colors[SCALE_LINE] = c("textDim", 0.7f);
    g.Colors[ROTATION_USING_BORDER] = c("accent"); g.Colors[ROTATION_USING_FILL] = c("accent", 0.22f);
    g.Colors[HATCHED_AXIS_LINES] = c("textDim", 0.0f);
    g.Colors[TEXT] = c("text"); g.Colors[TEXT_SHADOW] = ImVec4(0, 0, 0, 0.75f);
    ImGuizmo::SetGizmoSizeClipSpace(0.13f);
}
// Shift held: snap the drag - a ring (rotation) by the rotate step, an arrow / plane by the move step
const float* gizmoSnap(float out[3]) {
    if (!ImGui::GetIO().KeyShift) return nullptr;
    ImGuizmo::MOVETYPE mt = ImGuizmo::IsUsing() ? ImGuizmo::GetActiveMoveType() : ImGuizmo::GetHoveredMoveType();
    bool rot = mt >= ImGuizmo::MT_ROTATE_X && mt <= ImGuizmo::MT_ROTATE_SCREEN;
    bool scl = mt >= ImGuizmo::MT_SCALE_X && mt <= ImGuizmo::MT_SCALE_XYZ;
    float v = rot ? S().rotateStep : scl ? 0.1f : S().moveStep;   // scale snaps in 10 % steps
    out[0] = out[1] = out[2] = v;
    return out;
}

class MoveTool : public Tool {
public:
    explicit MoveTool(bool rotFirst = false) : rotateFirst(rotFirst) {}
    bool rotateFirst = false;   // started with R: the angle fields come first (typing goes there)
    bool usesGizmo() override { return true; }
    std::vector<int> bodies;
    json p = json::object();
    float M[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    V3 pivot;
    int op = 0;   // 0 translate, 1 rotate
    std::unique_ptr<ModelState> prev;
    bool dirty = true;
    void begin(App& app) override {
        bodies = app.selectedBodies();
        p = {{"dx", 0.0}, {"dy", 0.0}, {"dz", 0.0}, {"rx", 0.0}, {"ry", 0.0}, {"rz", 0.0}, {"copy", false}};
        recenter(app);
    }
    void recenter(App& app) {
        Bnd_Box bb; const ModelState& st = app.doc().state();
        for (int id : bodies) if (const Body* b = st.body(id)) if (!b->shape.IsNull()) BRepBndLib::Add(b->shape, bb);
        if (!bb.IsVoid()) { double x0, y0, z0, x1, y1, z1; bb.Get(x0, y0, z0, x1, y1, z1); pivot = V3((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2); }
        fromFields();
    }
    unsigned pickMask(App&) override { return PM_Body | PM_Face; }
    bool selects() override { return true; }
    void onSelection(App& app) override { bodies = app.selectedBodies(); recenter(app); dirty = true; }
    gp_Trsf trsf() const {
        gp_Trsf t;
        t.SetValues(M[0], M[4], M[8], M[12], M[1], M[5], M[9], M[13], M[2], M[6], M[10], M[14]);
        // the gizmo matrix places the pivot; the move is relative to the start pivot
        gp_Trsf back; back.SetTranslation(gp_Vec(-pivot.x, -pivot.y, -pivot.z));
        return t * back;
    }
    void fromFields() {
        double dx = fval(p, "dx", 0, ExprKind::Length), dy = fval(p, "dy", 0, ExprKind::Length), dz = fval(p, "dz", 0, ExprKind::Length);
        double rx = fval(p, "rx", 0, ExprKind::Angle), ry = fval(p, "ry", 0, ExprKind::Angle), rz = fval(p, "rz", 0, ExprKind::Angle);
        float t[3] = {(float)(pivot.x + dx), (float)(pivot.y + dy), (float)(pivot.z + dz)}, r[3] = {(float)rx, (float)ry, (float)rz}, s[3] = {1, 1, 1};
        ImGuizmo::RecomposeMatrixFromComponents(t, r, s, M);
    }
    double dragStart[6] = {0, 0, 0, 0, 0, 0}; bool dragging = false;
    void toFields() {
        float t[3], r[3], s[3]; ImGuizmo::DecomposeMatrixToComponents(M, t, r, s);
        double v[6] = {t[0] - pivot.x, t[1] - pivot.y, t[2] - pivot.z, r[0], r[1], r[2]};
        // float matrices drift (75 deg reads 74.98): with Shift the change since the drag began is a whole number of steps
        if (dragging && ImGui::GetIO().KeyShift)
            for (int i = 0; i < 6; i++) { double st = i < 3 ? S().moveStep : S().rotateStep; v[i] = dragStart[i] + std::round((v[i] - dragStart[i]) / st) * st; }
        for (int i = 0; i < 6; i++) { v[i] = std::round(v[i] * 1e4) / 1e4; if (v[i] == 0) v[i] = 0; }   // no "-0"
        const char* k[6] = {"dx", "dy", "dz", "rx", "ry", "rz"};
        for (int i = 0; i < 6; i++) p[k[i]] = v[i];
    }
    json params() const {
        gp_Trsf t = trsf(); json m = json::array();
        for (int i = 1; i <= 3; i++) for (int j = 1; j <= 4; j++) m.push_back(t.Value(i, j));
        json b = json::array(); for (int id : bodies) b.push_back(id);
        return {{"bodies", b}, {"m", m}, {"copy", jget(p, "copy", false)}};
    }
    void overlay(App& app, ImDrawList* dl, DrawCtx&) override {
        if (bodies.empty()) return;
        Camera& c = app.tab().cam;
        float view[16], proj[16]; c.view().toFloat(view); c.proj().toFloat(proj);
        ImGuizmo::SetDrawlist(dl);
        ImGuizmo::SetOrthographic(!c.persp);
        ImGuizmo::SetRect(app.vpX, app.vpY, app.vpW, app.vpH);
        gizmoStyle();
        // one gizmo: arrows / planes move, rings rotate (no screen ring)
        ImGuizmo::OPERATION ops = ImGuizmo::TRANSLATE | ImGuizmo::ROTATE_X | ImGuizmo::ROTATE_Y | ImGuizmo::ROTATE_Z;
        float snap[3];
        if (!ImGuizmo::IsUsing()) {
            const char* k[6] = {"dx", "dy", "dz", "rx", "ry", "rz"};
            for (int i = 0; i < 6; i++) dragStart[i] = jget(p, k[i], 0.0);
            dragging = false;
        }
        bool man = ImGuizmo::Manipulate(view, proj, ops, ImGuizmo::WORLD, M, nullptr, gizmoSnap(snap));
        if (ImGuizmo::IsUsing()) dragging = true;
        if (man) { toFields(); dirty = true; }
        if (dirty) {
            dirty = false;
            auto st = std::make_unique<ModelState>(app.doc().state());
            Feature f; f.id = 99999; f.type = "move"; f.p = params();
            std::string e; if (runFeature(app.doc(), *st, f, e)) prev = std::move(st); else { prev.reset(); Log::warn("Move preview: %s", e.c_str()); }
        }
    }
    bool onDrag(App&, const ViewInput&) override { return ImGuizmo::IsOver() || ImGuizmo::IsUsing(); }
    bool onClick(App&, const ViewInput&) override { return ImGuizmo::IsOver(); }
    const ModelState* preview() override { return prev.get(); }
    std::set<int> tinted() override { return std::set<int>(bodies.begin(), bodies.end()); }
    void panel(App& app) override {
        W::selButton("Bodies", (int)bodies.size(), true);
        bool ch = false;
        auto moves = [&] { ch |= W::length("X distance", p, "dx"); ch |= W::length("Y distance", p, "dy"); ch |= W::length("Z distance", p, "dz"); };
        auto turns = [&] {
            // the up axis first (the usual turn), then the others
            char up = app.upAxis();
            const char* k[3] = {"rx", "ry", "rz"}; const char* l[3] = {"X angle", "Y angle", "Z angle"};
            int f = up == 'X' ? 0 : up == 'Y' ? 1 : 2;
            ch |= W::angle(l[f], p, k[f]);
            for (int i = 0; i < 3; i++) if (i != f) ch |= W::angle(l[i], p, k[i]);
        };
        if (rotateFirst) { turns(); moves(); } else { moves(); turns(); }
        if (W::check("Create copy", p, "copy")) dirty = true;
        if (ch) { fromFields(); dirty = true; }
        (void)app;
    }
    std::string status() override {
        if (bodies.empty()) return "Select bodies to move or rotate";
        return strf("Drag an arrow or plane to move, a ring to rotate, or type values. Shift: steps of %g mm / %g deg.", S().moveStep, S().rotateStep);
    }
    bool ok(App& app) override {
        if (bodies.empty()) { Log::warn("Move: select bodies"); return false; }
        app.addFeature("move", app.doc().uniqueName("Move"), params());
        return true;
    }
};

// ================================================================ Appearance
class AppearanceTool : public Tool {
public:
    float color[3] = {0.66f, 0.68f, 0.71f};
    unsigned pickMask(App&) override { return PM_Body | PM_Face; }
    void panel(App& app) override {
        auto ids = app.selectedBodies();
        W::selButton("Bodies", (int)ids.size(), true);
        ImGui::ColorPicker3("##col", color, ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_PickerHueWheel);
        ImGui::TextDisabled("Presets");
        for (auto& m : ui::materials()) {
            ImGui::PushID(m.name.c_str());
            if (ImGui::ColorButton(m.name.c_str(), ImVec4(m.r, m.g, m.b, 1), 0, ImVec2(20 * S().uiScale, 20 * S().uiScale))) { color[0] = m.r; color[1] = m.g; color[2] = m.b; }
            ui::uiMark("swatch:" + m.name);
            ImGui::PopID(); ImGui::SameLine();
            if (ImGui::GetContentRegionAvail().x < 30 * S().uiScale) ImGui::NewLine();
        }
        ImGui::NewLine();
        if (ImGui::Button("Apply to selection") && !ids.empty()) apply(app);
    }
    void apply(App& app) {
        for (int id : app.selectedBodies()) app.doc().bodyProps[id].color = Col{color[0], color[1], color[2], 1};
        app.doc().dirty = true; app.requestRedraw();
    }
    bool ok(App& app) override { apply(app); return true; }
    std::string status() override { return "Select bodies, pick a color"; }
};

// ================================================================ Create Sketch
class SketchCreateTool : public Tool {
public:
    unsigned pickMask(App&) override { return PM_CPlane | PM_Face; }
    bool showProfiles(App&) override { return true; }
    bool hasPanel() override { return false; }
    void begin(App& app) override {
        if (const ToolDef* d = findTool(app.pendingSketchTool)) pendingLabel = d->label;
        // a preselected plane / planar face starts immediately
        for (auto& s : app.sel()) if (s.kind == PK::CPlane || s.kind == PK::Face) { if (tryStart(app, s)) { done = true; return; } }
        Log::info("%s: select a plane or planar face", pendingLabel.empty() ? "Create Sketch" : pendingLabel.c_str());
    }
    bool tryStart(App& app, const Sel& s) {
        json ref;
        if (s.kind == PK::CPlane) ref = {{"c", s.owner}};
        else if (s.kind == PK::Face) {
            const Body* b = app.doc().state().body(s.owner); if (!b) return false;
            BRepAdaptor_Surface sf(TopoDS::Face(subShape(*b, PK::Face, s.sub)));
            if (sf.GetType() != GeomAbs_Plane) { Log::warn("Select a planar face"); return false; }
            ref = {{"face", GeomRef::make(app.doc().state(), s).toJson()}};
        } else return false;
        App* a = &app;
        std::string then = app.pendingSketchTool; app.pendingSketchTool.clear();
        // defer so the tool is not destroyed inside its own callback
        app.deferred.push_back([a, ref, then] { a->endTool(false); a->beginSketch(ref, -1); if (!then.empty()) a->startTool(then); });
        return true;
    }
    void end(App& app) override { if (!done) app.pendingSketchTool.clear(); }
    bool onClick(App& app, const ViewInput& in) override { if (in.hover.valid()) tryStart(app, in.hover); return true; }
    void onSelection(App& app) override {   // a plane picked in the browser while waiting
        if (done) return;
        for (auto& s : app.sel()) if (s.kind == PK::CPlane || s.kind == PK::Face) { if (tryStart(app, s)) { done = true; return; } }
    }
    std::string status() override {
        return pendingLabel.empty() ? "Select a plane or planar face" : pendingLabel + ": select a plane or planar face for the sketch";
    }
    std::string pendingLabel;
};

// ================================================================ Inspect
class InspectTool : public Tool {
public:
    std::string kind;
    std::vector<Sel> picks;
    std::vector<std::string> lines;
    std::vector<OverlayLine> ol; std::vector<OverlayPoint> op;
    json p = {{"d", 0.0}};
    // section plane gizmo: M places the plane (z axis = normal); O0 / N0 = the picked plane (Offset is measured from it)
    float M[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    bool haveM = false; Sel mFor; V3 O0, N0;
    explicit InspectTool(const std::string& k) : kind(k) {}
    bool clip0 = false; float plane0[4] = {0, 0, 0, 0};      // the section before this tool: Cancel puts it back
    void begin(App& app) override { DocTab& t = app.tab(); clip0 = t.clip; std::copy(t.clipPlane, t.clipPlane + 4, plane0); for (auto& s : app.sel()) picks.push_back(s); compute(app); }
    void cancel(App& app) override { if (kind != "section") return; DocTab& t = app.tab(); t.clip = clip0; std::copy(plane0, plane0 + 4, t.clipPlane); app.requestRedraw(); }
    bool usesGizmo() override { return kind == "section" && haveM; }
    V3 mNormal() const { V3 n(M[8], M[9], M[10]); return n.norm(); }
    V3 mOrigin() const { return V3(M[12], M[13], M[14]); }
    void applyClip(App& app) {
        V3 n = mNormal(), o = mOrigin();
        DocTab& t = app.tab(); t.clip = true;
        t.clipPlane[0] = (float)-n.x; t.clipPlane[1] = (float)-n.y; t.clipPlane[2] = (float)-n.z; t.clipPlane[3] = (float)n.dot(o);
        p["d"] = std::round(n.dot(o - O0) * 1e3) / 1e3;      // the Offset field follows the gizmo
        app.requestRedraw();
    }
    void setFromPlane(const gp_Ax3& ax, double d) {
        gp_Dir x = ax.XDirection(), y = ax.YDirection(), n = ax.Direction();
        O0 = v3(ax.Location()); N0 = v3(n);
        gp_Pnt o = ax.Location().Translated(gp_Vec(n) * d);
        float m[16] = {(float)x.X(), (float)x.Y(), (float)x.Z(), 0, (float)y.X(), (float)y.Y(), (float)y.Z(), 0,
                       (float)n.X(), (float)n.Y(), (float)n.Z(), 0, (float)o.X(), (float)o.Y(), (float)o.Z(), 1};
        std::copy(m, m + 16, M); haveM = true;
    }
    unsigned pickMask(App&) override {
        if (kind == "section" || kind == "draft") return PM_CPlane | PM_Face;
        if (kind == "comb") return PM_Edge | PM_SkEnt;
        if (kind == "com" || kind == "interference" || kind == "iso") return PM_Body | PM_Face;
        return PM_Face | PM_Edge | PM_Vertex | PM_Body | PM_CPoint | PM_CPlane | PM_SkPt | PM_SkEnt;
    }
    void onSelection(App& app) override {      // parts, planes and assemblies clicked in the BROWSER while the tool is open
        std::vector<Sel> l; bool plane = kind == "section" || kind == "draft";
        for (auto& s : app.sel()) if (plane ? (s.kind == PK::CPlane || s.kind == PK::Face) : kind == "comb" ? s.kind == PK::Edge : true) l.push_back(s);
        if (l.empty()) return;
        size_t maxN = kind == "measure" ? 2 : plane ? 1 : 100000; if (l.size() > maxN) l.erase(l.begin(), l.end() - maxN);
        picks = l; compute(app);
    }
    bool selects() override { return false; }
    bool onClick(App& app, const ViewInput& in) override {
        if (kind == "section" && haveM && ImGuizmo::IsOver()) return true;   // the gizmo, not a new pick
        Sel h = in.hover; if (h.kind == PK::Body) h.sub = 0;
        if (!h.valid()) { picks.clear(); }
        else {
            auto it = std::find(picks.begin(), picks.end(), h);
            if (it != picks.end()) picks.erase(it);
            else { size_t maxN = kind == "measure" ? 2 : (kind == "section" || kind == "draft") ? 1 : 99; if (picks.size() >= maxN) picks.erase(picks.begin()); picks.push_back(h); }
        }
        app.sel().clear(); for (auto& s : picks) app.sel().insert(s);
        compute(app);
        return true;
    }
    TopoDS_Shape shapeOf(App& app, const Sel& s) {
        const ModelState& st = app.doc().state();
        if (s.kind == PK::Face || s.kind == PK::Edge || s.kind == PK::Vertex) { const Body* b = st.body(s.owner); return b ? subShape(*b, s.kind, s.sub) : TopoDS_Shape(); }
        if (s.kind == PK::Body) { const Body* b = st.body(s.owner); return b ? b->shape : TopoDS_Shape(); }
        return {};
    }
    void compute(App& app) {
        lines.clear(); ol.clear(); op.clear();
        const ModelState& st = app.doc().state();
        Col acc = S().pal().get("accent");
        try {
            if (kind == "measure") {
                for (auto& s : picks) {
                    TopoDS_Shape sh = shapeOf(app, s); if (sh.IsNull()) continue;
                    GProp_GProps g;
                    if (s.kind == PK::Face) { BRepGProp::SurfaceProperties(sh, g); lines.push_back(strf("Face area: %.3f %s2", g.Mass() / std::pow(unitToMM(S().units), 2), S().units.c_str())); }
                    if (s.kind == PK::Edge) { BRepGProp::LinearProperties(sh, g); lines.push_back("Edge length: " + fmtLen(g.Mass())); BRepAdaptor_Curve c(TopoDS::Edge(sh)); if (c.GetType() == GeomAbs_Circle) lines.push_back("Radius: " + fmtLen(c.Circle().Radius())); }
                    if (s.kind == PK::Body) { BRepGProp::VolumeProperties(sh, g); lines.push_back(strf("Volume: %.3f cm3", g.Mass() / 1000)); BRepGProp::SurfaceProperties(sh, g); lines.push_back(strf("Area: %.2f mm2", g.Mass())); }
                    if (s.kind == PK::Vertex) { gp_Pnt q = BRep_Tool::Pnt(TopoDS::Vertex(sh)); lines.push_back(strf("Point: %s, %s, %s", fmtLen(q.X(), false).c_str(), fmtLen(q.Y(), false).c_str(), fmtLen(q.Z(), false).c_str())); }
                }
                if (picks.size() == 2) {
                    TopoDS_Shape a = shapeOf(app, picks[0]), b = shapeOf(app, picks[1]);
                    if (!a.IsNull() && !b.IsNull()) {
                        BRepExtrema_DistShapeShape d(a, b);
                        if (d.IsDone() && d.NbSolution()) {
                            gp_Pnt p1 = d.PointOnShape1(1), p2 = d.PointOnShape2(1);
                            lines.insert(lines.begin(), "Minimum distance: " + fmtLen(d.Value()));
                            lines.insert(lines.begin() + 1, strf("dX %s   dY %s   dZ %s", fmtLen(std::fabs(p2.X() - p1.X()), false).c_str(), fmtLen(std::fabs(p2.Y() - p1.Y()), false).c_str(), fmtLen(std::fabs(p2.Z() - p1.Z()), false).c_str()));
                            ol.push_back({v3(p1), v3(p2), acc, 2}); op.push_back({v3(p1), acc}); op.push_back({v3(p2), acc});
                        }
                        if (picks[0].kind == PK::Face && picks[1].kind == PK::Face) {
                            gp_Dir n1 = faceNormal(TopoDS::Face(a)), n2 = faceNormal(TopoDS::Face(b));
                            lines.push_back(strf("Angle between normals: %.3f deg", n1.Angle(n2) * 180 / M_PI));
                        }
                        if (picks[0].kind == PK::Edge && picks[1].kind == PK::Edge) {
                            BRepAdaptor_Curve c1(TopoDS::Edge(a)), c2(TopoDS::Edge(b));
                            if (c1.GetType() == GeomAbs_Line && c2.GetType() == GeomAbs_Line) { double an = c1.Line().Direction().Angle(c2.Line().Direction()) * 180 / M_PI; lines.push_back(strf("Angle: %.3f deg", std::min(an, 180 - an))); }
                        }
                    }
                }
                if (lines.empty()) lines.push_back("Select one or two faces, edges, vertices or bodies.");
            } else if (kind == "com") {
                GProp_GProps all;
                for (auto& s : picks) { TopoDS_Shape sh = shapeOf(app, Sel{PK::Body, s.owner, 0}); if (sh.IsNull()) continue; GProp_GProps g; BRepGProp::VolumeProperties(sh, g); all.Add(g); }
                if (picks.empty()) for (auto& b : st.bodies) if (b.visible && !b.shape.IsNull()) { GProp_GProps g; BRepGProp::VolumeProperties(b.shape, g); all.Add(g); }
                if (all.Mass() > 0) {
                    gp_Pnt c = all.CentreOfMass(); op.push_back({v3(c), acc, 12});
                    double L = app.tab().cam.dist * 0.08;
                    ol.push_back({v3(c) - V3(L, 0, 0), v3(c) + V3(L, 0, 0), S().pal().get("axisX")}); ol.push_back({v3(c) - V3(0, L, 0), v3(c) + V3(0, L, 0), S().pal().get("axisY")}); ol.push_back({v3(c) - V3(0, 0, L), v3(c) + V3(0, 0, L), S().pal().get("axisZ")});
                    lines.push_back(strf("Center of mass: %.3f, %.3f, %.3f mm", c.X(), c.Y(), c.Z()));
                    lines.push_back(strf("Volume: %.3f cm3", all.Mass() / 1000));
                }
            } else if (kind == "interference") {
                std::vector<std::pair<int, TopoDS_Shape>> sh;
                std::set<int> ids; for (auto& s : picks) ids.insert(s.owner);
                if (ids.empty()) for (auto& b : st.bodies) if (b.visible && !b.surface && !b.meshOnly) ids.insert(b.id);
                for (int id : ids) if (const Body* b = st.body(id)) if (!b->shape.IsNull()) sh.push_back({id, b->shape});
                int n = 0;
                for (size_t i = 0; i < sh.size(); i++) for (size_t j = i + 1; j < sh.size(); j++) {
                    BRepAlgoAPI_Common c(sh[i].second, sh[j].second);
                    if (!c.IsDone()) continue;
                    GProp_GProps g; BRepGProp::VolumeProperties(c.Shape(), g);
                    if (g.Mass() > 1e-9) {
                        n++; lines.push_back(strf("%s  x  %s : %.4f cm3", st.body(sh[i].first)->name.c_str(), st.body(sh[j].first)->name.c_str(), g.Mass() / 1000));
                        auto m = meshShape(c.Shape(), 0.5);
                        for (auto& e : m->edges) for (size_t k = 3; k < e.size(); k += 3) ol.push_back({V3(e[k - 3], e[k - 2], e[k - 1]), V3(e[k], e[k + 1], e[k + 2]), S().pal().get("error"), 2.5f});
                    }
                }
                lines.insert(lines.begin(), n ? strf("%d interference(s) found", n) : "No interference");
            } else if (kind == "section") {
                if (!picks.empty()) {
                    gp_Ax3 ax;
                    if (planeOf(st, selRef(app, st, picks[0]), ax)) {
                        double d = fval(p, "d", 0, ExprKind::Length);
                        if (!haveM || !(mFor == picks[0])) { setFromPlane(ax, d); mFor = picks[0]; }
                        else {   // Offset typed: slide the (possibly turned) plane along its own normal
                            V3 n = mNormal(), o = mOrigin();
                            o = o + n * (d - n.dot(o - O0));
                            M[12] = (float)o.x; M[13] = (float)o.y; M[14] = (float)o.z;
                        }
                        applyClip(app);   // keeps the side behind the plane (clip distance >= 0 visible)
                        lines.push_back("Arrows move the plane, rings turn it");
                        lines.push_back("Section active — turn it off in BROWSER > Analysis");
                    }
                } else { haveM = false; lines.push_back("Select a plane or planar face"); }
            } else if (kind == "draft") {
                if (!picks.empty()) { gp_Ax3 ax; if (planeOf(st, selRef(app, st, picks[0]), ax)) { app.tab().pullDir = v3(ax.Direction()); app.tab().analysis = 3; lines.push_back("Green: positive draft, red: negative, yellow: near 0"); } }
                else lines.push_back("Select the pull direction plane");
            } else if (kind == "comb") {
                for (auto& s : picks) {
                    TopoDS_Edge e;
                    if (s.kind == PK::Edge) e = TopoDS::Edge(shapeOf(app, s));
                    else if (s.kind == PK::SkEnt) { const SketchObj* so = app.displayState().sketch(s.owner); if (so) if (const SkEnt* en = so->data.ent(s.sub)) e = skEdge(so->data, *en, so->plane); }
                    if (e.IsNull()) continue;
                    BRepAdaptor_Curve c(e);
                    double scale = app.tab().cam.dist * 0.6;
                    int N = 60; V3 lastTip; bool has = false;
                    for (int i = 0; i <= N; i++) {
                        double t = c.FirstParameter() + (c.LastParameter() - c.FirstParameter()) * i / N;
                        BRepLProp_CLProps pr(c, t, 2, 1e-7);
                        if (!pr.IsTangentDefined()) continue;
                        double k = pr.Curvature(); gp_Pnt pt = pr.Value();
                        gp_Dir nrm; if (k > 1e-9) pr.Normal(nrm); else continue;
                        V3 tip = v3(pt) - v3(nrm) * (k * scale);
                        ol.push_back({v3(pt), tip, acc, 1});
                        if (has) ol.push_back({lastTip, tip, S().pal().get("sketch"), 1.5f});
                        lastTip = tip; has = true;
                    }
                }
                app.tab().analysisLines = ol; ol.clear();
                lines.push_back("Comb shown — clear it in BROWSER > Analysis");
            } else if (kind == "iso") {
                S().showFlow = true; app.tab().analysisLines.clear();
                char buf[160];
                if (S().flowSpacing > 0) snprintf(buf, sizeof buf, "Flow lines shown: trimmed U/V isoparms about %.0f mm apart on every body", S().flowSpacing);
                else snprintf(buf, sizeof buf, "Flow lines shown: trimmed isoparms at each surface's knots (its span structure)");
                lines.push_back(buf);
                lines.push_back("Settings key flowSpacing: 0 structure, > 0 mm apart. Clear in BROWSER > Analysis");
            }
        } catch (const Standard_Failure& e) { lines.push_back(std::string("error: ") + e.GetMessageString()); }
        app.requestRedraw();
    }
    void overlay(App& app, ImDrawList* dl, DrawCtx& ctx) override {
        for (auto& l : ol) ctx.lines.push_back(l);
        for (auto& p2 : op) ctx.points.push_back(p2);
        if (kind != "section" || !haveM) return;
        Camera& c = app.tab().cam;
        float view[16], proj[16]; c.view().toFloat(view); c.proj().toFloat(proj);
        ImGuizmo::SetDrawlist(dl);
        ImGuizmo::SetOrthographic(!c.persp);
        ImGuizmo::SetRect(app.vpX, app.vpY, app.vpW, app.vpH);
        gizmoStyle();
        float snap[3];
        // arrows / planes move the section plane, rings turn it about its own axes
        if (ImGuizmo::Manipulate(view, proj, ImGuizmo::TRANSLATE | ImGuizmo::ROTATE_X | ImGuizmo::ROTATE_Y | ImGuizmo::ROTATE_Z,
                                 ImGuizmo::LOCAL, M, nullptr, gizmoSnap(snap)))
            applyClip(app);
    }
    bool onDrag(App&, const ViewInput&) override { return kind == "section" && haveM && (ImGuizmo::IsOver() || ImGuizmo::IsUsing()); }
    void panel(App& app) override {
        W::selButton("Selection", (int)picks.size(), true);
        if (kind == "section" && W::length("Offset", p, "d")) compute(app);
        if (kind == "section" && ui::cutStyleCombo()) app.requestRedraw();
        if (kind == "section" && haveM && ImGui::SmallButton("Reset plane")) { haveM = false; p["d"] = 0.0; compute(app); }
        for (auto& l : lines) ImGui::TextUnformatted(l.c_str());
        if (!lines.empty() && ImGui::SmallButton("Copy results")) { std::string s; for (auto& l : lines) s += l + "\n"; plat::setClipboard(s); }
    }
    std::string status() override { return "Pick geometry to inspect"; }
};

// ================================================================ factories & actions
std::unique_ptr<Tool> makeFeatureTool(const std::string& k) {
    if (k == "presspull") return std::make_unique<PressPullTool>();
    return std::make_unique<FeatureTool>(specFor(k));
}
std::unique_ptr<Tool> makeMoveTool(bool rotateFirst) { return std::make_unique<MoveTool>(rotateFirst); }
std::unique_ptr<Tool> makeAppearanceTool() { return std::make_unique<AppearanceTool>(); }
std::unique_ptr<Tool> makeSketchCreate() { return std::make_unique<SketchCreateTool>(); }
std::unique_ptr<Tool> makeInspectTool(const std::string& k) { return std::make_unique<InspectTool>(k); }

// sketch curves that run along a profile's boundary (deleting a profile removes these)
static std::vector<int> curvesOnProfile(const SketchData& d, const gp_Ax3& pl, const TopoDS_Face& f) {
    std::vector<int> out;
    TopoDS_Compound c; BRep_Builder bb; bb.MakeCompound(c);
    for (TopExp_Explorer x(f, TopAbs_EDGE); x.More(); x.Next()) bb.Add(c, x.Current());
    for (auto& e : d.ents) {
        if (e.t == SkT::Point || d.isOriginEnt(e)) continue;
        auto pts = d.tess(e, 24);
        if (pts.size() < 2) continue;
        std::vector<gp_Pnt2d> samples;
        if (pts.size() == 2) samples.push_back(gp_Pnt2d((pts[0].XY() + pts[1].XY()) / 2));   // straight line: its midpoint
        else for (size_t i = 1; i + 1 < pts.size(); i += std::max<size_t>(1, pts.size() / 6)) samples.push_back(pts[i]);
        for (auto& q : samples) {
            BRepExtrema_DistShapeShape ds(BRepBuilderAPI_MakeVertex(toWorld(pl, q.X(), q.Y())).Vertex(), c);
            if (ds.IsDone() && ds.Value() < 1e-3) { out.push_back(e.id); break; }
        }
    }
    return out;
}

static int deleteProfiles(SketchData& d, const gp_Ax3& pl, const std::vector<TopoDS_Face>& profiles, const std::vector<int>& idx) {
    std::set<int> rm;
    for (int i : idx) if (i >= 0 && i < (int)profiles.size()) for (int id : curvesOnProfile(d, pl, profiles[i])) rm.insert(id);
    for (int id : rm) d.removeEnt(id);
    return (int)rm.size();
}

void deleteSelection(App& app) {
    if (app.inSketch()) {
        SketchSession* s = app.sketch();
        app.sketchCheckpoint();
        int n = 0;
        std::vector<int> prof;
        for (auto& sel : app.sel()) if (sel.kind == PK::Profile) prof.push_back(sel.sub);
        if (!prof.empty()) {
            if (s->profRev != s->rev) { s->profiles = skProfiles(s->data, s->plane); s->profRev = s->rev; }
            n += deleteProfiles(s->data, s->plane, s->profiles, prof);
        }
        for (auto& sel : app.sel()) {
            if (sel.kind == PK::SkEnt) { { const SkEnt* e = s->data.ent(sel.sub); if (e && s->data.isOriginEnt(*e)) continue; } s->data.removeEnt(sel.sub); n++; }
            else if (sel.kind == PK::SkPt) {
                if (sel.sub == s->data.originPt) continue;   // the sketch origin stays
                std::vector<int> rm; for (auto& e : s->data.ents) for (int p : e.p) if (p == sel.sub) rm.push_back(e.id);
                for (int id : rm) s->data.removeEnt(id); n++;
            }
        }
        app.clearSelection(); app.sketchChanged();
        if (n) Log::info("Deleted %d sketch item(s)", n);
        return;
    }
    if (app.inForm()) {
        FormSession* f = app.form();
        if (app.sel().empty()) return;
        app.formCheckpoint();
        std::map<int, std::vector<int>> faces;
        std::map<int, std::vector<std::pair<int, int>>> edges;
        std::set<int> wholeForms;
        for (auto& s : app.sel()) {
            if (s.kind == PK::FormFace) faces[s.owner].push_back(s.sub);
            if (s.kind == PK::Body) wholeForms.insert(s.owner);
            if (s.kind == PK::FormEdge) for (auto& fo : f->forms) if (fo.id == s.owner) { auto E = fo.cage.edges(); if (s.sub >= 0 && s.sub < (int)E.size()) edges[fo.id].push_back(E[s.sub]); }
        }
        for (auto& fo : f->forms) if (faces.count(fo.id)) { fo.cage.deleteFaces(faces[fo.id]); fo.mesh.reset(); }
        int ne = 0;   // a deleted edge merges the two faces beside it
        for (auto& fo : f->forms) if (edges.count(fo.id)) { for (auto e : edges[fo.id]) ne += fo.cage.dissolveEdge(e.first, e.second); fo.mesh.reset(); }
        if (ne) Log::info("Removed %d edge(s)", ne);
        f->forms.erase(std::remove_if(f->forms.begin(), f->forms.end(), [&](const FormObj& o) { return wholeForms.count(o.id) > 0; }), f->forms.end());
        app.clearSelection(); return;
    }
    // profiles picked outside the sketch: edit that sketch's curves
    {
        std::map<int, std::vector<int>> prof;
        for (auto& s : app.sel()) if (s.kind == PK::Profile) prof[s.owner].push_back(s.sub);
        int n = 0;
        for (auto& [fid, idx] : prof) {
            const SketchObj* so = app.doc().state().sketch(fid);
            Feature* ft = app.doc().feature(fid);
            if (!so || !ft || !ft->p.contains("data")) continue;
            SketchData d; d.fromJson(ft->p["data"]);
            int k = deleteProfiles(d, so->plane, so->profiles, idx);
            if (!k) continue;
            json p = ft->p; p["data"] = d.toJson();
            app.doc().updateFeature(fid, p); n += k;
        }
        if (!prof.empty()) {
            if (n) Log::info("Deleted %d sketch curve(s) of the selected profile(s)", n);
            bool only = true; for (auto& s : app.sel()) only &= s.kind == PK::Profile;
            if (only) { app.clearSelection(); app.afterModelChange(); return; }
        }
    }
    json bodies = json::array(), sketches = json::array(), constructs = json::array();
    std::vector<int> featureDeletes;
    const ModelState& st = app.doc().state();
    std::set<int> seen;
    for (auto& s : app.sel()) {
        if ((s.kind == PK::Body || s.kind == PK::Face || s.kind == PK::Edge) && !seen.count(s.owner)) {
            seen.insert(s.owner);
            if (st.body(s.owner)) bodies.push_back(s.owner);
            else for (auto& f : st.forms) if (f.id == s.owner) featureDeletes.push_back(f.fid);
        }
        if (s.kind == PK::Sketch) featureDeletes.push_back(s.owner);
        if ((s.kind == PK::CPlane || s.kind == PK::CAxis || s.kind == PK::CPoint) && s.owner >= 0) if (const Construct* c = st.construct(s.owner)) featureDeletes.push_back(c->fid);
        if (s.kind == PK::Canvas) for (auto& c : st.canvases) if (c.id == s.owner) featureDeletes.push_back(c.fid);
    }
    for (int fid : featureDeletes) app.doc().removeFeature(fid);
    if (!bodies.empty()) app.addFeature("delete", app.doc().uniqueName("Delete"), {{"bodies", bodies}});
    if (bodies.empty() && featureDeletes.empty()) { Log::info("Nothing selected to delete"); return; }
    app.clearSelection(); app.afterModelChange();
}

void deriveFromOtherTab(App& app) {
    int src = -1;
    for (size_t i = 0; i < app.tabs.size(); i++) if ((int)i != app.active) { src = (int)i; break; }
    if (src < 0) { Log::warn("Derive: open another design in a tab first"); return; }
    auto& other = *app.tabs[src]->doc;
    int n = 0;
    for (auto& b : other.state().bodies) {
        if (!b.visible || b.shape.IsNull()) continue;
        std::string key = app.doc().addBlob("shape", io::shapeToBlob(b.shape));
        app.addFeature("import", other.name + " / " + b.name, {{"blob", key}, {"name", b.name}, {"fmt", "derive"}, {"split", false}});
        n++;
    }
    Log::info("Derived %d body(ies) from %s", n, other.name.c_str());
}

} // namespace c4d
