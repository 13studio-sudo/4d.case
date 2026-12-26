// 4D CASE RENDERING - the shared parts of the suite (ui/C4dSuite, master copy: design_system/shared_ui) connected to this app:
// the start choice (manual, Claude, open source model), SETTINGS > Control and the ABOUT window.
#include "App.h"
#include "util/Utf8.h"
#include <imgui.h>
#include <GL/glew.h>
#include <windows.h>
#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;
namespace cr {

c4dui::ControlUi& App::controlUi() {
    static c4dui::ControlUi u;
    auto path = [this](const char* a, const char* b) {
        std::string s = u8str(u8path(rootDir) / "python" / a / b);
        std::replace(s.begin(), s.end(), '\\', '/');
        return s;
    };
    const std::string& py = c4dui::control().pythonExe;
    u.app = "4D CASE RENDERING"; u.id = "4dcase-rendering";
    u.command = py.empty() ? "python" : py;
    u.args = {path("mcp", "case4dr_mcp.py")};
    u.env = {{"CASE4DR_PORT", std::to_string(ui.mcpPort)}};
    u.chatScript = path("open_model", "open_model_chat.py");
    if (u.status) return u;
    u.status = [this] { return !ui.mcpEnabled ? std::string("off") : "running on 127.0.0.1:" + std::to_string(ui.mcpPort) + (apiClients() > 0 ? ", a client is connected" : ""); };
    u.server = [this](bool on) { if (on == ui.mcpEnabled) return; ui.mcpEnabled = on; if (on) startApi(); else stopApi(); };
    u.console = [this](const std::string& cmd) {
        STARTUPINFOW si{}; si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        std::wstring w = u8path("cmd.exe /k \"" + cmd + "\"").wstring();
        if (!CreateProcessW(nullptr, w.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, nullptr, &si, &pi)) { log("Could not open a terminal window", 2); return; }
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    };
    u.save = [this] { saveSettings(); outputFolders(); };
    u.port = [this] { return ui.mcpPort; };
    u.setPort = [this](int p) { ui.mcpPort = p; if (ui.mcpEnabled) { stopApi(); startApi(); } };
    u.portNote = "A new port is used at once.";
    u.python = true;
    return u;
}
void App::drawControl() { c4dui::controlWindow(&showControl, controlUi()); }

void App::drawAbout() {
    static c4dui::About a;
    if (a.app.empty()) {
        a.app = "4D CASE RENDERING"; a.version = CR_VERSION;
        a.tagline = "A photographic studio for vehicle designers: light the vehicle, dress it in real materials and render it, path traced in real time.";
        a.what = "Bring a STEP, IGES, glTF, OBJ, STL or BREP model. Place softboxes, tubes and boards, use a ready studio or build your own, and dress each part with "
                 "layered materials: paint with flakes and orange peel, carbon weave, cast and brushed metal, glass, rubber and wear. Put stickers and liveries on the "
                 "body. The viewport shows the path traced picture while you work; stills and films render on the graphics card, or in Blender Cycles for a final frame.";
        a.scope = "Made for pictures and films of vehicles and products. Surfaces come finished from 4D CASE or another modeler. It needs a graphics card with OpenGL 4.6; "
                  "colors are a visual match, not a measured one.";
        a.builtWith = "Open CASCADE Technology \xC2\xB7 Intel Open Image Denoise \xC2\xB7 tinybvh \xC2\xB7 Blender \xC2\xB7 Dear ImGui \xC2\xB7 ImGuizmo \xC2\xB7 GLFW \xC2\xB7 GLEW \xC2\xB7 GLM \xC2\xB7 stb \xC2\xB7 "
                      "nlohmann/json \xC2\xB7 MSYS2 / MinGW-w64 \xC2\xB7 Model Context Protocol. Designed by 13STUDIO, written with Claude in Claude Code.";
        a.trademarks = "Claude is a trademark of Anthropic, PBC. Blender is a trademark of the Blender Foundation. KeyShot is a trademark of Luxion. This is an independent project.";
        a.references = {
            {"Aila T., Laine S. (2009). Understanding the efficiency of ray traversal on GPUs. High-Performance Graphics 2009, 145-149.", "BVH node layout and traversal", "https://doi.org/10.1145/1572769.1572792"},
            {"Heitz E. (2018). Sampling the GGX distribution of visible normals. Journal of Computer Graphics Techniques 7(4), 1-13.", "specular sampling", "https://jcgt.org/published/0007/04/01/"},
            {"Dupuy J., Benyoub A. (2023). Sampling visible GGX normals with spherical caps. Computer Graphics Forum 42(8).", "specular sampling", "https://arxiv.org/abs/2306.05044"},
            {"Veach E. (1997). Robust Monte Carlo methods for light transport simulation. PhD thesis, Stanford University.", "multiple importance sampling, power heuristic", "https://graphics.stanford.edu/papers/veach_thesis/"},
            {"Waechter C., Binder N. (2019). A fast and robust method for avoiding self-intersection. Ray Tracing Gems, chapter 6.", "ray offsets", "https://doi.org/10.1007/978-1-4842-4427-2_6"},
            {"Burley B. (2012). Physically based shading at Disney. SIGGRAPH 2012 course notes.", "layered material model", "https://disneyanimation.com/publications/physically-based-shading-at-disney/"}};
        a.components = {
            {"Open CASCADE Technology", "STEP / IGES / glTF / OBJ / STL import, tessellation", "LGPL 2.1 + OCCT exception", "https://github.com/Open-Cascade-SAS/OCCT"},
            {"Intel Open Image Denoise", "denoiser", "Apache 2.0", "https://github.com/RenderKit/oidn"},
            {"tinybvh", "BVH construction and traversal layout", "MIT", "https://github.com/jbikker/tinybvh"},
            {"Blender (Cycles)", "final-frame rendering, unmodified", "GPL 3 (Cycles: Apache 2.0)", "https://www.blender.org"},
            {"Dear ImGui (docking)", "user interface", "MIT", "https://github.com/ocornut/imgui"},
            {"ImGuizmo", "move and rotate manipulators", "MIT", "https://github.com/CedricGuillemet/ImGuizmo"},
            {"GLFW", "window", "zlib", "https://www.glfw.org"},
            {"GLEW", "OpenGL loader", "BSD / MIT", "https://glew.sourceforge.net"},
            {"GLM", "maths", "MIT", "https://github.com/g-truc/glm"},
            {"stb", "images", "MIT / public domain", "https://github.com/nothings/stb"},
            {"nlohmann/json", "JSON", "MIT", "https://github.com/nlohmann/json"},
            {"Roboto", "interface font", "Apache 2.0", "https://github.com/googlefonts/roboto"},
            {"Inconsolata", "log font", "OFL 1.1", "https://github.com/googlefonts/Inconsolata"},
            {"MSYS2 / MinGW-w64", "toolchain and runtime DLLs", "per package", "https://www.msys2.org"},
            };
        a.openUrl = [](const char* url) { openInExplorer(url); };
        a.openLicenses = [this] { openInExplorer(u8str(u8path(rootDir) / "licenses")); };
    }
    c4dui::aboutWindow(&showAbout, a);
}

}  // namespace cr
