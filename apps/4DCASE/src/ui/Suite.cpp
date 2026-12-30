// 4D CASE - the shared parts of the suite (ui/suite, master copy: design_system/shared_ui) connected to this app:
// the start choice (manual, Claude, open source model), SETTINGS > Control and the ABOUT window.
#include "ui/UI.h"
#include "ui/suite/C4dSuite.h"
#include "api/Api.h"
#include "app/App.h"
#include "app/Drive.h"
#include "app/Platform.h"
#include "core/Log.h"
#include "core/Paths.h"
#include "core/Settings.h"

namespace c4d {
namespace ui {

// the shared windows read their colours and sizes from c4dui::look()
void syncLook() {
    auto& L = c4dui::look();
    L.theme = S().theme; L.uiScale = S().uiScale; L.fontSize = S().fontSize; L.iconSize = S().iconSize;
    for (auto& k : S().dark.c) L.dark.c[k.first] = {k.second.r, k.second.g, k.second.b, k.second.a};
    for (auto& k : S().light.c) L.light.c[k.first] = {k.second.r, k.second.g, k.second.b, k.second.a};
}

static c4dui::ControlUi& controlUi(App& app) {
    static c4dui::ControlUi u;
    std::string py = Paths::python();
    for (auto& c : py) if (c == '\\') c = '/';
    const int port = app.serverPort > 0 ? app.serverPort : S().serverPort;
    u.app = "4D CASE"; u.id = "4dcase";
    u.command = S().pythonExe.empty() ? "python" : S().pythonExe;
    u.args = {py + "/mcp/case4d_mcp.py"};
    u.env = {{"CASE4D_PORT", std::to_string(port)}};
    u.chatScript = py + "/open_model/open_model_chat.py";
    u.status = [port] { return api::serverRunning() ? "running on 127.0.0.1:" + std::to_string(port) : std::string("off"); };
    u.server = [&app](bool on) { app.startSession(on); };
    u.console = [](const std::string& cmd) {
        if (!plat::openConsole("cmd.exe /k \"" + cmd + "\"", c4dfolder::ready() ? c4dfolder::root() : Paths::root())) Log::error("Cannot open a terminal window");
    };
    u.save = [] { S().pythonExe = c4dui::control().pythonExe; S().save(Paths::settingsFile()); };
    u.port = [] { return S().serverPort; };
    u.setPort = [](int p) { S().serverPort = p; };
    u.first = &app.controlFirst;
    u.locked = [] { return drive::control(); };
    u.portNote = "A new port is used from the next start.";
    u.python = true;
    u.extra = [] {
        if (c4dui::control().mode == "claude") {
            c4dui::sectionTitle("CLAUDE IN THE AGENT PANEL");
            char b[512]; snprintf(b, sizeof b, "%s", S().claudeExe.c_str());
            if (ImGui::InputTextWithHint("Claude Code", "auto (claude on PATH)", b, sizeof b)) S().claudeExe = b;
            ImGui::Checkbox("Send unknown command lines to Claude", &S().cmdUnknownToClaude);
        }
    };
    return u;
}

void controlWindow(App& app) {
    if (!app.showControl) return;
    syncLook();
    c4dui::controlWindow(&app.showControl, controlUi(app));
    app.requestRedraw();
}
void controlPage(App& app) { syncLook(); c4dui::controlPage(controlUi(app)); }
bool chooseMode(App& app, const char* mode) { const bool ok = c4dui::setMode(controlUi(app), mode); app.showControl = !ok; return ok; }

void aboutWindow(App& app) {
    syncLook();
    static c4dui::About a;
    if (a.app.empty()) {
        a.app = "4D CASE"; a.version = C4D_VERSION;
        a.tagline = "Sketch it, solid it, surface it, put it together and let it move: a parametric modeler for vehicles, machines and products.";
        a.what = "Sketch on a plane, then extrude, revolve, loft, sweep, fillet, shell and combine on an Open CASCADE B-rep kernel. FORM shapes "
                 "Catmull-Clark subdivision cages and converts them to B-spline surfaces, with Class-A conversion and G2 / G3 checks. Components, "
                 "joints, gear ratios and motion studies put parts together and move them through time, with checks for interference on the way. "
                 "Every step stays in a timeline with branches. Import STEP, IGES, Parasolid (.x_t), BREP, STL, OBJ, FBX and DXF / DWG; export STEP, IGES, BREP, STL and OBJ.";
        a.scope = "Made for exterior shapes and mechanical assemblies in millimeters, built as clean solids or watertight skins for 4D CASE CFD and "
                  "4D CASE RENDERING. Drawings are hidden-line views. CAM, strength calculation and drafting standards are left to dedicated tools.";
        a.builtWith = "Open CASCADE Technology \xC2\xB7 Dear ImGui \xC2\xB7 ImGuizmo \xC2\xB7 stb \xC2\xB7 nlohmann/json \xC2\xB7 glad \xC2\xB7 Roboto \xC2\xB7 Inconsolata \xC2\xB7 "
                      "MSYS2 / MinGW-w64 \xC2\xB7 Model Context Protocol. Designed by 13STUDIO, written with Claude in Claude Code. "
                      "The layout of the interface is inspired by Autodesk Fusion 360.";
        a.trademarks = "Fusion 360 is a trademark of Autodesk, Inc. Claude is a trademark of Anthropic, PBC. Open CASCADE is a trademark of its owner. "
                       "4D CASE is not affiliated with these companies.";
        a.references = {
            {"Catmull E., Clark J. (1978). Recursively generated B-spline surfaces on arbitrary topological meshes. Computer-Aided Design 10(6), 350-355.",
             "FORM: subdivision cages and their smooth limit surfaces", "https://doi.org/10.1016/0010-4485(78)90110-0"},
            {"Piegl L., Tiller W. (1997). The NURBS Book, 2nd ed. Springer, Berlin.",
             "B-spline curves and surfaces, interpolation and fitting", "https://doi.org/10.1007/978-3-642-59223-2"},
            {"Farin G. (2002). Curves and Surfaces for CAGD: A Practical Guide, 5th ed. Morgan Kaufmann, San Francisco.",
             "G0 / G1 / G2 / G3 continuity and curvature checks", "https://shop.elsevier.com/books/curves-and-surfaces-for-cagd/farin/978-1-55860-737-8"},
            {"Klass R. (1980). Correction of local surface irregularities using reflection lines. Computer-Aided Design 12(2), 73-77.",
             "zebra (reflection-line) analysis", ""},
            {"Chien H., Wang C.-C. (2024). Numerical study of motorbike aerodynamic wing kit. Journal of Mechanics 40, 313-324.",
             "the CFD method the watertight skins are made for", "https://doi.org/10.1093/jom/ufae025"}};
        a.components = {
            {"Open CASCADE Technology", "geometry kernel, STEP / IGES, hidden-line drawings", "LGPL 2.1 + OCCT exception", "https://github.com/Open-Cascade-SAS/OCCT"},
            {"Dear ImGui (docking)", "user interface", "MIT", "https://github.com/ocornut/imgui"},
            {"ImGui stack layout", "layout helpers", "MIT", "https://github.com/thedmd/imgui"},
            {"ImGuizmo", "move and edit-form manipulators", "MIT", "https://github.com/CedricGuillemet/ImGuizmo"},
            {"stb", "images, PNG / JPEG, deflate", "MIT / public domain", "https://github.com/nothings/stb"},
            {"nlohmann/json", "JSON", "MIT", "https://github.com/nlohmann/json"},
            {"glad", "OpenGL loader", "MIT (generator)", "https://github.com/Dav1dde/glad"},
            {"Roboto", "interface font", "Apache 2.0", "https://github.com/googlefonts/roboto"},
            {"Inconsolata", "console font", "OFL 1.1", "https://github.com/googlefonts/Inconsolata"},
            {"MSYS2 / MinGW-w64", "Windows toolchain and runtime DLLs", "GPL + GCC runtime exception, others per package", "https://github.com/msys2/MINGW-packages"},
            };
        a.openUrl = [](const char* url) { plat::openUrl(url); };
        a.openLicenses = [] { plat::openFolder(Paths::root() + "/licenses"); };
    }
    c4dui::aboutWindow(&app.showAbout, a);
}

} // namespace ui
} // namespace c4d
