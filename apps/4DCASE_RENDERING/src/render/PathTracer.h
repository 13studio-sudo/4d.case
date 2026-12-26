// GPU path tracer: owns the scene buffers (BVH, triangles, materials, lights, textures) and renders
// progressively into render targets (viewport, offline stills / video frames, material balls).
#pragma once
#include "render/GLUtil.h"
#include "scene/Scene.h"
#include <atomic>
#include <map>
#include <string>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

namespace cr {

struct GLayer;

struct RenderTarget {
    int w = 0, h = 0;
    GLuint accum = 0, albedo = 0, normal = 0, ids = 0, denoised = 0, display = 0;
    int spp = 0;                 // samples accumulated
    bool hasDenoised = false;
    int denoisedAtSpp = 0;
    float denoiseBlend = 0.f;
    void create(int w, int h);
    void destroy();
    void reset() { spp = 0; hasDenoised = false; denoisedAtSpp = 0; denoiseBlend = 0.f; }
};

struct CameraParams {
    glm::vec3 pos, right, up, fwd;
    float tanW = 0.5f, tanH = 0.3f, lensRadius = 0.f, focusDist = 4.f;
    static CameraParams from(const Camera& c, float aspect);
};

struct PickResult {
    int kind = 0;            // 0 nothing, 1 vehicle, 2 floor, 3 light / board
    int id = -1;             // part index, or 0x10000 + light buffer index
    glm::vec3 modelPos{0}, modelNormal{0, 1, 0}, worldPos{0};
    float t = 0;
};

struct TraceStats {
    double lastTraceMs = 0;      // GPU time of the last trace call
    double raysPerSec = 0;       // primary-sample estimate x average path length (rough)
    size_t triangles = 0;
    double bvhBuildMs = 0;
};

class PathTracer {
public:
    bool init(const std::string& shaderDir, std::string& err);
    void shutdown();
    // Uploads whatever changed. Returns true when accumulated images are no longer valid.
    bool sync(Scene& scene);
    bool busy() const { return buildRunning_.load(); }      // BVH being rebuilt in the background
    bool hasGeometry() const { return triCount_ > 0; }
    const std::string& failure() const { return failure_; }   // why the current model is not shown ("" = it is)
    std::string takeWarning() { std::string w; w.swap(warning_); return w; }   // e.g. the model is too large for the graphics card
    // Adds `samples` passes to the target (rows [y0, y1) only when y1 > y0).
    void trace(RenderTarget& t, const Scene& s, const CameraParams& cam, int samples, int y0 = 0, int y1 = 0);
    void tonemap(RenderTarget& t, const RenderSettings& rs, int selectedId, int previewFilter = 0);
    // Material ball preview (returns the texture to show; renders synchronously).
    GLuint renderPreview(Material& m, int size = 112, int spp = 48);
    int bounceOverride = -1;   // >= 0: limit bounces (fast interactive preview)
    int bufferIndexOfLight(int sceneIdx) const { for (size_t i = 0; i < lightOrder_.size(); ++i) if (lightOrder_[i] == sceneIdx) return (int)i; return -1; }
    int lightIndexFromBuffer(int bufferIdx) const { return bufferIdx >= 0 && bufferIdx < (int)lightOrder_.size() ? lightOrder_[bufferIdx] : -1; }
    int readId(RenderTarget& t, int x, int y);
    // one ray through pixel (px, py) of a w x h image: what is there, where, which way it faces
    bool pick(const Scene& s, const CameraParams& cam, int w, int h, int px, int py, PickResult& out);
    float imageAspect(const std::string& path);
    const TraceStats& stats() const { return stats_; }
    std::string lastError;

private:
    struct BuildResult {
        std::vector<glm::vec4> nodes;   // 4 per node
        std::vector<glm::vec4> verts;   // 3 per triangle (v0, e1, e2)
        std::vector<glm::uvec4> tris;   // 2 per triangle
        std::vector<glm::vec4> parts;   // 5 per part: centre + radius of round parts, axis, three rows that lead from the pose back to the rest place
        size_t triCount = 0;
        int setRoot = -1;               // first node / primitive of the studio scenery
        uint32_t setFirstTri = 0;
        std::shared_ptr<const SetMesh> set;
        double ms = 0;
        uint64_t version = 0;
    };
    struct PartTree {                   // one part at rest
        uint64_t key = 0, geom = 0; bool single = false;
        std::vector<glm::vec4> nodes, verts; std::vector<glm::uvec4> tris;
        glm::vec3 lo{0}, hi{0}; glm::vec4 round{0}, axis{0};
    };
    std::map<int, std::shared_ptr<PartTree>> trees_;
    static void makeTree(const Part& p, PartTree& o);
    void startBuild(const Scene& s, uint64_t version);
    void uploadMaterials(Scene& s);
    glm::ivec4 pushLayers(std::vector<GLayer>& out, std::vector<MaterialLayer>& v);
    void makeGlow(RenderTarget& t);
    void uploadLights(Scene& s);
    void uploadEnv(Scene& s);
    void uploadDecals(Scene& s);
    int textureLayer(const std::string& path);
    void bindCommon();
    void fillFrame(const Scene& s, const CameraParams& cam, RenderTarget& t, int sampleIdx, bool preview);

    GLuint ptProg_ = 0, tmProg_ = 0, glowProg_ = 0;
    GLuint partBuf_ = 0, layerBuf_ = 0, previewLayerBuf_ = 0;
    std::vector<GLuint> glowDown_, glowUp_;
    int glowW_ = 0, glowH_ = 0;
    GLuint nodeBuf_ = 0, vertBuf_ = 0, triBuf_ = 0, matBuf_ = 0, lightBuf_ = 0, frameUbo_ = 0;
    GLuint previewMatBuf_ = 0, previewLightBuf_ = 0;
    GLuint texArray_ = 0, envTex_ = 0, dummyEnv_ = 0;
    GLuint timer_[2] = {0, 0};
    int timerIdx_ = 0;
    bool timerPending_[2] = {false, false};
    int texLayers_ = 0, texCapacity_ = 0;
    std::unordered_map<std::string, int> texCache_;
    GLuint decalTex_ = 0, decalBuf_ = 0, pickBuf_ = 0;
    int numDecals_ = 0;
    std::vector<std::string> decalImages_;
    std::unordered_map<std::string, float> decalAspect_;
    uint64_t decalSeen_ = 0, decalXformSeen_ = 0;
    size_t triCount_ = 0;
    std::string warning_, failure_;
    int setRoot_ = -1, setMat_ = 0;
    uint32_t setFirstTri_ = 0;
    std::shared_ptr<const SetMesh> setBuilt_;
    int numLights_ = 0, numEmitters_ = 0;
    int floorMat_ = 0;
    std::vector<int> lightOrder_;
    uint64_t geomSeen_ = 0, xformSeen_ = 0, matSeen_ = 0, lightSeen_ = 0, envSeen_ = 0, camSeen_ = 0;
    uint64_t buildVersion_ = 0;
    std::string envPathLoaded_;
    bool hasHdri_ = false;
    glm::mat4 modelXformSeen_{0.f};
    RenderTarget preview_;
    TraceStats stats_;
    unsigned frameSeed_ = 1;

    std::thread buildThread_;
    std::atomic<bool> buildRunning_{false};
    std::mutex buildMu_;
    std::unique_ptr<BuildResult> buildDone_;
};

} // namespace cr
