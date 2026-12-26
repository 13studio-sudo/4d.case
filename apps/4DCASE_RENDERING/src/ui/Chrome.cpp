// The frame of the window, as in 4D CASE: title bar with File / View, save, undo, redo and the scene tab, the ribbon with
// its workspaces, the keyboard commands, the view cube, the navigation bar and the axes in the viewport.
// The look, the ribbon and the keys come from C4dUi (shared by the 4D CASE apps).
#include "App.h"
#include "ui/Theme.h"
#include "ui/Icons.h"
#include "util/Utf8.h"
#include <imgui_internal.h>
#include <glm/gtc/type_ptr.hpp>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <filesystem>

namespace fs = std::filesystem;
namespace cr {

static const char* kSpaces[] = {"STUDIO", "MATERIAL", "RENDER"};
static const char* kModelFilter = "3D models|*.step;*.stp;*.iges;*.igs;*.gltf;*.glb;*.obj;*.stl;*.brep|All files|*.*";

c4dui::IconFn iconFn(Icon ic) {
    return [ic](ImDrawList* dl, ImVec2 p, float s, ImU32 base, ImU32 accent) { drawIcon(dl, ic, ImVec2(p.x + s * 0.5f, p.y + s * 0.5f), s * 0.9f, accent, base); };
}

// ------------------------------------------------------------------ actions with a dialog
void App::openSceneDialog() {
    leaveScene([this] { auto p = openFileDialog("4D CASE RENDERING scene (*.4dcr)|*.4dcr;*.3dcr", "Open scene"); if (!p.empty()) openScene(p); });
}
void App::importDialog() { auto p = openFileDialog(kModelFilter, "Import model"); if (!p.empty()) { importPath = p; showImport = true; } }
void App::importPbrDialog() {
    auto d = pickFolderDialog("Folder with BaseColor / Roughness / Normal / Metalness maps");
    if (d.empty()) return;
    Material m; std::string err;
    if (importPbrFolder(d, m, &err)) { library.saveUser(m, &err); log("Added material " + m.name); } else log(err, 2);
}
void App::hdriDialog() {
    auto p = openFileDialog("HDR images|*.hdr;*.png;*.jpg|All files|*.*", "Environment image");
    if (!p.empty()) { pushUndo(); scene.env.hdriPath = p; scene.touchEnv(); markDirty(); }
}
void App::stickerDialog() { auto p = openFileDialog("Images|*.png;*.jpg;*.jpeg;*.tga;*.bmp", "Sticker image"); if (!p.empty()) beginStickerPlacement(p); }

// a new or another scene, or the end of the program: asks first when there are unsaved changes
void App::leaveScene(std::function<void()> then) {
    if (!dirty_) { then(); return; }
    afterConfirm_ = std::move(then); confirmClose_ = true;
}
void App::newSceneAsk() { leaveScene([this] { if (job.running()) job.cancel(scene); newScene(); }); }

std::string App::keyLabel(const std::string& id) const {
    for (auto& c : commands_) if (c.id == id) return c4dui::keyOf(id, c.key);
    for (auto& t : tools_) if (t.id == id) return c4dui::keyOf(id, t.key);
    return "";
}

// ------------------------------------------------------------------ commands and tools
// Built again every frame: the marks (on / off, available) follow the scene.
void App::buildTools() {
    commands_ = {
        {"app.undo", "Undo", "Ctrl+Z", [this] { undo(); }}, {"app.redo", "Redo", "Ctrl+Y", [this] { redo(); }},
        {"app.save", "Save", "Ctrl+S", [this] { saveScene(false); }}, {"app.saveAs", "Save As", "Ctrl+Shift+S", [this] { saveScene(true); }},
        {"app.new", "New studio", "Ctrl+N", [this] { newSceneAsk(); }}, {"app.open", "Open", "Ctrl+O", [this] { openSceneDialog(); }},
        {"app.import", "Import 3D", "Ctrl+I", [this] { importDialog(); }}, {"app.render", "Render window", "Ctrl+R", [this] { openRender(); }},
        {"app.fit", "Zoom to fit", "F6", [this] { fitView(); }}, {"app.fullscreen", "Full screen", "Ctrl+Shift+F", [this] { toggleFullscreen(); }},
        {"app.pause", "Pause / resume the picture", "Space", [this] { paused = !paused; }}, {"app.search", "Toolbox search", "S", [this] { showSearch = true; }}};

    tools_.clear();
    auto add = [&](const char* ws, const char* group, const char* id, Icon ic, const char* label, const char* tip, const char* key, std::function<void()> act, bool active = false, bool enabled = true) {
        c4dui::Tool t; t.id = id; t.ws = ws; t.group = group; t.label = label; t.tip = tip; t.key = key; t.icon = iconFn(ic); t.act = std::move(act); t.active = active; t.enabled = enabled;
        tools_.push_back(std::move(t));
    };
    const bool light = sel.kind == Selection::Light, any = light || sel.kind == Selection::Part || sel.kind == Selection::Decal;
    // ---- STUDIO
    const char* W = kSpaces[0];
    add(W, "IMPORT", "imp.model", Icon::Import, "Import 3D", "Import a vehicle: STEP, IGES, glTF, OBJ, STL", "", [this] { importDialog(); });
    add(W, "IMPORT", "imp.open", Icon::Open, "Open studio scene", "", "", [this] { openSceneDialog(); });
    add(W, "IMPORT", "imp.save", Icon::Save, "Save studio scene", "", "", [this] { saveScene(false); });
    add(W, "LIGHTS", "light.softbox", Icon::Softbox, "Softbox", "Add a softbox (area light)", "", [this] { addLight(LightType::Softbox); });
    add(W, "LIGHTS", "light.strip", Icon::Strip, "Strip light", "Add a strip light", "", [this] { addLight(LightType::Strip); });
    add(W, "LIGHTS", "light.board", Icon::Board, "Reflection board", "Add a white reflection board (bounce card)", "", [this] { addLight(LightType::Board); });
    add(W, "LIGHTS", "light.flag", Icon::Flag, "Black flag", "Add a black flag (negative fill)", "", [this] { addLight(LightType::Flag); });
    add(W, "ENVIRONMENT", "env.studios", Icon::Studio, "Photo studios", "Ready studios: dark, white, wind tunnel, light arches, aircraft hangar, race garage ...", "", [this] { openStudios_ = true; });
    add(W, "ENVIRONMENT", "env.floor", Icon::Floor, "Floor", "Floor settings in PROPERTIES", "", [this] { sel = {Selection::Floor, 0}; showProperties = true; }, sel.kind == Selection::Floor);
    add(W, "ENVIRONMENT", "env.hdri", Icon::Hdri, "HDRI environment", "Load an HDRI environment (.hdr)", "", [this] { hdriDialog(); });
    add(W, "CAMERA", "cam.fit", Icon::Fit, "Fit", "Fit the vehicle in view", "F", [this] { fitView(); });
    add(W, "CAMERA", "cam.home", Icon::Home, "Home view", "Three-quarter view", "", [this] { setStandardView(5); });
    add(W, "CAMERA", "cam.side", Icon::ViewSide, "Side view", "", "", [this] { setStandardView(0); });
    add(W, "CAMERA", "cam.save", Icon::SaveView, "Save view", "Save this camera view (for camera-path videos)", "", [this] {
        pushUndo(); scene.views.push_back({"View " + std::to_string(scene.views.size() + 1), scene.camera}); markDirty(); log("Saved camera view " + scene.views.back().name); });
    add(W, "CAMERA", "cam.dof", Icon::Focus, "Depth of field", "Depth of field on / off", "", [this] { pushUndo(); scene.camera.dof = !scene.camera.dof; scene.touchCam(); markDirty(); }, scene.camera.dof);
    add(W, "CAMERA", "cam.top", Icon::ViewTop, "Top view", "", "", [this] { setStandardView(4); });
    add(W, "MODIFY", "mod.move", Icon::Move, "Move", "Drag an arrow or plane to move; hold Shift for steps", "M", [this] { gizmoOp = 0; showGizmo = true; }, gizmoOp == 0 && showGizmo);
    add(W, "MODIFY", "mod.rotate", Icon::Rotate, "Rotate", "Drag a ring to rotate; hold Shift for steps", "R", [this] { gizmoOp = 1; showGizmo = true; }, gizmoOp == 1 && showGizmo);
    add(W, "MODIFY", "mod.duplicate", Icon::Duplicate, "Duplicate light", "Duplicate the selected light", "Ctrl+D", [this] { duplicateSelection(); }, false, light);
    add(W, "MODIFY", "mod.delete", Icon::Trash, "Delete", "Delete the selected light or sticker, hide the selected part", "Del", [this] { deleteSelection(); }, false, any);
    auto stickers = [&](const char* ws, const char* a, const char* b) {
        add(ws, "STICKERS", a, Icon::Sticker, "Add sticker", "Pick an image (PNG / JPG), then click on the vehicle.\nOr drop a PNG on the viewport.", "", [this] { stickerDialog(); }, !stickerPlacing.empty());
        add(ws, "STICKERS", b, Icon::ImportPbr, "Sticker grabber", "Cut the stickers out of a photo of a livery\nand put them on the vehicle where they are in the photo", "", [this] { showGrabber = !showGrabber; }, showGrabber);
    };
    stickers(W, "st.add", "st.grab");
    add(W, "RENDER", "st.render", Icon::Render, "Render", "Still image, video and Blender Cycles", "", [this] { openRender(); }, showRender);
    // ---- MATERIAL
    W = kSpaces[1];
    add(W, "LIBRARY", "lib.save", Icon::NewMaterial, "Save to library", "Save the selected part's material to the library", "", [this] {
        if (sel.kind != Selection::Part || sel.index < 0 || sel.index >= (int)scene.model.parts.size()) return;
        Material m = *scene.materials[scene.model.parts[sel.index].material];
        m.category = "My Materials"; std::string err;
        if (library.saveUser(m, &err)) log("Saved " + m.name + " to the library"); else log(err, 2);
    }, false, sel.kind == Selection::Part);
    add(W, "LIBRARY", "lib.pbr", Icon::ImportPbr, "Import PBR folder", "Import a downloaded PBR texture folder (ambientCG, Poly Haven ...)", "", [this] { importPbrDialog(); });
    add(W, "LIBRARY", "lib.folder", Icon::Folder, "Materials folder", "Open the user materials folder", "", [this] { std::error_code ec; fs::create_directories(u8path(library.userDir), ec); openInExplorer(library.userDir); });
    stickers(W, "mt.sticker", "mt.grab");
    add(W, "ASSIGN", "mt.clay", Icon::Clay, "Clay render", "Every part in studio clay", "", [this] { if (auto m = library.find("Studio Clay")) { sel = {Selection::Model, 0}; assignMaterialToSelection(*m); } });
    add(W, "ASSIGN", "mt.auto", Icon::Assign, "Assign by name", "Assign materials again from the part names", "", [this] {
        pushUndo();
        for (size_t i = 0; i < scene.model.parts.size(); ++i) {
            Material m = guessMaterial(library, scene.model.parts[i].name, scene.model.parts[i].importColor);
            int idx = scene.findMaterial(m.name);
            scene.model.parts[i].material = idx >= 0 ? idx : scene.addMaterial(m);
        }
        scene.touchGeom(); scene.touchMat(); markDirty();
    });
    add(W, "RENDER", "mt.render", Icon::Render, "Render", "Still image, video and Blender Cycles", "", [this] { openRender(); }, showRender);
    // ---- RENDER
    W = kSpaces[2];
    add(W, "STILL", "rd.still", Icon::Render, "Still image", "High-resolution still image", "", [this] { openRender(0); });
    add(W, "VIDEO", "rd.turntable", Icon::Turntable, "Turntable video", "The vehicle turns once", "", [this] { openRender(1); video.motion = 0; });
    add(W, "VIDEO", "rd.orbit", Icon::Video, "Camera video", "Camera orbit or path through the saved views", "", [this] { openRender(1); video.motion = 1; });
    add(W, "CYCLES", "rd.cycles", Icon::Blender, "Blender Cycles", "Final render in Blender Cycles", "", [this] { openRender(2); });
    add(W, "VIEWPORT", "vp.denoise", Icon::Denoise, "Denoise", "Noise filter in the viewport (Open Image Denoise)", "", [this] { scene.settings.denoise = !scene.settings.denoise; }, scene.settings.denoise);
    add(W, "VIEWPORT", "vp.pause", paused ? Icon::Play : Icon::Pause, paused ? "Resume" : "Pause", "Pause or resume the picture in the viewport", "", [this] { paused = !paused; }, paused);
    add(W, "VIEWPORT", "vp.image", Icon::Screenshot, "Viewport image", "Save the viewport as an image", "", [this] { screenshot(); });
    add(W, "VIEWPORT", "vp.folder", Icon::Folder, "Renders folder", "Open the renders folder", "", [this] { openInExplorer(renderFolder()); });
}

std::string App::renderFolder() const { return ui.renderDir.empty() || !c4dfolder::mayWrite(ui.renderDir) ? defaultRenderFolder() : ui.renderDir; }

void App::handleShortcuts() {
    ImGuiIO& io = ImGui::GetIO();
    c4dui::runShortcuts(commands_, tools_, kSpaces[workspace]);
    if (io.WantTextInput || c4dui::capturing()) return;
    auto& km = c4dui::look().keymap;                  // second keys, until the person sets one
    if (!km.count("app.redo") && c4dui::keyPressed("Ctrl+Shift+Z")) redo();
    if (!km.count("mod.move") && c4dui::keyPressed("W")) { gizmoOp = 0; showGizmo = true; }
    if (!km.count("mod.rotate") && c4dui::keyPressed("E")) { gizmoOp = 1; showGizmo = true; }
    if (c4dui::keyPressed("Esc") && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) { if (job.running()) job.cancel(scene); else sel = {}; }
    if (c4dui::keyPressed("F12")) showImGuiDemo = !showImGuiDemo;
}

// ------------------------------------------------------------------ menus
void App::fileMenu() {
    auto k = [&](const char* id) { return keyLabel(id); };
    if (ImGui::MenuItem("New Studio", k("app.new").c_str())) newSceneAsk();
    if (ImGui::MenuItem("Open...", k("app.open").c_str())) openSceneDialog();
    if (ImGui::BeginMenu("Open Recent", !recent.empty())) {
        for (auto& r : recent) if (ImGui::MenuItem(r.c_str())) { std::string c = r; leaveScene([this, c] { openScene(c); }); break; }
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem("Open Sample: Le Diamant Noir")) leaveScene([this] { openScene(u8str(u8path(rootDir) / "samples" / "le-diamant-noir.4dcr")); });
    if (ImGui::MenuItem("Save", k("app.save").c_str())) saveScene(false);
    if (ImGui::MenuItem("Save As...", k("app.saveAs").c_str())) saveScene(true);
    ImGui::Separator();
    if (ImGui::MenuItem("Import 3D...", k("app.import").c_str())) importDialog();
    if (ImGui::MenuItem("Import PBR Material Folder...")) importPbrDialog();
    if (ImGui::MenuItem("Load HDRI Environment...")) hdriDialog();
    if (ImGui::BeginMenu("Export")) {
        if (ImGui::MenuItem("Viewport image")) screenshot();
        ImGui::Separator();
        if (ImGui::MenuItem("Still image...")) openRender(0);
        if (ImGui::MenuItem("Video...")) openRender(1);
        if (ImGui::MenuItem("Blender Cycles...")) openRender(2);
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem("Render...", k("app.render").c_str())) openRender();
    ImGui::Separator();
    if (ImGui::BeginMenu("Folders")) {
        auto open = [](const std::string& d) { std::error_code ec; fs::create_directories(u8path(d), ec); openInExplorer(d); };
        if (ImGui::MenuItem("Renders")) open(renderFolder());
        if (ImGui::MenuItem("My materials")) open(library.saveDir());
        if (ImGui::MenuItem("My studios")) open(dataDir("studios"));
        if (ImGui::MenuItem("User settings")) open(userDir);
        ImGui::EndMenu();
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Settings...")) showSettings = true;
    if (ImGui::MenuItem("About 4D CASE RENDERING")) showAbout = true;
    ImGui::Separator();
    if (ImGui::MenuItem("Exit")) requestClose();
}

void App::viewMenu() {
    bool ch = false;
    ch |= ImGui::MenuItem("Browser", nullptr, &showBrowser);
    ch |= ImGui::MenuItem("Properties", nullptr, &showProperties);
    ch |= ImGui::MenuItem("Library", nullptr, &showLibrary);
    ch |= ImGui::MenuItem("Log", nullptr, &showLog);
    ch |= ImGui::MenuItem("MCP", nullptr, &showMcp);
    ImGui::Separator();
    ch |= ImGui::MenuItem("Light and Board Frames", nullptr, &showLightFrames);
    ch |= ImGui::MenuItem("Move / Rotate Gizmo", nullptr, &showGizmo);
    ch |= ImGui::MenuItem("Statistics", nullptr, &showStats);
    ImGui::Separator();
    if (ImGui::MenuItem("Zoom to Fit", keyLabel("app.fit").c_str())) fitView();
    if (ImGui::MenuItem("Home View")) setStandardView(5);
    if (ImGui::MenuItem("Full Screen", keyLabel("app.fullscreen").c_str(), fullscreen_)) toggleFullscreen();
    ImGui::Separator();
    if (ImGui::MenuItem("Reset Panel Layout")) layoutBuilt_ = false;
    if (ch) saveSettings();
}

// ------------------------------------------------------------------ title bar + ribbon
void App::drawTop() {
    using c4dui::col;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float sc = c4dui::look().scale(), h = c4dui::titleHeight();
    topH_ = h + c4dui::ribbonHeight();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(ImVec2(vp->Size.x, topH_));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, c4dui::colv("bg"));
    ImGui::Begin("##top", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                                      ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetWindowPos();
    const float fh = ImGui::GetFontSize();
    const float x = c4dui::titleBrand(dl, p, "4D CASE RENDERING");
    ImGui::SetCursorScreenPos(ImVec2(x, p.y + (h - ImGui::GetFrameHeight()) / 2));
    c4dui::menuButton("File", "##file");
    if (uiShotMenu == "file" && ImGui::GetFrameCount() > 30) { ImGui::OpenPopup("##file"); uiShotMenu.clear(); }
    if (c4dui::beginMenuPopup("##file")) { fileMenu(); c4dui::endMenuPopup(); }
    ImGui::SameLine();
    c4dui::menuButton("View", "##view");
    if (uiShotMenu == "view" && ImGui::GetFrameCount() > 30) { ImGui::OpenPopup("##view"); uiShotMenu.clear(); }
    if (c4dui::beginMenuPopup("##view")) { viewMenu(); c4dui::endMenuPopup(); }
    ImGui::SameLine(0, 10);
    const float bs = std::round(16 * sc), cell = bs + 2 * std::max(3.f, std::round(bs * 0.16f));
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, p.y + (h - cell) / 2));
    if (c4dui::iconButton("save", iconFn(Icon::Save), bs, false, ("Save (" + keyLabel("app.save") + ")").c_str())) saveScene(false);
    ImGui::SameLine(0, 2);
    if (c4dui::iconButton("undo", iconFn(Icon::Undo), bs, false, ("Undo (" + keyLabel("app.undo") + ")").c_str(), !undo_.empty())) undo();
    ImGui::SameLine(0, 2);
    if (c4dui::iconButton("redo", iconFn(Icon::Redo), bs, false, ("Redo (" + keyLabel("app.redo") + ")").c_str(), !redo_.empty())) redo();
    ImGui::SameLine(0, 14);
    // the scene tab
    const float right = p.x + vp->Size.x - 3 * h * 1.3f;     // the window buttons begin here
    {
        const std::string label = scene.name + (dirty_ ? " *" : "");
        const float tx = ImGui::GetCursorScreenPos().x, room = right - 80 * sc - tx;
        const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
        const float w = std::min(ts.x + 34 * sc, std::max(60 * sc, room));
        const ImVec2 a(tx, p.y + 5 * sc), b(tx + w, p.y + h);
        dl->AddRectFilled(a, b, col("panel"));
        dl->AddLine(a, ImVec2(b.x, a.y), col("accent"), 2);
        dl->PushClipRect(a, ImVec2(b.x - 20 * sc, b.y), true);
        dl->AddText(ImVec2(a.x + 10 * sc, a.y + (b.y - a.y - ts.y) / 2), col("text"), label.c_str());
        dl->PopClipRect();
        ImGui::SetCursorScreenPos(a);
        ImGui::InvisibleButton("##tab", ImVec2(w - 20 * sc, b.y - a.y));
        if (ImGui::IsItemHovered() && !scene.filePath.empty()) ImGui::SetTooltip("%s", scene.filePath.c_str());
        ImGui::SetCursorScreenPos(ImVec2(b.x - 20 * sc, a.y + (b.y - a.y - 14 * sc) / 2));
        if (ImGui::InvisibleButton("##x", ImVec2(14 * sc, 14 * sc))) newSceneAsk();
        const ImVec2 xa = ImGui::GetItemRectMin(), xb = ImGui::GetItemRectMax();
        const ImU32 xc = ImGui::IsItemHovered() ? col("accent") : col("textDim");
        const float in = 3 * sc, th = std::max(1.3f, sc);
        dl->AddLine(ImVec2(xa.x + in, xa.y + in), ImVec2(xb.x - in, xb.y - in), xc, th);
        dl->AddLine(ImVec2(xb.x - in, xa.y + in), ImVec2(xa.x + in, xb.y - in), xc, th);
        ImGui::SetCursorScreenPos(ImVec2(b.x + 6, p.y + (h - cell) / 2));
        if (c4dui::iconButton("newtab", [](ImDrawList* d, ImVec2 q, float s, ImU32 base, ImU32) {
                const float t = std::max(1.f, std::round(s * 0.06f)), cx = std::floor(q.x + s * 0.5f) + 0.5f, cy = std::floor(q.y + s * 0.5f) + 0.5f, r = std::round(s * 0.31f);
                d->AddLine(ImVec2(cx - r, cy), ImVec2(cx + r + 0.5f, cy), base, t); d->AddLine(ImVec2(cx, cy - r), ImVec2(cx, cy + r + 0.5f), base, t);
            }, bs, false, ("New studio (" + keyLabel("app.new") + ")").c_str())) newSceneAsk();
    }
    // settings and the window buttons
    ImGui::SetCursorScreenPos(ImVec2(right - 8 - cell - 2, p.y + (h - cell) / 2));
    if (c4dui::iconButton("set", iconFn(Icon::Settings), bs, false, "Settings")) showSettings = true;
    const bool working = job.running() || blender.running();
    c4dui::stateDot(dl, ImVec2(right - 8 - cell - 2 - 12 * sc, p.y + h / 2), col(working ? "accent" : "ok"), working ? "Rendering" : "Ready");
    const int wb = c4dui::windowButtons(dl, ImVec2(p.x + vp->Size.x, p.y), h, maximized);
    if (wb == 1) glfwIconifyWindow(win_);
    if (wb == 2) { if (fullscreen_) toggleFullscreen(); else maximizeWindow(!maximized); }
    if (wb == 3) requestClose();
    // the free part of the title bar moves the window; a double-click maximises
    const ImVec2 m = ImGui::GetIO().MousePos;
    if (ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered() && m.y < p.y + h && resizeEdges_ == 0 && !fullscreen_) {
        if (ImGui::IsMouseDoubleClicked(0)) { maximizeWindow(!maximized); titleDrag_ = false; }
        else if (ImGui::IsMouseClicked(0)) titleDrag_ = true;
    }
    if (!ImGui::IsMouseDown(0)) titleDrag_ = false;
    if (titleDrag_ && ImGui::IsMouseDragging(0, 2.f)) { titleDrag_ = false; beginWindowMove(); }

    // workspaces and tool groups
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h));
    std::string ws = kSpaces[std::clamp(workspace, 0, 2)];
    c4dui::ribbon({kSpaces[0], kSpaces[1], kSpaces[2]}, ws, tools_);
    for (int i = 0; i < 3; ++i) if (ws == kSpaces[i]) workspace = i;
    if (openStudios_) { ImGui::OpenPopup("StudioPicker"); openStudios_ = false; }
    drawStudioPicker();
    c4dui::searchPopup(&showSearch, tools_);
    ImGui::End();
}

void App::toggleFullscreen() {
    if (!fullscreen_) {
        fullWasMax_ = maximized;
        if (!maximized) maximizeWindow(true);        // remembers the normal place
        GLFWmonitor* mon = windowMonitor();
        const GLFWvidmode* v = glfwGetVideoMode(mon);
        if (!v) return;
        int mx, my; glfwGetMonitorPos(mon, &mx, &my);
        glfwSetWindowPos(win_, mx, my); glfwSetWindowSize(win_, v->width, v->height);
        fullscreen_ = true;
    } else {
        fullscreen_ = false;
        if (!fullWasMax_) { maximizeWindow(false); return; }
        int mx, my, mw, mh; glfwGetMonitorWorkarea(windowMonitor(), &mx, &my, &mw, &mh);
        glfwSetWindowPos(win_, mx, my); glfwSetWindowSize(win_, mw, mh);
    }
}

// ------------------------------------------------------------------ viewport: view cube, navigation bar, axes
void App::drawViewCube(const ImVec2& corner) {
    using c4dui::col;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float sc = c4dui::look().scale(), g = c4dui::look().gizmoSize * sc, s = g * 0.27f;
    const ImVec2 c(corner.x - g * 0.62f, corner.y + g * 0.62f), mouse = ImGui::GetIO().MousePos;
    const glm::mat3 R = glm::mat3(viewMatrix());
    auto proj = [&](glm::vec3 v, float* z = nullptr) { glm::vec3 q = R * v; if (z) *z = q.z; return ImVec2(c.x + q.x * s, c.y - q.y * s); };
    const bool inZone = std::hypot(mouse.x - c.x, mouse.y - c.y) < g * 0.55f, free = viewportHovered && !dragOrbit_ && !dragPan_;
    struct Face { glm::vec3 n; const char* label; int view; };
    static const Face faces[6] = {{{0, 0, 1}, "FRONT", 0}, {{0, 0, -1}, "BACK", 1}, {{-1, 0, 0}, "LEFT", 2}, {{1, 0, 0}, "RIGHT", 3}, {{0, 1, 0}, "TOP", 4}, {{0, -1, 0}, "BOTTOM", -1}};
    struct Quad { int i; float z; ImVec2 q[4]; };
    std::vector<Quad> qs;
    for (int i = 0; i < 6; ++i) {
        const glm::vec3 n = faces[i].n, u = std::abs(n.x) > 0.5f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0), w = glm::cross(n, u);
        Quad f; f.i = i; proj(n, &f.z);
        const glm::vec3 k[4] = {n + u + w, n - u + w, n - u - w, n + u - w};
        for (int j = 0; j < 4; ++j) f.q[j] = proj(k[j]);
        qs.push_back(f);
    }
    std::sort(qs.begin(), qs.end(), [](const Quad& a, const Quad& b) { return a.z < b.z; });
    auto inside = [](ImVec2 m, const ImVec2* q) {
        bool in = false;
        for (int i = 0, j = 3; i < 4; j = i++) if (((q[i].y > m.y) != (q[j].y > m.y)) && m.x < (q[j].x - q[i].x) * (m.y - q[i].y) / (q[j].y - q[i].y + 1e-6f) + q[i].x) in = !in;
        return in;
    };
    // corners and edges first, then the faces
    int hoverFace = -1; glm::vec3 hoverDir(0);
    if (cubeDrag_) { hoverFace = cubeFace_; hoverDir = cubeDir_; }
    else if (inZone && free) {
        float best = 7 * sc;
        for (int x = -1; x <= 1; ++x) for (int y = -1; y <= 1; ++y) for (int z = -1; z <= 1; ++z) {
            if ((x != 0) + (y != 0) + (z != 0) < 2) continue;
            float dz; ImVec2 q = proj(glm::vec3(x, y, z), &dz);
            float d = std::hypot(mouse.x - q.x, mouse.y - q.y);
            if (dz > 0 && d < best) { best = d; hoverDir = glm::vec3(x, y, z); }
        }
        if (hoverDir == glm::vec3(0)) for (int k = 5; k >= 0; --k) if (qs[k].z > 0 && inside(mouse, qs[k].q)) { hoverFace = qs[k].i; break; }
    }
    for (auto& f : qs) {
        if (f.z <= 0.01f) continue;
        dl->AddConvexPolyFilled(f.q, 4, col("panel", 0.55f));            // the picture behind can be bright
        dl->AddConvexPolyFilled(f.q, 4, f.i == hoverFace ? col("accent", 0.75f) : col("textDim", 0.22f + 0.38f * (0.35f + 0.65f * f.z)));
        dl->AddPolyline(f.q, 4, col("textDim", 0.9f), ImDrawFlags_Closed, 1.f);
        const char* lab = faces[f.i].label;
        const ImVec2 cc((f.q[0].x + f.q[2].x) / 2, (f.q[0].y + f.q[2].y) / 2), ts = ImGui::CalcTextSize(lab);
        const float k = std::min(0.8f, s * 1.25f / std::max(1.f, ts.x));
        if (f.z > 0.35f) dl->AddText(nullptr, ImGui::GetFontSize() * k, ImVec2(cc.x - ts.x * k / 2, cc.y - ts.y * k / 2), col("text", std::min(1.f, f.z * 1.4f)), lab);
    }
    if (hoverDir != glm::vec3(0)) dl->AddCircleFilled(proj(hoverDir), 5 * sc, col("accent"));
    // home
    const float hs = 15 * sc;
    const ImVec2 hp(c.x - g * 0.55f, c.y - g * 0.55f);
    const bool home = free && !cubeDrag_ && mouse.x >= hp.x && mouse.x <= hp.x + hs && mouse.y >= hp.y && mouse.y <= hp.y + hs;
    drawIcon(dl, Icon::Home, ImVec2(hp.x + hs / 2, hp.y + hs / 2), hs * 0.92f, home ? col("accent") : col("textDim"), home ? col("accent") : col("textDim"));
    if (home) ImGui::SetTooltip("Home view");
    if (home && ImGui::IsMouseClicked(0)) setStandardView(5);
    // drag to orbit, click to turn there
    if (inZone && free && !home && !cubeDrag_ && ImGui::IsMouseClicked(0)) { cubeDrag_ = true; cubeMoved_ = false; cubeFace_ = hoverFace; cubeDir_ = hoverDir; }
    if (cubeDrag_) {
        auto& cam = scene.camera;
        if (ImGui::IsMouseDown(0)) {
            if (ImGui::IsMouseDragging(0, 2.f)) {
                if (!cubeMoved_) pushUndo();
                cubeMoved_ = true;
                const ImVec2 d = ImGui::GetIO().MouseDelta;
                if (d.x != 0 || d.y != 0) {
                    cam.yaw -= d.x * 0.48f; cam.pitch = std::clamp(cam.pitch + d.y * 0.48f, -89.f, 89.9f);
                    scene.touchCam(); interacting = true; lastInteract = glfwGetTime();
                }
            }
        } else {
            cubeDrag_ = false;
            if (!cubeMoved_) {
                glm::vec3 d = cubeDir_ != glm::vec3(0) ? glm::normalize(cubeDir_) : cubeFace_ >= 0 ? faces[cubeFace_].n : glm::vec3(0);
                if (cubeFace_ >= 0 && cubeDir_ == glm::vec3(0) && faces[cubeFace_].view >= 0) setStandardView(faces[cubeFace_].view);
                else if (d != glm::vec3(0)) {
                    pushUndo();
                    if (std::abs(d.x) + std::abs(d.z) > 1e-3f) cam.yaw = glm::degrees(std::atan2(d.x, d.z));
                    cam.pitch = std::clamp(glm::degrees(std::asin(std::clamp(d.y, -1.f, 1.f))), -89.f, 89.9f);
                    fitView();
                }
            }
        }
    }
    overOverlay_ = cubeDrag_ || home || (viewportHovered && inZone);
}

void App::drawNavBar(const ImVec2& cb) {
    using c4dui::col;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float sc = c4dui::look().scale(), is = std::round(18 * sc), bw = is + 2 * std::max(3.f, std::round(is * 0.16f)), gap = 2 * sc;
    const int n = 8;
    const float w = n * bw + (n - 1) * gap + 8 * sc, h = bw + 8 * sc;
    const ImVec2 bp(std::round(cb.x - w / 2), std::round(cb.y - h - 8 * sc)), bq(bp.x + w, bp.y + h);
    dl->AddRectFilled(bp, bq, col("panel", 0.94f));
    dl->AddRect(bp, bq, col("border"));
    ImGui::SetCursorScreenPos(ImVec2(bp.x + 4 * sc, bp.y + 4 * sc));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, 0));
    auto b = [&](const char* id, Icon ic, const std::string& tip, bool act = false) { bool r = c4dui::iconButton(id, iconFn(ic), is, act, tip.c_str()); ImGui::SameLine(); return r; };
    if (b("##nb_home", Icon::Home, "Home view")) setStandardView(5);
    if (b("##nb_fit", Icon::Fit, "Fit   " + keyLabel("app.fit"))) fitView();
    if (b("##nb_mv", Icon::Move, "Move gizmo   " + keyLabel("mod.move"), showGizmo && gizmoOp == 0)) { if (showGizmo && gizmoOp == 0) showGizmo = false; else { showGizmo = true; gizmoOp = 0; } }
    if (b("##nb_rt", Icon::Rotate, "Rotate gizmo   " + keyLabel("mod.rotate"), showGizmo && gizmoOp == 1)) { if (showGizmo && gizmoOp == 1) showGizmo = false; else { showGizmo = true; gizmoOp = 1; } }
    if (b("##nb_frames", Icon::Softbox, "Light and board frames on / off", showLightFrames)) showLightFrames = !showLightFrames;
    if (b("##nb_denoise", Icon::Denoise, "Noise filter on / off", scene.settings.denoise)) scene.settings.denoise = !scene.settings.denoise;
    if (b("##nb_pause", paused ? Icon::Play : Icon::Pause, (paused ? "Resume   " : "Pause   ") + keyLabel("app.pause"), paused)) paused = !paused;
    if (b("##nb_shot", Icon::Screenshot, "Save the viewport image")) screenshot();
    ImGui::NewLine();
    ImGui::PopStyleVar();
    if (viewportHovered && ImGui::IsMouseHoveringRect(bp, bq)) overOverlay_ = true;
}

void App::drawAxes(const ImVec2& corner) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float sc = c4dui::look().scale(), L = 22 * sc;
    const ImVec2 o(corner.x + 36 * sc, corner.y - 36 * sc);
    const glm::mat3 R = glm::mat3(viewMatrix());
    const char* key[3] = {"axisX", "axisY", "axisZ"}; const char* lab[3] = {"X", "Y", "Z"};
    for (int i = 0; i < 3; ++i) {
        glm::vec3 a(0); a[i] = 1; const glm::vec3 q = R * a;
        const ImVec2 e(o.x + q.x * L, o.y - q.y * L);
        dl->AddLine(o, e, c4dui::col(key[i]), std::max(2.f, std::round(1.5f * sc)));
        dl->AddText(ImVec2(e.x + 2, e.y - 7 * sc), c4dui::col(key[i]), lab[i]);
    }
}

}  // namespace cr
