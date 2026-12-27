#include "App.h"
#include "Icons.h"
#include "Theme.h"
#include "Util.h"
#include "../gl/glload.h"
#include <imgui_internal.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stb_image_write.h>
#include <cmath>
#include <fstream>

using util::fmt;
using util::join;

static std::string sampleDir(BenchId id) {
    std::string e = util::exeDir();
    std::string sub = std::string("samples\\") + benchFolder(id);
    for (std::string d : {join(e, sub), join(util::parent(e), sub), join(util::parent(util::parent(e)), sub)})
        if (util::dirExists(d)) return d;
    return {};
}

void App::log(const std::string& s, int level) {
    log_.push_back({util::clockTime(), s, level});
    static FILE* lf = nullptr;
    static bool opened = false;
    if (!opened) { opened = true; lf = _wfopen(util::widen(util::join(util::appDataDir(), "session.log")).c_str(), L"w"); }
    if (lf) { fprintf(lf, "%s %s%s\n", util::clockTime().c_str(), level == 2 ? "ERROR " : level == 1 ? "WARN " : "", s.c_str()); fflush(lf); }
    if (log_.size() > 2000) log_.pop_front();
    if (level == 2) lastError_ = s;
}

bool App::init(HWND__* hwnd, std::string& err) {
    hwnd_ = hwnd;
    c4dfolder::setApp("4DCASE_CFD", util::lower(util::filename(util::exeDir())) == "bin" ? util::parent(util::exeDir()) : util::exeDir());
    settings_.load();
    initSettingsUi();
    showStart_ = settings_.showStart;
    showDiag_ = settings_.showDiag;
    cam_.ortho = !settings_.perspective;
    cmap_ = (ColorMap)settings_.colorMap;
    if (!renderer_.init(err)) return false;
    engine_.detect(settings_.enginePath);
    engine_.detectGpu();   // nvidia-smi (and the WSL library check when OpenFOAM runs in WSL)
    const bool person = shotPath.empty() && stressFrames <= 0 && !offscreen;   // not a headless picture, test or film copy
    if (offscreen || wcsstr(GetCommandLineW(), L"--api")) startApi();
    else if (person && c4dui::control().wanted()) showControl_ = true;          // manual, Claude or an open source model
    else if (person && c4dui::control().mcp()) startApi();
    log(engine_.status, engine_.ok() ? 0 : 1);
    if (engine_.ok() && engine_.kind == Engine::Native && !engine_.canParallel())
        log("Microsoft MPI is not installed: runs use 1 core. Settings > General explains how to enable all cores.", 1);
    surfViews_ = {{"vehicle", "Vehicle surface pressure (Cp)", false, "Cp"},
                  {"planeY", "Center plane (y = const)", true, "Ux"},
                  {"planeZ", "Horizontal plane (z = const)", false, "Ux"},
                  {"planeX", "Cross plane (x = const)", false, "Ux"},
                  {"isoQ", "Q-criterion iso-surface", false, "Ux"}};
    for (auto& v : surfViews_) v.cmap = cmap_;
    ws_ = startWs;
    if (startCase.empty() || startCase == "sample") loadSample(BenchId::RL9_10);
    else if (startCase == "tutorial-rans") loadSample(BenchId::TutorialSimple);
    else if (startCase == "tutorial-les") loadSample(BenchId::TutorialLes);
    else if (util::endsWith(util::lower(startCase), ".cfdcase")) { if (!openCaseFile(startCase)) loadSample(BenchId::RL9_10); }
    else if (!openFoamCaseDir(startCase, BenchId::None)) loadSample(BenchId::RL9_10);
    if (!shotPath.empty()) showStart_ = showDiag_ = false;
    return true;
}

void App::shutdown() {
    api_.stop();
    if (queuedRun_ >= 0 || queueJobRunning_) writeQueueJob("cancelled");   // the monitor must not show it waiting forever
    if (diagThread_ && diagThread_->joinable()) diagThread_->join();
    resampleJob_.kill();
    domainJob_.kill();   // stop background postProcess runs (their destructors join)
    streamJob_.kill();
    if (pipeline_ && pipeline_->running()) pipeline_->stop();
    pipeline_.reset();
    for (auto& g : partGpu_) g.release();
    for (auto& s : surfViews_) s.gpu.release();
    renderer_.shutdown();
    // only a copy the person used saves its view settings: a screenshot, the stress test (which cycles the colour
    // maps) or an offscreen film must not change the person's colour map (0.5.14; the regression run left Grayscale)
    if (shotPath.empty() && stressFrames <= 0 && !offscreen) {
        settings_.perspective = !cam_.ortho;
        settings_.colorMap = (int)cmap_;
        settings_.save();
    }
}

// ================================================================ actions
void App::loadSample(BenchId id) {
    std::string d = sampleDir(id);
    if (d.empty()) { log(std::string("The benchmark case (samples\\") + benchFolder(id) + ") is missing next to the program.", 2); newCase(); return; }
    openFoamCaseDir(d, id);
}

bool App::openFoamCaseDir(const std::string& dir, BenchId bench) {
    CaseModel m;
    ImportReport rep;
    std::string err;
    double t0 = util::secondsSinceStart();
    if (!importFoamCase(dir, m, rep, err)) { log("Open case failed: " + err, 2); return false; }
    model_ = std::move(m);
    undoClear();
    importRep_ = rep;
    if (bench != BenchId::None) {
        // The benchmark is the case itself: its mesh settings, models, numerics, time step and reference values.
        model_.name = std::string("Benchmark ") + benchFolder(bench);
        model_.bench.setFor(bench);
        model_.tier = Tier::Original;   // processes / decomposition: the case's own (PARALLEL panel to change)
        if (model_.solver.runLes) model_.solver.avgStart = std::min(model_.solver.endTime * 0.5, bench == BenchId::RL9_10 ? 0.3 : 0.2);
        log(std::string("Benchmark loaded: ") + benchTitle(bench) + fmt(". Runs the case files as they are (Aref %.3f m2, %s%s).",
            model_.ref.Aref, rasName(model_.solver.ras), model_.solver.runLes ? (std::string(" then ") + lesName(model_.solver.les)).c_str() : ""));    } else {
        model_.solver.nProcs = settings_.nProcs;
        log("Opened OpenFOAM case " + dir);
    }
    for (auto& n : rep.notes) log("Note: " + n, 1);
    log(fmt("Geometry: %zu triangles in %zu parts (%.2fs)", model_.parts.empty() ? 0 : model_.parts[0].mesh->triCount(), model_.parts.size(),
            util::secondsSinceStart() - t0));
    model_.dirty = false;
    geomDirty_ = true;
    runDir_.clear();
    results_ = CaseResults();
    summary_ = CoeffSummary();
    for (auto& s : surfViews_) { s.gpu.release(); s.dirty = true; }
    sel_ = Selection();
    fitView();
    return true;
}

bool App::openCaseFile(const std::string& path) {
    CaseModel m;
    std::string err;
    std::vector<std::string> moved;
    if (!util::fileExists(path)) err = "the file does not exist";
    if (!err.empty() || !m.fromJson(util::readText(path), err) || !loadPartMeshes(m, err, util::parent(path), &moved)) {
        log("Open failed: " + path + ": " + err, 2);
        if (shotPath.empty() && stressFrames <= 0) { openFault_ = path + "\n\n" + (char)std::toupper((unsigned char)err[0]) + err.substr(1); showStart_ = false; }
        return false;
    }
    for (auto& s : moved) log(s, 1);
    m.filePath = path;
    model_ = std::move(m);
    undoClear();
    model_.dirty = false;
    geomDirty_ = true;
    settings_.addRecent(path);
    // a run folder next to it?
    std::string rd = util::readText(path + ".run");
    runDir_ = util::trim(rd);
    if (!runDir_.empty() && !util::dirExists(runDir_)) {      // moved together with the case
        std::string beside = util::join(util::parent(path), util::filename(runDir_));
        if (util::dirExists(beside)) runDir_ = beside;
    }
    results_ = CaseResults();
    if (!runDir_.empty() && util::dirExists(runDir_)) openResultsDir(runDir_);
    log("Opened " + path);
    fitView();
    return true;
}

static std::string saveDialog(HWND__* hwnd, const wchar_t* filter, const wchar_t* defExt, const std::string& initial) {
    wchar_t buf[MAX_PATH] = {0};
    std::wstring w = util::widen(c4dfolder::ready() ? c4dfolder::startName(util::filename(initial)) : initial);
    wcsncpy(buf, w.c_str(), MAX_PATH - 1);
    OPENFILENAMEW of{};
    of.lStructSize = sizeof(of);
    of.hwndOwner = (HWND)hwnd;
    of.lpstrFilter = filter;
    of.lpstrFile = buf;
    of.nMaxFile = MAX_PATH;
    of.lpstrDefExt = defExt;
    of.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&of) || !c4dfolder::picked(util::narrow(buf))) return {};
    return util::narrow(buf);
}
static std::string openDialog(HWND__* hwnd, const wchar_t* filter) {
    wchar_t buf[MAX_PATH] = {0};
    OPENFILENAMEW of{};
    of.lStructSize = sizeof(of);
    of.hwndOwner = (HWND)hwnd;
    of.lpstrFilter = filter;
    of.lpstrFile = buf;
    of.nMaxFile = MAX_PATH;
    of.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&of)) return {};
    return util::narrow(buf);
}
static std::string folderDialog(HWND__* hwnd, const wchar_t* title) {
    BROWSEINFOW bi{};
    bi.hwndOwner = (HWND)hwnd;
    bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return {};
    wchar_t path[MAX_PATH];
    std::string r;
    if (SHGetPathFromIDListW(pidl, path)) r = util::narrow(path);
    CoTaskMemFree(pidl);
    return r;
}

bool App::saveCase(bool saveAs) {
    std::string p = model_.filePath;
    if (saveAs || p.empty()) {
        p = saveDialog(hwnd_, L"4D CASE CFD case (*.cfdcase)\0*.cfdcase\0", L"cfdcase", join(util::documentsDir(), sanitizeName(model_.name) + ".cfdcase"));
        if (p.empty()) return false;
    }
    if (!c4dfolder::mayWrite(p)) { log(c4dfolder::refusal(p), 2); return false; }
    undoTick(true);   // the last edit is a step of its own; what saving itself changes is none
    // geometry sources must stay reachable: imported tunnels reference their files; copy those next to the case file
    for (Part& part : model_.parts) {
        if (util::fileExists(part.sourcePath)) continue;
        std::string obj = join(util::parent(p), sanitizeName(model_.name) + "_" + part.name + ".obj");
        try { saveObj(*part.mesh, obj, M4()); part.sourcePath = obj; } catch (std::exception& e) { log(e.what(), 2); }
    }
    if (!util::writeText(p, model_.toJson())) { log("Could not save " + p, 2); return false; }
    if (!runDir_.empty()) util::writeText(p + ".run", runDir_);
    model_.filePath = p;
    model_.dirty = false;
    undoCur_ = model_;
    undoJson_ = model_.toJson();
    settings_.addRecent(p);
    settingsSaveDue_ = true;
    log("Saved " + p);
    return true;
}

void App::newCase() {
    undoClear();
    model_ = CaseModel();
    model_.name = "New wind tunnel";
    model_.solver.nProcs = settings_.nProcs;
    model_.tier = Tier::Quick;
    importRep_ = ImportReport();
    runDir_.clear();
    results_ = CaseResults();
    summary_ = CoeffSummary();
    geomDirty_ = true;
    sel_ = Selection();
    for (auto& s : surfViews_) { s.gpu.release(); s.dirty = true; }
    log("New case: wind tunnel 35 x 10 x 15 m, paper boundary conditions (fixed inlet, 1 atm outlet, zero-gradient walls). Import a vehicle (STL / OBJ).");
    fitView();
}

void App::importGeometryDialog() {
    std::string p = openDialog(hwnd_, L"Vehicle geometry (*.stl;*.obj;*.stl.gz;*.obj.gz)\0*.stl;*.obj;*.gz\0All files\0*.*\0");
    if (p.empty()) return;
    importPath_ = p;
    // guess units from size
    try {
        TriMesh m = loadMesh(p);
        V3 s = m.bounds().size();
        float L = std::max({s.x, s.y, s.z});
        importUnits_ = L > 100 ? 1 : (L > 20 ? 2 : 0);
    } catch (...) {
        importUnits_ = 0;
    }
    showImport_ = true;
}

void App::importGeometry(const std::string& path, float unitScale) {
    std::string err;
    bool first = model_.parts.empty();
    double t0 = util::secondsSinceStart();
    if (!addGeometry(model_, path, unitScale, true, err)) { log("Import failed: " + err, 2); return; }
    Part& p = model_.parts.back();
    Box3 b = p.mesh->bounds(p.transform());
    log(fmt("Imported %s: %zu triangles, %zu regions, size %.2f x %.2f x %.2f m (%.1fs)", util::filename(path).c_str(), p.mesh->triCount(),
            p.mesh->regions.size(), b.size().x, b.size().y, b.size().z, util::secondsSinceStart() - t0));
    size_t open = p.mesh->openEdgeCount();
    if (open > 0) log(fmt("%s has %zu open edges. snappyHexMesh copes with small gaps, but a closed (watertight) surface meshes best.", p.name.c_str(), open), 1);
    if (b.size().x > 8 || b.size().z > 4) log("This vehicle is larger than a car or motorbike. Check the unit (m / mm).", 1);
    if (first) {
        computeFrontalArea();
        model_.ref.autoArea = true;
    }
    sel_ = {SelKind::Part, (int)model_.parts.size() - 1, -1};
    geomDirty_ = true;
    fitView();
}

void App::computeFrontalArea() {
    std::vector<const TriMesh*> ms;
    std::vector<M4> xs;
    for (auto& p : model_.parts) if (p.mesh && p.inForces) { ms.push_back(p.mesh.get()); xs.push_back(p.transform()); }
    if (ms.empty()) return;
    double h = 0, w = 0;
    double A = projectedArea(ms, xs, V3(1, 0, 0), 0.0025, &h, &w);
    model_.ref.Aref = std::round(A * 1000) / 1000;
    log(fmt("Frontal area %.3f m2 (width %.2f m, height %.2f m), used as reference area.", A, w, h));
    markDirty();
}

void App::fitBoxesToVehicle() {
    if (model_.parts.empty()) return;
    int keepLevelW = 4, keepLevelN = model_.mesh.nearLevel;
    for (auto& b : model_.boxes) { if (b.name == "nearBox") keepLevelN = b.level; else keepLevelW = b.level; }
    model_.defaultBoxesAroundGeometry();
    for (auto& b : model_.boxes) b.level = b.name == "nearBox" ? keepLevelN : keepLevelW;
    markDirty();
    log("Refinement regions fitted around the vehicle: a wake box (3 lengths behind) and a near-body box.");
}

void App::dropToGround(int i) {
    if (i < 0 || i >= (int)model_.parts.size()) return;
    Part& p = model_.parts[i];
    Box3 b = p.mesh->bounds(p.transform());
    p.translate.z -= b.lo.z - model_.domain.lo.z;
    markDirty();
}

void App::centerInTunnel(int i) {
    if (i < 0 || i >= (int)model_.parts.size()) return;
    Part& p = model_.parts[i];
    Box3 b = p.mesh->bounds(p.transform());
    p.translate.y -= b.center().y;
    p.translate.x -= b.lo.x;  // nose at x = 0 (the paper domain starts 12 m upstream)
    markDirty();
}


// README.txt in every case folder: every parameter of the case and where it comes from, and how to open the data
// (peer review in ParaView / Tecplot 360 / OpenFOAM itself).
static void writeCaseReadme(const std::string& dir, const CaseModel& m, const Engine& e, const std::string& origin) {
    const Flow& f = m.flow;
    Box3 g = m.geometryBounds();
    double L = g.valid() ? g.size().x : 0;
    auto groundText = [&]() -> std::string {
        switch (m.domain.ground) {
            case GroundBC::Moving: return fmt("U fixedValue (%g 0 0) (rolling road at the inlet speed); p zeroGradient; wall functions", f.U);
            case GroundBC::NoSlip: return "U noSlip (stationary floor); p zeroGradient; wall functions";
            case GroundBC::Slip: return "U slip; other fields zeroGradient";
            default: return "U slip (no flow through); other fields zeroGradient";
        }
    };
    auto sideText = [&](SideBC b) -> std::string {
        return b == SideBC::Symmetry ? "symmetryPlane" : "U slip (no flow through); other fields zeroGradient";
    };
    std::string t;
    t += "4D CASE CFD " CFD_VERSION " case: " + m.name + "\r\n";
    t += "Written " + util::nowStamp() + " with " + e.describe() + "\r\n";
    if (!origin.empty()) t += origin + "\r\n";
    t += "\r\n1. FLOW\r\n";
    t += fmt("  Incompressible Newtonian air: nu = %g m2/s; rho = %g kg/m3 (used only to report forces in N)\r\n", f.nu, f.rho);
    t += fmt("  Inlet velocity U = (%g 0 0) m/s. Vehicle length %.3f m: Re = U L / nu = %.3g\r\n", f.U, L, L > 0 ? f.U * L / f.nu : 0);
    t += fmt("  Inlet turbulence: intensity I = %g %%, length scale l = %g m\r\n", f.intensity * 100, f.lengthScale);
    t += fmt("    k = 1.5 (U I)^2 = %.6g m2/s2;  omega = sqrt(k) / (Cmu^0.25 l) = %.6g 1/s (Cmu = 0.09)\r\n", f.k(), f.omega());
    t += fmt("    eddy viscosity ratio nut / nu = k / (omega nu) = %.4g\r\n", f.k() / std::max(1e-30, f.omega()) / f.nu);
    t += fmt("    nuTilda = 3 nu = %.6g m2/s (Spalart-Allmaras free stream, Spalart and Rumsey 2007)\r\n", f.nuTilda());
    t += "\r\n2. DOMAIN AND BOUNDARY CONDITIONS (files in 0.orig)\r\n";
    t += fmt("  Tunnel x %g..%g, y %g..%g, z %g..%g m; blockMesh %d x %d x %d cells of %.4g m\r\n", m.domain.lo.x, m.domain.hi.x, m.domain.lo.y,
             m.domain.hi.y, m.domain.lo.z, m.domain.hi.z, m.domain.nx, m.domain.ny, m.domain.nz, m.domain.baseCell());
    t += fmt("  inlet       U fixedValue (%g 0 0); p zeroGradient; k, omega, nuTilda fixedValue (above); nut calculated\r\n", f.U);
    t += "  outlet      p fixedValue 0 (gauge, kinematic); U and turbulence inletOutlet\r\n";
    t += "  lowerWall   " + groundText() + "\r\n";
    t += "  upperWall   " + sideText(m.domain.top) + "\r\n";
    t += "  front/back  " + sideText(m.domain.sides) + "\r\n";
    t += "  vehicle     U noSlip; p zeroGradient; k kqRWallFunction; omega omegaWallFunction; nut nutUSpaldingWallFunction; nuTilda 0\r\n";
    for (const Part& p : m.parts)
        for (const Rotation& r : p.rotations)
            t += fmt("  %s_%s  U rotatingWallVelocity: origin (%g %g %g) m, axis (%g %g %g), omega %.6g rad/s\r\n", p.name.c_str(), r.region.c_str(),
                     r.origin.x, r.origin.y, r.origin.z, r.axis.x, r.axis.y, r.axis.z, r.omega);
    t += "\r\n3. MESH (system/blockMeshDict, system/snappyHexMeshDict)\r\n";
    for (const Part& p : m.parts)
        t += fmt("  %s: refinementSurfaces level (%d %d): cells %.4g .. %.4g m\r\n", p.name.c_str(), p.levelMin, p.levelMax,
                 m.domain.baseCell() / std::pow(2.0, p.levelMin), m.domain.baseCell() / std::pow(2.0, p.levelMax));
    for (const RefBox& b : m.boxes)
        t += fmt("  %s: level %d (%.4g m) in x %g..%g, y %g..%g, z %g..%g\r\n", b.name.c_str(), b.level, m.domain.baseCell() / std::pow(2.0, b.level),
                 b.lo.x, b.hi.x, b.lo.y, b.hi.y, b.lo.z, b.hi.z);
    t += fmt("  nCellsBetweenLevels %d; feature edge level %d; surface layers %s\r\n", m.mesh.nCellsBetweenLevels, m.mesh.featureLevel,
             m.mesh.layers ? (m.mesh.firstLayer > 0 ? fmt("%d (expansion %g, first layer %g m absolute)", m.mesh.nLayers, m.mesh.expansion, m.mesh.firstLayer) : fmt("%d (expansion %g, final layer %g relative)", m.mesh.nLayers, m.mesh.expansion, m.mesh.finalLayer)).c_str() : "off");
    if (m.mesh.layers && m.mesh.groundLayers) t += "  the same layers on the ground (lowerWall)\r\n";
    t += "  The cell count and quality are in logs/*checkMesh*.log\r\n";
    t += "\r\n4. SOLVERS (system/controlDict, fvSchemes, fvSolution; constant/turbulenceProperties)\r\n";
    t += fmt("  RANS: simpleFoam (SIMPLEC), %s, %d iterations, fields written every %d iterations\r\n", rasName(m.solver.ras), m.solver.steadyIters,
             steadyWriteEvery(m));
    t += std::string("        div(phi,U) ") + (m.solver.upwind ? "bounded Gauss upwind" : "bounded Gauss linearUpwindV grad(U)") + "; turbulence bounded Gauss upwind\r\n";
    if (m.solver.runLes) {
        t += fmt("  LES:  pisoFoam, %s, dt %g s, 0 .. %g s (%d steps), fields written every %d steps, averages from %g s\r\n", lesName(m.solver.les),
                 m.solver.dt, m.solver.endTime, (int)std::lround(m.solver.endTime / m.solver.dt), m.solver.writeEvery, m.solver.avgStart);
        t += "        backward in time; div(phi,U) Gauss LUST unlimitedGrad(U), gradients cellLimited; PISO 3 correctors, 1 non-orthogonal corrector\r\n";
        t += fmt("        start: the converged RANS fields; nuTilda = RANS nut (internal values, step lesPrep). Courant number U dt / dx_min = %.3g\r\n",
                 m.courant());
    }
    t += "\r\n5. FORCES AND POST-PROCESSING (system/functions, system/functionsLES)\r\n";
    t += fmt("  forceCoeffs: magUInf %g m/s, Aref %g m2 (frontal area), lRef %g m, CofR (%g %g %g), drag +x, lift +z\r\n", f.U, m.ref.Aref,
             m.ref.lRef, m.ref.CofR.x, m.ref.CofR.y, m.ref.CofR.z);
    t += fmt("  sampled surfaces (VTK): vehicle, planes y = %g, z = %g, x = %g, iso-surface Q = %g 1/s2; Cp = p / (0.5 U^2)\r\n", m.post.cutY,
             m.post.cutZ, m.post.cutX, m.post.qIso);
    t += "\r\n6. FOLDERS\r\n"
         "  system\\, constant\\       the case set-up (mesh, schemes, solver, turbulence, function objects)\r\n"
         "  0.orig\\                   initial and boundary conditions as written\r\n"
         "  processor*\\               the decomposed parallel run (mesh and time steps)\r\n"
         "  <time>\\                   reconstructed fields, readable without the processor folders\r\n"
         "  postProcessing\\           forces, coefficients (coefficient.dat), sampled surfaces (VTK), residuals\r\n"
         "  logs\\                     the log of every step\r\n"
         "  Allrun                    the same steps for OpenFOAM on Linux\r\n"
         "  4dcase_cfd.json           the 4D CASE CFD settings of this case\r\n"
         "\r\n7. OPEN IN\r\n"
         "  4D CASE CFD   File > Open Results of a Run (this folder)\r\n"
         "  ParaView      open case.foam (Case Type: Reconstructed; or Decomposed for the processor folders)\r\n"
         "  Tecplot 360   File > Load Data > OpenFOAM Data, choose this folder\r\n"
         "  OpenFOAM      run any utility here, e.g. postProcess -func 'mag(U)' -latestTime\r\n";
    util::writeText(join(dir, "README.txt"), t);
}

void App::runCase(int fromStep, bool checked) {
    if (pipeline_ && pipeline_->running()) { log("A run is already going.", 1); return; }
    if (!engine_.ok()) { log("OpenFOAM is not set up. Settings > General.", 2); showSettings_ = true; return; }
    std::string v = model_.validate();
    if (!v.empty()) { log(v, 2); return; }
    if (!checked && !preflight(fromStep, preflightInteractive_)) return;
    queuedRun_ = -1;
    if (model_.ref.autoArea) computeFrontalArea();
    std::string dir = runDir_;
    if (fromStep == 0 || dir.empty()) {
        std::string base = settings_.effectiveRunsDir();
        // case by case: runs\<case>\<case>_<date-time>\ (a complete OpenFOAM case per run)
        dir = join(join(base, sanitizeName(model_.name)), sanitizeName(model_.name) + "_" + util::nowStamp());
        if (!nextCaseDir_.empty()) { dir = nextCaseDir_; nextCaseDir_.clear(); }
        if (!mayWriteRun(dir)) return;
        if (dir.find(' ') != std::string::npos) log("The run folder path contains spaces; OpenFOAM may not accept it. Settings > General.", 1);
        WriteOptions wo;
        wo.nProcs = engine_.canParallel() ? model_.solver.nProcs : 1;
        std::string err;
        if (!writeFoamCase(model_, dir, wo, err)) { log("Could not write the case: " + err, 2); return; }
        log("Case written to " + dir);
        writeCaseReadme(dir, model_, engine_, "");
    } else {
        if (!mayWriteRun(dir)) return;
        // resume: refresh the settings that matter without touching the mesh
        WriteOptions wo; wo.nProcs = engine_.canParallel() ? model_.solver.nProcs : 1;
        std::string err;
        std::string tmp = dir + "_tmpwrite";
        if (writeFoamCase(model_, tmp, wo, err)) {
            for (const char* f : {"system\\controlDict", "system\\functions", "system\\functionsLES", "system\\fvSchemes", "system\\fvSolution"})
                util::copyFile(join(tmp, f), join(dir, f));
            util::copyTree(join(tmp, "lesFiles"), join(dir, "lesFiles"));
            util::removeTree(tmp);
            // going on inside the transient stage: its step "Switch to LES" does not run again, so its files are put in place here
            Pipeline p;
            p.plan(model_, engine_, dir);
            auto st = p.steps();
            for (int i = 0; i < (int)st.size(); ++i)
                if (st[i].id == "lesPrep" && fromStep > i)
                    for (const char* f : {"controlDict", "fvSchemes", "fvSolution"}) util::copyFile(join(join(dir, "lesFiles"), f), join(join(dir, "system"), f));
        }
    }
    // GPU: pressure solver through petsc4Foam when this OpenFOAM has it, else the CPU
    if (model_.solver.device == 1) {
        if (engine_.gpuSolver) { applyGpuSolver(dir); log("GPU: the pressure solver runs on " + engine_.gpuName + " (petsc4Foam)."); }
        else log("GPU selected, but " + (engine_.gpuNote.empty() ? std::string("no GPU solver was found") : engine_.gpuNote) + " This run uses the CPU.", 1);
    }
    runDir_ = dir;
    resetPostState();
    if (!model_.filePath.empty()) util::writeText(model_.filePath + ".run", runDir_);
    pipeline_ = std::make_unique<Pipeline>();
    pipeline_->plan(model_, engine_, dir);
    std::string err;
    if (!pipeline_->start(fromStep, err)) { log("Run failed to start: " + err, 2); return; }
    results_ = CaseResults();
    results_.caseDir = dir;
    summary_ = CoeffSummary();
    for (auto& s : surfViews_) { s.gpu.release(); s.dirty = true; }
    log(fmt("Run started on %d core(s): %s. Estimated %.1fM cells, about %s.", pipeline_->nProcs(), tierName(model_.tier), model_.estimateCells() / 1e6,
            util::fmtDuration(model_.estimateHours(true, pipeline_->nProcs()) * 3600).c_str()));
    ws_ = Workspace::Solve;
}

void App::resumeRun() {
    int from = 0;
    if (!pipeline_ || pipeline_->running() || pipeline_->finished() || runDir_.empty()) { log("There is no stopped run to go on with.", 1); return; }
    auto st = pipeline_->steps();
    for (size_t i = 0; i < st.size(); ++i) if (st[i].state != StepState::Done && st[i].state != StepState::Skipped) { from = (int)i; break; }
    runCase(from);
}

void App::runLesFromResults() {
    if (runDir_.empty() || !util::dirExists(runDir_)) { log("Open the results of a finished RANS run first (File > Open Results of a Run).", 2); return; }
    model_.solver.runLes = true;
    Pipeline p;
    p.plan(model_, engine_, runDir_);
    std::vector<Step> st = p.steps();
    int from = -1;
    for (size_t i = 0; i < st.size(); ++i) if (st[i].id == "lesPrep") from = (int)i;
    if (from < 0) { log("No LES step in the plan.", 2); return; }
    log(fmt("LES from the RANS result in %s: %s, dt %.0e s, %.3g s, Q iso %.0f, %d result frames.", runDir_.c_str(), lesName(model_.solver.les),
            model_.solver.dt, model_.solver.endTime, model_.post.qIso, model_.post.frames));
    runCase(from, true);
}

// A new case folder for the LES, like OpenFOAM's cloneParallelCase: the set-up, the mesh and the converged RANS time.
// The RANS case stays exactly as it was, so both remain complete cases of their own.
// with MCP a run folder outside the work folder can be read, but no job writes into it
bool App::mayWriteRun(const std::string& dir) {
    if (c4dfolder::mayWrite(dir)) return true;
    static std::string said;
    if (said != dir) { said = dir; log(c4dfolder::refusal(dir), 2); }
    return false;
}
bool App::cloneRunForLes(const std::string& dst) {
    const std::string src = runDir_;
    if (src.empty() || !util::dirExists(src)) { log("Open the results of a finished RANS case first.", 2); return false; }
    if (!mayWriteRun(dst)) return false;
    if (util::dirExists(dst)) { log("The LES case folder exists already: " + dst, 2); return false; }
    util::makeDirs(dst);
    bool ok = true;
    for (const char* d : {"system", "constant", "0.orig", "lesFiles"})
        if (util::dirExists(join(src, d))) ok &= util::copyTree(join(src, d), join(dst, d));
    if (util::fileExists(join(src, "case.foam"))) ok &= util::copyFile(join(src, "case.foam"), join(dst, "case.foam"));
    // 0.6.5: this run's own settings (time step, end time, averaging start, Q level), not the RANS case's
    ok &= util::writeText(join(dst, "4dcase_cfd.json"), model_.toJson());
    // 0.6.5: the sampled mesh cells, so the LES results can show the vehicle mesh too (same mesh)
    const std::string ms = join(join(src, "postProcessing"), "meshSlices");
    if (util::dirExists(ms)) { util::makeDirs(join(dst, "postProcessing")); ok &= util::copyTree(ms, join(join(dst, "postProcessing"), "meshSlices")); }
    std::vector<std::string> roots;
    for (const std::string& d : util::listDir(src, true, false))
        if (util::startsWith(d, "processor")) roots.push_back(d);
    if (roots.empty()) roots.push_back("");
    for (const std::string& r : roots) {
        std::string ps = r.empty() ? src : join(src, r), pd = r.empty() ? dst : join(dst, r);
        if (!r.empty()) ok &= util::copyTree(join(ps, "constant"), join(pd, "constant"));
        double best = -1;
        std::string bestDir;
        for (const std::string& t : util::listDir(ps, true, false)) {
            char* e;
            double v = strtod(t.c_str(), &e);
            if (*e == 0 && v > best) { best = v; bestDir = t; }
        }
        if (best <= 0) { log("No converged RANS time in " + ps, 2); return false; }
        ok &= util::copyTree(join(ps, bestDir), join(pd, bestDir));
        // nuTilda with its boundary conditions, from the RANS start directory (the DDES start takes its values from nut)
        std::string nt = join(join(ps, "0"), "nuTilda");
        if (util::fileExists(nt)) { util::makeDirs(join(pd, "0")); ok &= util::copyFile(nt, join(join(pd, "0"), "nuTilda")); }
    }
    // the LES stage by hand: the processor folders hold the converged RANS time (t = 0 of the LES once lesPrep ran)
    ok &= util::writeText(join(dst, "Allrun"),
        "#!/bin/sh\n# Written by 4D CASE CFD. The LES stage of a case cloned from a converged RANS case (README.txt).\n"
        "# 4D CASE CFD's step lesPrep has already put lesFiles/ in place, renamed the RANS time to 0 and set nuTilda = nut.\n"
        "cd ${0%/*} || exit 1\n. ${WM_PROJECT_DIR:?}/bin/tools/RunFunctions\n"
        "runParallel pisoFoam\nrunApplication reconstructParMesh -constant\nrunApplication reconstructPar\n");
    if (!ok) { log("Could not copy the RANS case to " + dst, 2); return false; }
    writeCaseReadme(dst, model_, engine_, "Started from the converged RANS case " + src + " (latest time), cloned " + util::nowStamp() + ".");
    runDir_ = dst;
    log("LES case cloned from " + src + " to " + dst);
    return true;
}

void App::stopRun() {
    if (pipeline_ && pipeline_->running()) {
        pipeline_->stop();
        log("Run stopped. Resume continues from the stopped step.", 1);
    }
}

void App::openResultsDir(const std::string& dir) {
    if (!util::dirExists(join(dir, "postProcessing"))) { log("No postProcessing folder in " + dir, 2); return; }
    runDir_ = dir;
    resetPostState();
    results_ = CaseResults();
    results_.caseDir = dir;
    results_.refresh(false);
    for (auto& s : surfViews_) { s.gpu.release(); s.dirty = true; }
    pendingSurfaceTime_ = "latest";
    // read the case settings the run was made with
    std::string js = util::readText(join(dir, "4dcase_cfd.json"));
    if (js.empty()) js = util::readText(join(dir, "3dcase_cfd.json"));   // runs of earlier versions
    if (!js.empty()) {
        CaseModel m;
        std::string err;
        if (m.fromJson(js, err) && loadPartMeshes(m, err)) { m.filePath = model_.filePath; model_ = std::move(m); undoClear(); geomDirty_ = true; }
    }
    summary_ = summarize(results_, model_.flow.rho, model_.flow.U, model_.ref.Aref, model_.solver.avgStart);
    log("Results loaded from " + dir);
    ws_ = Workspace::Results;
}

void App::exportCoefficientsCsv() {
    const Series& s = results_.coeffsLes.empty() ? results_.coeffs : results_.coeffsLes;
    if (s.empty()) { log("No coefficients to export yet.", 1); return; }
    std::string p = saveDialog(hwnd_, L"CSV (*.csv)\0*.csv\0", L"csv", join(util::documentsDir(), sanitizeName(model_.name) + "_coefficients.csv"));
    if (p.empty()) return;
    std::string t;
    for (size_t i = 0; i < s.cols.size(); ++i) t += (i ? "," : "") + s.cols[i];
    t += "\n";
    for (auto& r : s.rows) {
        for (size_t i = 0; i < r.size(); ++i) t += (i ? "," : "") + fmt("%.8g", r[i]);
        t += "\n";
    }
    util::writeText(p, t);
    log("Coefficients written to " + p);
}

void App::openFolder(const std::string& dir) {
    if (dir.empty()) return;
    ShellExecuteW(nullptr, L"open", util::widen(dir).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void App::openInParaView() {
    if (runDir_.empty()) { log("Run a case first.", 1); return; }
    std::string exe;
    for (const char* base : {"C:\\Program Files", "C:\\Program Files (x86)"})
        for (const std::string& d : util::listDir(base, true, false))
            if (util::startsWith(util::lower(d), "paraview") && util::fileExists(join(join(join(base, d), "bin"), "paraview.exe")))
                exe = join(join(join(base, d), "bin"), "paraview.exe");
    std::string foam = join(runDir_, "case.foam");
    if (exe.empty()) {
        log("ParaView is not installed (paraview.org). Open " + foam + " in ParaView and choose 'Decomposed Case' if the run was parallel.", 1);
        openFolder(runDir_);
        return;
    }
    ShellExecuteW(nullptr, L"open", util::widen(exe).c_str(), util::widen("\"" + foam + "\"").c_str(), util::widen(runDir_).c_str(), SW_SHOWNORMAL);
    log("Opening the case in ParaView (" + exe + ")");
}

void App::onDropFiles(const std::vector<std::string>& files) {
    for (const std::string& f : files) {
        std::string l = util::lower(f);
        if (util::endsWith(l, ".cfdcase")) openCaseFile(f);
        else if (util::dirExists(f)) {
            if (util::dirExists(join(f, "postProcessing"))) openResultsDir(f);
            else openFoamCaseDir(f, BenchId::None);
        } else if (util::endsWith(l, ".stl") || util::endsWith(l, ".obj") || util::endsWith(l, ".gz")) {
            importPath_ = f;
            try {
                TriMesh m = loadMesh(f);
                V3 s = m.bounds().size();
                float L = std::max({s.x, s.y, s.z});
                importUnits_ = L > 100 ? 1 : (L > 20 ? 2 : 0);
            } catch (...) { importUnits_ = 0; }
            showImport_ = true;
        }
    }
}

// ================================================================ frame
bool App::titleBarHit(float x, float y) const {
    if (y < 0 || y >= titleH_) return false;
    return x >= titleDragX0_ && x <= titleDragX1_;
}

void App::frame() {
    ++frameNo_;
    if (stressFrames > 0) stressStep();
    finishResample();
    finishStream();
    finishDomainJob();
    apiPump();
    ImGuiIO& io = ImGui::GetIO();
    // ---- poll the run
    if (pipeline_) {
        double now = util::secondsSinceStart();
        bool running = pipeline_->running();
        if (now - lastResultsPoll_ > (running ? 2.0 : 5.0) && !runDir_.empty()) {
            lastResultsPoll_ = now;
            results_.caseDir = runDir_;
            results_.refresh(false);
            summary_ = summarize(results_, model_.flow.rho, model_.flow.U, model_.ref.Aref, model_.solver.avgStart);
            auto times = results_.surfaceTimes();
            // follow the run, but leave the view alone while the person looks at an earlier step
            bool follow = !playing_ && (results_.surfaceTime.empty() || results_.surfaceTime == newestShown_);
            if (follow && !times.empty() && times.back() != results_.surfaceTime && !surfLoading_ && pendingSurfaceTime_.empty()) pendingSurfaceTime_ = times.back();
        }
        static bool wasRunning = false;
        if (wasRunning && !running) {
            if (pipeline_->finished()) {
                log("Run finished in " + util::fmtDuration(pipeline_->elapsed()) + ".");
                ws_ = Workspace::Results;
                pendingSurfaceTime_ = "latest";
                results_.refresh(false);
                summary_ = summarize(results_, model_.flow.rho, model_.flow.U, model_.ref.Aref, model_.solver.avgStart);
            } else {
                for (auto& s : pipeline_->steps())
                    if (s.state == StepState::Failed) log("Step '" + s.title + "' failed: " + s.error + " (log: " + s.logFile + ")", 2);
            }
        }
        wasRunning = running;
    }
    // ---- background surface loading
    if (surfLoading_ && surfLoad_.valid() && surfLoad_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        surfLoading_ = false;
        if (surfLoad_.get() && surfTmp_) {
            results_.surfaces = std::move(surfTmp_->surfaces);
            results_.surfaceTime = surfTmp_->surfaceTime;
            if (loadingNewest_) newestShown_ = results_.surfaceTime;
            surfTmp_.reset();
            applyMovedPlanes();
            for (auto& s : surfViews_) s.dirty = true;
            log("Result surfaces loaded (time " + results_.surfaceTime + ").");
        } else if (loadingNewest_ && pipeline_ && pipeline_->running() && pendingSurfaceTime_.empty()) pendingSurfaceTime_ = loadingTime_;   // not there yet: again
    }
    if (!pendingSurfaceTime_.empty() && !surfLoading_ && !results_.caseDir.empty()) {
        std::string t = pendingSurfaceTime_;
        pendingSurfaceTime_.clear();
        auto times = results_.surfaceTimes();
        if (t == "latest") t = times.empty() ? "" : times.back();
        if (!t.empty()) {
            surfLoading_ = true;
            loadingNewest_ = !times.empty() && t == times.back();
            std::string dir = results_.caseDir;
            surfTmp_ = std::make_shared<CaseResults>();
            surfTmp_->caseDir = dir;
            auto tmp = surfTmp_;
            loadingTime_ = t;
            bool fresh = loadingNewest_ && pipeline_ && pipeline_->running();   // the solver may still be writing it
            surfLoad_ = std::async(std::launch::async, [tmp, t, fresh]() { if (fresh) tmp->waitWritten(t); return tmp->loadSurfaceTime(t); });
        }
    }

    // ---- top bars (fixed) + dock space
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    buildTools();
    titleH_ = c4dui::titleHeight();
    float topH = titleH_ + c4dui::ribbonHeight();

    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(ImVec2(vp->Size.x, topH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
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
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::Begin("##dockhost", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
                                            ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar(2);
    ImGuiID dockId = ImGui::GetID("MainDock");
    if (firstLayout_ || layoutReset_) {
        firstLayout_ = false;
        if (ImGui::DockBuilderGetNode(dockId) == nullptr || layoutReset_) {
            layoutReset_ = false;
            ImGui::DockBuilderRemoveNode(dockId);
            ImGui::DockBuilderAddNode(dockId, ImGuiDockNodeFlags_DockSpace);
            ImGui::DockBuilderSetNodeSize(dockId, ImVec2(vp->Size.x, vp->Size.y - topH));
            // default layout: BROWSER (left), CASE SETUP / RESULTS / MESH QUALITY (right);
            // centre: Viewport, RUN PROCESS + TIME STEPS strip, then RESIDUALS | FORCE COEFFICIENTS | OPENFOAM LOG
            ImGuiID left, rest, right, center, bottom, strip, bRes, bMid, bLog;
            ImGui::DockBuilderSplitNode(dockId, ImGuiDir_Left, std::max(0.12f, std::min(0.24f, 190 * c4dui::look().scale() / vp->Size.x)), &left, &rest);
            ImGui::DockBuilderSplitNode(rest, ImGuiDir_Right, std::max(0.17f, std::min(0.36f, 310 * c4dui::look().scale() / vp->Size.x)), &right, &center);
            ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.28f, &bottom, &center);
            float fsz = ImGui::GetFontSize();
            ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.1f, &strip, &center);
            ImGui::DockBuilderSetNodeSize(strip, ImVec2(0, fsz * 5.6f));
            ImGui::DockBuilderSplitNode(bottom, ImGuiDir_Left, 0.29f, &bRes, &bottom);
            ImGui::DockBuilderSplitNode(bottom, ImGuiDir_Left, 0.38f, &bMid, &bLog);
            ImGui::DockBuilderDockWindow("BROWSER", left);
            ImGui::DockBuilderDockWindow("Viewport", center);
            ImGui::DockBuilderDockWindow("RUN PROCESS", strip);
            ImGui::DockBuilderDockWindow("TIME STEPS", strip);
            ImGui::DockBuilderDockWindow("RESIDUALS", bRes);
            ImGui::DockBuilderDockWindow("FORCE COEFFICIENTS", bMid);
            ImGui::DockBuilderDockWindow("OPENFOAM LOG", bLog);
            ImGui::DockBuilderDockWindow("CASE SETUP", right);
            ImGui::DockBuilderDockWindow("RESULTS", right);
            ImGui::DockBuilderDockWindow("MESH QUALITY", right);
            ImGui::DockBuilderFinish(dockId);
        }
    }
    ImGui::DockSpace(dockId, ImVec2(0, 0), ImGuiDockNodeFlags_None);
    ImGui::End();

    static int lastWs = -1;
    if (lastWs != (int)ws_ && frameNo_ > 2) {
        if (ws_ == Workspace::Results) ImGui::SetWindowFocus("RESULTS");
        else if (ws_ == Workspace::Mesh) ImGui::SetWindowFocus("MESH QUALITY");
        else if (lastWs == (int)Workspace::Results || lastWs < 0) ImGui::SetWindowFocus("CASE SETUP");
        lastWs = (int)ws_;
    }
    if (!focusPanel_.empty() && frameNo_ > 2) { ImGui::SetWindowFocus(focusPanel_.c_str()); if (--focusFrames_ <= 0) focusPanel_.clear(); }
    drawBrowser();
    drawProperties();
    drawResultsPanel();
    drawRunPanel();
    drawCoeffPanel();
    drawTimePanel();
    playbackTick();
    drawResidualPanel();
    drawPresetDialog();
    drawParallelPanel();
    drawStreamPanel();
    drawMcpPanel();
    drawMeshPanel();
    drawLogPanel();
    drawViewport();
    drawStatusPanel();
    drawDiagnostics();
    drawStartWindow();
    drawSettingsWindow();
    drawImportDialog();
    drawAboutWindow();
    drawControlWindow();
    drawOpenFault();
    drawQuitDialog();
    drawNewCaseDialog();
    c4dui::searchPopup(&searchOpen_, tools_);
    drawRunChoice();
    drawPreflight();
    queueTick();

    // keyboard shortcuts: SETTINGS > Keyboard
    if (!io.WantTextInput && !c4dui::capturing() && !searchOpen_ && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) && ImGui::IsKeyPressed(ImGuiKey_Escape)) { tool_ = Tool::Select; sel_ = Selection(); }
    static const std::string spaces[] = {"SETUP", "MESH", "SOLVE", "RESULTS"};
    c4dui::runShortcuts(commands_, tools_, spaces[(int)ws_]);
    undoTick();
    // settings changed in SETTINGS, the menus or the ribbon are kept without a Save button
    if ((c4dui::changes() != savedChanges_ || settingsSaveDue_) && !ImGui::IsAnyItemActive() && ImGui::GetTime() - savedAt_ > 1) {
        savedChanges_ = c4dui::changes();
        settingsSaveDue_ = false;
        savedAt_ = ImGui::GetTime();
        saveViewSettings();
    }
}

bool App::saveViewportPng(const std::string& path) {
    if (!c4dfolder::mayWrite(path)) { log(c4dfolder::refusal(path), 2); return false; }
    std::vector<unsigned char> px;
    int w = renderer_.width(), h = renderer_.height();
    if (!renderer_.readPixels(w, h, px)) return false;
    return stbi_write_png(path.c_str(), w, h, 4, px.data(), w * 4) != 0;
}

std::string _folderDialog(HWND__* h, const wchar_t* t) { return folderDialog(h, t); }


#include <psapi.h>
static size_t workingSet() {
    PROCESS_MEMORY_COUNTERS pmc{};
    GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc));
    return pmc.WorkingSetSize;
}

void App::stressStep() {
    int f = frameNo_;
    size_t mem = workingSet();
    if (f == 5) startMem = mem;
    peakMem = std::max(peakMem, mem);
    if (f % 40 == 0) ws_ = (Workspace)((f / 40) % 4);
    if (f % 7 == 0) cam_.orbit(9, (f % 14 == 0) ? 3.f : -3.f);
    if (f % 90 == 0) { sel_ = {SelKind::Part, 0, -1}; tool_ = (f / 90) % 2 ? Tool::Rotate : Tool::Move; }
    if (f % 95 == 0) { sel_ = {SelKind::Patch, (f / 95) % 5, -1}; tool_ = Tool::Select; }
    if (f % 150 == 0) fitView();
    if (f % 200 == 0) loadSample((BenchId)(1 + (f / 200) % 3));
    if (f % 250 == 0 && !stressGeometry.empty()) {
        newCase();
        importGeometry(stressGeometry, 0.001f);
        if (!model_.parts.empty()) { model_.parts[0].rotateDeg = V3(0, 0, 30); dropToGround(0); centerInTunnel(0); fitBoxesToVehicle(); computeFrontalArea(); }
    }
    if (f % 300 == 0 && !stressResults.empty()) openResultsDir(stressResults);
    if (f % 310 == 0) { cmap_ = (ColorMap)((f / 310) % colorMapCount()); for (auto& s : surfViews_) s.cmap = cmap_; bands_ = (f / 310) % 2 ? 12 : 0; for (auto& s : surfViews_) { s.field = (f / 310) % 2 ? "Cp" : "|U|"; s.dirty = true; } }
    if (f >= stressFrames) {
        log(util::fmt("STRESS done: %d frames, avg frame %.2f ms, max %.1f ms, memory start %.0f MB, peak %.0f MB, end %.0f MB", frameCount,
                      frameCount ? frameMsSum / frameCount : 0, frameMsMax, startMem / 1048576.0, peakMem / 1048576.0, mem / 1048576.0));
        quit_ = true;
    }
}