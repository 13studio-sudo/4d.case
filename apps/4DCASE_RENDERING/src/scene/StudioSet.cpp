// 3D scenery for the photo studios, made in code: nothing to load, scales with the vehicle.
// Local frame: metres for a 4.7 m car, origin on the floor under the vehicle, +X towards the vehicle's nose, Y up.
#include "scene/Scene.h"
#include <algorithm>
#include <cmath>
#include <functional>

namespace cr {
namespace {
using glm::vec2; using glm::vec3; using glm::mat4;
constexpr float kPi = 3.14159265f;

enum Mat { Sheet, Steel, White, Seam, DarkGlass, Tyre, GearMetal, Burnt, Lamp, RedGlow, Plaster, Dark, kMats };

struct Builder {
    SetMesh& m;
    mat4 T{1.f};
    std::vector<Part> p;
    explicit Builder(SetMesh& mesh) : m(mesh), p(kMats) {}
    uint32_t vert(int mat, vec3 v, vec3 n) {
        Part& q = p[mat];
        q.pos.push_back(vec3(T * glm::vec4(v, 1)));
        q.nrm.push_back(glm::normalize(glm::mat3(T) * n));       // rigid + uniform scale only
        return (uint32_t)q.pos.size() - 1;
    }
    void quad(int mat, vec3 a, vec3 b, vec3 c, vec3 d) {
        vec3 n = glm::cross(b - a, d - a);
        if (glm::length(n) < 1e-9f) n = glm::cross(c - b, d - b);
        if (glm::length(n) < 1e-9f) return;
        n = glm::normalize(n);
        uint32_t i = vert(mat, a, n); vert(mat, b, n); vert(mat, c, n); vert(mat, d, n);
        for (uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) p[mat].idx.push_back(i + k);
    }
    // a box between two points: w along `side`, h along the third axis
    void beam(int mat, vec3 a, vec3 b, float w, float h, vec3 up = vec3(0, 1, 0)) {
        vec3 d = b - a;
        if (glm::length(d) < 1e-6f) return;
        d = glm::normalize(d);
        if (std::abs(glm::dot(d, up)) > 0.98f) up = std::abs(d.x) < 0.9f ? vec3(1, 0, 0) : vec3(0, 0, 1);
        vec3 s = glm::normalize(glm::cross(d, up)) * (w * 0.5f), t = glm::normalize(glm::cross(s, d)) * (h * 0.5f);
        vec3 c[8] = {a - s - t, a + s - t, a + s + t, a - s + t, b - s - t, b + s - t, b + s + t, b - s + t};
        quad(mat, c[0], c[3], c[2], c[1]); quad(mat, c[4], c[5], c[6], c[7]);
        quad(mat, c[0], c[1], c[5], c[4]); quad(mat, c[3], c[7], c[6], c[2]);
        quad(mat, c[1], c[2], c[6], c[5]); quad(mat, c[0], c[4], c[7], c[3]);
    }
    // smooth surface f(u, v) over the given stations; wrap: the last v column meets the first
    void grid(const std::vector<float>& us, const std::vector<float>& vs, bool wrap, const std::function<vec3(float, float)>& f,
              const std::function<int(float, float)>& matOf) {
        size_t nu = us.size(), nv = vs.size();
        std::vector<vec3> P(nu * nv), N(nu * nv, vec3(0));
        for (size_t i = 0; i < nu; ++i) for (size_t j = 0; j < nv; ++j) P[i * nv + j] = f(us[i], vs[j]);
        auto at = [&](size_t i, size_t j) { return i * nv + j; };
        for (size_t i = 0; i + 1 < nu; ++i) for (size_t j = 0; j + 1 < nv; ++j) {
            vec3 n = glm::cross(P[at(i + 1, j + 1)] - P[at(i, j)], P[at(i, j + 1)] - P[at(i + 1, j)]);
            N[at(i, j)] += n; N[at(i + 1, j)] += n; N[at(i, j + 1)] += n; N[at(i + 1, j + 1)] += n;
        }
        if (wrap) for (size_t i = 0; i < nu; ++i) { vec3 n = N[at(i, 0)] + N[at(i, nv - 1)]; N[at(i, 0)] = N[at(i, nv - 1)] = n; }
        for (auto& n : N) n = glm::length(n) > 1e-12f ? glm::normalize(n) : vec3(0, 1, 0);
        for (size_t i = 0; i + 1 < nu; ++i) for (size_t j = 0; j + 1 < nv; ++j) {
            int mt = matOf(0.5f * (us[i] + us[i + 1]), 0.5f * (vs[j] + vs[j + 1]));
            if (mt < 0) continue;
            size_t q[4] = {at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)};
            uint32_t b = 0;
            for (int c = 0; c < 4; ++c) { uint32_t id = vert(mt, P[q[c]], N[q[c]]); if (c == 0) b = id; }
            for (uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) p[mt].idx.push_back(b + k);
        }
    }
    static std::vector<float> steps(float a, float b, int n) { std::vector<float> r; for (int i = 0; i <= n; ++i) r.push_back(a + (b - a) * i / n); return r; }
    // round tube between two points (open ends), radius may change
    void tube(int mat, vec3 a, vec3 b, float ra, float rb, int n = 16) {
        vec3 d = glm::normalize(b - a), u = glm::normalize(glm::cross(d, std::abs(d.y) < 0.9f ? vec3(0, 1, 0) : vec3(1, 0, 0))), v = glm::cross(d, u);
        grid({0.f, 1.f}, steps(0, 2 * kPi, n), true, [&](float t, float w) { float r = ra + (rb - ra) * t; return a + (b - a) * t + (u * std::cos(w) + v * std::sin(w)) * r; },
             [&](float, float) { return mat; });
    }
    void disc(int mat, vec3 c, vec3 n, float r, int k = 24) {
        vec3 u = glm::normalize(glm::cross(n, std::abs(n.y) < 0.9f ? vec3(0, 1, 0) : vec3(1, 0, 0))), v = glm::cross(n, u);
        grid({0.f, r}, steps(0, 2 * kPi, k), true, [&](float q, float w) { return c + (u * std::cos(w) + v * std::sin(w)) * q; }, [&](float, float) { return mat; });
    }
    // wheel around the Z axis
    void wheel(vec3 c, float R, float w) {
        const vec2 prof[] = {{0.52f, 0.36f}, {0.56f, 0.46f}, {0.72f, 0.50f}, {0.88f, 0.47f}, {0.97f, 0.36f}, {1.f, 0.18f}, {1.f, -0.18f},
                             {0.97f, -0.36f}, {0.88f, -0.47f}, {0.72f, -0.50f}, {0.56f, -0.46f}, {0.52f, -0.36f}};
        std::vector<float> is; for (int i = 0; i < 12; ++i) is.push_back((float)i);
        grid(is, steps(0, 2 * kPi, 40), true, [&](float i, float a) { vec2 q = prof[(int)(i + 0.5f)]; return c + vec3(std::cos(a) * q.x * R, std::sin(a) * q.x * R, q.y * w); },
             [](float, float) { return (int)Tyre; });
        for (float s : {-1.f, 1.f}) {
            disc(GearMetal, c + vec3(0, 0, s * w * 0.26f), vec3(0, 0, s), R * 0.54f);
            tube(GearMetal, c + vec3(0, 0, s * w * 0.26f), c + vec3(0, 0, s * w * 0.46f), R * 0.2f, R * 0.16f);
            disc(Dark, c + vec3(0, 0, s * w * 0.46f), vec3(0, 0, s), R * 0.16f);
        }
    }
};

// ------------------------------------------------------------------ the jet: a slender delta-wing airliner
// s: metres from the nose along the body; jet frame: x = 40 - s (the main gear is the origin), y up from the ground
constexpr float kJetScale = 0.8f;
struct Jet {
    static float radius(float s) {
        if (s < 13.f) return std::pow(std::sin(0.5f * kPi * std::max(s, 0.f) / 13.f), 0.85f);
        if (s < 42.f) return 1.f;
        float t = (s - 42.f) / 19.7f; return 1.f - 0.985f * std::pow(t, 1.8f);
    }
    static float mid(float s) { return s < 13.f ? 6.6f - 0.75f * (1 - s / 13.f) * (1 - s / 13.f) : (s < 42.f ? 6.6f : 6.6f + 1.2f * std::pow((s - 42.f) / 19.7f, 2.f)); }
    static float lead(float b) {   // leading edge station at half span b
        static const vec2 e[] = {{0.f, 12.f}, {1.2f, 14.5f}, {2.2f, 20.f}, {4.0f, 28.f}, {6.6f, 36.f}, {9.0f, 42.f}, {11.9f, 48.f}, {12.8f, 51.f}};
        for (int i = 0; i < 7; ++i) if (b <= e[i + 1].x) {      // Catmull-Rom through the ogee
            float t = (b - e[i].x) / (e[i + 1].x - e[i].x);
            auto g = [&](int k) { k = std::clamp(k, 0, 7); int a = std::max(k - 1, 0), c = std::min(k + 1, 7); return (e[c].y - e[a].y) / (e[c].x - e[a].x); };
            float h = e[i + 1].x - e[i].x, t2 = t * t, t3 = t2 * t;
            return (2 * t3 - 3 * t2 + 1) * e[i].y + (t3 - 2 * t2 + t) * h * g(i) + (-2 * t3 + 3 * t2) * e[i + 1].y + (t3 - t2) * h * g(i + 1);
        }
        return 51.f;
    }
    static float wingY(float b) { return 5.55f - 0.0022f * b * b; }
};

void buildJet(Builder& B) {
    auto P = [](float s, float y, float z) { return vec3(40.f - s, y, z); };
    // body
    std::vector<float> ss; for (int i = 0; i <= 26; ++i) ss.push_back(13.f * std::pow(i / 26.f, 1.35f));
    for (float s = 14.f; s <= 61.6f; s += 0.8f) ss.push_back(s);
    ss.push_back(61.65f);
    const float rings[] = {5.2f, 10.4f, 15.7f, 20.9f, 26.2f, 31.4f, 36.7f, 41.9f, 47.3f, 52.4f};
    for (float r : rings) { ss.push_back(r); ss.push_back(r + 0.03f); }
    std::sort(ss.begin(), ss.end());
    std::vector<float> th = Builder::steps(0, 2 * kPi, 56);
    const float seams[] = {0.62f, 1.9f, 2 * kPi - 0.62f, 2 * kPi - 1.9f, kPi - 0.35f, kPi + 0.35f};
    for (float a : seams) { th.push_back(a - 0.007f); th.push_back(a + 0.007f); }
    std::sort(th.begin(), th.end());
    B.grid(ss, th, true, [&](float s, float a) { float r = Jet::radius(s); return P(s, Jet::mid(s) + 1.65f * r * std::cos(a), 1.44f * r * std::sin(a)); },
           [&](float s, float a) {
               float up = std::min(a, 2 * kPi - a);
               if (s > 7.5f && s < 9.0f && up > 0.10f && up < 1.15f) return (int)DarkGlass;
               for (float r : rings) if (s > r && s < r + 0.03f) return (int)Seam;
               for (float q : seams) if (std::abs(a - q) < 0.006f && s > 5.f && s < 58.f) return (int)Seam;
               return (int)White;
           });
    for (float s = 14.2f; s < 44.f; s += 0.54f) for (float sd : {-1.f, 1.f}) {      // cabin windows
        float z = 1.44f * std::sqrt(1.f - (0.42f / 1.65f) * (0.42f / 1.65f));
        B.beam(DarkGlass, P(s, 6.92f, sd * z), P(s, 7.12f, sd * z), 0.14f, 0.02f, vec3(0, 0, 1));
    }
    // wing
    std::vector<float> bs = Builder::steps(0, 12.8f, 40), cs;
    for (int i = 0; i <= 22; ++i) cs.push_back(0.5f - 0.5f * std::cos(kPi * i / 22.f));
    cs.push_back(0.905f); cs.push_back(0.907f); cs.push_back(0.62f); cs.push_back(0.6215f); cs.push_back(0.33f); cs.push_back(0.3315f);
    std::sort(cs.begin(), cs.end());
    for (float q : {2.6f, 5.4f, 8.2f, 10.6f}) { bs.push_back(q); bs.push_back(q + 0.03f); }
    std::sort(bs.begin(), bs.end());
    for (float sd : {-1.f, 1.f}) for (float ud : {-1.f, 1.f})
        B.grid(bs, cs, false, [&](float b, float c) {
                   float l = Jet::lead(b), t = 53.2f - 0.06f * b, ch = std::max(t - l, 0.f);
                   float th2 = std::min(0.42f, 0.022f * ch + 0.02f) * std::pow(std::max(4 * c * (1 - c), 0.f), 0.6f);
                   return P(l + ch * c, Jet::wingY(b) + ud * th2 - 0.28f * std::pow(1 - c, 3.f), sd * b);
               },
               [&](float b, float c) {
                   if ((c > 0.905f && c < 0.907f) || (c > 0.62f && c < 0.6215f) || (c > 0.33f && c < 0.3315f)) return (int)Seam;
                   for (float q : {2.6f, 5.4f, 8.2f, 10.6f}) if (b > q && b < q + 0.03f) return (int)Seam;
                   return (int)White;
               });
    // fin
    for (float sd : {-1.f, 1.f})
        B.grid(Builder::steps(0, 1, 14), cs, false, [&](float h, float c) {
                   float l = 45.5f + 12.2f * std::pow(h, 0.82f), t = 59.6f + 1.2f * h, th2 = (0.26f - 0.15f * h) * std::pow(std::max(4 * c * (1 - c), 0.f), 0.6f);
                   return P(l + (t - l) * c, 7.6f + 6.0f * h, sd * th2);
               }, [](float, float c) { return c > 0.62f && c < 0.6215f ? (int)Seam : (int)White; });
    // engine boxes under the wing, two engines each
    for (float sd : {-1.f, 1.f}) {
        const float zc = sd * 5.2f, y1 = 5.45f, y0 = 3.55f, hw = 1.95f;
        auto sect = [&](float s, float a, float k) {      // rounded box section
            float ex = 0.22f, ca = std::cos(a), sa = std::sin(a);
            float x = std::copysign(std::pow(std::abs(ca), ex), ca) * hw * k, y = std::copysign(std::pow(std::abs(sa), ex), sa) * 0.5f * (y1 - y0) * k;
            float cut = sa < 0 ? (s < 40.f ? (40.f - s) * 0.42f * -sa : 0.f) : 0.f;    // the lower lip sits further back
            return P(s + cut, 0.5f * (y0 + y1) + y, zc + x);
        };
        std::vector<float> ps = {38.4f, 38.45f, 39.f, 40.f, 43.f, 43.03f, 46.5f, 46.53f, 50.f, 50.03f, 51.6f};
        B.grid(ps, Builder::steps(0, 2 * kPi, 72), true, [&](float s, float a) { return sect(s, a, 1.f - (s > 50.f ? 0.05f * (s - 50.f) : 0.f)); },
               [](float s, float) { return (s > 43.f && s < 43.03f) || (s > 46.5f && s < 46.53f) || (s > 50.f && s < 50.03f) ? (int)Seam : (s > 46.53f ? (int)Burnt : (int)White); });
        B.grid({38.4f, 39.5f, 42.f}, Builder::steps(0, 2 * kPi, 72), true, [&](float s, float a) { return sect(s, a, 0.95f); }, [](float, float) { return (int)Dark; });
        B.quad(Dark, P(42.f, y0, zc - hw), P(42.f, y0, zc + hw), P(42.f, y1, zc + hw), P(42.f, y1, zc - hw));
        B.quad(Burnt, P(51.5f, y0 + 0.1f, zc - hw * 0.9f), P(51.5f, y0 + 0.1f, zc + hw * 0.9f), P(51.5f, y1 - 0.1f, zc + hw * 0.9f), P(51.5f, y1 - 0.1f, zc - hw * 0.9f));
        B.beam(White, P(38.8f, 0.5f * (y0 + y1), zc), P(42.f, 0.5f * (y0 + y1), zc), 0.12f, y1 - y0 - 0.06f);
        for (float e : {-1.f, 1.f}) {
            const float z = zc + e * 0.95f, y = 4.5f;
            B.quad(RedGlow, P(41.9f, y - 0.55f, z - 0.55f), P(41.9f, y - 0.55f, z + 0.55f), P(41.9f, y + 0.55f, z + 0.55f), P(41.9f, y + 0.55f, z - 0.55f));
            B.tube(Burnt, P(51.0f, y, z), P(54.0f, y, z), 0.92f, 0.86f, 40);                 // nozzle: outside, inside, rim
            B.tube(Burnt, P(51.6f, y, z), P(54.0f, y, z), 0.70f, 0.82f, 40);
            B.tube(GearMetal, P(54.0f, y, z), P(54.02f, y, z), 0.86f, 0.82f, 40);
            B.disc(Dark, P(51.62f, y, z), vec3(-1, 0, 0), 0.71f, 40);                        // the dark hollow with a cone in it
            B.tube(Burnt, P(51.65f, y, z), P(52.4f, y, z), 0.26f, 0.02f, 24);
            for (int k = 0; k < 20; ++k) {                                                  // petals inside
                float a = 2 * kPi * k / 20; vec3 r(0, std::cos(a), std::sin(a));
                B.beam(Dark, P(51.8f, y, z) + r * 0.70f, P(53.9f, y, z) + r * 0.80f, 0.05f, 0.03f, r);
            }
        }
    }
    // landing gear
    for (float sd : {-1.f, 1.f}) {
        const float z = sd * 3.1f;
        B.tube(GearMetal, P(40.f, 5.5f, z), P(40.f, 2.4f, z), 0.20f, 0.20f); B.tube(Seam, P(40.f, 2.4f, z), P(40.f, 0.62f, z), 0.13f, 0.13f);
        B.tube(GearMetal, P(40.f, 2.6f, z), P(37.6f, 5.4f, z), 0.08f, 0.08f); B.tube(GearMetal, P(40.f, 2.8f, z), P(40.f, 5.3f, sd * 1.2f), 0.08f, 0.08f);
        B.tube(GearMetal, P(40.1f, 2.2f, z), P(40.75f, 1.5f, z), 0.05f, 0.05f); B.tube(GearMetal, P(40.75f, 1.5f, z), P(40.1f, 0.8f, z), 0.05f, 0.05f);
        B.beam(GearMetal, P(39.2f, 0.62f, z), P(40.8f, 0.62f, z), 0.2f, 0.24f);
        for (float a : {39.25f, 40.75f}) for (float e : {-0.36f, 0.36f}) B.wheel(P(a, 0.62f, z + e), 0.62f, 0.42f);
        for (float a : {39.25f, 40.75f}) B.tube(GearMetal, P(a, 0.62f, z - 0.4f), P(a, 0.62f, z + 0.4f), 0.09f, 0.09f);
        B.quad(White, P(38.6f, 5.4f, sd * 4.1f), P(41.4f, 5.4f, sd * 4.1f), P(41.2f, 4.0f, sd * 4.25f), P(38.8f, 4.0f, sd * 4.25f));      // gear door
    }
    B.tube(GearMetal, P(18.f, 5.2f, 0), P(18.f, 0.45f, 0), 0.14f, 0.10f); B.tube(GearMetal, P(18.f, 2.3f, 0), P(20.2f, 5.1f, 0), 0.07f, 0.07f);
    for (float e : {-0.26f, 0.26f}) B.wheel(P(18.f, 0.42f, e), 0.42f, 0.27f);
    for (float e : {-1.f, 1.f}) B.quad(White, P(17.f, 5.05f, e * 0.55f), P(20.f, 5.05f, e * 0.55f), P(19.8f, 4.1f, e * 0.7f), P(17.2f, 4.1f, e * 0.7f));
}

// ------------------------------------------------------------------ the hangar around it
constexpr float kHX = 42.f, kHZ = 32.f, kHH = 12.5f;
void buildHall(Builder& B, float mezzSide) {
    auto corrugated = [&](vec3 a, vec3 dir, vec3 up, vec3 in, float len, float h, float pitch, float depth) {
        for (float t = 0; t < len; t += pitch) {
            vec3 q0 = a + dir * t, q1 = q0 + dir * (pitch * 0.38f), q2 = q0 + dir * (pitch * 0.5f) + in * depth, q3 = q0 + dir * (pitch * 0.88f) + in * depth, q4 = q0 + dir * pitch;
            B.quad(Sheet, q0, q1, q1 + up * h, q0 + up * h); B.quad(Sheet, q1, q2, q2 + up * h, q1 + up * h);
            B.quad(Sheet, q2, q3, q3 + up * h, q2 + up * h); B.quad(Sheet, q3, q4, q4 + up * h, q3 + up * h);
        }
    };
    const vec3 X(1, 0, 0), Y(0, 1, 0), Z(0, 0, 1);
    corrugated(vec3(-kHX, 0, -kHZ), X, Y, Z, 2 * kHX, kHH, 0.5f, 0.06f); corrugated(vec3(-kHX, 0, kHZ), X, Y, -Z, 2 * kHX, kHH, 0.5f, 0.06f);
    corrugated(vec3(-kHX, 0, -kHZ), Z, Y, X, 2 * kHZ, kHH, 0.5f, 0.06f); corrugated(vec3(kHX, 0, -kHZ), Z, Y, -X, 2 * kHZ, kHH, 0.5f, 0.06f);
    corrugated(vec3(-kHX, kHH, -kHZ), X, Z, -Y, 2 * kHX, 2 * kHZ, 0.6f, 0.08f);
    // columns, rails and braces on the walls
    for (float s : {-1.f, 1.f}) {
        const float z = s * (kHZ - 0.35f), x = s * (kHX - 0.35f);
        for (int i = -7; i <= 7; ++i) B.beam(Steel, vec3(i * 6.f, 0, z), vec3(i * 6.f, kHH, z), 0.30f, 0.45f, Z);
        for (int i = -5; i <= 5; ++i) B.beam(Steel, vec3(x, 0, i * 6.f), vec3(x, kHH, i * 6.f), 0.30f, 0.45f, X);
        for (float y : {2.6f, 5.2f, 7.8f, 10.4f}) { B.beam(Steel, vec3(-kHX, y, z), vec3(kHX, y, z), 0.12f, 0.18f); B.beam(Steel, vec3(x, y, -kHZ), vec3(x, y, kHZ), 0.12f, 0.18f); }
        for (int i : {-6, -3, 2, 5}) { B.beam(Steel, vec3(i * 6.f, 0.2f, z), vec3(i * 6.f + 6.f, 10.4f, z), 0.12f, 0.12f); B.beam(Steel, vec3(i * 6.f + 6.f, 0.2f, z), vec3(i * 6.f, 10.4f, z), 0.12f, 0.12f); }
        for (int i : {-4, 1}) { B.beam(Steel, vec3(x, 0.2f, i * 6.f), vec3(x, 10.4f, i * 6.f + 6.f), 0.12f, 0.12f); B.beam(Steel, vec3(x, 0.2f, i * 6.f + 6.f), vec3(x, 10.4f, i * 6.f), 0.12f, 0.12f); }
        B.beam(Dark, vec3(-kHX, 0.6f, s * (kHZ - 0.12f)), vec3(kHX, 0.6f, s * (kHZ - 0.12f)), 0.1f, 1.2f); B.beam(Dark, vec3(s * (kHX - 0.12f), 0.6f, -kHZ), vec3(s * (kHX - 0.12f), 0.6f, kHZ), 0.1f, 1.2f);
    }
    // roof: main beams across, purlins along, two ducts
    for (int i = -7; i <= 7; ++i) {
        float x = i * 6.f;
        B.beam(Steel, vec3(x, kHH - 0.75f, -kHZ), vec3(x, kHH - 0.75f, kHZ), 0.12f, 0.8f); B.beam(Steel, vec3(x, kHH - 1.15f, -kHZ), vec3(x, kHH - 1.15f, kHZ), 0.36f, 0.05f);
    }
    for (int j = -10; j <= 10; ++j) B.beam(Steel, vec3(-kHX, kHH - 0.22f, j * 3.f), vec3(kHX, kHH - 0.22f, j * 3.f), 0.10f, 0.22f);
    for (float z : {-13.f, 13.f}) { B.tube(Steel, vec3(-kHX, kHH - 1.9f, z), vec3(kHX, kHH - 1.9f, z), 0.48f, 0.48f, 24); for (int i = -10; i <= 10; ++i) B.tube(Steel, vec3(i * 4.f, kHH - 1.9f, z), vec3(i * 4.f + 0.08f, kHH - 1.9f, z), 0.52f, 0.52f, 24); }
    // lighting trusses
    for (float x : {-15.f, 9.f}) {
        const float y = 9.3f, w = 0.28f;
        vec3 o[3] = {{x - w, y, 0}, {x + w, y, 0}, {x, y + 0.5f, 0}};
        for (auto& q : o) B.tube(GearMetal, q - Z * 22.f, q + Z * 22.f, 0.03f, 0.03f, 8);
        for (int i = -44; i < 44; ++i) { vec3 a = o[(i + 90) % 3] + Z * (i * 0.5f), b = o[(i + 91) % 3] + Z * (i * 0.5f + 0.5f); B.tube(GearMetal, a, b, 0.014f, 0.014f, 5); }
        for (int i = -3; i <= 3; ++i) { B.tube(Dark, vec3(x, y - 0.75f, i * 6.f), vec3(x, y - 0.25f, i * 6.f), 0.17f, 0.13f, 14); B.tube(Dark, vec3(x, y + 0.5f, i * 6.f), vec3(x, kHH, i * 6.f), 0.01f, 0.01f, 5); }
    }
    // small lamps between the beams
    for (int i = -6; i <= 6; ++i) for (int j = -3; j <= 3; ++j) {
        vec3 c(i * 6.f + 3.f, kHH - 1.25f, j * 8.f + 1.5f);
        B.beam(Dark, c + vec3(0, 0.08f, -0.22f), c + vec3(0, 0.08f, 0.22f), 0.32f, 0.12f);
        B.quad(Lamp, c + vec3(-0.12f, 0, -0.18f), c + vec3(0.12f, 0, -0.18f), c + vec3(0.12f, 0, 0.18f), c + vec3(-0.12f, 0, 0.18f));
    }
    // gallery along one wall: slab, posts, railing, pale rooms behind
    {
        const float s = mezzSide, z0 = s * (kHZ - 6.5f), z1 = s * (kHZ - 0.6f), y = 3.7f, xa = -kHX + 1.f, xb = kHX - 1.f;
        B.beam(Steel, vec3(xa, y, 0.5f * (z0 + z1)), vec3(xb, y, 0.5f * (z0 + z1)), std::abs(z1 - z0), 0.12f);
        B.beam(Steel, vec3(xa, y - 0.1f, z0), vec3(xb, y - 0.1f, z0), 0.14f, 0.42f);
        for (float x = xa + 2.f; x < xb; x += 6.f) B.tube(Steel, vec3(x, 0, z0 + s * 0.3f), vec3(x, y, z0 + s * 0.3f), 0.13f, 0.13f, 18);
        for (float x = xa; x <= xb; x += 1.5f) B.beam(Steel, vec3(x, y, z0), vec3(x, y + 1.15f, z0), 0.05f, 0.09f, Z);
        for (int i = 1; i <= 6; ++i) B.tube(Steel, vec3(xa, y + 0.18f * i, z0), vec3(xb, y + 0.18f * i, z0), i == 6 ? 0.03f : 0.011f, i == 6 ? 0.03f : 0.011f, 8);
        for (float x0 : {-30.f, -6.f, 16.f}) {
            B.quad(Plaster, vec3(x0, 0, z1 - s * 1.2f), vec3(x0 + 14.f, 0, z1 - s * 1.2f), vec3(x0 + 14.f, y - 0.1f, z1 - s * 1.2f), vec3(x0, y - 0.1f, z1 - s * 1.2f));
            for (float d : {3.f, 9.5f}) { B.beam(Dark, vec3(x0 + d, 1.15f, z1 - s * 1.24f), vec3(x0 + d + 1.8f, 1.15f, z1 - s * 1.24f), 0.06f, 2.3f); }
        }
        for (float x = xa + 5.f; x < xb; x += 6.f) B.disc(Lamp, vec3(x, y - 0.08f, 0.5f * (z0 + z1)), vec3(0, -1, 0), 0.09f, 14);
    }
    // a staircase against the far wall
    for (float o : {-1.f, 1.f}) {
        const float z = -mezzSide * (kHZ - 2.2f + o * 0.7f);
        B.beam(Steel, vec3(-24.f, 0.1f, z), vec3(-15.f, 6.f, z), 0.08f, 0.34f); B.tube(Steel, vec3(-24.f, 1.1f, z), vec3(-15.f, 7.f, z), 0.025f, 0.025f, 8);
        for (int i = 0; i <= 6; ++i) { vec3 q(-24.f + 1.5f * i, 0.1f + 0.983f * i, z); B.beam(Steel, q, q + Y * 1.f, 0.04f, 0.04f); }
        B.beam(Steel, vec3(-15.f, 0, z), vec3(-15.f, 6.f, z), 0.2f, 0.2f);
    }
    for (int i = 0; i < 24; ++i) { vec3 q(-23.9f + 0.375f * i, 0.25f + 0.246f * i, -mezzSide * (kHZ - 2.2f)); B.beam(Steel, q - Z * 0.68f, q + Z * 0.68f, 0.3f, 0.04f); }
}

// ------------------------------------------------------------------ a race team's garage: low concrete room, roller door
// frame: +X towards the viewer, the door wall stands behind the vehicle at x = -kGB; seen from the camera, right is -Z
enum GMat { GBlock, GMortar, GCeil, GPipe, GShutter, GDoor, GDark, GGlass, GCabinet, GChrome, GDiffuser, GRed };
constexpr float kGB = 4.9f;
void buildGarage(Builder& B, float F, float zp, float zm, float H) {
    const vec3 X(1, 0, 0), Y(0, 1, 0), Z(0, 0, 1);
    auto box = [&](int m, vec3 lo, vec3 hi) { B.beam(m, vec3(lo.x, 0.5f * (lo.y + hi.y), 0.5f * (lo.z + hi.z)), vec3(hi.x, 0.5f * (lo.y + hi.y), 0.5f * (lo.z + hi.z)), hi.z - lo.z, hi.y - lo.y); };
    // painted block wall from `a` along `dir`, facing `in`; openings are {t0, t1, height}
    struct Hole { float a, b, h; };
    auto blocks = [&](vec3 a, vec3 dir, vec3 in, float len, const std::vector<Hole>& holes) {
        std::vector<float> cut = {0.f, len};
        for (auto& h : holes) { cut.push_back(h.a); cut.push_back(h.b); }
        std::sort(cut.begin(), cut.end());
        for (size_t i = 0; i + 1 < cut.size(); ++i) {
            if (cut[i + 1] - cut[i] < 1e-3f) continue;
            float mid = 0.5f * (cut[i] + cut[i + 1]), y0 = 0.f;
            for (auto& h : holes) if (mid > h.a && mid < h.b) y0 = h.h;
            vec3 p = a + dir * cut[i], q = a + dir * cut[i + 1];
            B.quad(GMortar, p + Y * y0, q + Y * y0, q + Y * H, p + Y * H);
        }
        const float bw = 0.40f, bh = 0.20f, j = 0.009f, e = 0.004f, bev = 0.006f;
        int row = 0;
        for (float y = 0; y < H - 0.01f; y += bh, ++row)
            for (float t = (row & 1) ? -0.5f * bw : 0.f; t < len; t += bw) {
                float t0 = std::max(t, 0.f), t1 = std::min(t + bw, len), y1 = std::min(y + bh, H);
                bool skip = false;
                for (auto& h : holes) if (y < h.h - 0.01f) { if (t0 >= h.a - 1e-3f && t1 <= h.b + 1e-3f) skip = true; else if (t0 < h.b && t1 > h.a) { if (t0 < h.a) t1 = h.a; else t0 = h.b; } }
                if (skip || t1 - t0 < 0.03f) continue;
                float x0 = t0 + 0.5f * j, x1 = t1 - 0.5f * j, v0 = y + 0.5f * j, v1 = y1 - 0.5f * j;
                auto P = [&](float u, float v, float d) { return a + dir * u + Y * v + in * d; };
                vec3 o[4] = {P(x0, v0, 0), P(x1, v0, 0), P(x1, v1, 0), P(x0, v1, 0)}, f[4] = {P(x0 + bev, v0 + bev, e), P(x1 - bev, v0 + bev, e), P(x1 - bev, v1 - bev, e), P(x0 + bev, v1 - bev, e)};
                B.quad(GBlock, f[0], f[1], f[2], f[3]);
                for (int k = 0; k < 4; ++k) B.quad(GBlock, o[k], o[(k + 1) & 3], f[(k + 1) & 3], f[k]);
            }
    };
    const float dz0 = -2.15f, dz1 = 1.95f, dh = 2.60f;              // roller door
    const float sz0 = 2.38f, sz1 = 3.36f, sh = 2.14f;               // side door
    blocks(vec3(-kGB, 0, -zm), Z, X, zm + zp, {{dz0 + zm, dz1 + zm, dh}, {sz0 + zm, sz1 + zm, sh}});
    blocks(vec3(-kGB, 0, zp), X, -Z, F + kGB, {}); blocks(vec3(-kGB, 0, -zm), X, Z, F + kGB, {});
    B.quad(GMortar, vec3(F, 0, -zm), vec3(F, 0, zp), vec3(F, H, zp), vec3(F, H, -zm));
    // ---- roller door: curved slats in steel guides, with a bottom bar and the lintel above
    {
        const float pitch = 0.076f, xd = -kGB - 0.06f; std::vector<float> ys;
        for (float y = 0.10f; y < dh; y += pitch) for (float t : {0.f, 0.05f, 0.10f, 0.25f, 0.42f, 0.60f, 0.78f, 0.92f}) ys.push_back(y + t * pitch);
        B.grid(ys, {dz0, dz1}, false, [&](float y, float z) {
            float t = (y - 0.10f) / pitch; t -= std::floor(t + 1e-4f); t = std::max(t, 0.f);
            float d = t < 0.10f ? -0.006f * (1.f - std::abs(t - 0.05f) / 0.05f) : 0.017f * std::sin(kPi * std::pow((t - 0.10f) / 0.90f, 0.75f));
            return vec3(xd + d, y, z); }, [](float, float) { return (int)GShutter; });
        box(GShutter, vec3(xd - 0.02f, 0.0f, dz0), vec3(xd + 0.03f, 0.10f, dz1)); box(GDark, vec3(xd - 0.02f, 0.f, dz0), vec3(xd + 0.034f, 0.022f, dz1));
        for (float z : {dz0, dz1}) { float s = z < 0 ? -1.f : 1.f; float a = z - (s < 0 ? 0.09f : 0.05f), b = z + (s < 0 ? 0.05f : 0.09f); box(GPipe, vec3(-kGB - 0.10f, 0, a), vec3(-kGB + 0.035f, dh + 0.03f, b)); }
        box(GPipe, vec3(-kGB - 0.10f, dh - 0.02f, dz0 - 0.09f), vec3(-kGB + 0.05f, dh + 0.09f, dz1 + 0.09f));
        for (int i = 0; i < 9; ++i) for (float z : {dz0 - 0.065f, dz1 + 0.065f}) B.disc(GDark, vec3(-kGB + 0.037f, 0.2f + 0.28f * i, z), X, 0.011f, 10);
        for (int i = 0; i < 12; ++i) B.disc(GDark, vec3(-kGB + 0.052f, dh + 0.045f, dz0 + 0.1f + i * 0.355f), X, 0.012f, 10);
        box(GChrome, vec3(xd + 0.03f, 0.30f, -0.18f), vec3(xd + 0.055f, 0.33f, 0.02f));
    }
    // ---- steel side door with frame, narrow window, lever, closer and kick plate
    {
        const float xd = -kGB - 0.05f;
        for (float z : {sz0, sz1}) box(GPipe, vec3(-kGB - 0.12f, 0, z - 0.05f), vec3(-kGB + 0.025f, sh + 0.05f, z + 0.05f));
        box(GPipe, vec3(-kGB - 0.12f, sh - 0.05f, sz0 - 0.05f), vec3(-kGB + 0.025f, sh + 0.05f, sz1 + 0.05f));
        box(GDoor, vec3(xd - 0.04f, 0.012f, sz0 + 0.053f), vec3(xd, sh - 0.053f, sz1 - 0.053f));
        box(GDark, vec3(xd, 1.32f, sz0 + 0.14f), vec3(xd + 0.012f, 1.72f, sz0 + 0.30f)); box(GGlass, vec3(xd + 0.002f, 1.345f, sz0 + 0.165f), vec3(xd + 0.015f, 1.695f, sz0 + 0.275f));
        box(GChrome, vec3(xd, 0.03f, sz0 + 0.07f), vec3(xd + 0.004f, 0.27f, sz1 - 0.07f));
        B.tube(GChrome, vec3(xd, 1.02f, sz0 + 0.12f), vec3(xd + 0.055f, 1.02f, sz0 + 0.12f), 0.012f, 0.012f, 12); B.tube(GChrome, vec3(xd + 0.055f, 1.02f, sz0 + 0.11f), vec3(xd + 0.055f, 1.02f, sz0 + 0.24f), 0.010f, 0.010f, 12);
        B.disc(GChrome, vec3(xd + 0.004f, 1.02f, sz0 + 0.12f), X, 0.032f, 20); B.disc(GChrome, vec3(xd + 0.004f, 1.14f, sz0 + 0.12f), X, 0.024f, 20);
        box(GDark, vec3(xd, sh - 0.14f, sz1 - 0.36f), vec3(xd + 0.06f, sh - 0.08f, sz1 - 0.10f)); B.beam(GDark, vec3(xd + 0.05f, sh - 0.075f, sz1 - 0.2f), vec3(xd + 0.05f, sh - 0.075f, sz0 + 0.4f), 0.02f, 0.012f);
    }
    // ---- ceiling: slab, beams, sprinkler pipes, ducts, hanging fluorescent fixtures
    auto pipe = [&](std::vector<vec3> q, float r, float every = 1.6f) {
        for (size_t i = 0; i + 1 < q.size(); ++i) {
            vec3 d = glm::normalize(q[i + 1] - q[i]); float len = glm::length(q[i + 1] - q[i]);
            B.tube(GPipe, q[i], q[i + 1], r, r, 24);
            for (float t = 0.35f; every > 0 && t < len; t += every) {
                vec3 c = q[i] + d * t;
                B.tube(GPipe, c, c + d * 0.05f, r * 1.13f, r * 1.13f, 24);                               // clamp and hanger
                if (std::abs(d.y) < 0.5f) B.tube(GDark, c + d * 0.025f + Y * r, vec3(c.x + d.x * 0.025f, H, c.z + d.z * 0.025f), 0.005f, 0.005f, 6);
            }
            if (i > 0) {       // fitting on the bend
                B.grid(Builder::steps(0.02f, kPi - 0.02f, 10), Builder::steps(0, 2 * kPi, 20), true, [&](float a, float w) { return q[i] + vec3(std::sin(a) * std::cos(w), std::cos(a), std::sin(a) * std::sin(w)) * r * 1.22f; }, [](float, float) { return (int)GPipe; });
                vec3 pd = glm::normalize(q[i] - q[i - 1]);
                B.tube(GPipe, q[i] - pd * r * 1.9f, q[i], r * 1.22f, r * 1.22f, 24); B.tube(GPipe, q[i], q[i] + d * r * 1.9f, r * 1.22f, r * 1.22f, 24);
            }
        }
    };
    auto valve = [&](vec3 c) { B.tube(GRed, c - Y * 0.10f, c, 0.012f, 0.016f, 10); B.disc(GChrome, c - Y * 0.10f, -Y, 0.024f, 12); };
    B.quad(GCeil, vec3(-kGB - 0.2f, H, -zm), vec3(F, H, -zm), vec3(F, H, zp), vec3(-kGB - 0.2f, H, zp));
    for (float x = -kGB + 0.30f; x < F; x += 3.1f) box(GCeil, vec3(x - 0.17f, H - 0.30f, -zm), vec3(x + 0.17f, H, zp));
    for (float x = -kGB + 1.9f; x < F; x += 3.1f) { box(GPipe, vec3(x - 0.05f, H - 0.42f, -zm), vec3(x + 0.05f, H - 0.41f, zp)); box(GPipe, vec3(x - 0.006f, H - 0.41f, -zm), vec3(x + 0.006f, H - 0.33f, zp)); box(GPipe, vec3(x - 0.05f, H - 0.33f, -zm), vec3(x + 0.05f, H - 0.32f, zp)); }
    const float py = H - 0.50f;
    pipe({{-kGB + 0.42f, py, zp}, {-kGB + 0.42f, py, -0.95f}, {-kGB + 1.05f, py + 0.02f, -1.35f}, {F, py + 0.06f, -2.15f}}, 0.072f);
    pipe({{-kGB + 0.42f, py, -0.95f}, {-kGB + 0.42f, py, -zm}}, 0.050f);
    pipe({{-kGB + 0.62f, H - 0.38f, 0.85f}, {F, H - 0.30f, 1.75f}}, 0.032f, 2.2f); pipe({{-kGB + 0.52f, H - 0.36f, -3.05f}, {F, H - 0.30f, -3.9f}}, 0.028f, 2.2f);
    for (float x = -kGB + 1.6f; x < F; x += 2.6f) { valve(vec3(x, py - 0.04f, -1.40f - 0.80f * (x + kGB - 1.05f) / (F + kGB - 1.05f))); valve(vec3(x + 0.5f, H - 0.40f, 0.95f + 0.8f * (x + kGB) / (F + kGB))); }
    box(GCeil, vec3(-kGB, H - 0.62f, zp - 1.5f), vec3(F, H - 0.02f, zp - 0.5f));                           // duct on the left
    for (float x = -kGB + 0.8f; x < F; x += 1.4f) box(GPipe, vec3(x, H - 0.64f, zp - 1.52f), vec3(x + 0.035f, H, zp - 0.48f));
    for (float zc : {0.0f, -3.35f, 3.1f}) for (float x = -kGB + 1.35f; x + 2.4f < F; x += 2.75f) {          // V fixtures, switched off
        const float y0 = H - 0.50f, y1 = H - 0.17f; float x1 = x + 2.45f;
        B.quad(GDiffuser, vec3(x, y0, zc), vec3(x1, y0, zc), vec3(x1, y1, zc + 0.24f), vec3(x, y1, zc + 0.24f)); B.quad(GDiffuser, vec3(x, y0, zc), vec3(x1, y0, zc), vec3(x1, y1, zc - 0.24f), vec3(x, y1, zc - 0.24f));
        box(GPipe, vec3(x, y1, zc - 0.27f), vec3(x1, y1 + 0.04f, zc + 0.27f)); box(GPipe, vec3(x, y0 - 0.02f, zc - 0.018f), vec3(x1, y0 + 0.02f, zc + 0.018f));
        for (float xe : {x, x1}) { B.quad(GPipe, vec3(xe, y0, zc), vec3(xe, y1, zc + 0.24f), vec3(xe, y1, zc), vec3(xe, y0, zc)); B.quad(GPipe, vec3(xe, y0, zc), vec3(xe, y1, zc - 0.24f), vec3(xe, y1, zc), vec3(xe, y0, zc)); }
        for (int k = 1; k < 4; ++k) for (float s : {-1.f, 1.f}) B.beam(GPipe, vec3(x + k * 0.61f, y0, zc), vec3(x + k * 0.61f, y1, zc + s * 0.24f), 0.012f, 0.012f, X);
        for (float xe : {x + 0.3f, x1 - 0.3f}) B.tube(GDark, vec3(xe, y1, zc), vec3(xe, H, zc), 0.008f, 0.008f, 6);
    }
    // ---- conduits and switches
    const float xw = -kGB + 0.03f;
    for (float z : {2.10f, 2.19f}) B.tube(GPipe, vec3(xw, 1.45f, z), vec3(xw, H, z), 0.012f, 0.012f, 12);
    box(GDark, vec3(-kGB, 1.30f, 2.05f), vec3(-kGB + 0.07f, 1.45f, 2.24f)); box(GRed, vec3(-kGB + 0.07f, 1.40f, 2.10f), vec3(-kGB + 0.078f, 1.43f, 2.13f));
    B.tube(GPipe, vec3(xw, 1.28f, -2.62f), vec3(xw, H - 0.55f, -2.62f), 0.012f, 0.012f, 12); B.tube(GPipe, vec3(xw, H - 0.55f, -2.62f), vec3(xw, H - 0.55f, -zm), 0.012f, 0.012f, 12);
    box(GPipe, vec3(-kGB, 1.14f, -2.68f), vec3(-kGB + 0.06f, 1.28f, -2.56f));
    // ---- right: a run of tall dark lockers, a bench and a roll cab; left: a tall cabinet
    auto drawers = [&](vec3 lo, vec3 hi, int n, int m) {             // front faces +Z or -Z towards the room
        box(m, lo + vec3(0, 0.12f, 0), hi); const float s = lo.z < 0 ? 1.f : -1.f, zf = s > 0 ? hi.z : lo.z;
        for (int i = 0; i < n; ++i) {
            float a = lo.y + 0.15f + (hi.y - lo.y - 0.18f) * i / n, b = lo.y + 0.15f + (hi.y - lo.y - 0.18f) * (i + 1) / n - 0.012f;
            box(m, vec3(lo.x + 0.02f, a, std::min(zf, zf + s * 0.012f)), vec3(hi.x - 0.02f, b, std::max(zf, zf + s * 0.012f)));
            box(GChrome, vec3(lo.x + 0.05f, b - 0.025f, std::min(zf, zf + s * 0.024f)), vec3(hi.x - 0.05f, b - 0.012f, std::max(zf, zf + s * 0.024f)));
        }
        for (float x : {lo.x + 0.08f, hi.x - 0.08f}) for (float z : {lo.z + 0.08f, hi.z - 0.08f}) {
            B.tube(GDark, vec3(x, 0.05f, z - 0.02f), vec3(x, 0.05f, z + 0.02f), 0.05f, 0.05f, 18); for (float e : {-0.02f, 0.02f}) B.disc(GChrome, vec3(x, 0.05f, z + e), vec3(0, 0, e < 0 ? -1 : 1), 0.05f, 18); box(GChrome, vec3(x - 0.03f, 0.05f, z - 0.03f), vec3(x + 0.03f, 0.13f, z + 0.03f));
        }
    };
    const float w = -zm;
    for (int i = 0; i < 9 && -kGB + 1.5f + i * 0.9f < F - 1.f; ++i) {
        float x = -kGB + 1.45f + i * 0.9f;
        box(GCabinet, vec3(x, 1.52f, w), vec3(x + 0.885f, 2.42f, w + 0.42f)); box(GChrome, vec3(x + 0.80f, 1.58f, w + 0.42f), vec3(x + 0.815f, 1.74f, w + 0.44f));
        box(GCabinet, vec3(x, 0.08f, w), vec3(x + 0.885f, 0.86f, w + 0.62f)); box(GChrome, vec3(x + 0.80f, 0.62f, w + 0.62f), vec3(x + 0.815f, 0.78f, w + 0.64f));
    }
    box(GDark, vec3(-kGB + 1.4f, 0.86f, w), vec3(std::min(F - 0.5f, -kGB + 9.6f), 0.91f, w + 0.68f));
    drawers(vec3(-kGB + 0.18f, 0, w + 0.05f), vec3(-kGB + 1.12f, 0.98f, w + 0.62f), 6, GCabinet);
    box(GDark, vec3(-kGB + 0.16f, 0.98f, w + 0.03f), vec3(-kGB + 1.14f, 1.0f, w + 0.64f));
    const float cans[][3] = {{0.35f, 0.055f, 0.20f}, {0.50f, 0.045f, 0.26f}, {0.66f, 0.05f, 0.16f}, {0.90f, 0.07f, 0.14f}};
    int ci = 0; for (auto& c : cans) { vec3 p(-kGB + c[0], 1.0f, w + 0.28f + 0.06f * (ci % 2)); int m = ci == 1 ? GRed : (ci == 2 ? GPipe : GDark); B.tube(m, p, p + Y * c[2], c[1], c[1], 24); B.tube(m, p + Y * c[2], p + Y * (c[2] + 0.03f), c[1], 0.02f, 24); B.disc(GDark, p + Y * (c[2] + 0.03f), Y, 0.02f, 12); ++ci; }
    box(GCabinet, vec3(-kGB + 0.02f, 0.06f, zp - 0.95f), vec3(-kGB + 0.55f, 2.0f, zp - 0.05f)); box(GDark, vec3(-kGB + 0.55f, 0.08f, zp - 0.503f), vec3(-kGB + 0.553f, 1.98f, zp - 0.497f));
    for (float e : {-0.05f, 0.05f}) box(GChrome, vec3(-kGB + 0.55f, 0.95f, zp - 0.5f + e - 0.008f), vec3(-kGB + 0.575f, 1.15f, zp - 0.5f + e + 0.008f));
    drawers(vec3(-kGB + 1.5f, 0, zp - 0.62f), vec3(-kGB + 2.6f, 0.95f, zp - 0.05f), 5, GCabinet);
}

Material mk(const char* n, vec3 c, float rough, float metal = 0.f, float coat = 0.f) {
    Material m; m.name = n; m.category = "Studio"; m.baseColor = c; m.roughness = rough; m.metallic = metal; m.clearcoat = coat; m.clearcoatRoughness = 0.12f;
    if (metal > 0.5f) m.kind = MatKind::Metal;
    return m;
}
} // namespace

glm::mat4 hangarJetFrame(glm::vec4 p) {
    return glm::translate(mat4(1.f), vec3(p.x, 0, p.y)) * glm::scale(mat4(1.f), vec3(kJetScale));
}
glm::vec3 hangarNozzle(int i) {   // engine 0..3, just inside the opening (jet frame)
    return vec3(40.f - 52.6f, 4.5f, (i < 2 ? -5.2f : 5.2f) + (i & 1 ? 0.95f : -0.95f));
}

std::shared_ptr<const SetMesh> buildSetMesh(const std::string& name, glm::vec4 params) {
    if (name != "hangar" && name != "garage" && name != "sweep") return nullptr;
    auto m = std::make_shared<SetMesh>();
    auto finish = [&](Builder& B, const std::vector<const char*>& names) {
        for (int i = 0; i < kMats; ++i) {
            if (B.p[i].idx.empty()) continue;
            B.p[i].name = names[i]; B.p[i].material = i; B.p[i].computeBounds();
            m->parts.push_back(std::move(B.p[i]));
        }
        return m;
    };
    if (name == "sweep") {        // params: distance of the wall behind the vehicle, radius of the curve, half width, height; the camera looks along -Z
        m->materials = {mk("Backdrop", vec3(0.14f, 0.145f, 0.16f), 1.f)};
        m->materials[0].kind = MatKind::Sweep; m->materials[0].specular = 0.f;
        Builder B(*m);
        const float D = params.x, R = params.y, W = params.z, H = params.w;
        std::vector<float> st = Builder::steps(0.f, 0.5f * kPi, 96); st.push_back(0.5f * kPi + 1.f);      // angle on the curve, then straight up
        B.grid(Builder::steps(-W, W, 160), st, false, [&](float x, float t) {
            if (t > 0.5f * kPi) return vec3(x, H, -D);
            return vec3(x, R * (1.f - std::cos(t)), -D + R * (1.f - std::sin(t)));
        }, [](float, float) { return 0; });
        for (size_t i = 0; i < B.p[0].pos.size(); ++i) {             // exact normals: the floor meets the curve without a kink
            const vec3 p = B.p[0].pos[i]; B.p[0].nrm[i] = p.y >= R ? vec3(0, 0, 1) : glm::normalize(vec3(0, R - p.y, -(p.z + D - R)));
        }
        return finish(B, {"Backdrop"});
    }
    if (name == "garage") {       // params: depth towards the viewer, wall distance on the left and right of the picture, height
        m->materials = {mk("Painted block", vec3(0.30f, 0.31f, 0.32f), 0.5f), mk("Block joints", vec3(0.22f, 0.225f, 0.23f), 0.7f), mk("Ceiling paint", vec3(0.22f, 0.225f, 0.235f), 0.7f),
                        mk("Painted steel", vec3(0.34f, 0.35f, 0.36f), 0.42f), mk("Roller door", vec3(0.17f, 0.175f, 0.185f), 0.36f), mk("Door paint", vec3(0.20f, 0.21f, 0.22f), 0.38f),
                        mk("Dark parts", vec3(0.012f, 0.012f, 0.013f), 0.45f), mk("Door window", vec3(0.006f), 0.06f), mk("Cabinet paint", vec3(0.040f, 0.042f, 0.046f), 0.30f, 0, 0.4f),
                        mk("Bare steel", vec3(0.50f, 0.51f, 0.53f), 0.34f, 1.f), mk("Lamp diffuser", vec3(0.40f, 0.41f, 0.42f), 0.55f), mk("Red parts", vec3(0.12f, 0.010f, 0.009f), 0.45f)};
        Builder B(*m);
        buildGarage(B, params.x, params.y, params.z, params.w);
        return finish(B, {"Block walls", "Wall joints", "Ceiling", "Pipes and frames", "Roller door", "Side door", "Dark parts", "Door window", "Cabinets", "Bare steel", "Lamp diffusers", "Red parts"});
    }
    m->materials = {mk("Hangar sheet", vec3(0.040f, 0.056f, 0.062f), 0.5f), mk("Hangar steel", vec3(0.055f, 0.082f, 0.092f), 0.38f),
                    mk("Jet white", vec3(0.74f, 0.75f, 0.74f), 0.42f, 0, 0.6f), mk("Jet seam", vec3(0.20f, 0.21f, 0.22f), 0.5f),
                    mk("Jet windows", vec3(0.008f), 0.08f), mk("Aircraft tyre", vec3(0.018f, 0.019f, 0.021f), 0.62f),
                    mk("Gear metal", vec3(0.52f, 0.54f, 0.56f), 0.34f, 1.f), mk("Burnt metal", vec3(0.24f, 0.22f, 0.21f), 0.36f, 1.f),
                    mk("Hangar lamp", vec3(0.8f), 0.5f), mk("Engine glow", vec3(0.2f, 0.01f, 0.01f), 0.5f),
                    mk("Plaster", vec3(0.36f, 0.38f, 0.38f), 0.8f), mk("Dark parts", vec3(0.010f, 0.012f, 0.013f), 0.5f)};
    auto glow = [&](int i, vec3 c, float e) { m->materials[i].kind = MatKind::Emissive; m->materials[i].emission = c; m->materials[i].emissionStrength = e; };
    glow(Lamp, vec3(0.86f, 0.97f, 1.f), 40.f); glow(RedGlow, vec3(1.f, 0.02f, 0.015f), 2.6f);
    Builder B(*m);
    B.T = glm::translate(mat4(1.f), vec3(params.x + 7.f, 0, params.y * 0.3f));       // the hall is centred on the jet
    buildHall(B, params.z < 0 ? -1.f : 1.f);
    B.T = hangarJetFrame(params);
    buildJet(B);
    return finish(B, {"Sheet walls", "Steelwork", "Jet", "Jet seams", "Windows", "Tyres", "Landing gear", "Nozzles", "Lamps", "Intake glow", "Gallery rooms", "Dark parts"});
}

void setStudioScenery(Scene& s, const std::string& name, glm::vec4 params, const glm::mat4& xform) {
    if (name.empty() && !s.set.mesh) return;
    s.set.name = name; s.set.params = params; s.set.xform = xform;
    s.set.mesh = name.empty() ? nullptr : buildSetMesh(name, params);
    if (!s.set.mesh) s.set.name.clear();
    s.touchGeom(); s.touchMat();
}
} // namespace cr
