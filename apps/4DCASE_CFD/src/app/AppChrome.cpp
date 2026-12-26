// 4D CASE CFD - the frame around the panels, as in 4D CASE: title bar with File and View, ribbon, toolbox, shortcuts,
// SETTINGS, presets and undo. The look and the common widgets are in ui3d/C4dUi.
#include "App.h"
#include "Icons.h"
#include "Theme.h"
#include "Util.h"
#include "../ui3d/C4dZip.h"
#include <imgui_internal.h>
#include <windows.h>
#include <shellapi.h>
#include <commdlg.h>
#include <cmath>
#include <fstream>
#include <iterator>

using nlohmann::json;
using util::fmt;

std::string _openCaseDialog(HWND__*);
std::string _savePngDialog(HWND__*);
std::string _folderDialog(HWND__*, const wchar_t*);

static const std::vector<std::string> kSpaces = {"SETUP", "MESH", "SOLVE", "RESULTS"};

// ================================================================ actions of the menus
void App::openCaseDialog() { std::string p = _openCaseDialog(hwnd_); if (!p.empty()) openCaseFile(p); }
void App::openFoamCaseDialog() { std::string d = _folderDialog(hwnd_, L"OpenFOAM case folder (with system/blockMeshDict)"); if (!d.empty()) openFoamCaseDir(d, BenchId::None); }
void App::openResultsDialog() { std::string d = _folderDialog(hwnd_, L"Run folder (with postProcessing)"); if (!d.empty()) openResultsDir(d); }
void App::saveImageDialog() { std::string p = _savePngDialog(hwnd_); if (!p.empty() && saveViewportPng(p)) log("Image saved: " + p); }
void App::askNewCase() { if (model_.dirty) askNew_ = true; else newCase(); }

void App::resetLayout() {
    layoutReset_ = firstLayout_ = true;
    statusPlaced_ = false;
    showRun_ = showCoeffs_ = showTime_ = showLog_ = showResiduals_ = showStatus_ = showMeshPanel_ = true;
    log("Panel layout reset to the default.");
}

void App::cycleGeoDisplay() {   // smooth -> mesh -> wireframe -> domain (the mesh modes once snappyHexMesh has run)
    if (ensureMeshView()) setGeoDisplay((GeoDisplay)(((int)geoDisplay_ + 1) % 4));
    else setGeoDisplay(geoDisplay_ == GeoDisplay::Smooth ? GeoDisplay::Mesh : GeoDisplay::Smooth);
}

static bool s_full = false;
void App::toggleFullscreen() {
    if (offscreen || !shotPath.empty()) return;
    static WINDOWPLACEMENT back{sizeof(back)};
    HWND h = (HWND)hwnd_;
    if (!s_full) {
        MONITORINFO mi{sizeof(mi)};
        if (!GetWindowPlacement(h, &back) || !GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) return;
        if (IsZoomed(h)) ShowWindow(h, SW_RESTORE);
        SetWindowPos(h, nullptr, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOZORDER | SWP_FRAMECHANGED);
    } else SetWindowPlacement(h, &back);
    s_full = !s_full;
}

// ================================================================ commands, ribbon tools
void App::buildTools() {
    commands_ = {{"app.undo", "Undo", "Ctrl+Z", [this] { undoStep(false); }},
                 {"app.redo", "Redo", "Ctrl+Y", [this] { undoStep(true); }},
                 {"app.save", "Save", "Ctrl+S", [this] { saveCase(false); }},
                 {"app.saveAs", "Save As", "Ctrl+Shift+S", [this] { saveCase(true); }},
                 {"app.new", "New case", "Ctrl+N", [this] { if (!pipeline_ || !pipeline_->running()) askNewCase(); }},
                 {"app.open", "Open", "Ctrl+O", [this] { openCaseDialog(); }},
                 {"app.import", "Import vehicle", "Ctrl+I", [this] { importGeometryDialog(); }},
                 {"app.fit", "Zoom to fit", "F6", [this] { fitView(); }},
                 {"app.display", "Geometry display: smooth, mesh, wire, domain", "D", [this] { cycleGeoDisplay(); }},
                 {"app.fullscreen", "Full screen", "Ctrl+Shift+F", [this] { toggleFullscreen(); }},
                 {"app.command", "Status and command line", "`", [this] { showStatus_ = !showStatus_; }},
                 {"app.search", "Toolbox search", "S", [this] { searchOpen_ = true; }},
                 {"app.start", "Start window", "", [this] { showStart_ = true; }}};

    tools_.clear();
    const bool idle = !(pipeline_ && pipeline_->running());
    const int part = sel_.kind == SelKind::Part || sel_.kind == SelKind::Region ? sel_.index : (model_.parts.empty() ? -1 : 0);
    const bool geo = !model_.parts.empty();
    const char *ws = "", *group = "";
    auto add = [&](const char* id, Icon icon, const char* label, const char* tip, std::function<void()> act, bool active = false, bool enabled = true, const char* key = "") {
        tools_.push_back({id, ws, group, label, tip, key, iconFn(icon), std::move(act), active, enabled, true});
    };
    ws = "SETUP"; group = "CASE";
    add("case.benchmark", Icon::Bench, "Benchmark Validation", "Pick one of 3 published cases", [this] { benchPick_ = true; }, model_.bench.active, idle);
    add("case.new", Icon::Wind, "New Wind Tunnel Case", "The wind tunnel of the paper, empty: import a vehicle next", [this] { askNewCase(); }, false, idle);
    add("case.foam", Icon::OpenCase, "Open OpenFOAM Case Folder", "A folder with system/blockMeshDict", [this] { openFoamCaseDialog(); }, false, idle);
    group = "INSERT";
    add("insert.import", Icon::Import, "Import Vehicle", "STL or OBJ, placed in the refinement zone", [this] { importGeometryDialog(); }, false, idle);
    add("insert.fit", Icon::FitBox, "Fit Regions to Vehicle", "Fit the refinement regions around the vehicle", [this] { fitBoxesToVehicle(); }, false, geo && idle);
    group = "TRANSFORM";
    add("transform.move", Icon::Move, "Move", "Drag the arrows", [this] { tool_ = tool_ == Tool::Move ? Tool::Select : Tool::Move; }, tool_ == Tool::Move, part >= 0, "M");
    add("transform.rotate", Icon::Rotate, "Rotate", "Drag the rings", [this] { tool_ = tool_ == Tool::Rotate ? Tool::Select : Tool::Rotate; }, tool_ == Tool::Rotate, part >= 0, "R");
    add("transform.ground", Icon::Ground, "Drop to Ground", "Set the part on the ground", [this, part] { dropToGround(part); }, false, part >= 0);
    add("transform.center", Icon::Center, "Center in Tunnel", "y = 0, nose at x = 0", [this, part] { centerInTunnel(part); }, false, part >= 0);
    group = "TUNNEL";
    add("tunnel.size", Icon::Tunnel, "Tunnel Size and Inlet", "Wind tunnel size and inlet speed", [this] { sel_ = {SelKind::Domain, -1, -1}; }, sel_.kind == SelKind::Domain);
    add("tunnel.bc", Icon::Boundary, "Boundary Conditions", "Inlet, outlet, ground, top and sides", [this] { sel_ = {SelKind::Patch, 0, -1}; showBC_ = true; }, sel_.kind == SelKind::Patch);
    group = "REFERENCE";
    add("ref.area", Icon::Area, "Measure Frontal Area", "Measure the frontal area and use it as Aref", [this] { computeFrontalArea(); }, false, geo);
    add("ref.values", Icon::Chart, "Reference Values", "Aref, lRef, moment center", [this] { sel_ = {SelKind::Reference, -1, -1}; }, sel_.kind == SelKind::Reference);

    ws = "MESH"; group = "PRESET";
    add("mesh.quick", Icon::Quick, "Quick Validation", "About 2M cells, steady k-omega SST (1-2 h)", [this] { model_.applyTier(Tier::Quick); markDirty(); }, model_.tier == Tier::Quick, idle);
    add("mesh.paper", Icon::Paper, "Paper Fidelity", "About 10-15M cells, RANS then LES (days)", [this] { model_.applyTier(Tier::Paper); markDirty(); }, model_.tier == Tier::Paper, idle);
    group = "REGIONS";
    add("mesh.box", Icon::Box, "Add Refinement Box", "A box of finer cells around the vehicle", [this] {
        RefBox b;
        Box3 g = model_.geometryBounds();
        if (g.valid()) { b.lo = g.lo - V3(0.3f, 0.3f, 0); b.hi = g.hi + V3(0.3f, 0.3f, 0.3f); b.lo.z = model_.domain.lo.z; }
        b.name = "box" + std::to_string(model_.boxes.size() + 1);
        model_.boxes.push_back(b);
        sel_ = {SelKind::Box, (int)model_.boxes.size() - 1, -1};
        markDirty(); }, false, idle);
    add("mesh.fit", Icon::FitBox, "Fit Regions to Vehicle", "Fit the refinement regions around the vehicle", [this] { fitBoxesToVehicle(); }, false, geo && idle);
    group = "SETTINGS";
    add("mesh.settings", Icon::Mesh, "Mesh Settings", "Cells, levels, boundary layers", [this] { sel_ = {SelKind::Solver, 1, -1}; }, sel_.kind == SelKind::Solver && sel_.index == 1);

    ws = "SOLVE"; group = "RUN";
    add("run.start", Icon::Run, "Run", "Write the case, mesh, solve", [this] { requestRun(); }, !idle, idle);
    add("run.stop", Icon::Stop, "Stop", "Stop the run", [this] { stopRun(); }, false, !idle);
    add("run.write", Icon::WriteNow, "Write Results Now", "Write the current fields and stop the solver", [this] { if (pipeline_) pipeline_->requestWriteNow(); log("The solver writes the current fields and stops."); }, false, !idle);
    add("run.resume", Icon::Resume, "Resume", "Go on from the step that stopped (keeps the mesh)", [this] { resumeRun(); }, false, idle && pipeline_ && !pipeline_->finished() && !runDir_.empty());
    group = "SOLVER";
    add("solve.settings", Icon::Settings, "Solver Settings", "Turbulence model, iterations, LES", [this] { sel_ = {SelKind::Solver, 0, -1}; }, sel_.kind == SelKind::Solver && sel_.index == 0);
    group = "PARALLEL";
    add("solve.parallel", Icon::Grid, "Parallel Computing", "Processes, decomposition, MPI hosts", [this] { showParallel_ = !showParallel_; }, showParallel_);
    group = "FOLDER";
    add("run.folder", Icon::Folder, "Open Run Folder", "Show the files of this run in Explorer", [this] { openFolder(runDir_); }, false, !runDir_.empty());
    add("run.results", Icon::OpenCase, "Open Earlier Results", "The run folder of an earlier case", [this] { openResultsDialog(); }, false, idle);

    ws = "RESULTS"; group = "DISPLAY";
    auto view = [&](const char* id, Icon icon, const char* label, const char* tip, const char* name) {
        SurfaceView* v = nullptr;
        for (auto& s : surfViews_) if (s.name == name) v = &s;
        add(id, icon, label, tip, [v] { if (v) v->visible = !v->visible; }, v && v->visible, v != nullptr);
    };
    view("show.cp", Icon::Pressure, "Surface Pressure", "Pressure coefficient Cp on the vehicle", "vehicle");
    view("show.velocity", Icon::Velocity, "Velocity Plane", "Velocity on the center plane", "planeY");
    view("show.q", Icon::Qcrit, "Vortices", "Q-criterion iso-surface", "isoQ");
    add("show.planes", Icon::Plane, "Cut Planes", "More cut planes in the RESULTS panel", [] { ImGui::SetWindowFocus("RESULTS"); });
    add("show.stream", Icon::Wind, "Streamlines", "Like ParaView's Stream Tracer", [this] { showStream_ = !showStream_; }, showStream_);
    group = "DATA";
    add("data.coeffs", Icon::Chart, "Coefficients", "Cd, Cl and Cm in the RESULTS panel", [] { ImGui::SetWindowFocus("RESULTS"); });
    add("data.csv", Icon::Export, "Export Coefficients", "A CSV file", [this] { exportCoefficientsCsv(); }, false, !results_.coeffs.empty());
    add("data.image", Icon::Camera, "Save Viewport Image", "A PNG file", [this] { saveImageDialog(); });
    add("data.paraview", Icon::ParaView, "Open in ParaView", "The run in ParaView, when it is installed", [this] { openInParaView(); }, false, !runDir_.empty());
}

// ================================================================ File, View
void App::fileMenu() {
    const bool idle = !(pipeline_ && pipeline_->running());
    auto key = [this](const char* id) { for (auto& c : commands_) if (c.id == id) return c4dui::keyOf(c.id, c.key); return std::string(); };
    if (ImGui::MenuItem("New Case", key("app.new").c_str(), false, idle)) askNewCase();
    if (ImGui::MenuItem("Open...", key("app.open").c_str(), false, idle)) openCaseDialog();
    if (ImGui::MenuItem("Open OpenFOAM Case Folder...", nullptr, false, idle)) openFoamCaseDialog();
    if (ImGui::MenuItem("Open Results of a Run...", nullptr, false, idle)) openResultsDialog();
    if (ImGui::BeginMenu("Recent", !settings_.recent.empty() && idle)) {
        std::string pick;
        for (auto& r : settings_.recent) if (ImGui::MenuItem(r.c_str())) pick = r;
        ImGui::EndMenu();
        if (!pick.empty()) openCaseFile(pick);
    }
    if (ImGui::BeginMenu("Benchmark Validation", idle)) {
        for (BenchId b : {BenchId::RL9_10, BenchId::TutorialSimple, BenchId::TutorialLes})
            if (ImGui::MenuItem(benchTitle(b), nullptr, model_.bench.id == b && model_.bench.active)) loadSample(b);
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem("Save", key("app.save").c_str())) saveCase(false);
    if (ImGui::MenuItem("Save As...", key("app.saveAs").c_str())) saveCase(true);
    ImGui::Separator();
    if (ImGui::MenuItem("Import Vehicle (STL / OBJ)...", key("app.import").c_str(), false, idle)) importGeometryDialog();
    if (ImGui::BeginMenu("Export")) {
        if (ImGui::MenuItem("Coefficients (CSV)...", nullptr, false, !results_.coeffs.empty())) exportCoefficientsCsv();
        if (ImGui::MenuItem("Viewport Image (PNG)...")) saveImageDialog();
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem("Open in ParaView", nullptr, false, !runDir_.empty())) openInParaView();
    ImGui::Separator();
    if (ImGui::MenuItem("System Check...")) { showDiag_ = true; diagRanAt_ = 0; }
    if (ImGui::BeginMenu("Folders")) {
        if (ImGui::MenuItem("This run", nullptr, false, !runDir_.empty())) openFolder(runDir_);
        if (ImGui::MenuItem("All runs")) { util::makeDirs(settings_.effectiveRunsDir()); openFolder(settings_.effectiveRunsDir()); }
        if (ImGui::MenuItem("User settings")) openFolder(util::appDataDir());
        ImGui::EndMenu();
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Settings...")) showSettings_ = true;
    if (ImGui::MenuItem("Start Window...", key("app.start").c_str())) showStart_ = true;
    if (ImGui::MenuItem("Paper: Chien & Wang 2024...")) ShellExecuteW(nullptr, L"open", L"https://doi.org/10.1093/jom/ufae025", nullptr, nullptr, SW_SHOWNORMAL);
    if (ImGui::MenuItem("About 4D CASE CFD")) showAbout_ = true;
    ImGui::Separator();
    if (ImGui::MenuItem("Exit")) askQuit_ = true;
}

void App::viewMenu() {
    auto key = [this](const char* id) { for (auto& c : commands_) if (c.id == id) return c4dui::keyOf(c.id, c.key); return std::string(); };
    ImGui::MenuItem("Run Process", nullptr, &showRun_);
    ImGui::MenuItem("Time Steps", nullptr, &showTime_);
    ImGui::MenuItem("Residuals", nullptr, &showResiduals_);
    ImGui::MenuItem("Force Coefficients", nullptr, &showCoeffs_);
    ImGui::MenuItem("OpenFOAM Log", nullptr, &showLog_);
    ImGui::MenuItem("Mesh Quality", nullptr, &showMeshPanel_);
    ImGui::MenuItem("Streamlines", nullptr, &showStream_);
    ImGui::MenuItem("MCP", nullptr, &showMcp_);
    ImGui::MenuItem("Status and Command", key("app.command").c_str(), &showStatus_);
    ImGui::Separator();
    ImGui::MenuItem("Geometry", nullptr, &showGeometry_);
    ImGui::MenuItem("Results", nullptr, &showResults_);
    ImGui::MenuItem("Wind Tunnel", nullptr, &showTunnel_);
    ImGui::MenuItem("Boundary Conditions", nullptr, &showBC_);
    ImGui::MenuItem("Refinement Regions", nullptr, &showBoxes_);
    ImGui::MenuItem("Labels", nullptr, &showLabels_);
    ImGui::MenuItem("Mesh on the Center Plane", nullptr, &showMeshSlice_);
    if (ImGui::BeginMenu("Geometry Display")) {
        const bool have = ensureMeshView();
        const std::string k = key("app.display");
        if (ImGui::MenuItem("Smooth surface", k.c_str(), geoDisplay_ == GeoDisplay::Smooth)) setGeoDisplay(GeoDisplay::Smooth);
        if (ImGui::MenuItem("Mesh (snappyHexMesh)", k.c_str(), geoDisplay_ == GeoDisplay::Mesh, have)) setGeoDisplay(GeoDisplay::Mesh);
        if (ImGui::MenuItem("Wireframe (snappyHexMesh)", k.c_str(), geoDisplay_ == GeoDisplay::Wire, have)) setGeoDisplay(GeoDisplay::Wire);
        if (ImGui::MenuItem("Computational domain", k.c_str(), geoDisplay_ == GeoDisplay::Domain, have && domainAvailable())) setGeoDisplay(GeoDisplay::Domain);
        if (!have) ImGui::TextDisabled("Mesh and wireframe appear after snappyHexMesh");
        ImGui::EndMenu();
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Grid", nullptr, &showGrid_)) settingsSaveDue_ = true;
    if (ImGui::BeginMenu("Background")) { c4dui::backgroundEditor(); ImGui::EndMenu(); }
    if (ImGui::MenuItem("Perspective", nullptr, !cam_.ortho)) { cam_.ortho = !cam_.ortho; settings_.perspective = !cam_.ortho; settingsSaveDue_ = true; }
    if (ImGui::MenuItem("Zoom to Fit", key("app.fit").c_str())) fitView();
    if (ImGui::MenuItem("Home View")) homeView();
    if (ImGui::MenuItem("Full Screen", key("app.fullscreen").c_str(), s_full)) toggleFullscreen();
    ImGui::Separator();
    if (ImGui::MenuItem("Reset Panel Layout")) resetLayout();
}

// ================================================================ title bar and ribbon
void App::drawTitleBar() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetWindowPos();
    const float sc = c4dui::look().scale(), h = titleH_, W = ImGui::GetWindowWidth(), bs = std::round(16 * sc), bh = bs + 2 * std::max(3.f, std::round(bs * 0.16f));
    float x = c4dui::titleBrand(dl, p, "4D CASE CFD");
    ImGui::SetCursorScreenPos(ImVec2(x, p.y + (h - ImGui::GetFrameHeight()) / 2));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0);
    c4dui::menuButton("File", "##file");
    const float fileEnd = ImGui::GetItemRectMax().x;
    if (c4dui::beginMenuPopup("##file")) { fileMenu(); c4dui::endMenuPopup(); }
    ImGui::SetCursorScreenPos(ImVec2(fileEnd + 6 * sc, p.y + (h - ImGui::GetFrameHeight()) / 2));
    c4dui::menuButton("View", "##view");
    const float viewEnd = ImGui::GetItemRectMax().x;
    if (c4dui::beginMenuPopup("##view")) { viewMenu(); c4dui::endMenuPopup(); }
    ImGui::PopStyleVar();
    // save, undo, redo
    const bool idle = !(pipeline_ && pipeline_->running());
    x = viewEnd + 10 * sc;
    auto left = [&](const char* id, Icon icon, const char* tip, bool on) {
        ImGui::SetCursorScreenPos(ImVec2(x, p.y + (h - bh) / 2));
        x += bh + 2 * sc;
        return iconButton(id, icon, bs, false, tip, on);
    };
    auto tip = [this](const char* id) { for (auto& c : commands_) if (c.id == id) { std::string k = c4dui::keyOf(c.id, c.key); return c.label + (k.empty() ? "" : " (" + k + ")"); } return std::string(); };
    if (left("save", Icon::Save, tip("app.save").c_str(), true)) saveCase(false);
    if (left("undo", Icon::Undo, tip("app.undo").c_str(), idle && !undo_.empty())) undoStep(false);
    if (left("redo", Icon::Redo, tip("app.redo").c_str(), idle && !redo_.empty())) undoStep(true);
    x += 12 * sc;
    // the open case, drawn as 4D CASE draws a document tab
    const std::string name = model_.name + (model_.dirty ? " *" : "");
    const ImVec2 ts = ImGui::CalcTextSize(name.c_str()), a(x, p.y + 5 * sc), b(x + ts.x + 20 * sc, p.y + h);
    dl->AddRectFilled(a, b, theme::kPanel);
    dl->AddLine(a, ImVec2(b.x, a.y), theme::kAccent, 2);
    dl->AddText(ImVec2(a.x + 10 * sc, a.y + (b.y - a.y - ts.y) / 2), theme::kText, name.c_str());
    titleDragX0_ = b.x + 8 * sc - p.x;
    // right side: window buttons, settings, state of the engine
    const int wb = c4dui::windowButtons(dl, ImVec2(p.x + W, p.y), h, s_full || IsZoomed((HWND)hwnd_));
    if (wb == 1) ShowWindow((HWND)hwnd_, SW_MINIMIZE);
    if (wb == 2) { if (s_full) toggleFullscreen(); else ShowWindow((HWND)hwnd_, IsZoomed((HWND)hwnd_) ? SW_RESTORE : SW_MAXIMIZE); }
    if (wb == 3) askQuit_ = true;
    float rx = p.x + W - 3 * h * 1.3f - 8 * sc - bh;
    ImGui::SetCursorScreenPos(ImVec2(rx, p.y + (h - bh) / 2));
    if (iconButton("settings", Icon::Settings, bs, false, "Settings")) showSettings_ = true;
    const ImU32 dot = !idle ? theme::kAccent : !engine_.ok() ? theme::kBad : engine_.canParallel() ? theme::kGood : theme::kWarn;
    const ImVec2 dc(rx - 12 * sc, p.y + h / 2);
    c4dui::stateDot(dl, dc, dot, engine_.status.c_str());
    titleDragX1_ = dc.x - 10 * sc - p.x;
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h));
}

void App::drawToolbar() {
    std::string ws = kSpaces[(int)ws_];
    c4dui::ribbon(kSpaces, ws, tools_);
    for (int i = 0; i < 4; ++i) if (kSpaces[i] == ws && kSpaces[(int)ws_] != ws) { ws_ = (Workspace)i; break; }
    if (benchPick_) { ImGui::OpenPopup("##benchpick"); benchPick_ = false; }
    if (c4dui::beginMenuPopup("##benchpick")) {
        ImGui::TextDisabled("BENCHMARK VALIDATION");
        for (BenchId b : {BenchId::RL9_10, BenchId::TutorialSimple, BenchId::TutorialLes})
            if (ImGui::Selectable(benchTitle(b), model_.bench.active && model_.bench.id == b)) loadSample(b);
        c4dui::endMenuPopup();
    }
}

void App::drawNewCaseDialog() {
    if (!askNew_) return;
    ImGui::OpenPopup("NEW CASE");
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("NEW CASE", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::Text("%s has unsaved changes.", model_.name.c_str());
    auto done = [this] { askNew_ = false; ImGui::CloseCurrentPopup(); };
    if (ImGui::Button("Save")) { if (saveCase(false)) { done(); newCase(); } }
    ImGui::SameLine();
    if (ImGui::Button("Do not save")) { done(); newCase(); }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) done();
    ImGui::EndPopup();
}

// ================================================================ undo
void App::undoClear() { undo_.clear(); redo_.clear(); undoJson_.clear(); }

void App::undoTick(bool now) {
    if (!now && (ImGui::IsAnyItemActive() || dragMode_ == 3 || ImGui::GetTime() - undoAt_ < 0.3)) return;   // one step per finished edit
    undoAt_ = ImGui::GetTime();
    std::string j = model_.toJson();
    if (undoJson_.empty()) { undoCur_ = model_; undoJson_ = std::move(j); return; }
    if (j == undoJson_) return;
    undo_.push_back(std::move(undoCur_));
    if (undo_.size() > 100) undo_.erase(undo_.begin());
    redo_.clear();
    undoCur_ = model_;
    undoJson_ = std::move(j);
}

void App::undoStep(bool redo) {
    if (pipeline_ && pipeline_->running()) { log("Undo waits until the run has ended.", 1); return; }
    undoTick(true);
    auto &from = redo ? redo_ : undo_, &to = redo ? undo_ : redo_;
    if (from.empty()) return;
    to.push_back(model_);
    std::string file = model_.filePath;
    model_ = std::move(from.back());
    from.pop_back();
    model_.filePath = file;
    model_.dirty = geomDirty_ = true;
    undoCur_ = model_;
    undoJson_ = model_.toJson();
    if (sel_.kind == SelKind::Part || sel_.kind == SelKind::Region || sel_.kind == SelKind::Box) sel_ = Selection();
}

// ================================================================ SETTINGS
void App::beforeFrame() {
    const bool loaded = !pendingLayout_.empty();   // a preset's panels already have their sizes
    if (loaded) {
        ImGui::ClearIniSettings();
        ImGui::LoadIniSettingsFromMemory(pendingLayout_.c_str(), pendingLayout_.size());
        pendingLayout_.clear();
    }
    static float lastText = c4dui::look().scale() * c4dui::look().fontSize;
    if (c4dui::applyPending()) {
        theme::apply();
        const float text = c4dui::look().scale() * c4dui::look().fontSize;
        if (text != lastText && !loaded) {   // the side panels and the run strip grow and shrink with the text
            const float k = text / lastText;
            const ImVec2 vp = ImGui::GetMainViewport()->Size;
            for (auto& [name, axis] : {std::pair<const char*, ImGuiAxis>{"BROWSER", ImGuiAxis_X}, {"CASE SETUP", ImGuiAxis_X}, {"RUN PROCESS", ImGuiAxis_Y}}) {
                ImGuiWindow* w = ImGui::FindWindowByName(name);
                ImGuiDockNode* n = w ? w->DockNode : nullptr;
                while (n && n->ParentNode && n->ParentNode->SplitAxis != axis) n = n->ParentNode;
                if (!n || !n->ParentNode) continue;
                ImVec2 z = n->Size;
                z[axis] = std::min(z[axis] * k, vp[axis] * 0.36f);
                ImGui::DockBuilderSetNodeSize(n->ID, z);
            }
        }
        statusPlaced_ = false;
        lastText = text;
    }
    if (!uiSteps_.empty() && frameNo_ > 5) {
        ImGuiIO& io = ImGui::GetIO();
        const UiStep s = uiSteps_.front();
        uiSteps_.pop_front();
        if (s.kind == 0) io.AddMousePosEvent(s.x, s.y);
        else if (s.kind == 1) io.AddMouseButtonEvent((int)s.x, s.y > 0);
        else if (s.kind == 2 || s.kind == 3) io.AddKeyEvent((ImGuiKey)(int)s.x, s.kind == 2);
        else if (s.kind == 4) io.AddInputCharactersUTF8(s.text.c_str());
        else if (s.kind == 5) io.AddMouseWheelEvent(0, s.y);
    }
}

// ui move x y | click x y | right x y | drag x0 y0 x1 y1 | wheel n | key Ctrl+Z | text abc | wait n
bool App::uiCommand(const std::vector<std::string>& w) {
    if (!offscreen && shotPath.empty()) { log("ui: only in an off-screen copy", 1); return true; }
    auto n = [&](size_t i) { return i < w.size() ? (float)atof(w[i].c_str()) : 0.f; };
    auto add = [&](int k, float x, float y) { uiSteps_.push_back({k, x, y, ""}); };
    const std::string& op = w[1];
    if (showControl_ || (showSettings_ && settingsUi_.page == "Control")) { log("Only a person changes who controls the app.", 2); return true; }
    if (op == "move") add(0, n(2), n(3));
    else if (op == "click" || op == "right") { const float b = op == "right"; add(0, n(2), n(3)); add(6, 0, 0); add(1, b, 1); add(1, b, 0); add(6, 0, 0); }
    else if (op == "drag") {
        add(0, n(2), n(3)); add(6, 0, 0); add(1, 0, 1);
        for (int i = 1; i <= 8; ++i) add(0, n(2) + (n(4) - n(2)) * i / 8, n(3) + (n(5) - n(3)) * i / 8);
        add(6, 0, 0); add(1, 0, 0); add(6, 0, 0);
    } else if (op == "wheel") add(5, 0, n(2));
    else if (op == "text" && w.size() > 2) uiSteps_.push_back({4, 0, 0, w[2]});
    else if (op == "wait") for (int i = 0; i < (int)n(2); ++i) add(6, 0, 0);
    else if (op == "key" && w.size() > 2) {
        std::vector<int> keys;
        std::string k = w[2];
        for (auto& m : {std::pair<const char*, int>{"Ctrl+", ImGuiMod_Ctrl}, {"Shift+", ImGuiMod_Shift}, {"Alt+", ImGuiMod_Alt}})
            if (k.rfind(m.first, 0) == 0) { keys.push_back(m.second); k = k.substr(strlen(m.first)); }
        for (int i = ImGuiKey_NamedKey_BEGIN; i < ImGuiKey_NamedKey_END; ++i) if (k == ImGui::GetKeyName((ImGuiKey)i)) { keys.push_back(i); break; }
        for (int i : keys) add(2, (float)i, 0);
        for (size_t i = keys.size(); i-- > 0;) add(3, (float)keys[i], 0);
        add(6, 0, 0);
    } else return false;
    return true;
}

void App::initSettingsUi() {
    settingsUi_.pages = {{"General", [this] { generalPage(); }}, {"Control", [this] { controlPage(); }}, {"Appearance", {}}, {"Colors", {}}, {"Panels", [this] { panelsPage(); }},
                         {"Toolbox", {}}, {"Keyboard", {}}, {"Presets", [this] { presetsPage(); }}};
    settingsUi_.rows = c4dui::RowIcon | c4dui::RowCube | c4dui::RowGridOpacity | c4dui::RowGrid | c4dui::RowBackground;   // no vertices, edges or sketches here
    settingsUi_.extraAppearance = [this] { c4dui::sectionTitle("GEOMETRY COLORS"); geometryColours(); };
    settingsUi_.colorKeys = {"accent", "bg", "panel", "panel2", "border", "text", "textDim", "button", "buttonHover", "input", "vpTop", "vpBottom", "grid", "gridMajor", "axisX", "axisY", "axisZ", "error", "ok"};
    settingsUi_.fixedKeys = "Fixed: Esc cancel  |  Orbit: Shift + middle drag or right drag  |  Pan: middle drag  |  Zoom: wheel";
}

void App::drawSettingsWindow() {
    settingsUi_.tools = &tools_;
    settingsUi_.commands = &commands_;
    c4dui::settingsWindow(&showSettings_, settingsUi_);
}

void App::generalPage() {
    const float sc = c4dui::look().scale(), wide = 330 * sc;
    c4dui::sectionTitle("ENGINE (OpenFOAM)");
    ImGui::TextWrapped("%s", engine_.status.c_str());
    char buf[512];
    snprintf(buf, sizeof buf, "%s", settings_.enginePath.c_str());
    ImGui::SetNextItemWidth(wide);
    if (ImGui::InputTextWithHint("##eng", "auto (search)", buf, sizeof buf)) { settings_.enginePath = buf; settingsSaveDue_ = true; }
    ImGui::SameLine();
    if (ImGui::Button("Browse...")) {
        std::string d = _folderDialog(hwnd_, L"OpenFOAM folder (e.g. %APPDATA%\\Keysight-OpenCFD\\OpenFOAM\\v2606)");
        if (!d.empty()) { settings_.enginePath = d; settingsSaveDue_ = true; }
    }
    ImGui::SameLine();
    if (ImGui::Button("Detect")) { engine_.detect(settings_.enginePath); log(engine_.status, engine_.ok() ? 0 : 1); }
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("OpenFOAM v2606 for Windows: OpenFOAM-v2606-windows-mingw.exe from openfoam.com or sourceforge.net/projects/openfoam. It installs per user, without administrator rights.");
    if (engine_.kind == Engine::Native && !engine_.canParallel()) {
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kWarn), "Microsoft MPI is missing: OpenFOAM runs on 1 core.");
        ImGui::TextUnformatted("Install MS-MPI 10 (msmpisetup.exe, administrator; in the OpenFOAM installer's thirdParty folder or from microsoft.com), then press Detect.");
    }
    ImGui::PopTextWrapPos();
    c4dui::sectionTitle("RUNS");
    snprintf(buf, sizeof buf, "%s", settings_.runsDir.c_str());
    ImGui::SetNextItemWidth(wide);
    if (ImGui::InputTextWithHint("##runs", settings_.effectiveRunsDir().c_str(), buf, sizeof buf)) { settings_.runsDir = buf; settingsSaveDue_ = true; }
    ImGui::SameLine();
    if (ImGui::Button("Browse...##r")) {
        std::string d = _folderDialog(hwnd_, L"Folder for runs (no spaces in the path)");
        if (!d.empty()) { settings_.runsDir = d; settingsSaveDue_ = true; }
    }
    if (settings_.effectiveRunsDir().find(' ') != std::string::npos) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kWarn), "The path contains spaces: OpenFOAM may fail.");
    if (c4dui::sliderInt("Default CPU cores", &settings_.nProcs, 1, 64)) settingsSaveDue_ = true;
    c4dui::sectionTitle("START");
    if (ImGui::Checkbox("Show the start window at launch", &settings_.showStart)) settingsSaveDue_ = true;
    if (ImGui::Checkbox("Show the system check at launch", &settings_.showDiag)) settingsSaveDue_ = true;
    ImGui::TextDisabled("File > Start Window and File > System Check show them any time.");
    c4dui::sectionTitle("NAVIGATION");
    bool persp = !cam_.ortho;
    if (ImGui::Checkbox("Perspective camera", &persp)) { cam_.ortho = !persp; settings_.perspective = persp; settingsSaveDue_ = true; }
    ImGui::TextDisabled("Orbit: Shift + middle drag  |  Pan: middle drag  |  Zoom: wheel  |  Fit: F6");
}

void App::panelsPage() {
    c4dui::panelsPage({{"Run process", &showRun_}, {"Time steps", &showTime_}, {"Residuals", &showResiduals_}, {"Force coefficients", &showCoeffs_}, {"OpenFOAM log", &showLog_},
                       {"Mesh quality", &showMeshPanel_}, {"Streamlines", &showStream_}, {"MCP", &showMcp_}, {"Status and command", &showStatus_}}, [this] { resetLayout(); });
}

static std::string presetDialog(HWND__* owner, bool save) {
    wchar_t buf[MAX_PATH] = L"";
    if (save) wcscpy(buf, L"4DCASE_CFD_preset.zip");
    OPENFILENAMEW of{};
    of.lStructSize = sizeof(of);
    of.hwndOwner = (HWND)owner;
    of.lpstrFilter = L"4D CASE preset (*.zip)\0*.zip\0";
    of.lpstrFile = buf;
    of.nMaxFile = MAX_PATH;
    of.lpstrDefExt = L"zip";
    of.Flags = OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    return (save ? GetSaveFileNameW(&of) : GetOpenFileNameW(&of)) ? util::narrow(buf) : std::string();
}

// the look, toolbox, keys and panel layout. No folders and no file names: a preset can be given away.
bool App::exportPreset(const std::string& path) {
    if (!c4dfolder::mayWrite(path)) { log(c4dfolder::refusal(path), 2); return false; }
    json s = json::object();
    c4dui::look().toJson(s);
    size_t n = 0;
    const char* ini = ImGui::SaveIniSettingsToMemory(&n);
    std::string zip;
    c4dui::zipWriteMem(zip, {{"manifest.json", json{{"app", "4D CASE CFD"}, {"version", CFD_VERSION}, {"studio", "13STUDIO"}}.dump(2)},
                             {"settings.json", s.dump(2)}, {"layout.ini", std::string(ini, n)}});
    std::ofstream f(util::widen(path).c_str(), std::ios::binary);
    f.write(zip.data(), (std::streamsize)zip.size());
    f.close();
    if (!f) { log("Could not write " + path, 2); return false; }
    log("Preset exported to " + path);
    return true;
}

// also reads a preset of 4D CASE: its colours, sizes and keys, not its panel layout
bool App::importPreset(const std::string& path) {
    std::ifstream f(util::widen(path).c_str(), std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()), err;
    std::vector<c4dui::ZipEntry> z;
    if (!c4dui::zipReadMem(data, z, &err)) { log("Preset: " + err, 2); return false; }
    const c4dui::ZipEntry *s = c4dui::zipFind(z, "settings.json"), *m = c4dui::zipFind(z, "manifest.json"), *l = c4dui::zipFind(z, "layout.ini");
    json j = s ? json::parse(s->data, nullptr, false) : json(), mj = m ? json::parse(m->data, nullptr, false) : json();
    if (!j.is_object()) { log("Preset: no settings in " + path, 2); return false; }
    c4dui::look().fromJson(c4dui::presetLook(j));
    c4dui::touch();
    if (l && mj.is_object() && mj.contains("app") && mj["app"] == "4D CASE CFD") pendingLayout_ = l->data;
    log("Preset imported from " + path);
    return true;
}

void App::presetsPage() {
    static c4dui::PresetUi p;
    if (!p.reset) {
        p.exportFile = [this] { const std::string f = presetDialog(hwnd_, true); if (!f.empty()) exportPreset(f); };
        p.importFile = [this] { const std::string f = presetDialog(hwnd_, false); if (!f.empty()) importPreset(f); };
        p.keeps = "The OpenFOAM folder and the runs folder stay as they are.";
        p.reset = [this] {
            c4dui::look().reset();
            c4dui::look().uiScale = c4dui::snapScale(GetDpiForWindow((HWND)hwnd_) / 96.f);
            c4dui::touch();
            settings_.geoSurfaceSet = settings_.geoLineSet = false;
            resetLayout();
        };
    }
    c4dui::presetsPage(p);
}
