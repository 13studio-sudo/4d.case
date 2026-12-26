// 4D CASE CFD - where OpenFOAM lives and how to call it (native Windows build, or WSL)
#pragma once
#include "Process.h"
#include <string>
#include <vector>

struct Engine {
    enum Kind { None = 0, Native, Wsl };
    Kind kind = None;
    std::string root;        // WM_PROJECT_DIR (native) or the bashrc path (WSL)
    std::string binDir;      // native: platforms\...\bin
    std::string version;     // v2606
    std::string wslDistro;
    std::string mpiexec;     // MS-MPI mpiexec.exe (native) - empty if MS-MPI is not installed
    bool mpiRuntime = false; // msmpi.dll present
    std::string status;      // readable description
    std::string mpiExtra;    // extra mpiexec arguments from the parallel plan (hosts, affinity ...)
    // GPU: the card (nvidia-smi) and whether this OpenFOAM has a GPU linear-solver library (petsc4Foam)
    std::string gpuName;
    int gpuMemMB = 0;
    bool gpuSolver = false;
    std::string gpuNote;     // why the GPU can or cannot be used
    void detectGpu();        // slow (runs nvidia-smi / wsl): call from a background thread

    bool ok() const { return kind != None; }
    bool canParallel() const { return kind == Wsl || (!mpiexec.empty() && mpiRuntime); }

    // Search the usual places (and `preferred` first). Returns true if an engine was found.
    bool detect(const std::string& preferred = "");
    // Native build ships libPstream for MS-MPI and a serial dummy: pick the one that will load.
    bool selectPstream(bool parallel, std::string& err);
    // Build a command line for an OpenFOAM utility. args without the -parallel flag.
    std::string command(const std::string& app, const std::string& args, const std::string& caseDir, int nProcs) const;
    EnvVars env() const;
    std::string describe() const;
};

std::vector<std::string> openFoamSearchRoots();
