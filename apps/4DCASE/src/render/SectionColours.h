// Colours of cut faces in section views: the 4D CASE scheme (0.1.2). Three families of the program's own look: ember (the accent), stone and steel.
// Large parts take the calm stone and steel tones, small parts may glow. Parts that touch never get colours that look alike, and the choice does
// not depend on the section plane or on the motion, so nothing changes its colour while the plane moves.
#pragma once
#include "core/Settings.h"
#include "kernel/Model.h"
#include "render/Math.h"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace c4d { namespace section {
constexpr int N = 11;
struct Tone { int r, g, b; bool ember; };
inline const Tone* tones() {
    static const Tone T[N] = {{0xE8, 0x76, 0x2C, true}, {0xA8, 0x48, 0x1C, true}, {0xF4, 0xB1, 0x5E, true},      // ember, rust, amber
        {0xEF, 0xE6, 0xD6, false}, {0xC9, 0xB0, 0x8C, false}, {0x7A, 0x64, 0x50, false},                         // ivory, sand, umber
        {0xCB, 0xD5, 0xDB, false}, {0x8A, 0xA0, 0xAE, false}, {0x4F, 0x65, 0x77, false}, {0x2B, 0x3A, 0x48, false}, {0x3E, 0x85, 0x8A, false}};   // mist, steel, slate, ink, petrol
    return T;
}
inline Col colour(int i) { const Tone& t = tones()[(i % N + N) % N]; return Col{t.r / 255.f, t.g / 255.f, t.b / 255.f, 1}; }
// how much two tones look alike: 1 = the same, 0 = clearly apart (distance in CIE Lab)
inline double alike(int a, int b) {
    static double M[N][N]; static bool ready = false;
    if (!ready) {
        double L[N][3]; for (int i = 0; i < N; i++) { double c[3] = {tones()[i].r / 255.0, tones()[i].g / 255.0, tones()[i].b / 255.0}; for (double& v : c) v = v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4);
            double X = (.4124 * c[0] + .3576 * c[1] + .1805 * c[2]) / .9505, Y = .2126 * c[0] + .7152 * c[1] + .0722 * c[2], Z = (.0193 * c[0] + .1192 * c[1] + .9505 * c[2]) / 1.089; auto f = [](double t) { return t > .008856 ? std::cbrt(t) : 7.787 * t + 16.0 / 116; };
            L[i][0] = 116 * f(Y) - 16; L[i][1] = 500 * (f(X) - f(Y)); L[i][2] = 200 * (f(Y) - f(Z)); }
        for (int i = 0; i < N; i++) for (int k = 0; k < N; k++) { double d = std::sqrt(std::pow(L[i][0] - L[k][0], 2) + std::pow(L[i][1] - L[k][1], 2) + std::pow(L[i][2] - L[k][2], 2)); M[i][k] = std::max(0.0, 1 - d / 42); }
        auto pair = [&](int a, int b, double v) { M[a][b] = std::max(M[a][b], v); M[b][a] = M[a][b]; };
        pair(0, 1, .85); pair(0, 2, .5); pair(1, 5, .5); pair(2, 4, .6); pair(3, 6, .75); pair(3, 4, .4); pair(8, 9, .6); pair(7, 6, .4); pair(7, 8, .4);   // the same family side by side reads as one part, whatever the distance says
        ready = true;
    }
    return M[a][b];
}
// "Front screw left 3" and "Front screw right 4" are one kind of part
inline std::string kind(const std::string& name) {
    std::string s = name; for (const char* w : {" left", " right"}) { size_t p = s.find(w); if (p != std::string::npos) s.erase(p, std::string(w).size()); }
    while (!s.empty() && (std::isdigit((unsigned char)s.back()) || s.back() == ' ')) s.pop_back(); return s;
}
inline unsigned hash(const std::string& s) { unsigned h = 2166136261u; for (unsigned char c : s) h = (h ^ c) * 16777619u; return h ^ (h >> 15); }

class Scheme {
public:
    // body id -> tone; worked out again only when a body has changed
    const std::unordered_map<int, int>& of(const ModelState& st) {
        std::vector<const Body*> B; uint64_t key = 1469598103934665603ull; auto mix = [&](uint64_t v) { key = (key ^ v) * 1099511628211ull; };
        for (auto& b : st.bodies) if (b.visible && b.mesh && !b.surface && !b.meshOnly && !b.mesh->idx.empty()) { B.push_back(&b); mix(b.id); mix((uint64_t)(uintptr_t)b.mesh.get()); mix(b.mesh->gpuStamp); mix(b.mesh->idx.size()); mix(hash(b.name)); }
        if (key == last) return tone;
        last = key; tone.clear(); if (B.empty()) return tone;
        double lo[3] = {1e300, 1e300, 1e300}, hi[3] = {-1e300, -1e300, -1e300}; for (auto* b : B) for (size_t i = 0; i < b->mesh->pos.size(); i++) { double v = b->mesh->pos[i]; lo[i % 3] = std::min(lo[i % 3], v); hi[i % 3] = std::max(hi[i % 3], v); }
        double ext = std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], 1e-6}), s = std::pow(2.0, std::ceil(std::log2(ext / 360)));                      // cell size in steps of two: small changes of the design keep it
        std::vector<std::pair<uint64_t, int>> all; std::vector<double> size(B.size());
        if (kept.size() > 6000) kept.clear();
        std::vector<Cells*> slot(B.size()); std::vector<size_t> job; for (size_t i = 0; i < B.size(); i++) { slot[i] = &kept[B[i]->mesh.get()]; if (std::find(slot.begin(), slot.begin() + i, slot[i]) == slot.begin() + i) job.push_back(i); }
        std::sort(job.begin(), job.end(), [&](size_t a, size_t b) { return B[a]->mesh->idx.size() > B[b]->mesh->idx.size(); });                                  // bodies side by side on several threads, the large ones first
        { std::atomic<size_t> next{0}; auto work = [&] { for (size_t q; (q = next++) < job.size();) cellsOf(*B[job[q]], s, *slot[job[q]]); }; std::vector<std::thread> T; unsigned n = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 12u);
          if (job.size() > 4) for (unsigned i = 1; i < n; i++) T.emplace_back(work); work(); for (auto& t : T) t.join(); }
        for (size_t i = 0; i < B.size(); i++) { auto& c = slot[i]->c; size[i] = (double)c.size(); for (uint64_t q : c) all.push_back({q, (int)i}); }
        std::sort(all.begin(), all.end()); std::unordered_map<uint64_t, int> touch;
        for (size_t i = 0; i < all.size();) { size_t e = i; while (e < all.size() && all[e].first == all[i].first) e++; size_t n = std::min<size_t>(e - i, 12); for (size_t a = 0; a < n; a++) for (size_t b = a + 1; b < n; b++) touch[((uint64_t)all[i + a].second << 32) | (uint32_t)all[i + b].second]++; i = e; }
        std::vector<std::vector<std::pair<int, double>>> nb(B.size()); for (auto& t : touch) { int a = (int)(t.first >> 32), b = (int)(uint32_t)t.first; double w = std::min(1.0, 0.35 + t.second / 12.0); nb[a].push_back({b, w}); nb[b].push_back({a, w}); }
        std::vector<int> order(B.size()), col(B.size(), -1); for (size_t i = 0; i < order.size(); i++) order[i] = (int)i;
        std::sort(order.begin(), order.end(), [&](int a, int b) { return size[a] != size[b] ? size[a] > size[b] : B[a]->id < B[b]->id; });       // the large parts choose first
        std::map<std::string, int> chosen; double used[N] = {0}; double big = std::max(1.0, size[order[0]] * 0.12); std::sort(all.begin(), all.end());
        auto cost = [&](int i, int c) { double q = 0; for (auto& n : nb[i]) if (col[n.first] >= 0) q += n.second * alike(c, col[n.first]) * 4; return q; };
        for (int i : order) {
            std::string k = kind(B[i]->name); unsigned h = hash(k); auto was = chosen.find(k); int best = 0; double bq = 1e300;
            for (int c = 0; c < N; c++) { double q = cost(i, c) + 0.02 * ((h + c * 7) % N) + 0.35 * used[c]; if (was != chosen.end()) q += was->second == c ? 0 : 0.9;
                if (size[i] > big && tones()[c].ember) q += 1.6; if (size[i] <= big && c == 9) q += 0.25; if (q < bq) { bq = q; best = c; } }
            col[i] = best; chosen.insert({k, best}); if (was == chosen.end()) used[best] += 0.35; double m = *std::min_element(used, used + N); for (double& u : used) u -= m;
        }
        for (int round = 0; round < 3; round++) for (int i : order) {                                                                            // parts that chose early look again at their neighbours
            double q0 = cost(i, col[i]); if (q0 < 0.8) continue; int best = col[i]; double bq = q0 - 0.4; for (int c = 0; c < N; c++) { double q = cost(i, c) + (size[i] > big && tones()[c].ember ? 1.6 : 0); if (q < bq) { bq = q; best = c; } } col[i] = best; }
        for (size_t i = 0; i < B.size(); i++) tone[B[i]->id] = col[i];
        return tone;
    }
private:
    struct Cells { std::weak_ptr<MeshData> src; uint64_t stamp = 0; size_t n = 0; double s = 0; std::vector<uint64_t> c; };
    std::unordered_map<const MeshData*, Cells> kept; std::unordered_map<int, int> tone; uint64_t last = 0;
    // the small cubes of space that the surface of a body goes through
    static void cellsOf(const Body& b, double s, Cells& k) {
        const MeshData& m = *b.mesh; if (k.s == s && k.stamp == m.gpuStamp && k.n == m.idx.size() && k.src.lock() == b.mesh) return;
        k.src = b.mesh; k.stamp = m.gpuStamp; k.n = m.idx.size(); k.s = s; k.c.clear(); auto& out = k.c;
        uint64_t before[2] = {~0ull, ~0ull}; auto put = [&](const V3& p) { int e = 0; for (double o : {-0.3, 0.3}) { uint64_t c = 0; for (double v : {p.x, p.y, p.z}) c = (c << 21) | ((uint64_t)((int64_t)std::floor(v / s + o) + (1 << 20)) & 0x1FFFFF); if (before[e] != c) { before[e] = c; out.push_back(c); } e++; } };
        auto at = [&](uint32_t v) { return V3(m.pos[3 * v], m.pos[3 * v + 1], m.pos[3 * v + 2]); };
        size_t lim = 400000;
        for (size_t t = 0; t + 2 < m.idx.size(); t += 3) {
            V3 p[3] = {at(m.idx[t]), at(m.idx[t + 1]), at(m.idx[t + 2])}; double l[3] = {(p[1] - p[0]).len(), (p[2] - p[1]).len(), (p[0] - p[2]).len()}; int g = l[0] >= l[1] && l[0] >= l[2] ? 0 : l[1] >= l[2] ? 1 : 2;
            V3 A = p[g], C = p[(g + 1) % 3], T = p[(g + 2) % 3]; if (l[g] < s) { put((A + C + T) * (1.0 / 3)); }
            else { double h = (C - A).cross(T - A).len() / std::max(1e-12, l[g]); int nh = std::min(600, (int)std::ceil(h / s)) + 1; for (int j = 0; j <= nh; j++) { double f = (double)j / nh; V3 a = A + (T - A) * f, c = C + (T - C) * f; int n = std::min(600, (int)std::ceil((c - a).len() / s)) + 1; for (int i = 0; i <= n; i++) put(a + (c - a) * ((double)i / n)); } }
            if (out.size() > lim) { std::sort(out.begin(), out.end()); out.erase(std::unique(out.begin(), out.end()), out.end()); lim = std::max<size_t>(400000, out.size() * 2); }
        }
        std::sort(out.begin(), out.end()); out.erase(std::unique(out.begin(), out.end()), out.end());
    }
};
} }  // namespace c4d::section
