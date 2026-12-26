// 4D CASE HUB - the shared parts of the suite (shared_ui/C4dSuite, master copy: design_system/shared_ui) connected to the HUB:
// the start choice (manual, Claude, open source model), SETTINGS > Control and the ABOUT window.
#include "MonitorApp.h"
#include "C4dSuite.h"
#include "app/Util.h"
#include <imgui.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

std::string hubExePath() {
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
    return util::join(util::exeDir(), rel);
}

c4dui::ControlUi& MonitorApp::controlUi() {
    static c4dui::ControlUi u;
    if (!u.app.empty()) return u;
    u.app = "4D CASE HUB"; u.id = "4dcase-hub"; u.command = hubExePath(); u.args = {"--mcp"};
    u.chatScript = packageFile("python\\open_model\\open_model_chat.py");
    u.status = [] { return std::string(c4dui::control().mcp() ? "built into this exe; the client starts it when it needs it" : "off"); };
    u.console = [this](const std::string& cmd) {
        STARTUPINFOW si{}; si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        std::wstring w = util::widen("cmd.exe /k \"" + cmd + "\"");
        if (!CreateProcessW(nullptr, &w[0], nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, nullptr, &si, &pi)) { settingsMsg_ = "Could not open a terminal window"; return; }
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    };
    u.save = [this] { saveSettings(); };
    return u;
}
void MonitorApp::drawControl() { c4dui::controlWindow(&showControl_, controlUi()); }
void MonitorApp::controlPage() {
    c4dui::controlPage(controlUi());
    c4dui::note("Through the HUB a client reaches 4D CASE, 4D CASE CFD and 4D CASE RENDERING too, when they are not set to manual.");
}

void MonitorApp::drawAbout() {
    static c4dui::About a;
    if (a.app.empty()) {
        a.app = "4D CASE HUB"; a.version = MONITOR_VERSION;
        a.tagline = "The dashboard of the suite: every app, every run and every CFD case on your PC, in one window.";
        a.what = "See the running OpenFOAM cases with their progress, cores, speed and time left, the planned queue, and the load of the processor, memory, disks and "
                 "graphics card. Find every CFD case on the PC with its results, start and stop the other apps, and pass commands to them through one MCP server.";
        a.scope = "The HUB reads. It stops a run only when a person clicks Stop and confirms, and it never deletes files.";
        a.builtWith = "Dear ImGui \xC2\xB7 nlohmann/json \xC2\xB7 stb \xC2\xB7 Roboto \xC2\xB7 Inconsolata \xC2\xB7 MinGW-w64 \xC2\xB7 Model Context Protocol. "
                      "Designed by 13STUDIO, written with Claude in Claude Code.";
        a.trademarks = "OPENFOAM\xC2\xAE is a registered trademark of OpenCFD Ltd; this software is not approved or endorsed by OpenCFD Ltd. Claude is a trademark of Anthropic, PBC. "
                       "ParaView is a trademark of Kitware, Inc. Microsoft MPI is a product of Microsoft Corporation.";
        a.references = {
            {"Weller H.G., Tabor G., Jasak H., Fureby C. (1998). A tensorial approach to computational continuum mechanics using object-oriented techniques. Computers in Physics 12(6), 620-631.",
             "OpenFOAM, whose cases and logs the HUB reads", "https://doi.org/10.1063/1.168744"}};
        a.components = {
            {"Dear ImGui (docking)", "user interface, with one change: a splitter keeps the ratio of all panels", "MIT", "https://github.com/ocornut/imgui"},
            {"nlohmann/json", "JSON", "MIT", "https://github.com/nlohmann/json"},
            {"stb_image, stb_image_write", "JPEG and zip input, PNG output", "MIT / public domain", "https://github.com/nothings/stb"},
            {"Roboto", "interface font", "Apache 2.0", "https://github.com/googlefonts/roboto"},
            {"Inconsolata", "log font", "OFL 1.1", "https://github.com/googlefonts/Inconsolata"},
            {"MinGW-w64 / GCC runtime", "C++ runtime (linked statically)", "GPL 3 + GCC Runtime Exception", "https://www.mingw-w64.org"},
            {"OpenFOAM, Microsoft MPI, ParaView", "the HUB reads their cases and processes; not bundled", "GPL 3, MIT, BSD", "https://www.openfoam.com"}};
        a.openUrl = [this](const char* url) { openPath(url); };
        a.openLicenses = [this] { openPath(packageFile("licenses")); };
    }
    c4dui::aboutWindow(&showAbout_, a);
}
