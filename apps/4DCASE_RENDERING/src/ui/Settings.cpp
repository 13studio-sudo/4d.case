// SETTINGS window, laid out like 4D CASE's (categories on the left, the page on the right).
#include "App.h"
#include "ui/Theme.h"
#include "ui/Icons.h"
#include "util/Utf8.h"
#include "ui/C4dZip.h"
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>

namespace fs = std::filesystem;
namespace cr {

nlohmann::json uiToJson(const UiSettings& u) {
    return {{"invertZoom", u.invertZoom}, {"wheelZoomSpeed", u.wheelZoomSpeed},
            {"startWithSample", u.startWithSample}, {"previewDivisor", u.previewDivisor}, {"previewBounces", u.previewBounces},
            {"previewFilter", u.previewFilter}, {"moveSnap", u.moveSnap}, {"rotateSnap", u.rotateSnap}, {"renderDir", u.renderDir},
            {"blenderPath", u.blenderPath}, {"mcpPort", u.mcpPort}};
}
void uiFromJson(const nlohmann::json& j, UiSettings& u) {
    u.invertZoom = j.value("invertZoom", u.invertZoom); u.wheelZoomSpeed = std::clamp(j.value("wheelZoomSpeed", u.wheelZoomSpeed), 0.1f, 5.f);
    u.startWithSample = j.value("startWithSample", u.startWithSample); u.previewDivisor = j.value("previewDivisor", u.previewDivisor);
    u.previewBounces = j.value("previewBounces", u.previewBounces); u.previewFilter = j.value("previewFilter", u.previewFilter);
    u.moveSnap = j.value("moveSnap", u.moveSnap); u.rotateSnap = j.value("rotateSnap", u.rotateSnap);
    u.renderDir = j.value("renderDir", u.renderDir); u.blenderPath = j.value("blenderPath", u.blenderPath);
    u.mcpPort = j.value("mcpPort", u.mcpPort);
    u.previewDivisor = std::clamp(u.previewDivisor, 1, 6);
}

void App::preFrame() {
    if (!pendingLayout_.empty()) { ImGui::LoadIniSettingsFromMemory(pendingLayout_.c_str(), pendingLayout_.size()); layoutBuilt_ = true; pendingLayout_.clear(); }
    if (c4dui::applyPending()) { c4dui::applyStyle(); theme::sync(); }
}

// ------------------------------------------------------------------ presets: settings.json and layout.ini in a .zip, as in 4D CASE
bool App::exportPreset(const std::string& path) {
    if (!c4dfolder::mayWrite(path)) { log(c4dfolder::refusal(path), 2); return false; }
    using nlohmann::json;
    json s; c4dui::look().toJson(s["look"] = json::object());
    s["ui"] = uiToJson(ui);
    for (const char* own : {"renderDir", "blenderPath", "mcpPort"}) s["ui"].erase(own);   // these belong to this computer
    s["ballSize"] = ballSize;
    size_t n = 0; const char* ini = ImGui::SaveIniSettingsToMemory(&n);
    std::string zip;
    bool ok = c4dui::zipWriteMem(zip, {{"manifest.json", json{{"app", "4D CASE RENDERING"}, {"version", CR_VERSION}, {"studio", "13STUDIO"}}.dump(2)},
                                       {"settings.json", s.dump(2)}, {"layout.ini", std::string(ini, n)}});
    if (ok) { std::ofstream f(u8path(path), std::ios::binary); f.write(zip.data(), (std::streamsize)zip.size()); ok = (bool)f; }
    if (ok) log("Preset exported to " + path); else log("Could not write the preset " + path, 2);
    return ok;
}
bool App::importPreset(const std::string& path) {
    std::ifstream f(u8path(path), std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(f)), {}), err;
    std::vector<c4dui::ZipEntry> z;
    if (!c4dui::zipReadMem(data, z, &err)) { log("Preset: " + err, 2); return false; }
    auto* s = c4dui::zipFind(z, "settings.json");
    if (!s) { log("Preset: no settings.json in " + path, 2); return false; }
    try {
        auto j = nlohmann::json::parse(s->data);
        const bool own = j.contains("look");
        c4dui::look().fromJson(c4dui::presetLook(j));
        if (own && j.contains("ui")) uiFromJson(j["ui"], ui);
        ballSize = j.value("ballSize", ballSize);
        if (own) if (auto* l = c4dui::zipFind(z, "layout.ini")) pendingLayout_ = l->data;
    } catch (const std::exception& e) { log(std::string("Preset: ") + e.what(), 2); return false; }
    c4dui::touch(); saveSettings();
    log("Preset imported from " + path);
    return true;
}
void App::resetSettings() {
    c4dui::look().reset();
    float xs = 1, ys = 1; glfwGetWindowContentScale(win_, &xs, &ys);
    c4dui::look().uiScale = c4dui::snapScale(std::max(1.f, xs));
    UiSettings d; d.renderDir = ui.renderDir; d.blenderPath = ui.blenderPath; d.mcpEnabled = ui.mcpEnabled; d.mcpPort = ui.mcpPort;
    ui = d; ballSize = 72.f;
    showBrowser = showProperties = showLibrary = showMcp = showGizmo = showLightFrames = showStats = true; showLog = false;
    layoutBuilt_ = false;
    c4dui::touch(); saveSettings(); log("All settings reset to defaults");
}

// ------------------------------------------------------------------ SETTINGS
void App::drawSettings() {
    using c4dui::sectionTitle;
    static bool changed;
    changed = false;
    auto& U = settingsUi;
    U.tools = &tools_; U.commands = &commands_;
    if (U.pages.empty()) {
        U.rows = c4dui::RowIcon | c4dui::RowCube;
        U.colorKeys = {"bg", "panel", "panel2", "border", "text", "textDim", "accent", "button", "buttonHover", "input", "vpBottom", "axisX", "axisY", "axisZ", "ok", "error"};
        U.fixedKeys = "Fixed: Esc deselect / cancel a render  |  left drag or Shift + middle drag orbit  |  middle or right drag pan  |  wheel zoom  |  "
                      "Ctrl + click the whole model  |  Shift with the gizmo steps  |  double-click a material ball edits it";
        U.extraSizes = [this] { changed |= c4dui::sliderFloat("Material ball size", &ballSize, 40, 220, "%.0f px"); };
        U.pages.push_back({"General", [this] {
            sectionTitle("START");
            changed |= ImGui::Checkbox("Open the sample studio (Le Diamant Noir) at start", &ui.startWithSample);
            sectionTitle("NAVIGATION");
            changed |= ImGui::Checkbox("Invert wheel zoom (wheel up zooms out)", &ui.invertZoom);
            changed |= c4dui::sliderFloat("Wheel zoom sensitivity", &ui.wheelZoomSpeed, 0.1f, 5.0f, "%.2fx");
            ImGui::TextDisabled("Orbit: left or Shift + middle drag  |  Pan: middle drag  |  Zoom: wheel  |  Fit: %s", keyLabel("app.fit").c_str());
            sectionTitle("MOVE / ROTATE GIZMO");
            static const float mv[] = {0.0001f, 0.0005f, 0.001f, 0.005f, 0.01f, 0.05f, 0.1f, 0.5f, 1.f};
            static const char* mvl[] = {"0.1 mm", "0.5 mm", "1 mm", "5 mm", "10 mm", "50 mm", "100 mm", "500 mm", "1 m"};
            int mi = 0; for (int i = 0; i < 9; i++) if (std::fabs(ui.moveSnap - mv[i]) < std::fabs(ui.moveSnap - mv[mi])) mi = i;
            if (ImGui::Combo("Shift move step", &mi, mvl, 9)) { ui.moveSnap = mv[mi]; changed = true; }
            static const float rv[] = {1, 5, 10, 15, 30, 45, 60, 90};
            static const char* rvl[] = {"1 deg", "5 deg", "10 deg", "15 deg", "30 deg", "45 deg", "60 deg", "90 deg"};
            int ri = 3; for (int i = 0; i < 8; i++) if (std::fabs(ui.rotateSnap - rv[i]) < std::fabs(ui.rotateSnap - rv[ri])) ri = i;
            if (ImGui::Combo("Shift rotate step", &ri, rvl, 8)) { ui.rotateSnap = rv[ri]; changed = true; }
            ImGui::TextDisabled("%s move / %s rotate: drag an arrow or plane to move, a ring to rotate; hold Shift for steps.", keyLabel("mod.move").c_str(), keyLabel("mod.rotate").c_str());
            sectionTitle("FILES");
            ImGui::TextDisabled("Your settings, materials and studios are in the user folder.");
            if (ImGui::Button("Open folder")) openInExplorer(userDir);
            ImGui::SameLine();
            if (ImGui::Button("Clear recent files")) { recent.clear(); changed = true; }
        }});
        U.pages.push_back({"Control", [this] { c4dui::controlPage(controlUi()); }});
        U.pages.push_back({"Appearance", {}});
        U.pages.push_back({"Colors", {}});
        U.pages.push_back({"Viewport", [this] {
            sectionTitle("REAL-TIME PICTURE");
            ImGui::SliderInt("Samples (then it stops)", &scene.settings.viewportMaxSamples, 16, 16384, "%d", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
            if (c4dui::sliderInt("Bounces", &scene.settings.maxBounces, 2, 32)) scene.touchCam();
            const char* div[] = {"Full", "1/2", "1/3", "1/4", "1/5", "1/6"};
            int d = ui.previewDivisor - 1;
            if (ImGui::Combo("Resolution while moving", &d, div, 6)) { ui.previewDivisor = d + 1; changed = true; }
            changed |= c4dui::sliderInt("Bounces while moving", &ui.previewBounces, 1, 12);
            changed |= ImGui::Checkbox("Smooth the preview while moving (edge-aware filter)", &ui.previewFilter);
            ImGui::Checkbox("Denoise when the camera stops (Open Image Denoise)", &scene.settings.denoise);
            sectionTitle("OVERLAYS");
            changed |= ImGui::Checkbox("Light and board frames", &showLightFrames);
            changed |= ImGui::Checkbox("Move / rotate gizmo", &showGizmo);
            changed |= ImGui::Checkbox("Statistics line", &showStats);
        }});
        U.pages.push_back({"Render", [this] {
            sectionTitle("GRAPHICS CARD");
            ImGui::TextUnformatted((const char*)glGetString(GL_RENDERER));
            sectionTitle("OUTPUT");
            ImGui::TextWrapped("Renders go to: %s", renderFolder().c_str());
            if (ImGui::Button("Choose folder...")) { auto d = pickFolderDialog("Render output folder"); if (!d.empty()) { ui.renderDir = d; changed = true; } }
            ImGui::SameLine();
            if (ImGui::Button("Default")) { ui.renderDir.clear(); changed = true; }
            sectionTitle("BLENDER CYCLES");
            static std::string found; static double looked = -10;              // searching the disk every frame would be slow
            if (ImGui::GetTime() - looked > 2) { found = BlenderBridge::findBlender(rootDir); looked = ImGui::GetTime(); }
            ImGui::TextWrapped("Blender in use: %s", found.empty() ? "(not found)" : found.c_str());
            if (ImGui::Button("Use another blender.exe...")) {
                auto p = openFileDialog("blender.exe|blender.exe", "Blender");
                if (!p.empty()) { ui.blenderPath = p; _putenv_s("CR_BLENDER", p.c_str()); changed = true; looked = -10; }
            }
            ImGui::SameLine();
            if (ImGui::Button("Use the bundled one")) { ui.blenderPath.clear(); _putenv_s("CR_BLENDER", ""); changed = true; looked = -10; }
        }});
        U.pages.push_back({"Panels", [this] {
            changed |= c4dui::panelsPage({{"Browser", &showBrowser}, {"Properties", &showProperties}, {"Library", &showLibrary}, {"Log", &showLog}, {"MCP", &showMcp}}, [this] { layoutBuilt_ = false; });
        }});
        U.pages.push_back({"Toolbox", {}});
        U.pages.push_back({"Keyboard", {}});
        U.pages.push_back({"Presets", [this] {
            static c4dui::PresetUi P;
            if (!P.reset) {
                P.exportFile = [this] { auto p = saveFileDialog("4D CASE preset|*.zip", "4DCASE_RENDERING_preset.zip", "zip"); if (!p.empty()) exportPreset(p); };
                P.importFile = [this] { auto p = openFileDialog("4D CASE preset|*.zip", "Import preset"); if (!p.empty()) importPreset(p); };
                P.keeps = "Your materials, studios, the render folder and Blender stay as they are.";
                P.reset = [this] { resetSettings(); };
                P.extra = [this] {
            sectionTitle("MY STUDIOS");
            const std::string dir = dataDir("studios");
            auto files = userStudios();
            for (auto& path : files) {
                ImGui::PushID(path.c_str());
                ImGui::TextUnformatted(u8str(u8path(path).stem()).c_str());
                ImGui::SameLine(theme::px(260));
                if (ImGui::SmallButton("Load")) loadStudioFile(path);
                ImGui::SameLine();
                std::error_code ec;
                if (ImGui::SmallButton("Delete")) { if (c4dfolder::mayWrite(path)) fs::remove(u8path(path), ec); else log(c4dfolder::refusal(path), 2); }
                ImGui::PopID();
            }
            if (files.empty()) ImGui::TextDisabled("None yet: Environment > Save studio.");
            if (ImGui::Button("Open the studios folder")) { std::error_code ec; fs::create_directories(u8path(dir), ec); openInExplorer(dir); }
                };
            }
            c4dui::presetsPage(P);
        }});
    }
    c4dui::settingsWindow(&showSettings, U);
    if (changed) saveSettings();
}

std::string App::uiState() const {
    nlohmann::json j; c4dui::look().toJson(j["look"] = nlohmann::json::object());
    j["workspace"] = workspace; j["yaw"] = scene.camera.yaw; j["pitch"] = scene.camera.pitch; j["dist"] = scene.camera.dist;
    j["gizmoOp"] = gizmoOp; j["showGizmo"] = showGizmo; j["paused"] = paused; j["dirty"] = dirty_; j["lights"] = scene.lights.size(); j["undo"] = undo_.size(); j["redo"] = redo_.size();
    j["showSettings"] = showSettings; j["showRender"] = showRender; j["showSearch"] = showSearch; j["showBrowser"] = showBrowser; j["page"] = settingsUi.page; j["parts"] = scene.model.parts.size();
    j["sel"] = (int)sel.kind; j["fullscreen"] = fullscreen_; j["quit"] = quit_; j["pages"] = nlohmann::json::array();
    for (auto& p : settingsUi.pages) j["pages"].push_back(p.name);
    return j.dump(1);
}

}
