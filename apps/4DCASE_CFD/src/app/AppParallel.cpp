// 4D CASE CFD - PARALLEL COMPUTING panel: how a run is split over CPU cores / cluster nodes
#include "App.h"
#include "Theme.h"
#include "Util.h"
#include <thread>

using util::fmt;

// split n into nx * ny * nz, longest direction (x, the flow) first
static void autoSplit(int n, int out[3]) {
    out[0] = n; out[1] = 1; out[2] = 1;
    int best = n;
    for (int x = 1; x <= n; ++x) {
        if (n % x) continue;
        for (int y = 1; y <= n / x; ++y) {
            if ((n / x) % y) continue;
            int z = n / x / y;
            if (x < y || y < z) continue;           // keep x >= y >= z
            int spread = x - z;
            if (spread < best) { best = spread; out[0] = x; out[1] = y; out[2] = z; }
        }
    }
}

void App::drawParallelPanel() {
    static bool wasOpen = false;
    if (!showParallel_) { wasOpen = false; return; }
    float fs = ImGui::GetFontSize();
    if (!wasOpen) ImGui::SetNextWindowFocus();   // in front of the floating STATUS panel
    wasOpen = true;
    ImGui::SetNextWindowSize(ImVec2(fs * 34, 0), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("PARALLEL COMPUTING", &showParallel_, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }
    SolverSettings& s = model_.solver;
    unsigned hw = std::thread::hardware_concurrency();
    int phys = hw >= 4 ? (int)hw / 2 : (int)std::max(1u, hw);
    bool changed = false;
    // ---- presets
    const char* presets[] = {"Case / tutorial settings", "All cores of this computer", "Half the cores (keep the computer responsive)", "One core (no MPI)", "MS-MPI cluster (hosts below)"};
    ImGui::SetNextItemWidth(fs * 20);
    if (ImGui::Combo("Plan", &parallelPreset_, presets, 5)) {
        switch (parallelPreset_) {
            case 0: {  // re-read the case's own decomposeParDict
                if (!model_.sourceCase.empty()) {
                    CaseModel tmp; ImportReport r; std::string e;
                    if (importFoamCase(model_.sourceCase, tmp, r, e)) {
                        s.nProcs = tmp.solver.nProcs; s.decompMethod = tmp.solver.decompMethod;
                        for (int k = 0; k < 3; ++k) s.decompN[k] = tmp.solver.decompN[k];
                        s.decompOrder = tmp.solver.decompOrder;
                    }
                } else { s.nProcs = settings_.nProcs; s.decompMethod = 0; }
                s.hosts.clear();
                break;
            }
            case 1: s.nProcs = phys; s.decompMethod = 0; s.hosts.clear(); break;
            case 2: s.nProcs = std::max(1, phys / 2); s.decompMethod = 0; s.hosts.clear(); break;
            case 3: s.nProcs = 1; s.hosts.clear(); break;
            case 4: if (s.hosts.empty()) s.hosts = fmt("localhost:%d", phys); break;
        }
        autoSplit(s.nProcs, s.decompN);
        changed = true;
    }
    ImGui::Separator();
    // ---- decomposition
    ImGui::TextDisabled("DECOMPOSITION (system/decomposeParDict)");
    int n = s.nProcs;
    ImGui::SetNextItemWidth(fs * 8);
    if (ImGui::DragInt("Processes (numberOfSubdomains)", &n, 0.1f, 1, 1024)) { s.nProcs = std::max(1, n); autoSplit(s.nProcs, s.decompN); changed = true; }
    if (s.nProcs > phys && s.hosts.empty())
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kWarn), "More processes than the %d cores of this computer: it runs, but slower than %d.", phys, phys);
    const char* methods[] = {"scotch (automatic, balanced)", "hierarchical (n x y z)", "simple (n x y z)"};
    ImGui::SetNextItemWidth(fs * 16);
    if (ImGui::Combo("Method", &s.decompMethod, methods, 3)) changed = true;
    if (s.decompMethod > 0) {
        ImGui::SetNextItemWidth(fs * 12);
        if (ImGui::DragInt3("n (x y z)", s.decompN, 0.05f, 1, 1024)) changed = true;
        int prod = s.decompN[0] * s.decompN[1] * s.decompN[2];
        ImGui::SameLine();
        if (ImGui::SmallButton("Auto")) { autoSplit(s.nProcs, s.decompN); changed = true; }
        if (prod != s.nProcs)
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kBad), "x * y * z = %d, but processes = %d (scotch is used until they match)", prod, s.nProcs);
        if (s.decompMethod == 1) {
            const char* orders[] = {"xyz", "xzy", "yxz", "yzx", "zxy", "zyx"};
            int oi = 0;
            for (int k = 0; k < 6; ++k) if (s.decompOrder == orders[k]) oi = k;
            ImGui::SetNextItemWidth(fs * 6);
            if (ImGui::Combo("Order", &oi, orders, 6)) { s.decompOrder = orders[oi]; changed = true; }
        }
    }
    ImGui::Separator();
    // ---- MPI launch
    ImGui::TextDisabled("MPI LAUNCH (%s)", engine_.kind == Engine::Wsl ? "mpirun in WSL" : "MS-MPI mpiexec");
    char hb[512];
    snprintf(hb, sizeof hb, "%s", s.hosts.c_str());
    ImGui::SetNextItemWidth(fs * 20);
    if (ImGui::InputTextWithHint("Hosts", "empty = this computer   e.g.  node1:8 node2:8", hb, sizeof hb)) { s.hosts = hb; changed = true; }
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Cluster run with MS-MPI: every node needs the same OpenFOAM folder and MS-MPI with the smpd service running\n"
                          "(smpd -d), and the run folder must be a shared path all nodes can open (e.g. \\\\server\\runs).\n"
                          "The total of the cores must equal the number of processes.");
    char ab[512];
    snprintf(ab, sizeof ab, "%s", s.mpiArgs.c_str());
    ImGui::SetNextItemWidth(fs * 20);
    if (ImGui::InputTextWithHint("Extra mpiexec arguments", "e.g. -affinity   -env MSMPI_DISABLE_SHM 1", ab, sizeof ab)) { s.mpiArgs = ab; changed = true; }
    if (ImGui::Checkbox("Normal priority (faster, the PC may feel slower)", &s.normalPriority)) changed = true;
    // hosts total
    int total = 0;
    std::vector<std::pair<std::string, int>> hostList;
    for (std::string t : util::split(util::replaceAll(s.hosts, ",", " "), ' ')) {
        t = util::trim(t);
        if (t.empty()) continue;
        size_t k = t.find(':');
        int c = k == std::string::npos ? 1 : std::max(1, atoi(t.c_str() + k + 1));
        hostList.push_back({t.substr(0, k), c});
        total += c;
    }
    if (total > 0 && total != s.nProcs)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kWarn), "The hosts provide %d cores for %d processes.", total, s.nProcs);
    ImGui::Separator();
    // ---- what will run
    ImGui::TextDisabled("COMMAND");
    Engine e = engine_;
    std::string extra;
    if (!hostList.empty()) {
        extra = "-hosts " + std::to_string(hostList.size());
        for (auto& h : hostList) extra += " " + h.first + " " + std::to_string(h.second);
    }
    if (!s.mpiArgs.empty()) extra += (extra.empty() ? "" : " ") + s.mpiArgs;
    e.mpiExtra = extra;
    std::string cmd = engine_.ok() ? e.command("simpleFoam", "", runDir_, (s.nProcs > 1 && engine_.canParallel()) ? s.nProcs : 1) : "(OpenFOAM not found)";
    ImGui::PushFont(theme::fontMono);
    ImGui::PushTextWrapPos(fs * 33);
    ImGui::TextUnformatted(cmd.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    if (!engine_.canParallel() && s.nProcs > 1) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kWarn), "MS-MPI is missing: runs use 1 core (File > System Check).");
    ImGui::TextDisabled("Estimated run time with this plan: %s", util::fmtDuration(model_.estimateHours(true, engine_.canParallel() ? s.nProcs : 1) * 3600).c_str());
    if (pipeline_ && pipeline_->running()) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kWarn), "Applies to the next run (a running case keeps its split).");
    if (changed) { parallelPreset_ = parallelPreset_ == 4 || !s.hosts.empty() ? 4 : parallelPreset_; markDirty(); }
    ImGui::End();
}
