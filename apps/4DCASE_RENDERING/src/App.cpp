#include "App.h"
#include "io/SceneFile.h"
#include "ui/Theme.h"
#include "util/Utf8.h"
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <cmath>
#include <thread>
#include <glm/gtx/component_wise.hpp>
#include "stb_image_write.h"

namespace fs = std::filesystem;
namespace cr {

static double now() { return glfwGetTime(); }

// ------------------------------------------------------------------ Win32 dialogs
static std::wstring widen(const std::string& s) { return u8path(s).wstring(); }
static std::string narrow(const std::wstring& w) { return u8str(fs::path(w)); }

static std::wstring filterW(const char* f) {
    // "Label|*.a;*.b|Label2|*.c" -> double-null separated
    std::wstring w = widen(f);
    for (auto& c : w) if (c == L'|') c = L'\0';
    w.push_back(L'\0'); w.push_back(L'\0');
    return w;
}

std::string openFileDialog(const char* filter, const std::string& title, const std::string& initialDir) {
    wchar_t buf[4096] = L"";
    std::wstring f = filterW(filter), t = widen(title), d = widen(initialDir);
    OPENFILENAMEW ofn{}; ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = GetActiveWindow();
    ofn.lpstrFilter = f.c_str(); ofn.lpstrFile = buf; ofn.nMaxFile = 4096; ofn.lpstrTitle = t.c_str();
    ofn.lpstrInitialDir = d.empty() ? nullptr : d.c_str();
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    return GetOpenFileNameW(&ofn) ? narrow(buf) : std::string();
}

std::string saveFileDialog(const char* filter, const std::string& defName, const std::string& defExt) {
    wchar_t buf[4096] = L"";
    std::wstring dn = widen(c4dfolder::startName(defName));
    wcsncpy(buf, dn.c_str(), 4095);
    std::wstring f = filterW(filter), e = widen(defExt);
    OPENFILENAMEW ofn{}; ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = GetActiveWindow();
    ofn.lpstrFilter = f.c_str(); ofn.lpstrFile = buf; ofn.nMaxFile = 4096; ofn.lpstrDefExt = e.c_str();
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    return GetSaveFileNameW(&ofn) && c4dfolder::picked(narrow(buf)) ? narrow(buf) : std::string();
}

std::string pickFolderDialog(const std::string& title) {
    std::wstring t = widen(title);
    BROWSEINFOW bi{}; bi.lpszTitle = t.c_str(); bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    bi.hwndOwner = GetActiveWindow();
    PIDLIST_ABSOLUTE id = SHBrowseForFolderW(&bi);
    if (!id) return {};
    wchar_t path[MAX_PATH] = L"";
    SHGetPathFromIDListW(id, path);
    CoTaskMemFree(id);
    return narrow(path);
}

void openInExplorer(const std::string& path) {
    std::error_code ec;
    if (fs::is_directory(u8path(path), ec)) ShellExecuteW(nullptr, L"open", widen(path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    else {
        std::wstring args = L"/select,\"" + widen(path) + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    }
}

// ------------------------------------------------------------------ init / shutdown
bool App::init(GLFWwindow* win, const std::string& exe, const std::string& startFile, std::string& err) {
    win_ = win;
    exeDir = exe;
    for (fs::path c : {u8path(exe), u8path(exe) / "..", u8path(exe) / ".." / ".."}) {
        if (fs::exists(c / "resources" / "shaders" / "pathtrace.comp")) { rootDir = u8str(fs::weakly_canonical(c)); break; }
    }
    if (rootDir.empty()) { err = "resources\\shaders not found next to " + exe; return false; }
    resDir = u8str(u8path(rootDir) / "resources");
    wchar_t* appdata = nullptr;
    size_t n = 0;
    _wdupenv_s(&appdata, &n, L"APPDATA");
    fs::path ud = appdata ? fs::path(appdata) / "13STUDIO" / "4DCASE_RENDERING" : u8path(rootDir) / "user";
    free(appdata);
    std::error_code ec;
    fs::create_directories(ud, ec);
    userDir = u8str(ud);
    c4dfolder::setApp("4DCASE_RENDERING", rootDir); c4dfolder::own(userDir);

    ImGuiIO& io = ImGui::GetIO();
    static std::string iniPath = u8str(ud / "layout_v2.ini");
    io.IniFilename = iniPath.c_str();
    layoutBuilt_ = fs::exists(u8path(iniPath));

    float xs = 1, ys = 1;
    glfwGetWindowContentScale(win, &xs, &ys);
    // sizes as in 4D CASE: only the UI scale counts. The first start takes the Windows display scale for it.
    c4dui::look().uiScale = c4dui::snapScale(std::max(1.f, xs));
    fontUI = theme::loadFonts(u8str(u8path(resDir) / "fonts"), &fontBold, &fontMono);

    if (!tracer.init(u8str(u8path(resDir) / "shaders"), err)) return false;
    std::string derr;
    if (!denoiser.init(derr)) log("Denoiser unavailable: " + derr, 1);

    library.userDir = u8str(ud / "materials");
    library.loadBuiltins();
    library.loadUser();

    loadSettings();
    outputFolders();

    std::string first = startFile;
    if (first.empty() && ui.startWithSample) first = u8str(u8path(rootDir) / "samples" / "le-diamant-noir.4dcr");
    if (first.empty()) newScene();
    else if (!openScene(first)) { newScene(); log("Could not open the sample scene; starting empty.", 1); }
    // who controls the app: the server runs with Claude or an open source model and a work folder; a person is asked once (SETTINGS > Control)
    ui.mcpEnabled = c4dui::control().mcp();
    showControl = !scripted && !holdSettings && c4dui::control().wanted();
    if (ui.mcpEnabled) startApi();
    log("4D CASE RENDERING " CR_VERSION " ready. GPU: " + std::string((const char*)glGetString(GL_RENDERER)));
    return true;
}

std::string App::dataDir(const std::string& sub) const { return c4dfolder::place(sub, u8str(u8path(userDir) / u8path(sub))); }
void App::outputFolders() {
    const std::string d = renderFolder();
    still.outPath = u8str(u8path(d) / "render");
    video.outDir = d;
    blenderSet.outPath = u8str(u8path(d) / "cycles.png");
}

void App::shutdown() {
    stopApi();
    if (importThread.joinable()) { if (importProg) importProg->cancel = true; importThread.join(); }
    if (job.running()) job.cancel(scene);
    job.pump(tracer, true);
    blender.cancel(); blender.join();
    saveSettings();
    vpFull.destroy(); vpFast.destroy();
    for (auto& m : library.items) if (m->previewTex) { glDeleteTextures(1, &m->previewTex); m->previewTex = 0; }
    for (auto& m : scene.materials) if (m->previewTex) { glDeleteTextures(1, &m->previewTex); m->previewTex = 0; }
    denoiser.shutdown();
    tracer.shutdown();
}

void App::requestClose() {
    leaveScene([this] { quit_ = true; });
}

// ------------------------------------------------------------------ settings
// Floating windows of 0.8 were stored in the old size: they open in their new size once. The docked panels stay.
static void forgetWindowSizes(const fs::path& ini) {
    std::ifstream in(ini); if (!in) return;
    std::string line, out; bool skip = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line[0] == '[') {
            skip = false;
            for (const char* w : {"[Window][SETTINGS]", "[Window][MATERIAL EDITOR]", "[Window][IMPORT MODEL]", "[Window][RENDER", "[Window][STICKER GRABBER"}) skip |= line.rfind(w, 0) == 0;
        }
        if (!skip) out += line + "\n";
    }
    in.close();
    std::ofstream(ini, std::ios::binary) << out;
}
void App::loadSettings() {
    try {
        std::ifstream f(u8path(userDir) / "settings.json");
        if (!f) return;
        nlohmann::json j; f >> j;
        recent = j.value("recent", std::vector<std::string>{});
        showLibrary = j.value("showLibrary", true); showProperties = j.value("showProperties", true);
        showBrowser = j.value("showBrowser", true); showLog = j.value("showLog", false);
        showLightFrames = j.value("showLightFrames", true);
        showMcp = j.value("showMcp", true); showGizmo = j.value("showGizmo", true); showStats = j.value("showStats", true);
        if (j.contains("ui")) uiFromJson(j["ui"], ui);
        c4dui::control().fromJson(j);
        auto& look = c4dui::look();
        if (j.contains("look")) look.fromJson(j["look"]);
        else if (j.contains("ui")) {                     // settings of 0.8: the theme, the scale and an own accent colour
            const auto& u = j["ui"];
            look.theme = u.value("theme", 0) == 1 ? "light" : "dark";
            look.uiScale = c4dui::snapScale(look.uiScale * u.value("uiScale", 1.f));
            if (u.contains("accent") && u["accent"].is_array() && u["accent"].size() == 3) {
                float a[3]; for (int i = 0; i < 3; ++i) a[i] = u["accent"].at(i).get<float>();
                if (std::abs(a[0] - 240 / 255.f) + std::abs(a[1] - 125 / 255.f) + std::abs(a[2] - 31 / 255.f) > 0.02f)
                    look.dark.c["accent"] = look.light.c["accent"] = c4dui::Col{a[0], a[1], a[2], 1};
            }
            forgetWindowSizes(u8path(userDir) / "layout_v2.ini");
        }
        c4dui::touch(); savedChanges_ = c4dui::changes();
        if (!ui.blenderPath.empty()) _putenv_s("CR_BLENDER", ui.blenderPath.c_str());
        ballSize = j.value("ballSize", 72.f);
    } catch (...) {}
}
void App::saveSettings() {
    if (holdSettings) return;
    savedChanges_ = c4dui::changes();
    try {
        nlohmann::json j;
        j["recent"] = recent; j["showLibrary"] = showLibrary; j["showProperties"] = showProperties;
        j["showBrowser"] = showBrowser; j["showLog"] = showLog; j["showLightFrames"] = showLightFrames; j["ui"] = uiToJson(ui); j["ballSize"] = ballSize;
        j["showMcp"] = showMcp; j["showGizmo"] = showGizmo; j["showStats"] = showStats;
        c4dui::look().toJson(j["look"] = nlohmann::json::object());
        c4dui::control().toJson(j);
        std::ofstream f(u8path(userDir) / "settings.json");
        f << j.dump(1);
    } catch (...) {}
}
void App::addRecent(const std::string& p) {
    recent.erase(std::remove(recent.begin(), recent.end(), p), recent.end());
    recent.insert(recent.begin(), p);
    if (recent.size() > 10) recent.resize(10);
}

void App::log(const std::string& s, int level) {
    logLines.push_back({now(), s, level});
    if (logLines.size() > 500) logLines.pop_front();
    if (level >= 1) showLog = showLog || level >= 2;
}

// ------------------------------------------------------------------ scene actions
void App::newScene() {
    scene = Scene{};
    scene.materials.push_back(std::make_shared<Material>(*library.find("Studio Clay")));
    scene.model.bmin = glm::vec3(-1, 0, -0.5f); scene.model.bmax = glm::vec3(1, 1.2f, 0.5f);
    scene.setupDefaultStudio();
    scene.frameCamera();
    scene.touchGeom(); scene.touchMat();
    sel = {};
    undo_.clear(); redo_.clear();
    dirty_ = false;
}

bool App::openScene(const std::string& path) {
    Scene s; std::string err;
    if (!loadScene(path, s, err)) { log(err, 2); return false; }
    if (job.running()) job.cancel(scene);        // as for a new studio: the picture belongs to the old scene
    for (auto& m : scene.materials) if (m->previewTex) { glDeleteTextures(1, &m->previewTex); m->previewTex = 0; }
    scene = std::move(s);
    // previews belong to this GL context
    for (auto& m : scene.materials) { m->previewTex = 0; m->previewDirty = true; }
    sel = {};
    undo_.clear(); redo_.clear();
    dirty_ = false;
    addRecent(path);
    log("Opened " + path + " (" + std::to_string(scene.model.parts.size()) + " parts, " + std::to_string(scene.model.triCount()) + " triangles)");
    return true;
}

bool App::saveScene(bool saveAs) {
    std::string path = scene.filePath;
    bool sample = path.find("samples") != std::string::npos && fs::path(u8path(path)).parent_path().filename() == "samples";
    if (saveAs || path.empty() || sample) {
        path = saveFileDialog("4D CASE RENDERING scene (*.4dcr)|*.4dcr", scene.name + ".4dcr", "4dcr");
        if (path.empty()) return false;
    }
    std::string err;
    if (!cr::saveScene(path, scene, err)) { log(err, 2); return false; }
    scene.filePath = path;
    scene.name = u8str(u8path(path).stem());
    dirty_ = false;
    addRecent(path);
    log("Saved " + path);
    return true;
}

void App::importModelAsync(const std::string& path, const ImportOptions& opt, bool replace) {
    if (importRunning) { log("An import is already running.", 1); return; }
    if (importThread.joinable()) importThread.join();
    importProg = std::make_unique<ImportProgress>();
    importDone = false;
    importRunning = true;
    importReplaceRunning = replace;
    importError.clear();
    ImportProgress* prog = importProg.get();
    importThread = std::thread([this, path, opt, prog]() {
        Model m; std::string err;
        bool ok = importModel(path, opt, m, err, prog);
        if (ok) {
            // wheels: split rim and tyre so they can take different materials
            std::vector<Part> parts;
            for (auto& p : m.parts) {
                std::string n = p.name; for (auto& c : n) c = (char)std::tolower((unsigned char)c);
                Part rim, tyre;
                if ((n.find("wheel") != std::string::npos || n.find("tire") != std::string::npos || n.find("tyre") != std::string::npos) &&
                    splitWheel(p, 0.72f, rim, tyre)) { parts.push_back(std::move(rim)); parts.push_back(std::move(tyre)); }
                else parts.push_back(std::move(p));
            }
            m.parts = std::move(parts);
            m.computeBounds();
        }
        importResult = std::move(m);
        importError = ok ? std::string() : err;
        importDone = true;
    });
    log("Importing " + path);
}

void App::finishImport() {
    if (importThread.joinable()) importThread.join();
    importRunning = false;
    if (!importError.empty()) { log("Import failed: " + importError, 2); return; }
    pushUndo();
    Model m = std::move(importResult);
    if (importReplaceRunning || scene.model.parts.empty()) {
        for (auto& mt : scene.materials) if (mt->previewTex) { glDeleteTextures(1, &mt->previewTex); mt->previewTex = 0; }
        scene.materials.clear();
        scene.model = Model{};
        scene.model.name = m.name; scene.model.sourcePath = m.sourcePath;
        scene.name = m.name;
        scene.filePath.clear();
    }
    for (auto& p : m.parts) {
        Material mat = guessMaterial(library, p.name, p.importColor);
        int idx = scene.findMaterial(mat.name);
        p.material = idx >= 0 ? idx : scene.addMaterial(mat);
        scene.model.parts.push_back(std::move(p));
    }
    scene.model.computeBounds();
    if (importReplaceRunning) {
        scene.setupDefaultStudio();
        scene.frameCamera();
    }
    scene.touchGeom(); scene.touchMat();
    sel = {Selection::Model, 0};
    markDirty();
    log("Imported " + m.sourcePath + ": " + std::to_string(m.parts.size()) + " parts, " + std::to_string(scene.model.triCount()) + " triangles in the scene");
    for (auto& n : m.importNotes) log(n, n.rfind("Warning", 0) == 0 ? 2 : 0);
}

void App::addLight(LightType t) {
    pushUndo();
    StudioLight l;
    glm::vec3 c = (scene.model.bmin + scene.model.bmax) * 0.5f;
    float L = std::max(glm::compMax(scene.model.bmax - scene.model.bmin), 0.5f);
    l.target = glm::vec3(scene.model.xform * glm::vec4(c, 1));
    l.type = t;
    // place it on the camera side, a little above
    l.azimuth = scene.camera.yaw + 40.f; l.elevation = 30.f; l.distance = 1.4f * L + 0.6f;
    switch (t) {
        case LightType::Softbox: l.name = "Softbox"; l.width = 1.2f * L; l.height = 0.7f * L; l.intensity = 6; l.edgeSoftness = 0.3f; break;
        case LightType::Strip: l.name = "Strip Light"; l.width = 0.2f * L; l.height = 1.0f * L; l.intensity = 14; break;
        case LightType::Board: l.name = "Reflection Board"; l.width = 1.0f * L; l.height = 0.8f * L; l.color = glm::vec3(0.9f); l.azimuth = scene.camera.yaw - 50.f; break;
        case LightType::Flag: l.name = "Black Flag"; l.width = 1.0f * L; l.height = 0.8f * L; l.color = glm::vec3(1); l.azimuth = scene.camera.yaw - 50.f; break;
    }
    l.visibleToCamera = false;
    int n = 1;
    std::string base = l.name;
    for (bool clash = true; clash;) { clash = false; for (auto& o : scene.lights) if (o.name == l.name) { l.name = base + " " + std::to_string(++n); clash = true; } }
    l.updateXform();
    scene.lights.push_back(l);
    scene.touchLights();
    sel = {Selection::Light, (int)scene.lights.size() - 1};
    markDirty();
}

void App::deleteSelection() {
    if (sel.kind == Selection::Decal) { deleteSticker(sel.index); return; }
    if (sel.kind == Selection::Light && sel.index >= 0 && sel.index < (int)scene.lights.size()) {
        pushUndo();
        scene.lights.erase(scene.lights.begin() + sel.index);
        scene.touchLights(); sel = {}; markDirty();
    } else if (sel.kind == Selection::Part && sel.index >= 0 && sel.index < (int)scene.model.parts.size()) {
        pushUndo();
        scene.model.parts[sel.index].visible = false;   // geometry stays (undoable): hide
        scene.touchXform(); markDirty();
        log("Hidden " + scene.model.parts[sel.index].name + " (show it again from the BROWSER)");
    }
}

void App::duplicateSelection() {
    if (sel.kind == Selection::Decal) { duplicateSticker(sel.index); return; }
    if (sel.kind == Selection::Light && sel.index >= 0 && sel.index < (int)scene.lights.size()) {
        pushUndo();
        StudioLight l = scene.lights[sel.index];
        l.name += " copy";
        if (l.aimed) { l.azimuth += 25.f; l.updateXform(); }
        else l.xform = glm::translate(glm::mat4(1), glm::vec3(0.3f, 0, 0)) * l.xform;
        scene.lights.push_back(l);
        scene.touchLights();
        sel = {Selection::Light, (int)scene.lights.size() - 1};
        markDirty();
    }
}

void App::assignMaterial(int partIndex, const Material& m) {
    if (partIndex < 0 || partIndex >= (int)scene.model.parts.size()) return;
    pushUndo();
    int idx = scene.findMaterial(m.name);
    if (idx < 0) {
        Material c = m; c.builtin = false; c.previewTex = 0; c.previewDirty = true;
        idx = scene.addMaterial(c);
    }
    scene.model.parts[partIndex].material = idx;
    scene.touchGeom();   // material ids live in the triangle data
    scene.touchMat();
    markDirty();
    log("Assigned " + m.name + " to " + scene.model.parts[partIndex].name);
}

void App::assignMaterialToSelection(const Material& m) {
    if (sel.kind == Selection::Part) assignMaterial(sel.index, m);
    else if (sel.kind == Selection::Model) {
        pushUndo();
        int idx = scene.findMaterial(m.name);
        if (idx < 0) { Material c = m; c.builtin = false; c.previewTex = 0; idx = scene.addMaterial(c); }
        for (auto& p : scene.model.parts) p.material = idx;
        scene.touchGeom(); scene.touchMat(); markDirty();
    } else log("Select a part first (BROWSER or click it in the viewport), or drag the material ball onto it.", 1);
}

void App::fitView() {
    glm::vec3 lo = glm::vec3(scene.model.xform * glm::vec4(scene.model.bmin, 1));
    glm::vec3 hi = glm::vec3(scene.model.xform * glm::vec4(scene.model.bmax, 1));
    glm::vec3 c = (lo + hi) * 0.5f;
    float r = 0.5f * glm::length(hi - lo);
    if (r < 1e-3f) r = 1;
    float aspect = vpW > 0 && vpH > 0 ? (float)vpW / vpH : 16.f / 9.f;
    float vf = scene.camera.vfov(aspect), hf = 2 * std::atan(std::tan(vf / 2) * aspect);
    float f = std::min(vf, hf);
    scene.camera.target = c;
    scene.camera.dist = r / std::sin(f * 0.5f) * 0.95f;
    scene.camera.focusDist = scene.camera.dist;
    scene.touchCam();
}

void App::setStandardView(int which) {
    pushUndo();
    auto& c = scene.camera;
    switch (which) {
        case 0: c.yaw = 0; c.pitch = 0; break;      // side facing +Z ("front" of the studio)
        case 1: c.yaw = 180; c.pitch = 0; break;
        case 2: c.yaw = -90; c.pitch = 0; break;
        case 3: c.yaw = 90; c.pitch = 0; break;
        case 4: c.yaw = 0; c.pitch = 89.9f; break;
        default: c.yaw = -28; c.pitch = 6; break;
    }
    fitView();
}

void App::applyStudioPreset(int p) {
    pushUndo();
    if (sel.kind == Selection::Light) sel = {};
    buildStudio(scene, p);
    markDirty();
    log("Studio: " + scene.studioName);
}

void App::screenshot() {
    RenderTarget& t = vpFull;
    if (!t.display) return;
    std::vector<uint8_t> px((size_t)t.w * t.h * 4);
    glGetTextureImage(t.display, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)px.size(), px.data());
    std::string path = u8str(u8path(defaultRenderFolder()) / ("viewport_" + timestamp() + ".png"));
    log(stbi_write_png(path.c_str(), t.w, t.h, 4, px.data(), t.w * 4) ? "Viewport saved: " + path : "Could not write " + path);
}

// ------------------------------------------------------------------ undo
StudioState App::capture() const {
    StudioState s;
    for (auto& m : scene.materials) { Material c = *m; c.previewTex = 0; s.materials.push_back(c); }
    for (auto& p : scene.model.parts) s.parts.push_back({p.material, p.visible, p.xform});
    s.lights = scene.lights; s.floor = scene.floor; s.env = scene.env; s.set = scene.set; s.camera = scene.camera;
    s.settings = scene.settings; s.modelXform = scene.model.xform; s.views = scene.views;
    s.decals = scene.decals;
    return s;
}
void App::restore(const StudioState& s) {
    // keep existing preview textures where names match
    std::vector<std::shared_ptr<Material>> mats;
    for (auto& m : s.materials) {
        auto p = std::make_shared<Material>(m);
        p->previewTex = 0; p->previewDirty = true;
        for (auto& old : scene.materials) if (old->name == m.name && old->previewTex) { p->previewTex = old->previewTex; old->previewTex = 0; }
        mats.push_back(p);
    }
    for (auto& old : scene.materials) if (old->previewTex) glDeleteTextures(1, &old->previewTex);
    scene.materials = mats;
    for (size_t i = 0; i < s.parts.size() && i < scene.model.parts.size(); ++i) {
        scene.model.parts[i].material = s.parts[i].material;
        scene.model.parts[i].visible = s.parts[i].visible;
        scene.model.parts[i].xform = s.parts[i].xform;
    }
    scene.lights = s.lights; scene.floor = s.floor; scene.env = s.env; scene.set = s.set; scene.camera = s.camera;
    scene.settings = s.settings; scene.model.xform = s.modelXform; scene.views = s.views;
    scene.decals = s.decals; scene.touchDecals();
    if (sel.kind == Selection::Decal && sel.index >= (int)scene.decals.size()) sel = {};
    scene.model.computeBounds();
    scene.touchGeom(); scene.touchMat(); scene.touchLights(); scene.touchEnv(); scene.touchCam(); scene.touchXform();
    if (sel.kind == Selection::Light && sel.index >= (int)scene.lights.size()) sel = {};
}
void App::pushUndo() {
    undo_.push_back(capture());
    if (undo_.size() > 100) undo_.erase(undo_.begin());
    redo_.clear();
}
void App::undo() {
    if (undo_.empty()) return;
    redo_.push_back(capture());
    restore(undo_.back()); undo_.pop_back();
    markDirty();
}
void App::redo() {
    if (redo_.empty()) return;
    undo_.push_back(capture());
    restore(redo_.back()); redo_.pop_back();
    markDirty();
}

// ------------------------------------------------------------------ previews
void App::updatePreviews() {
    // a few material balls per frame (each ~2 ms)
    int budget = job.running() ? 1 : 3;
    if (showMatEditor && (editMat.previewDirty || !editMat.previewTex)) {
        if (editMat.previewTex && editPreviewSize_ != 224) { glDeleteTextures(1, &editMat.previewTex); editMat.previewTex = 0; }
        tracer.renderPreview(editMat, 224, 96);
        editPreviewSize_ = 224;
        --budget;
    }
    for (auto& m : scene.materials) {
        if (budget <= 0) return;
        if (m->previewDirty || !m->previewTex) { tracer.renderPreview(*m); --budget; }
    }
    for (size_t k = 0; k < library.items.size() && budget > 0; ++k) {
        auto& m = library.items[(previewCursor_ + k) % library.items.size()];
        if (m->previewDirty || !m->previewTex) { tracer.renderPreview(*m); --budget; }
    }
    previewCursor_ = (previewCursor_ + 1) % std::max<size_t>(1, library.items.size());
}

// ------------------------------------------------------------------ drop files
void App::onDrop(const std::vector<std::string>& paths) {
    for (auto& p : paths) {
        std::string ext = u8str(u8path(p).extension());
        for (auto& c : ext) c = (char)std::tolower((unsigned char)c);
        if (ext == ".4dcr" || ext == ".3dcr") { pendingOpen_ = p; return; }
        if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp") {
            if (showGrabber) { loadReference(p); continue; }   // the grabber is open: it is a reference photo
            pendingStickerDrops.push_back({p, ImGui::GetIO().MousePos});
            continue;
        }
        if (ext == ".hdr" || ext == ".exr") { pushUndo(); scene.env.hdriPath = p; scene.touchEnv(); markDirty(); log("HDRI: " + p); continue; }
        std::error_code ec;
        if (fs::is_directory(u8path(p), ec)) {
            Material m; std::string err;
            if (importPbrFolder(p, m, &err)) { library.saveUser(m, &err); log("Added material " + m.name + " to the library"); }
            else log(err, 1);
            continue;
        }
        importPath = p;
        showImport = true;
    }
}

// ------------------------------------------------------------------ viewport rendering
glm::mat4 App::viewMatrix() const { return scene.camera.view(); }
glm::mat4 App::projMatrix(float aspect) const {
    return glm::perspective(scene.camera.vfov(aspect), aspect, 0.01f, 2000.f);
}

void App::updateViewportRender() {
    if (vpW <= 0 || vpH <= 0) return;
    if (job.running()) return;     // the offline job owns the GPU time
    static const bool film = getenv("C4DR_FILM") != nullptr; if (film) return;      // no preview between the pictures of a film
    bool reset = tracer.sync(scene);
    if (std::string w = tracer.takeWarning(); !w.empty()) log(w, 2);
    if (vpFull.w != vpW || vpFull.h != vpH) { vpFull.create(vpW, vpH); reset = true; }
    int dv = std::max(1, ui.previewDivisor);
    int fw = std::max(8, vpW / dv), fh = std::max(8, vpH / dv);
    if (vpFast.w != fw || vpFast.h != fh) vpFast.create(fw, fh);
    if (reset) {
        vpFull.reset(); vpFast.reset();
        ++generation;
        nextDenoiseAt = 8;
        sampleStart = now();
    }
    if (interacting && now() - lastInteract > 0.18) { interacting = false; vpFull.reset(); ++generation; nextDenoiseAt = 8; sampleStart = now(); }
    RenderTarget& t = interacting ? vpFast : vpFull;
    float aspect = (float)vpW / vpH;
    CameraParams cam = CameraParams::from(scene.camera, aspect);
    static int rows = 128, row = 0;
    static uint64_t rowGeneration = 0;      // a reset image starts at the top again, or the rows above keep the old picture
    if (rowGeneration != (uint64_t)generation) { rowGeneration = (uint64_t)generation; row = 0; }
    if (!paused && (interacting || t.spp < scene.settings.viewportMaxSamples)) {
        if (interacting) {
            tracer.bounceOverride = ui.previewBounces;
            tracer.trace(t, scene, cam, 1);
            tracer.bounceOverride = -1;
            row = 0;
        } else {
            // progressive bands sized to ~16 ms of GPU time per frame
            double ms = tracer.stats().lastTraceMs;
            if (ms > 0) {
                if (ms > 20) rows = std::max(16, (int)(rows * 0.8));
                else if (ms < 10) rows = std::min(t.h, (int)(rows * 1.25) + 4);
            }
            int y0 = row, y1 = std::min(t.h, row + rows);
            tracer.trace(t, scene, cam, 1, y0, y1);
            row = y1 >= t.h ? 0 : y1;
            if (row == 0) lastSampleTime = now() - sampleStart;
        }
    }
    // denoise the still image in the background
    if (!interacting && scene.settings.denoise && vpFull.spp >= nextDenoiseAt && !denoiser.busy()) {
        if (denoiser.submit(vpFull, generation)) nextDenoiseAt = std::max(nextDenoiseAt * 4, vpFull.spp + 1);
    }
    if (denoiser.poll(vpFull, generation)) vpFull.denoiseBlend = std::max(vpFull.denoiseBlend, 0.f);
    if (vpFull.hasDenoised && vpFull.denoiseBlend < 1.f) vpFull.denoiseBlend = std::min(1.f, vpFull.denoiseBlend + ImGui::GetIO().DeltaTime * 4.f);
    if (!scene.settings.denoise) vpFull.hasDenoised = false;

    int selId = -100;
    if (sel.kind == Selection::Part) selId = sel.index;
    else if (sel.kind == Selection::Light) { int b = tracer.bufferIndexOfLight(sel.index); if (b >= 0) selId = 0x10000 + b; }
    // few samples and no denoised image yet: an edge-aware blur keeps the preview readable while moving
    int filt = 0;
    if (!ui.previewFilter) filt = 0;
    else if (&t == &vpFast) filt = 1;
    else if (!vpFull.hasDenoised) filt = vpFull.spp < 4 ? 2 : (vpFull.spp < 16 ? 1 : 0);
    tracer.tonemap(t, scene.settings, selId, filt);
}

// ------------------------------------------------------------------ frame
void App::frame() {
    updateWindowResize();
    if (savedChanges_ != c4dui::changes() && !ImGui::IsMouseDown(0)) saveSettings();
    pumpApi();
    if (importRunning && importDone && !job.running()) finishImport();   // a running picture keeps its scene
    if (!pendingOpen_.empty()) { std::string p = pendingOpen_; pendingOpen_.clear(); if (openScene(p)) {} }
    static const bool film = getenv("C4DR_FILM") != nullptr;      // a film that a script draws: long slices, the window may wait
    if (job.running()) job.step(tracer, denoiser, scene, film ? 3000.0 : 40.0);
    job.pump(tracer);
    scene.anchorDecals();
    settleSticker(sel.kind == Selection::Decal ? sel.index : -1);       // the panel and the handles work on it where it is now
    updatePreviews();

    ImGuiIO& io = ImGui::GetIO();
    fps = io.Framerate;

    buildTools();
    handleShortcuts();

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    drawTop();
    const float topH = topH_;
    // ---- dock space for the panels
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x, vp->WorkPos.y + topH));
    ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, vp->WorkSize.y - topH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::Begin("##dockhost", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                            ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGuiID dockId = ImGui::GetID("MainDock");
    if (!layoutBuilt_) {
        layoutBuilt_ = true;
        ImGui::DockBuilderRemoveNode(dockId);
        ImGui::DockBuilderAddNode(dockId, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockId, ImVec2(vp->WorkSize.x, vp->WorkSize.y - topH));
        // the side panels grow with the UI scale, so their rows stay readable
        const float leftW = std::clamp(theme::px(290) / vp->WorkSize.x, 0.17f, 0.28f), rightW = std::clamp(theme::px(335) / vp->WorkSize.x, 0.17f, 0.30f);
        ImGuiID left, rest, right, center, leftBottom, bottom;
        ImGui::DockBuilderSplitNode(dockId, ImGuiDir_Left, leftW, &left, &rest);
        ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, 0.48f, &leftBottom, &left);
        ImGui::DockBuilderSplitNode(rest, ImGuiDir_Right, rightW / (1 - leftW), &right, &center);
        ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.16f, &bottom, &center);
        ImGui::DockBuilderDockWindow("BROWSER", left);
        ImGui::DockBuilderDockWindow("LIBRARY", leftBottom);   // bottom-left, under the browser
        ImGui::DockBuilderDockWindow("PROPERTIES", right);
        ImGui::DockBuilderDockWindow("LOG", bottom);
        ImGui::DockBuilderDockWindow("Viewport", center);
        ImGui::DockBuilderFinish(dockId);
        frontProperties_ = 4;
    }
    ImGui::DockSpace(dockId, ImVec2(0, 0), ImGuiDockNodeFlags_PassthruCentralNode);
    ImGui::End();
    ImGui::PopStyleVar(2);

    drawViewport();
    if (showBrowser) drawBrowser();
    if (showProperties) drawProperties();
    if (showLibrary) drawLibrary();
    if (showLog) drawStatusLog();
    if (showMcp) drawMcp();
    if (frontProperties_ > 0 && --frontProperties_ == 0 && showProperties) ImGui::SetWindowFocus("PROPERTIES");   // MCP shares its place
    if (showImport) drawImportDialog();
    if (showRender || job.running() || blender.running()) drawRenderDialog();
    if (showAbout) drawAbout();
    if (showControl) drawControl();
    if (showMatEditor) drawMaterialEditorWindow();
    if (showSettings) drawSettings();
    if (showGrabber) drawGrabber();
    if (showImGuiDemo) ImGui::ShowDemoWindow(&showImGuiDemo);

    // close confirmation
    if (confirmClose_) { ImGui::OpenPopup("UNSAVED CHANGES"); confirmClose_ = false; }
    if (ImGui::BeginPopupModal("UNSAVED CHANGES", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Save the changes in \"%s\" first?", scene.name.c_str());
        int answer = 0;
        if (theme::accentButton("Save")) answer = 1;
        ImGui::SameLine();
        if (ImGui::Button("Don't save")) answer = 2;
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) answer = 3;
        if (answer) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        if (answer) {
            auto then = std::move(afterConfirm_); afterConfirm_ = nullptr;
            if (answer == 3) glfwSetWindowShouldClose(win_, 0);
            else if ((answer == 2 || saveScene(false)) && then) then();
        }
    }
    // window title
    static std::string lastTitle;
    std::string title = "4D CASE RENDERING - " + scene.name + (dirty_ ? " *" : "");
    if (title != lastTitle) { glfwSetWindowTitle(win_, title.c_str()); lastTitle = title; }
}

// ------------------------------------------------------------------ self test (stability / performance)
bool App::selfTest(std::string& report) {
    c4dfolder::set(false, "");      // the test writes into the settings folder; no server runs with it
    using clk = std::chrono::steady_clock;
    auto ms = [](clk::time_point a) { return std::chrono::duration<double, std::milli>(clk::now() - a).count(); };
    char line[512];
    bool ok = true;
    auto add = [&](const std::string& s) { report += s + "\n"; };
    add(std::string("GPU: ") + (const char*)glGetString(GL_RENDERER) + " | " + (const char*)glGetString(GL_VERSION));
    // 1. scene round trip
    {
        auto t0 = clk::now();
        std::string tmp = u8str(u8path(userDir) / "selftest.4dcr"), err;
        bool s1 = cr::saveScene(tmp, scene, err);
        Scene back; bool s2 = loadScene(tmp, back, err);
        snprintf(line, sizeof line, "scene save/load: %s (%zu parts, %zu tris) %.0f ms", s1 && s2 && back.model.triCount() == scene.model.triCount() ? "OK" : "FAIL",
                 back.model.parts.size(), back.model.triCount(), ms(t0));
        ok &= s1 && s2; add(line);
    }
    // 2. viewport-like progressive rendering at several sizes
    tracer.sync(scene);
    while (tracer.busy()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    tracer.sync(scene);
    for (auto sz : {glm::ivec2(1280, 720), glm::ivec2(1920, 1080), glm::ivec2(2560, 1440)}) {
        RenderTarget t; t.create(sz.x, sz.y);
        CameraParams cam = CameraParams::from(scene.camera, (float)sz.x / sz.y);
        tracer.trace(t, scene, cam, 1); glFinish(); t.reset();
        auto t0 = clk::now();
        int spp = 16;
        int rows = std::max(16, 1600000 / sz.x);
        for (int s = 0; s < spp; ++s) for (int y = 0; y < sz.y; y += rows) tracer.trace(t, scene, cam, 1, y, std::min(sz.y, y + rows));
        glFinish();
        double tr = ms(t0);
        std::vector<float> c, a, n;
        auto t1 = clk::now();
        Denoiser::readTarget(t, c, a, n);
        std::vector<float> out(c.size());
        bool dn = denoiser.denoiseNow(t.w, t.h, c.data(), a.data(), n.data(), out.data(), false);
        double dms = ms(t1);
        // sanity: the image is not black / NaN
        double sum = 0; size_t bad = 0;
        for (float v : out) { if (!std::isfinite(v)) ++bad; else sum += v; }
        snprintf(line, sizeof line, "render %dx%d: %.1f ms/sample (%.1f samples/s), denoise %s %.0f ms, mean %.4f, bad px %zu",
                 sz.x, sz.y, tr / spp, 1000.0 * spp / tr, dn ? "ok" : "FAIL", dms, sum / out.size(), bad);
        ok &= dn && bad == 0 && sum > 0;
        add(line);
        t.destroy();
    }
    // 3. interactive preview cost (1/3 resolution, 4 bounces)
    {
        RenderTarget t; t.create(640, 360);
        CameraParams cam = CameraParams::from(scene.camera, 16.f / 9.f);
        tracer.bounceOverride = 4;
        auto t0 = clk::now();
        for (int i = 0; i < 60; ++i) { scene.camera.yaw += 1; cam = CameraParams::from(scene.camera, 16.f / 9.f); t.reset(); tracer.trace(t, scene, cam, 1); }
        glFinish();
        tracer.bounceOverride = -1;
        scene.camera.yaw -= 60;
        snprintf(line, sizeof line, "orbit preview 640x360: %.1f ms per frame (%.0f fps)", ms(t0) / 60, 60000.0 / ms(t0));
        add(line);
        t.destroy();
    }
    // 4. material ball previews for the whole library
    {
        auto t0 = clk::now();
        for (auto& m : library.items) tracer.renderPreview(*m);
        glFinish();
        snprintf(line, sizeof line, "material balls: %zu in %.0f ms", library.items.size(), ms(t0));
        add(line);
    }
    // 5. offline still + video jobs (small, to exercise the whole path incl. MP4)
    {
        StillSettings st; st.width = 640; st.height = 360; st.samples = 32; st.format = 3;
        st.outPath = u8str(u8path(userDir) / "selftest_still");
        std::string err;
        auto t0 = clk::now();
        bool s = job.startStill(scene, st, err);
        while (s && job.running()) job.step(tracer, denoiser, scene, 200);
        bool exists = fs::exists(u8path(st.outPath + ".png")) && fs::exists(u8path(st.outPath + ".hdr"));
        snprintf(line, sizeof line, "still job 640x360x32: %s %.0f ms %s", exists ? "OK" : "FAIL", ms(t0), err.c_str());
        ok &= exists; add(line);
        VideoSettings vs; vs.width = 640; vs.height = 360; vs.fps = 24; vs.seconds = 1.0f; vs.samplesPerFrame = 8;
        vs.outDir = userDir; vs.baseName = "selftest_video"; vs.motion = 0; vs.pngSequence = true; vs.mp4 = true;
        t0 = clk::now();
        s = job.startVideo(scene, vs, err);
        while (s && job.running()) job.step(tracer, denoiser, scene, 200);
        std::error_code ec;
        auto sz = fs::file_size(u8path(userDir) / "selftest_video.mp4", ec);
        snprintf(line, sizeof line, "video job 24 frames 640x360: %s (mp4 %llu bytes) %.0f ms %s", s && !ec && sz > 1000 ? "OK" : "FAIL",
                 (unsigned long long)(ec ? 0 : sz), ms(t0), (err + job.error()).c_str());
        ok &= s && !ec && sz > 1000; add(line);
    }
    // 6. stress: many scene edits (lights, materials, part moves) with renders in between
    {
        auto t0 = clk::now();
        RenderTarget t; t.create(480, 270);
        CameraParams cam = CameraParams::from(scene.camera, 16.f / 9.f);
        int iterations = 200;
        for (int i = 0; i < iterations; ++i) {
            if (i % 10 == 0) addLight((LightType)(i / 10 % 4));
            if (i % 10 == 5 && !scene.lights.empty()) { sel = {Selection::Light, (int)scene.lights.size() - 1}; deleteSelection(); }
            if (i % 7 == 0 && !scene.model.parts.empty()) assignMaterial(i % scene.model.parts.size(), *library.items[i % library.items.size()]);
            if (i % 13 == 0 && !scene.model.parts.empty()) {
                auto& p = scene.model.parts[i % scene.model.parts.size()];
                p.xform = glm::translate(glm::mat4(1), glm::vec3(0.001f * (i % 3), 0, 0));
                scene.touchXform();
            }
            scene.camera.yaw += 3; scene.touchCam();
            if (tracer.sync(scene)) t.reset();
            tracer.trace(t, scene, cam, 1);
            tracer.tonemap(t, scene.settings, -100);
            if (i % 50 == 0) undo();
        }
        while (tracer.busy()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        tracer.sync(scene);
        glFinish();
        GLenum e = glGetError();
        snprintf(line, sizeof line, "stress: %d edit+render iterations in %.0f ms, GL error 0x%x", iterations, ms(t0), e);
        ok &= e == GL_NO_ERROR;
        add(line);
        t.destroy();
    }
    // 7. Blender Cycles bridge (when Blender is present)
    if (!BlenderBridge::findBlender(rootDir).empty()) {
        if (!scene.filePath.empty()) openScene(scene.filePath);   // undo the stress edits
        if (const char* st = getenv("CR_SELFTEST_STUDIO")) buildStudio(scene, std::atoi(st));
        BlenderSettings b; b.width = 640; b.height = 360; b.samples = 32; b.keepBlend = true;
        b.outPath = u8str(u8path(userDir) / "selftest_cycles.png");
        std::error_code ec; fs::remove(u8path(b.outPath), ec);
        std::string err;
        auto t0 = clk::now();
        bool s = blender.start(scene, b, rootDir, err);
        while (s && blender.running()) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        blender.join();
        bool good = s && blender.succeeded();
        snprintf(line, sizeof line, "blender cycles 640x360x32: %s %.0f ms %s %s", good ? "OK" : "FAIL", ms(t0), err.c_str(), blender.status().c_str());
        if (!good) { std::string lg = blender.log(); add(lg.size() > 3000 ? lg.substr(lg.size() - 3000) : lg); }
        ok &= good; add(line);
    } else add("blender cycles: skipped (Blender not found)");
    add(ok ? "RESULT: PASS" : "RESULT: FAIL");
    return ok;
}


// ------------------------------------------------------------------ studio files ("My studios")
std::vector<std::string> App::userStudios() const {
    std::vector<std::string> out;
    std::error_code ec;
    std::vector<std::string> dirs = {u8str(u8path(userDir) / "studios")};
    if (dataDir("studios") != dirs[0]) dirs.insert(dirs.begin(), dataDir("studios"));
    for (auto& d : dirs) for (auto& e : fs::directory_iterator(u8path(d), ec))
        if (e.path().extension() == ".4dcrstudio" || e.path().extension() == ".3dcrstudio") out.push_back(u8str(e.path()));
    std::sort(out.begin(), out.end());
    return out;
}

bool App::loadStudioFile(const std::string& path) {
    pushUndo();
    std::string err;
    if (!loadStudio(path, scene, err)) { log(err, 2); return false; }
    if (sel.kind == Selection::Light) sel = {};
    markDirty();
    log("Studio loaded: " + path);
    return true;
}

bool App::saveStudioFile(const std::string& path) {
    std::string err;
    if (!saveStudio(path, scene, err)) { log(err, 2); return false; }
    log("Studio saved: " + path);
    return true;
}

void App::rotateStudio(float deg) {
    glm::vec3 lo = glm::vec3(scene.model.xform * glm::vec4(scene.model.bmin, 1)), hi = glm::vec3(scene.model.xform * glm::vec4(scene.model.bmax, 1));
    glm::vec3 c = (lo + hi) * 0.5f; c.y = 0;
    glm::mat4 r = glm::translate(glm::mat4(1), c) * glm::rotate(glm::mat4(1), glm::radians(deg), glm::vec3(0, 1, 0)) * glm::translate(glm::mat4(1), -c);
    for (auto& l : scene.lights) {
        if (l.aimed) { l.azimuth += deg; if (l.azimuth > 180) l.azimuth -= 360; if (l.azimuth < -180) l.azimuth += 360; l.target = glm::vec3(r * glm::vec4(l.target, 1)); l.updateXform(); }
        else l.xform = r * l.xform;
    }
    if (scene.set.mesh) { scene.set.xform = r * scene.set.xform; scene.touchGeom(); }
    scene.env.hdriRotation += deg;
    scene.floor.rotation = std::fmod(scene.floor.rotation + deg, 360.f);
    scene.touchMat(); scene.touchLights(); scene.touchEnv();
    markDirty();
}


// ------------------------------------------------------------------ stickers
bool App::pickAt(ImVec2 mouse, PickResult& out) {
    if (vpW <= 0 || vpH <= 0) return false;
    float fx = (mouse.x - vpPos.x) / std::max(vpSize.x, 1.f), fy = (mouse.y - vpPos.y) / std::max(vpSize.y, 1.f);
    if (fx < 0 || fy < 0 || fx >= 1 || fy >= 1) return false;
    syncForPick(false);
    CameraParams cam = CameraParams::from(scene.camera, (float)vpW / vpH);
    return tracer.pick(scene, cam, vpW, vpH, (int)(fx * vpW), (int)(fy * vpH), out);
}

// Picking reads the model on the graphics card. A command may follow right after a scene was opened or parts were moved: wait
// until that model is there, or the ray meets the old one. A click in the viewport does not wait, it means what is on screen.
void App::syncForPick(bool wait) {
    bool changed = tracer.sync(scene);
    while (wait && tracer.busy()) { std::this_thread::sleep_for(std::chrono::milliseconds(2)); if (!tracer.busy()) changed |= tracer.sync(scene); }
    if (changed) { vpFull.reset(); vpFast.reset(); ++generation; nextDenoiseAt = 8; }
}

bool App::pickRay(glm::vec3 o, glm::vec3 d, PickResult& out) {
    syncForPick(true);
    CameraParams c;
    c.pos = o; c.fwd = glm::normalize(d);
    glm::vec3 up = std::abs(c.fwd.y) > 0.95f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
    c.right = glm::normalize(glm::cross(c.fwd, up)); c.up = glm::cross(c.right, c.fwd);
    c.tanW = c.tanH = 1e-4f; c.lensRadius = 0; c.focusDist = 1;
    return tracer.pick(scene, c, 1, 1, 0, 0, out);
}

void App::beginStickerPlacement(const std::string& image) {
    stickerPlacing = image;
    log("Click on the vehicle to place the sticker (Esc cancels).");
}

bool App::placeSticker(const std::string& image, ImVec2 mouse, int* outIndex) {
    PickResult r;
    if (!pickAt(mouse, r) || r.kind != 1) { log("Place stickers on the vehicle (that spot is not a part).", 1); return false; }
    pushUndo();
    Decal d;
    d.image = image;
    d.name = u8str(u8path(image).stem());
    d.part = r.id;
    d.pos = r.modelPos;
    d.normal = glm::normalize(r.modelNormal);
    // image up = world up as seen in model space (or the camera's up when the surface faces up / down)
    glm::mat3 inv = glm::inverse(glm::mat3(scene.model.xform));
    glm::vec3 up = inv * glm::vec3(0, 1, 0);
    if (std::abs(glm::dot(glm::normalize(up), d.normal)) > 0.9f) up = inv * CameraParams::from(scene.camera, 1.f).up;
    d.up = glm::normalize(up);
    glm::vec3 ext = scene.model.bmax - scene.model.bmin;
    float L = std::max({ext.x, ext.y, ext.z, 0.2f});
    d.aspect = tracer.imageAspect(image);
    d.width = 0.18f * L;
    d.height = d.width / std::max(d.aspect, 0.05f);
    d.depth = std::max(0.01f, 0.03f * L);
    scene.decals.push_back(d);
    scene.touchDecals();
    sel = {Selection::Decal, (int)scene.decals.size() - 1};
    if (outIndex) *outIndex = sel.index;
    markDirty();
    log("Sticker " + d.name + " on " + (r.id >= 0 && r.id < (int)scene.model.parts.size() ? scene.model.parts[r.id].name : std::string("the vehicle")));
    return true;
}

void App::deleteSticker(int i) {
    if (i < 0 || i >= (int)scene.decals.size()) return;
    pushUndo();
    scene.decals.erase(scene.decals.begin() + i);
    scene.touchDecals();
    sel = {};
    markDirty();
}

void App::settleSticker(int i) {
    if (i < 0 || i >= (int)scene.decals.size()) return;
    Decal d;
    if (scene.placedDecal(scene.decals[i], d)) scene.decals[i] = d;
}

void App::duplicateSticker(int i) {
    if (i < 0 || i >= (int)scene.decals.size()) return;
    pushUndo();
    Decal d = scene.decals[i];
    d.name += " copy";
    glm::vec3 u, v, n; d.axes(u, v, n);
    d.pos += u * d.width * 1.05f;   // next to the original, along the surface direction
    scene.decals.push_back(d);
    scene.touchDecals();
    sel = {Selection::Decal, (int)scene.decals.size() - 1};
    markDirty();
}

} // namespace cr
