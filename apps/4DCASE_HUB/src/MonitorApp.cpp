#include "MonitorApp.h"
#include "C4dUi.h"
#include "app/Icons.h"
#include "app/Theme.h"
#include "app/Util.h"
#include <imgui.h>
#include <imgui_internal.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <cmath>
#include <ctime>
#include <functional>

using util::fmt;

using theme::kQueued;

static ImU32 stateColor(JobState s) {
    switch (s) {
        case JobState::Running: return theme::kAccent;
        case JobState::Queued: return kQueued;
        case JobState::Done: return theme::kGood;
        case JobState::Failed: return theme::kBad;
        case JobState::NotRunning: return theme::kWarn;
        case JobState::Cancelled: return theme::kTextDim;
    }
    return theme::kTextDim;
}
static bool isFinished(JobState s) { return s == JobState::Done || s == JobState::Failed || s == JobState::Cancelled; }
static std::string num(double v) { return v < 0 ? "-" : fmt("%.5g", v); }
static std::string progressText(const Job& j) {
    if (j.t < 0) return j.state == JobState::Queued ? "waiting" : "-";
    std::string u = j.iterBased ? "iter " : "t ";
    std::string s = u + num(j.t) + (j.tEnd > 0 ? " / " + num(j.tEnd) + (j.iterBased ? "" : " s") : "");
    double p = j.progress();
    if (p >= 0) s += fmt("   %.1f %%", p * 100);
    return s;
}
static std::string speedText(const Job& j) {
    if (j.secPerStep <= 0) return "-";
    return j.secPerStep >= 1 ? fmt("%.1f s/%s", j.secPerStep, j.iterBased ? "iter" : "step") : fmt("%.0f %s/min", 60 / j.secPerStep, j.iterBased ? "iter" : "steps");
}
static std::string etaText(const Job& j) {
    if (j.state == JobState::Done) return "done";
    if (j.state == JobState::Queued) return j.estHours > 0 ? "~" + util::fmtDuration(j.estHours * 3600) + " (est.)" : "-";
    if (j.eta < 0) return "-";
    return util::fmtDuration(j.eta) + (j.stepOnlyEta ? " (this step)" : "");
}
static std::string finishText(const Job& j) {
    if (isFinished(j.state)) return j.finished.empty() ? "" : j.finished.substr(0, 16);
    if (j.planEnd > 0) return (j.state == JobState::Queued || j.eta < 0 || j.stepOnlyEta ? "~" : "") + fmtClock((int64_t)j.planEnd);
    return "-";
}
static void sectionHeader(const char* text) {
    ImGui::PushFont(theme::fontBold);
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}
static void progressBar(const Job& j, float w, float h) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float fs = ImGui::GetFontSize();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), theme::kCard);
    double f = j.progress();
    if (j.state == JobState::Done) f = 1;
    if (f > 0) dl->AddRectFilled(p, ImVec2(p.x + (float)(w * f), p.y + h), j.state == JobState::Running ? theme::kActiveBg : (stateColor(j.state) & 0x60FFFFFF));
    if (f > 0) dl->AddRectFilled(ImVec2(p.x, p.y + h - 2), ImVec2(p.x + (float)(w * f), p.y + h), stateColor(j.state));
    std::string t = progressText(j);
    ImGui::PushFont(theme::fontSmall);
    ImVec2 ts = ImGui::CalcTextSize(t.c_str());
    dl->AddText(ImVec2(p.x + fs * 0.4f, p.y + (h - ts.y) * 0.5f), theme::kText, t.c_str());
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(w, h));
}

bool MonitorApp::init(HWND__* hwnd) {
    hwnd_ = hwnd;
    initPanels();
    return true;
}
void MonitorApp::shutdown() { hideThumbnails(); collector.stop(); library.stop(); tools.stop(); }

bool MonitorApp::titleBarHit(float x, float y) const {
    if (y < 0 || y >= titleH_) return false;
    return x >= titleDragX0_ && x <= titleDragX1_;
}

const Job* MonitorApp::selectedJob() const {
    if (!snap_) return nullptr;
    for (auto& j : snap_->jobs) if (j.key == selected_) return &j;
    return nullptr;
}

// off-screen tests: what a button would have opened
void MonitorApp::note(const std::string& s) const {
    if (getenv("C4D_HUB_USER_DIR")) { const std::string f = util::join(hubDataDir(), "actions.txt"); util::writeText(f, util::readText(f) + s + "\n"); }
}
void MonitorApp::openPath(const std::string& p, bool notepad) {
    if (headless) note((notepad ? "notepad " : "open ") + p);
    if (p.empty() || headless) return;
    if (notepad) ShellExecuteW(nullptr, L"open", L"notepad.exe", util::widen("\"" + p + "\"").c_str(), nullptr, SW_SHOWNORMAL);
    else ShellExecuteW(nullptr, L"open", util::widen(p).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// ================================================================ frame
void MonitorApp::frame() {
    ++frameNo_;
    auto s = collector.snapshot();
    if (s) snap_ = s;
    tools_ = tools.snapshot();
    auto ls = library.snapshot();
    if (ls) lib_ = ls;
    if (headless && !hideWords.empty()) makePublic();
    if (snap_ && frameNo_ % 30 == 1)   // every run the monitor sees goes into the case library
        for (auto& j : snap_->jobs) if (j.state != JobState::Queued && !j.caseDir.empty()) library.remember(j.caseDir);
    if (snap_ && (selected_.empty() || !selectedJob()) && !snap_->jobs.empty()) selected_ = snap_->jobs.front().key;
    ImGuiIO& io = ImGui::GetIO();
    if (!io.WantTextInput) c4dui::runShortcuts(commands(), {}, "");

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    titleH_ = c4dui::titleHeight();
    itemSpacing_ = ImGui::GetStyle().ItemSpacing;
    float toolH = toolbarHeight();
    float topH = titleH_ + toolH;
    panelTop_ = vp->Pos.y + topH;
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(ImVec2(vp->Size.x, topH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::kTitle);
    ImGui::Begin("##top", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
                                       ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(2);
    drawTitleBar();
    drawToolbar();
    ImGui::End();
    ImGui::PopStyleColor();

    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x, vp->Pos.y + topH));
    ImGui::SetNextWindowSize(ImVec2(vp->Size.x, vp->Size.y - topH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##dockhost", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
                                            ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar();
    ImGuiID dockId = ImGui::GetID("MonitorDock");
    rebuild_ = layoutReset_;
    if (rebuild_) {
        for (auto& p : panels()) *p.show = true;
        collapsed_.clear();
        sizeBefore_.clear();
        ImGui::MarkIniSettingsDirty();
    }
    if (firstLayout_ || layoutReset_) {
        firstLayout_ = false;
        if (ImGui::DockBuilderGetNode(dockId) == nullptr || layoutReset_) {
            layoutReset_ = false;
            ImGui::DockBuilderRemoveNode(dockId);
            ImGui::DockBuilderAddNode(dockId, ImGuiDockNodeFlags_DockSpace);
            ImGui::DockBuilderSetNodeSize(dockId, ImVec2(vp->Size.x, vp->Size.y - topH));
            // TOOLS (full width) / RUNS (full width) / CASE LIBRARY | RUN PROCESS over PROGRESS | SOLVER LOG | STORAGE+QUEUE | DETAILS | MCP
            // CASE LIBRARY, DETAILS and MCP have the same width, and so have SOLVER LOG and STORAGE
            const float W = vp->Size.x, sep = ImGui::GetStyle().DockingSeparatorSize, em = ImGui::GetFontSize();
            const float side = std::floor(W * std::clamp(20 * em / W, 0.13f, 0.17f));
            const float mid = W - 3 * side - 3 * sep, prog = std::floor(mid * 0.165f), half = std::floor((mid - prog - 2 * sep) / 2);
            // n becomes the part of the given width on one side, rest what is left (half a pixel against rounding down)
            auto split = [&](ImGuiID node, ImGuiDir dir, float want, float& width, ImGuiID* n, ImGuiID* rest) {
                const float avail = width - sep;
                ImGui::DockBuilderSplitNode(node, dir, (want + (dir == ImGuiDir_Left ? 0.5f : -0.5f)) / avail, n, rest);
                width = avail - want;
            };
            ImGuiID lib, details, mcp, center, bottom, plan, strip, bProg, bLog, toolsN, runsN;
            ImGui::DockBuilderSplitNode(dockId, ImGuiDir_Up, 0.31f, &toolsN, &center);
            ImGui::DockBuilderSplitNode(center, ImGuiDir_Up, vp->Size.y < 80 * em ? 0.44f : 0.30f, &runsN, &bottom);   // a low window still shows some runs
            float w = W;
            split(bottom, ImGuiDir_Left, side, w, &lib, &center);
            split(center, ImGuiDir_Right, side, w, &mcp, &center);
            split(center, ImGuiDir_Right, side, w, &details, &center);
            ImGui::DockBuilderSplitNode(center, ImGuiDir_Up, 0.22f, &strip, &bottom);
            split(bottom, ImGuiDir_Right, half, w, &plan, &bottom);
            split(bottom, ImGuiDir_Left, prog, w, &bProg, &bLog);
            ImGui::DockBuilderDockWindow("TOOLS", toolsN);
            ImGui::DockBuilderDockWindow("RUNS", runsN);
            ImGui::DockBuilderDockWindow("CASE LIBRARY", lib);
            ImGui::DockBuilderDockWindow("RUN PROCESS", strip);
            ImGui::DockBuilderDockWindow("PROGRESS", bProg);
            ImGui::DockBuilderDockWindow("SOLVER LOG", bLog);
            ImGui::DockBuilderDockWindow("STORAGE", plan);
            ImGui::DockBuilderDockWindow("PLANNED QUEUE", plan);
            ImGui::DockBuilderDockWindow("DETAILS", details);
            ImGui::DockBuilderDockWindow("MCP", mcp);
            ImGui::DockBuilderFinish(dockId);
        }
    }
    applyCollapse(ImGui::DockBuilderGetNode(dockId));
    ImGui::DockSpace(dockId, ImVec2(0, 0), ImGuiDockNodeFlags_None);
    ImGui::End();
    trackPanels();

    drawLibrary();
    drawTools();
    drawRuns();
    drawRunProcess();
    drawStorage();
    drawPlan();
    drawProgress();
    drawLog();
    drawDetails();
    drawMcp();
    drawHelp();
    drawAbout();
    drawControl();
    drawSettings();
    drawStopConfirm();
    drawCloseConfirm();
    freePictures();
    drawLoading();
}

// ================================================================ title bar (4D CASE CFD style)
void MonitorApp::drawTitleBar() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetWindowPos();
    float W = ImGui::GetWindowWidth(), H = titleH_, fs = ImGui::GetFontSize();
    dl->AddRectFilled(o, ImVec2(o.x + W, o.y + H), theme::kTitle);
    ImGui::SetCursorScreenPos(ImVec2(c4dui::titleBrand(dl, o, "4D CASE HUB"), o.y + (H - ImGui::GetFrameHeight()) * 0.5f));
    // File and View, as in 4D CASE: the menu opens under its button
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, itemSpacing_);
    for (int i = 0; i < 2; ++i) {
        if (i) ImGui::SameLine();
        ImGui::SetCursorPosY((H - ImGui::GetFrameHeight()) * 0.5f);
        const char* pop = i ? "##view" : "##file";
        c4dui::menuButton(i ? "View" : "File", pop);
        if (c4dui::beginMenuPopup(pop)) { if (i) viewMenu(); else fileMenu(); c4dui::endMenuPopup(); }
    }
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    // open every tool of the suite at once
    ImGui::SameLine(0, fs * 0.6f);
    ImGui::PushStyleColor(ImGuiCol_Button, theme::kActiveBg);
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kIcon);
    ImGui::SetCursorPosY((H - ImGui::GetFrameHeight()) * 0.5f);
    if (ImGui::Button("OPEN ALL TOOLS")) tools.openAll();
    ImGui::PopStyleColor(2);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Start 4D CASE, 4D CASE CFD and 4D CASE RENDERING (the ones not open yet).\n4D CASE is unzipped first if only its zip is found.");
    // document tab: the PC
    ImGui::SameLine(0, fs * 1.2f);
    float tabX = ImGui::GetCursorScreenPos().x;
    std::string doc = snap_ ? fmt("%s   %d cores / %d threads, %.0f GB", snap_->host.c_str(), snap_->physicalCores, snap_->logicalCores, snap_->ramTotalGB) : "this computer";
    ImVec2 ts = ImGui::CalcTextSize(doc.c_str());
    float tabW = ts.x + fs * 2.6f;
    dl->AddRectFilled(ImVec2(tabX, o.y + H * 0.18f), ImVec2(tabX + tabW, o.y + H), theme::kPanel);
    dl->AddLine(ImVec2(tabX, o.y + H * 0.18f), ImVec2(tabX + tabW, o.y + H * 0.18f), theme::kAccent, 2);
    dl->AddText(ImVec2(tabX + fs * 0.7f, o.y + H * 0.18f + (H * 0.82f - fs) * 0.5f), theme::kText, doc.c_str());
    titleDragX0_ = tabX + tabW + fs;

    float bw = H * 1.3f, right = o.x + W;
    titleDragX1_ = right - 3 * bw - fs * 4.5f;
    {   // the gear left of the window buttons, as in 4D CASE
        const float gs = std::round(16 * uiScale()), gw = gs * 1.36f;
        ImGui::SetCursorScreenPos(ImVec2(right - 3 * bw - 8 - gw, o.y + (H - gw) * 0.5f));
        if (toolIcon("##settings", Icon::Settings, gs, false, "Settings")) showSettings_ = true;
    }
    ImVec2 mp = ImGui::GetIO().MousePos;
    for (int i = 0; i < 3; ++i) {
        float x0 = right - (3 - i) * bw;
        ImRect r(ImVec2(x0, o.y), ImVec2(x0 + bw, o.y + H));
        bool hov = r.Contains(mp) && ImGui::IsWindowHovered();
        if (hov) dl->AddRectFilled(r.Min, r.Max, i == 2 ? IM_COL32(200, 40, 40, 255) : theme::line(25));
        ImVec2 c((r.Min.x + r.Max.x) * 0.5f, (r.Min.y + r.Max.y) * 0.5f);
        float k = fs * 0.32f;
        if (i == 0) dl->AddLine(ImVec2(c.x - k, c.y), ImVec2(c.x + k, c.y), theme::kText, 1);
        if (i == 1) dl->AddRect(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), theme::kText, 0, 0, 1);
        if (i == 2) { dl->AddLine(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), theme::kText, 1); dl->AddLine(ImVec2(c.x + k, c.y - k), ImVec2(c.x - k, c.y + k), theme::kText, 1); }
        if (hov && ImGui::IsMouseClicked(0)) {
            if (i == 0) ShowWindow((HWND)hwnd_, SW_MINIMIZE);
            if (i == 1) ShowWindow((HWND)hwnd_, IsZoomed((HWND)hwnd_) ? SW_RESTORE : SW_MAXIMIZE);
            if (i == 2) close_ = true;
        }
    }
    // status dot: orange = runs in progress, green = PC free, amber = a planned run is not running
    int running = 0, stalled = 0;
    if (snap_) for (auto& j : snap_->jobs) { running += j.state == JobState::Running; stalled += j.state == JobState::NotRunning || j.state == JobState::Failed; }
    ImU32 dot = stalled ? theme::kWarn : running ? theme::kAccent : theme::kGood;
    ImVec2 dc(right - 3 * bw - fs * 3.0f, o.y + H * 0.5f);
    c4dui::stateDot(dl, dc, dot, stalled ? "A planned run is not running (or failed): see RUNS" : running ? fmt("%d run(s) in progress", running).c_str() : "No OpenFOAM run on this computer");
    ImGui::SetCursorScreenPos(ImVec2(o.x, o.y + H));
    ImGui::Dummy(ImVec2(1, 0));
}

// ================================================================ filter tabs (like the SETUP / MESH / SOLVE / RESULTS workspaces)
void MonitorApp::drawTabs() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float fs = ImGui::GetFontSize();
    // inside RUNS, between the key numbers and the table
    ImVec2 o = ImGui::GetCursorScreenPos();
    float H = std::round(fs * 1.75f), W = ImGui::GetContentRegionAvail().x;
    dl->AddLine(ImVec2(o.x, o.y + H - 1), ImVec2(o.x + W, o.y + H - 1), theme::kHeader);
    int n[5] = {0, 0, 0, 0, tools_ ? (int)tools_->apps.size() : 0};
    n[0] = n[1] = n[4];
    if (snap_)
        for (auto& j : snap_->jobs) {
            ++n[0];
            if (j.state == JobState::Running) ++n[1];
            else if (j.state == JobState::Queued) ++n[2];
            else ++n[3];
        }
    const char* names[] = {"ALL", "RUNNING", "QUEUED", "FINISHED", "APPS"};
    float x = o.x;
    for (int i = 0; i < 5; ++i) {
        std::string label = fmt("%s  %d", names[i], n[i]);
        ImVec2 ts = ImGui::CalcTextSize(label.c_str());
        float w = ts.x + fs * 1.4f;
        ImRect r(ImVec2(x, o.y), ImVec2(x + w, o.y + H));
        bool act = (int)filter_ == i;
        bool hov = r.Contains(ImGui::GetIO().MousePos);
        if (act) dl->AddRectFilled(r.Min, r.Max, theme::kHeader);
        dl->AddText(ImVec2(x + fs * 0.7f, o.y + (H - fs) * 0.5f), act ? theme::kStrong : (hov ? theme::kText : theme::kTextDim), label.c_str());
        if (act) dl->AddRectFilled(ImVec2(r.Min.x, r.Max.y - 2), ImVec2(r.Max.x, r.Max.y), theme::kAccent);
        if (hov && ImGui::IsMouseClicked(0) && ImGui::IsWindowHovered()) filter_ = (Filter)i;
        x += w + fs * 0.2f;
    }
    // live badge
    if (snap_) {
        std::string b = "LIVE  updated " + util::clockTime();
        time_t tt = (time_t)snap_->at;
        tm lt{};
        localtime_s(&lt, &tt);
        char tb[16];
        strftime(tb, sizeof tb, "%H:%M:%S", &lt);
        b = std::string("LIVE   updated ") + tb;
        ImVec2 ts = ImGui::CalcTextSize(b.c_str());
        float bx = x + fs * 1.5f;
        dl->AddRectFilled(ImVec2(bx, o.y + H * 0.18f), ImVec2(bx + ts.x + fs, o.y + H * 0.82f), theme::kActiveBg);
        dl->AddText(ImVec2(bx + fs * 0.5f, o.y + (H - fs) * 0.5f), theme::kIcon, b.c_str());
    }
    ImGui::Dummy(ImVec2(W, H + fs * 0.15f));
}

// ================================================================ toolbar + PC meters
void MonitorApp::drawToolbar() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float fs = ImGui::GetFontSize();
    ImVec2 o(ImGui::GetWindowPos().x, ImGui::GetWindowPos().y + titleH_);
    const float H = toolbarHeight(), W = ImGui::GetWindowWidth();
    dl->AddRectFilled(o, ImVec2(o.x + W, o.y + H), theme::kPanel);
    dl->AddLine(ImVec2(o.x, o.y + H - 1), ImVec2(o.x + W, o.y + H - 1), theme::kHeader);
    const float isz = std::round(iconSize() * uiScale());   // Settings > Appearance > Toolbar icon size
    float x = o.x + fs * 0.6f, iy = o.y + fs * 0.35f;
    const Job* sel = selectedJob();
    struct Btn { Icon icon; const char* tip; std::function<void()> act; bool active; bool enabled; };
    auto group = [&](const char* label, std::vector<Btn> btns) {
        float gx = x;
        for (size_t i = 0; i < btns.size(); ++i) {
            ImGui::SetCursorScreenPos(ImVec2(x, iy));
            ImGui::PushID(label);
            ImGui::PushID((int)i);
            if (toolIcon("##b", btns[i].icon, isz, btns[i].active, btns[i].tip, btns[i].enabled) && btns[i].act) btns[i].act();
            ImGui::PopID();
            ImGui::PopID();
            x += isz * 1.36f + fs * 0.1f;
        }
        ImGui::PushFont(theme::fontSmall);
        ImVec2 ls = ImGui::CalcTextSize(label);
        if (x - gx < ls.x + fs * 0.4f) x = gx + ls.x + fs * 0.4f;
        float lx = gx + std::max(0.f, (x - gx - ls.x) * 0.5f) - fs * 0.3f;
        dl->AddText(ImVec2(lx, o.y + H - fs * 1.25f), theme::kTextDim, label);
        ImGui::PopFont();
        x += fs * 0.6f;
        dl->AddLine(ImVec2(x - fs * 0.35f, o.y + fs * 0.4f), ImVec2(x - fs * 0.35f, o.y + H - fs * 0.4f), theme::kHeader);
    };
    // Only buttons that do something the panels do not offer at once: refreshing runs by itself (F5), the charts are panels.
    const BackgroundApp* app = selectedAppInfo();
    const std::string dir = app ? util::parent(app->exe) : sel ? sel->caseDir : "", logPath = !app && sel ? sel->logPath : "";
    group("SELECTED", {{Icon::Folder, app ? "Open the folder of the selected app" : "Open the case folder of the selected run", [this, dir] { openPath(dir); }, false, !dir.empty() && util::dirExists(dir)},
                       {Icon::Paper, "Open the solver log of the selected run (Notepad)", [this, logPath] { openPath(logPath, true); }, false, !logPath.empty() && util::fileExists(logPath)},
                       {Icon::Stop, app ? "Close the selected app (asks first)" : "Stop the selected run (asks first)", [this, sel] { if (selectedAppInfo()) { closeApp_ = selectedApp_; closeAsk_ = true; } else if (sel) { stopKey_ = sel->key; stopAsk_ = true; } }, false, app || (sel && sel->live)}});
    group("CASES", {{Icon::Plus, "Add a folder to search for CFD cases", [this] { if (headless) { note("choose a case folder"); return; } extern std::string _monFolderDialog(HWND__*); std::string d = _monFolderDialog(hwnd_); if (!d.empty()) library.addRoot(d); }, false, true}});
    group("QUEUE", {{Icon::Plus, "Add planned tasks to the queue", [this] { showHelp_ = !showHelp_; }, showHelp_, true}});
    // PC meters (right)
    if (snap_) {
        float mw = fs * 11.f, gap = fs * 1.2f;
        float mx = o.x + W - fs * 0.8f - 3 * mw - 2 * gap;
        if (mx > x + fs) {
            int coresBusy = 0;
            for (auto& j : snap_->jobs) if (j.live) coresBusy += j.cores;
            struct M { const char* label; std::string value; float f; ImU32 col; };
            float ram = (float)((snap_->ramTotalGB - snap_->ramFreeGB) / std::max(1.0, snap_->ramTotalGB));
            M ms[3] = {{"CPU", fmt("%.0f %%", snap_->cpuPct), (float)snap_->cpuPct / 100.f, snap_->cpuPct > 90 ? theme::kWarn : theme::kAccent},
                       {"MEMORY", fmt("%.0f / %.0f GB", snap_->ramTotalGB - snap_->ramFreeGB, snap_->ramTotalGB), ram, ram > 0.9f ? theme::kBad : ram > 0.75f ? theme::kWarn : theme::kAccent},
                       {"SOLVER CORES", fmt("%d / %d", coresBusy, snap_->physicalCores), (float)coresBusy / std::max(1, snap_->physicalCores), theme::kAccent}};
            for (int i = 0; i < 3; ++i) {
                float bx = mx + i * (mw + gap), by = o.y + fs * 0.55f;
                ImGui::PushFont(theme::fontSmall);
                dl->AddText(ImVec2(bx, by), theme::kTextDim, ms[i].label);
                ImGui::PopFont();
                ImGui::PushFont(theme::fontBold);
                ImVec2 vs = ImGui::CalcTextSize(ms[i].value.c_str());
                dl->AddText(ImVec2(bx + mw - vs.x, by - fs * 0.1f), theme::kStrong, ms[i].value.c_str());
                ImGui::PopFont();
                float yb = by + fs * 1.45f;
                dl->AddRectFilled(ImVec2(bx, yb), ImVec2(bx + mw, yb + fs * 0.45f), theme::kCard);
                dl->AddRectFilled(ImVec2(bx, yb), ImVec2(bx + mw * std::max(0.f, std::min(1.f, ms[i].f)), yb + fs * 0.45f), ms[i].col);
            }
            ImGui::PushFont(theme::fontSmall);
            std::string f = fmt("%d OpenFOAM process(es) running   |   a run is stopped only when you click Stop", snap_->foamProcesses);
            dl->AddText(ImVec2(mx, o.y + H - fs * 1.25f), theme::kTextDim, f.c_str());
            ImGui::PopFont();
        }
    }
    ImGui::SetCursorScreenPos(ImVec2(o.x, o.y + H));
    ImGui::Dummy(ImVec2(1, 0));
}

// ================================================================ RUNS: key numbers + table
void MonitorApp::drawRuns() {
    if (!showRuns_) return;
    if (!beginPanel("RUNS", &showRuns_)) { ImGui::End(); return; }
    float fs = ImGui::GetFontSize();
    if (!snap_) { ImGui::TextDisabled("Looking for OpenFOAM runs..."); ImGui::End(); return; }
    static const std::vector<BackgroundApp> none;
    const auto& apps = tools_ ? tools_->apps : none;
    // key numbers (KEY RESULTS cards)
    int running = 0, queued = 0;
    double nextEnd = -1, lastEnd = -1;
    for (auto& j : snap_->jobs) {
        if (j.state == JobState::Running) { ++running; if (j.planEnd > 0 && (nextEnd < 0 || j.planEnd < nextEnd)) nextEnd = j.planEnd; }
        if (j.state == JobState::Queued) ++queued;
        if (!isFinished(j.state) && j.planEnd > lastEnd) lastEnd = j.planEnd;
    }
    struct K { const char* name; std::string value; std::string unit; bool accent; };
    K ks[] = {{"Running", fmt("%d", running), apps.empty() ? std::string("CFD runs") : fmt("CFD runs, and %d app%s open", (int)apps.size(), apps.size() == 1 ? "" : "s"), false},
              {"Queued", fmt("%d", queued), "planned, start one after another", false},
              {"Next finish", nextEnd > 0 ? fmtClock((int64_t)nextEnd) : "-", nextEnd > 0 ? "in " + util::fmtDuration(nextEnd - (double)snap_->at) : "no estimate yet", true},
              {"Queue done", lastEnd > 0 ? fmtClock((int64_t)lastEnd) : "-", lastEnd > 0 ? "in about " + util::fmtDuration(lastEnd - (double)snap_->at) : "add est_hours to queued tasks", true}};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float W = ImGui::GetContentRegionAvail().x;
    int cols = 4;
    float cw = (W - (cols - 1) * fs * 0.4f) / cols, ch = fs * 4.0f;
    for (int i = 0; i < 4; ++i) {
        if (i) ImGui::SameLine(0, fs * 0.4f);
        ImVec2 p = ImGui::GetCursorScreenPos();
        dl->AddRectFilled(p, ImVec2(p.x + cw, p.y + ch), theme::kCard);
        dl->AddText(ImVec2(p.x + fs * 0.5f, p.y + fs * 0.3f), theme::kTextDim, ks[i].name);
        ImGui::PushFont(theme::fontBig);
        dl->AddText(ImVec2(p.x + fs * 0.5f, p.y + fs * 1.15f), ks[i].accent ? theme::kIcon : theme::kStrong, ks[i].value.c_str());
        ImGui::PopFont();
        ImGui::PushFont(theme::fontSmall);
        dl->AddText(ImVec2(p.x + fs * 0.5f, p.y + fs * 2.75f), theme::kTextDim, ks[i].unit.c_str());
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(cw, ch));
    }
    ImGui::Dummy(ImVec2(1, fs * 0.2f));
    drawTabs();
    // the table
    ImGuiTableFlags tf = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY |
                         ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_Hideable | ImGuiTableFlags_Reorderable | ImGuiTableFlags_ScrollX;
    if (ImGui::BeginTable("##runs", 12, tf)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("STATE", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoHide, fs * 7.5f);
        ImGui::TableSetupColumn("CASE / PROJECT", ImGuiTableColumnFlags_WidthFixed, fs * 17.f);
        ImGui::TableSetupColumn("SOLVER / APP", ImGuiTableColumnFlags_WidthFixed, fs * 17.f);
        ImGui::TableSetupColumn("PROGRESS", ImGuiTableColumnFlags_WidthFixed, fs * 11.f);
        ImGui::TableSetupColumn("CORES", ImGuiTableColumnFlags_WidthFixed, fs * 3.6f);
        ImGui::TableSetupColumn("CPU", ImGuiTableColumnFlags_WidthFixed, fs * 4.f);
        ImGui::TableSetupColumn("MEMORY", ImGuiTableColumnFlags_WidthFixed, fs * 4.8f);
        ImGui::TableSetupColumn("SPEED", ImGuiTableColumnFlags_WidthFixed, fs * 5.5f);
        ImGui::TableSetupColumn("ELAPSED", ImGuiTableColumnFlags_WidthFixed, fs * 5.f);
        ImGui::TableSetupColumn("TIME LEFT", ImGuiTableColumnFlags_WidthFixed, fs * 7.f);
        ImGui::TableSetupColumn("FINISHES", ImGuiTableColumnFlags_WidthFixed, fs * 8.f);
        ImGui::TableSetupColumn("STARTED BY", ImGuiTableColumnFlags_WidthFixed, fs * 16.f);
        ImGui::PushFont(theme::fontSmall);
        ImGui::TableHeadersRow();
        ImGui::PopFont();
        int shown = 0;
        // the apps of the suite, under the CFD runs that work now
        auto appRows = [&] {
            if (filter_ == Queued || filter_ == Finished) return;
            const int64_t now = (int64_t)time(nullptr);
            for (auto& a : apps) {
                ++shown;
                ImGui::PushID((int)a.pid);
                ImGui::TableNextRow(0, fs * 1.9f);
                ImGui::TableNextColumn();
                const ImVec2 c0 = ImGui::GetCursorScreenPos();
                if (ImGui::Selectable("##app", selectedApp_ == a.pid, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap | ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0, fs * 1.6f))) {
                    selectedApp_ = a.pid;
                    if (ImGui::IsMouseDoubleClicked(0) && a.window) Tools::activate(a.hwnd);
                }
                const bool tip = ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort);
                if (ImGui::BeginPopupContextItem("appmenu")) { selectedApp_ = a.pid; appMenu(a); ImGui::EndPopup(); }
                const bool busy = a.cpuPct >= 1.0;
                const ImU32 sc = busy ? theme::kGood : a.window ? theme::kIcon : theme::kTextDim;
                ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(c0.x + fs * 0.16f, c0.y + fs * 0.56f), ImVec2(c0.x + fs * 0.64f, c0.y + fs * 1.04f), sc);
                ImGui::SameLine(fs * 1.0f);
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() + fs * 0.2f);
                ImGui::PushFont(theme::fontBold);
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(sc), "%s", busy ? "WORKING" : a.window ? "OPEN" : "WAITING");
                ImGui::PopFont();
                auto cell = [&](const std::string& t, bool dim = false) {
                    ImGui::TableNextColumn();
                    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + fs * 0.2f);
                    if (dim) ImGui::TextDisabled("%s", t.c_str());
                    else ImGui::TextUnformatted(t.c_str());
                };
                cell(a.project + (a.document.empty() ? "" : "  ·  " + a.document));
                cell(a.title + (a.version.empty() ? "" : " " + a.version));
                cell(a.window ? "on the screen" : "in the background", true);
                cell("-", true);
                cell(fmt("%.1f", a.cpuPct * std::max(1, snap_->logicalCores) / 100.0));
                cell(fmt("%.1f GB", a.memGB));
                cell("-", true);
                cell(util::fmtDuration((double)std::max<int64_t>(0, now - a.started)));
                cell("-", true);
                cell("-", true);
                std::string pt;
                for (int k : a.ports) pt += (pt.empty() ? "API port " : ", ") + std::to_string(k);
                cell(pt.empty() ? fmt("process %u", a.pid) : pt, true);
                if (tip) appTip(a);
                ImGui::PopID();
            }
        };
        bool appsDone = filter_ == Apps;
        if (appsDone) appRows();
        for (auto& j : snap_->jobs) {
            if (filter_ == Apps) break;
            if (!appsDone && j.state != JobState::Running) { appsDone = true; appRows(); }
            if (filter_ == Running && j.state != JobState::Running) continue;
            if (filter_ == Queued && j.state != JobState::Queued) continue;
            if (filter_ == Finished && !isFinished(j.state) && j.state != JobState::NotRunning) continue;   // stopped before its end
            ++shown;
            ImGui::PushID(j.key.c_str());
            ImGui::TableNextRow(0, fs * 1.9f);
            ImGui::TableNextColumn();
            bool sel = !selectedApp_ && j.key == selected_;
            ImVec2 c0 = ImGui::GetCursorScreenPos();
            if (ImGui::Selectable("##row", sel, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap, ImVec2(0, fs * 1.6f))) { selected_ = j.key; selectedApp_ = 0; }
            ImU32 sc = stateColor(j.state);
            ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(c0.x + fs * 0.4f, c0.y + fs * 0.8f), fs * 0.26f, sc);
            if (j.state == JobState::Running) {   // pulse
                float ph = (float)std::fmod(ImGui::GetTime(), 1.6) / 1.6f;
                ImGui::GetWindowDrawList()->AddCircle(ImVec2(c0.x + fs * 0.4f, c0.y + fs * 0.8f), fs * (0.3f + 0.35f * ph), (sc & 0x00FFFFFF) | ((ImU32)(200 * (1 - ph)) << 24), 20, 1.5f);
            }
            ImGui::SameLine(fs * 1.0f);
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + fs * 0.2f);
            ImGui::PushStyleColor(ImGuiCol_Text, sc);
            ImGui::PushFont(theme::fontBold);
            ImGui::TextUnformatted(stateName(j.state));
            ImGui::PopFont();
            ImGui::PopStyleColor();
            auto cell = [&](const std::string& t, bool dim = false) {
                ImGui::TableNextColumn();
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() + fs * 0.2f);
                if (dim) ImGui::TextDisabled("%s", t.c_str());
                else ImGui::TextUnformatted(t.c_str());
            };
            ImGui::TableNextColumn();
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + fs * 0.2f);
            ImGui::TextUnformatted(j.name.c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", j.caseDir.c_str());
            cell(j.step.empty() || j.step == j.solver ? j.solver : j.solver + "  ·  " + j.step);
            ImGui::TableNextColumn();
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + fs * 0.15f);
            progressBar(j, ImGui::GetContentRegionAvail().x, fs * 1.3f);
            cell(j.cores > 0 ? fmt("%d", j.cores) : "-");
            cell(j.live ? fmt("%.1f", j.cpu) : "-", !j.live);
            cell(j.live && j.memBytes > 0 ? fmt("%.1f GB", j.memBytes / 1073741824.0) : "-", !j.live);
            cell(speedText(j));
            cell(j.elapsed >= 0 ? util::fmtDuration(j.elapsed) : "-");
            ImGui::TableNextColumn();
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + fs * 0.2f);
            std::string eta = etaText(j);
            if (j.state == JobState::Running && j.eta >= 0) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kIcon), "%s", eta.c_str());
            else ImGui::TextDisabled("%s", eta.c_str());
            cell(finishText(j));
            cell(j.inQueue ? (j.plan.empty() ? "queue" : "queue: " + j.plan) + (j.source.empty() ? "" : "  ·  " + j.source) : j.source, true);
            ImGui::PopID();
        }
        if (!appsDone) appRows();
        ImGui::EndTable();
        if (shown == 0) ImGui::TextDisabled(filter_ == Apps ? "No 4D CASE app is open." : filter_ == Queued ? "No planned task is waiting." : filter_ == Finished ? "No finished task in the queue folder." : "Nothing runs right now.");
    }
    ImGui::End();
}

// ================================================================ DETAILS of the selected run
void MonitorApp::drawDetails() {
    if (!showDetails_) return;
    if (!beginPanel("DETAILS", &showDetails_)) { ImGui::End(); return; }
    if (const BackgroundApp* a = selectedAppInfo()) { drawAppDetails(*a); ImGui::End(); return; }
    const Job* j = selectedJob();
    float fs = ImGui::GetFontSize();
    if (!j) { ImGui::TextDisabled("Select a run in RUNS."); ImGui::End(); return; }
    ImGui::PushFont(theme::fontBig);
    ImGui::TextWrapped("%s", j->name.c_str());
    ImGui::PopFont();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    {
        const char* st = stateName(j->state);
        ImVec2 p = ImGui::GetCursorScreenPos(), ts = ImGui::CalcTextSize(st);
        dl->AddRectFilled(p, ImVec2(p.x + ts.x + fs, p.y + fs * 1.4f), (stateColor(j->state) & 0x00FFFFFF) | 0x40000000);
        dl->AddText(ImVec2(p.x + fs * 0.5f, p.y + fs * 0.2f), stateColor(j->state), st);
        ImGui::Dummy(ImVec2(ts.x + fs, fs * 1.4f));
        ImGui::SameLine();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + fs * 0.2f);
        ImGui::TextDisabled("%s", j->solver.c_str());
    }
    ImGui::Spacing();
    sectionHeader("KEY NUMBERS");
    double p = j->progress();
    struct K { const char* name; std::string value; std::string unit; bool accent; };
    std::vector<K> ks = {
        {"Progress", p >= 0 ? fmt("%.1f %%", p * 100) : (j->state == JobState::Done ? "100 %" : "-"), progressText(*j), false},
        {"Time left", j->state == JobState::Queued ? (j->estHours > 0 ? util::fmtDuration(j->estHours * 3600) : "-") : (j->eta >= 0 ? util::fmtDuration(j->eta) : "-"),
         j->state == JobState::Queued ? "estimated run time" : j->stepOnlyEta ? "this pipeline step" : "at the recent speed", true},
        {"Finishes", finishText(*j).empty() ? "-" : finishText(*j), j->state == JobState::Queued && j->planStart > 0 ? "starts ~" + fmtClock((int64_t)j->planStart) : "local time", true},
        {"Speed", speedText(*j), j->rate > 0 && !j->iterBased ? fmt("%.3g s simulated per hour", j->rate * 3600) : "", false},
        {"Courant max", j->courantMax >= 0 ? fmt("%.2f", j->courantMax) : "-", j->courantMean >= 0 ? fmt("mean %.4f", j->courantMean) : "", false},
        {"Cores", j->cores > 0 ? fmt("%d", j->cores) : "-", j->live ? fmt("CPU %.1f cores, %.1f GB", j->cpu, j->memBytes / 1073741824.0) : "", false}};
    float W = ImGui::GetContentRegionAvail().x;
    int cols = W > fs * 26 ? 3 : 2;
    float cw = (W - (cols - 1) * fs * 0.4f) / cols, ch = fs * 4.0f;
    for (size_t i = 0; i < ks.size(); ++i) {
        if (i % cols) ImGui::SameLine(0, fs * 0.4f);
        ImVec2 q = ImGui::GetCursorScreenPos();
        dl->AddRectFilled(q, ImVec2(q.x + cw, q.y + ch), theme::kCard);
        dl->AddText(ImVec2(q.x + fs * 0.5f, q.y + fs * 0.3f), theme::kTextDim, ks[i].name);
        ImGui::PushFont(theme::fontBig);
        bool wide = ImGui::CalcTextSize(ks[i].value.c_str()).x > cw - fs;
        ImGui::PopFont();
        ImGui::PushFont(wide ? theme::fontBold : theme::fontBig);
        dl->PushClipRect(q, ImVec2(q.x + cw - fs * 0.3f, q.y + ch), true);
        dl->AddText(ImVec2(q.x + fs * 0.5f, q.y + fs * (wide ? 1.35f : 1.15f)), ks[i].accent ? theme::kIcon : theme::kStrong, ks[i].value.c_str());
        dl->PopClipRect();
        ImGui::PopFont();
        ImGui::PushFont(theme::fontSmall);
        dl->PushClipRect(q, ImVec2(q.x + cw - fs * 0.3f, q.y + ch), true);
        dl->AddText(ImVec2(q.x + fs * 0.5f, q.y + fs * 2.75f), theme::kTextDim, ks[i].unit.c_str());
        dl->PopClipRect();
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(cw, ch));
    }
    ImGui::Spacing();
    if (!j->fatalMsg.empty()) { ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kBad), "%s", j->fatalMsg.c_str()); ImGui::Spacing(); }
    if (j->state == JobState::NotRunning)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kWarn), "The queue says this task runs, but no OpenFOAM process works on its case and its log did not end.");
    sectionHeader("RUN");
    if (ImGui::BeginTable("##facts", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("k", ImGuiTableColumnFlags_WidthFixed, fs * 6.5f);
        ImGui::TableSetupColumn("v", ImGuiTableColumnFlags_WidthStretch);
        auto row = [&](const char* k, const std::string& v, bool link = false, bool notepad = false) {
            if (v.empty()) return;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", k);
            ImGui::TableNextColumn();
            ImGui::PushTextWrapPos(0);
            if (link) {
                ImGui::PushStyleColor(ImGuiCol_Text, theme::kIcon);
                ImGui::TextWrapped("%s", v.c_str());
                ImGui::PopStyleColor();
                if (ImGui::IsItemHovered()) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); ImGui::SetTooltip(notepad ? "Open in Notepad" : "Open the folder"); }
                if (ImGui::IsItemClicked()) openPath(v, notepad);
            } else ImGui::TextWrapped("%s", v.c_str());
            ImGui::PopTextWrapPos();
        };
        row("Case folder", j->caseDir, util::dirExists(j->caseDir));
        row("Solver log", j->logPath, !j->logPath.empty(), true);
        row("Command", j->exec);
        row("Started by", j->source);
        row("Queue", j->inQueue ? (j->plan.empty() ? "" : j->plan + ", ") + (j->order < (1 << 30) ? fmt("order %d", j->order) : "") + (j->id.empty() ? "" : "  (" + j->id + ")") : "not in the queue (found running)");
        row("Started", j->startedUnix > 0 ? fmtClock(j->startedUnix) : j->started);
        row("Elapsed", j->elapsed >= 0 ? util::fmtDuration(j->elapsed) : "");
        row("Estimate", j->estHours > 0 ? util::fmtDuration(j->estHours * 3600) + " (planned)" : "");
        row("Submitted", j->submitted);
        row("Finished", j->finished);
        row("Processes", j->pids.empty() ? "" : fmt("%d", (int)j->pids.size()));
        row("Note", j->note);
        ImGui::EndTable();
    }
    if (!j->resid.empty()) {
        ImGui::Spacing();
        sectionHeader("RESIDUALS  (latest step, initial)");
        for (auto& r : j->resid) {
            ImGui::TextUnformatted(r.first.c_str());
            ImGui::SameLine(fs * 4);
            ImVec2 q = ImGui::GetCursorScreenPos();
            float w = std::max(fs * 4, ImGui::GetContentRegionAvail().x - fs * 6);
            float f = r.second > 0 ? (float)std::max(0.0, std::min(1.0, (std::log10(r.second) + 8) / 8)) : 0;   // 1e-8 .. 1
            dl->AddRectFilled(ImVec2(q.x, q.y + fs * 0.3f), ImVec2(q.x + w, q.y + fs * 0.8f), theme::kCard);
            dl->AddRectFilled(ImVec2(q.x, q.y + fs * 0.3f), ImVec2(q.x + w * f, q.y + fs * 0.8f), theme::kIcon);
            ImGui::Dummy(ImVec2(w, fs));
            ImGui::SameLine();
            ImGui::TextDisabled("%.2e", r.second);
        }
    }
    ImGui::End();
}

// ================================================================ PLANNED QUEUE: timeline of the running and planned tasks
void MonitorApp::drawPlan() {
    if (!showPlan_) return;
    if (!beginPanel("PLANNED QUEUE", &showPlan_)) { ImGui::End(); return; }
    float fs = ImGui::GetFontSize();
    if (!snap_) { ImGui::End(); return; }
    std::vector<const Job*> rows;
    double t0 = (double)snap_->at, t1 = t0 + 3600;
    for (auto& j : snap_->jobs) {
        if (isFinished(j.state)) continue;
        rows.push_back(&j);
        if (j.planStart > 0) t0 = std::min(t0, j.planStart);
        if (j.planEnd > 0) t1 = std::max(t1, j.planEnd);
        else if (j.planStart > 0) t1 = std::max(t1, j.planStart + 3600);
    }
    if (rows.empty()) {
        ImGui::TextDisabled("Nothing is running or planned. Planned tasks appear here when a script or app writes them to the queue folder.");
        ImGui::TextDisabled("%s", snap_->queueDir.c_str());
        ImGui::End();
        return;
    }
    t1 += (t1 - t0) * 0.04;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float W = ImGui::GetContentRegionAvail().x;
    float labelW = std::min(fs * 20.f, W * 0.3f);
    ImVec2 o = ImGui::GetCursorScreenPos();
    float L = o.x + labelW, R = o.x + W - fs * 0.5f;
    auto X = [&](double t) { return (float)(L + (t - t0) / (t1 - t0) * (R - L)); };
    float rowH = fs * 1.9f, axisH = fs * 1.4f;
    // axis: days / hours ticks
    double span = t1 - t0;
    double step = span > 10 * 86400 ? 2 * 86400 : span > 3 * 86400 ? 86400 : span > 86400 ? 6 * 3600 : span > 6 * 3600 ? 3600 : 1800;
    time_t first = (time_t)(std::ceil(t0 / step) * step);
    if (step >= 86400) {   // midnight ticks in local time
        tm lt{};
        time_t tt = (time_t)t0;
        localtime_s(&lt, &tt);
        lt.tm_hour = lt.tm_min = lt.tm_sec = 0;
        lt.tm_mday += 1;
        lt.tm_isdst = -1;
        first = mktime(&lt);
    }
    ImGui::PushFont(theme::fontSmall);
    float totalH = axisH + rows.size() * rowH;
    for (double t = (double)first; t < t1; t += step) {
        float x = X(t);
        dl->AddLine(ImVec2(x, o.y + axisH - fs * 0.2f), ImVec2(x, o.y + totalH), theme::line(16));
        time_t tt = (time_t)t;
        tm lt{};
        localtime_s(&lt, &tt);
        char b[32];
        strftime(b, sizeof b, step >= 86400 ? "%a %d %b" : "%H:%M", &lt);
        dl->AddText(ImVec2(x + 3, o.y), theme::kTextDim, b);
    }
    float nx = X((double)snap_->at);
    dl->AddLine(ImVec2(nx, o.y + axisH - fs * 0.3f), ImVec2(nx, o.y + totalH), theme::kAccent, 1.5f);
    dl->AddText(ImVec2(nx + 3, o.y + axisH - fs * 0.75f), theme::kAccent, "now");
    ImGui::PopFont();
    ImVec2 mp = ImGui::GetIO().MousePos;
    for (size_t i = 0; i < rows.size(); ++i) {
        const Job& j = *rows[i];
        float y = o.y + axisH + i * rowH;
        if (i % 2) dl->AddRectFilled(ImVec2(o.x, y), ImVec2(o.x + W, y + rowH), theme::kRowAlt);
        if (j.key == selected_) dl->AddRectFilled(ImVec2(o.x, y), ImVec2(o.x + W, y + rowH), theme::kRowSel);
        ImU32 sc = stateColor(j.state);
        dl->AddCircleFilled(ImVec2(o.x + fs * 0.5f, y + rowH * 0.5f), fs * 0.22f, sc);
        std::string lab = (j.order < (1 << 30) ? fmt("%d  ", j.order) : "") + j.name;
        dl->PushClipRect(ImVec2(o.x, y), ImVec2(L - fs * 0.4f, y + rowH), true);
        dl->AddText(ImVec2(o.x + fs * 1.1f, y + (rowH - fs) * 0.5f), theme::kText, lab.c_str());
        dl->PopClipRect();
        float by0 = y + rowH * 0.2f, by1 = y + rowH * 0.8f;
        std::string tip = j.name + "\n" + stateName(j.state);
        if (j.planStart > 0) {
            double s = j.planStart, e = j.planEnd > 0 ? j.planEnd : -1;
            if (j.state == JobState::Running) {
                double nowt = (double)snap_->at;
                dl->AddRectFilled(ImVec2(X(s), by0), ImVec2(X(nowt), by1), theme::kAccent);
                if (e > 0) dl->AddRectFilled(ImVec2(X(nowt), by0), ImVec2(X(e), by1), theme::kActiveBg);
                else dl->AddRectFilled(ImVec2(X(nowt), by0), ImVec2(R, by1), IM_COL32(0x53, 0x36, 0x24, 110));
            } else if (e > 0) {
                dl->AddRectFilled(ImVec2(X(s), by0), ImVec2(X(e), by1), (sc & 0x00FFFFFF) | 0x55000000);
                dl->AddRect(ImVec2(X(s), by0), ImVec2(X(e), by1), sc);
            } else {
                dl->AddRectFilled(ImVec2(X(s), by0), ImVec2(X(s) + fs * 0.4f, by1), sc);
                dl->AddText(ImVec2(X(s) + fs * 0.7f, y + (rowH - fs) * 0.5f), theme::kTextDim, "duration unknown (no est_hours)");
            }
            std::string range = fmtClock((int64_t)s) + (e > 0 ? "  ->  " + fmtClock((int64_t)e) : "");
            ImGui::PushFont(theme::fontSmall);
            ImVec2 rs = ImGui::CalcTextSize(range.c_str());
            float tx = e > 0 ? std::max(X(s) + fs * 0.4f, std::min(X(e) - rs.x - fs * 0.4f, X((double)snap_->at) + fs * 0.4f)) : X(s);
            if (e > 0 && X(e) - X(s) > rs.x + fs) dl->AddText(ImVec2(tx, y + (rowH - rs.y) * 0.5f), IM_COL32(255, 255, 255, 230), range.c_str());
            ImGui::PopFont();
            tip += "\nstart  " + fmtClock((int64_t)s) + (e > 0 ? "\nfinish " + fmtClock((int64_t)e) + "  (" + util::fmtDuration(e - s) + ")" : "");
        }
        if (!j.note.empty()) tip += "\n" + j.note;
        if (mp.x >= o.x && mp.x <= o.x + W && mp.y >= y && mp.y < y + rowH && ImGui::IsWindowHovered()) {
            ImGui::SetTooltip("%s", tip.c_str());
            if (ImGui::IsMouseClicked(0)) { selected_ = j.key; selectedApp_ = 0; }
        }
    }
    ImGui::Dummy(ImVec2(W, totalH + fs * 0.4f));
    ImGui::PushFont(theme::fontSmall);
    ImGui::TextDisabled("Planned tasks run one after another. Estimates: running = recent solver speed; queued = est_hours in the queue file (%s).", snap_->queueDir.c_str());
    ImGui::PopFont();
    ImGui::End();
}

// ================================================================ PROGRESS chart: simulated time against wall-clock time
void MonitorApp::drawProgress() {
    if (!showProgress_) return;
    if (!beginPanel("PROGRESS", &showProgress_)) { ImGui::End(); return; }
    const Job* j = selectedJob();
    float fs = ImGui::GetFontSize();
    if (!j || j->hist.size() < 2) {
        ImGui::TextDisabled(j && j->state == JobState::Queued ? "The run has not started yet." : "Simulated time against wall-clock time appears here once the solver writes time steps.");
        ImGui::End();
        return;
    }
    ImGui::TextDisabled("%s   %s against wall-clock hours (this log)", j->name.c_str(), j->iterBased ? "iteration" : "simulated time [s]");
    ImVec2 p = ImGui::GetCursorScreenPos();
    float W = ImGui::GetContentRegionAvail().x, H = std::max(fs * 6, ImGui::GetContentRegionAvail().y - fs * 0.3f);
    ImGui::InvisibleButton("##plot", ImVec2(std::max(10.f, W), H));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + W, p.y + H), theme::kCard);
    float Lx = p.x + fs * 3.4f, Rx = p.x + W - fs * 0.6f, T = p.y + fs * 0.6f, B = p.y + H - fs * 1.4f;
    const auto& h = j->hist;
    double x0 = h.front().first / 3600.0, x1 = h.back().first / 3600.0;
    double y0 = j->t0 >= 0 ? std::min<double>(j->t0, h.front().second) : h.front().second, y1 = h.back().second;
    double xe = -1;
    if (j->tEnd > y1 && j->rate > 0) { xe = x1 + (j->tEnd - y1) / j->rate / 3600.0; }
    bool showEnd = xe > 0 && (xe - x0) < (x1 - x0) * 40;   // keep the projection readable
    double X1 = showEnd ? xe : x1, Y1 = showEnd ? j->tEnd : y1;
    if (X1 <= x0) X1 = x0 + 1e-3;
    if (Y1 <= y0) Y1 = y0 + 1e-6;
    auto X = [&](double v) { return (float)(Lx + (v - x0) / (X1 - x0) * (Rx - Lx)); };
    auto Y = [&](double v) { return (float)(B - (v - y0) / (Y1 - y0) * (B - T)); };
    ImGui::PushFont(theme::fontSmall);
    for (int k = 0; k <= 4; ++k) {
        double v = y0 + (Y1 - y0) * k / 4;
        dl->AddLine(ImVec2(Lx, Y(v)), ImVec2(Rx, Y(v)), theme::line(18));
        dl->AddText(ImVec2(p.x + 4, Y(v) - fs * 0.45f), theme::kTextDim, fmt("%.4g", v).c_str());
    }
    float axisX = 0;   // end of the last label: a narrow panel leaves some out
    for (int k = 0; k <= 4; ++k) {
        double v = x0 + (X1 - x0) * k / 4;
        std::string s = fmt("%.3g h", v);
        float tx = X(v) - (k == 4 ? ImGui::CalcTextSize(s.c_str()).x : k == 0 ? 0 : ImGui::CalcTextSize(s.c_str()).x * 0.5f);
        if (tx > axisX || k == 0) { dl->AddText(ImVec2(tx, B + 3), theme::kTextDim, s.c_str()); axisX = tx + ImGui::CalcTextSize(s.c_str()).x + fs * 0.5f; }
    }
    size_t step = std::max<size_t>(1, h.size() / (size_t)std::max(50.f, Rx - Lx));
    ImVec2 prev(X(h[0].first / 3600.0), Y(h[0].second));
    for (size_t i = step; i < h.size(); i += step) {
        ImVec2 q(X(h[i].first / 3600.0), Y(h[i].second));
        dl->AddLine(prev, q, theme::kAccent, 1.6f);
        prev = q;
    }
    ImVec2 last(X(x1), Y(y1));
    dl->AddLine(prev, last, theme::kAccent, 1.6f);
    dl->AddCircleFilled(last, fs * 0.22f, theme::kAccent);
    if (showEnd) {   // projection at the recent speed
        ImVec2 e(X(xe), Y(j->tEnd));
        int n = 30;
        for (int k = 0; k < n; k += 2) {
            float a = (float)k / n, b = (float)(k + 1) / n;
            dl->AddLine(ImVec2(last.x + (e.x - last.x) * a, last.y + (e.y - last.y) * a), ImVec2(last.x + (e.x - last.x) * b, last.y + (e.y - last.y) * b), theme::kIcon, 1.2f);
        }
        dl->AddLine(ImVec2(Lx, Y(j->tEnd)), ImVec2(Rx, Y(j->tEnd)), IM_COL32(0x4C, 0xC3, 0x6A, 120), 1);
        std::string et = "end " + num(j->tEnd) + (j->eta >= 0 ? "   ~" + fmtClock(snap_->at + (int64_t)j->eta) : "");
        ImVec2 es = ImGui::CalcTextSize(et.c_str());
        dl->AddText(ImVec2(std::max(Lx, e.x - es.x), Y(j->tEnd) + 2), theme::kGood, et.c_str());
    }
    ImGui::PopFont();
    if (ImGui::IsItemHovered()) {
        double hx = x0 + (ImGui::GetIO().MousePos.x - Lx) / (Rx - Lx) * (X1 - x0);
        size_t i = 0;
        while (i + 1 < h.size() && h[i].first / 3600.0 < hx) ++i;
        if (hx <= x1) {
            dl->AddLine(ImVec2(X(h[i].first / 3600.0), T), ImVec2(X(h[i].first / 3600.0), B), theme::line(60));
            ImGui::SetTooltip("wall %s\n%s %.6g", util::fmtDuration(h[i].first).c_str(), j->iterBased ? "iteration" : "time", h[i].second);
        }
    }
    ImGui::End();
}

// ================================================================ SOLVER LOG (latest lines of the selected run)
void MonitorApp::drawLog() {
    if (!showLog_) return;
    if (!beginPanel("SOLVER LOG", &showLog_)) { ImGui::End(); return; }
    const Job* j = selectedJob();
    float fs = ImGui::GetFontSize();
    ImGui::SetNextItemWidth(fs * 12);
    ImGui::InputTextWithHint("##flt", "filter (e.g. Courant, p)", logFilter_, sizeof logFilter_);
    ImGui::SameLine();
    ImGui::Checkbox("Follow", &follow_);
    ImGui::SameLine();
    if (ImGui::Button("Open in Notepad") && j) openPath(j->logPath, true);
    ImGui::SameLine();
    ImGui::TextDisabled("%s", j && !j->logPath.empty() ? util::filename(j->logPath).c_str() : "no log");
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::kCard);
    ImGui::BeginChild("##log", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::PushFont(theme::fontMono);
    if (!j || j->tail.empty()) ImGui::TextDisabled(j && j->state == JobState::Queued ? "Waiting in the queue." : "Every line the solver prints appears here.");
    else {
        std::string flt = util::lower(logFilter_);
        std::vector<const std::string*> lines;
        for (auto& l : j->tail) if (flt.empty() || util::lower(l).find(flt) != std::string::npos) lines.push_back(&l);
        ImGuiListClipper clip;
        clip.Begin((int)lines.size());
        while (clip.Step())
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                const std::string& l = *lines[i];
                bool bad = l.find("FATAL") != std::string::npos || l.find("ERROR") != std::string::npos || l.find("Error") != std::string::npos ||
                           l.find("aborting") != std::string::npos;
                bool time = l.compare(0, 7, "Time = ") == 0;
                if (bad) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kBad), "%s", l.c_str());
                else if (time) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kIcon), "%s", l.c_str());
                else ImGui::TextUnformatted(l.c_str());
            }
        if (follow_) ImGui::SetScrollHereY(1.0f);
    }
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::End();
}

// ================================================================ help: the queue format
void MonitorApp::drawHelp() {
    if (!showHelp_) return;
    float fs = ImGui::GetFontSize();
    ImGui::SetNextWindowSize(ImVec2(fs * 44, fs * 30), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("Planned tasks: the run queue", &showHelp_, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings)) { ImGui::End(); return; }
    ImGui::TextWrapped("The HUB shows two things: every OpenFOAM process running on the computer (found by itself, with its case folder and log), "
                       "and the planned tasks in the queue folder. Each planned task is one small JSON file:");
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kIcon), "%s\\<id>.json", Collector::queueDir().c_str());
    ImGui::Spacing();
    ImGui::PushFont(theme::fontMono);
    ImGui::TextUnformatted("{\n  \"id\": \"my_les\",\n  \"name\": \"Motorbike LES to 1 s\",\n  \"case\": \"<case folder>\",\n"
                           "  \"solver\": \"pisoFoam\",  \"cores\": 8,\n  \"state\": \"queued\",      (queued | running | done | failed | cancelled)\n"
                           "  \"order\": 1,            (planned sequence)\n  \"est_hours\": 75,       (expected run time, for the timeline)\n"
                           "  \"plan\": \"finish_runs\", \"note\": \"...\"\n}");
    ImGui::PopFont();
    ImGui::Spacing();
    ImGui::TextWrapped("From a PowerShell script, use tools\\cfd_queue.ps1 (in this zip):");
    ImGui::PushFont(theme::fontMono);
    ImGui::TextUnformatted(". .\\tools\\cfd_queue.ps1\nSet-CfdJob -Id my_les -Name \"Motorbike LES\" -Case <case folder> -Solver pisoFoam -Cores 8 -Order 1 -EstHours 75\n"
                           "Set-CfdJob -Id my_les -State running\nSet-CfdJob -Id my_les -State done");
    ImGui::PopFont();
    ImGui::Spacing();
    ImGui::TextWrapped("While a planned task's OpenFOAM processes run (their working folder or -case is inside \"case\"), the row shows it live: "
                       "progress from the solver log, cores, speed, time left. The HUB only reads, except when you click Stop on a run and confirm.");
    if (ImGui::Button("Open the queue folder")) { util::makeDirs(Collector::queueDir()); openPath(Collector::queueDir()); }
    ImGui::End();
}

