// 4D CASE CFD - STREAMLINES (like ParaView's Stream Tracer): seeds on a line or a grid, traced through the
// saved velocity field by OpenFOAM's streamLine function object (postProcess), coloured by |U|, Ux or p.
#include "App.h"
#include "Icons.h"
#include "Theme.h"
#include "Util.h"
#include "../engine/Process.h"
#include <imgui_internal.h>
#include <cmath>
#include <thread>

using util::fmt;
using util::join;

static const char* kStreamFields[] = {"|U|", "Ux", "p"};

void App::defaultStreamSeeds() {
    Box3 g = model_.geometryBounds();
    if (!g.valid()) { g.add(V3(-0.5f, -0.3f, 0)); g.add(V3(1.5f, 0.3f, 1.2f)); }
    V3 s = g.size();
    float x = g.lo.x - std::max(0.15f, s.x * 0.15f);
    float zlo = std::max(model_.domain.lo.z + 0.02f, g.lo.z + s.z * 0.05f);
    // line: vertical rake on the centre plane in front of the vehicle (ParaView's default is a line through the domain)
    streamA_ = V3(x, 0, zlo);
    streamB_ = V3(x, 0, g.hi.z + s.z * 0.1f);
    // grid: the vehicle's frontal area, a little wider
    streamGx_ = x;
    streamGlo_ = V3(x, g.lo.y - s.y * 0.1f, zlo);
    streamGhi_ = V3(x, g.hi.y + s.y * 0.1f, g.hi.z + s.z * 0.1f);
    // point cloud: aimed at the front of the vehicle, mid height
    if (!streamHasFocus_) streamC_ = V3(x, 0, g.lo.z + s.z * 0.55f);
    streamR_ = std::max(0.01f, s.z * 0.025f);
    streamArrowSize_ = std::max(0.01f, s.x * 0.025f);
    streamArrowRadius_ = streamArrowSize_ * 0.38f;
    streamArrowGap_ = std::max(0.05f, s.x * 0.12f);
    streamInit_ = true;
}

void App::streamSeeds(std::vector<V3>& out) const {
    out.clear();
    if (streamSeedType_ == 0) {
        int n = std::max(1, streamN_);
        for (int i = 0; i < n; ++i) {
            float t = n == 1 ? 0.5f : (float)i / (n - 1);
            out.push_back(streamA_ + (streamB_ - streamA_) * t);
        }
    } else if (streamSeedType_ == 2) {
        // point cloud (ParaView "Point Cloud"): evenly spread through a sphere, deterministic
        int n = std::max(1, streamN_);
        const float ga = 2.39996323f;
        for (int i = 0; i < n; ++i) {
            float r = streamR_ * std::cbrt((i + 0.5f) / n);
            float z = 1 - 2 * (i + 0.5f) / n, rr = std::sqrt(std::max(0.f, 1 - z * z));
            out.push_back(streamC_ + V3(rr * std::cos(ga * i), rr * std::sin(ga * i), z) * r);
        }
    } else if (streamSeedType_ == 3) {
        out.push_back(streamC_);   // a single point
    } else {
        int ny = std::max(1, streamNy_), nz = std::max(1, streamNz_);
        for (int j = 0; j < nz; ++j)
            for (int i = 0; i < ny; ++i) {
                float u = ny == 1 ? 0.5f : (float)i / (ny - 1), v = nz == 1 ? 0.5f : (float)j / (nz - 1);
                out.push_back(V3(streamGx_, streamGlo_.y + (streamGhi_.y - streamGlo_.y) * u, streamGlo_.z + (streamGhi_.z - streamGlo_.z) * v));
            }
    }
}

// the output folder names the seeds, so a traced set is kept and reused for every time step
std::string App::streamFuncFor(const std::vector<V3>& seeds, int dir, int type) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&h](float f) { uint32_t u; memcpy(&u, &f, 4); for (int k = 0; k < 4; ++k) { h ^= (u >> (8 * k)) & 0xFF; h *= 1099511628211ull; } };
    for (auto& p : seeds) { mix(p.x); mix(p.y); mix(p.z); }
    mix((float)dir);
    mix((float)type);
    return fmt("stream_%08llx", (unsigned long long)(h & 0xFFFFFFFFull));
}

std::string App::streamFunc() const {
    std::vector<V3> seeds;
    streamSeeds(seeds);
    return streamFuncFor(seeds, streamDir_, streamSeedType_);
}

// sweep step k: a vertical rake of n seeds at x, from z0 to z1, at y = y0 + (y1 - y0) k / (count - 1)
void App::sweepSeeds(int k, std::vector<V3>& out) const {
    out.clear();
    const StreamSweep& w = sweep_;
    float y = w.count <= 1 ? w.y0 : w.y0 + (w.y1 - w.y0) * (float)k / (float)(w.count - 1);
    int n = std::max(1, w.n);
    V3 a(w.x, y, w.z0), b(w.x, y, w.z1);
    for (int i = 0; i < n; ++i) {
        float t = n == 1 ? 0.5f : (float)i / (n - 1);
        out.push_back(a + (b - a) * t);
    }
}

// every step of the sweep in one postProcess run (one mesh load instead of one per step)
void App::computeStreamSweep(const std::string& ft) {
    if (streaming_ || runDir_.empty() || ft.empty() || sweep_.count < 1) return;
    const char* dirs[] = {"forward", "backward", "bidirectional"};
    std::string dict = "FoamFile { version 2.0; format ascii; class dictionary; object streamLinesSweep; }\nfunctions\n{\n";
    int todo = 0;
    for (int k = 0; k < sweep_.count; ++k) {
        std::vector<V3> seeds;
        sweepSeeds(k, seeds);
        std::string func = streamFuncFor(seeds, streamDir_, 0);
        if (util::fileExists(join(join(join(join(join(runDir_, "postProcessing"), "sets"), func), ft), "track0.vtk"))) continue;
        std::string pts;
        for (auto& p : seeds) pts += fmt(" (%.6g %.6g %.6g)", p.x, p.y, p.z);
        dict += "    " + func + "\n    {\n        type streamLine;\n        libs (fieldFunctionObjects);\n"
                "        setFormat vtk;\n        formatOptions { vtk { legacy true; format ascii; } }\n"
                "        direction " + std::string(dirs[std::max(0, std::min(2, streamDir_))]) + ";\n"
                "        lifeTime 10000;\n        nSubCycle 5;\n        cloud particleTracks" + std::to_string(k) + ";\n        fields (p U);\n        U U;\n"
                "        seedSampleSet\n        {\n            type cloud;\n            axis xyz;\n            points (" + pts + " );\n        }\n    }\n";
        ++todo;
    }
    dict += "}\n";
    if (todo == 0) { log(fmt("Sweep: all %d steps already traced.", sweep_.count)); return; }
    if (!mayWriteRun(runDir_)) return;
    util::writeText(join(join(runDir_, "system"), "streamLinesSweep"), dict);
    std::string err;
    std::string cmd = postProcessCmd("-dict system/streamLinesSweep -time " + ft + " -fields \"(p U)\"", err);
    if (cmd.empty()) { log(err, 2); return; }
    if (!streamJob_.start(cmd, runDir_, engine_.env())) return;
    streaming_ = true;
    streamJobTime_ = ft;
    streamJobFunc_ = "sweep";
    log(fmt("Tracing a sweep of %d rakes x %d streamlines in one job (flow fields of t = %s)...", todo, sweep_.n, ft.c_str()));
}

// show step k: the rake becomes the line seeds, and its traced set is loaded (traced on the spot if missing)
void App::showSweepStep(int k) {
    if (!sweep_.on) return;
    k = std::max(0, std::min(sweep_.count - 1, k));
    float y = sweep_.count <= 1 ? sweep_.y0 : sweep_.y0 + (sweep_.y1 - sweep_.y0) * (float)k / (float)(sweep_.count - 1);
    streamSeedType_ = 0;
    streamN_ = sweep_.n;
    streamA_ = V3(sweep_.x, y, sweep_.z0);
    streamB_ = V3(sweep_.x, y, sweep_.z1);
    streamInit_ = true;
    showStream_ = true;
    if (streamTime_.empty()) streamTime_ = nearestFieldTime(results_.surfaceTime);
    streamAppliedFunc_ = streamFunc();
    streamFailKey_.clear();
    finishStream();
}

void App::computeStreamlines(const std::string& ft) {
    if (streaming_ || runDir_.empty() || ft.empty()) return;
    std::vector<V3> seeds;
    streamSeeds(seeds);
    std::string func = streamFunc();
    std::string pts;
    for (auto& p : seeds) pts += fmt(" (%.6g %.6g %.6g)", p.x, p.y, p.z);
    const char* dirs[] = {"forward", "backward", "bidirectional"};
    std::string dict = "FoamFile { version 2.0; format ascii; class dictionary; object streamLines3d; }\n"
                       "functions\n{\n    " + func + "\n    {\n        type streamLine;\n        libs (fieldFunctionObjects);\n"
                       "        setFormat vtk;\n        formatOptions { vtk { legacy true; format ascii; } }\n"
                       "        direction " + dirs[std::max(0, std::min(2, streamDir_))] + ";\n"
                       "        lifeTime 10000;\n        nSubCycle 5;\n        cloud particleTracks3d;\n        fields (p U);\n        U U;\n"
                       "        seedSampleSet\n        {\n            type cloud;\n            axis xyz;\n            points (" + pts + " );\n        }\n    }\n}\n";
    if (!mayWriteRun(runDir_)) return;
    util::writeText(join(join(runDir_, "system"), "streamLines3d"), dict);
    std::string err;
    std::string cmd = postProcessCmd("-dict system/streamLines3d -time " + ft + " -fields \"(p U)\"", err);
    if (cmd.empty()) { log(err, 2); return; }
    if (!streamJob_.start(cmd, runDir_, engine_.env())) return;
    streaming_ = true;
    streamJobTime_ = ft;
    streamJobFunc_ = func;
    log(fmt("Tracing %zu streamlines (flow fields of t = %s)...", seeds.size(), ft.c_str()));
}

static std::string streamFile(const std::string& runDir, const std::string& func, const std::string& t) {
    return join(join(join(join(join(runDir, "postProcessing"), "sets"), func), t), "track0.vtk");
}

void App::finishStream() {
    if (streaming_ && streamJob_.done()) {
        streaming_ = false;
        std::string err;
        if (!streamJob_.collect(err)) { log("Streamlines failed: " + err, 2); streamFailKey_ = streamJobFunc_ + "@" + streamJobTime_; }
    }
    if (runDir_.empty() || streamTime_.empty() || streaming_) return;   // nothing applied yet, or busy
    // follow the time steps: the streamlines of the shown step (from its nearest saved fields)
    std::string ft = streamFollow_ ? nearestFieldTime(results_.surfaceTime) : streamTime_;
    if (ft.empty()) return;
    std::string func = streamAppliedFunc_;
    std::string key = func + "@" + ft;
    if (key == streamShown_) return;
    std::string f = streamFile(runDir_, func, ft);
    if (!util::fileExists(f)) {
        // trace it, unless it failed before or the seeds were edited and not applied yet
        if (key != streamFailKey_ && streamFunc() == func) computeStreamlines(ft);
        return;
    }
    Surface s;
    std::string err;
    streamShown_ = key;
    if (!readVtkLegacy(f, s, err) || s.segs.empty()) {
        log("No streamlines in " + f + (err.empty() ? " (are the seeds inside the flow domain?)" : ": " + err), 1);
        return;
    }
    streamData_ = std::move(s);
    uploadStream();
}

void App::uploadStream() {
    streamGpu_.release();
    const Surface& s = streamData_;
    if (s.segs.empty()) return;
    std::vector<float> v(s.pts.size(), 0.f);
    auto U = s.fields.find("U");
    auto P = s.fields.find("p");
    for (size_t i = 0; i < s.pts.size(); ++i) {
        if (streamField_ == 2) { if (P != s.fields.end() && i < P->second.data.size()) v[i] = P->second.data[i]; }
        else if (U != s.fields.end() && 3 * i + 2 < U->second.data.size()) {
            const float* u = &U->second.data[3 * i];
            v[i] = streamField_ == 1 ? u[0] : std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
        }
    }
    if (streamAuto_ && !v.empty()) {
        streamLo_ = *std::min_element(v.begin(), v.end());
        streamHi_ = *std::max_element(v.begin(), v.end());
        if (streamHi_ <= streamLo_) streamHi_ = streamLo_ + 1;
    }
    std::vector<LineVert> L;
    L.reserve(s.segs.size());
    float span = std::max(1e-6f, streamHi_ - streamLo_);
    for (uint32_t k : s.segs) {
        if (k >= s.pts.size()) continue;
        V3 c = colorMapSample(streamCmap_, std::max(0.f, std::min(1.f, (v[k] - streamLo_) / span)));
        L.push_back({s.pts[k], rgba8(c.x, c.y, c.z, 1)});
    }
    if (L.size() % 2) L.pop_back();
    renderer_.uploadLines(streamGpu_, L);
    // arrow glyphs
    streamArrows_.clear();
    float acc = 0;
    int prevEnd = -1;
    for (size_t k = 0; k + 1 < s.segs.size(); k += 2) {
        uint32_t a = s.segs[k], b = s.segs[k + 1];
        if (a >= s.pts.size() || b >= s.pts.size()) continue;
        if ((int)a != prevEnd) acc = streamArrowGap_ * 0.5f;   // a new line
        prevEnd = (int)b;
        V3 d = s.pts[b] - s.pts[a];
        float len = std::sqrt(dot(d, d));
        if (len < 1e-9f) continue;
        acc += len;
        if (acc < streamArrowGap_) continue;
        acc = 0;
        V3 f = d * (1.f / len);
        V3 u = std::fabs(f.z) < 0.9f ? cross(f, V3(0, 0, 1)) : cross(f, V3(0, 1, 0));
        u = u * (1.f / std::sqrt(std::max(1e-12f, dot(u, u))));
        V3 w = cross(f, u);
        float H = streamArrowSize_, R = streamArrowRadius_;
        V3 base = s.pts[b] - f * (H * 0.5f), tip = s.pts[b] + f * (H * 0.5f);
        V3 c = colorMapSample(streamCmap_, std::max(0.f, std::min(1.f, (v[b] - streamLo_) / span)));
        uint32_t col = rgba8(c.x, c.y, c.z, 1), dark = rgba8(c.x * 0.6f, c.y * 0.6f, c.z * 0.6f, 1);
        const int N = 8;
        for (int i = 0; i < N; ++i) {
            float t0 = 6.2831853f * i / N, t1 = 6.2831853f * (i + 1) / N;
            V3 p0 = base + (u * std::cos(t0) + w * std::sin(t0)) * R, p1 = base + (u * std::cos(t1) + w * std::sin(t1)) * R;
            uint32_t side = (i % 2) ? col : rgba8(std::min(1.f, c.x * 1.15f), std::min(1.f, c.y * 1.15f), std::min(1.f, c.z * 1.15f), 1);
            streamArrows_.push_back({tip, side}); streamArrows_.push_back({p0, side}); streamArrows_.push_back({p1, side});
            streamArrows_.push_back({base, dark}); streamArrows_.push_back({p1, dark}); streamArrows_.push_back({p0, dark});
        }
    }
}

void App::drawStreamInScene() {
    if (ws_ != Workspace::Results || !streamVisible_ || !streamGpu_.vao) return;
    if (streamMode_ == 0 || streamArrowLines_) renderer_.drawLines(streamGpu_, streamMode_ == 0 ? streamWidth_ : std::max(1.f, streamWidth_ * 0.5f));
    if (streamMode_ == 1 && !streamArrows_.empty()) renderer_.drawTriangles(streamArrows_, true, true);
}

// seed points and rake in the viewport while the panel is open

// centre and "radius" of the seeds, for the gizmo: cloud = centre / radius, line = middle / half length,
// grid = middle / half the larger side
void App::streamCentreRadius(V3& c, float& r, V3& rdir) const {
    if (streamSeedType_ == 0) {
        c = (streamA_ + streamB_) * 0.5f;
        V3 d = streamB_ - streamA_;
        float L = std::sqrt(dot(d, d));
        r = L * 0.5f;
        rdir = L > 1e-9f ? d * (1.f / L) : V3(0, 0, 1);
    } else if (streamSeedType_ == 1) {
        c = V3(streamGx_, (streamGlo_.y + streamGhi_.y) * 0.5f, (streamGlo_.z + streamGhi_.z) * 0.5f);
        float hy = std::fabs(streamGhi_.y - streamGlo_.y) * 0.5f, hz = std::fabs(streamGhi_.z - streamGlo_.z) * 0.5f;
        r = std::max(hy, hz);
        rdir = hz >= hy ? V3(0, 0, 1) : V3(0, 1, 0);
    } else {
        c = streamC_;
        r = streamR_;
        rdir = V3(0, 0, 1);
    }
}

void App::applyStream() {
    std::string ft = nearestFieldTime(results_.surfaceTime);
    if (runDir_.empty() || ft.empty() || !engine_.ok()) return;
    streamShown_.clear();
    streamFailKey_.clear();
    streamTime_ = ft;
    streamAppliedFunc_ = streamFunc();
    finishStream();
}

void App::drawStreamSeeds(ImVec2 o, ImVec2 size) {
    if (!showStream_ || ws_ != Workspace::Results) return;
    if (!streamInit_) defaultStreamSeeds();
    std::vector<V3> seeds;
    streamSeeds(seeds);
    float sc = 1.f / ImGui::GetIO().DisplayFramebufferScale.x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(o, ImVec2(o.x + size.x, o.y + size.y), true);
    auto P = [&](const V3& p, ImVec2& out) { float x, y; if (!renderer_.project(p, x, y)) return false; out = ImVec2(o.x + x * sc, o.y + y * sc); return true; };
    ImU32 col = IM_COL32(255, 210, 60, 255);
    ImVec2 a, b;
    if (streamSeedType_ == 0) {
        if (P(streamA_, a) && P(streamB_, b)) dl->AddLine(a, b, col, 2.f);
    } else if (streamSeedType_ == 1) {
        V3 q[4] = {V3(streamGx_, streamGlo_.y, streamGlo_.z), V3(streamGx_, streamGhi_.y, streamGlo_.z), V3(streamGx_, streamGhi_.y, streamGhi_.z), V3(streamGx_, streamGlo_.y, streamGhi_.z)};
        ImVec2 s[4];
        bool ok = true;
        for (int k = 0; k < 4; ++k) ok &= P(q[k], s[k]);
        if (ok) dl->AddQuad(s[0], s[1], s[2], s[3], col, 2.f);
    }
    for (auto& p : seeds) if (P(p, a)) dl->AddCircleFilled(a, 3.f, col);
    if (streamSeedType_ >= 2 && streamHasFocus_ && P(streamC_, a) && P(streamFocus_, b)) {
        dl->AddLine(a, b, IM_COL32(255, 210, 60, 140), 1.f);
        dl->AddCircle(b, 7.f, col, 0, 2.f);
        dl->AddText(ImVec2(b.x + 9, b.y - 8), col, "focus");
    }
    // ---- gizmo: three arrows move the seeds, the square handle sets the radius (hidden while filming)
    if (!film_.on) {
        V3 C, rdir;
        float R;
        streamCentreRadius(C, R, rdir);
        float fs = ImGui::GetFontSize();
        float worldPerPix = 2 * cam_.orthoHalfHeight() / std::max(1.f, vpSize_.y);
        float Lw = fs * 4.f * worldPerPix;
        ImVec2 c2;
        if (P(C, c2)) {
            ImVec2 mp = ImGui::GetIO().MousePos;
            const ImU32 axc[3] = {IM_COL32(235, 70, 70, 255), IM_COL32(90, 200, 90, 255), IM_COL32(80, 140, 255, 255)};
            int hover = -1;
            ImVec2 ends[4], dirs[4];
            float lens[4];
            for (int ax = 0; ax < 3; ++ax) {
                V3 e(ax == 0, ax == 1, ax == 2);
                ImVec2 t2;
                if (!P(C + e * Lw, t2)) { lens[ax] = 0; continue; }
                ImVec2 d(t2.x - c2.x, t2.y - c2.y);
                float l = std::sqrt(d.x * d.x + d.y * d.y);
                lens[ax] = l; ends[ax] = t2; dirs[ax] = l > 1e-3f ? ImVec2(d.x / l, d.y / l) : ImVec2(0, 0);
                if (l < 6) continue;   // looking along this axis
                float tt = std::max(0.f, std::min(1.f, ((mp.x - c2.x) * dirs[ax].x + (mp.y - c2.y) * dirs[ax].y) / l));
                float dx = c2.x + d.x * tt - mp.x, dy = c2.y + d.y * tt - mp.y;
                if (tt > 0.2f && dx * dx + dy * dy < 49) hover = ax;
            }
            // radius handle
            bool hasR = streamSeedType_ != 3;
            if (hasR) {
                ImVec2 h2, hd;
                lens[3] = 0;
                if (P(C + rdir * R, h2) && P(C + rdir * Lw, hd)) {
                    ImVec2 d(hd.x - c2.x, hd.y - c2.y);
                    float ld = std::sqrt(d.x * d.x + d.y * d.y);
                    float l = std::sqrt((h2.x - c2.x) * (h2.x - c2.x) + (h2.y - c2.y) * (h2.y - c2.y));
                    dirs[3] = ld > 1e-3f ? ImVec2(d.x / ld, d.y / ld) : ImVec2(0.7071f, -0.7071f);
                    float off = std::max(l, 24.f);   // keep the handle clear of the centre when the radius is small
                    ends[3] = ImVec2(c2.x + dirs[3].x * off, c2.y + dirs[3].y * off);
                    lens[3] = off;
                    if (streamSeedType_ == 2) dl->AddCircle(c2, std::max(3.f, l), IM_COL32(255, 210, 60, 160), 48, 1.5f);
                    dl->AddLine(c2, ends[3], IM_COL32(255, 255, 255, 120), 1.f);
                    if ((mp.x - ends[3].x) * (mp.x - ends[3].x) + (mp.y - ends[3].y) * (mp.y - ends[3].y) < 64) hover = 3;
                }
            }
            for (int ax = 0; ax < 3; ++ax) {
                if (lens[ax] < 6) continue;
                bool hi = hover == ax || streamDrag_ == ax;
                ImU32 cc = hi ? IM_COL32(255, 230, 120, 255) : axc[ax];
                dl->AddLine(c2, ends[ax], cc, hi ? 3.5f : 2.5f);
                ImVec2 dd = dirs[ax], e2 = ends[ax];
                dl->AddTriangleFilled(ImVec2(e2.x + dd.x * 9, e2.y + dd.y * 9), ImVec2(e2.x - dd.y * 4.5f, e2.y + dd.x * 4.5f), ImVec2(e2.x + dd.y * 4.5f, e2.y - dd.x * 4.5f), cc);
            }
            if (hasR && lens[3] > 0) {
                bool hi = hover == 3 || streamDrag_ == 3;
                ImVec2 h2 = ends[3];
                dl->AddRectFilled(ImVec2(h2.x - 5, h2.y - 5), ImVec2(h2.x + 5, h2.y + 5), hi ? IM_COL32(255, 230, 120, 255) : IM_COL32(255, 255, 255, 230));
                dl->AddRect(ImVec2(h2.x - 5, h2.y - 5), ImVec2(h2.x + 5, h2.y + 5), IM_COL32(0, 0, 0, 200));
            }
            dl->AddCircleFilled(c2, 4.f, IM_COL32(255, 255, 255, 230));
            if (hover >= 0 && streamDrag_ < 0)
                ImGui::SetTooltip(hover == 3 ? (streamSeedType_ == 0 ? "Drag: rake length" : streamSeedType_ == 1 ? "Drag: grid size" : "Drag: stream radius")
                                             : "Drag: move the seeds (Ctrl: 5 cm steps)");
            // start a drag
            if (hover >= 0 && streamDrag_ < 0 && dragMode_ == 0 && vpHovered_ && ImGui::IsMouseClicked(0) && !streamPicking_) {
                streamDrag_ = hover;
                streamDragMouse_ = mp;
                streamDragA_ = streamA_; streamDragB_ = streamB_; streamDragC_ = streamC_;
                streamDragGlo_ = streamGlo_; streamDragGhi_ = streamGhi_; streamDragGx_ = streamGx_;
                streamDragR_ = R;
                dragMode_ = 3;
            }
            if (streamDrag_ >= 0) {
                int ax = streamDrag_;
                float l = std::max(1e-3f, lens[ax]);
                float along = (mp.x - streamDragMouse_.x) * dirs[ax].x + (mp.y - streamDragMouse_.y) * dirs[ax].y;
                if (ax < 3) {
                    float stepm = ImGui::GetIO().KeyCtrl ? 0.05f : 0.002f;
                    float mv = std::round(along / l * Lw / stepm) * stepm;
                    V3 e(ax == 0, ax == 1, ax == 2);
                    streamA_ = streamDragA_ + e * mv; streamB_ = streamDragB_ + e * mv; streamC_ = streamDragC_ + e * mv;
                    streamGlo_ = streamDragGlo_ + e * mv; streamGhi_ = streamDragGhi_ + e * mv;
                    streamGx_ = streamDragGx_ + (ax == 0 ? mv : 0);
                } else {
                    // radius: pixels along the handle direction -> metres
                    float r0 = std::max(1e-4f, streamDragR_);
                    float nr = std::max(0.002f, r0 + along * worldPerPix);
                    nr = std::round(nr / 0.001f) * 0.001f;
                    if (streamSeedType_ == 0) {
                        V3 m = (streamDragA_ + streamDragB_) * 0.5f;
                        streamA_ = m - rdir * nr; streamB_ = m + rdir * nr;
                    } else if (streamSeedType_ == 1) {
                        float k = nr / r0;
                        V3 m = (streamDragGlo_ + streamDragGhi_) * 0.5f;
                        streamGlo_ = m + (streamDragGlo_ - m) * k; streamGhi_ = m + (streamDragGhi_ - m) * k;
                        streamGlo_.x = streamGhi_.x = streamGx_;
                    } else streamR_ = nr;
                }
                if (!ImGui::IsMouseDown(0)) {
                    streamDrag_ = -1;
                    dragMode_ = 0;
                    skipPickFrame_ = frameNo_;
                    if (streamAutoApply_ && !streamTime_.empty()) applyStream();
                }
            }
        }
    }
    if (streamPicking_) dl->AddText(ImVec2(o.x + 12, o.y + size.y - 40), col, "Click on the vehicle where the stream should go (Esc cancels)");
    if (streamPicking_ && ImGui::IsKeyPressed(ImGuiKey_Escape)) streamPicking_ = false;
    dl->PopClipRect();
}

void App::drawStreamPanel() {
    if (!showStream_) return;
    float fs = ImGui::GetFontSize();
    if (!streamInit_) defaultStreamSeeds();
    // first time: a tab next to RESULTS
    if (ImGuiWindow* r = ImGui::FindWindowByName("RESULTS")) if (r->DockId) ImGui::SetNextWindowDockID(r->DockId, ImGuiCond_FirstUseEver);
    static bool wasOpen = false;
    if (!wasOpen) ImGui::SetNextWindowFocus();
    wasOpen = true;
    if (!ImGui::Begin("STREAMLINES", &showStream_)) { ImGui::End(); return; }
    if (!showStream_) wasOpen = false;
    bool seedsChanged = false, styleChanged = false;
    (void)seedsChanged;
    ImGui::TextDisabled("SEEDS");
    const char* types[] = {"Line (rake)", "Grid (x = const)", "Point cloud (focused stream)", "Point (single line)"};
    ImGui::SetNextItemWidth(fs * 13);
    if (ImGui::Combo("Seed type", &streamSeedType_, types, 4)) seedsChanged = true;
    float step = 0.01f;
    if (streamSeedType_ == 0) {
        ImGui::SetNextItemWidth(fs * 14);
        seedsChanged |= ImGui::DragFloat3("Point 1 (m)", &streamA_.x, step, -100, 100, "%.3f");
        ImGui::SetNextItemWidth(fs * 14);
        seedsChanged |= ImGui::DragFloat3("Point 2 (m)", &streamB_.x, step, -100, 100, "%.3f");
        ImGui::SetNextItemWidth(fs * 8);
        if (ImGui::DragInt("Resolution (seeds)", &streamN_, 0.2f, 1, 400)) { streamN_ = std::max(1, std::min(400, streamN_)); seedsChanged = true; }
    } else if (streamSeedType_ >= 2) {
        if (ImGui::Button(streamPicking_ ? "Click on the vehicle..." : "Pick focus on the vehicle", ImVec2(fs * 13, 0))) streamPicking_ = !streamPicking_;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click a point on the vehicle: the seeds move upstream of it,\nso the stream flows onto that point.");
        if (streamHasFocus_) { ImGui::SameLine(); ImGui::TextDisabled("focus (%.2f, %.2f, %.2f)", streamFocus_.x, streamFocus_.y, streamFocus_.z); }
        ImGui::SetNextItemWidth(fs * 14);
        seedsChanged |= ImGui::DragFloat3("Center (m)", &streamC_.x, step * 0.5f, -100, 100, "%.3f");
        if (streamSeedType_ == 2) {
            ImGui::SetNextItemWidth(fs * 8);
            seedsChanged |= ImGui::DragFloat("Radius (m)", &streamR_, 0.001f, 0.001f, 5.f, "%.3f");
            ImGui::SetNextItemWidth(fs * 8);
            if (ImGui::DragInt("Number of points", &streamN_, 0.2f, 1, 400)) { streamN_ = std::max(1, std::min(400, streamN_)); seedsChanged = true; }
        }
    } else {
        ImGui::SetNextItemWidth(fs * 8);
        seedsChanged |= ImGui::DragFloat("x (m)", &streamGx_, step, -100, 100, "%.3f");
        float y[2] = {streamGlo_.y, streamGhi_.y}, z[2] = {streamGlo_.z, streamGhi_.z};
        ImGui::SetNextItemWidth(fs * 10);
        if (ImGui::DragFloat2("y from / to (m)", y, step, -100, 100, "%.3f")) { streamGlo_.y = y[0]; streamGhi_.y = y[1]; seedsChanged = true; }
        ImGui::SetNextItemWidth(fs * 10);
        if (ImGui::DragFloat2("z from / to (m)", z, step, -100, 100, "%.3f")) { streamGlo_.z = z[0]; streamGhi_.z = z[1]; seedsChanged = true; }
        int n[2] = {streamNy_, streamNz_};
        ImGui::SetNextItemWidth(fs * 8);
        if (ImGui::DragInt2("Seeds y x z", n, 0.1f, 1, 40)) { streamNy_ = std::max(1, std::min(40, n[0])); streamNz_ = std::max(1, std::min(40, n[1])); seedsChanged = true; }
    }
    if (ImGui::SmallButton("In front of the vehicle")) { defaultStreamSeeds(); seedsChanged = true; }
    ImGui::SameLine();
    std::vector<V3> seeds;
    streamSeeds(seeds);
    ImGui::TextDisabled("%zu seeds (yellow in the viewport)", seeds.size());
    ImGui::Checkbox("Trace again after moving the gizmo", &streamAutoApply_);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("In the viewport: drag the red / green / blue arrows to move the seeds,\nthe white square to change the radius (rake length, grid size).");
    const char* dirs[] = {"FORWARD", "BACKWARD", "BOTH"};
    ImGui::SetNextItemWidth(fs * 8);
    if (ImGui::Combo("Integration direction", &streamDir_, dirs, 3)) seedsChanged = true;
    ImGui::Separator();
    ImGui::TextDisabled("COLORING");
    ImGui::SetNextItemWidth(fs * 6);
    if (ImGui::Combo("Color by", &streamField_, kStreamFields, 3)) { streamAuto_ = true; styleChanged = true; }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(fs * 7);
    int cm = (int)streamCmap_;
    if (ImGui::BeginCombo("##cmap", colorMapName(streamCmap_))) {
        for (int i = 0; i < colorMapCount(); ++i)
            if (ImGui::Selectable(colorMapName((ColorMap)i), i == cm)) { streamCmap_ = (ColorMap)i; styleChanged = true; }
        ImGui::EndCombo();
    }
    // legend bar
    {
        ImVec2 p = ImGui::GetCursorScreenPos();
        float W = fs * 16, H = fs * 0.7f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        for (int k = 0; k < 64; ++k) {
            V3 c = colorMapSample(streamCmap_, (k + 0.5f) / 64);
            dl->AddRectFilled(ImVec2(p.x + W * k / 64, p.y), ImVec2(p.x + W * (k + 1) / 64 + 1, p.y + H), IM_COL32((int)(c.x * 255), (int)(c.y * 255), (int)(c.z * 255), 255));
        }
        ImGui::Dummy(ImVec2(W, H));
    }
    float r[2] = {streamLo_, streamHi_};
    ImGui::SetNextItemWidth(fs * 12);
    if (ImGui::DragFloat2("Range", r, std::max(1e-3f, std::fabs(streamHi_ - streamLo_) * 0.005f))) { streamLo_ = r[0]; streamHi_ = r[1]; streamAuto_ = false; styleChanged = true; }
    ImGui::SameLine();
    if (ImGui::Checkbox("Auto", &streamAuto_)) styleChanged = true;
    ImGui::Separator();
    ImGui::TextDisabled("STYLE");
    const char* modes[] = {"Line", "Arrow"};
    ImGui::SetNextItemWidth(fs * 6);
    ImGui::Combo("Mode", &streamMode_, modes, 2);
    ImGui::SetNextItemWidth(fs * 10);
    ImGui::SliderFloat("Stroke weight", &streamWidth_, 1.f, 12.f, "%.1f px");
    if (streamMode_ == 1) {
        ImGui::SetNextItemWidth(fs * 12);
        if (ImGui::SliderFloat("Arrow pitch (m)", &streamArrowGap_, 0.02f, 1.0f, "%.3f", ImGuiSliderFlags_Logarithmic)) styleChanged = true;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Distance between arrows along each streamline (Ctrl+click to type)");
        ImGui::SetNextItemWidth(fs * 12);
        if (ImGui::SliderFloat("Arrow radius (m)", &streamArrowRadius_, 0.002f, 0.2f, "%.3f", ImGuiSliderFlags_Logarithmic)) styleChanged = true;
        ImGui::SetNextItemWidth(fs * 12);
        if (ImGui::SliderFloat("Arrow length (m)", &streamArrowSize_, 0.005f, 0.5f, "%.3f", ImGuiSliderFlags_Logarithmic)) styleChanged = true;
        ImGui::Checkbox("Lines between the arrows", &streamArrowLines_);
    }
    ImGui::Checkbox("Show streamlines", &streamVisible_);
    ImGui::SameLine();
    ImGui::Checkbox("Follow time steps", &streamFollow_);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("While playing the TIME STEPS, trace the streamlines again for each step\n(from its nearest saved flow fields; traced sets are kept and reused).");
    ImGui::Separator();
    std::string ft = nearestFieldTime(results_.surfaceTime);
    bool can = !runDir_.empty() && !ft.empty() && engine_.ok();
    ImGui::BeginDisabled(!can || streaming_);
    if (ImGui::Button(streaming_ ? "Tracing..." : "Apply  (trace streamlines)", ImVec2(fs * 14, 0))) {
        applyStream();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Clear")) { streamData_ = Surface(); streamGpu_.release(); streamTime_.clear(); streamShown_.clear(); streamAppliedFunc_.clear(); }
    if (runDir_.empty()) ImGui::TextDisabled("Open or run a case first.");
    else if (ft.empty()) ImGui::TextDisabled("This run has no saved flow fields (U) to trace through yet.");
    else if (!streamData_.segs.empty()) ImGui::TextDisabled("%zu line segments, flow fields of t = %s", streamData_.segs.size() / 2, streamTime_.c_str());
    else ImGui::TextDisabled("Flow fields of t = %s will be used.", ft.c_str());
    if (!streamTime_.empty() && streamFunc() != streamAppliedFunc_) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kWarn), "Seeds changed: Apply to trace them.");
    if (styleChanged) uploadStream();
    ImGui::End();
}
