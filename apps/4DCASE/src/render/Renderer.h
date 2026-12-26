// 4D CASE — OpenGL 3.3 scene renderer: shaded bodies, edges, sketches,
// construction geometry, canvases, analysis modes and an ID buffer for
// picking (click, window and freeform selection).
#pragma once
#include "render/SectionColours.h"
#include <vector>
#include <set>
#include <map>
#include <memory>
#include <unordered_map>
#include <string>
#include "render/Camera.h"
#include "kernel/Model.h"

namespace c4d {

class Document;

enum PickMask : unsigned {
    PM_Face = 1 << 0, PM_Edge = 1 << 1, PM_Vertex = 1 << 2, PM_Body = 1 << 3, PM_SkEnt = 1 << 4, PM_SkPt = 1 << 5,
    PM_Profile = 1 << 6, PM_CPlane = 1 << 7, PM_CAxis = 1 << 8, PM_CPoint = 1 << 9, PM_FormVert = 1 << 10,
    PM_FormEdge = 1 << 11, PM_FormFace = 1 << 12, PM_Canvas = 1 << 13,
    PM_Model = PM_Face | PM_Edge | PM_Vertex | PM_CPlane | PM_CAxis | PM_CPoint,
    PM_All = 0xFFFFFFFF
};

struct OverlayLine { V3 a, b; Col c; float w = 2; bool dashed = false; };
struct OverlayPoint { V3 p; Col c; float size = 8; };

struct DrawCtx {
    const std::set<Sel>* selection = nullptr;
    Sel hover;
    unsigned pickMask = PM_Model;
    int activeSketch = -1;           // fid being edited (sketch mode)
    bool showProfiles = false;       // profile fills selectable
    char upAxis = 'Z';               // design orientation: the ground grid is perpendicular to this axis
    int formEdit = -1;               // form id in edit mode
    int analysis = 0;                // 0 none, 1 zebra, 2 curvature, 3 draft, 4 isocurve
    V3 pullDir{0, 0, 1};
    bool clip = false; double clipPlane[4] = {0, 0, 1, 0};
    const ModelState* preview = nullptr;   // tool preview (drawn translucent)
    std::vector<OverlayLine> lines;
    std::vector<OverlayPoint> points;
    const Document* doc = nullptr;   // for blobs / body colours
    std::set<int> hiddenBodies;      // e.g. bodies being replaced by preview
    std::set<int> tint;              // bodies highlighted as changed by a tool preview
    const std::map<int, M4>* poses = nullptr;                              // body id -> display transform (assembly motion)
    int cutStyle = -1;               // cut faces of this picture: -1 = as in the settings
    std::set<int> whole;             // bodies that the section plane does not cut
    std::map<int, Col> recolor;      // body id -> colour of this picture only
    std::map<int, float> fade;       // body id -> opacity of this picture only
    const std::map<int, std::shared_ptr<MeshData>>* meshes = nullptr;     // body id -> replaced mesh (running belts)
    float canvasFade = 1.f;          // multiplies every canvas alpha (canvas.fade: films hide canvases gradually)
    bool pickPass = true;            // draw the ID buffer this frame (off while nothing can pick: saves a second scene pass)
};

using RegionStats = std::map<Sel, std::pair<int, int>>;

class Renderer {
public:
    bool init();
    void shutdown();
    void resize(int w, int h);
    int width() const { return W; }
    int height() const { return H; }
    unsigned colorTexture() const { return resolveTex; }

    void render(const ModelState& st, const Camera& cam, const DrawCtx& ctx);
    // picking (uses the ID buffer rendered with the last render())
    Sel pickAt(int x, int y, V3* world = nullptr, int radius = 4);
    // window selection: fully=true keeps items entirely inside, else crossing
    // region picks see only what is visible. stats (optional): per picked item, pixels inside / outside the region
    std::set<Sel> pickRect(int x0, int y0, int x1, int y1, bool fully, RegionStats* stats = nullptr);
    std::set<Sel> pickLasso(const std::vector<float>& xy, bool fully, RegionStats* stats = nullptr);
    bool depthAt(int x, int y, V3& world);
    bool readPixels(std::vector<unsigned char>& rgba);    // screenshot of color buffer
    void collectGarbage();

private:
    int W = 0, H = 0;
    unsigned msFbo = 0, msColor = 0, msDepth = 0;
    unsigned resolveFbo = 0, resolveTex = 0;
    unsigned pickFbo = 0, pickTex = 0, pickDepth = 0;
    unsigned edFbo = 0, edTex = 0;      // exact surface depth, read when edges are drawn (hidden edges)
    bool edgeDepth = false;
    unsigned progMesh = 0, progLine = 0, progDLine = 0, progPoint = 0, progBg = 0, progTex = 0, progTri = 0;
    unsigned dynVao = 0, dynVbo = 0, quadVao = 0, quadVbo = 0, emptyVao = 0;
    unsigned stateTex = 0, stateBuf = 0;
    M4 lastVP; Camera lastCam;
    const M4* model = nullptr;          // display transform of the body being drawn (assembly pose)
    bool uncut = false;              // the body being drawn is left whole by the section plane
    struct CutLines { std::weak_ptr<MeshData> src; uint64_t stamp = 0; size_t n = 0; double pl[4] = {0, 0, 0, 0}; std::vector<float> seg, join; };   // outline, and the short pieces that close it
    const CutLines& cutLines(const std::shared_ptr<MeshData>& m, const double pl[4]);
    void drawCap(const std::shared_ptr<MeshData>& m, const Col& col, const DrawCtx& ctx, const std::string& name);   // cut solids show a closed face, plain or hatched (Settings::cutStyle)
    unsigned progCap = 0; section::Scheme capScheme; int capTone = 0;       // the 4D CASE colours of cut faces
    void setView(unsigned p);
    struct Range { unsigned base, count; PK kind; int owner; int first; };
    std::vector<Range> pickRanges;
    unsigned nextId = 1;
    unsigned allocIds(unsigned n, PK kind, int owner, int first);
    Sel decode(unsigned id) const;

    struct GpuMesh {
        std::weak_ptr<MeshData> src;
        unsigned vao = 0, vbo = 0, ibo = 0, evao = 0, evbo = 0;
        int nIdx = 0, nEdgeVerts = 0;
        std::vector<float> vertPts;
        unsigned fvao = 0, fvbo = 0; int nFlowVerts = 0; float flowSp = -1;   // flow lines, uploaded when built
    };
    std::unordered_map<const MeshData*, GpuMesh> meshes;
    GpuMesh* gpu(const std::shared_ptr<MeshData>& m);
    std::map<std::string, unsigned> textures;
    unsigned texture(const Document* d, const std::string& blob, int* w = nullptr, int* h = nullptr);

    struct DV { float x, y, z, r, g, b, a, id; };
    void drawDyn(const std::vector<DV>& v, unsigned mode, float width, bool pick, const DrawCtx& ctx, bool depthTest = true);
    void drawScene(const ModelState& st, const Camera& cam, const DrawCtx& ctx, bool pick, bool previewPass);
    void drawEdgeDepth(const ModelState& st, const DrawCtx& ctx);
    void drawFlow(const std::shared_ptr<MeshData>& m, float alpha, const DrawCtx& ctx);
    void drawMesh(const std::shared_ptr<MeshData>& m, const Col& col, float alpha, const std::vector<unsigned char>& faceState,
                  const std::vector<unsigned char>& edgeState, unsigned faceBase, unsigned edgeBase, bool pick, const DrawCtx& ctx, bool edges, int bodyState);
    void uploadState(const std::vector<unsigned char>& s);
    void setCommon(unsigned prog, const DrawCtx& ctx);
};

} // namespace c4d
