#include "scene/Scene.h"
#include <glm/gtx/component_wise.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/rotate_vector.hpp>
#include <algorithm>
#include <cmath>
#include <cctype>
#include <unordered_map>

namespace cr {

// Key of a grid point. Mixed well: a plain xor of products gave (x, y) and (-x, -y) the same key, so two corners of a
// symmetric part could count as one point (wrong light) and a triangle as the copy of the one across (lost).
static uint64_t gridKey(glm::i64vec3 k) {
    auto mix = [](uint64_t v) { v += 0x9e3779b97f4a7c15ULL; v = (v ^ (v >> 30)) * 0xbf58476d1ce4e5b9ULL; v = (v ^ (v >> 27)) * 0x94d049bb133111ebULL; return v ^ (v >> 31); };
    return mix((uint64_t)k.x + mix((uint64_t)k.y + mix((uint64_t)k.z)));
}

void Part::computeBounds() {
    bmin = glm::vec3(1e30f); bmax = glm::vec3(-1e30f);
    for (auto& p : pos) { bmin = glm::min(bmin, p); bmax = glm::max(bmax, p); }
    if (pos.empty()) bmin = bmax = glm::vec3(0);
}

void Model::computeBounds() {
    bmin = glm::vec3(1e30f); bmax = glm::vec3(-1e30f);
    bool any = false;
    for (auto& p : parts) {
        if (p.pos.empty()) continue;
        // part transform applied to its box corners
        for (int c = 0; c < 8; ++c) {
            glm::vec3 q((c & 1) ? p.bmax.x : p.bmin.x, (c & 2) ? p.bmax.y : p.bmin.y, (c & 4) ? p.bmax.z : p.bmin.z);
            q = glm::vec3(p.xform * glm::vec4(q, 1));
            bmin = glm::min(bmin, q); bmax = glm::max(bmax, q);
        }
        any = true;
    }
    if (!any) bmin = bmax = glm::vec3(0);
}

void StudioLight::updateXform() {
    if (!aimed) return;
    float az = glm::radians(azimuth), el = glm::radians(elevation);
    glm::vec3 dir(std::cos(el) * std::sin(az), std::sin(el), std::cos(el) * std::cos(az));
    glm::vec3 pos = target + dir * distance;
    glm::vec3 up = std::abs(dir.y) > 0.98f ? glm::vec3(0, 0, -1) : glm::vec3(0, 1, 0);
    glm::mat4 m = glm::inverse(glm::lookAt(pos, target, up));
    m = m * glm::rotate(glm::mat4(1), glm::radians(roll), glm::vec3(0, 0, 1));
    xform = m;
}

void Decal::axes(glm::vec3& u, glm::vec3& v, glm::vec3& n) const {
    n = glm::normalize(normal);
    glm::vec3 upv = up - n * glm::dot(up, n);
    if (glm::length(upv) < 1e-4f) { upv = std::abs(n.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0); upv -= n * glm::dot(upv, n); }
    upv = glm::normalize(upv);
    glm::vec3 right = glm::normalize(glm::cross(upv, n));
    float a = glm::radians(rotation), c = std::cos(a), sn = std::sin(a);
    u = right * c + upv * sn;
    v = -right * sn + upv * c;
}

static glm::mat4 partPlacement(const Scene& s, int part) {
    return part >= 0 && part < (int)s.model.parts.size() ? s.model.parts[part].xform : glm::mat4(1.f);
}

void Scene::anchorDecals() {
    for (auto& d : decals) if (!d.anchored) { d.base = partPlacement(*this, d.part); d.anchored = true; }
}

bool Scene::placedDecal(const Decal& d, Decal& out) const {
    const glm::mat4 X = partPlacement(*this, d.part);
    out = d;
    if (!d.anchored || X == d.base) { out.base = X; out.anchored = true; return true; }
    const float k = std::cbrt(std::abs(glm::determinant(glm::mat3(X)))), kb = std::cbrt(std::abs(glm::determinant(glm::mat3(d.base))));
    if (k < 1e-6f || kb < 1e-6f) return false;
    const glm::mat4 M = X * glm::inverse(d.base); const glm::mat3 R(M); const float s = k / kb;
    out.pos = glm::vec3(M * glm::vec4(d.pos, 1.f));
    out.normal = glm::normalize(R * d.normal); out.up = glm::normalize(R * d.up);
    out.width *= s; out.height *= s; out.depth *= s;
    out.base = X;
    return true;
}

glm::vec3 Camera::position() const {
    float y = glm::radians(yaw), p = glm::radians(pitch);
    return target + dist * glm::vec3(std::cos(p) * std::sin(y), std::sin(p), std::cos(p) * std::cos(y));
}
glm::vec3 Camera::forward() const { return glm::normalize(target - position()); }
float Camera::vfov(float aspect) const {
    float hfov = 2.f * std::atan(18.f / focalLength);
    if (aspect < 1.5f) { // fit 24 mm height for narrow images
        return 2.f * std::atan(12.f / focalLength);
    }
    return 2.f * std::atan(std::tan(hfov * 0.5f) / aspect);
}
glm::mat4 Camera::view() const {
    glm::vec3 p = position();
    glm::vec3 up = std::abs(pitch) > 89.5f ? glm::vec3(0, 0, -1) : glm::vec3(0, 1, 0);
    return glm::lookAt(p, target, up);
}

int Scene::addMaterial(const Material& m) {
    auto mp = std::make_shared<Material>(m);
    mp->previewDirty = true;
    mp->previewTex = 0;
    materials.push_back(mp);
    touchMat();
    return (int)materials.size() - 1;
}

int Scene::findMaterial(const std::string& n) const {
    for (size_t i = 0; i < materials.size(); ++i) if (materials[i]->name == n) return (int)i;
    return -1;
}

void Scene::setupDefaultStudio() {
    setStudioScenery(*this, "");
    lights.clear();
    glm::vec3 c = (model.bmin + model.bmax) * 0.5f;
    glm::vec3 ext = model.bmax - model.bmin;
    float L = std::max({ext.x, ext.y, ext.z, 0.5f});
    glm::vec3 tgt(c.x, c.y * 0.9f, c.z);

    // key: a large overhead softbox, leaning toward the camera side
    StudioLight top; top.name = "Top Softbox"; top.type = LightType::Softbox;
    top.azimuth = -20; top.elevation = 68; top.distance = 1.3f * L + 0.8f;
    top.width = 1.5f * L; top.height = 0.8f * L; top.intensity = 7.f; top.target = tgt; top.edgeSoftness = 0.3f;
    top.visibleToCamera = false;
    top.updateXform(); lights.push_back(top);

    // a wide, soft panel on the camera side paints the long gradient reflections on the flanks
    StudioLight side; side.name = "Side Softbox"; side.type = LightType::Softbox;
    side.azimuth = 32; side.elevation = 14; side.distance = 1.5f * L + 0.8f;
    side.width = 1.8f * L; side.height = 0.6f * L; side.intensity = 3.5f; side.target = tgt;
    side.edgeSoftness = 0.6f; side.visibleToCamera = false; side.updateXform(); lights.push_back(side);

    // a tall strip behind the vehicle draws the rim / profile line
    StudioLight rim; rim.name = "Rim Strip"; rim.type = LightType::Strip;
    rim.azimuth = 150; rim.elevation = 25; rim.distance = 1.2f * L + 0.6f;
    rim.width = 0.2f * L; rim.height = 1.0f * L; rim.intensity = 18.f; rim.target = tgt;
    rim.edgeSoftness = 0.15f; rim.visibleToCamera = false; rim.updateXform(); lights.push_back(rim);

    floor = Floor{};
    floor.fadeRadius = 1.6f * L;
    env = Environment{};
    env.horizonColor = glm::vec3(0.012f);
    env.topColor = glm::vec3(0.02f);
    camera.yaw = -28.f; camera.pitch = 6.f;
    touchLights(); touchEnv();
}

void Scene::frameCamera() {
    glm::vec3 c = (model.bmin + model.bmax) * 0.5f;
    glm::vec3 ext = model.bmax - model.bmin;
    float r = 0.5f * glm::length(ext);
    if (r < 1e-3f) r = 1.f;
    camera.target = c;
    float vf = camera.vfov(16.f / 9.f);
    camera.dist = r / std::sin(vf * 0.5f) * 0.82f;
    camera.focusDist = camera.dist;
    touchCam();
}

bool splitWheel(const Part& w, float ratio, Part& rim, Part& tyre) {
    glm::vec3 ext = w.bmax - w.bmin, c = (w.bmin + w.bmax) * 0.5f;
    int axis = ext.x < ext.y ? (ext.x < ext.z ? 0 : 2) : (ext.y < ext.z ? 1 : 2);
    auto radial = [&](const glm::vec3& p) { glm::vec3 d = p - c; d[axis] = 0; return glm::length(d); };
    float R = 0;
    for (auto& p : w.pos) R = std::max(R, radial(p));
    if (R <= 0) return false;
    rim = Part{}; tyre = Part{};
    rim.name = w.name + " / Rim"; tyre.name = w.name + " / Tyre";
    rim.group = tyre.group = w.group;
    rim.importColor = tyre.importColor = w.importColor;
    rim.xform = tyre.xform = w.xform;
    std::vector<int> mapR(w.pos.size(), -1), mapT(w.pos.size(), -1);
    auto emit = [&](Part& dst, std::vector<int>& map, uint32_t i) {
        if (map[i] < 0) {
            map[i] = (int)dst.pos.size();
            dst.pos.push_back(w.pos[i]); dst.nrm.push_back(w.nrm[i]);
            if (!w.uv.empty()) dst.uv.push_back(w.uv[i]);
        }
        dst.idx.push_back((uint32_t)map[i]);
    };
    const size_t triN = w.idx.size() / 3;
    // classify whole CAD faces when we know them (robust against long sliver triangles), else triangles
    std::vector<uint32_t> starts = w.faceTriStart;
    if (starts.empty()) { starts.resize(triN); for (size_t i = 0; i < triN; ++i) starts[i] = (uint32_t)i; }
    starts.push_back((uint32_t)triN);
    for (size_t f = 0; f + 1 < starts.size(); ++f) {
        double sumR = 0, sumA = 0;
        for (uint32_t t = starts[f]; t < starts[f + 1]; ++t) {
            const glm::vec3 &a = w.pos[w.idx[t * 3]], &b = w.pos[w.idx[t * 3 + 1]], &d = w.pos[w.idx[t * 3 + 2]];
            double area = 0.5 * glm::length(glm::cross(b - a, d - a)) + 1e-12;
            sumR += area * radial((a + b + d) / 3.f); sumA += area;
        }
        bool isTyre = sumR / sumA > ratio * R;
        Part& dst = isTyre ? tyre : rim;
        auto& map = isTyre ? mapT : mapR;
        for (uint32_t t = starts[f]; t < starts[f + 1]; ++t) {
            emit(dst, map, w.idx[t * 3]); emit(dst, map, w.idx[t * 3 + 1]); emit(dst, map, w.idx[t * 3 + 2]);
        }
    }
    rim.computeBounds(); tyre.computeBounds();
    return !rim.idx.empty() && !tyre.idx.empty();
}

// Light directions for a mesh without CAD surfaces (STL, OBJ, faceted bodies).
// A single fixed angle cannot tell a real edge from a rounding made of facets: a tube that meets a cone at 31 degrees was
// smoothed over with a limit of 35, and the wrong light ran out into the long triangles beside the edge as dark spikes.
// So a bend between 12 degrees and creaseDeg is a real edge, unless one of its two flat facets bends on by a similar
// angle, the same way, to a facet of similar width: only that is a rounding made of facets.
void smoothNormals(Part& p, float creaseDeg) {
    const size_t nt = p.idx.size() / 3;
    if (nt == 0) return;
    const float lowDeg = 12.f;
    glm::vec3 ext = p.bmax - p.bmin;
    float q = std::max({ext.x, ext.y, ext.z, 1e-6f}) * 1e-6f;
    std::unordered_map<uint64_t, uint32_t> weld;
    std::vector<uint32_t> key(p.pos.size());
    for (size_t i = 0; i < p.pos.size(); ++i) {
        glm::i64vec3 k = glm::i64vec3(glm::round(p.pos[i] / q));
        uint64_t h = gridKey(k);
        key[i] = weld.emplace(h, (uint32_t)weld.size()).first->second;
    }
    std::vector<glm::vec3> fn(nt), un(nt);              // area weighted, unit (0 for a triangle without area)
    std::vector<float> area(nt);
    for (size_t t = 0; t < nt; ++t) {
        const glm::vec3 &a = p.pos[p.idx[t * 3]], &b = p.pos[p.idx[t * 3 + 1]], &c = p.pos[p.idx[t * 3 + 2]];
        glm::vec3 n = glm::cross(b - a, c - a);
        // keep the side the original normals pointed to
        glm::vec3 on = p.nrm.size() == p.pos.size() ? p.nrm[p.idx[t * 3]] + p.nrm[p.idx[t * 3 + 1]] + p.nrm[p.idx[t * 3 + 2]] : n;
        if (glm::dot(n, on) < 0) n = -n;
        fn[t] = n;
        float l = glm::length(n);
        un[t] = l > 1e-30f ? n / l : glm::vec3(0); area[t] = l * 0.5f;
    }
    auto K = [&](size_t t, int c) { return key[p.idx[t * 3 + c]]; };
    auto find = [](std::vector<uint32_t>& u, uint32_t i) { while (u[i] != i) { u[i] = u[u[i]]; i = u[i]; } return i; };
    auto join = [&](std::vector<uint32_t>& u, uint32_t a, uint32_t b) { a = find(u, a); b = find(u, b); if (a != b) u[std::max(a, b)] = std::min(a, b); };

    // ---- edges with their two faces
    struct HE { uint64_t k; uint32_t t; uint8_t c; };
    std::vector<HE> he; he.reserve(nt * 3);
    for (size_t t = 0; t < nt; ++t) for (int c = 0; c < 3; ++c) {
        uint32_t a = K(t, c), b = K(t, (c + 1) % 3);
        if (a != b) he.push_back({((uint64_t)std::min(a, b) << 32) | std::max(a, b), (uint32_t)t, (uint8_t)c});
    }
    std::sort(he.begin(), he.end(), [](const HE& a, const HE& b) { return a.k != b.k ? a.k < b.k : a.t < b.t; });
    struct Edge { uint32_t f, g; uint8_t cf; float ang; bool real; };
    std::vector<Edge> ed; ed.reserve(nt * 3 / 2);
    std::vector<uint8_t> open(weld.size(), 0);          // points where the mesh is not closed, or has triangles without area
    for (size_t i = 0; i < he.size();) {
        size_t j = i; while (j < he.size() && he[j].k == he[i].k) ++j;
        bool flat = false;
        for (size_t m = i; m < j; ++m) if (area[he[m].t] <= 0 || un[he[m].t] == glm::vec3(0)) flat = true;
        if (j - i < 2 || flat) open[(uint32_t)(he[i].k >> 32)] = open[(uint32_t)he[i].k] = 1;
        if (!flat) for (size_t m = i; m + 1 < j; ++m) {
            float ang = glm::degrees(std::acos(glm::clamp(glm::dot(un[he[m].t], un[he[m + 1].t]), -1.f, 1.f)));
            ed.push_back({he[m].t, he[m + 1].t, he[m].c, ang, ang > creaseDeg});
        }
        i = j;
    }
    // ---- flat facets made of several triangles, and the bends in question of every facet
    std::vector<uint32_t> reg(nt);
    for (size_t t = 0; t < nt; ++t) reg[t] = (uint32_t)t;
    for (auto& e : ed) if (e.ang < 1.f) join(reg, e.f, e.g);
    for (size_t t = 0; t < nt; ++t) reg[t] = find(reg, (uint32_t)t);
    struct Bend { uint32_t e, r, own, other; };
    std::vector<Bend> be;
    std::vector<glm::vec3> mid(ed.size()), dir(ed.size()); std::vector<float> len(ed.size(), 0.f), sgn(ed.size(), 0.f);
    auto centre = [&](uint32_t t) { return (p.pos[p.idx[t * 3]] + p.pos[p.idx[t * 3 + 1]] + p.pos[p.idx[t * 3 + 2]]) / 3.f; };
    for (size_t i = 0; i < ed.size(); ++i) {
        Edge& e = ed[i];
        if (e.ang <= lowDeg || e.ang > creaseDeg) continue;
        glm::vec3 a = p.pos[p.idx[e.f * 3 + e.cf]], b = p.pos[p.idx[e.f * 3 + (e.cf + 1) % 3]];
        mid[i] = (a + b) * .5f; len[i] = glm::length(b - a); dir[i] = len[i] > 0 ? (b - a) / len[i] : glm::vec3(0);
        sgn[i] = glm::dot(centre(e.g) - mid[i], un[e.f]) > 0 ? 1.f : -1.f;
        be.push_back({(uint32_t)i, reg[e.f], e.f, e.g}); be.push_back({(uint32_t)i, reg[e.g], e.g, e.f});
    }
    std::sort(be.begin(), be.end(), [](const Bend& a, const Bend& b) { return a.r != b.r ? a.r < b.r : a.e < b.e; });
    const float cosFlat = std::cos(glm::radians(1.f));
    auto goesOn = [&](uint32_t i, uint32_t t) {
        const uint32_t r = reg[t];
        auto it = std::lower_bound(be.begin(), be.end(), r, [](const Bend& b, uint32_t v) { return b.r < v; });
        int guard = 0;
        for (; it != be.end() && it->r == r && guard < 4096; ++it, ++guard) {
            uint32_t b = it->e;
            if (b == i || sgn[b] != sgn[i] || ed[b].ang < .5f * ed[i].ang) continue;
            if (std::abs(glm::dot(dir[b], dir[i])) <= .26f) continue;                              // runs across, not along
            if (glm::dot(un[it->own], un[t]) <= cosFlat) continue;                                  // a chain of small bends is not one flat facet
            float width = glm::length(glm::cross(mid[b] - mid[i], dir[i]));
            if (width < q * 10.f) continue;                                                         // another piece of the same straight edge
            if (2.f * area[it->other] / std::max(len[b], 1e-30f) < .25f * width) continue;          // the next facet is much narrower
            return true;
        }
        return false;
    };
    for (size_t i = 0; i < ed.size(); ++i)
        if (ed[i].ang > lowDeg && ed[i].ang <= creaseDeg) ed[i].real = !goesOn((uint32_t)i, ed[i].f) && !goesOn((uint32_t)i, ed[i].g);

    // ---- corners of a point share their light when their faces are joined by a bend that is no real edge
    std::vector<uint32_t> cor(nt * 3);
    for (size_t i = 0; i < cor.size(); ++i) cor[i] = (uint32_t)i;
    auto corner = [&](uint32_t t, uint32_t k) { for (int c = 0; c < 3; ++c) if (K(t, c) == k) return t * 3 + (uint32_t)c; return t * 3; };
    for (auto& e : ed) if (!e.real)
        for (int s = 0; s < 2; ++s) { uint32_t k = K(e.f, (e.cf + s) % 3); join(cor, corner(e.f, k), corner(e.g, k)); }
    // meshes with gaps: there the faces around a point are compared directly
    std::vector<std::vector<uint32_t>> around;
    std::unordered_map<uint32_t, uint32_t> slot;
    for (size_t i = 0; i < cor.size(); ++i) {
        uint32_t k = key[p.idx[i]];
        if (!open[k]) continue;
        auto it = slot.emplace(k, (uint32_t)around.size());
        if (it.second) around.emplace_back();
        around[it.first->second].push_back((uint32_t)i);
    }
    const float cosLow = std::cos(glm::radians(std::min(lowDeg, creaseDeg)));
    for (auto& v : around) if (v.size() < 512)
        for (size_t a = 0; a < v.size(); ++a) for (size_t b = a + 1; b < v.size(); ++b)
            if (glm::dot(un[v[a] / 3], un[v[b] / 3]) >= cosLow) join(cor, v[a], v[b]);
    std::vector<glm::vec3> sum(nt * 3, glm::vec3(0));
    for (size_t i = 0; i < cor.size(); ++i) sum[find(cor, (uint32_t)i)] += fn[i / 3];

    const float cosC = std::cos(glm::radians(creaseDeg));
    std::vector<glm::vec3> pos2, nrm2; std::vector<glm::vec2> uv2;
    std::vector<uint32_t> idx2(nt * 3);
    pos2.reserve(nt * 3); nrm2.reserve(nt * 3);
    bool uv = p.uv.size() == p.pos.size();
    std::unordered_map<uint64_t, uint32_t> outMap;      // (welded point, light direction) -> new index
    for (size_t i = 0; i < nt * 3; ++i) {
        uint32_t vi = p.idx[i], k = key[vi];
        glm::vec3 f = un[i / 3], n = sum[find(cor, (uint32_t)i)];
        float l = glm::length(n);
        n = l > 0 ? n / l : f;
        if (f != glm::vec3(0) && glm::dot(n, f) < cosC) n = f;                                      // never further from the face than creaseDeg
        if (n == glm::vec3(0)) n = glm::vec3(0, 0, 1);
        glm::ivec3 qn = glm::ivec3(glm::round(n * 1000.f));                                         // share identical results
        uint64_t h = ((uint64_t)k << 33) ^ ((uint64_t)(qn.x + 1024) << 22) ^ ((uint64_t)(qn.y + 1024) << 11) ^ (uint64_t)(qn.z + 1024);
        auto it = outMap.find(h);
        if (it == outMap.end()) {
            it = outMap.emplace(h, (uint32_t)pos2.size()).first;
            pos2.push_back(p.pos[vi]); nrm2.push_back(n);
            if (uv) uv2.push_back(p.uv[vi]);
        }
        idx2[i] = it->second;
    }
    p.pos = std::move(pos2); p.nrm = std::move(nrm2); p.idx = std::move(idx2);
    p.uv = uv ? std::move(uv2) : std::vector<glm::vec2>{};
}

size_t removeDuplicateTriangles(Part& p) {
    const size_t nt = p.idx.size() / 3;
    if (nt == 0) return 0;
    glm::vec3 ext = p.bmax - p.bmin;
    float q = std::max({ext.x, ext.y, ext.z, 1e-6f}) * 2e-6f;
    auto vkey = [&](uint32_t i) {
        glm::i64vec3 k = glm::i64vec3(glm::round(p.pos[i] / q));
        return gridKey(k);
    };
    std::unordered_map<uint64_t, uint32_t> seen;
    seen.reserve(nt * 2);
    std::vector<uint32_t> keep;
    keep.reserve(p.idx.size());
    std::vector<uint32_t> newStarts;
    size_t fi = 0, removed = 0;
    for (size_t t = 0; t < nt; ++t) {
        while (fi < p.faceTriStart.size() && p.faceTriStart[fi] == t) { newStarts.push_back((uint32_t)(keep.size() / 3)); ++fi; }
        uint64_t k[3] = {vkey(p.idx[t * 3]), vkey(p.idx[t * 3 + 1]), vkey(p.idx[t * 3 + 2])};
        std::sort(k, k + 3);
        uint64_t h = k[0] * 0x9E3779B97F4A7C15ull ^ (k[1] + 0x632BE59BD9B4E019ull) * 0xC2B2AE3D27D4EB4Full ^ (k[2] << 1);
        if (!seen.emplace(h, (uint32_t)t).second) { ++removed; continue; }
        keep.insert(keep.end(), {p.idx[t * 3], p.idx[t * 3 + 1], p.idx[t * 3 + 2]});
    }
    if (removed) { p.idx = std::move(keep); p.faceTriStart = std::move(newStarts); }
    return removed;
}

size_t removeDuplicateFaces(Model& m, std::string* report) {
    // face signature: area-weighted centroid + area. Smaller parts are registered first, so when a
    // big merged body carries copies of other parts (seen in STEP files converted from IGES), the copies
    // are removed from the big body and the dedicated part keeps its faces.
    struct F { glm::dvec3 c; double area; int part; };
    std::vector<int> order(m.parts.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = (int)i;
    std::sort(order.begin(), order.end(), [&](int a, int b) { return m.parts[a].triCount() < m.parts[b].triCount(); });
    glm::vec3 bmin(1e30f), bmax(-1e30f);
    for (auto& p : m.parts) for (auto& v : p.pos) { bmin = glm::min(bmin, v); bmax = glm::max(bmax, v); }
    glm::vec3 ext = bmax - bmin;
    const double q = std::max({ext.x, ext.y, ext.z, 1e-6f}) * 1e-4;
    std::unordered_map<uint64_t, std::vector<F>> grid;
    auto cellKey = [&](glm::i64vec3 k) { return gridKey(k); };
    size_t total = 0;
    for (int pi : order) {
        Part& p = m.parts[pi];
        if (p.faceTriStart.empty() || p.idx.empty()) continue;
        std::vector<uint32_t> st = p.faceTriStart;
        st.push_back((uint32_t)(p.idx.size() / 3));
        std::vector<char> drop(st.size() - 1, 0);
        std::vector<F> mine;
        size_t removed = 0;
        for (size_t f = 0; f + 1 < st.size(); ++f) {
            glm::dvec3 c(0); double A = 0;
            for (uint32_t t = st[f]; t < st[f + 1]; ++t) {
                glm::dvec3 a = p.pos[p.idx[t * 3]], b = p.pos[p.idx[t * 3 + 1]], d = p.pos[p.idx[t * 3 + 2]];
                double ar = 0.5 * glm::length(glm::cross(b - a, d - a));
                c += ar * (a + b + d) / 3.0; A += ar;
            }
            if (A <= 0) continue;
            c /= A;
            glm::i64vec3 k = glm::i64vec3(glm::floor(c / q));
            bool dup = false;
            for (int dx = -1; dx <= 1 && !dup; ++dx) for (int dy = -1; dy <= 1 && !dup; ++dy) for (int dz = -1; dz <= 1 && !dup; ++dz) {
                auto it = grid.find(cellKey(k + glm::i64vec3(dx, dy, dz)));
                if (it == grid.end()) continue;
                for (auto& g : it->second)
                    if (glm::length(g.c - c) < q && std::abs(g.area - A) < 0.01 * std::max(g.area, A)) { dup = true; break; }
            }
            if (dup) { drop[f] = 1; ++removed; continue; }
            mine.push_back({c, A, pi});
        }
        for (auto& f : mine) grid[cellKey(glm::i64vec3(glm::floor(f.c / q)))].push_back(f);
        if (!removed) continue;
        total += removed;
        if (report) *report += p.name + ": " + std::to_string(removed) + " duplicate faces removed\n";
        std::vector<uint32_t> idx, ns;
        for (size_t f = 0; f + 1 < st.size(); ++f) {
            if (drop[f]) continue;
            ns.push_back((uint32_t)(idx.size() / 3));
            idx.insert(idx.end(), p.idx.begin() + st[f] * 3, p.idx.begin() + st[f + 1] * 3);
        }
        p.idx = std::move(idx); p.faceTriStart = std::move(ns);
    }
    // drop parts that became empty
    m.parts.erase(std::remove_if(m.parts.begin(), m.parts.end(), [](const Part& p) { return p.idx.empty(); }), m.parts.end());
    return total;
}

static double pointTriDist(const glm::dvec3& p, const glm::dvec3& a, const glm::dvec3& b, const glm::dvec3& c) {
    // Ericson, Real-Time Collision Detection 5.1.5
    glm::dvec3 ab = b - a, ac = c - a, ap = p - a;
    double d1 = glm::dot(ab, ap), d2 = glm::dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return glm::length(p - a);
    glm::dvec3 bp = p - b; double d3 = glm::dot(ab, bp), d4 = glm::dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return glm::length(p - b);
    double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) { double v = d1 / (d1 - d3); return glm::length(p - (a + v * ab)); }
    glm::dvec3 cp = p - c; double d5 = glm::dot(ab, cp), d6 = glm::dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return glm::length(p - c);
    double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) { double w = d2 / (d2 - d6); return glm::length(p - (a + w * ac)); }
    double va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) { double w = (d4 - d3) / ((d4 - d3) + (d5 - d6)); return glm::length(p - (b + w * (c - b))); }
    double den = 1.0 / (va + vb + vc), v = vb * den, w = vc * den;
    return glm::length(p - (a + ab * v + ac * w));
}

size_t removeOverlappingTriangles(Model& m, std::string* report) {
    std::vector<int> order(m.parts.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = (int)i;
    std::sort(order.begin(), order.end(), [&](int a, int b) { return m.parts[a].triCount() < m.parts[b].triCount(); });
    glm::vec3 bmin(1e30f), bmax(-1e30f);
    for (auto& p : m.parts) for (auto& v : p.pos) { bmin = glm::min(bmin, v); bmax = glm::max(bmax, v); }
    glm::vec3 ext = bmax - bmin;
    const double L = std::max({ext.x, ext.y, ext.z, 1e-6f});
    const double tol = L * 8e-4;              // ~0.5 mm on a 2 m vehicle
    const double cell = L * 4e-3;
    struct T { int part; uint32_t tri; };
    std::unordered_map<uint64_t, std::vector<T>> grid;
    auto key = [&](glm::i64vec3 k) { return gridKey(k); };
    auto insertTri = [&](int pi, uint32_t t) {
        const Part& p = m.parts[pi];
        glm::dvec3 a = p.pos[p.idx[t * 3]], b = p.pos[p.idx[t * 3 + 1]], c = p.pos[p.idx[t * 3 + 2]];
        glm::dvec3 lo = glm::min(a, glm::min(b, c)) - tol, hi = glm::max(a, glm::max(b, c)) + tol;
        glm::i64vec3 k0 = glm::i64vec3(glm::floor(lo / cell)), k1 = glm::i64vec3(glm::floor(hi / cell));
        if (glm::compMul(glm::dvec3(k1 - k0 + glm::i64vec3(1))) > 512) return; // huge triangle: skip the index
        for (int64_t x = k0.x; x <= k1.x; ++x) for (int64_t y = k0.y; y <= k1.y; ++y) for (int64_t z = k0.z; z <= k1.z; ++z)
            grid[key({x, y, z})].push_back({pi, t});
    };
    size_t total = 0;
    for (size_t oi = 0; oi < order.size(); ++oi) {
        int pi = order[oi];
        Part& p = m.parts[pi];
        const size_t nt = p.idx.size() / 3;
        std::vector<char> drop(nt, 0);
        size_t removed = 0;
        if (oi > 0) {
            for (size_t t = 0; t < nt; ++t) {
                glm::dvec3 a = p.pos[p.idx[t * 3]], b = p.pos[p.idx[t * 3 + 1]], c = p.pos[p.idx[t * 3 + 2]];
                glm::dvec3 n = glm::cross(b - a, c - a);
                double nl = glm::length(n);
                if (nl <= 0) continue;
                n /= nl;
                glm::dvec3 cen = (a + b + c) / 3.0;
                auto it = grid.find(key(glm::i64vec3(glm::floor(cen / cell))));
                if (it == grid.end()) continue;
                // all three corners and the centroid must lie on a smaller part's surface
                int onSurface = 0;
                for (const glm::dvec3& q : {cen, a, b, c}) {
                    auto jt = grid.find(key(glm::i64vec3(glm::floor(q / cell))));
                    if (jt == grid.end()) break;
                    bool hit = false;
                    for (auto& o : jt->second) {
                        const Part& op = m.parts[o.part];
                        glm::dvec3 oa = op.pos[op.idx[o.tri * 3]], ob = op.pos[op.idx[o.tri * 3 + 1]], oc = op.pos[op.idx[o.tri * 3 + 2]];
                        glm::dvec3 on = glm::cross(ob - oa, oc - oa);
                        double ol = glm::length(on);
                        if (ol <= 0 || std::abs(glm::dot(on / ol, n)) < 0.9) continue;
                        if (pointTriDist(q, oa, ob, oc) < tol) { hit = true; break; }
                    }
                    if (!hit) break;
                    ++onSurface;
                }
                if (onSurface == 4) { drop[t] = 1; ++removed; }
            }
        }
        if (removed) {
            std::vector<uint32_t> idx; idx.reserve(p.idx.size());
            std::vector<uint32_t> remap(nt + 1, 0);
            for (size_t t = 0; t < nt; ++t) {
                remap[t] = (uint32_t)(idx.size() / 3);
                if (!drop[t]) idx.insert(idx.end(), {p.idx[t * 3], p.idx[t * 3 + 1], p.idx[t * 3 + 2]});
            }
            remap[nt] = (uint32_t)(idx.size() / 3);
            for (auto& f : p.faceTriStart) f = remap[std::min<size_t>(f, nt)];
            p.idx = std::move(idx);
            total += removed;
            if (report) *report += p.name + ": " + std::to_string(removed) + " triangles overlapping smaller parts removed\n";
        }
        for (uint32_t t = 0; t < p.idx.size() / 3; ++t) insertTri(pi, t);
    }
    m.parts.erase(std::remove_if(m.parts.begin(), m.parts.end(), [](const Part& p) { return p.idx.empty(); }), m.parts.end());
    return total;
}

std::string cleanPartName(std::string n) {
    // "fairing:1 / Body2" -> "fairing / Body2"
    for (size_t p = n.find(':'); p != std::string::npos; p = n.find(':', p)) {
        size_t e = p + 1;
        while (e < n.size() && std::isdigit((unsigned char)n[e])) ++e;
        if (e > p + 1) n.erase(p, e - p); else ++p;
    }
    return n;
}

// Tanner Helland approximation, normalised so 6500 K is white
glm::vec3 kelvinToRGB(float k) {
    auto calc = [](float t) {
        t /= 100.f;
        float r, g, b;
        if (t <= 66) { r = 255; g = 99.4708025861f * std::log(t) - 161.1195681661f; }
        else { r = 329.698727446f * std::pow(t - 60, -0.1332047592f); g = 288.1221695283f * std::pow(t - 60, -0.0755148492f); }
        if (t >= 66) b = 255; else if (t <= 19) b = 0; else b = 138.5177312231f * std::log(t - 10) - 305.0447927307f;
        return glm::clamp(glm::vec3(r, g, b) / 255.f, 0.f, 1.f);
    };
    glm::vec3 c = calc(std::clamp(k, 1000.f, 40000.f));
    glm::vec3 w = calc(6500.f);
    c = glm::pow(c, glm::vec3(2.2f)) / glm::pow(w, glm::vec3(2.2f));
    return c / std::max({c.x, c.y, c.z});
}

} // namespace cr
