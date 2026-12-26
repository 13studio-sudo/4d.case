#include "render/PathTracer.h"
#include "util/Utf8.h"
#include "tiny_bvh.h"
#include "stb_image.h"

#include <atomic>
#include <glm/gtc/type_ptr.hpp>
#include <chrono>
#include <cstring>
#include <algorithm>
#include <functional>

namespace cr {

// ------------------------------------------------------------------ GPU structs (std430 / std140)
struct GMat {
    glm::vec4 base, p0, p1, flake, emis, trans, p2, pat;
    glm::ivec4 tex, kind, lay;
};
struct GLight { glm::vec4 c, u, v, L, n, x; };
struct GLayer { glm::vec4 a, b, c, d, e; glm::ivec4 t; };
struct FrameUBO {
    glm::mat4 modelToWorld, worldToModel;
    glm::vec4 camPos, camRight, camUp, camFwd;
    glm::vec4 envTop, envHorizon, envBottom, envHdr, floorP;
    glm::ivec4 counts, frame, tile;
    glm::vec4 misc;
    glm::vec4 bg;      // camera background colour, mode (0 gradient, 1 colour, 2 HDRI)
    glm::ivec4 decalInfo;
    glm::vec4 air;
};
struct GDecal { glm::vec4 c, u, v, n, p, tint; };
static_assert(sizeof(GMat) == 176, "GMat layout");
static_assert(sizeof(FrameUBO) == 128 + 16 * 9 + 48 + 64, "Frame layout");

static constexpr int kTexSize = 1024;

// ------------------------------------------------------------------ render target
void RenderTarget::create(int nw, int nh) {
    destroy();
    w = std::max(nw, 1); h = std::max(nh, 1);
    accum = makeTex2D(GL_RGBA32F, w, h, GL_NEAREST);
    albedo = makeTex2D(GL_RGBA32F, w, h, GL_NEAREST);
    normal = makeTex2D(GL_RGBA32F, w, h, GL_NEAREST);
    ids = makeTex2D(GL_R32I, w, h, GL_NEAREST);
    denoised = makeTex2D(GL_RGBA32F, w, h, GL_NEAREST);
    display = makeTex2D(GL_RGBA8, w, h, GL_LINEAR);
    reset();
}
void RenderTarget::destroy() {
    GLuint t[] = {accum, albedo, normal, ids, denoised, display};
    for (GLuint x : t) if (x) glDeleteTextures(1, &x);
    accum = albedo = normal = ids = denoised = display = 0;
    w = h = 0;
}

CameraParams CameraParams::from(const Camera& c, float aspect) {
    CameraParams p;
    p.pos = c.position();
    p.fwd = c.forward();
    glm::vec3 up = std::abs(c.pitch) > 89.5f ? glm::vec3(0, 0, -1) : glm::vec3(0, 1, 0);
    p.right = glm::normalize(glm::cross(p.fwd, up));
    p.up = glm::cross(p.right, p.fwd);
    float vf = c.vfov(aspect);
    p.tanH = std::tan(vf * 0.5f);
    p.tanW = p.tanH * aspect;
    p.focusDist = c.focusDist;
    p.lensRadius = c.dof ? (c.focalLength * 0.001f) / (2.f * std::max(c.fStop, 0.5f)) : 0.f;
    return p;
}

// ------------------------------------------------------------------ helpers
static uint32_t packOct(glm::vec3 n) {
    n /= (std::abs(n.x) + std::abs(n.y) + std::abs(n.z) + 1e-20f);
    glm::vec2 e(n.x, n.y);
    if (n.z < 0) e = (1.f - glm::abs(glm::vec2(n.y, n.x))) * glm::vec2(n.x >= 0 ? 1.f : -1.f, n.y >= 0 ? 1.f : -1.f);
    e = glm::clamp(e * 0.5f + 0.5f, 0.f, 1.f);
    return (uint32_t)std::lround(e.x * 65535.f) | ((uint32_t)std::lround(e.y * 65535.f) << 16);
}
static uint32_t packHalf2(glm::vec2 v) {
    auto h = [](float f) -> uint32_t {
        uint32_t x; std::memcpy(&x, &f, 4);
        uint32_t sign = (x >> 16) & 0x8000, mant = x & 0x7fffff;
        int exp = (int)((x >> 23) & 0xff) - 127 + 15;
        if (exp <= 0) return sign;
        if (exp >= 31) return sign | 0x7c00;
        return sign | (uint32_t)(exp << 10) | (mant >> 13);
    };
    return h(v.x) | (h(v.y) << 16);
}

static GMat toGpu(const Material& m) {
    GMat g{};
    g.base = glm::vec4(m.baseColor, m.opacity);
    g.p0 = glm::vec4(m.metallic, m.roughness, m.ior, m.transmission);
    g.p1 = glm::vec4(m.clearcoat, m.clearcoatRoughness, m.flakeAmount, m.flakeScale);
    g.flake = glm::vec4(m.flakeColor, m.flakeRoughness);
    g.emis = glm::vec4(m.emission * m.emissionStrength, m.flakeSpread);
    g.trans = glm::vec4(m.transColor, m.thinWalled ? 1.f : 0.f);
    g.p2 = glm::vec4(m.specular, m.texScale, (float)m.mapping, m.normalStrength);
    g.pat = glm::vec4(m.patternColor, m.pattern);
    g.tex = glm::ivec4(m.texBaseId, m.texRoughId, m.texNormalId, m.texMetalId);
    g.kind = glm::ivec4((int)m.kind, 0, 0, 0);
    return g;
}

static void ssbo(GLuint& buf, const void* data, size_t bytes) {
    if (!buf) glGenBuffers(1, &buf);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, buf);
    glBufferData(GL_SHADER_STORAGE_BUFFER, std::max<size_t>(bytes, 64), data, GL_STATIC_DRAW);
}

// ------------------------------------------------------------------ init
bool PathTracer::init(const std::string& dir, std::string& err) {
    ptProg_ = compileCompute(dir + "/pathtrace.comp", err);
    if (!ptProg_) return false;
    tmProg_ = compileCompute(dir + "/tonemap.comp", err);
    if (!tmProg_) return false;
    glowProg_ = compileCompute(dir + "/glow.comp", err);
    if (!glowProg_) return false;
    glGenBuffers(1, &frameUbo_);
    glBindBuffer(GL_UNIFORM_BUFFER, frameUbo_);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(FrameUBO), nullptr, GL_DYNAMIC_DRAW);
    glGenQueries(2, timer_);
    {
        glm::vec4 z[8]{};
        ssbo(pickBuf_, z, sizeof(z));
        ssbo(decalBuf_, z, sizeof(z));
        ssbo(layerBuf_, z, sizeof(z)); ssbo(partBuf_, z, 80); ssbo(previewLayerBuf_, z, sizeof(z));
        glGenTextures(1, &decalTex_);
        glBindTexture(GL_TEXTURE_2D_ARRAY, decalTex_);
        glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, 4, 4, 1);
        std::vector<uint32_t> clear(16, 0u);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, 4, 4, 1, GL_RGBA, GL_UNSIGNED_BYTE, clear.data());
    }
    // empty geometry buffers so binding is always valid
    glm::vec4 zero[4]{};
    ssbo(nodeBuf_, zero, sizeof(zero)); ssbo(vertBuf_, zero, sizeof(zero)); ssbo(triBuf_, zero, sizeof(zero));
    ssbo(matBuf_, zero, sizeof(zero)); ssbo(lightBuf_, zero, sizeof(zero));
    // texture array with one white layer
    glGenTextures(1, &texArray_);
    glBindTexture(GL_TEXTURE_2D_ARRAY, texArray_);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, 4, 4, 1);
    std::vector<uint32_t> white(16, 0xffffffffu);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, 4, 4, 1, GL_RGBA, GL_UNSIGNED_BYTE, white.data());
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    float black[4] = {0, 0, 0, 0};
    glGenTextures(1, &dummyEnv_);
    glBindTexture(GL_TEXTURE_2D, dummyEnv_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 1, 1, 0, GL_RGBA, GL_FLOAT, black);

    // preview studio: a key softbox, a rim strip and a fill
    {
        std::vector<GLight> L;
        auto add = [&](float az, float el, float dist, float w, float h, float I) {
            StudioLight s; s.azimuth = az; s.elevation = el; s.distance = dist; s.width = w; s.height = h; s.target = glm::vec3(0, 1, 0);
            s.updateXform();
            glm::vec3 X = glm::vec3(s.xform[0]), Y = glm::vec3(s.xform[1]), Z = glm::vec3(s.xform[2]);
            GLight g{};
            g.c = glm::vec4(glm::vec3(s.xform[3]), 0.f);
            g.u = glm::vec4(X * (w * 0.5f), w * h);
            g.v = glm::vec4(Y * (h * 0.5f), 0.2f);
            g.L = glm::vec4(glm::vec3(I), 0.f);
            g.n = glm::vec4(-glm::normalize(Z), 1.f);
            g.x = glm::vec4(-1.f, -1.f, 0.35f, 0.f);
            L.push_back(g);
        };
        add(-35, 45, 4.5f, 4.f, 3.f, 3.5f);
        add(140, 25, 4.f, 1.f, 4.f, 6.f);
        add(70, 10, 5.f, 3.f, 2.f, 1.2f);
        float tot = 0; for (auto& g : L) tot += g.u.w * g.L.x;
        float acc = 0; for (auto& g : L) { acc += g.u.w * g.L.x / tot; g.L.w = acc; }
        L.back().L.w = 1.f;
        ssbo(previewLightBuf_, L.data(), L.size() * sizeof(GLight));
    }
    return true;
}

void PathTracer::shutdown() {
    if (buildThread_.joinable()) buildThread_.join();
    preview_.destroy();
    GLuint bufs[] = {nodeBuf_, vertBuf_, triBuf_, matBuf_, lightBuf_, frameUbo_, previewMatBuf_, previewLightBuf_};
    for (GLuint b : bufs) if (b) glDeleteBuffers(1, &b);
    if (texArray_) glDeleteTextures(1, &texArray_);
    if (envTex_) glDeleteTextures(1, &envTex_);
    if (dummyEnv_) glDeleteTextures(1, &dummyEnv_);
    if (ptProg_) glDeleteProgram(ptProg_);
    if (tmProg_) glDeleteProgram(tmProg_);
    glDeleteQueries(2, timer_);
}

// ------------------------------------------------------------------ geometry (background BVH build)
static glm::vec3 unpackOct(uint32_t v) {
    glm::vec2 e = glm::vec2(v & 0xffffu, v >> 16) / 65535.f * 2.f - 1.f; glm::vec3 n(e.x, e.y, 1.f - std::abs(e.x) - std::abs(e.y));
    float t = std::max(-n.z, 0.f); n.x += n.x >= 0 ? -t : t; n.y += n.y >= 0 ? -t : t; return glm::normalize(n);
}

// a finished tree in the layout of the shader, put behind what is in nodes and verts already; links and numbers count from its own start
static void layTree(tinybvh::BVH_GPU& bvh, const std::vector<tinybvh::bvhvec4>& tv, std::vector<glm::vec4>& nodes, std::vector<glm::vec4>& verts) {
    const size_t nodeBase = nodes.size() / 4, vertBase = verts.size() / 3, tc = tv.size() / 3, nv = bvh.orderedVerts.count;
    if (tc < 4) {      // crumbs of a part (one to three triangles): one leaf written by hand. The tree of tinybvh is not reliable there and took the program down
        glm::vec3 lo(1e30f), hi(-1e30f);
        for (uint32_t t = 0; t < tc; ++t) for (int c = 0; c < 3; ++c) {
            const auto& v = tv[t * 3 + c]; const glm::vec3 q(v.x, v.y, v.z); lo = glm::min(lo, q); hi = glm::max(hi, q); glm::vec4 o(q, 0.f);
            if (c == 0) std::memcpy(&o.w, &t, 4); else if (c == 1) o.w = t + 1 == tc ? 1.f : 0.f;
            verts.push_back(o);
        }
        const uint32_t leaf = 0x80000000u; glm::vec4 n[4] = {glm::vec4(lo, 0.f), glm::vec4(hi, 0.f), glm::vec4(lo, 0.f), glm::vec4(hi, 0.f)};
        std::memcpy(&n[0].w, &leaf, 4); std::memcpy(&n[1].w, &leaf, 4); nodes.insert(nodes.end(), n, n + 4);
        return;
    }
    nodes.resize((nodeBase + bvh.usedNodes) * 4);
    std::memcpy(nodes.data() + nodeBase * 4, bvh.bvhNode, (size_t)bvh.usedNodes * 64);
    verts.resize(vertBase * 3 + nv);
    std::memcpy(verts.data() + vertBase * 3, bvh.orderedVerts.data, nv * 16);
    // tinybvh keeps the first triangle of a leaf in 24 bits, which loses everything above 16.7 million triangles. Here a leaf
    // takes 31 bits for it, and the last triangle of the leaf is marked in the vertex data (the shader reads up to the mark).
    for (size_t k = 0; k < nv / 3; ++k) verts[(vertBase + k) * 3 + 1].w = 0.f;
    {
        const auto* src = bvh.bvh.bvhNode;
        auto leafRef = [&](const auto& n) -> uint32_t {
            verts[(vertBase + (size_t)n.leftFirst + n.triCount - 1) * 3 + 1].w = 1.f;
            return 0x80000000u | (uint32_t)n.leftFirst;
        };
        auto child = [&](size_t gpu, int c) { return &nodes[(nodeBase + gpu) * 4 + c].w; };       // 0 left, 1 right
        if (src[0].isLeaf()) { uint32_t r = leafRef(src[0]); std::memcpy(child(0, 0), &r, 4); std::memcpy(child(0, 1), &r, 4); }
        else for (std::vector<std::pair<uint32_t, uint32_t>> todo{{0u, 0u}}; !todo.empty();) {      // both trees side by side
            auto [a, g] = todo.back(); todo.pop_back();
            const auto &c0 = src[src[a].leftFirst], &c1 = src[src[a].leftFirst + 1];
            const int swapped = tinybvh::tinybvh_halfarea(c0.aabbMax - c0.aabbMin) <= tinybvh::tinybvh_halfarea(c1.aabbMax - c1.aabbMin);   // as in ConvertFrom
            for (int c = 0; c < 2; ++c) {
                const uint32_t k = (uint32_t)src[a].leftFirst + (c ^ swapped);
                uint32_t r;
                if (src[k].isLeaf()) { r = leafRef(src[k]); std::memcpy(child(g, c), &r, 4); }
                else { std::memcpy(&r, child(g, c), 4); todo.push_back({k, r}); }
            }
        }
    }
    if (getenv("CR_CHECK_BVH")) {
        size_t bad = 0;
        for (size_t k = 0; k < nv / 3; ++k) {
            uint32_t pi; std::memcpy(&pi, &verts[(vertBase + k) * 3].w, 4);
            if (pi >= tc) { ++bad; continue; }
            glm::vec3 v0 = glm::vec3(verts[(vertBase + k) * 3]);
            tinybvh::bvhvec4 o = tv[pi * 3];
            if (glm::length(v0 - glm::vec3(o.x, o.y, o.z)) > 1e-6f) ++bad;
        }
        // every triangle must be reached exactly once and lie inside the box of its leaf
        size_t reached = 0, outside = 0;
        std::vector<bool> hit(nv / 3, false);
        if (!bvh.bvh.bvhNode[0].isLeaf()) for (std::vector<uint32_t> todo{0}; !todo.empty();) {
            const size_t g = nodeBase + todo.back(); todo.pop_back();
            for (int c = 0; c < 2; ++c) {
                uint32_t r; std::memcpy(&r, &nodes[g * 4 + c].w, 4);
                if (!(r & 0x80000000u)) { todo.push_back(r); continue; }
                const glm::vec3 lo = glm::vec3(nodes[g * 4 + c * 2]) - 1e-5f, hi = glm::vec3(nodes[g * 4 + c * 2 + 1]) + 1e-5f;
                for (size_t k = r & 0x7fffffffu;; ++k) {
                    if (k >= nv / 3 || hit[k]) { ++bad; break; }
                    hit[k] = true; ++reached;
                    const glm::vec3 v = glm::vec3(verts[(vertBase + k) * 3]);
                    if (glm::any(glm::lessThan(v, lo)) || glm::any(glm::greaterThan(v, hi))) ++outside;
                    if (verts[(vertBase + k) * 3 + 1].w > 0.5f) break;
                }
            }
        }
        fprintf(stderr, "BVH check: %zu ordered tris, %zu mismatched, tc %zu, reached %zu, outside %zu\n", nv / 3, bad, tc, reached, outside);
    }
}

// all of a part's shape in one number
static uint64_t shapeKey(const Part& p) {
    uint64_t h = 1469598103934665603ull;
    auto eat = [&](const void* d, size_t n) {
        const char* c = (const char*)d; uint64_t v;
        for (; n >= 8; n -= 8, c += 8) { std::memcpy(&v, c, 8); h = (h ^ v) * 0x9E3779B97F4A7C15ull; h ^= h >> 32; }
        v = n; std::memcpy((char*)&v + 1, c, std::min<size_t>(n, 7)); h = (h ^ v) * 0x9E3779B97F4A7C15ull; h ^= h >> 32;
    };
    eat(p.pos.data(), p.pos.size() * sizeof(p.pos[0])); eat(p.nrm.data(), p.nrm.size() * sizeof(glm::vec3)); eat(p.uv.data(), p.uv.size() * sizeof(glm::vec2)); eat(p.idx.data(), p.idx.size() * 4);
    return h;
}

// round parts (tyres): textures that follow the rings need the axle; plates: their thin direction. Both at rest.
static void findShape(const Part& p, glm::vec4& round, glm::vec4& axis) {
    round = axis = glm::vec4(0);
    glm::vec3 lo(1e30f), hi(-1e30f); for (auto& v : p.pos) { lo = glm::min(lo, v); hi = glm::max(hi, v); }
    glm::vec3 d = hi - lo; int ax = -1;
    for (int c = 0; c < 3; ++c) {
        float a = d[(c + 1) % 3], b = d[(c + 2) % 3];
        if (std::abs(a - b) < 0.04f * std::max(a, b) && d[c] < 1.3f * a && (ax < 0 || d[c] < d[ax])) ax = c;
    }
    if (ax >= 0) {                       // a square block has corners outside the circle
        float r = 0.515f * std::max(d[(ax + 1) % 3], d[(ax + 2) % 3]); glm::vec3 c = (lo + hi) * 0.5f;
        for (auto& w : p.pos) { glm::vec3 q = w - c; q[ax] = 0; if (glm::dot(q, q) > r * r) { ax = -1; break; } }
    }
    if (ax < 0) {                        // a plate: remember the thin direction, its edges show the layers
        int t = d.x < d.y ? (d.x < d.z ? 0 : 2) : (d.y < d.z ? 1 : 2);
        if (d[t] < 0.35f * std::min(d[(t + 1) % 3], d[(t + 2) % 3])) { axis[t] = 1.f; axis.w = 1.f; }
        return;
    }
    axis[ax] = 1.f; if (d[ax] < 0.35f * d[(ax + 1) % 3]) axis.w = 1.f;
    round = glm::vec4((lo + hi) * 0.5f, 0.5f * std::max(d[(ax + 1) % 3], d[(ax + 2) % 3]));
}

// tree of one part at rest: nodes and triangles in the layout of the shader, plus what the materials want to know
void PathTracer::makeTree(const Part& p, PartTree& o) {
    size_t tc = p.idx.size() / 3; bool hasUV = p.uv.size() == p.pos.size(), hasN = p.nrm.size() == p.pos.size();
    std::vector<tinybvh::bvhvec4> tv(tc * 3); o.tris.resize(tc * 2); o.lo = glm::vec3(1e30f); o.hi = glm::vec3(-1e30f);
    for (size_t t = 0; t < tc; ++t) {
        uint32_t on[3], ou[3] = {0, 0, 0};
        for (int c = 0; c < 3; ++c) {
            uint32_t i = p.idx[t * 3 + c]; glm::vec3 v = p.pos[i]; tv[t * 3 + c] = tinybvh::bvhvec4(v.x, v.y, v.z, 0); o.lo = glm::min(o.lo, v); o.hi = glm::max(o.hi, v);
            on[c] = packOct(hasN ? p.nrm[i] : glm::vec3(0, 1, 0)); if (hasUV) ou[c] = packHalf2(p.uv[i]);
        }
        o.tris[t * 2] = glm::uvec4(on[0], on[1], on[2], 0); o.tris[t * 2 + 1] = glm::uvec4(ou[0], ou[1], ou[2], hasUV ? 1u : 0u);
    }
    tinybvh::BVH_GPU bvh; if (tc > 3) bvh.Build(tv.data(), (uint32_t)tc);
    o.nodes.clear(); o.verts.clear(); layTree(bvh, tv, o.nodes, o.verts); o.single = tc < 4 || bvh.bvh.bvhNode[0].isLeaf();
    findShape(p, o.round, o.axis);
}

void PathTracer::startBuild(const Scene& s, uint64_t version) {
    if (buildThread_.joinable()) buildThread_.join();
    // snapshot what the build needs
    auto parts = std::make_shared<std::vector<Part>>();
    std::vector<int> partIndex;
    // All parts at rest: one tree over everything. Parts that are moved (films, part.pose): every part keeps its own tree at rest,
    // a pose only moves these trees and puts a small one on top.
    struct Item { int index; int material; glm::mat4 xform; std::shared_ptr<PartTree> tree; std::shared_ptr<Part> fresh; };
    auto items = std::make_shared<std::vector<Item>>();
    static const bool film = getenv("C4DR_FILM") != nullptr;
    bool moved = film; int last = -1; size_t total = 0;
    for (size_t i = 0; i < s.model.parts.size(); ++i) {
        const Part& p = s.model.parts[i];
        if (!p.visible || p.idx.empty()) continue;
        moved |= p.xform != glm::mat4(1.f); last = (int)i; total += p.triCount();
    }
    if (!moved) {
        trees_.clear();
        parts->reserve(s.model.parts.size());
        for (size_t i = 0; i < s.model.parts.size(); ++i) {
            const Part& p = s.model.parts[i];
            if (!p.visible || p.idx.empty()) continue;
            parts->push_back(p);
            partIndex.push_back((int)i);
        }
    } else {
        trees_.erase(trees_.lower_bound((int)s.model.parts.size()), trees_.end());
        for (size_t i = 0; i < s.model.parts.size(); ++i) {
            const Part& p = s.model.parts[i];
            if (!p.visible || p.idx.empty() || std::abs(glm::determinant(glm::mat3(p.xform))) < 1e-15f) continue;      // scaled to nothing
            auto& c = trees_[(int)i]; Item it{(int)i, p.material, p.xform, nullptr, nullptr};
            if (!c || c->geom != s.geomVersion) {                       // something changed since: is it this part's shape?
                const uint64_t key = shapeKey(p);
                if (!c || c->key != key) { c = std::make_shared<PartTree>(); c->key = key; it.fresh = std::make_shared<Part>(p); }
                c->geom = s.geomVersion;
            }
            it.tree = c; items->push_back(std::move(it));
        }
        if (total > 12000000) trees_.clear();                          // very large models: do not keep them twice
    }
    std::shared_ptr<const SetMesh> set = s.set.mesh;
    glm::mat4 setXform = s.set.xform;
    buildRunning_ = true;
    buildThread_ = std::thread([this, parts, partIndex, items, moved, last, set, setXform, version]() {
        auto t0 = std::chrono::steady_clock::now();
        auto res = std::make_unique<BuildResult>();
        res->version = version;
        // one BVH appended to the shared buffers: the vehicle first, then the scenery (which stays put when the vehicle moves)
        auto add = [&](const std::vector<Part>& ps, const glm::mat4& X, const std::function<uint32_t(size_t)>& tag) -> size_t {
            size_t tc = 0;
            for (auto& p : ps) tc += p.triCount();
            if (tc == 0) return 0;
            std::vector<tinybvh::bvhvec4> tv(tc * 3);
            const size_t nodeBase = res->nodes.size() / 4, triBase = res->tris.size() / 2, vertBase = res->verts.size() / 3;
            res->tris.resize((triBase + tc) * 2);
            size_t t = triBase, q = 0;
            for (size_t k = 0; k < ps.size(); ++k) {
                const Part& p = ps[k];
                glm::mat4 M = X * p.xform;
                glm::mat3 N = glm::transpose(glm::inverse(glm::mat3(M)));
                bool ident = M == glm::mat4(1.f);
                bool hasUV = p.uv.size() == p.pos.size();
                for (size_t i = 0; i + 2 < p.idx.size(); i += 3, ++t, ++q) {
                    uint32_t ia[3] = {p.idx[i], p.idx[i + 1], p.idx[i + 2]};
                    uint32_t on[3], ou[3] = {0, 0, 0};
                    for (int c = 0; c < 3; ++c) {
                        glm::vec3 v = p.pos[ia[c]];
                        glm::vec3 n = p.nrm.size() == p.pos.size() ? p.nrm[ia[c]] : glm::vec3(0, 1, 0);
                        if (!ident) { v = glm::vec3(M * glm::vec4(v, 1)); n = glm::normalize(N * n); }
                        tv[q * 3 + c] = tinybvh::bvhvec4(v.x, v.y, v.z, 0);
                        on[c] = packOct(n);
                        if (hasUV) ou[c] = packHalf2(p.uv[ia[c]]);
                    }
                    res->tris[t * 2] = glm::uvec4(on[0], on[1], on[2], (uint32_t)(p.material & 0xffff) | (tag(k) << 16));
                    res->tris[t * 2 + 1] = glm::uvec4(ou[0], ou[1], ou[2], hasUV ? 1u : 0u);
                }
            }
            tinybvh::BVH_GPU bvh;
            bvh.Build(tv.data(), (uint32_t)tc);
            layTree(bvh, tv, res->nodes, res->verts);
            if (nodeBase > 0 || triBase > 0) {      // shift child links and primitive numbers behind the first BVH
                for (size_t n = nodeBase; n < res->nodes.size() / 4; ++n)
                    for (int c = 0; c < 2; ++c) {
                        uint32_t r; std::memcpy(&r, &res->nodes[n * 4 + c].w, 4);
                        r += (r & 0x80000000u) ? (uint32_t)vertBase : (uint32_t)nodeBase;
                        std::memcpy(&res->nodes[n * 4 + c].w, &r, 4);
                    }
                for (size_t k = vertBase; k < res->verts.size() / 3; ++k) {
                    uint32_t pi; std::memcpy(&pi, &res->verts[k * 3].w, 4);
                    pi += (uint32_t)triBase; std::memcpy(&res->verts[k * 3].w, &pi, 4);
                }
            }
            return tc;
        };
        if (!moved) {
            res->parts.assign((size_t)(last < 0 ? 1 : last + 1) * 5, glm::vec4(0));
            for (size_t k = 0; k < parts->size(); ++k) {
                glm::vec4* o = &res->parts[(size_t)partIndex[k] * 5]; findShape((*parts)[k], o[0], o[1]);
                o[2] = glm::vec4(1, 0, 0, 0); o[3] = glm::vec4(0, 1, 0, 0); o[4] = glm::vec4(0, 0, 1, 0);
            }
            res->triCount = add(*parts, glm::mat4(1.f), [&](size_t k) { return (uint32_t)partIndex[k]; });
        } else {
            auto each = [&](size_t n, const std::function<void(size_t)>& fn) {
                std::atomic<size_t> next{0}; std::vector<std::thread> w; int c = std::max(2, std::min(8, (int)std::thread::hardware_concurrency() / 2));
                for (int k = 0; k < c; ++k) w.emplace_back([&] { for (size_t i; (i = next++) < n;) fn(i); });
                for (auto& t : w) t.join();
            };
            auto& I = *items; const size_t n = I.size();
            each(n, [&](size_t k) { if (I[k].fresh) { makeTree(*I[k].fresh, *I[k].tree); I[k].fresh.reset(); } });
            // places in the shared buffers, boxes in the pose
            struct Slot { size_t node, vert; bool shift; };
            std::vector<Slot> S(n);
            auto posed = [&](size_t k, glm::vec3 lo, glm::vec3 hi, glm::vec3& a, glm::vec3& b) {      // box of a node of part k in the pose, a hair larger
                const glm::mat4& M = I[k].xform; const glm::mat3 A(M); const glm::mat3 AA(glm::abs(A[0]), glm::abs(A[1]), glm::abs(A[2])); glm::vec3 m = A * ((lo + hi) * 0.5f) + glm::vec3(M[3]), h = AA * ((hi - lo) * 0.5f) + 5e-7f; a = m - h; b = m + h;
            };
            auto half = [](glm::vec3 d) { return d.x * d.y + d.y * d.z + d.z * d.x; };
            // The small tree on top. Large parts (shell, chassis, belts) would lie around everything, so the largest boxes are opened first: their branches go in one by one.
            struct Ref { int item; uint32_t local; glm::vec3 lo, hi; float a; };
            auto less = [](const Ref& x, const Ref& y) { return x.a < y.a; };
            std::vector<Ref> H, R;
            for (size_t k = 0; k < n; ++k) {
                Ref r{(int)k, I[k].tree->single && n > 1 ? 0x80000000u : 0u, {}, {}, 0}; posed(k, I[k].tree->lo, I[k].tree->hi, r.lo, r.hi); r.a = half(r.hi - r.lo); (r.local ? R : H).push_back(r);      // a single leaf has nothing to open
                S[k].shift = glm::mat3(I[k].xform) == glm::mat3(1.f); }
            std::make_heap(H.begin(), H.end(), less);
            const size_t goal = n > 1 ? std::max<size_t>(8192, n * 2) : n;
            while (!H.empty() && H.size() + R.size() < goal) {
                std::pop_heap(H.begin(), H.end(), less); Ref r = H.back(); H.pop_back(); const PartTree& t = *I[r.item].tree;
                for (int c = 0; c < 2; ++c) {
                    Ref q{r.item, 0, {}, {}, 0}; std::memcpy(&q.local, &t.nodes[r.local * 4 + c].w, 4);
                    posed(r.item, glm::vec3(t.nodes[r.local * 4 + c * 2]), glm::vec3(t.nodes[r.local * 4 + c * 2 + 1]), q.lo, q.hi); q.a = half(q.hi - q.lo);
                    if (q.local & 0x80000000u) R.push_back(q); else { H.push_back(q); std::push_heap(H.begin(), H.end(), less); }
                }
            }
            R.insert(R.end(), H.begin(), H.end());
            size_t nn = R.size() > 1 ? R.size() - 1 : 0, nv = 0;
            for (size_t k = 0; k < n; ++k) { const PartTree& t = *I[k].tree; S[k].node = nn; S[k].vert = nv; nn += t.nodes.size() / 4; nv += t.verts.size() / 3; }
            res->nodes.resize(nn * 4); res->verts.resize(nv * 3); res->tris.resize(nv * 2);
            if (R.size() > 1) {
                const int m = (int)R.size(); std::vector<int> o(m); for (int k = 0; k < m; ++k) o[k] = k;
                uint32_t used = 1; std::vector<float> cost(m);
                std::function<void(uint32_t, int, int)> split = [&](uint32_t node, int a, int b) {
                    int bestAx = 0, bestAt = (a + b) / 2; float best = 1e30f;
                    auto by = [&](int ax) { std::sort(o.begin() + a, o.begin() + b, [&](int x, int y) { float p = R[x].lo[ax] + R[x].hi[ax], q = R[y].lo[ax] + R[y].hi[ax]; return p < q || (p == q && x < y); }); };
                    for (int ax = 0; ax < 3; ++ax) {
                        by(ax); glm::vec3 lo(1e30f), hi(-1e30f);
                        for (int k = b - 1; k > a; --k) { lo = glm::min(lo, R[o[k]].lo); hi = glm::max(hi, R[o[k]].hi); cost[k] = half(hi - lo) * (b - k); }
                        lo = glm::vec3(1e30f); hi = glm::vec3(-1e30f);
                        for (int k = a + 1; k < b; ++k) { lo = glm::min(lo, R[o[k - 1]].lo); hi = glm::max(hi, R[o[k - 1]].hi); float c = half(hi - lo) * (k - a) + cost[k]; if (c < best) { best = c; bestAx = ax; bestAt = k; } }
                    }
                    if (bestAx != 2) by(bestAx);
                    for (int side = 0; side < 2; ++side) {
                        int x = side ? bestAt : a, y = side ? b : bestAt; glm::vec3 lo(1e30f), hi(-1e30f);
                        for (int k = x; k < y; ++k) { lo = glm::min(lo, R[o[k]].lo); hi = glm::max(hi, R[o[k]].hi); }
                        uint32_t ref; if (y - x == 1) { const Ref& q = R[o[x]]; ref = q.local + (uint32_t)((q.local & 0x80000000u) ? S[q.item].vert : S[q.item].node); } else ref = used++;
                        float fr; std::memcpy(&fr, &ref, 4);
                        res->nodes[node * 4 + side * 2] = glm::vec4(lo, 0); res->nodes[node * 4 + side * 2 + 1] = glm::vec4(hi, 0); res->nodes[node * 4 + side].w = fr;
                        if (y - x > 1) split(ref, x, y);
                    }
                };
                split(0, 0, m);
            }
            each(n, [&](size_t k) {
                const PartTree& t = *I[k].tree; const glm::mat4 M = I[k].xform; const Slot& q = S[k]; const glm::vec3 mv(M[3]); const glm::mat3 A(M);
                const glm::mat3 AA(glm::abs(A[0]), glm::abs(A[1]), glm::abs(A[2])), N = glm::transpose(glm::inverse(A));
                for (size_t i = 0; i < t.nodes.size(); i += 4) {
                    glm::vec4 b[4] = {t.nodes[i], t.nodes[i + 1], t.nodes[i + 2], t.nodes[i + 3]};
                    for (int c = 0; c < 2; ++c) {
                        uint32_t r; std::memcpy(&r, &b[c].w, 4); r += (r & 0x80000000u) ? (uint32_t)q.vert : (uint32_t)q.node;
                        glm::vec3 lo(b[c * 2]), hi(b[c * 2 + 1]);
                        if (q.shift) { lo += mv; hi += mv; } else { glm::vec3 m = A * ((lo + hi) * 0.5f) + mv, h = AA * ((hi - lo) * 0.5f); lo = m - h; hi = m + h; }
                        lo -= 5e-7f; hi += 5e-7f;
                        glm::vec4& x = res->nodes[q.node * 4 + i + c * 2]; glm::vec4& y = res->nodes[q.node * 4 + i + c * 2 + 1];
                        x.x = lo.x; x.y = lo.y; x.z = lo.z; y.x = hi.x; y.y = hi.y; y.z = hi.z;
                        std::memcpy(&res->nodes[q.node * 4 + i + c].w, &r, 4);
                    }
                }
                for (size_t i = 0; i < t.verts.size(); i += 3) {
                    uint32_t pi; std::memcpy(&pi, &t.verts[i].w, 4); pi += (uint32_t)q.vert; glm::vec4* o = &res->verts[q.vert * 3 + i];
                    if (q.shift) { o[0] = glm::vec4(glm::vec3(t.verts[i]) + mv, 0); o[1] = t.verts[i + 1]; o[2] = t.verts[i + 2]; }
                    else { o[0] = glm::vec4(A * glm::vec3(t.verts[i]) + mv, 0); o[1] = glm::vec4(A * glm::vec3(t.verts[i + 1]), t.verts[i + 1].w); o[2] = glm::vec4(A * glm::vec3(t.verts[i + 2]), 0); }
                    std::memcpy(&o[0].w, &pi, 4);
                }
                const uint32_t tag = (uint32_t)(I[k].material & 0xffff) | ((uint32_t)I[k].index << 16);
                for (size_t i = 0; i < t.tris.size(); i += 2) {
                    glm::uvec4 a = t.tris[i]; a.w = tag;
                    if (!q.shift) for (int c = 0; c < 3; ++c) a[c] = packOct(glm::normalize(N * unpackOct(a[c])));
                    res->tris[q.vert * 2 + i] = a; res->tris[q.vert * 2 + i + 1] = t.tris[i + 1];
                }
            });
            res->triCount = nv;
            if (getenv("CR_CHECK_BVH") && n > 0) {      // every triangle reached exactly once, inside all boxes on its way
                std::vector<bool> hit(nv, false); size_t reached = 0, twice = 0, outside = 0, deepest = 0;
                struct Todo { uint32_t ref; size_t depth; glm::vec3 lo, hi; };
                for (std::vector<Todo> todo{{0u, 0, glm::vec3(-1e30f), glm::vec3(1e30f)}}; !todo.empty();) {
                    Todo x = todo.back(); todo.pop_back(); deepest = std::max(deepest, x.depth);
                    if (!(x.ref & 0x80000000u)) {
                        uint32_t before = 0;
                        for (int c = 0; c < 2; ++c) {
                            uint32_t r; std::memcpy(&r, &res->nodes[(size_t)x.ref * 4 + c].w, 4);
                            if (c && r == before) continue;          // a part with a single leaf
                            before = r; todo.push_back({r, x.depth + 1, glm::max(x.lo, glm::vec3(res->nodes[(size_t)x.ref * 4 + c * 2])), glm::min(x.hi, glm::vec3(res->nodes[(size_t)x.ref * 4 + c * 2 + 1]))});
                        }
                        continue;
                    }
                    for (size_t k = x.ref & 0x7fffffffu; k < nv; ++k) {
                        if (hit[k]) ++twice;
                        hit[k] = true; ++reached;
                        const glm::vec3 v0(res->verts[k * 3]);
                        for (glm::vec3 v : {v0, v0 + glm::vec3(res->verts[k * 3 + 1]), v0 + glm::vec3(res->verts[k * 3 + 2])}) if (glm::any(glm::lessThan(v, x.lo)) || glm::any(glm::greaterThan(v, x.hi))) { ++outside; break; }
                        if (res->verts[k * 3 + 1].w > 0.5f) break;
                    }
                }
                fprintf(stderr, "posed BVH check: %zu parts, %zu tris, reached %zu, twice %zu, outside %zu, depth %zu\n", n, nv, reached, twice, outside, deepest);
            }
            // for the materials: centre and axle of round parts at rest, and the way back from the pose, so that the textures stay on a part that moves
            res->parts.assign((size_t)(last < 0 ? 1 : last + 1) * 5, glm::vec4(0));
            for (auto& q : I) {
                glm::vec4* o = &res->parts[(size_t)q.index * 5]; o[0] = q.tree->round; o[1] = q.tree->axis;
                glm::mat4 b = glm::transpose(glm::inverse(q.xform)); for (int c = 0; c < 3; ++c) o[2 + c] = b[c];
            }
        }
        if (set) {
            int root = (int)(res->nodes.size() / 4);
            res->setFirstTri = (uint32_t)(res->tris.size() / 2);
            if (add(set->parts, setXform, [](size_t) { return 0xffffu; }) > 0) { res->setRoot = root; res->set = set; }
        }
        res->ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        {
            std::lock_guard<std::mutex> l(buildMu_);
            buildDone_ = std::move(res);
        }
        buildRunning_ = false;
    });
}

// ------------------------------------------------------------------ textures
// area-average resize (good enough for texture maps going into a mipmapped array)
static void resizeRGBA(const unsigned char* src, int sw, int sh, unsigned char* dst, int dw, int dh) {
    for (int y = 0; y < dh; ++y) {
        int y0 = y * sh / dh, y1 = std::max(y0 + 1, (y + 1) * sh / dh);
        for (int x = 0; x < dw; ++x) {
            int x0 = x * sw / dw, x1 = std::max(x0 + 1, (x + 1) * sw / dw);
            unsigned acc[4] = {0, 0, 0, 0}, n = 0;
            for (int yy = y0; yy < y1; ++yy)
                for (int xx = x0; xx < x1; ++xx) {
                    const unsigned char* p = src + ((size_t)yy * sw + xx) * 4;
                    acc[0] += p[0]; acc[1] += p[1]; acc[2] += p[2]; acc[3] += p[3]; ++n;
                }
            unsigned char* d = dst + ((size_t)y * dw + x) * 4;
            for (int c = 0; c < 4; ++c) d[c] = (unsigned char)(acc[c] / n);
        }
    }
}
int PathTracer::textureLayer(const std::string& path) {
    if (path.empty()) return -1;
    auto it = texCache_.find(path);
    if (it != texCache_.end()) return it->second;
    int w, h, n;
    std::string p8 = path;
    stbi_uc* img = nullptr;
    {
        FILE* f = _wfopen(u8path(path).wstring().c_str(), L"rb");
        if (f) { img = stbi_load_from_file(f, &w, &h, &n, 4); fclose(f); }
    }
    if (!img) { texCache_[path] = -1; return -1; }
    std::vector<unsigned char> rs((size_t)kTexSize * kTexSize * 4);
    resizeRGBA(img, w, h, rs.data(), kTexSize, kTexSize);
    stbi_image_free(img);
    // grow the array
    int layer = texLayers_;
    if (texLayers_ + 1 > texCapacity_) {
        int cap = std::max(4, texCapacity_ * 2);
        GLuint na; glGenTextures(1, &na);
        glBindTexture(GL_TEXTURE_2D_ARRAY, na);
        int mips = 1 + (int)std::floor(std::log2((float)kTexSize));
        glTexStorage3D(GL_TEXTURE_2D_ARRAY, mips, GL_RGBA8, kTexSize, kTexSize, cap);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
        if (texCapacity_ > 0)
            glCopyImageSubData(texArray_, GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, na, GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, kTexSize, kTexSize, texLayers_);
        glDeleteTextures(1, &texArray_);
        texArray_ = na;
        texCapacity_ = cap;
    }
    glBindTexture(GL_TEXTURE_2D_ARRAY, texArray_);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, layer, kTexSize, kTexSize, 1, GL_RGBA, GL_UNSIGNED_BYTE, rs.data());
    glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
    ++texLayers_;
    texCache_[path] = layer;
    return layer;
}

// ------------------------------------------------------------------ materials / lights / environment
glm::ivec4 PathTracer::pushLayers(std::vector<GLayer>& out, std::vector<MaterialLayer>& v) {
    glm::ivec4 r((int)out.size(), 0, 0, 0);
    for (auto& l : v) {
        if (!l.enabled || l.amount <= 0.f) continue;
        GLayer g;
        g.a = glm::vec4((float)(int)l.kind, l.amount, l.coverage, std::max(l.scale, 0.02f));
        g.b = glm::vec4(l.color, l.roughness);
        g.c = glm::vec4(l.up, l.low, l.crevice, l.edge);
        g.d = glm::vec4(l.lowHeight, l.breakup, (float)l.seed, l.height * 2.f);
        g.e = glm::vec4(l.metallic, glm::radians(l.direction), l.texScale, 0.f);
        g.t = glm::ivec4(-1);
        if (l.kind == LayerKind::Texture) g.t = glm::ivec4(textureLayer(l.texBase), textureLayer(l.texRough), textureLayer(l.texNormal), -1);
        out.push_back(g); ++r.y;
    }
    return r;
}

void PathTracer::uploadMaterials(Scene& s) {
    std::vector<GMat> g;
    std::vector<GLayer> gl;
    for (auto& m : s.materials) {
        m->texBaseId = textureLayer(m->texBase);
        m->texRoughId = textureLayer(m->texRough);
        m->texNormalId = textureLayer(m->texNormal);
        m->texMetalId = textureLayer(m->texMetal);
        g.push_back(toGpu(*m));
        g.back().lay = pushLayers(gl, m->layers);
    }
    if (g.empty()) g.push_back(toGpu(Material{}));
    floorMat_ = (int)g.size();
    Material fl;
    fl.baseColor = s.floor.color; fl.roughness = 0.35f; fl.clearcoat = s.floor.reflectivity;
    fl.clearcoatRoughness = std::max(s.floor.roughness, 0.02f); fl.specular = 0.5f;
    if (s.floor.pattern > 0) {
        static const MatKind kinds[] = {MatKind::Standard, MatKind::Wood, MatKind::Concrete, MatKind::Grid, MatKind::Turntable,
                                        MatKind::Tiles, MatKind::RoughConcrete};
        fl.kind = kinds[std::clamp(s.floor.pattern, 0, 6)];
        fl.patternColor = s.floor.patternColor; fl.pattern = 1.f; fl.texScale = std::max(s.floor.patternScale, 0.01f);
    }
    g.push_back(toGpu(fl));
    // the studio floor itself: patterns are centred on the vehicle, tiles may end at a platform edge (mm)
    g.back().kind = glm::ivec4(g.back().kind.x, 1 + (int)std::lround((s.floor.rotation - 360.f * std::floor(s.floor.rotation / 360.f)) * 100.f), (int)std::lround(s.floor.platform.x * 1000.f), (int)std::lround(s.floor.platform.y * 1000.f));
    g.back().lay = pushLayers(gl, s.floor.layers);
    for (auto& l : s.lights) {
        Material b;
        b.baseColor = l.type == LightType::Flag ? l.color * 0.02f : (l.type == LightType::Wall ? l.color : l.color * 0.9f);
        b.roughness = l.type == LightType::Wall ? l.roughness : 0.9f; b.specular = 0.3f;
        g.push_back(toGpu(b));
    }
    setMat_ = (int)g.size();
    if (s.set.mesh) for (auto& m : s.set.mesh->materials) g.push_back(toGpu(m));
    ssbo(matBuf_, g.data(), g.size() * sizeof(GMat));
    if (gl.empty()) gl.push_back(GLayer{});
    ssbo(layerBuf_, gl.data(), gl.size() * sizeof(GLayer));
}

void PathTracer::uploadLights(Scene& s) {
    std::vector<GLight> em, bd;
    std::vector<int> emIdx, bdIdx;
    for (size_t i = 0; i < s.lights.size(); ++i) {
        auto& l = s.lights[i];
        if (!l.enabled) continue;
        glm::vec3 X = glm::vec3(l.xform[0]), Y = glm::vec3(l.xform[1]), Z = glm::vec3(l.xform[2]);
        GLight g{};
        bool emitter = l.emits();
        glm::vec3 u = X * (l.width * 0.5f), v = Y * (l.height * 0.5f);
        g.c = glm::vec4(glm::vec3(l.xform[3]), emitter ? 0.f : 1.f);
        g.u = glm::vec4(u, 4.f * glm::length(u) * glm::length(v));
        g.v = glm::vec4(v, l.edgeSoftness);
        glm::vec3 rad = emitter ? kelvinToRGB(l.temperature + s.env.warmth) * l.color * (l.intensity * s.env.lightScale) : glm::vec3(0);
        g.L = glm::vec4(rad, 0.f);
        int flags = (l.visibleToCamera ? 1 : 0) | (l.twoSided ? 2 : 0) | (l.type == LightType::Wall ? 4 : 0) | (l.openBack ? 8 : 0);
        int mat = floorMat_ + 1 + (int)i;
        g.n = glm::vec4(-glm::normalize(Z), (float)(flags | (mat << 4)));
        g.x = glm::vec4(-1.f, -1.f, l.edgeLevel, 0.f);
        if (l.spread < 179.f) {   // beam angle: full inside 60 % of the cone, nothing outside it
            float half = glm::radians(std::clamp(l.spread, 1.f, 179.f) * 0.5f);
            g.x = glm::vec4(std::cos(half), std::cos(half * 0.6f), l.edgeLevel, 0.f);
        }
        if (emitter) { em.push_back(g); emIdx.push_back((int)i); }
        else { bd.push_back(g); bdIdx.push_back((int)i); }
    }
    float tot = 0;
    for (auto& g : em) tot += g.u.w * (0.2126f * g.L.x + 0.7152f * g.L.y + 0.0722f * g.L.z) + 1e-6f;
    float acc = 0;
    for (auto& g : em) { acc += (g.u.w * (0.2126f * g.L.x + 0.7152f * g.L.y + 0.0722f * g.L.z) + 1e-6f) / tot; g.L.w = acc; }
    if (!em.empty()) em.back().L.w = 1.f;
    numEmitters_ = (int)em.size();
    std::vector<GLight> all = em;
    all.insert(all.end(), bd.begin(), bd.end());
    numLights_ = (int)all.size();
    lightOrder_ = emIdx;
    lightOrder_.insert(lightOrder_.end(), bdIdx.begin(), bdIdx.end());
    ssbo(lightBuf_, all.data(), all.size() * sizeof(GLight));
}

void PathTracer::uploadEnv(Scene& s) {
    if (s.env.hdriPath == envPathLoaded_) return;
    envPathLoaded_ = s.env.hdriPath;
    hasHdri_ = false;
    if (envTex_) { glDeleteTextures(1, &envTex_); envTex_ = 0; }
    if (s.env.hdriPath.empty()) return;
    int w, h, n;
    float* img = nullptr;
    FILE* f = _wfopen(u8path(s.env.hdriPath).wstring().c_str(), L"rb");
    if (f) { img = stbi_loadf_from_file(f, &w, &h, &n, 4); fclose(f); }
    if (!img) { lastError = "Could not read the HDRI " + s.env.hdriPath + " (use .hdr, .png or .jpg)"; return; }
    glGenTextures(1, &envTex_);
    glBindTexture(GL_TEXTURE_2D, envTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, w, h, 0, GL_RGBA, GL_FLOAT, img);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    stbi_image_free(img);
    hasHdri_ = true;
}

// ------------------------------------------------------------------ stickers
void PathTracer::uploadDecals(Scene& s) {
    // texture layers: one per distinct image, 1024 x 1024 with mipmaps (aspect comes from the sticker size)
    std::vector<std::string> images;
    for (auto& d : s.decals) if (d.visible && !d.image.empty() && std::find(images.begin(), images.end(), d.image) == images.end()) images.push_back(d.image);
    if (images != decalImages_) {
        decalImages_ = images;
        const int S = 1024;
        int layers = std::max<int>(1, (int)images.size());
        GLuint t; glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D_ARRAY, t);
        int mips = 1 + (int)std::floor(std::log2((float)S));
        glTexStorage3D(GL_TEXTURE_2D_ARRAY, mips, GL_RGBA8, S, S, layers);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        std::vector<unsigned char> rs((size_t)S * S * 4);
        decalAspect_.clear();
        for (size_t k = 0; k < images.size(); ++k) {
            int w = 0, h = 0, n = 0;
            stbi_uc* img = nullptr;
            FILE* f = _wfopen(u8path(images[k]).wstring().c_str(), L"rb");
            if (f) { img = stbi_load_from_file(f, &w, &h, &n, 4); fclose(f); }
            if (!img) { std::fill(rs.begin(), rs.end(), 0); lastError = "Could not read the sticker " + images[k]; decalAspect_[images[k]] = 1.f; }
            else {
                // premultiplied-free edges: keep colour under transparent pixels from bleeding as black
                resizeRGBA(img, w, h, rs.data(), S, S);
                stbi_image_free(img);
                decalAspect_[images[k]] = h > 0 ? (float)w / h : 1.f;
            }
            glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, (GLint)k, S, S, 1, GL_RGBA, GL_UNSIGNED_BYTE, rs.data());
        }
        glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
        if (decalTex_) glDeleteTextures(1, &decalTex_);
        decalTex_ = t;
    }
    std::vector<GDecal> g;
    s.anchorDecals();
    for (auto& own : s.decals) {
        own.texLayer = -1;
        Decal d;
        if (!s.placedDecal(own, d)) continue;
        if (!d.visible || d.image.empty()) continue;
        own.texLayer = d.texLayer = (int)(std::find(images.begin(), images.end(), d.image) - images.begin());
        glm::vec3 u, v, n;
        d.axes(u, v, n);
        GDecal x{};
        x.c = glm::vec4(d.pos, (float)d.part);
        x.u = glm::vec4(u / std::max(d.width * 0.5f, 1e-4f), 0);
        x.v = glm::vec4(v / std::max(d.height * 0.5f, 1e-4f), 0);
        x.n = glm::vec4(n / std::max(d.depth, 1e-4f), 0);
        x.p = glm::vec4(d.opacity, d.roughness, d.metallic, (float)d.texLayer);
        x.tint = glm::vec4(d.tint, (float)((d.flipX ? 1 : 0) | (d.flipY ? 2 : 0)));
        g.push_back(x);
    }
    numDecals_ = (int)g.size();
    ssbo(decalBuf_, g.data(), std::max<size_t>(1, g.size()) * sizeof(GDecal));
}

float PathTracer::imageAspect(const std::string& path) {
    auto it = decalAspect_.find(path);
    if (it != decalAspect_.end()) return it->second;
    int w = 0, h = 0, n = 0;
    FILE* f = _wfopen(u8path(path).wstring().c_str(), L"rb");
    float a = 1.f;
    if (f) { if (stbi_info_from_file(f, &w, &h, &n) && h > 0) a = (float)w / h; fclose(f); }
    return a;
}

bool PathTracer::pick(const Scene& s, const CameraParams& cam, int w, int h, int px, int py, PickResult& out) {
    if (px < 0 || py < 0 || px >= w || py >= h) return false;
    RenderTarget dummy; dummy.w = w; dummy.h = h;
    glUseProgram(ptProg_);
    bindCommon();
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, matBuf_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, lightBuf_);
    fillFrame(s, cam, dummy, 0, false);
    FrameUBO* tmp = nullptr; (void)tmp;
    glm::ivec4 tile(0, 0, px, py);
    glBufferSubData(GL_UNIFORM_BUFFER, offsetof(FrameUBO, tile), sizeof(tile), &tile);
    glm::vec4 misc;
    glGetBufferSubData(GL_UNIFORM_BUFFER, offsetof(FrameUBO, misc), sizeof(misc), &misc);
    misc.y = 2.f;
    glBufferSubData(GL_UNIFORM_BUFFER, offsetof(FrameUBO, misc), sizeof(misc), &misc);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT);
    glm::vec4 r[3];
    glGetNamedBufferSubData(pickBuf_, 0, sizeof(r), r);
    out.kind = (int)std::lround(r[0].w);
    out.modelPos = glm::vec3(r[0]);
    out.modelNormal = glm::vec3(r[1]);
    out.id = (int)std::lround(r[1].w);
    out.worldPos = glm::vec3(r[2]);
    out.t = r[2].w;
    return out.kind != 0;
}

bool PathTracer::sync(Scene& s) {
    bool reset = false;
    // finished background build?
    {
        std::unique_ptr<BuildResult> done;
        {
            std::lock_guard<std::mutex> l(buildMu_);
            done = std::move(buildDone_);
        }
        if (done) {
            if (buildThread_.joinable()) buildThread_.join();
            GLint64 maxBlock = 0; glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &maxBlock);
            const size_t biggest = std::max({done->nodes.size(), done->verts.size(), done->tris.size()}) * 16, all = (done->nodes.size() + done->verts.size() + done->tris.size()) * 16;
            while (glGetError() != GL_NO_ERROR) {}
            failure_.clear();
            bool fits = maxBlock <= 0 || biggest <= (size_t)maxBlock;
            if (fits) {
                ssbo(nodeBuf_, done->nodes.data(), done->nodes.size() * 16);
                ssbo(vertBuf_, done->verts.data(), done->verts.size() * 16);
                ssbo(triBuf_, done->tris.data(), done->tris.size() * 16);
                fits = glGetError() != GL_OUT_OF_MEMORY;
            }
            if (!fits) {                         // say so: a picture with missing parts must not look like a finished one
                char msg[256];
                snprintf(msg, sizeof msg, "Warning: this model does not fit on the graphics card (%.1f million triangles, %.1f GB). It is not shown. Import it again with a lower mesh quality.",
                         done->tris.size() / 2 / 1e6, all / 1073741824.0);
                warning_ = msg;
                failure_ = "This model does not fit on the graphics card.";
                done->triCount = 0; done->setRoot = -1; done->set.reset();
                ssbo(nodeBuf_, nullptr, 0); ssbo(vertBuf_, nullptr, 0); ssbo(triBuf_, nullptr, 0);
            }
            ssbo(partBuf_, done->parts.data(), done->parts.size() * 16);
            triCount_ = done->triCount;
            setRoot_ = done->setRoot; setFirstTri_ = done->setFirstTri; setBuilt_ = done->set;
            stats_.triangles = triCount_;
            stats_.bvhBuildMs = done->ms;
            reset = true;
        }
    }
    if ((s.geomVersion != geomSeen_ || s.xformVersion != xformSeen_) && !buildRunning_) {
        geomSeen_ = s.geomVersion; xformSeen_ = s.xformVersion;
        startBuild(s, ++buildVersion_);
    }
    if (s.matVersion != matSeen_ || s.lightVersion != lightSeen_ || s.envVersion != envSeen_) {
        // the floor / boards live in the material buffer too
        bool lightsChanged = s.lightVersion != lightSeen_;
        matSeen_ = s.matVersion; envSeen_ = s.envVersion;
        uploadMaterials(s);
        uploadEnv(s);
        if (lightsChanged || true) { lightSeen_ = s.lightVersion; uploadLights(s); }
        reset = true;
    }
    if (s.decalVersion != decalSeen_ || s.xformVersion != decalXformSeen_) { decalSeen_ = s.decalVersion; decalXformSeen_ = s.xformVersion; uploadDecals(s); reset = true; }
    if (s.camVersion != camSeen_) { camSeen_ = s.camVersion; reset = true; }
    if (s.model.xform != modelXformSeen_) { modelXformSeen_ = s.model.xform; reset = true; }
    return reset;
}

// ------------------------------------------------------------------ tracing
void PathTracer::fillFrame(const Scene& s, const CameraParams& cam, RenderTarget& t, int sampleIdx, bool preview) {
    FrameUBO f{};
    f.modelToWorld = s.model.xform;
    f.worldToModel = glm::inverse(s.model.xform);
    f.camPos = glm::vec4(cam.pos, cam.lensRadius);
    f.camRight = glm::vec4(cam.right, cam.tanW);
    f.camUp = glm::vec4(cam.up, cam.tanH);
    f.camFwd = glm::vec4(cam.fwd, cam.focusDist);
    if (preview) {
        f.envTop = glm::vec4(0.35f, 0.36f, 0.38f, 1.f);
        f.envHorizon = glm::vec4(0.12f, 0.12f, 0.13f, 0);
        f.envBottom = glm::vec4(0.02f, 0.02f, 0.02f, 0);
        f.envHdr = glm::vec4(0);
        f.floorP = glm::vec4(0, 0, 0, 3.f);
        f.counts = glm::ivec4(3, 3, 0, 8);
        f.misc = glm::vec4(20.f, 1.f, 1.f, 1.f);
    } else {
        f.envTop = glm::vec4(s.env.topColor, s.env.intensity);
        f.envHorizon = glm::vec4(s.env.horizonColor, 0);
        f.envBottom = glm::vec4(s.env.bottomColor, 0);
        f.envHdr = glm::vec4(hasHdri_ ? 1.f : 0.f, glm::radians(s.env.hdriRotation), s.env.hdriIntensity, s.env.hdriVisible ? 1.f : 0.f);
        glm::vec3 c = glm::vec3(s.model.xform * glm::vec4((s.model.bmin + s.model.bmax) * 0.5f, 1));
        f.floorP = glm::vec4(c.x, c.z, s.floor.y, s.floor.fadeRadius);
        f.counts = glm::ivec4(numLights_, numEmitters_, triCount_ > 0 ? 1 : 0, bounceOverride >= 0 ? std::min(bounceOverride, s.settings.maxBounces) : s.settings.maxBounces);
        f.misc = glm::vec4(s.settings.clampIndirect, 0.f, s.floor.enabled ? 1.f : 0.f, (float)floorMat_);
        int mode = s.env.bgMode;
        if (mode == 0 && s.env.hdriVisible) mode = 2;
        f.bg = glm::vec4(s.env.bgColor, (float)mode);
        bool set = setRoot_ >= 0 && setBuilt_ == s.set.mesh;      // the materials always belong to s.set
        f.decalInfo = glm::ivec4(numDecals_, set ? setRoot_ + 1 : 0, (int)setFirstTri_, setMat_);
        f.air = glm::vec4(std::max(s.env.haze, 0.f) * 0.01f, s.env.hazeVariation, s.env.motes, s.env.moteSize * 0.001f);
    }
    f.frame = glm::ivec4((int)(frameSeed_++ * 2654435761u >> 1), sampleIdx, t.w, t.h);
    f.tile = glm::ivec4(0);
    glBindBuffer(GL_UNIFORM_BUFFER, frameUbo_);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(FrameUBO), &f);
}

void PathTracer::bindCommon() {
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, frameUbo_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, nodeBuf_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, vertBuf_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, triBuf_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, texArray_);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, envTex_ ? envTex_ : dummyEnv_);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D_ARRAY, decalTex_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, pickBuf_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 6, decalBuf_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 7, layerBuf_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 8, partBuf_);
    glActiveTexture(GL_TEXTURE0);
}

void PathTracer::trace(RenderTarget& t, const Scene& s, const CameraParams& cam, int samples, int y0, int y1) {
    if (!t.accum) return;
    glUseProgram(ptProg_);
    bindCommon();
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, matBuf_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, lightBuf_);
    glBindImageTexture(0, t.accum, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA32F);
    glBindImageTexture(1, t.albedo, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA32F);
    glBindImageTexture(2, t.normal, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA32F);
    glBindImageTexture(3, t.ids, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32I);
    // GPU timer (read the previous result to avoid stalls)
    int ti = timerIdx_;
    if (timerPending_[ti]) {
        GLint avail = 0; glGetQueryObjectiv(timer_[ti], GL_QUERY_RESULT_AVAILABLE, &avail);
        if (avail) {
            GLuint64 ns = 0; glGetQueryObjectui64v(timer_[ti], GL_QUERY_RESULT, &ns);
            stats_.lastTraceMs = ns / 1e6;
            timerPending_[ti] = false;
        }
    }
    bool timing = !timerPending_[ti];
    if (timing) glBeginQuery(GL_TIME_ELAPSED, timer_[ti]);
    int rows0 = y1 > y0 ? y0 : 0, rows1 = y1 > y0 ? y1 : t.h;
    for (int i = 0; i < samples; ++i) {
        fillFrame(s, cam, t, t.spp, false);
        if (rows0 != 0 || rows1 != t.h) {
            // tile: rewrite the offset only
            glm::ivec4 tile(0, rows0, 0, 0);
            glBufferSubData(GL_UNIFORM_BUFFER, offsetof(FrameUBO, tile), sizeof(tile), &tile);
        }
        glDispatchCompute((t.w + 7) / 8, (rows1 - rows0 + 7) / 8, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
        if (rows1 == t.h) ++t.spp;   // a tile pass counts when its last rows are done
    }
    if (timing) { glEndQuery(GL_TIME_ELAPSED); timerPending_[ti] = true; timerIdx_ ^= 1; }
    double pix = (double)t.w * (rows1 - rows0) * samples;
    if (stats_.lastTraceMs > 0) stats_.raysPerSec = pix * 4.0 / (stats_.lastTraceMs / 1000.0);
}

// light scattered in the lens: a chain of halved pictures, added up again from the smallest
void PathTracer::makeGlow(RenderTarget& t) {
    int w = std::max(1, t.w / 2), h = std::max(1, t.h / 2);
    if (glowW_ != w || glowH_ != h) {
        for (auto* v : {&glowDown_, &glowUp_}) { for (GLuint x : *v) glDeleteTextures(1, &x); v->clear(); }
        glowW_ = w; glowH_ = h;
        for (int a = w, b = h; glowDown_.size() < 9 && std::min(a, b) >= 4; a /= 2, b /= 2) {
            for (auto* v : {&glowDown_, &glowUp_}) {
                GLuint x = makeTex2D(GL_RGBA16F, a, b, GL_LINEAR);
                glTextureParameteri(x, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTextureParameteri(x, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                v->push_back(x);
            }
        }
        if (glowDown_.empty()) { glowDown_.push_back(makeTex2D(GL_RGBA16F, w, h, GL_LINEAR)); glowUp_.push_back(makeTex2D(GL_RGBA16F, w, h, GL_LINEAR)); }
    }
    glUseProgram(glowProg_);
    auto run = [&](int mode, GLuint src, GLuint small, GLuint out, int lv, float blend) {
        setUniform(glowProg_, "uMode", mode); setUniform(glowProg_, "uBlend", blend);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, small);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, src);
        glBindImageTexture(0, out, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        int a = std::max(1, w >> lv), b = std::max(1, h >> lv);
        glDispatchCompute((a + 7) / 8, (b + 7) / 8, 1);
        glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    };
    int n = (int)glowDown_.size();
    run(0, t.hasDenoised ? t.denoised : t.accum, dummyEnv_, glowDown_[0], 0, 0.f);
    for (int i = 1; i < n; ++i) run(1, glowDown_[i - 1], dummyEnv_, glowDown_[i], i, 0.f);
    run(1, glowDown_[n - 1], dummyEnv_, glowUp_[n - 1], n - 1, 0.f);
    for (int i = n - 2; i >= 0; --i) run(2, glowDown_[i], glowUp_[i + 1], glowUp_[i], i, 0.62f);
}

void PathTracer::tonemap(RenderTarget& t, const RenderSettings& rs, int selectedId, int previewFilter) {
    if (!t.display) return;
    if (rs.glow > 0.f) makeGlow(t);
    glUseProgram(tmProg_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, rs.glow > 0.f ? glowUp_[0] : dummyEnv_);
    setUniform(tmProg_, "uGlow", rs.glow);
    setUniform(tmProg_, "uVignette", rs.vignette);
    setUniform(tmProg_, "uGrain", rs.grain);
    setUniform(tmProg_, "uFringe", rs.fringe);
    setUniform(tmProg_, "uWarm", rs.whiteBalance);
    glBindImageTexture(0, t.accum, 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
    glBindImageTexture(1, t.denoised, 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
    glBindImageTexture(3, t.ids, 0, GL_FALSE, 0, GL_READ_ONLY, GL_R32I);
    glBindImageTexture(4, t.display, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
    setUniform(tmProg_, "uUseDenoised", t.hasDenoised ? 1 : 0);
    setUniform(tmProg_, "uDenoiseBlend", t.denoiseBlend);
    setUniform(tmProg_, "uPreviewFilter", previewFilter);
    glBindImageTexture(2, t.albedo, 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
    glBindImageTexture(5, t.normal, 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
    setUniform(tmProg_, "uExposure", rs.exposure);
    setUniform(tmProg_, "uTonemap", rs.tonemap);
    setUniform(tmProg_, "uContrast", rs.contrast);
    setUniform(tmProg_, "uSaturation", rs.saturation);
    setUniform(tmProg_, "uSelected", selectedId);
    setUniform(tmProg_, "uOutline", 0.96f, 0.47f, 0.10f);
    glDispatchCompute((t.w + 15) / 16, (t.h + 15) / 16, 1);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT | GL_TEXTURE_UPDATE_BARRIER_BIT);
}

int PathTracer::readId(RenderTarget& t, int x, int y) {
    if (!t.ids || x < 0 || y < 0 || x >= t.w || y >= t.h) return -1;
    int v = -1;
    glGetTextureSubImage(t.ids, 0, x, y, 0, 1, 1, 1, GL_RED_INTEGER, GL_INT, sizeof(int), &v);
    return v;
}

GLuint PathTracer::renderPreview(Material& m, int size, int spp) {
    if (preview_.w != size) preview_.create(size, size);
    preview_.reset();
    GMat g[2] = {toGpu(m), {}};
    Material fl; fl.baseColor = glm::vec3(0.02f); fl.roughness = 0.5f; fl.clearcoat = 0.4f; fl.clearcoatRoughness = 0.2f;
    g[1] = toGpu(fl);
    std::vector<GLayer> gl;
    g[0].lay = pushLayers(gl, m.layers);
    if (gl.empty()) gl.push_back(GLayer{});
    ssbo(previewLayerBuf_, gl.data(), gl.size() * sizeof(GLayer));
    ssbo(previewMatBuf_, g, sizeof(g));
    Scene dummy;
    Camera c; c.target = glm::vec3(0, 0.95f, 0); c.yaw = 20; c.pitch = 12; c.dist = 4.6f; c.focalLength = 70;
    CameraParams cam = CameraParams::from(c, 1.f);
    glUseProgram(ptProg_);
    bindCommon();
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, previewMatBuf_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 7, previewLayerBuf_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, previewLightBuf_);
    glBindImageTexture(0, preview_.accum, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA32F);
    glBindImageTexture(1, preview_.albedo, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA32F);
    glBindImageTexture(2, preview_.normal, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA32F);
    glBindImageTexture(3, preview_.ids, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32I);
    for (int i = 0; i < spp; ++i) {
        fillFrame(dummy, cam, preview_, preview_.spp, true);
        glDispatchCompute((size + 7) / 8, (size + 7) / 8, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        ++preview_.spp;
    }
    RenderSettings rs; rs.tonemap = 1; rs.exposure = 0.3f;
    tonemap(preview_, rs, -100);
    // copy into the material's own texture
    if (!m.previewTex) m.previewTex = makeTex2D(GL_RGBA8, size, size, GL_LINEAR);
    glCopyImageSubData(preview_.display, GL_TEXTURE_2D, 0, 0, 0, 0, m.previewTex, GL_TEXTURE_2D, 0, 0, 0, 0, size, size, 1);
    m.previewDirty = false;
    return m.previewTex;
}

} // namespace cr
