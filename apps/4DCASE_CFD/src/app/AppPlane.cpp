// 4D CASE CFD - RESULTS: time playback bar and cut planes moved with a gizmo (re-sampled by OpenFOAM postProcess)
#include "App.h"
#include "Icons.h"
#include "Theme.h"
#include "Util.h"
#include "../engine/Process.h"
#include <cmath>
#include <thread>

using util::fmt;
using util::join;

static int planeAxis(const std::string& name) { return name == "planeX" ? 0 : name == "planeY" ? 1 : name == "planeZ" ? 2 : -1; }

double& App::planePos(int axis) { return axis == 0 ? model_.post.cutX : axis == 1 ? model_.post.cutY : model_.post.cutZ; }

// ---------------------------------------------------------------- time steps (fields written by the solver)
std::vector<std::string> App::fieldTimes() const {
    double now = util::secondsSinceStart();
    if (fieldTimesDir_ == runDir_ && fieldTimesAt_ >= 0 && now - fieldTimesAt_ < 1.0) return fieldTimesCache_;
    fieldTimesDir_ = runDir_;
    fieldTimesAt_ = now;
    std::vector<std::pair<double, std::string>> t;
    std::string base = runDir_;
    if (util::dirExists(join(runDir_, "processor0"))) base = join(runDir_, "processor0");
    for (const std::string& d : util::listDir(base, true, false)) {
        char* e; double v = strtod(d.c_str(), &e);
        if (*e == 0 && v > 0 && util::fileExists(join(join(base, d), "U"))) t.push_back({v, d});
    }
    std::sort(t.begin(), t.end());
    fieldTimesCache_.clear();
    for (auto& x : t) fieldTimesCache_.push_back(x.second);
    return fieldTimesCache_;
}

// the solver writes full fields only at write times; a moved plane is cut from the nearest of them
std::string App::nearestFieldTime(const std::string& t) const {
    auto times = fieldTimes();
    if (times.empty()) return "";
    char* e;
    double v = strtod(t.c_str(), &e);
    if (t.empty() || *e) return times.back();
    std::string best = times.front();
    double bd = 1e300;
    for (auto& x : times) { double d = std::fabs(atof(x.c_str()) - v); if (d < bd) { bd = d; best = x; } }
    return best;
}

// one postProcess function (and output folder) per plane position, so every cut is kept and reused
std::string App::planeFunc(const std::string& name) const {
    auto it = movedPlanes_.find(name);
    double pos = it != movedPlanes_.end() ? it->second : 0;
    long mm = std::lround(pos * 1000);
    return fmt("moved_%s_%s%ld", name.c_str(), mm < 0 ? "m" : "", std::labs(mm));
}

void App::resetPostState() {
    movedPlanes_.clear();
    movedSurf_.clear();
    movedKey_.clear();
    streamData_ = Surface();
    streamGpu_.release();
    streamTime_.clear();
    streamShown_.clear();
    streamInit_ = false;
    streamArrows_.clear();
    streamHasFocus_ = false;
    streamPicking_ = false;
    streamAppliedFunc_.clear();
    streamFailKey_.clear();
}

void App::resamplePlane(const std::string& name, const std::vector<std::string>& times) {
    if (resampling_ || runDir_.empty() || times.empty()) return;
    int ax = planeAxis(name);
    if (ax < 0) return;
    V3 n(ax == 0, ax == 1, ax == 2);
    V3 p(ax == 0 ? (float)model_.post.cutX : 0, ax == 1 ? (float)model_.post.cutY : 0, ax == 2 ? (float)model_.post.cutZ : 0);
    std::string func = planeFunc(name);
    std::string dict = "FoamFile { version 2.0; format ascii; class dictionary; object samplePlanes; }\n"
                       "functions\n{\n    " + func + "\n    {\n        type surfaces;\n        libs (sampling);\n        surfaceFormat vtk;\n"
                       "        formatOptions { vtk { format binary; legacy true; } }\n        fields (p U Q UMean pMean);\n        interpolationScheme cellPoint;\n"
                       "        surfaces\n        {\n            " + name + "\n            {\n                type cuttingPlane;\n                planeType pointAndNormal;\n" +
                       fmt("                pointAndNormalDict { point (%.6g %.6g %.6g); normal (%g %g %g); }\n", p.x, p.y, p.z, n.x, n.y, n.z) +
                       "                interpolate true;\n            }\n        }\n    }\n}\n";
    if (!mayWriteRun(runDir_)) return;
    util::writeText(join(join(runDir_, "system"), "samplePlanes"), dict);
    // postProcess only loads the fields named on its command line
    std::string fdir = util::dirExists(join(runDir_, "processor0")) ? join(join(runDir_, "processor0"), times.front()) : join(runDir_, times.front());
    std::string flist, tlist;
    for (const char* f : {"p", "U", "Q", "UMean", "pMean"})
        if (util::fileExists(join(fdir, f))) flist += std::string(flist.empty() ? "" : " ") + f;
    for (auto& t : times) tlist += (tlist.empty() ? "" : ",") + t;
    std::string err;
    std::string cmd = postProcessCmd("-dict system/samplePlanes -time \"" + tlist + "\" -fields \"(" + flist + ")\"", err);
    if (cmd.empty()) { log(err, 2); return; }
    if (!resampleJob_.start(cmd, runDir_, engine_.env())) return;
    resampling_ = true;
    resampleName_ = name;
    resampleTime_ = times.front();
    log("Cutting " + name + fmt(" at %.3f m (", planePos(ax)) + (times.size() == 1 ? "fields of t = " + times.front() : fmt("%zu saved time steps", times.size())) + ")...");
}

// postProcess on the run: in parallel when the run is decomposed (and MPI is there), else serial
std::string App::postProcessCmd(const std::string& args, std::string& err) {
    int np = 0;
    for (const std::string& d : util::listDir(runDir_, true, false)) if (util::startsWith(d, "processor")) ++np;
    if (np > 1 && !engine_.canParallel()) np = 1;
    if (!engine_.selectPstream(np > 1, err)) return "";
    return engine_.command("postProcess", args, runDir_, np > 1 ? np : 1);
}

void App::finishResample() {
    if (!resampling_ || !resampleJob_.done()) return;
    resampling_ = false;
    std::string err;
    if (!resampleJob_.collect(err)) { log("Re-sampling the plane failed: " + err, 2); return; }
    movedKey_.erase(resampleName_);
    applyMovedPlanes();
    log(resampleName_ + " moved.");
}

// a plane moved by the gizmo, the RESULTS panel or the "cut" command keeps that position for every time step
void App::movePlaneTo(const std::string& name, double pos) {
    int ax = planeAxis(name);
    if (ax < 0) return;
    planePos(ax) = pos;
    movedPlanes_[name] = pos;
    movedKey_.erase(name);
    std::string ft = nearestFieldTime(results_.surfaceTime);
    if (ft.empty()) { log("No saved flow fields in this run to cut a new plane from.", 1); return; }
    if (resampling_) { log("Still cutting the previous plane; try again in a moment.", 1); return; }
    resamplePlane(name, {ft});
}

// after every time-step change: show each moved plane at its moved position (never the solver's original cut)
void App::applyMovedPlanes() {
    if (movedPlanes_.empty() || runDir_.empty()) return;
    std::string pp = join(runDir_, "postProcessing");
    for (auto& mp : movedPlanes_) {
        const std::string& name = mp.first;
        std::string func = planeFunc(name);
        std::string ft = nearestFieldTime(results_.surfaceTime);
        std::string file = ft.empty() ? "" : join(join(join(pp, func), ft), name + ".vtk");
        bool have = !file.empty() && util::fileExists(file);
        if (have && movedKey_[name] != func + "@" + ft) {
            Surface s;
            std::string err;
            if (readVtkLegacy(file, s, err) && s.valid()) { s.name = name; movedSurf_[name] = std::move(s); movedKey_[name] = func + "@" + ft; }
        }
        if (!have && !resampling_ && !ft.empty()) {
            // cut the missing time steps: all of them while playing, else only this one
            std::vector<std::string> todo;
            if (playing_) {
                for (auto& t : fieldTimes())
                    if (!util::fileExists(join(join(join(pp, func), t), name + ".vtk"))) todo.push_back(t);
            } else todo.push_back(ft);
            resamplePlane(name, todo);
        }
        auto it = movedSurf_.find(name);
        if (it == movedSurf_.end()) continue;   // nothing cut yet: keep what is shown
        bool replaced = false;
        for (auto& x : results_.surfaces) if (x.name == name) { x = it->second; replaced = true; break; }
        if (!replaced) results_.surfaces.push_back(it->second);
        for (auto& v : surfViews_) if (v.name == name) v.dirty = true;
    }
}

// ---------------------------------------------------------------- viewport: plane handle
void App::drawPlaneGizmo(ImVec2 o, ImVec2 size) {
    if (ws_ != Workspace::Results || domainShown() || !planeHandle_) return;
    // the plane to move: the selected one, else the only visible plane
    int vi = -1;
    if (sel_.kind == SelKind::Surface && sel_.index >= 0 && sel_.index < (int)surfViews_.size() && planeAxis(surfViews_[sel_.index].name) >= 0) vi = sel_.index;
    if (vi < 0) {
        int n = 0;
        for (size_t i = 0; i < surfViews_.size(); ++i)
            if (surfViews_[i].visible && planeAxis(surfViews_[i].name) >= 0) { vi = (int)i; ++n; }
        if (n != 1) vi = n > 1 ? vi : -1;
    }
    if (vi < 0 || !surfViews_[vi].visible) return;
    int ax = planeAxis(surfViews_[vi].name);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float sc = 1.f / ImGui::GetIO().DisplayFramebufferScale.x;
    float fs = ImGui::GetFontSize();
    Box3 g = model_.geometryBounds();
    if (!g.valid()) return;
    V3 n(ax == 0, ax == 1, ax == 2);
    double& pos = planePos(ax);
    float cur = planeDrag_ ? planeDragPos_ : (float)pos;
    V3 c = g.center();
    c[ax] = cur;
    float x0, y0;
    if (!renderer_.project(c, x0, y0)) return;
    ImVec2 C(o.x + x0 * sc, o.y + y0 * sc);
    float worldPerPix = 2 * cam_.orthoHalfHeight() / std::max(1.f, vpSize_.y);
    float Lw = fs * 5.5f * worldPerPix;
    float x1, y1;
    renderer_.project(c + n * Lw, x1, y1);
    ImVec2 E(o.x + x1 * sc, o.y + y1 * sc);
    ImVec2 d(E.x - C.x, E.y - C.y);
    float l = std::sqrt(d.x * d.x + d.y * d.y);
    if (l < 4) {  // looking along the normal: put the handle upward on screen
        d = ImVec2(0, -fs * 5.5f); l = fs * 5.5f;
        E = ImVec2(C.x, C.y - l);
    }
    ImVec2 mp = ImGui::GetIO().MousePos;
    ImVec2 dir(d.x / l, d.y / l);
    float t = std::max(0.f, std::min(1.f, ((mp.x - C.x) * dir.x + (mp.y - C.y) * dir.y) / l));
    float dx = C.x + d.x * t - mp.x, dy = C.y + d.y * t - mp.y;
    bool hover = dx * dx + dy * dy < 81 || (mp.x - C.x) * (mp.x - C.x) + (mp.y - C.y) * (mp.y - C.y) < fs * fs * 0.5f;
    // outline of the plane inside the tunnel while dragging (or hovering)
    if (planeDrag_ || hover) {
        const Domain& D = model_.domain;
        V3 a = D.lo, b = D.hi;
        V3 q[4];
        int u = (ax + 1) % 3, v = (ax + 2) % 3;
        for (int k = 0; k < 4; ++k) {
            q[k][ax] = cur;
            q[k][u] = (k == 1 || k == 2) ? b[u] : a[u];
            q[k][v] = (k >= 2) ? b[v] : a[v];
        }
        ImVec2 s[4];
        bool okp = true;
        for (int k = 0; k < 4; ++k) { float px, py; okp &= renderer_.project(q[k], px, py); s[k] = ImVec2(o.x + px * sc, o.y + py * sc); }
        if (okp) dl->AddQuad(s[0], s[1], s[2], s[3], IM_COL32(255, 200, 60, 230), 2.f);
    }
    ImU32 col = (hover || planeDrag_) ? theme::kIcon : theme::line(230);
    dl->AddLine(C, E, col, 3.f);
    dl->AddTriangleFilled(ImVec2(E.x + dir.x * fs * 0.7f, E.y + dir.y * fs * 0.7f), ImVec2(E.x - dir.y * fs * 0.35f, E.y + dir.x * fs * 0.35f),
                          ImVec2(E.x + dir.y * fs * 0.35f, E.y - dir.x * fs * 0.35f), col);
    dl->AddCircleFilled(C, fs * 0.35f, col);
    const char* axn[] = {"x", "y", "z"};
    std::string lab = fmt("%s = %.3f m", axn[ax], cur) + (resampling_ ? "  cutting..." : "");
    dl->AddText(ImVec2(E.x + fs * 0.6f, E.y - fs * 0.5f), theme::kText, lab.c_str());
    if (hover && !planeDrag_ && dragMode_ == 0 && vpHovered_ && ImGui::IsMouseClicked(0) && !resampling_) {
        planeDrag_ = true;
        planeDragPos_ = (float)pos;
        planeDragStart_ = (float)pos;
        planeDragMouse_ = mp;
        planeDragView_ = vi;
        dragMode_ = 3;
    }
    if (planeDrag_) {
        float along = ((mp.x - planeDragMouse_.x) * dir.x + (mp.y - planeDragMouse_.y) * dir.y);
        float step = ImGui::GetIO().KeyCtrl ? 0.05f : 0.005f;
        float np = planeDragStart_ + std::round(along / l * Lw / step) * step;
        np = std::max(model_.domain.lo[ax] + 1e-3f, std::min(model_.domain.hi[ax] - 1e-3f, np));
        planeDragPos_ = np;
        if (!ImGui::IsMouseDown(0)) {
            planeDrag_ = false;
            dragMode_ = 0;
            skipPickFrame_ = frameNo_;
            if (std::fabs(np - planeDragStart_) > 1e-6f) {
                pos = np;
                movePlaneTo(surfViews_[planeDragView_].name, np);
            }
        }
    }
}

// ---------------------------------------------------------------- TIME STEPS panel (dockable) and playback
void App::playbackTick() {
    if (!playing_ || results_.caseDir.empty()) return;
    auto times = results_.surfaceTimes();
    if (times.empty()) { playing_ = false; return; }
    // wait for moved planes / streamlines of the shown frame before going on
    if (resampling_ || (streaming_ && streamFollow_)) return;
    if (surfLoading_ || !pendingSurfaceTime_.empty() || util::secondsSinceStart() - lastFrameTime_ <= 1.0 / std::max(0.5f, playFps_)) return;
    int idx = (int)times.size() - 1;
    for (size_t i = 0; i < times.size(); ++i) if (times[i] == results_.surfaceTime) idx = (int)i;
    int nx = idx + 1;
    if (nx >= (int)times.size()) { if (playLoop_) nx = 0; else { playing_ = false; nx = idx; } }
    if (nx != idx) pendingSurfaceTime_ = times[nx];
    lastFrameTime_ = util::secondsSinceStart();
}

void App::drawTimePanel() {
    if (!showTime_) return;
    static int seenWs = -1;   // entering RESULTS brings this tab to the front of its dock
    if (seenWs != (int)ws_) { if (ws_ == Workspace::Results && frameNo_ > 1) ImGui::SetNextWindowFocus(); seenWs = frameNo_ > 1 ? (int)ws_ : -1; }
    ImGui::Begin("TIME STEPS", &showTime_);
    float fs = ImGui::GetFontSize();
    auto times = results_.caseDir.empty() ? std::vector<std::string>() : results_.surfaceTimes();
    if (times.empty()) {
        ImGui::TextDisabled("No result time steps yet. Open or run a case; its written times appear here (RESULTS workspace).");
        ImGui::End();
        return;
    }
    int idx = (int)times.size() - 1;
    for (size_t i = 0; i < times.size(); ++i) if (times[i] == results_.surfaceTime) idx = (int)i;
    ImGui::PushID("timebar");
    float b = fs * 0.95f;
    if (ImGui::Button("|<")) { playing_ = false; pendingSurfaceTime_ = times.front(); }
    ImGui::SameLine(0, 2);
    if (ImGui::ArrowButton("##prev", ImGuiDir_Left) && idx > 0) { playing_ = false; pendingSurfaceTime_ = times[idx - 1]; }
    ImGui::SameLine(0, 2);
    if (iconButton("##play", playing_ ? Icon::Stop : Icon::Run, b, playing_, playing_ ? "Pause" : "Play through the time steps")) {
        playing_ = !playing_;
        if (playing_ && idx == (int)times.size() - 1) pendingSurfaceTime_ = times.front();
        lastFrameTime_ = 0;
    }
    ImGui::SameLine(0, 2);
    if (ImGui::ArrowButton("##next", ImGuiDir_Right) && idx + 1 < (int)times.size()) { playing_ = false; pendingSurfaceTime_ = times[idx + 1]; }
    ImGui::SameLine(0, 2);
    if (ImGui::Button(">|")) { playing_ = false; pendingSurfaceTime_ = times.back(); }
    ImGui::SameLine(0, fs * 0.5f);
    ImGui::SetNextItemWidth(fs * 7);
    if (ImGui::BeginCombo("##time", ("t = " + results_.surfaceTime).c_str())) {
        for (size_t i = 0; i < times.size(); ++i)
            if (ImGui::Selectable(times[i].c_str(), (int)i == idx)) { playing_ = false; pendingSurfaceTime_ = times[i]; }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    // slider takes the room that is left, fps and loop stay at the right
    float tail = fs * 4.5f + ImGui::CalcTextSize("loop").x + ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x * 3;
    int sl = idx;
    ImGui::SetNextItemWidth(std::max(fs * 4, ImGui::GetContentRegionAvail().x - tail));
    if (ImGui::SliderInt("##frame", &sl, 0, (int)times.size() - 1, fmt("%d / %d", idx + 1, (int)times.size()).c_str()) && sl != idx) {
        playing_ = false;
        pendingSurfaceTime_ = times[sl];
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(fs * 4.5f);
    ImGui::SliderFloat("##fps", &playFps_, 0.5f, 20.f, "%.0f fps");
    ImGui::SameLine();
    ImGui::Checkbox("loop", &playLoop_);
    if (surfLoading_ || !pendingSurfaceTime_.empty()) ImGui::TextDisabled("loading t = %s ...", pendingSurfaceTime_.empty() ? "" : pendingSurfaceTime_.c_str());
    else if (resampling_) ImGui::TextDisabled("cutting the moved plane for the saved time steps (once; kept for later) ...");
    else if (streaming_) ImGui::TextDisabled("tracing streamlines ...");
    if (!movedPlanes_.empty()) {
        std::string ft = nearestFieldTime(results_.surfaceTime);
        if (!ft.empty() && ft != results_.surfaceTime) ImGui::TextDisabled("Moved plane: saved flow fields of t = %s (nearest to this step).", ft.c_str());
    }
    ImGui::PopID();
    ImGui::End();
}

// ---------------------------------------------------------------- colour map presets (double-click a legend)
void App::drawPresetDialog() {
    if (presetView_ < 0 || presetView_ >= (int)surfViews_.size()) return;
    SurfaceView& v = surfViews_[presetView_];
    float fs = ImGui::GetFontSize();
    bool open = true;
    static int lastView = -1;
    if (lastView != presetView_) ImGui::SetNextWindowFocus();   // in front of the floating STATUS panel
    lastView = presetView_;
    ImGui::SetNextWindowSize(ImVec2(fs * 40, fs * 30), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin(("Choose Preset  -  " + v.label + "###presets").c_str(), &open, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        if (!open) presetView_ = -1;
        return;
    }
    // field and range
    const char* fields[] = {"Ux", "|U|", "p", "Cp", "Q", "Wx"};
    int f = 0;
    for (int k = 0; k < 6; ++k) if (v.field == fields[k]) f = k;
    ImGui::SetNextItemWidth(fs * 6);
    if (ImGui::Combo("Field", &f, fields, 6)) { v.field = fields[f]; v.autoRange = true; v.dirty = true; }
    ImGui::SameLine();
    if (ImGui::Checkbox("Auto range", &v.autoRange)) v.dirty = true;
    ImGui::SameLine();
    ImGui::SetNextItemWidth(fs * 12);
    float r[2] = {v.lo, v.hi};
    if (ImGui::DragFloat2("Range", r, std::max(1e-3f, std::fabs(v.hi - v.lo) * 0.005f))) { v.lo = r[0]; v.hi = r[1]; v.autoRange = false; }
    int nb = v.bands < 0 ? bands_ : v.bands;
    ImGui::SetNextItemWidth(fs * 8);
    if (ImGui::SliderInt("Bands (0 = smooth)", &nb, 0, 32)) v.bands = nb;
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##search", "Search ... (Esc to clear)", presetSearch_, sizeof presetSearch_);
    if (ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape)) presetSearch_[0] = 0;
    // presets in two columns, a swatch and the name
    ImGui::BeginChild("##presets", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * 1.4f), ImGuiChildFlags_Borders);
    std::string q = util::lower(presetSearch_);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float colW = (ImGui::GetContentRegionAvail().x - fs) * 0.5f;
    int shown = 0;
    for (int i = 0; i < colorMapCount(); ++i) {
        std::string name = colorMapName((ColorMap)i);
        if (!q.empty() && util::lower(name).find(q) == std::string::npos) continue;
        if (shown % 2) ImGui::SameLine(colW + fs);
        ++shown;
        ImGui::PushID(i);
        ImVec2 p = ImGui::GetCursorScreenPos();
        bool sel = presetPick_ == i;
        if (ImGui::Selectable("##p", sel, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(colW, fs * 1.8f))) {
            presetPick_ = i;
            if (ImGui::IsMouseDoubleClicked(0)) { v.cmap = (ColorMap)i; }
        }
        float sw = colW * 0.45f;
        for (int k = 0; k < 48; ++k) {
            V3 c = colorMapSample((ColorMap)i, (k + 0.5f) / 48);
            dl->AddRectFilled(ImVec2(p.x + fs * 0.3f + sw * k / 48, p.y + fs * 0.35f), ImVec2(p.x + fs * 0.3f + sw * (k + 1) / 48 + 1, p.y + fs * 1.45f),
                              IM_COL32((int)(c.x * 255), (int)(c.y * 255), (int)(c.z * 255), 255));
        }
        dl->AddText(ImVec2(p.x + sw + fs * 0.9f, p.y + fs * 0.4f), (int)v.cmap == i ? theme::kIcon : theme::kText, name.c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::TextDisabled("Click to select, double-click to apply.");
    ImGui::SameLine(ImGui::GetContentRegionAvail().x - fs * 14);
    if (ImGui::Button("Apply") && presetPick_ >= 0) v.cmap = (ColorMap)presetPick_;
    ImGui::SameLine();
    if (ImGui::Button("Apply to all") && presetPick_ >= 0) { for (auto& s : surfViews_) s.cmap = (ColorMap)presetPick_; cmap_ = (ColorMap)presetPick_; }
    ImGui::SameLine();
    if (ImGui::Button("Close")) open = false;
    ImGui::End();
    if (!open) { presetView_ = -1; lastView = -1; }
}