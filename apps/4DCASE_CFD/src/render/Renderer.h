// 4D CASE CFD - OpenGL 3.3 renderer: shaded meshes with optional scalar colour map, lines, gradient background,
// all drawn into an off-screen multisampled framebuffer shown as an image in the Viewport panel.
#pragma once
#include "../geom/TriMesh.h"
#include "Camera.h"
#include <string>
#include <vector>
#include <cstdint>

// index into the ParaView-like preset list (Renderer.cpp); the first four keep their old numbers
enum class ColorMap : int { CoolWarm = 0, Jet = 1, Viridis = 2, Gray = 3 };
int colorMapCount();
const char* colorMapName(ColorMap c);
V3 colorMapSample(ColorMap c, float t);   // t in 0..1

struct GpuMesh {
    unsigned vao = 0, vbo = 0, ebo = 0;
    int indexCount = 0;
    bool hasScalar = false;
    std::vector<std::pair<int, int>> ranges;  // per region: first index, count
    std::vector<uint32_t> vertexOf;           // drawn vertex -> input vertex, when sharp edges split vertices
    Box3 bounds;
    void release();
};

struct LineVert { V3 p; uint32_t rgba; };

struct GpuLines {
    unsigned vao = 0, vbo = 0;
    int count = 0;
    void release();
};

struct DrawStyle {
    V3 color{0.62f, 0.64f, 0.68f};
    float alpha = 1;
    bool scalar = false;
    float lo = 0, hi = 1;
    ColorMap map = ColorMap::CoolWarm;
    bool lighting = true;
    bool twoSided = true;
    bool depthWrite = true;
    float bands = 0;          // >0: banded contour look (number of bands)
    M4 model;
    std::vector<bool> regionVisible;  // empty = all
    V3 highlight{0, 0, 0};            // added to the colour (selection)
    bool depthOnly = false;           // fill the depth buffer only (hidden-line wireframe)
};

class Renderer {
public:
    bool init(std::string& err);
    void shutdown();

    // geometry upload. scalars optional (one per vertex)
    void upload(GpuMesh& g, const std::vector<V3>& pts, const std::vector<uint32_t>& tris,
                const std::vector<float>* scalars = nullptr, const std::vector<uint16_t>* triRegion = nullptr, int nRegions = 0);
    void updateScalars(GpuMesh& g, const std::vector<float>& scalars);
    // sharp edges: faces meeting at more than this angle (deg) are not smoothed together; 0 = smooth everything
    void setCrease(float deg) { creaseDeg_ = deg; }
    float crease() const { return creaseDeg_; }

    // frame
    void begin(int w, int h, const Camera& cam);   // binds the off-screen target, clears with gradient
    void drawMesh(const GpuMesh& g, const DrawStyle& s);
    void drawLines(const std::vector<LineVert>& lines, float width = 1.f, bool depthTest = true);
    void uploadLines(GpuLines& g, const std::vector<LineVert>& lines);
    void drawLines(const GpuLines& g, float width = 1.f);
    void drawTriangles(const std::vector<LineVert>& tris, bool depthTest = true, bool depthWrite = false);  // flat coloured tris (BC faces)
    unsigned end();                                  // resolves MSAA, returns the colour texture
    bool readPixels(int w, int h, std::vector<unsigned char>& rgba);  // after end()

    const M4& viewProj() const { return vp_; }
    const M4& view() const { return view_; }
    int width() const { return w_; }
    int height() const { return h_; }
    // project world point to pixel coordinates in the target (y down). false if behind.
    bool project(const V3& p, float& x, float& y) const;

    // one colour for every line drawn until clearLineTint() (a < 0: the per-vertex colours)
    void setLineTint(float r, float g, float b, float a) { tint_[0] = r; tint_[1] = g; tint_[2] = b; tint_[3] = a; }
    void clearLineTint() { tint_[3] = -1; }

    V3 bgTop{0.227f, 0.239f, 0.263f}, bgBottom{0.137f, 0.145f, 0.161f};

private:
    float creaseDeg_ = 40.f;
    unsigned progMesh_ = 0, progLine_ = 0, progBg_ = 0;
    unsigned mapTex_ = 0;
    unsigned fboMs_ = 0, rbColorMs_ = 0, rbDepthMs_ = 0, fbo_ = 0, tex_ = 0, rbDepth_ = 0;
    unsigned lineVao_ = 0, lineVbo_ = 0, bgVao_ = 0;
    int w_ = 0, h_ = 0, samples_ = 4;
    float tint_[4] = {0, 0, 0, -1};
    M4 view_, proj_, vp_;
    V3 eye_;
    bool ortho_ = true;
    void ensureTargets(int w, int h);
};

uint32_t rgba8(float r, float g, float b, float a = 1);
