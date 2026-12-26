#include "Renderer.h"
#include "../gl/glload.h"
#include <cstring>
#include <unordered_set>

uint32_t rgba8(float r, float g, float b, float a) {
    auto c = [](float v) { return (uint32_t)(std::max(0.f, std::min(1.f, v)) * 255.f + 0.5f); };
    return c(r) | (c(g) << 8) | (c(b) << 16) | (c(a) << 24);
}

// ParaView-like presets (control points approximate the ParaView 5.x presets of the same name)
struct MapDef { const char* name; std::vector<V3> pts; };
// 0.6.2: a map from uneven stops (t, colour), as ParaView stores its presets (RGBPoints), sampled at 257 even points;
// fade (optional): ParaView's scalar opacity function (t, opacity), multiplied in, so the map shows over a black
// background what ParaView shows with "Enable opacity mapping" on black
static std::vector<V3> stopsMap(const std::vector<std::pair<float, V3>>& st, const std::vector<std::pair<float, float>>& fade = {}) {
    auto at = [](const auto& s, float t) {
        if (t <= s.front().first) return s.front().second;
        for (size_t i = 1; i < s.size(); ++i)
            if (t <= s[i].first) {
                float f = (t - s[i - 1].first) / std::max(1e-9f, s[i].first - s[i - 1].first);
                return s[i - 1].second * (1 - f) + s[i].second * f;
            }
        return s.back().second;
    };
    std::vector<V3> out(257);
    for (int i = 0; i <= 256; ++i) {
        float t = i / 256.f;
        out[i] = at(st, t);
        if (!fade.empty()) out[i] = out[i] * at(fade, t);
    }
    return out;
}
static std::vector<V3> strongCentre(const std::vector<V3>& p) {
    std::vector<V3> out(257);
    for (int i = 0; i <= 256; ++i) {
        float x = i / 128.f - 1.f, a = std::fabs(x), h = a < 0.05f ? a * 4.4721f : std::sqrt(a);
        float t = (0.5f + 0.5f * (x < 0 ? -h : h)) * (p.size() - 1);
        int k = std::max(0, std::min((int)p.size() - 2, (int)t));
        float f = t - k;
        out[i] = p[k] * (1 - f) + p[k + 1] * f;
    }
    return out;
}
static const std::vector<MapDef>& mapDefs() {
    static const std::vector<MapDef> d = {
        {"Cool to Warm", {{0.230f, 0.299f, 0.754f}, {0.552f, 0.690f, 0.996f}, {0.865f, 0.865f, 0.865f}, {0.958f, 0.604f, 0.482f}, {0.706f, 0.016f, 0.150f}}},
        {"Jet", {{0, 0, 0.5625f}, {0, 0, 1}, {0, 1, 1}, {0.5f, 1, 0.5f}, {1, 1, 0}, {1, 0, 0}, {0.5f, 0, 0}}},
        {"Viridis (matplotlib)", {{0.267f, 0.005f, 0.329f}, {0.229f, 0.322f, 0.546f}, {0.128f, 0.567f, 0.551f}, {0.369f, 0.789f, 0.383f}, {0.993f, 0.906f, 0.144f}}},
        {"Grayscale", {{0.1f, 0.1f, 0.1f}, {0.95f, 0.95f, 0.95f}}},
        // ParaView's Cool to Warm (Extended), 17 even stops sampled from a ParaView colour bar: navy, blue, white, orange, red, dark red
        {"Cool to Warm (Extended)", {{0, 0.012f, 0.259f}, {0.063f, 0.125f, 0.404f}, {0.125f, 0.259f, 0.486f}, {0.196f, 0.396f, 0.565f}, {0.294f, 0.525f, 0.651f}, {0.4f, 0.655f, 0.749f}, {0.58f, 0.816f, 0.878f}, {0.753f, 0.914f, 0.937f}, {0.929f, 0.969f, 0.961f}, {0.969f, 0.839f, 0.718f}, {0.925f, 0.651f, 0.506f}, {0.878f, 0.467f, 0.357f}, {0.745f, 0.298f, 0.224f}, {0.647f, 0.157f, 0.125f}, {0.545f, 0.075f, 0.106f}, {0.447f, 0.055f, 0.165f}, {0.361f, 0.075f, 0.204f}}},
        {"Black-Body Radiation", {{0, 0, 0}, {0.90f, 0.20f, 0.10f}, {0.90f, 0.90f, 0.20f}, {1, 1, 1}}},
        {"X Ray", {{1, 1, 1}, {0, 0, 0}}},
        {"Inferno (matplotlib)", {{0.0f, 0.0f, 0.016f}, {0.34f, 0.06f, 0.43f}, {0.73f, 0.21f, 0.33f}, {0.98f, 0.55f, 0.04f}, {0.99f, 1.0f, 0.64f}}},
        {"Black, Blue and White", {{0, 0, 0}, {0.0f, 0.10f, 0.50f}, {0.0f, 0.50f, 1.0f}, {1, 1, 1}}},
        {"Blue Orange (divergent)", {{0.02f, 0.10f, 0.40f}, {0.20f, 0.50f, 0.85f}, {0.95f, 0.95f, 0.95f}, {0.95f, 0.60f, 0.25f}, {0.45f, 0.10f, 0.05f}}},
        {"Gray and Red", {{0.10f, 0.10f, 0.10f}, {0.85f, 0.85f, 0.85f}, {0.85f, 0.40f, 0.35f}, {0.40f, 0.0f, 0.05f}}},
        {"Linear Green (Gr4L)", {{0.05f, 0.15f, 0.15f}, {0.10f, 0.45f, 0.25f}, {0.85f, 0.95f, 0.60f}}},
        // ParaView's Cold and Hot (RGBPoints 0, 0.45, 0.5, 0.55, 1); before 0.6.2 its five stops were spaced evenly
        {"Cold and Hot", stopsMap({{0.f, {0, 1, 1}}, {0.45f, {0, 0, 1}}, {0.5f, {0, 0, 0.502f}}, {0.55f, {1, 0, 0}}, {1.f, {1, 1, 0}}})},
        {"Blue - Green - Orange", {{0.60f, 0.80f, 0.90f}, {0.10f, 0.30f, 0.40f}, {0.20f, 0.50f, 0.20f}, {0.90f, 0.80f, 0.60f}, {0.60f, 0.20f, 0.10f}}},
        {"Rainbow Desaturated", {{0.28f, 0.28f, 0.86f}, {0, 0, 0.36f}, {0, 1, 1}, {0, 0.5f, 0}, {1, 1, 0}, {1, 0.38f, 0}, {0.42f, 0, 0}, {0.88f, 0.30f, 0.30f}}},
        {"Yellow - Gray - Blue", {{0.75f, 0.35f, 0.05f}, {0.98f, 0.85f, 0.50f}, {0.50f, 0.50f, 0.50f}, {0.20f, 0.20f, 0.25f}, {0.55f, 0.70f, 0.90f}}},
        {"Rainbow Uniform", {{0.02f, 0.38f, 0.99f}, {0.13f, 0.66f, 0.67f}, {0.44f, 0.80f, 0.20f}, {0.94f, 0.83f, 0.13f}, {0.98f, 0.47f, 0.17f}, {0.90f, 0.12f, 0.35f}}},
        // 0.5.17: vorticity as in DDES studies: cyan and blue (negative), black at zero, red and yellow (positive)
        {"Cold, Black and Hot", {{0, 1, 1}, {0, 0.25f, 1}, {0.02f, 0.02f, 0.08f}, {0, 0, 0}, {0.08f, 0.02f, 0.02f}, {1, 0.1f, 0}, {1, 1, 0}}},
        // 0.6.2: vorticity as in the DDES studies made in ParaView: Cold and Hot over -750..750 1/s with the opacity ramp
        // -750..-82.5 opaque, -10..10 clear, 82.5..750 opaque, on black. At +-100 of +-750 the colour is already
        // full red and blue; only the calm air near 0 fades to black
        {"Cold and Hot on black", stopsMap({{0.f, {0, 1, 1}}, {0.45f, {0, 0, 1}}, {0.5f, {0, 0, 0.502f}}, {0.55f, {1, 0, 0}}, {1.f, {1, 1, 0}}},
                                           {{0.f, 1.f}, {0.445f, 1.f}, {0.49333f, 0.f}, {0.50667f, 0.f}, {0.555f, 1.f}, {1.f, 1.f}})},
        // 0.6.6: Cool to Warm (Extended) pulled towards 0 for pressure: at x of the half range it shows the old colour of sqrt(x)
        {"Cool to Warm (Extended, strong centre)", strongCentre({{0, 0.012f, 0.259f}, {0.063f, 0.125f, 0.404f}, {0.125f, 0.259f, 0.486f}, {0.196f, 0.396f, 0.565f}, {0.294f, 0.525f, 0.651f}, {0.4f, 0.655f, 0.749f}, {0.58f, 0.816f, 0.878f}, {0.753f, 0.914f, 0.937f}, {0.929f, 0.969f, 0.961f}, {0.969f, 0.839f, 0.718f}, {0.925f, 0.651f, 0.506f}, {0.878f, 0.467f, 0.357f}, {0.745f, 0.298f, 0.224f}, {0.647f, 0.157f, 0.125f}, {0.545f, 0.075f, 0.106f}, {0.447f, 0.055f, 0.165f}, {0.361f, 0.075f, 0.204f}})},
    };
    return d;
}
int colorMapCount() { return (int)mapDefs().size(); }
const char* colorMapName(ColorMap c) {
    int i = (int)c;
    return i >= 0 && i < colorMapCount() ? mapDefs()[i].name : "?";
}

static V3 lerp3(const V3* pts, int n, float t) {
    t = std::max(0.f, std::min(1.f, t)) * (n - 1);
    int i = std::min(n - 2, (int)t);
    float f = t - i;
    return pts[i] * (1 - f) + pts[i + 1] * f;
}
V3 colorMapSample(ColorMap c, float t) {
    int i = std::max(0, std::min(colorMapCount() - 1, (int)c));
    const auto& p = mapDefs()[i].pts;
    return lerp3(p.data(), (int)p.size(), t);
}
void GpuMesh::release() {
    if (vbo) glDeleteBuffers(1, &vbo);
    if (ebo) glDeleteBuffers(1, &ebo);
    if (vao) glDeleteVertexArrays(1, &vao);
    vao = vbo = ebo = 0;
    indexCount = 0;
    ranges.clear();
}

static const char* kMeshVS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNrm;
layout(location=2) in float aVal;
uniform mat4 uMVP; uniform mat4 uMV;
out vec3 vN; out float vV; out vec3 vP;
void main(){ gl_Position = uMVP*vec4(aPos,1.0); vN = mat3(uMV)*aNrm; vV = aVal; vP = (uMV*vec4(aPos,1.0)).xyz; }
)";
static const char* kMeshFS = R"(#version 330 core
in vec3 vN; in float vV; in vec3 vP;
uniform vec4 uColor; uniform int uScalar; uniform vec2 uRange; uniform sampler2D uMap; uniform float uMapRow;
uniform int uLight; uniform int uOrtho; uniform float uBands; uniform vec3 uHi;
out vec4 frag;
void main(){
  vec3 base = uColor.rgb;
  if(uScalar==1){
    float t = clamp((vV-uRange.x)/max(1e-20,uRange.y-uRange.x),0.0,1.0);
    if(uBands>0.0) t = (floor(t*uBands)+0.5)/uBands;
    base = texture(uMap, vec2(t, uMapRow)).rgb;
  }
  vec3 c = base;
  if(uLight==1){
    vec3 v = uOrtho==1 ? vec3(0,0,1) : normalize(-vP);
    // facet normal from screen derivatives, turned toward the viewer
    vec3 fn = normalize(cross(dFdx(vP), dFdy(vP)));
    if (dot(fn, v) < 0.0) fn = -fn;
    // smooth normal, turned toward the viewer; where it disagrees with the facet (inconsistent winding,
    // duplicated surfaces, averaged-out vertex normals in STL/OBJ files) use the facet normal
    vec3 n = vN;
    float ln = length(n);
    n = ln > 1e-6 ? n / ln : fn;
    if (dot(n, v) < 0.0) n = -n;
    if (dot(n, fn) < 0.2) n = fn;
    vec3 l1 = normalize(vec3(0.3,0.5,1.0));
    float d = max(dot(n,l1),0.0);
    float d2 = max(dot(n,v),0.0);
    vec3 h = normalize(l1+v);
    float s = pow(max(dot(n,h),0.0), 48.0);
    float amb = uScalar==1 ? 0.55 : 0.30;
    c = base*(amb + 0.45*d + 0.25*d2) + vec3(0.18)*s*(uScalar==1?0.4:1.0);
  }
  frag = vec4(c+uHi, uColor.a);
}
)";
static const char* kLineVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec4 aCol;
uniform mat4 uVP; out vec4 vC;
void main(){ gl_Position = uVP*vec4(aPos,1.0); vC = aCol; }
)";
static const char* kLineFS = R"(#version 330 core
in vec4 vC; uniform vec4 uTint; out vec4 frag; void main(){ frag = uTint.a >= 0.0 ? uTint : vC; }
)";
static const char* kBgVS = R"(#version 330 core
out float vY;
void main(){ vec2 p = vec2((gl_VertexID==1)?3.0:-1.0, (gl_VertexID==2)?3.0:-1.0); vY = p.y*0.5+0.5; gl_Position = vec4(p,0.9999,1.0); }
)";
static const char* kBgFS = R"(#version 330 core
in float vY; uniform vec3 uTop; uniform vec3 uBot; out vec4 frag;
void main(){ frag = vec4(mix(uBot,uTop,clamp(vY,0.0,1.0)),1.0); }
)";

static unsigned compile(const char* vs, const char* fs, std::string& err) {
    auto sh = [&](GLenum t, const char* src) -> unsigned {
        unsigned s = glCreateShader(t);
        glShaderSource(s, 1, &src, nullptr);
        glCompileShader(s);
        GLint ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) { char log[2048]; glGetShaderInfoLog(s, 2048, nullptr, log); err += log; }
        return s;
    };
    unsigned v = sh(GL_VERTEX_SHADER, vs), f = sh(GL_FRAGMENT_SHADER, fs);
    unsigned p = glCreateProgram();
    glAttachShader(p, v); glAttachShader(p, f);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char log[2048]; glGetProgramInfoLog(p, 2048, nullptr, log); err += log; }
    glDeleteShader(v); glDeleteShader(f);
    return ok ? p : 0;
}

bool Renderer::init(std::string& err) {
    progMesh_ = compile(kMeshVS, kMeshFS, err);
    progLine_ = compile(kLineVS, kLineFS, err);
    progBg_ = compile(kBgVS, kBgFS, err);
    if (!progMesh_ || !progLine_ || !progBg_) return false;
    // colour maps: 256 x 4 rows
    std::vector<unsigned char> px(256 * 4 * 4);
    const int nMaps = colorMapCount();
    px.assign(256 * nMaps * 4, 0);
    for (int r = 0; r < nMaps; ++r)
        for (int i = 0; i < 256; ++i) {
            V3 c = colorMapSample((ColorMap)r, i / 255.f);
            unsigned char* q = &px[(r * 256 + i) * 4];
            q[0] = (unsigned char)(c.x * 255); q[1] = (unsigned char)(c.y * 255); q[2] = (unsigned char)(c.z * 255); q[3] = 255;
        }
    glGenTextures(1, &mapTex_);
    glBindTexture(GL_TEXTURE_2D, mapTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, nMaps, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenVertexArrays(1, &lineVao_);
    glGenBuffers(1, &lineVbo_);
    glBindVertexArray(lineVao_);
    glBindBuffer(GL_ARRAY_BUFFER, lineVbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(LineVert), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(LineVert), (void*)12);
    glGenVertexArrays(1, &bgVao_);
    glBindVertexArray(0);
    GLint maxS = 4;
    glGetIntegerv(GL_MAX_SAMPLES, &maxS);
    samples_ = std::max(1, std::min(4, (int)maxS));
    return true;
}

void Renderer::shutdown() {
    if (progMesh_) glDeleteProgram(progMesh_);
    if (progLine_) glDeleteProgram(progLine_);
    if (progBg_) glDeleteProgram(progBg_);
    if (mapTex_) glDeleteTextures(1, &mapTex_);
    if (lineVbo_) glDeleteBuffers(1, &lineVbo_);
    if (lineVao_) glDeleteVertexArrays(1, &lineVao_);
    if (bgVao_) glDeleteVertexArrays(1, &bgVao_);
    if (fboMs_) glDeleteFramebuffers(1, &fboMs_);
    if (fbo_) glDeleteFramebuffers(1, &fbo_);
    if (rbColorMs_) glDeleteRenderbuffers(1, &rbColorMs_);
    if (rbDepthMs_) glDeleteRenderbuffers(1, &rbDepthMs_);
    if (rbDepth_) glDeleteRenderbuffers(1, &rbDepth_);
    if (tex_) glDeleteTextures(1, &tex_);
}

void Renderer::ensureTargets(int w, int h) {
    if (w == w_ && h == h_ && fbo_) return;
    w_ = w; h_ = h;
    if (!fboMs_) { glGenFramebuffers(1, &fboMs_); glGenFramebuffers(1, &fbo_); glGenRenderbuffers(1, &rbColorMs_); glGenRenderbuffers(1, &rbDepthMs_); glGenRenderbuffers(1, &rbDepth_); glGenTextures(1, &tex_); }
    glBindRenderbuffer(GL_RENDERBUFFER, rbColorMs_);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples_, GL_RGBA8, w, h);
    glBindRenderbuffer(GL_RENDERBUFFER, rbDepthMs_);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples_, GL_DEPTH24_STENCIL8, w, h);
    glBindFramebuffer(GL_FRAMEBUFFER, fboMs_);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rbColorMs_);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rbDepthMs_);
    glBindTexture(GL_TEXTURE_2D, tex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex_, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::upload(GpuMesh& g, const std::vector<V3>& pts, const std::vector<uint32_t>& tris, const std::vector<float>* scalars,
                      const std::vector<uint16_t>* triRegion, int nRegions) {
    g.release();
    if (pts.empty() || tris.empty()) return;
    g.bounds = Box3();
    for (const V3& p : pts) g.bounds.add(p);
    // indices sorted by region
    std::vector<uint32_t> idx;
    if (triRegion && nRegions > 0 && triRegion->size() * 3 == tris.size()) {
        // Duplicated shells (same triangle in two regions, e.g. the tutorial bike's "...-shadow" copies with the other
        // winding) fight in the depth buffer and cancel each other's vertex normals. Draw each triangle once: the first
        // region that has it keeps it.
        float span = std::max(1e-6f, length(g.bounds.size()));
        float q = 1e6f / span;
        auto key = [&](uint32_t i) {
            const V3& p = pts[i];
            return ((uint64_t)(int64_t)std::llround(p.x * q) * 73856093ULL) ^ ((uint64_t)(int64_t)std::llround(p.y * q) * 19349663ULL) ^
                   ((uint64_t)(int64_t)std::llround(p.z * q) * 83492791ULL);
        };
        std::unordered_set<uint64_t> seen;
        seen.reserve(triRegion->size());
        idx.reserve(tris.size());
        for (int r = 0; r < nRegions; ++r) {
            int first = (int)idx.size();
            for (size_t t = 0; t < triRegion->size(); ++t) {
                if ((*triRegion)[t] != r) continue;
                uint64_t a = key(tris[3 * t]), b = key(tris[3 * t + 1]), c = key(tris[3 * t + 2]);
                if (a > b) std::swap(a, b);
                if (b > c) std::swap(b, c);
                if (a > b) std::swap(a, b);
                uint64_t k = a * 1000003ULL ^ b * 998244353ULL ^ c;
                if (!seen.insert(k).second) continue;
                idx.push_back(tris[3 * t]); idx.push_back(tris[3 * t + 1]); idx.push_back(tris[3 * t + 2]);
            }
            g.ranges.push_back({first, (int)idx.size() - first});
        }
    } else idx = tris;
    // Normals with sharp edges kept sharp (CAD look): a triangle corner averages only the faces around its vertex
    // that bend less than the crease angle from its own face (angle-weighted). Smoothing straight across a CAD edge
    // (wheel arch rim, panel cut, plate edge) tilts the normal of every triangle touching that edge by ~45 deg, and
    // the large fan triangles CAD tessellation leaves along trimmed edges then shade as a serrated band.
    // Corners of one vertex that end up with the same normal share one vertex again. Face orientation is ignored
    // (CAD shells are often not consistently oriented; the shader turns every normal toward the viewer).
    const size_t nt = idx.size() / 3;
    std::vector<V3> fn(nt);
    for (size_t t = 0; t < nt; ++t) {
        uint32_t a = idx[3 * t], b = idx[3 * t + 1], c = idx[3 * t + 2];
        fn[t] = (a < pts.size() && b < pts.size() && c < pts.size()) ? cross(pts[b] - pts[a], pts[c] - pts[a]) : V3(0, 0, 0);
        float l = length(fn[t]);
        fn[t] = l > 0 ? fn[t] * (1.f / l) : V3(0, 0, 0);
    }
    std::vector<uint32_t> start(pts.size() + 1, 0), inc(idx.size());
    for (uint32_t i : idx) if (i < pts.size()) start[i + 1]++;
    for (size_t i = 0; i < pts.size(); ++i) start[i + 1] += start[i];
    {
        std::vector<uint32_t> fill(start.begin(), start.end() - 1);
        for (size_t k = 0; k < idx.size(); ++k) if (idx[k] < pts.size()) inc[fill[idx[k]]++] = (uint32_t)k;   // corner ids
    }
    // shape factor 4*sqrt(3)*area / (sum of squared edges): 1 for an equilateral triangle, about 0 for a sliver. CAD
    // tessellations leave slivers 0.01 mm wide that fold back on their neighbours; their wide (near 180 deg) corner
    // would dominate an angle-weighted normal and streak the shading, so a sliver gets no say in a vertex normal.
    std::vector<float> shape(nt, 0.f);
    for (size_t t = 0; t < nt; ++t) {
        uint32_t a = idx[3 * t], b = idx[3 * t + 1], c = idx[3 * t + 2];
        if (a >= pts.size() || b >= pts.size() || c >= pts.size()) continue;
        V3 ab = pts[b] - pts[a], bc = pts[c] - pts[b], ca = pts[a] - pts[c];
        float l2 = dot(ab, ab) + dot(bc, bc) + dot(ca, ca);
        float q = l2 > 0 ? 6.9282032f * 0.5f * length(cross(ab, pts[c] - pts[a])) / l2 : 0.f;
        shape[t] = std::max(1e-6f, std::min(1.f, q));
    }
    auto cornerAngle = [&](size_t k) {
        size_t t = k / 3, j = k % 3;
        const V3& p = pts[idx[3 * t + j]];
        V3 e1 = pts[idx[3 * t + (j + 1) % 3]] - p, e2 = pts[idx[3 * t + (j + 2) % 3]] - p;
        float l = length(e1) * length(e2);
        return l > 0 ? std::acos(std::max(-1.f, std::min(1.f, dot(e1, e2) / l))) : 0.f;
    };
    const float cosCrease = creaseDeg_ > 0 ? std::cos(creaseDeg_ * 3.14159265f / 180.f) : -2.f;
    struct Vtx { float p[3], n[3], s; };
    std::vector<Vtx> v;
    v.reserve(pts.size() + pts.size() / 8);
    std::vector<uint32_t> out(idx.size());
    std::vector<std::pair<V3, uint32_t>> made;   // normals already made for the current vertex
    std::vector<float> angs;
    for (size_t i = 0; i < pts.size(); ++i) {
        made.clear();
        angs.clear();
        for (uint32_t r = start[i]; r < start[i + 1]; ++r) angs.push_back(cornerAngle(inc[r]) * shape[inc[r] / 3]);
        for (uint32_t q = start[i]; q < start[i + 1]; ++q) {
            size_t k = inc[q], t = k / 3;
            V3 n(0, 0, 0);
            for (uint32_t r = start[i]; r < start[i + 1]; ++r) {
                size_t u = inc[r] / 3;
                float d = dot(fn[u], fn[t]);
                if (std::fabs(d) < cosCrease && u != t) continue;
                n += (d < 0 ? -fn[u] : fn[u]) * angs[r - start[i]];
            }
            float l = length(n);
            n = l > 0 ? n * (1.f / l) : fn[t];
            uint32_t o = UINT32_MAX;
            for (auto& m : made) if (std::fabs(dot(m.first, n)) > 0.9995f) { o = m.second; break; }
            if (o == UINT32_MAX) {
                o = (uint32_t)v.size();
                made.push_back({n, o});
                v.push_back({{pts[i].x, pts[i].y, pts[i].z}, {n.x, n.y, n.z}, scalars && i < scalars->size() ? (*scalars)[i] : 0.f});
            }
            out[k] = o;
        }
    }
    idx.swap(out);
    g.vertexOf.assign(v.size(), 0);   // scalar updates go to every copy of a vertex
    for (size_t i = 0; i < pts.size(); ++i)
        for (uint32_t q = start[i]; q < start[i + 1]; ++q) g.vertexOf[idx[inc[q]]] = (uint32_t)i;
    glGenVertexArrays(1, &g.vao);
    glGenBuffers(1, &g.vbo);
    glGenBuffers(1, &g.ebo);
    glBindVertexArray(g.vao);
    glBindBuffer(GL_ARRAY_BUFFER, g.vbo);
    glBufferData(GL_ARRAY_BUFFER, v.size() * sizeof(Vtx), v.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)12);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)24);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * 4, idx.data(), GL_STATIC_DRAW);
    glBindVertexArray(0);
    g.indexCount = (int)idx.size();
    g.hasScalar = scalars != nullptr;
}

void Renderer::updateScalars(GpuMesh& g, const std::vector<float>& s) {
    if (!g.vbo) return;
    glBindBuffer(GL_ARRAY_BUFFER, g.vbo);
    // interleaved: write each scalar at offset 24 + i*28 (every copy of a vertex split at a crease)
    size_t n = g.vertexOf.empty() ? s.size() : g.vertexOf.size();
    for (size_t i = 0; i < n; ++i) {
        size_t src = g.vertexOf.empty() ? i : g.vertexOf[i];
        if (src < s.size()) glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)(i * 28 + 24), 4, &s[src]);
    }
    g.hasScalar = true;
}

void Renderer::begin(int w, int h, const Camera& cam) {
    w = std::max(8, w); h = std::max(8, h);
    ensureTargets(w, h);
    glBindFramebuffer(GL_FRAMEBUFFER, fboMs_);
    glViewport(0, 0, w, h);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(bgBottom.x, bgBottom.y, bgBottom.z, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    view_ = cam.view();
    proj_ = cam.proj((float)w / h);
    vp_ = proj_ * view_;
    eye_ = cam.eye();
    ortho_ = cam.ortho;
    // background gradient
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glUseProgram(progBg_);
    glUniform3f(glGetUniformLocation(progBg_, "uTop"), bgTop.x, bgTop.y, bgTop.z);
    glUniform3f(glGetUniformLocation(progBg_, "uBot"), bgBottom.x, bgBottom.y, bgBottom.z);
    glBindVertexArray(bgVao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_MULTISAMPLE);
}

void Renderer::drawMesh(const GpuMesh& g, const DrawStyle& s) {
    if (!g.vao || !g.indexCount) return;
    glUseProgram(progMesh_);
    M4 mv = view_ * s.model;
    M4 mvp = proj_ * mv;
    glUniformMatrix4fv(glGetUniformLocation(progMesh_, "uMVP"), 1, GL_FALSE, mvp.m);
    glUniformMatrix4fv(glGetUniformLocation(progMesh_, "uMV"), 1, GL_FALSE, mv.m);
    glUniform4f(glGetUniformLocation(progMesh_, "uColor"), s.color.x, s.color.y, s.color.z, s.alpha);
    glUniform1i(glGetUniformLocation(progMesh_, "uScalar"), s.scalar ? 1 : 0);
    glUniform2f(glGetUniformLocation(progMesh_, "uRange"), s.lo, s.hi);
    glUniform1f(glGetUniformLocation(progMesh_, "uMapRow"), ((int)s.map + 0.5f) / (float)colorMapCount());
    glUniform1i(glGetUniformLocation(progMesh_, "uLight"), s.lighting ? 1 : 0);
    glUniform1i(glGetUniformLocation(progMesh_, "uOrtho"), ortho_ ? 1 : 0);
    glUniform1f(glGetUniformLocation(progMesh_, "uBands"), s.bands);
    glUniform3f(glGetUniformLocation(progMesh_, "uHi"), s.highlight.x, s.highlight.y, s.highlight.z);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, mapTex_);
    glUniform1i(glGetUniformLocation(progMesh_, "uMap"), 0);
    bool blend = s.alpha < 0.999f;
    if (blend) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
    glDepthMask(s.depthWrite && !blend ? GL_TRUE : GL_FALSE);
    if (s.twoSided) glDisable(GL_CULL_FACE); else glEnable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.f, 1.f);
    if (s.depthOnly) glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glBindVertexArray(g.vao);
    if (!g.ranges.empty()) {
        // CAD exports often contain duplicated, nearly coincident shells (e.g. the tutorial bike's "...-shadow" parts):
        // give every region its own small depth bias so one of them wins everywhere instead of flickering speckles
        for (size_t r = 0; r < g.ranges.size(); ++r)
            if (s.regionVisible.empty() || r >= s.regionVisible.size() || s.regionVisible[r]) {
                glPolygonOffset(1.f, 1.f + 4.f * (float)r);
                glDrawElements(GL_TRIANGLES, g.ranges[r].second, GL_UNSIGNED_INT, (void*)(size_t)(g.ranges[r].first * 4));
            }
    } else {
        glDrawElements(GL_TRIANGLES, g.indexCount, GL_UNSIGNED_INT, nullptr);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    if (s.depthOnly) glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    if (blend) glDisable(GL_BLEND);
}

void Renderer::drawLines(const std::vector<LineVert>& lines, float width, bool depthTest) {
    if (lines.empty()) return;
    glUseProgram(progLine_);
    glUniformMatrix4fv(glGetUniformLocation(progLine_, "uVP"), 1, GL_FALSE, vp_.m);
    glUniform4f(glGetUniformLocation(progLine_, "uTint"), tint_[0], tint_[1], tint_[2], tint_[3]);
    glBindVertexArray(lineVao_);
    glBindBuffer(GL_ARRAY_BUFFER, lineVbo_);
    glBufferData(GL_ARRAY_BUFFER, lines.size() * sizeof(LineVert), lines.data(), GL_DYNAMIC_DRAW);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (!depthTest) glDisable(GL_DEPTH_TEST);
    glLineWidth(width);
    glDrawArrays(GL_LINES, 0, (GLsizei)lines.size());
    glLineWidth(1);
    if (!depthTest) glEnable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
}

void Renderer::drawTriangles(const std::vector<LineVert>& tris, bool depthTest, bool depthWrite) {
    if (tris.empty()) return;
    glUseProgram(progLine_);
    glUniformMatrix4fv(glGetUniformLocation(progLine_, "uVP"), 1, GL_FALSE, vp_.m);
    glUniform4f(glGetUniformLocation(progLine_, "uTint"), tint_[0], tint_[1], tint_[2], tint_[3]);
    glBindVertexArray(lineVao_);
    glBindBuffer(GL_ARRAY_BUFFER, lineVbo_);
    glBufferData(GL_ARRAY_BUFFER, tris.size() * sizeof(LineVert), tris.data(), GL_DYNAMIC_DRAW);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);
    if (!depthTest) glDisable(GL_DEPTH_TEST);
    glDepthMask(depthWrite ? GL_TRUE : GL_FALSE);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)tris.size());
    glDepthMask(GL_TRUE);
    if (!depthTest) glEnable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
}

unsigned Renderer::end() {
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fboMs_);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo_);
    glBlitFramebuffer(0, 0, w_, h_, 0, 0, w_, h_, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return tex_;
}

bool Renderer::readPixels(int w, int h, std::vector<unsigned char>& rgba) {
    if (!fbo_ || w != w_ || h != h_) return false;
    rgba.resize((size_t)w * h * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    // flip vertically
    std::vector<unsigned char> row(w * 4);
    for (int y = 0; y < h / 2; ++y) {
        memcpy(row.data(), &rgba[(size_t)y * w * 4], w * 4);
        memcpy(&rgba[(size_t)y * w * 4], &rgba[(size_t)(h - 1 - y) * w * 4], w * 4);
        memcpy(&rgba[(size_t)(h - 1 - y) * w * 4], row.data(), w * 4);
    }
    return true;
}

bool Renderer::project(const V3& p, float& x, float& y) const {
    float cx = vp_(0, 0) * p.x + vp_(0, 1) * p.y + vp_(0, 2) * p.z + vp_(0, 3);
    float cy = vp_(1, 0) * p.x + vp_(1, 1) * p.y + vp_(1, 2) * p.z + vp_(1, 3);
    float cw = vp_(3, 0) * p.x + vp_(3, 1) * p.y + vp_(3, 2) * p.z + vp_(3, 3);
    if (cw <= 1e-6f) return false;
    x = (cx / cw * 0.5f + 0.5f) * w_;
    y = (1 - (cy / cw * 0.5f + 0.5f)) * h_;
    return true;
}

void GpuLines::release() {
    if (vbo) glDeleteBuffers(1, &vbo);
    if (vao) glDeleteVertexArrays(1, &vao);
    vao = vbo = 0;
    count = 0;
}

void Renderer::uploadLines(GpuLines& g, const std::vector<LineVert>& lines) {
    g.release();
    if (lines.empty()) return;
    glGenVertexArrays(1, &g.vao);
    glGenBuffers(1, &g.vbo);
    glBindVertexArray(g.vao);
    glBindBuffer(GL_ARRAY_BUFFER, g.vbo);
    glBufferData(GL_ARRAY_BUFFER, lines.size() * sizeof(LineVert), lines.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(LineVert), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(LineVert), (void*)12);
    glBindVertexArray(0);
    g.count = (int)lines.size();
}

void Renderer::drawLines(const GpuLines& g, float width) {
    if (!g.vao || !g.count) return;
    glUseProgram(progLine_);
    glUniformMatrix4fv(glGetUniformLocation(progLine_, "uVP"), 1, GL_FALSE, vp_.m);
    glUniform4f(glGetUniformLocation(progLine_, "uTint"), tint_[0], tint_[1], tint_[2], tint_[3]);
    glBindVertexArray(g.vao);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glLineWidth(width);
    glDrawArrays(GL_LINES, 0, g.count);
    glLineWidth(1);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
}