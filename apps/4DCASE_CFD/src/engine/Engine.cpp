#include "ui3d/C4dFolder.h"
#include "Engine.h"
#include "../app/Util.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdlib>

using util::join;

static std::string envVar(const char* n) {
    wchar_t buf[4096];
    DWORD k = GetEnvironmentVariableW(util::widen(n).c_str(), buf, 4096);
    return (k > 0 && k < 4096) ? util::narrow(std::wstring(buf, k)) : std::string();
}

std::vector<std::string> openFoamSearchRoots() {
    std::vector<std::string> r;
    std::string ad = envVar("APPDATA"), la = envVar("LOCALAPPDATA"), pf = envVar("ProgramFiles");
    for (const char* vendor : {"Keysight-OpenCFD", "ESI-OpenCFD", "OpenCFD"})
        for (const std::string& base : {ad, la, pf}) {
            if (base.empty()) continue;
            std::string d = join(join(base, vendor), "OpenFOAM");
            for (const std::string& v : util::listDir(d, true, false)) r.push_back(join(d, v));
        }
    std::string exe = util::exeDir();
    r.push_back(join(exe, "openfoam"));
    r.push_back(join(util::parent(exe), "openfoam"));
    // a portable OpenFOAM next to a source checkout (<repo>\toolchain\openfoam\v2606, exe in build\ or dist\<name>\bin\)
    for (std::string up = exe; up.size() > 3; up = util::parent(up)) {
        std::string t = join(join(join(up, "toolchain"), "openfoam"), "v2606");
        if (util::dirExists(t)) { r.push_back(t); break; }
        if (util::parent(up) == up) break;
    }
    r.push_back("C:\\OpenFOAM");
    return r;
}

// Given an install root, find WM_PROJECT_DIR (folder with platforms/*/bin/simpleFoam.exe)
static bool findProjectDir(const std::string& base, std::string& project, std::string& bin, std::string& ver) {
    auto test = [&](const std::string& d) {
        std::string plat = join(d, "platforms");
        for (const std::string& p : util::listDir(plat, true, false)) {
            std::string b = join(join(plat, p), "bin");
            if (util::fileExists(join(b, "simpleFoam.exe"))) {
                project = d; bin = b;
                std::string f = util::filename(d);
                size_t k = f.find("-v");
                ver = k != std::string::npos ? f.substr(k + 1) : f;
                return true;
            }
        }
        return false;
    };
    if (test(base)) return true;
    std::string home = join(base, "msys64\\home\\ofuser\\OpenFOAM");
    for (const std::string& d : util::listDir(home, true, false))
        if (util::startsWith(d, "OpenFOAM-") && test(join(home, d))) return true;
    for (const std::string& d : util::listDir(base, true, false))
        if (util::startsWith(d, "OpenFOAM-") && test(join(base, d))) return true;
    return false;
}

static void detectMpi(Engine& e) {
    std::string sys = envVar("SystemRoot");
    e.mpiRuntime = util::fileExists(join(sys, "System32\\msmpi.dll"));
    std::string mb = envVar("MSMPI_BIN");
    std::vector<std::string> c;
    if (!mb.empty()) c.push_back(join(mb, "mpiexec.exe"));
    c.push_back("C:\\Program Files\\Microsoft MPI\\Bin\\mpiexec.exe");
    e.mpiexec.clear();
    for (auto& p : c)
        if (util::fileExists(p)) { e.mpiexec = p; break; }
}

bool Engine::detect(const std::string& preferred) {
    kind = None;
    std::vector<std::string> roots;
    if (!preferred.empty()) roots.push_back(preferred);
    for (auto& r : openFoamSearchRoots()) roots.push_back(r);
    for (const std::string& r : roots) {
        if (r.empty() || !util::dirExists(r)) continue;
        std::string p, b, v;
        if (findProjectDir(r, p, b, v)) {
            kind = Native; root = p; binDir = b; version = v;
            detectMpi(*this);
            status = describe();
            return true;
        }
    }
    // WSL: a distro with /usr/lib/openfoam/openfoam*/etc/bashrc (openfoam.com Ubuntu packages)
    std::string sys = envVar("SystemRoot");
    std::string wsl = join(sys, "System32\\wsl.exe");
    if (util::fileExists(wsl)) {
        std::string out;
        int code = runCapture("\"" + wsl + "\" -e sh -c \"ls -d /usr/lib/openfoam/openfoam*/etc/bashrc 2>/dev/null | tail -n 1\"", "", out, 15000);
        out = util::trim(util::replaceAll(out, std::string(1, '\0'), ""));
        if (code == 0 && util::endsWith(out, "/etc/bashrc")) {
            kind = Wsl; root = out; version = util::filename(util::parent(util::parent(out)));
            status = describe();
            return true;
        }
    }
    status = "OpenFOAM not found. Install OpenFOAM v2606 for Windows (openfoam.com) or set its folder in Settings > General.";
    return false;
}

bool Engine::selectPstream(bool parallel, std::string& err) {
    if (kind != Native) return true;
    std::string target = join(binDir, "libPstream.dll");
    std::string src = join(binDir, parallel ? "libPstream.dll-msmpi" : "libPstream.dll-dummy");
    if (!util::fileExists(src)) return true;  // other layout: leave alone
    if (parallel && !canParallel()) { err = "Parallel runs need Microsoft MPI (msmpisetup.exe, admin). Running on 1 core instead is possible."; return false; }
    if (util::fileSize(src) == util::fileSize(target)) {
        std::string a = util::readText(src), b = util::readText(target);
        if (a == b) return true;
    }
    c4dfolder::Person own;      // a file of the OpenFOAM installation itself, not of a project: one core or several
    if (!util::copyFile(src, target)) { err = "Cannot switch libPstream.dll (is another OpenFOAM program still running?)"; return false; }
    return true;
}

EnvVars Engine::env() const {
    EnvVars e;
    if (kind != Native) return e;
    e.push_back({"WM_PROJECT_DIR", root});
    e.push_back({"WM_PROJECT", "OpenFOAM"});
    e.push_back({"WM_PROJECT_VERSION", version});
    e.push_back({"FOAM_SIGFPE", "1"});
    e.push_back({"HOME", util::parent(root)});
    std::string tp = join(util::parent(root), "ThirdParty-" + version);
    std::string path = binDir;
    if (util::dirExists(tp)) path += ";" + join(tp, "platforms\\win64MingwDPInt32Opt\\lib");
    if (!mpiexec.empty()) path += ";" + util::parent(mpiexec);
    e.push_back({"PATH", path});
    return e;
}

std::string Engine::command(const std::string& app, const std::string& args, const std::string& caseDir, int nProcs) const {
    bool par = nProcs > 1;
    if (kind == Native) {
        std::string exe = "\"" + join(binDir, app + ".exe") + "\"";
        std::string a = args.empty() ? "" : " " + args;
        if (par) return "\"" + mpiexec + "\" " + (mpiExtra.empty() ? "" : mpiExtra + " ") + "-n " + std::to_string(nProcs) + " " + exe + " -parallel" + a;
        return exe + a;
    }
    if (kind == Wsl) {
        std::string inner = "source " + root + " && cd '" + util::toWslPath(caseDir) + "' && ";
        if (par) inner += "mpirun " + (mpiExtra.empty() ? "" : mpiExtra + " ") + "-np " + std::to_string(nProcs) + " " + app + " -parallel";
        else inner += app;
        if (!args.empty()) inner += " " + args;
        return "wsl.exe -e bash -lc \"" + util::replaceAll(inner, "\"", "\\\"") + "\"";
    }
    return app;
}

std::string Engine::describe() const {
    if (kind == Native)
        return "OpenFOAM " + version + " (Windows native) at " + root +
               (canParallel() ? " | parallel: MS-MPI" : " | parallel: off (install Microsoft MPI to use all cores)");
    if (kind == Wsl) return "OpenFOAM " + version + " in WSL (" + root + ")";
    return "OpenFOAM not found";
}

// GPU computing. OpenFOAM's solvers run on CPUs; what can move to an NVIDIA GPU today is the linear solver for the
// pressure equation, through petsc4Foam (PETSc built with CUDA, matrices aijcusparse) or the Ginkgo / AmgX layers.
// Those are Linux libraries: on Windows they need OpenFOAM in WSL2 with petsc4Foam. Reported gains: linear solver
// 2-10x, whole run about 1.1-2x; GeForce cards have slow double precision, so a CPU run is often as fast.
void Engine::detectGpu() {
    gpuName.clear();
    gpuMemMB = 0;
    gpuSolver = false;
    std::string out;
    if (runCapture("nvidia-smi --query-gpu=name,memory.total --format=csv,noheader,nounits", "", out, 8000) == 0) {
        std::string l = util::trim(util::split(out, '\n').empty() ? out : util::split(out, '\n')[0]);
        size_t k = l.rfind(',');
        if (k != std::string::npos) { gpuName = util::trim(l.substr(0, k)); gpuMemMB = atoi(l.c_str() + k + 1); }
    }
    if (kind == Wsl) {
        std::string o;
        runCapture("wsl.exe -e bash -lc \"source " + root + " >/dev/null 2>&1; ls $FOAM_LIBBIN/libpetscFoam.so $FOAM_SITE_LIBBIN/libpetscFoam.so $FOAM_USER_LIBBIN/libpetscFoam.so 2>/dev/null\"", "", o, 20000);
        gpuSolver = o.find("libpetscFoam") != std::string::npos;
    }
    if (gpuName.empty()) gpuNote = "No NVIDIA GPU found (nvidia-smi). Runs use the CPU.";
    else if (gpuSolver) gpuNote = gpuName + util::fmt(" (%d GB) with petsc4Foam in WSL: the pressure solver runs on the GPU.", gpuMemMB / 1024);
    else if (kind == Wsl) gpuNote = gpuName + " found, but this WSL OpenFOAM has no petsc4Foam (libpetscFoam.so). Build PETSc with CUDA and petsc4Foam, then Check again.";
    else gpuNote = gpuName + util::fmt(" (%d GB) found. The Windows OpenFOAM build has no GPU solver (PETSc / AmgX / Ginkgo are Linux libraries): "
                                 "use OpenFOAM in WSL2 with petsc4Foam built for CUDA. Until then runs use the CPU.", gpuMemMB / 1024);
}
