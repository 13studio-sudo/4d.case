// 4D CASE HUB - RUN PROCESS (stages + Stop), CASE LIBRARY (every case on the PC, data tree), STORAGE (disk use)
#include "MonitorApp.h"
#include "FastDir.h"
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
#include <shobjidl.h>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <filesystem>

namespace fs = std::filesystem;
using util::fmt;

static ImVec4 col4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }
static std::string fmtBytes(uint64_t b) {
    double g = b / 1073741824.0;
    if (g >= 100) return fmt("%.0f GB", g);
    if (g >= 1) return fmt("%.1f GB", g);
    double m = b / 1048576.0;
    return m >= 1 ? fmt("%.0f MB", m) : fmt("%.0f KB", b / 1024.0);
}
static std::string fmtDate(int64_t t) {
    if (t <= 0) return "-";
    time_t tt = (time_t)t;
    tm lt{};
    localtime_s(&lt, &tt);
    char b[32];
    strftime(b, sizeof b, "%Y-%m-%d %H:%M", &lt);
    return b;
}
static bool isNumberName(const std::string& s) {
    if (s.empty()) return false;
    char* e = nullptr;
    strtod(s.c_str(), &e);
    return e && *e == 0 && (isdigit((unsigned char)s[0]) || s[0] == '.');
}
static bool redButton(const char* label, ImVec2 size = ImVec2(0, 0)) {
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(0x8A, 0x2A, 0x2A, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(0xB0, 0x34, 0x34, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(0xC8, 0x3C, 0x3C, 255));
    bool r = ImGui::Button(label, size);
    ImGui::PopStyleColor(3);
    return r;
}

std::string _monFolderDialog(HWND__* hwnd) {
    std::string r;
    IFileOpenDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&d)))) return r;
    DWORD o = 0;
    d->GetOptions(&o);
    d->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    d->SetTitle(L"Folder to search for CFD cases");
    if (SUCCEEDED(d->Show((HWND)hwnd))) {
        IShellItem* it = nullptr;
        if (SUCCEEDED(d->GetResult(&it))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) { r = util::narrow(p); CoTaskMemFree(p); }
            it->Release();
        }
    }
    d->Release();
    return r;
}
static void showInExplorer(const std::string& path) {   // the parent folder, with this one selected
    if (!Tools::lookOnly) ShellExecuteW(nullptr, L"open", L"explorer.exe", util::widen("/select,\"" + path + "\"").c_str(), nullptr, SW_SHOWNORMAL);
}
static void openInParaView(const std::string& caseDir) {   // ParaView opens OpenFOAM cases through an empty <case>.foam file
    std::string f = util::join(caseDir, "case.foam");
    std::error_code ec;
    bool has = false;
    for (fs::directory_iterator it(fs::path(util::widen(caseDir)), ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension() == L".foam") { f = util::narrow(it->path().wstring()); has = true; break; }
    if (!has) util::writeText(f, "");
    if (!Tools::lookOnly) ShellExecuteW(nullptr, L"open", util::widen(f).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

const CaseInfo* MonitorApp::selectedCaseInfo() const {
    if (!lib_) return nullptr;
    for (auto& c : lib_->cases) if (util::lower(c.path) == util::lower(selectedCase_)) return &c;
    return nullptr;
}

// ================================================================ RUN PROCESS: the stages of the selected run (4D CASE CFD strip)
void MonitorApp::drawRunProcess() {
    if (!showRunProc_) return;
    if (!beginPanel("RUN PROCESS", &showRunProc_, ImGuiWindowFlags_HorizontalScrollbar)) { ImGui::End(); return; }
    float fs = ImGui::GetFontSize();
    const Job* j = selectedJob();
    if (!j) { ImGui::TextDisabled("Select a run in RUNS: its stages (meshing, decomposing, solving, ...) appear here."); ImGui::End(); return; }
    // Stop on the right
    float stopW = fs * 5.5f, saveW = fs * 7.5f;
    float right = ImGui::GetWindowContentRegionMax().x + ImGui::GetScrollX();
    if (j->live) {
        ImGui::SetCursorPosX(right - stopW - (j->solverRunning ? saveW + fs * 0.4f : 0));
        if (j->solverRunning) {
            if (ImGui::Button("Save and stop", ImVec2(saveW, 0))) { stopKey_ = j->key; stopAsk_ = true; }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Asks the solver to write the current fields and stop (asks first)");
            ImGui::SameLine(0, fs * 0.4f);
        }
        if (redButton("Stop", ImVec2(stopW, 0))) { stopKey_ = j->key; stopAsk_ = true; }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Force-stop this run (asks first)");
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetStyle().WindowPadding.x);
    }
    ImGui::PushFont(theme::fontBold);
    ImGui::TextUnformatted(j->name.c_str());
    ImGui::PopFont();
    if (!j->stages.empty()) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 o = ImGui::GetCursorScreenPos();
        size_t n = j->stages.size();
        float bw = std::max(fs * 7.5f, (ImGui::GetContentRegionAvail().x - fs * 0.2f) / n);
        for (size_t i = 0; i < n; ++i) {
            const Stage& s = j->stages[i];
            ImU32 c = s.state == StageState::Done ? theme::kGood : s.state == StageState::Running ? theme::kAccent
                    : s.state == StageState::Failed ? theme::kBad : theme::kHeader;
            ImVec2 a(o.x + i * bw, o.y), b(o.x + (i + 1) * bw - fs * 0.3f, o.y + fs * 2.6f);
            dl->AddRectFilled(a, b, theme::kCard);
            dl->AddRectFilled(a, ImVec2(b.x, a.y + 3), c);
            if (s.state == StageState::Running) {
                float ph = (float)std::fmod(ImGui::GetTime(), 1.5) / 1.5f;
                dl->AddRectFilled(a, ImVec2(a.x + (b.x - a.x) * ph, a.y + 3), IM_COL32(255, 200, 150, 255));
            }
            ImGui::PushFont(theme::fontSmall);
            std::string t = s.title;
            while (t.size() > 3 && ImGui::CalcTextSize(t.c_str()).x > bw - fs * 0.8f) t = t.substr(0, t.size() - 4) + "..";
            dl->AddText(ImVec2(a.x + fs * 0.3f, a.y + fs * 0.35f), s.state == StageState::Pending ? theme::kTextDim : theme::kText, t.c_str());
            int64_t now = snap_ ? snap_->at : (int64_t)time(nullptr);
            std::string st = s.state == StageState::Done ? util::fmtDuration((double)std::max<int64_t>(0, s.t1 - s.t0))
                           : s.state == StageState::Running ? util::fmtDuration((double)std::max<int64_t>(0, now - s.t0))
                           : s.state == StageState::Failed ? "failed" : "";
            dl->AddText(ImVec2(a.x + fs * 0.3f, a.y + fs * 1.3f), c, st.c_str());
            ImGui::PopFont();
            if (ImGui::IsMouseHoveringRect(a, b) && ImGui::IsWindowHovered()) {
                ImGui::SetTooltip("%d. %s\n%s%s%s", (int)i + 1, s.title.c_str(), s.log.empty() ? "not started" : s.log.c_str(),
                                  s.t0 ? ("\nstarted " + fmtDate(s.t0)).c_str() : "", s.log.empty() ? "" : "\nclick: open the log");
                if (ImGui::IsMouseClicked(0) && !s.log.empty()) openPath(s.log, true);
            }
        }
        ImGui::Dummy(ImVec2(bw * n, fs * 2.8f));
    } else
        ImGui::TextDisabled("%s", j->state == JobState::Queued ? "Waiting in the queue: its stages appear when it starts." : "No stage logs in the case folder yet.");
    // status line
    std::string cur;
    for (auto& s : j->stages) if (s.state == StageState::Running) cur = s.title;
    ImGui::Text("%s   elapsed %s", cur.empty() ? stateName(j->state) : cur.c_str(), j->elapsed >= 0 ? util::fmtDuration(j->elapsed).c_str() : "-");
    double p = j->progress();
    if (j->live && p >= 0) {
        ImGui::SameLine();
        ImGui::ProgressBar((float)p, ImVec2(fs * 14, 0), fmt("%s %.5g / %.5g", j->iterBased ? "iter" : "t", j->t, j->tEnd).c_str());
        if (j->eta >= 0) { ImGui::SameLine(); ImGui::TextDisabled("about %s left%s", util::fmtDuration(j->eta).c_str(), j->stepOnlyEta ? " in this stage" : ""); }
        if (j->courantMax >= 0) { ImGui::SameLine(); ImGui::TextDisabled("Courant max %.2f", j->courantMax); }
    }
    if (!stopMsg_.empty() && (int64_t)time(nullptr) - stopMsgAt_ < 120) ImGui::TextColored(col4(theme::kWarn), "%s", stopMsg_.c_str());
    ImGui::End();
}

// ================================================================ Stop: always asks first
void MonitorApp::drawStopConfirm() {
    if (stopAsk_) { ImGui::OpenPopup("Stop this run?"); stopAsk_ = false; }
    float fs = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(fs * 34, 0), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Stop this run?", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) return;
    const Job* j = nullptr;
    if (snap_) for (auto& x : snap_->jobs) if (x.key == stopKey_) j = &x;
    if (!j || !j->live) {
        ImGui::TextDisabled("This run is no longer running.");
        if (ImGui::Button("Close")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    ImGui::PushTextWrapPos(fs * 32);
    ImGui::PushFont(theme::fontBold);
    ImGui::TextUnformatted(j->name.c_str());
    ImGui::PopFont();
    ImGui::TextDisabled("%s", j->caseDir.c_str());
    ImGui::Spacing();
    std::string what;
    for (auto& r : j->stopRoots) what += (what.empty() ? "" : ", ") + r.name;
    ImGui::TextWrapped("Force stop ends %s and its %d OpenFOAM process(es) (%s) at once. Results since the last written time step are lost.",
                       what.empty() ? "the run" : what.c_str(), (int)j->pids.size(), j->solver.c_str());
    if (j->solverRunning)
        ImGui::TextWrapped("Save and stop asks %s to write its fields at the end of the current time step and exit (system/controlDict: stopAt writeNow). It can take a minute.", j->solver.c_str());
    if (!j->source.empty())
        ImGui::TextColored(col4(theme::kWarn), "Started by %s: it sees the step end and moves on (a queue script starts its next task).", j->source.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Separator();
    auto act = [&](bool writeNow) {
        std::string msg;
        stopJob(*j, writeNow, msg);
        stopMsg_ = msg;
        stopMsgAt_ = (int64_t)time(nullptr);
        collector.refreshNow();
        ImGui::CloseCurrentPopup();
    };
    if (redButton("Force stop now", ImVec2(fs * 9, 0))) act(false);
    if (j->solverRunning) { ImGui::SameLine(); if (ImGui::Button("Save and stop", ImVec2(fs * 8, 0))) act(true); }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(fs * 6, 0))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

// ================================================================ LOADING: a small window with a turning ring, only at the very first start (later the list of the last time is there at once)
void MonitorApp::drawLoading() {
    loading_ = false;
    if (loadHidden_) return;
    LoadProgress lp = library.loadProgress();
    double now = ImGui::GetTime();
    bool done = lib_ && !lib_->cases.empty();   // the list is complete; sizes follow quietly in STORAGE
    if (done && loadDoneAt_ < 0 && !loadSeen_) { loadHidden_ = true; return; }   // nothing to wait for
    loadSeen_ = true;
    done |= lp.phase >= LoadProgress::Measuring;
    if (done && loadDoneAt_ < 0) loadDoneAt_ = now;
    if (done && now - loadDoneAt_ > 1.2) { loadHidden_ = true; return; }   // "all loaded" stays for a moment, then it closes by itself
    loading_ = true;
    float fs = ImGui::GetFontSize();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImVec2 size(std::min(fs * 30, vp->Size.x * 0.9f), fs * 12.6f);
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.55f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::kHeader);
    ImGui::PushStyleColor(ImGuiCol_Border, theme::kAccent);
    ImGui::Begin("##loading", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
                                           ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetWindowPos();
    loadRect_[0] = o.x; loadRect_[1] = o.y; loadRect_[2] = o.x + size.x; loadRect_[3] = o.y + size.y;
    // the ring: turns while the scan works, closes to a full green circle at the end
    ImVec2 c(o.x + fs * 4.2f, o.y + fs * 4.6f);
    float r = fs * 2.2f, th = fs * 0.256f;
    dl->AddCircle(c, r, theme::kGrey, 64, th);
    if (done) {
        dl->AddCircle(c, r, theme::kGood, 64, th);
    } else {
        float a0 = (float)std::fmod(now * 4.2, 6.283185307);
        dl->PathArcTo(c, r, a0, a0 + 1.7f, 32);
        dl->PathStroke(theme::kAccent, 0, th);
    }
    bool counted = !done && lp.total > 0;
    if (counted || done) {
        std::string pc = done ? std::string("100 %") : fmt("%d %%", (int)(100.0 * lp.done / lp.total));
        ImVec2 ts = ImGui::CalcTextSize(pc.c_str());
        dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), theme::kText, pc.c_str());
    }
    float x = fs * 8.2f, wrap = size.x - fs * 1.2f;
    ImGui::SetCursorPos(ImVec2(x, fs * 1.5f));
    ImGui::PushFont(theme::fontBig);
    ImGui::TextUnformatted(done ? "Your cases are loaded" : "Loading your cases...");
    ImGui::PopFont();
    ImGui::SetCursorPosX(x);
    ImGui::PushTextWrapPos(wrap);
    ImGui::TextUnformatted(done ? "Their sizes are measured in the background." : "The first look through your drives. The next start shows your cases at once.");
    ImGui::PopTextWrapPos();
    std::string step;
    if (done) step = fmt("%d cases in the library", lp.found);
    else if (lp.phase == LoadProgress::Reading) step = fmt("Step 2 of 2: reading the cases, %d of %d", lp.done, lp.total);
    else step = fmt("Step 1 of 2: searching the drives, %d cases so far", lp.found);
    ImGui::SetCursorPos(ImVec2(x, fs * 6.3f));
    ImGui::TextColored(col4(theme::kIcon), "%s", step.c_str());
    if (!done && !lp.current.empty()) {   // the folder being read, shortened in front so that its name stays visible
        ImGui::PushFont(theme::fontSmall);
        std::string p = lp.current;
        float room = wrap - x;
        bool cut = false;
        while (p.size() > 4 && ImGui::CalcTextSize((cut ? "..." + p : p).c_str()).x > room) {
            p.erase(0, 1);
            while (!p.empty() && ((unsigned char)p[0] & 0xC0) == 0x80) p.erase(0, 1);   // whole UTF-8 characters
            cut = true;
        }
        ImGui::SetCursorPosX(x);
        ImGui::TextDisabled("%s", (cut ? "..." + p : p).c_str());
        ImGui::PopFont();
    }
    if (!done) {
        const char* label = "Continue in background";
        float bw = ImGui::CalcTextSize(label).x + fs * 1.6f;
        ImGui::SetCursorPos(ImVec2(size.x - bw - fs * 1.2f, size.y - ImGui::GetFrameHeight() - fs * 0.9f));
        if (ImGui::Button(label, ImVec2(bw, 0))) { loadHidden_ = true; loading_ = false; }
    }
    ImGui::End();
}

// ================================================================ CASE LIBRARY: every case on the PC, and its data tree
void MonitorApp::dirTree(const std::string& path, int depth) {
    auto it = dirCache_.find(path);
    if (it == dirCache_.end()) {
        std::vector<DirEntry> v;
        listDir(util::widen(path), [&](const FastEntry& f) {
            std::string n = util::narrow(f.name);
            v.push_back({n, util::join(path, n), f.dir, f.dir ? 0 : f.size, 0});
            return v.size() < 2000;
        });
        std::sort(v.begin(), v.end(), [](const DirEntry& a, const DirEntry& b) {
            if (a.dir != b.dir) return a.dir;
            bool na = isNumberName(a.name), nb = isNumberName(b.name);
            if (na && nb) return atof(a.name.c_str()) < atof(b.name.c_str());
            if (na != nb) return nb;   // time steps after named folders
            return util::lower(a.name) < util::lower(b.name);
        });
        it = dirCache_.emplace(path, std::move(v)).first;
    }
    auto note = [](const DirEntry& e) -> const char* {
        std::string n = util::lower(e.name);
        if (!e.dir) return util::startsWith(n, "log") || util::endsWith(n, ".log") ? "log" : nullptr;
        if (n == "0" || n == "0.orig") return "initial conditions";
        if (isNumberName(n)) return "time step";
        if (util::startsWith(n, "processor")) return "parallel part";
        if (n == "postprocessing") return "results (forces, planes, ...)";
        if (n == "polymesh") return "mesh";
        if (n == "constant") return "mesh + properties";
        if (n == "system") return "settings";
        if (n == "logs") return "step logs";
        if (n == "vtk") return "VTK export";
        return nullptr;
    };
    float fs = ImGui::GetFontSize();
    for (auto& e : it->second) {
        ImGui::PushID(e.path.c_str());
        const char* nt = note(e);
        if (e.dir) {
            bool open = ImGui::TreeNodeEx("##d", ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth, "%s", e.name.c_str());
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) openPath(e.path);
            if (ImGui::BeginPopupContextItem()) {
                if (ImGui::MenuItem("Open folder")) openPath(e.path);
                if (ImGui::MenuItem("Show in Explorer")) showInExplorer(e.path);
                if (ImGui::MenuItem("Copy path")) ImGui::SetClipboardText(e.path.c_str());
                ImGui::EndPopup();
            }
            if (nt) { ImGui::SameLine(); ImGui::TextDisabled("%s", nt); }
            if (open) {
                if (depth < 8) dirTree(e.path, depth + 1);
                ImGui::TreePop();
            }
        } else {
            ImGui::TreeNodeEx("##f", ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth, "%s", e.name.c_str());
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s\n%s\ndouble-click: open", e.path.c_str(), fmtBytes(e.size).c_str());
                if (ImGui::IsMouseDoubleClicked(0)) {
                    std::string x = util::lower(fs::path(util::widen(e.name)).extension().string());
                    bool text = nt || x.empty() || x == ".dat" || x == ".txt" || x == ".csv" || x == ".xy" || x == ".json" || x == ".cfdcase";
                    openPath(e.path, text);
                }
            }
            if (ImGui::BeginPopupContextItem()) {
                if (ImGui::MenuItem("Open")) openPath(e.path);
                if (ImGui::MenuItem("Open in Notepad")) openPath(e.path, true);
                if (ImGui::MenuItem("Show in Explorer")) showInExplorer(e.path);
                if (ImGui::MenuItem("Copy path")) ImGui::SetClipboardText(e.path.c_str());
                ImGui::EndPopup();
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%s%s%s", fmtBytes(e.size).c_str(), nt ? "  " : "", nt ? nt : "");
        }
        ImGui::PopID();
    }
    if (it->second.empty()) ImGui::TextDisabled("(empty)");
    (void)fs;
}

// what the scan does now, in a few words (CASE LIBRARY and STORAGE)
std::string MonitorApp::scanText() {
    LoadProgress lp = library.loadProgress();
    switch (lp.phase) {
        case LoadProgress::Reading: return fmt("reading %d of %d", lp.done, lp.total);
        case LoadProgress::Measuring: return lp.total ? fmt("sizes %d of %d", lp.done, lp.total) : std::string("saving");
        case LoadProgress::Done: return "saving";
        default: return "searching for new cases";
    }
}

void MonitorApp::drawLibrary() {
    if (!showLibrary_) return;
    if (!beginPanel("CASE LIBRARY", &showLibrary_)) { ImGui::End(); return; }
    float fs = ImGui::GetFontSize();
    ImGui::SetNextItemWidth(std::max(fs * 6, ImGui::GetContentRegionAvail().x - fs * 5.6f));
    ImGui::InputTextWithHint("##lf", "search cases (name, folder, solver)", libFilter_, sizeof libFilter_);
    ImGui::SameLine();
    if (ImGui::Button("Rescan", ImVec2(fs * 5, 0))) { library.rescan(); dirCache_.clear(); }
    ImGui::Checkbox("Only cases with results", &onlyResults_);
    if (!lib_) { ImGui::TextDisabled("Searching for CFD cases..."); ImGui::End(); return; }
    if (lib_->scanning) { ImGui::SameLine(); ImGui::TextColored(col4(theme::kIcon), "%s", scanText().c_str()); }
    std::string flt = util::lower(libFilter_);
    std::vector<std::string> liveKeys;
    if (snap_) for (auto& j : snap_->jobs) if (j.live) liveKeys.push_back(util::lower(j.caseDir));
    // running / queued cases on top get their state colour
    auto stateOf = [&](const CaseInfo& c, ImU32& col, const char*& word) {
        std::string k = util::lower(c.path);
        col = !c.exists ? theme::kTextDim : c.failed ? theme::kBad : c.ended ? theme::kGood : theme::kTextDim;
        word = !c.exists ? "missing" : c.failed ? "failed" : c.ended ? "finished" : c.hasResults ? "stopped / partial" : "set up, no results";
        for (auto& j : liveKeys)
            if (j == k || util::startsWith(j, k + "\\")) { col = theme::kAccent; word = "running"; }
    };
    float summaryH = selectedCaseInfo() ? fs * summaryLines_ : 0;
    summaryH = std::min(summaryH, std::max(0.f, ImGui::GetContentRegionAvail().y - fs * 6));
    ImGui::BeginChild("##tree", ImVec2(0, std::max(fs * 6, ImGui::GetContentRegionAvail().y - summaryH)));
    // group by the folder the cases sit in
    std::vector<std::string> groups;
    std::map<std::string, std::vector<const CaseInfo*>> byGroup;
    int shown = 0;
    for (auto& c : lib_->cases) {
        if (onlyResults_ && !c.hasResults && c.exists) continue;
        if (!flt.empty() && util::lower(c.path + " " + c.app + " " + c.kind).find(flt) == std::string::npos) continue;
        std::string g = c.location;
        if (!byGroup.count(g)) groups.push_back(g);
        byGroup[g].push_back(&c);
        ++shown;
    }
    for (auto& g : groups) {
        ImGui::PushID(g.c_str());
        ImGui::SetNextItemOpen(true, ImGuiCond_Once);
        bool open = ImGui::TreeNodeEx("##g", ImGuiTreeNodeFlags_SpanAvailWidth, "%s", g.c_str());
        if (ImGui::BeginPopupContextItem()) {
            if (ImGui::MenuItem("Open folder")) openPath(g);
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%d", (int)byGroup[g].size());
        if (open) {
            for (const CaseInfo* c : byGroup[g]) {
                ImGui::PushID(c->path.c_str());
                ImU32 col;
                const char* word;
                stateOf(*c, col, word);
                bool sel = util::lower(c->path) == util::lower(selectedCase_);
                ImVec2 p = ImGui::GetCursorScreenPos();
                bool copen = ImGui::TreeNodeEx("##c", ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | (sel ? ImGuiTreeNodeFlags_Selected : 0),
                                               "    %s", c->name.c_str());
                if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
                    selectedCase_ = c->path;
                    if (snap_) for (auto& j : snap_->jobs) if (util::lower(j.caseDir) == util::lower(c->path)) { selected_ = j.key; selectedApp_ = 0; }
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\n%s, %s\n%s", c->path.c_str(), c->kind.c_str(), word, c->app.c_str());
                if (ImGui::BeginPopupContextItem()) {
                    if (ImGui::MenuItem("Open folder")) openPath(c->path);
                    if (ImGui::MenuItem("Show in Explorer")) showInExplorer(c->path);
                    if (ImGui::MenuItem("Open in ParaView", nullptr, false, c->exists)) openInParaView(c->path);
                    if (ImGui::MenuItem("Copy path")) ImGui::SetClipboardText(c->path.c_str());
                    ImGui::Separator();
                    if (ImGui::MenuItem("Forget (take off the list, files stay)")) library.forget(c->path);
                    ImGui::EndPopup();
                }
                ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + fs * 1.75f, p.y + fs * 0.62f), fs * 0.24f, col);
                if (c->bytes) {   // size at the right edge, when it fits next to the name
                    std::string b = fmtBytes(c->bytes);
                    float nameEnd = ImGui::GetItemRectMin().x - ImGui::GetWindowPos().x + ImGui::GetTreeNodeToLabelSpacing() + ImGui::CalcTextSize(("    " + c->name).c_str()).x;
                    float bx = ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(b.c_str()).x;
                    if (bx > nameEnd + fs * 0.6f) { ImGui::SameLine(bx); ImGui::TextDisabled("%s", b.c_str()); }
                }
                if (copen) {
                    if (c->exists) dirTree(c->path, 0);
                    else ImGui::TextDisabled("The folder is not there any more (moved or deleted).");
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    if (shown == 0) ImGui::TextDisabled(lib_->scanning ? "Searching..." : "No case found. Add a folder (toolbar LIBRARY +) or clear the search.");
    ImGui::EndChild();
    // summary of the selected case
    if (const CaseInfo* c = selectedCaseInfo()) {
        // the line between the list and the summary can be dragged
        ImVec2 lp = ImGui::GetCursorScreenPos();
        const float lw = ImGui::GetContentRegionAvail().x;
        ImGui::InvisibleButton("##sumline", ImVec2(std::max(1.f, lw), fs * 0.4f));
        const bool lh = ImGui::IsItemHovered() || ImGui::IsItemActive();
        if (lh) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        if (ImGui::IsItemActive() && ImGui::GetIO().MouseDelta.y != 0) { summaryLines_ = std::min(60.f, std::max(4.f, summaryLines_ - ImGui::GetIO().MouseDelta.y / fs)); ImGui::MarkIniSettingsDirty(); }
        ImGui::GetWindowDrawList()->AddLine(ImVec2(lp.x, lp.y + fs * 0.2f), ImVec2(lp.x + lw, lp.y + fs * 0.2f), lh ? theme::kAccent : theme::kHeader, lh ? 2.f : 1.f);
        ImGui::BeginChild("##sum", ImVec2(0, 0));
        ImGui::PushFont(theme::fontBold);
        ImGui::TextWrapped("%s", c->name.c_str());
        ImGui::PopFont();
        ImU32 col;
        const char* word;
        stateOf(*c, col, word);
        ImGui::TextColored(col4(col), "%s", word);
        ImGui::SameLine();
        ImGui::TextDisabled("%s%s%s", c->kind.c_str(), c->app.empty() ? "" : ", ", c->app.c_str());
        if (ImGui::BeginTable("##cs", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("k", ImGuiTableColumnFlags_WidthFixed, fs * 6);
            ImGui::TableSetupColumn("v", ImGuiTableColumnFlags_WidthStretch);
            auto row = [&](const char* k, const std::string& v) {
                if (v.empty()) return;
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", k);
                ImGui::TableNextColumn();
                ImGui::TextWrapped("%s", v.c_str());
            };
            row("Folder", c->path);
            row("Time steps", c->nTimes > 0 ? fmt("%d, latest %s%s", c->nTimes, c->latestTime.c_str(), c->endTime > 0 ? fmt(" (end %g)", c->endTime).c_str() : "") : "none written");
            row("Mesh", c->cells > 0 ? fmt("%.2fM cells", c->cells / 1e6) : "");
            row("Parallel", c->nProcs > 0 ? fmt("%d processor folders", c->nProcs) : "");
            std::string post;
            for (auto& p : c->post) post += (post.empty() ? "" : ", ") + p;
            row("Results", post);
            row("Logs", c->nLogs > 0 ? fmt("%d", c->nLogs) : "");
            row("Size", c->bytes ? fmtBytes(c->bytes) + fmt(" in %lld files", c->files) : "measuring...");
            row("Last change", fmtDate(c->modified));
            row("Listed since", fmtDate(c->firstSeen));
            ImGui::EndTable();
        }
        if (ImGui::Button("Open folder")) openPath(c->path);
        ImGui::SameLine();
        if (ImGui::Button("ParaView")) openInParaView(c->path);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Opens the case in ParaView (adds an empty case.foam file if there is none)");
        ImGui::SameLine();
        if (ImGui::Button("Last log") && !c->lastLog.empty()) openPath(c->lastLog, true);
        ImGui::SameLine();
        if (ImGui::Button("Copy path")) ImGui::SetClipboardText(c->path.c_str());
        ImGui::EndChild();
    }
    ImGui::End();
}

// ================================================================ STORAGE: disk space of every case
void MonitorApp::drawStorage() {
    if (!showStorage_) return;
    if (!beginPanel("STORAGE", &showStorage_)) { ImGui::End(); return; }
    float fs = ImGui::GetFontSize();
    if (!lib_) { ImGui::TextDisabled("Measuring the CFD cases..."); ImGui::End(); return; }
    uint64_t total = 0;
    int n = 0;
    std::map<char, uint64_t> perDrive;
    std::vector<const CaseInfo*> v;
    for (auto& c : lib_->cases) {
        if (!c.exists) continue;
        total += c.bytes;
        ++n;
        if (!c.path.empty()) perDrive[(char)toupper((unsigned char)c.path[0])] += c.bytes;
        v.push_back(&c);
    }
    std::sort(v.begin(), v.end(), [](const CaseInfo* a, const CaseInfo* b) { return a->bytes > b->bytes; });
    // cards: all cases, then one per drive (CFD data / used / size)
    static std::map<char, std::pair<uint64_t, uint64_t>> disk;   // free, total
    static double diskAt = -100;
    if (ImGui::GetTime() - diskAt > 10) {
        diskAt = ImGui::GetTime();
        for (auto& d : perDrive) {
            ULARGE_INTEGER fr{}, tot{};
            std::wstring root = std::wstring(1, (wchar_t)d.first) + L":\\";
            if (GetDiskFreeSpaceExW(root.c_str(), &fr, &tot, nullptr)) disk[d.first] = {fr.QuadPart, tot.QuadPart};
        }
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float cw = fs * 15, ch = fs * 4.3f;
    {
        ImVec2 p = ImGui::GetCursorScreenPos();
        dl->AddRectFilled(p, ImVec2(p.x + cw, p.y + ch), theme::kCard);
        dl->AddText(ImVec2(p.x + fs * 0.5f, p.y + fs * 0.3f), theme::kTextDim, "All CFD cases");
        ImGui::PushFont(theme::fontBig);
        dl->AddText(ImVec2(p.x + fs * 0.5f, p.y + fs * 1.15f), theme::kIcon, fmtBytes(total).c_str());
        ImGui::PopFont();
        ImGui::PushFont(theme::fontSmall);
        dl->AddText(ImVec2(p.x + fs * 0.5f, p.y + fs * 2.85f), theme::kTextDim, fmt("%d case folders%s", n, lib_->scanning ? (", " + scanText()).c_str() : "").c_str());
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(cw, ch));
    }
    for (auto& d : perDrive) {
        ImGui::SameLine(0, fs * 0.4f);
        if (ImGui::GetContentRegionAvail().x < cw) ImGui::NewLine();
        ImVec2 p = ImGui::GetCursorScreenPos();
        auto dk = disk[d.first];
        uint64_t used = dk.second - dk.first;
        dl->AddRectFilled(p, ImVec2(p.x + cw, p.y + ch), theme::kCard);
        dl->AddText(ImVec2(p.x + fs * 0.5f, p.y + fs * 0.3f), theme::kTextDim, fmt("Drive %c:", d.first).c_str());
        ImGui::PushFont(theme::fontBold);
        dl->AddText(ImVec2(p.x + fs * 0.5f, p.y + fs * 1.2f), theme::kStrong, fmt("%s CFD", fmtBytes(d.second).c_str()).c_str());
        ImGui::PopFont();
        float bx = p.x + fs * 0.5f, bw = cw - fs, by = p.y + fs * 2.45f;
        if (dk.second) {
            dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + fs * 0.5f), theme::kHeader);
            dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw * (float)used / dk.second, by + fs * 0.5f), theme::kTextDim);
            dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw * std::min(1.f, (float)d.second / dk.second), by + fs * 0.5f), theme::kAccent);
            ImGui::PushFont(theme::fontSmall);
            dl->AddText(ImVec2(bx, by + fs * 0.75f), theme::kTextDim, fmt("%s free of %s", fmtBytes(dk.first).c_str(), fmtBytes(dk.second).c_str()).c_str());
            ImGui::PopFont();
        }
        ImGui::Dummy(ImVec2(cw, ch));
    }
    ImGui::TextDisabled("Click a case to open its folder in Explorer (copy, move or delete there). The HUB itself never deletes anything.");
    // fixed-width columns + horizontal scroll: dragging one column edge changes only that column
    ImGuiTableFlags tf = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY |
                         ImGuiTableFlags_ScrollX | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_Reorderable | ImGuiTableFlags_Hideable;
    if (ImGui::BeginTable("##st", 6, tf)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("CASE", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoHide, fs * 16);
        ImGui::TableSetupColumn("SIZE", ImGuiTableColumnFlags_WidthFixed, fs * 12);
        ImGui::TableSetupColumn("FILES", ImGuiTableColumnFlags_WidthFixed, fs * 4.5f);
        ImGui::TableSetupColumn("TIME STEPS", ImGuiTableColumnFlags_WidthFixed, fs * 5.5f);
        ImGui::TableSetupColumn("LAST CHANGE", ImGuiTableColumnFlags_WidthFixed, fs * 8);
        ImGui::TableSetupColumn("FOLDER", ImGuiTableColumnFlags_WidthFixed, fs * 30);
        ImGui::PushFont(theme::fontSmall);
        ImGui::TableHeadersRow();
        ImGui::PopFont();
        uint64_t maxB = v.empty() ? 1 : std::max<uint64_t>(1, v.front()->bytes);
        std::string selKey = util::lower(selectedCase_);
        ImGuiListClipper clip;   // only the visible lines are drawn
        clip.Begin((int)v.size());
        while (clip.Step()) for (int row = clip.DisplayStart; row < clip.DisplayEnd; ++row) {
            const CaseInfo* c = v[row];
            ImGui::PushID(c->path.c_str());
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (ImGui::Selectable(c->name.c_str(), util::lower(c->path) == selKey, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) {
                selectedCase_ = c->path;
                openPath(c->path);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click: open %s in Explorer\nRight-click: more", c->path.c_str());
            if (ImGui::BeginPopupContextItem()) {
                if (ImGui::MenuItem("Open folder")) openPath(c->path);
                if (ImGui::MenuItem("Show in Explorer (select it)")) showInExplorer(c->path);
                if (ImGui::MenuItem("Copy path")) ImGui::SetClipboardText(c->path.c_str());
                ImGui::EndPopup();
            }
            ImGui::TableNextColumn();
            ImVec2 p = ImGui::GetCursorScreenPos();
            float w = ImGui::GetContentRegionAvail().x;
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + fs * 0.15f), ImVec2(p.x + w * (float)c->bytes / maxB, p.y + fs * 1.05f), theme::kActiveBg);
            ImGui::Text(" %s", c->bytes ? fmtBytes(c->bytes).c_str() : "...");
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", c->files >= 0 ? fmt("%lld", c->files).c_str() : "-");
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", c->nTimes > 0 ? fmt("%d", c->nTimes).c_str() : "-");
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", fmtDate(c->modified).c_str());
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", c->location.c_str());
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::End();
}
