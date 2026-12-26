// 4D CASE — model state produced by replaying the feature timeline.
// A ModelState is cheap to copy: shapes are ref-counted handles and display
// meshes are shared_ptr, so every timeline step keeps its own snapshot.
#pragma once
#include <string>
#include <vector>
#include <memory>
#include <map>
#include "core/Settings.h"
#include "kernel/Sketch.h"
#include "kernel/Form.h"
#include <TopoDS_Shape.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <gp_Ax1.hxx>
#include <cstdint>

namespace c4d {

// display tessellation of one body (also the geometry of imported mesh bodies)
// groups are a tree written as a path: "Drivetrain/Engine" is the component Engine in the assembly Drivetrain
bool groupHas(const std::string& path, const std::string& pattern);   // the pattern (name, part of the path, wildcards) names this group or one above it
std::string groupLeaf(const std::string& path);
std::string groupParent(const std::string& path);

struct MeshData {
    std::vector<float> pos, nrm;          // xyz per vertex
    std::vector<uint32_t> idx;            // triangles
    std::vector<int> triFace;             // face index (1-based) per triangle
    std::vector<std::vector<float>> edges;// polyline per edge (index = edgeIdx-1), xyz...
    std::vector<float> verts;             // xyz per topological vertex (index = vIdx-1)
    float bbMin[3] = {0, 0, 0}, bbMax[3] = {0, 0, 0};
    int nFaces = 0;
    uint64_t gpuStamp = 0;                // renderer cache key
    std::vector<float> flow;              // flow lines: trimmed isoparm segments, xyz xyz per segment
    std::shared_ptr<MeshData> fine;       // smoothed copy for the display of an imported mesh (io::shown)
    double fineDeg = -1;
    float flowSpacing = -1;               // spacing the flow lines were built for (-1 = not built)
};

struct TopoMaps {
    TopTools_IndexedMapOfShape faces, edges, verts;
};

struct Body {
    int id = 0;
    std::string name;
    std::string born;                    // name given by its own step, kept when the user renames the body
    TopoDS_Shape shape;                   // empty for pure mesh bodies
    bool visible = true;
    bool surface = false;                 // open shell / surface body
    bool meshOnly = false;                // imported STL/OBJ triangles
    int ownerFeature = -1;
    std::shared_ptr<MeshData> mesh;       // display cache (or the mesh itself)
    std::shared_ptr<TopoMaps> maps;       // lazily built topology index
    const TopoMaps& topo() const;
};

struct SketchObj {
    int fid = -1;
    std::string name;
    gp_Ax3 plane;
    SketchData data;
    bool visible = true;
    std::vector<TopoDS_Face> profiles;
    std::shared_ptr<std::vector<std::shared_ptr<MeshData>>> profMesh;
};

enum class CType { Plane, Axis, Point };
struct Construct {
    int id = 0;                           // < 0 : origin items
    int fid = -1;
    CType type = CType::Plane;
    gp_Ax3 ax;                            // plane / axis frame (axis = Direction())
    std::string name;
    bool visible = true;
    double size = 60;                     // display half-size
};

struct CanvasObj {
    int id = 0, fid = -1;
    std::string name, blob;               // blob key of the image bytes
    gp_Ax3 plane;
    double x = 0, y = 0, w = 100, h = 100, rot = 0;
    bool flipX = false, flipY = false, visible = true;
    float alpha = 0.6f;
};

struct FormObj {
    int id = 0, fid = -1;
    std::string name;
    FormCage cage;
    bool visible = true;
    int display = 2;                      // smooth preview: 1 cage, 2 smooth + cage, 3 smooth
    std::shared_ptr<MeshData> mesh;       // display mesh
    int meshDisp = 0;                     // display level the mesh was built for
};

struct BodyProps { Col color{0, 0, 0, 0}; std::string material = "Steel"; float opacity = 1.f; std::string group, name; };   // group: browser folder; name: user name

struct ModelState {
    std::vector<Body> bodies;
    std::vector<SketchObj> sketches;
    std::vector<Construct> constructs;
    std::vector<CanvasObj> canvases;
    std::vector<FormObj> forms;
    int bodyCounter = 0;                  // for Body1, Body2 ... names
    int sketchCounter = 0;

    Body* body(int id) { for (auto& b : bodies) if (b.id == id) return &b; return nullptr; }
    const Body* body(int id) const { for (auto& b : bodies) if (b.id == id) return &b; return nullptr; }
    // body by name: the name shown now counts first, then the one its own step gave it (renamed after a part had used it). The last one wins
    const Body* named(const std::string& n) const { const Body* r = nullptr; for (auto& b : bodies) if (b.name == n) r = &b; if (!r) for (auto& b : bodies) if (!b.born.empty() && b.born == n) r = &b; return r; }
    SketchObj* sketch(int fid) { for (auto& s : sketches) if (s.fid == fid) return &s; return nullptr; }
    const SketchObj* sketch(int fid) const { for (auto& s : sketches) if (s.fid == fid) return &s; return nullptr; }
    Construct* construct(int id) { for (auto& c : constructs) if (c.id == id) return &c; return nullptr; }
    const Construct* construct(int id) const { for (auto& c : constructs) if (c.id == id) return &c; return nullptr; }
    FormObj* form(int id) { for (auto& f : forms) if (f.id == id) return &f; return nullptr; }
    CanvasObj* canvas(int id) { for (auto& c : canvases) if (c.id == id) return &c; return nullptr; }
    void removeBody(int id);
    static ModelState origin(bool frontUpZ = false);   // frontUpZ: XZ plane faces -Y so its sketch Y is +Z (Z-up designs)
};

// ---------------------------------------------------------------- selection
enum class PK { None = 0, Face, Edge, Vertex, Body, SkEnt, SkPt, Profile, CPlane, CAxis, CPoint, FormVert, FormEdge, FormFace, Canvas, SkDim, Sketch };
const char* pkName(PK k);

struct Sel {
    PK kind = PK::None;
    int owner = -1;     // body id | sketch fid | construct id | form id | canvas id
    int sub = -1;       // face/edge/vertex index (1-based) | sketch ent/pt/con id | profile index | form element
    bool operator==(const Sel& o) const { return kind == o.kind && owner == o.owner && sub == o.sub; }
    bool operator<(const Sel& o) const { return kind != o.kind ? kind < o.kind : owner != o.owner ? owner < o.owner : sub < o.sub; }
    bool valid() const { return kind != PK::None; }
};

// persistent reference to a sub-shape, re-resolved after upstream edits by
// index first, then by geometric signature (centre point + direction)
struct GeomRef {
    PK kind = PK::None;
    int body = -1, index = -1;
    double sig[6] = {0, 0, 0, 0, 0, 0};
    json toJson() const;
    static GeomRef fromJson(const json& j);
    static GeomRef make(const ModelState& st, const Sel& s);
    TopoDS_Shape resolve(const ModelState& st, int* outIndex = nullptr) const;
};

bool shapeSignature(const TopoDS_Shape& s, double sig[6]);
TopoDS_Shape subShape(const Body& b, PK kind, int index);

} // namespace c4d
