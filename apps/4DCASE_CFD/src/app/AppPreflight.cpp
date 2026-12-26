// 4D CASE CFD - before a run: enough free memory, no other OpenFOAM job competing for the cores.
// (A 15M-cell run crashed at checkMesh when two other 8-process jobs held the PC.) Runs can wait in a queue.
#include "App.h"
#include "Theme.h"
#include "Util.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <tlhelp32.h>
#include <map>
#include <nlohmann/json.hpp>

using util::fmt;

// OpenFOAM processes running on this computer, by name (solvers *Foam, meshing and pre/post utilities)
static int foamProcesses(std::string& names) {
    static const char* tools[] = {"snappyhexmesh.exe", "blockmesh.exe", "checkmesh.exe", "decomposepar.exe", "reconstructpar.exe",
                                  "reconstructparmesh.exe", "renumbermesh.exe", "postprocess.exe", "surfacefeatureextract.exe", "foamtovtk.exe"};
    std::map<std::string, int> found;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W pe{sizeof(pe)};
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
        std::string n = util::lower(util::narrow(pe.szExeFile));
        bool foam = n.size() > 8 && n.compare(n.size() - 8, 8, "foam.exe") == 0;
        for (const char* t : tools) foam |= n == t;
        if (foam) ++found[util::narrow(pe.szExeFile)];
    }
    CloseHandle(snap);
    int total = 0;
    names.clear();
    for (auto& f : found) { total += f.second; names += (names.empty() ? "" : ", ") + fmt("%s x%d", f.first.c_str(), f.second); }
    return total;
}

static std::string sanitizeQueueId(std::string s) {
    for (char& c : s) if (!isalnum((unsigned char)c)) c = '_';
    return s.empty() ? "case" : s;
}

static double freeRamGB() {
    MEMORYSTATUSEX ms{sizeof(ms)};
    GlobalMemoryStatusEx(&ms);
    return ms.ullAvailPhys / 1073741824.0;
}

// true: go ahead now. false: the dialog (GUI) or the queue (command line) takes over.
bool App::preflight(int fromStep, bool interactive) {
    std::string names;
    int others = foamProcesses(names);
    double need = fromStep == 0 ? model_.estimateMemoryGB() : model_.estimateMemoryGB() * 0.6;   // meshing needs the most
    double have = freeRamGB();
    bool lowRam = need > have * 0.9;
    if (others == 0 && !lowRam) return true;
    preflightFrom_ = fromStep;
    preflightNeed_ = need;
    preflightHave_ = have;
    preflightOthers_ = others;
    preflightNames_ = names;
    if (interactive) { showPreflight_ = true; return false; }
    queuedRun_ = fromStep;   // command line / automation: wait for the PC to be free
    queueJobId_.clear();
    writeQueueJob("queued");
    log(fmt("Run queued: %d other OpenFOAM process(es) running (%s), %.0f GB free of about %.0f GB needed. It starts when they finish.",
            others, names.c_str(), have, need), 1);
    return false;
}

// queued run: start when no other OpenFOAM job is running (checked every 5 s)
void App::queueTick() {
    bool running = pipeline_ && pipeline_->running();
    if (running && !queueJobRunning_) { queueJobRunning_ = true; if (queueJobId_.empty() || queuedRun_ < 0) writeQueueJob("running"); }
    if (!running && queueJobRunning_) {
        queueJobRunning_ = false;
        writeQueueJob(pipeline_ && pipeline_->finished() ? "done" : "cancelled");
        queueJobId_.clear();
    }
    if (queuedRun_ < 0 || running) return;
    double now = util::secondsSinceStart();
    if (now - queueCheckedAt_ < 5) return;
    queueCheckedAt_ = now;
    std::string names;
    if (foamProcesses(names) > 0) return;
    int from = queuedRun_;
    queuedRun_ = -1;
    log("The PC is free: the queued run starts.");
    runCase(from, true);
}

void App::drawPreflight() {
    if (!showPreflight_) return;
    float fs = ImGui::GetFontSize();
    ImGui::OpenPopup("Before the run");
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(fs * 32, 0), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Before the run", &showPreflight_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) return;
    ImGui::PushTextWrapPos(fs * 30);
    ImVec4 warn = ImGui::ColorConvertU32ToFloat4(theme::kWarn);
    if (preflightOthers_ > 0)
        ImGui::TextColored(warn, "%d other OpenFOAM process(es) are running on this computer: %s.", preflightOthers_, preflightNames_.c_str());
    if (preflightNeed_ > preflightHave_ * 0.9)
        ImGui::TextColored(warn, "This case needs about %.0f GB of memory; %.0f GB is free now.", preflightNeed_, preflightHave_);
    ImGui::TextWrapped("Running now shares the cores and memory: everything gets slower, and a large mesh can run out of memory and stop "
                       "(that is how a 15M-cell run failed at checkMesh). Waiting starts this run by itself when the other jobs end.");
    ImGui::PopTextWrapPos();
    ImGui::Separator();
    if (preflightOthers_ > 0 && ImGui::Button("Run when they finish", ImVec2(fs * 11, 0))) {
        queuedRun_ = preflightFrom_;
        queueJobId_.clear();
        writeQueueJob("queued");
        log("Run queued: it starts when the other OpenFOAM jobs finish.");
        showPreflight_ = false;
        ImGui::CloseCurrentPopup();
    }
    if (preflightOthers_ > 0) ImGui::SameLine();
    if (ImGui::Button("Run anyway", ImVec2(fs * 7, 0))) {
        showPreflight_ = false;
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        runCase(preflightFrom_, true);
        return;
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) { showPreflight_ = false; ImGui::CloseCurrentPopup(); }
    ImGui::EndPopup();
}

// status file for 4D CASE CFD Monitor (status only: the monitor never starts or stops anything)
void App::writeQueueJob(const std::string& state) {
    if (queueJobId_.empty()) queueJobId_ = "app_" + sanitizeQueueId(model_.name) + "_" + util::nowStamp();
    std::string dir = c4dfolder::ready() ? c4dfolder::in("4DCASE_CFD\\queue") : util::join(util::publicDir(), "4DCASE_CFD\\queue");   // the HUB reads both
    util::makeDirs(dir);
    std::string file = util::join(dir, queueJobId_ + ".json");
    nlohmann::json j;
    std::string old = util::readText(file);
    if (!old.empty()) { try { j = nlohmann::json::parse(old); } catch (...) {} }
    SYSTEMTIME st; GetLocalTime(&st);   // the monitor reads "yyyy-MM-dd HH:mm:ss"
    std::string now = fmt("%04d-%02d-%02d %02d:%02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    j["id"] = queueJobId_;
    j["name"] = model_.name + " (4D CASE CFD)";
    j["case"] = runDir_.empty() ? settings_.effectiveRunsDir() : runDir_;
    j["solver"] = model_.solver.runLes ? "simpleFoam + pisoFoam" : "simpleFoam";
    j["cores"] = engine_.canParallel() ? model_.solver.nProcs : 1;
    j["plan"] = "4D CASE CFD";
    j["order"] = 0;
    j["est_hours"] = model_.estimateHours(model_.solver.runLes, engine_.canParallel() ? model_.solver.nProcs : 1);
    j["state"] = state;
    if (!j.contains("submitted")) j["submitted"] = now;
    if (state == "running") j["started"] = now;
    if (state == "done" || state == "failed" || state == "cancelled") j["finished"] = now;
    util::writeText(file, j.dump(2));
}
