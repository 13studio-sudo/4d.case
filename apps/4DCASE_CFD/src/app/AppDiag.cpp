// 4D CASE CFD - SYSTEM CHECK window at start: what the computer needs before it can run cases, with links and commands
#include "App.h"
#include "Icons.h"
#include "Theme.h"
#include "Util.h"
#include "../engine/Process.h"
#include "../gl/glload.h"
#include <windows.h>
#include <shellapi.h>
#include <thread>
#include <cfloat>

using util::fmt;
using util::join;

static const char* kOpenFoamPage = "https://sourceforge.net/projects/openfoam/files/v2606/";
static const char* kOpenFoamCmd =
    "curl.exe -L -o \"%USERPROFILE%\\Downloads\\OpenFOAM-v2606-windows-mingw.exe\" "
    "https://downloads.sourceforge.net/project/openfoam/v2606/OpenFOAM-v2606-windows-mingw.exe";
static const char* kMsmpiPage = "https://www.microsoft.com/en-us/download/details.aspx?id=105289";
static const char* kMsmpiCmd = "winget install --id Microsoft.msmpi -e";
static const char* kParaViewPage = "https://www.paraview.org/download/";
static const char* kParaViewCmd = "winget install --id Kitware.ParaView -e";

void App::runDiagnostics() {
    diag_.clear();
    engine_.detect(settings_.enginePath);
    // 1. graphics (we are running, so OpenGL 3.3 works)
    {
        const char* r = (const char*)glGetString(GL_RENDERER);
        const char* v = (const char*)glGetString(GL_VERSION);
        diag_.push_back({"Graphics (OpenGL 3.3)", 0, fmt("%s, OpenGL %s", r ? r : "?", v ? v : "?"), "", "", "", false});
    }
    // 2. memory and CPU
    {
        MEMORYSTATUSEX ms{sizeof(ms)};
        GlobalMemoryStatusEx(&ms);
        double gb = ms.ullTotalPhys / 1073741824.0;
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        int st = gb >= 32 ? 0 : gb >= 16 ? 1 : 2;
        diag_.push_back({"Memory and CPU", st,
                         fmt("%.0f GB RAM, %u logical processors. %s", gb, si.dwNumberOfProcessors,
                             gb >= 32 ? "Enough for the 15M-cell benchmark." : gb >= 16 ? "Enough for ~5M-cell meshes; the RL9-10 benchmark needs ~32 GB." : "Small meshes only."),
                         "", "", "", false});
    }
    // 3. OpenFOAM
    if (engine_.ok())
        diag_.push_back({"OpenFOAM (CFD engine)", 0, engine_.describe(), "", "", "", true});
    else
        diag_.push_back({"OpenFOAM (CFD engine)", 2,
                         "Not found. Install OpenFOAM v2606 for Windows (per user, no admin): download OpenFOAM-v2606-windows-mingw.exe, "
                         "run it, then press Check again. Another folder: Settings > General > Browse.",
                         kOpenFoamPage, "Download page", kOpenFoamCmd, true});
    // 4. Microsoft MPI (parallel runs)
    if (engine_.kind == Engine::Wsl) diag_.push_back({"Parallel runs (MPI)", 0, "OpenMPI inside WSL", "", "", "", false});
    else if (engine_.canParallel()) diag_.push_back({"Microsoft MPI (parallel runs)", 0, "MS-MPI runtime and " + engine_.mpiexec, "", "", "", false});
    else {
        std::string bundled;
        for (const std::string& r : openFoamSearchRoots()) {
            std::string p = join(util::parent(r), "inst\\thirdParty\\msmpisetup.exe");
            if (util::fileExists(p)) bundled = p;
        }
        diag_.push_back({"Microsoft MPI (parallel runs)", 1,
                         "Not installed: OpenFOAM runs on 1 CPU core (about 6x slower on an 8-core PC). Install MS-MPI 10 (admin), then Check again." +
                             (bundled.empty() ? std::string() : "\nThe OpenFOAM installer also ships it: " + bundled),
                         kMsmpiPage, "Download page", kMsmpiCmd, false});
    }
    // 5. runs folder
    {
        std::string rd = settings_.effectiveRunsDir();
        util::makeDirs(rd);
        std::string probe = join(rd, "write_test.tmp");
        bool w = util::writeText(probe, "ok");
        DeleteFileW(util::widen(probe).c_str());
        ULARGE_INTEGER freeB{};
        GetDiskFreeSpaceExW(util::widen(rd).c_str(), &freeB, nullptr, nullptr);
        double fgb = freeB.QuadPart / 1073741824.0;
        bool spaces = rd.find(' ') != std::string::npos;
        int st = !w ? 2 : (spaces || fgb < 20) ? 1 : 0;
        diag_.push_back({"Runs folder", st,
                         rd + fmt("\n%s, %.0f GB free%s", w ? "writable" : "NOT writable", fgb,
                                  spaces ? ". The path has spaces: OpenFOAM may fail (Settings > General)." : fgb < 20 ? ". Large runs need 20-200 GB." : ""),
                         "", "", "", true});
        if (!w) diag_.back().required = true;
    }
    // 5b. GPU computing (optional)
    {
        engine_.detectGpu();
        diag_.push_back({"GPU computing (optional)", engine_.gpuSolver ? 0 : 3, engine_.gpuNote,
                         "https://develop.openfoam.com/modules/external-solver", "petsc4Foam", "", false});
        diag_.back().hint = "OpenFOAM runs on CPUs. A GPU can take the pressure linear solver (petsc4Foam / AmgX / Ginkgo): "
                            "2-10x faster linear solves, about 1.1-2x on the whole run, mainly on data-center GPUs with fast double precision.";
    }
    // 6. ParaView (optional)
    {
        std::string exe;
        for (const char* base : {"C:\\Program Files", "C:\\Program Files (x86)"})
            for (const std::string& d : util::listDir(base, true, false))
                if (util::startsWith(util::lower(d), "paraview") && util::fileExists(join(join(join(base, d), "bin"), "paraview.exe")))
                    exe = join(join(join(base, d), "bin"), "paraview.exe");
        if (!exe.empty()) diag_.push_back({"ParaView (optional)", 0, exe, "", "", "", false});
        else diag_.push_back({"ParaView (optional)", 3, "Not installed. Only needed for File > Open in ParaView; 4D CASE CFD shows the results itself.",
                              kParaViewPage, "Download page", kParaViewCmd, false});
    }
    // 7. OpenFOAM really starts (serial, and parallel when MS-MPI is there): run in the background
    if (engine_.ok() && engine_.kind == Engine::Native) {
        diag_.push_back({"OpenFOAM test run", 4, "testing...", "", "", "", true});
        diagTestIndex_ = (int)diag_.size() - 1;
        diagTesting_ = true;
        Engine e = engine_;
        if (diagThread_ && diagThread_->joinable()) diagThread_->join();
        diagThread_ = std::make_unique<std::thread>([this, e]() mutable {
            std::string out, err, msg;
            bool par = e.canParallel();
            bool ok = e.selectPstream(par, err);
            int code1 = -1, code2 = 0;
            if (ok) {
                std::string cmd = e.command("simpleFoam", "-help", util::exeDir(), 1);
                Process p;
                std::string o;
                if (p.start(cmd, util::exeDir(), [&o](const std::string& l) { o += l + "\n"; }, err, e.env())) code1 = p.wait(20000);
                if (par) {
                    // a real 2-process run on a tiny cube (OpenFOAM's -help exits without MPI_Finalize, so it cannot be the test)
                    std::string tc = util::join(util::appDataDir(), "mpitest");
                    util::removeTree(tc);
                    std::string hdr = "FoamFile { version 2.0; format ascii; class dictionary; object %s; }\n";
                    util::writeText(util::join(tc, "system\\controlDict"), fmt(hdr.c_str(), "controlDict") +
                        "application checkMesh; startFrom startTime; startTime 0; stopAt endTime; endTime 1; deltaT 1; writeControl timeStep; writeInterval 1;\n");
                    util::writeText(util::join(tc, "system\\blockMeshDict"), fmt(hdr.c_str(), "blockMeshDict") +
                        "scale 1; vertices ((0 0 0)(1 0 0)(1 1 0)(0 1 0)(0 0 1)(1 0 1)(1 1 1)(0 1 1));\n"
                        "blocks (hex (0 1 2 3 4 5 6 7) (4 4 4) simpleGrading (1 1 1)); edges (); boundary (walls { type wall; faces ((0 3 2 1)(4 5 6 7)(0 4 7 3)(2 6 5 1)(1 5 4 0)(3 7 6 2)); }); \n");
                    util::writeText(util::join(tc, "system\\decomposeParDict"), fmt(hdr.c_str(), "decomposeParDict") + "numberOfSubdomains 2; method simple; coeffs { n (2 1 1); }\n");
                    util::writeText(util::join(tc, "system\\fvSchemes"), fmt(hdr.c_str(), "fvSchemes") + "ddtSchemes {} gradSchemes {} divSchemes {} laplacianSchemes {} interpolationSchemes {} snGradSchemes {}\n");
                    util::writeText(util::join(tc, "system\\fvSolution"), fmt(hdr.c_str(), "fvSolution"));
                    auto run = [&](const std::string& cmd) {
                        Process pp;
                        std::string o;
                        if (!pp.start(cmd, tc, [&o](const std::string& l) { o += l + "\n"; }, err, e.env())) return -1;
                        return pp.wait(60000);
                    };
                    code2 = run(e.command("blockMesh", "", tc, 1));
                    if (code2 == 0) code2 = run(e.command("decomposePar", "-force", tc, 1));
                    if (code2 == 0) code2 = run(e.command("checkMesh", "", tc, 2));
                    util::removeTree(tc);
                }
            }            if (!ok) msg = err;
            else if (code1 != 0) msg = fmt("simpleFoam did not start (exit %d). A DLL may be missing: reinstall OpenFOAM.", code1);
            else if (code2 != 0) msg = fmt("Serial OK, but the 2-process MPI test failed (exit %d). Reinstall MS-MPI, or run on 1 core.", code2);
            else msg = par ? "OpenFOAM runs, also in parallel (test mesh on 2 MPI processes)." : "OpenFOAM runs (1 core).";
            std::lock_guard<std::mutex> g(diagMx_);
            diagTestMsg_ = msg;
            diagTestStatus_ = code1 != 0 || !ok ? 2 : code2 != 0 ? 1 : 0;
            diagTesting_ = false;
        });
    }
    for (DiagItem& d : diag_) {
        if (d.name.rfind("Graphics", 0) == 0) d.hint = "4D CASE CFD draws with OpenGL 3.3. If this fails, update the graphics driver (NVIDIA / AMD / Intel website).";
        else if (d.name.rfind("Memory", 0) == 0) d.hint = "Meshing needs about 1.3 GB of RAM per million cells; the solver about 1 GB. The MESH tab shows the estimate before you run.";
        else if (d.name.rfind("OpenFOAM (CFD", 0) == 0) d.hint = "OpenFOAM does the meshing and the solving. Run the downloaded installer (no admin needed); it installs to %APPDATA%\\Keysight-OpenCFD\\OpenFOAM\\v2606, where 4D CASE CFD finds it. Installed elsewhere: Settings > General > Browse.";
        else if (d.name.rfind("Microsoft MPI", 0) == 0) d.hint = "MS-MPI lets OpenFOAM use every CPU core. It needs admin rights: open the terminal as administrator for the winget command, or run msmpisetup.exe. Then press Check again (no restart needed).";
        else if (d.name.rfind("Runs folder", 0) == 0) d.hint = "Every run is a folder of OpenFOAM files here. OpenFOAM does not accept spaces in paths. Large LES runs can take 50-200 GB. Change it in Settings > General.";
        else if (d.name.rfind("ParaView", 0) == 0) d.hint = "Not needed for 4D CASE CFD. Install it if you want ParaView's full post-processing: File > Open in ParaView opens the run (case.foam).";
        else if (d.name.rfind("OpenFOAM test", 0) == 0) d.hint = "Starts OpenFOAM for real: once on one core, then a tiny mesh on 2 MPI processes. A failure here usually means a missing DLL (reinstall OpenFOAM) or a broken MS-MPI install.";
    }
    diagRanAt_ = util::secondsSinceStart();
}

void App::drawDiagnostics() {
    if (!showDiag_ || showControl_) return;
    float fs = ImGui::GetFontSize();
    if (diagRanAt_ == 0) runDiagnostics();
    if (!diagTesting_ && diagTestIndex_ >= 0 && diagTestIndex_ < (int)diag_.size() && diag_[diagTestIndex_].status == 4) {
        std::lock_guard<std::mutex> g(diagMx_);
        diag_[diagTestIndex_].status = diagTestStatus_;
        diag_[diagTestIndex_].detail = diagTestMsg_;
        if (diagThread_ && diagThread_->joinable()) diagThread_->join();
    }
    ImGui::OpenPopup("SYSTEM CHECK");
    ImGui::SetNextWindowSize(ImVec2(fs * 46, 0), ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("SYSTEM CHECK", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoTitleBar)) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    drawIcon(dl, Icon::Logo, p0, fs * 2.2f, theme::kIcon, theme::kIcon);
    ImGui::SetCursorScreenPos(ImVec2(p0.x + fs * 3.0f, p0.y));
    ImGui::BeginGroup();
    ImGui::PushFont(theme::fontBig);
    ImGui::TextUnformatted("System check");
    ImGui::PopFont();
    ImGui::TextDisabled("4D CASE CFD %s checks what your computer needs before it can run cases.", CFD_VERSION);
    ImGui::EndGroup();
    ImGui::Spacing();
    // overall verdict
    bool testing = diagTesting_;
    int worstReq = 0, worst = 0;
    for (auto& d : diag_) {
        int s = d.status == 3 ? 0 : d.status == 4 ? 0 : d.status;
        worst = std::max(worst, s);
        if (d.required) worstReq = std::max(worstReq, s);
    }
    ImU32 vc = testing ? theme::kTextDim : worstReq >= 2 ? theme::kBad : worst >= 1 ? theme::kWarn : theme::kGood;
    const char* vt = testing ? "Checking..." : worstReq >= 2 ? "Action needed: install the items in red, then Check again"
                   : worst >= 1 ? "Ready (with notes): you can run cases" : "All set: ready to run CFD";
    ImVec2 vp = ImGui::GetCursorScreenPos();
    float vw = ImGui::GetContentRegionAvail().x;
    dl->AddRectFilled(vp, ImVec2(vp.x + vw, vp.y + fs * 2.2f), (vc & 0x00FFFFFF) | 0x33000000);
    dl->AddRect(vp, ImVec2(vp.x + vw, vp.y + fs * 2.2f), vc, 0, 0, 1.5f);
    dl->AddCircleFilled(ImVec2(vp.x + fs * 1.1f, vp.y + fs * 1.1f), fs * 0.45f, vc);
    if (!testing && worstReq < 2 && worst == 0) drawIcon(dl, Icon::Check, ImVec2(vp.x + fs * 0.7f, vp.y + fs * 0.7f), fs * 0.8f, IM_COL32(20, 20, 20, 255), 0);
    ImGui::PushFont(theme::fontBold);
    dl->AddText(ImVec2(vp.x + fs * 2.0f, vp.y + fs * 0.55f), vc, vt);
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(vw, fs * 2.4f));
    // checks, guide and tips scroll; the buttons below stay visible
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, std::max(fs * 10, ImGui::GetMainViewport()->Size.y * 0.92f - fs * 9)));
    ImGui::BeginChild("##diagbody", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY);
    // the checks
    for (size_t i = 0; i < diag_.size(); ++i) {
        DiagItem& d = diag_[i];
        ImGui::PushID((int)i);
        ImU32 c = d.status == 0 ? theme::kGood : d.status == 1 ? theme::kWarn : d.status == 2 ? theme::kBad : theme::kTextDim;
        ImVec2 p = ImGui::GetCursorScreenPos();
        dl->AddCircleFilled(ImVec2(p.x + fs * 0.5f, p.y + fs * 0.6f), fs * 0.3f, c);
        ImGui::Dummy(ImVec2(fs * 1.1f, fs));
        ImGui::SameLine();
        ImGui::BeginGroup();
        ImGui::PushFont(theme::fontBold);
        ImGui::TextUnformatted(d.name.c_str());
        ImGui::PopFont();
        ImGui::SameLine();
        const char* st = d.status == 0 ? "OK" : d.status == 1 ? "note" : d.status == 2 ? "missing" : d.status == 4 ? "testing" : "optional";
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c), "%s", st);
        if (!d.hint.empty()) {
            ImGui::SameLine();
            ImGui::TextDisabled("(?)");
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(fs * 26);
                ImGui::TextUnformatted(d.hint.c_str());
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        }
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + fs * 42);
        ImGui::TextUnformatted(d.detail.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        if (!d.link.empty() && ImGui::SmallButton(d.linkLabel.c_str())) ShellExecuteW(nullptr, L"open", util::widen(d.link).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (!d.cmd.empty()) {
            if (!d.link.empty()) ImGui::SameLine();
            if (ImGui::SmallButton("Copy command")) { ImGui::SetClipboardText(d.cmd.c_str()); log("Copied: " + d.cmd); }
            ImGui::PushFont(theme::fontMono);
            ImGui::PushStyleColor(ImGuiCol_FrameBg, theme::kInput);
            std::string cmd = d.cmd;
            ImGui::SetNextItemWidth(fs * 41);
            ImGui::InputText("##cmd", &cmd[0], cmd.size() + 1, ImGuiInputTextFlags_ReadOnly);
            ImGui::PopStyleColor();
            ImGui::PopFont();
        }
        ImGui::EndGroup();
        ImGui::Spacing();
        ImGui::PopID();
    }
    // ---- guide and tips
    ImGui::Separator();
    if (diagOpenGuide_) { ImGui::SetNextItemOpen(true); }
    else ImGui::SetNextItemOpen(worstReq >= 2 || worst >= 1, ImGuiCond_Appearing);
    if (ImGui::CollapsingHeader("GUIDE: set up a new PC")) {
        const char* steps[] = {
            "Install OpenFOAM v2606 for Windows: Download page (or Copy command and paste it in a terminal), then run OpenFOAM-v2606-windows-mingw.exe. No admin needed.",
            "Install Microsoft MPI so OpenFOAM uses all CPU cores: open Terminal as administrator and paste the winget command (or use the Download page).",
            "Press Check again. Every required line should be green and the top bar turns green: All set.",
            "Press Continue and pick a benchmark (LES_RL9-10_v100ms is the default) or a new wind tunnel case, then SOLVE > Run.",
            "Optional: install ParaView for its full post-processing (File > Open in ParaView)."};
        for (int i = 0; i < 5; ++i) {
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kIcon), "%d", i + 1);
            ImGui::SameLine();
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + fs * 42);
            ImGui::TextUnformatted(steps[i]);
            ImGui::PopTextWrapPos();
        }
    }
    if (diagOpenGuide_) ImGui::SetNextItemOpen(true);
    if (ImGui::CollapsingHeader("TIPS")) {
        const char* tips[] = {
            "Hover (?) next to a check to see why it matters and how to fix it.",
            "After a winget install, press Check again: 4D CASE CFD looks for the programs directly, no restart needed.",
            "Start with the simpleFoam tutorial benchmark (about 4 minutes on 8 cores) to see the whole workflow quickly.",
            "The RL9-10 benchmark meshes about 15 million cells: about 75 min of meshing and 20-30 GB of RAM before the solver starts.",
            "Close other heavy programs during long runs and set Windows power mode to Best performance.",
            "If an antivirus scans the runs folder, add it as an exclusion: OpenFOAM writes many files and can slow down a lot.",
            "Keep the runs folder path free of spaces (Settings > General). Results stay there; File > Open Results of a Run reopens them.",
            "File > System Check opens this window again at any time."};
        for (const char* t : tips) {
            ImGui::Bullet();
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + fs * 42);
            ImGui::TextUnformatted(t);
            ImGui::PopTextWrapPos();
        }
    }
    diagOpenGuide_ = false;
    ImGui::EndChild();
    ImGui::Separator();
    ImGui::Spacing();
    if (ImGui::Button("Check again", ImVec2(fs * 8, 0)) && !testing) runDiagnostics();
    ImGui::SameLine();
    if (ImGui::Button("Settings...", ImVec2(fs * 7, 0))) { showSettings_ = true; showDiag_ = false; ImGui::CloseCurrentPopup(); }
    ImGui::SameLine();
    ImGui::Checkbox("Show at start", &settings_.showDiag);
    bool ready = worstReq < 2;
    ImGui::SameLine(ImGui::GetContentRegionAvail().x - fs * 11 + ImGui::GetCursorPosX());
    ImGui::BeginDisabled(testing);
    ImGui::PushStyleColor(ImGuiCol_Button, ready ? theme::kActiveBg : theme::kHover);
    if (ImGui::Button(ready ? "Continue" : "Continue (view only)", ImVec2(fs * 11, 0))) {
        showDiag_ = false;
        settings_.save();
        ImGui::CloseCurrentPopup();
        if (!ready) log("OpenFOAM is not ready: cases can be set up and viewed, but not run. File > System Check.", 1);
    }
    ImGui::PopStyleColor();
    ImGui::EndDisabled();
    ImGui::EndPopup();
}
