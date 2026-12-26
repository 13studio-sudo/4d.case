// 4D CASE CFD - the shared parts of the suite (ui3d/C4dSuite, master copy: design_system/shared_ui) connected to this app:
// the start choice (manual, Claude, open source model), SETTINGS > Control and the ABOUT window.
#include "App.h"
#include "Api.h"
#include "Util.h"
#include "../ui3d/C4dSuite.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

static std::string exePath() {
    wchar_t b[MAX_PATH * 2];
    return util::narrow(std::wstring(b, GetModuleFileNameW(nullptr, b, MAX_PATH * 2)));
}
// a file of the package: next to the exe or in a folder above it (package and build folder)
static std::string packageFile(const std::string& rel) {
    for (std::string d = util::exeDir(); !d.empty(); d = util::parent(d)) {
        const std::string f = util::join(d, rel);
        if (util::fileExists(f) || util::dirExists(f)) return f;
        if (util::parent(d) == d) break;
    }
    return util::join(util::parent(util::exeDir()), rel);
}

c4dui::ControlUi& App::controlUi() {
    static c4dui::ControlUi u;
    if (!u.app.empty()) return u;
    u.app = "4D CASE CFD"; u.id = "4dcase-cfd"; u.command = exePath(); u.args = {"--mcp"};
    u.chatScript = packageFile("python\\open_model\\open_model_chat.py");
    u.status = [this] { return api_.listening() ? util::fmt("running on 127.0.0.1:%d", apiPort) : std::string("off"); };
    u.server = [this](bool on) { if (!on) { api_.stop(); log("Manual control: the local server is off."); } else if (!api_.listening()) startApi(); };
    u.console = [this](const std::string& cmd) {
        STARTUPINFOW si{}; si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        std::wstring w = util::widen("cmd.exe /k \"" + cmd + "\"");
        if (!CreateProcessW(nullptr, &w[0], nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, nullptr, &si, &pi)) { log("Could not open a terminal window", 2); return; }
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    };
    u.port = [this] { return apiPort; };
    u.checkFolder = [](const std::string& d) { return std::string(d.find(' ') == std::string::npos ? "" : "OpenFOAM cannot run in a path with spaces. Choose a folder without spaces, for example D:\\Work."); };
    u.save = [this] { saveViewSettings(); };
    return u;
}
void App::drawControlWindow() { c4dui::controlWindow(&showControl_, controlUi()); }
void App::controlPage() {
    c4dui::controlPage(controlUi());
    c4dui::note("View > MCP shows the tools, the connected clients and every call.");
}

void App::drawAboutWindow() {
    static c4dui::About a;
    if (a.app.empty()) {
        a.app = "4D CASE CFD"; a.version = CFD_VERSION;
        a.tagline = "A virtual wind tunnel on your own computer. Bring a car or a motorbike, run OpenFOAM, and read the drag, the downforce and the flow around it, in a case you can check line by line.";
        a.what = "Open a vehicle surface (STL / OBJ) or one of the benchmark cases. 4D CASE CFD writes a complete "
                       "OpenFOAM wind-tunnel case (blockMeshDict, snappyHexMeshDict, controlDict, fvSchemes, fvSolution, "
                       "the 0/ fields with moving ground and rotating wheels, forceCoeffs), meshes it with snappyHexMesh, "
                       "solves steady RANS with simpleFoam and transient LES or SA-DDES with pisoFoam on every CPU core, "
                       "and shows Cd, Cl, Cm, surface Cp, cut planes, streamlines and Q-criterion iso-surfaces. Every run "
                       "stays as a plain OpenFOAM case with a README.txt that lists each parameter with its formula, so it "
                       "opens in ParaView and Tecplot 360 without this app.";
        a.scope = "Tuned for the external aerodynamics of road vehicles and motorbikes: incompressible air "
                       "(Mach below 0.3, up to about 100 m/s), Reynolds numbers of 10^6 to 10^8, a rectangular wind "
                       "tunnel with moving ground, snappyHexMesh on a triangulated surface, k-omega SST for RANS and "
                       "Smagorinsky, WALE or SA-DDES for LES. Other flows can be set up, but the presets and defaults "
                       "are written for this one.";
        a.builtWith = "OpenFOAM \xC2\xB7 Microsoft MPI \xC2\xB7 ParaView color maps \xC2\xB7 Dear ImGui \xC2\xB7 nlohmann/json \xC2\xB7 stb \xC2\xB7 Roboto \xC2\xB7 Inconsolata \xC2\xB7 "
                      "MinGW-w64 \xC2\xB7 Model Context Protocol. Designed by 13STUDIO, written with Claude in Claude Code.";
        a.trademarks = "OPENFOAM\xC2\xAE is a registered trademark of OpenCFD Ltd; this software is not approved or endorsed by "
                        "OpenCFD Ltd, producer and distributor of the OpenFOAM software via www.openfoam.com. Claude is a "
                        "trademark of Anthropic, PBC. ParaView is a trademark of Kitware, Inc. Tecplot 360 is a trademark of "
                        "Tecplot, Inc. Microsoft MPI is a product of Microsoft Corporation.";
        a.references = {
    {"Chien H., Wang C.-C. (2024). Numerical study of motorbike aerodynamic wing kit. Journal of Mechanics 40, 313-324.",
     "benchmark case and method: wind tunnel, mesh levels, Cd / Cl / Cm, validation", "https://doi.org/10.1093/jom/ufae025"},
    {"Weller H.G., Tabor G., Jasak H., Fureby C. (1998). A tensorial approach to computational continuum mechanics using object-oriented techniques. Computers in Physics 12(6), 620-631.",
     "OpenFOAM", "https://doi.org/10.1063/1.168744"},
    {"Patankar S.V., Spalding D.B. (1972). A calculation procedure for heat, mass and momentum transfer in three-dimensional parabolic flows. Int. J. Heat Mass Transfer 15(10), 1787-1806.",
     "SIMPLE (simpleFoam, steady RANS)", "https://doi.org/10.1016/0017-9310(72)90054-3"},
    {"Issa R.I. (1986). Solution of the implicitly discretised fluid flow equations by operator-splitting. J. Comput. Phys. 62(1), 40-65.",
     "PISO (pisoFoam, transient LES)", "https://doi.org/10.1016/0021-9991(86)90099-9"},
    {"Menter F.R. (1994). Two-equation eddy-viscosity turbulence models for engineering applications. AIAA Journal 32(8), 1598-1605.",
     "k-omega SST (RANS)", "https://doi.org/10.2514/3.12149"},
    {"Spalart P.R., Allmaras S.R. (1992). A one-equation turbulence model for aerodynamic flows. AIAA Paper 92-0439.",
     "Spalart-Allmaras", "https://doi.org/10.2514/6.1992-439"},
    {"Spalart P.R., Deck S., Shur M.L., Squires K.D., Strelets M.Kh., Travin A. (2006). A new version of detached-eddy simulation, resistant to ambiguous grid densities. Theor. Comput. Fluid Dyn. 20, 181-195.",
     "SA DDES (LES)", "https://doi.org/10.1007/s00162-006-0015-0"},
    {"Smagorinsky J. (1963). General circulation experiments with the primitive equations. Monthly Weather Review 91(3), 99-164.",
     "Smagorinsky sub-grid model (LES)", "https://doi.org/10.1175/1520-0493(1963)091<0099:GCEWTP>2.3.CO;2"},
    {"Nicoud F., Ducros F. (1999). Subgrid-scale stress modelling based on the square of the velocity gradient tensor. Flow, Turbulence and Combustion 62, 183-200.",
     "WALE sub-grid model (LES)", "https://doi.org/10.1023/A:1009995426001"},
    {"Hunt J.C.R., Wray A.A., Moin P. (1988). Eddies, streams, and convergence zones in turbulent flows. Center for Turbulence Research, Proceedings of the Summer Program 1988, 193-208.",
     "Q-criterion iso-surfaces", "https://ntrs.nasa.gov/citations/19890015184"},
    {"Moreland K. (2009). Diverging color maps for scientific visualization. Advances in Visual Computing (ISVC 2009), LNCS 5876, 92-103.",
     "Cool to Warm color maps", "https://doi.org/10.1007/978-3-642-10520-3_9"},
        };
        a.components = {
    {"OpenFOAM (openfoam.com)", "meshing and solvers: blockMesh, snappyHexMesh, simpleFoam, pisoFoam (not bundled)", "GPL 3", "https://develop.openfoam.com/Development/openfoam"},
    {"OpenFOAM motorBike tutorials", "benchmark cases: simpleFoam/motorBike (RANS) and pisoFoam/LES/motorBike", "GPL 3", "https://develop.openfoam.com/Development/openfoam/-/tree/master/tutorials/incompressible"},
    {"Microsoft MPI", "parallel runs on every core (not bundled)", "MIT", "https://github.com/microsoft/Microsoft-MPI"},
    {"ParaView", "color map presets; every case opens in it (case.foam, not bundled)", "BSD 3-Clause", "https://github.com/Kitware/ParaView"},
    {"Dear ImGui (docking)", "user interface", "MIT", "https://github.com/ocornut/imgui"},
    {"nlohmann/json", "JSON", "MIT", "https://github.com/nlohmann/json"},
    {"stb_image, stb_image_write", "image and PNG input / output", "MIT / public domain", "https://github.com/nothings/stb"},
    {"Roboto", "interface font", "Apache 2.0", "https://github.com/googlefonts/roboto"},
    {"Inconsolata", "log font", "SIL OFL 1.1", "https://github.com/googlefonts/Inconsolata"},
    {"MinGW-w64 / GCC runtime", "C++ runtime (linked statically)", "GPL 3 + GCC Runtime Exception", "https://www.mingw-w64.org"},
        };
        a.openUrl = [this](const char* url) { openFolder(url); };
        a.openLicenses = [this] { openFolder(packageFile("licenses")); };
    }
    c4dui::aboutWindow(&showAbout_, a);
}
