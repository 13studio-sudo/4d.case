#ifdef _WIN32
#include <array>
#include <cstdlib>
#include <windows.h>
#endif
#include "app/App.h"
#include "ui/UI.h"
#include "ui/ShowOnly.h"
#include "ui/suite/C4dSuite.h"
#include "io/IO.h"
#include "io/Sheet.h"
#include "kernel/Features.h"
#include "kernel/Mesher.h"
#include "core/Log.h"
#include "core/Paths.h"
#include "core/Settings.h"
#include "core/Orient.h"
#include "core/Crash.h"
#include "core/Util.h"
#include "core/Work.h"
#include <atomic>
#include <thread>
#include <chrono>
#include "rec/Recorder.h"
#include "api/Api.h"
#include "app/Agent.h"
#include "app/TestRec.h"
#include "app/Drive.h"
#include "app/McMaster.h"
#include <glad/glad.h>
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_opengl3.h"
#include "ImGuizmo.h"
#include "tools/Tools.h"
#include "stb_image_write.h"
#include <Bnd_Box.hxx>
#include <BRepBndLib.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <TopoDS.hxx>

namespace c4d {

static std::string livePath();   // background mode: picture for 4D CASE HUB
App& App::get() { static App a; return a; }

char App::upAxis() const { return normAxis(tabs.empty() ? S().upAxis : tabs[active]->doc->upAxis); }
static V3 v3of(const double* d) { return V3(d[0], d[1], d[2]); }
V3 App::worldUp() const { return v3of(orientFrame(upAxis()).up); }
void App::homeView(Camera& cam, bool animate) const {
    OrientFrame f = orientFrame(upAxis());
    V3 up = v3of(f.up), right = v3of(f.right), back = v3of(f.back);
    cam.setView(back - right - up * 0.8, up, animate);   // from front-right-top
}
void App::setOrientation(char axis) {
    std::string a(1, axis);
    if (doc().upAxis == a) return;
    doc().upAxis = a; doc().dirty = true;
    homeView(tab().cam); fitView();
    Log::info("Modeling orientation: %s up", a.c_str());
    requestRedraw();
}

// ================================================================ startup
void App::loadFonts() {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    std::string dir = Paths::resources() + "/fonts/";
    ImFontConfig cfg; cfg.OversampleH = 2; cfg.OversampleV = 1;
    ImFont* f = nullptr;
    if (fs::exists(P(dir + "Roboto-Regular.ttf"))) f = io.Fonts->AddFontFromFileTTF((dir + "Roboto-Regular.ttf").c_str(), 15.f, &cfg);
    if (!f) io.Fonts->AddFontDefault();
    // CJK fallback from the system so Chinese file / body names render
    const char* cjk[] = {"C:/Windows/Fonts/msjh.ttc", "C:/Windows/Fonts/msyh.ttc"};
    for (auto* c : cjk) if (fs::exists(c)) { ImFontConfig m; m.MergeMode = true; m.FontNo = 0; io.Fonts->AddFontFromFileTTF(c, 15.f, &m); break; }
    if (fs::exists(P(dir + "Inconsolata-Medium.ttf"))) io.Fonts->AddFontFromFileTTF((dir + "Inconsolata-Medium.ttf").c_str(), 15.f, &cfg);
}

void App::applyTheme() { ui::applyStyle(); }

void App::initImGui() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    io.ConfigDockingWithShift = false;
    if (plat::background()) io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    static std::string ini = Paths::layoutFile();
    io.IniFilename = ini.c_str();
    ImGui_ImplWin32_InitForOpenGL(plat::nativeWindow());
    ImGui_ImplOpenGL3_Init("#version 330");
    loadFonts();
    applyTheme();
}

static const char* frameName();
int App::run() {
    std::string exe = plat::exeDir();
    Paths::init(exe, plat::userDir());
    c4dfolder::setApp("4DCASE", Paths::root()); c4dfolder::own(Paths::user()); c4dfolder::own(Paths::temp());
    Log::setErrorDir(Paths::errors());
    Log::setFileLog(Paths::temp() + "/session.log");
    Crash::install(Paths::errors());
    if (!S().load(Paths::settingsFile())) S().uiScale = c4dui::snapScale(GetDpiForSystem() / 96.f);   // the first start takes the Windows display scale
    S().showStatus = true;   // the AGENT panel is open on every launch
    Log::info("4D CASE %s  |  13STUDIO", C4D_VERSION);
    Log::setContextProvider([this] {
        std::string s;
        if (!tabs.empty()) {
            s += "document: " + doc().name + "\n";
            s += strf("features: %d  marker: %d  branch: %s\n", (int)doc().feats().size(), doc().marker(), doc().br().name.c_str());
            for (auto& f : doc().feats()) s += "  - " + f.name + " [" + f.type + "] " + f.p.dump().substr(0, 300) + (f.error.empty() ? "" : "  ERROR: " + f.error) + "\n";
        }
        s += "tool: " + (tool ? tool->title() : std::string("none")) + "\n";
        s += "sketch: " + std::string(inSketch() ? "yes" : "no") + "\n";
        return s;
    });
    // pending error reports from earlier sessions
    {
        int open = 0; std::error_code ec;
        for (auto& e : fs::directory_iterator(P(Paths::errors()), ec)) {
            std::string t; readFile(U8(e.path()), t);
            if (t.find("--- status ---\nopen") != std::string::npos) open++;
        }
        if (open) Log::warn("%d open error report(s) in temp/error — they will be reviewed in the next dev loop", open);
    }
    for (auto& a : args) if (a.compare(0, 12, "--background") == 0) plat::setBackground(a.size() > 13 ? a.substr(13) : "");   // --background or --background=1700x1100
    if (!plat::createWindow("4D CASE", 1600, 960)) return 1;
    initImGui();
    renderer.init();
    registerTools();
    plat::setCaptionTest([this](int x, int y) {
        if (y >= titleH) return false;
        for (auto& h : captionHoles) if (x >= h.first && x <= h.second) return false;
        // a floating panel (AGENT, TIPS, a dialog) lying over the title bar takes the mouse: drag the panel, not the app
        if (ImGuiContext* g = ImGui::GetCurrentContext()) {
            for (int i = g->Windows.Size - 1; i >= 0; i--) {          // display order, front-most last
                ImGuiWindow* w = g->Windows[i];
                if (!w->WasActive || w->Hidden || (w->Flags & ImGuiWindowFlags_ChildWindow)) continue;
                if (!w->Rect().Contains(ImVec2((float)x, (float)y))) continue;
                return std::string(w->Name) == "##title";
            }
        }
        return true;
    });
    newTab();
    // CASE4D_PORT_OVERRIDE lets a second (test) instance run next to the user's one without touching settings
    if (const char* po = std::getenv("CASE4D_PORT_OVERRIDE")) serverPort = std::atoi(po);
    if (serverPort <= 0) serverPort = S().serverPort;
    Log::info("Ready. S = toolbox search, 1 / 2 = window / freeform selection, File > Tutorial for a tour, Settings > Keyboard for shortcuts.");
    // the start choice (manual, Claude, open source model): asked once, then only when SETTINGS > Control says so. Test instances (CASE4D_PORT_OVERRIDE) and --mcp / --offline skip it.
    bool argMcp = false, argOff = false;
    for (auto& a : args) { if (a == "--mcp") argMcp = true; else if (a == "--offline") argOff = true; }
    if (std::getenv("CASE4D_PORT_OVERRIDE")) argMcp = true;
    if (argOff) startSession(false);
    else if (argMcp && !c4dui::control().mcp()) { Log::warn("MCP needs a work folder: choose Claude or an open source model and a folder in SETTINGS > Control. The server stays off."); startSession(false); if (!plat::background()) showControl = true; }
    else if (argMcp) startSession(true);
    else if (c4dui::control().wanted()) showControl = true;
    else startSession(c4dui::control().mcp());

    double last = nowSec();
    bool running = true;
    while (running) {
        bool busy = redrawFrames > 0 || (tabs.size() && tab().cam.animating) || Recorder::active() || !processes.empty() || api::pending() || agent().running() || testrec::active() || drive::busy();
        running = plat::pump(!busy, 250);
        if (!running) {
            bool dirty = false; for (auto& t : tabs) dirty |= t->doc->dirty;
            if (dirty && !quitConfirmed) {
                running = true; extern void c4dResetQuit(); c4dResetQuit();
                bool asking = false; for (auto& m : modals) asking |= m.title == "QUIT";
                if (!asking) ask("QUIT", "There are unsaved designs. Quit anyway?", {"Quit", "Cancel"},
                                 [this](int b) { if (b == 0) { quitConfirmed = true; plat::requestQuit(); } });
                requestRedraw();
                continue;
            }
            break;
        }
        double now = nowSec(); frameTime = now - last; last = now;
        if (redrawFrames > 0) redrawFrames--;
        if (!Crash::guard("frame", [&] { frame(); })) { static std::string said; if (said != frameName()) { said = frameName(); Log::warn("the frame failed while drawing: %s", said.c_str()); } }
    }
    S().save(Paths::settingsFile());
    api::stopServer();
    if (plat::background()) { std::error_code e2; fs::remove(P(livePath()), e2); }
    Recorder::stop();
    drive::end(*this, "4D CASE closed");
    testrec::shutdown();   // the recorder finishes its file on its own
    agent().stop();
    processes.clear();
    renderer.shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    plat::destroyWindow();
    return 0;
}

// background mode: a small picture of the hidden window for 4D CASE HUB, at most every 4 s, only when something was drawn
static std::string livePath() {
#ifdef _WIN32
    return Paths::temp() + "/live_" + std::to_string(GetCurrentProcessId()) + ".jpg";
#else
    return "";
#endif
}
static void livePicture(unsigned src, int w, int h) {
    static double last = -10; static bool first = true; std::error_code ec;
    if (nowSec() - last < 4 || w < 64 || h < 64) return;
    last = nowSec();
    if (first) {   // pictures of copies that were ended from outside
        first = false; std::vector<fs::path> old;
        for (fs::directory_iterator it(P(Paths::temp()), ec), end; !ec && it != end; it.increment(ec)) { std::string n = U8(it->path().filename()); if (n.compare(0, 5, "live_") == 0) old.push_back(it->path()); }
        for (auto& o : old) fs::remove(o, ec);
    }
    static unsigned fbo = 0, tex = 0; static int tw = 0, th = 0; int W = 720, H = std::max(1, h * W / w);
    if (!fbo) { glGenFramebuffers(1, &fbo); glGenTextures(1, &tex); }
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    if (tw != W || th != H) {
        tw = W; th = H; glBindTexture(GL_TEXTURE_2D, tex); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, src); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    glBlitFramebuffer(0, 0, w, h, 0, H, W, 0, GL_COLOR_BUFFER_BIT, GL_LINEAR);   // upside down: JPG rows start at the top
    glBindFramebuffer(GL_FRAMEBUFFER, fbo); std::vector<unsigned char> px((size_t)W * H * 4); glPixelStorei(GL_PACK_ALIGNMENT, 1); glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data()); glBindFramebuffer(GL_FRAMEBUFFER, 0);
    std::string jpg; stbi_write_jpg_to_func([](void* c, void* d, int n) { ((std::string*)c)->append((char*)d, n); }, &jpg, W, H, 4, px.data(), 82);
    std::string f = livePath(), t = f + ".tmp"; if (writeFile(t, jpg)) fs::rename(P(t), P(f), ec);
}

// ================================================================ frame
static const char* frameIn = "";   // the part of the window that is being drawn: named in the log when a frame fails
static const char* frameName() { return frameIn; }
void App::frame() {
    if (!filmPx && !besideNow) {
    frameIn = "requests";
    byScript = true; processRequests(); byScript = false;
    pollProcesses();
    agent().poll(*this);
    testrec::poll();
    drive::tick(*this);
    }
    if (!besideNow) for (auto& f : plat::droppedFiles()) {
        // a picture dropped on the AGENT panel is attached to the next message
        if (agentPanelHovered && agent().attachFile(f)) continue;
        openInteractive(f);
    }
    if (pendingLayoutReset) { pendingLayoutReset(); pendingLayoutReset = nullptr; }
    if (!besideNow) { auto d = std::move(deferred); deferred.clear(); for (auto& f : d) f(); }

    frameIn = "new frame";
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplWin32_NewFrame();
    if (filmPx) { ImGuiIO& q = ImGui::GetIO(); q.DisplaySize = ImVec2((float)filmW, (float)filmH); q.DeltaTime = (float)filmDt; q.AddMousePosEvent(-FLT_MAX, -FLT_MAX); frameTime = filmDt; }
    ImGui::NewFrame();
    ui::uiRectsNewFrame();
    ImGuizmo::BeginFrame();
    ImGuiIO& io = ImGui::GetIO();
    if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0 || io.MouseDown[0] || io.MouseDown[1] || io.MouseDown[2] || io.InputQueueCharacters.Size) requestRedraw(2);

    for (auto& t : tabs) t->cam.update(frameTime);
    applyCamLock();
    if (!besideNow) mcm::poll(*this);
    handleShortcuts();

    frameIn = "titleBar"; ui::titleBar(*this);
    frameIn = "toolbar"; ui::toolbar(*this);

    // dock host below title bar + toolbar
    ImGuiViewport* vp = ImGui::GetMainViewport();
    float top = titleH + toolbarH;
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x, vp->Pos.y + top));
    ImGui::SetNextWindowSize(ImVec2(vp->Size.x, vp->Size.y - top));
    ImGui::SetNextWindowViewport(vp->ID);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::Begin("##dockhost", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
                 ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar(2);
    ImGuiID dock = ImGui::GetID("MainDock");
    static bool first = true, needLayout = false;
    if (first && !ImGui::DockBuilderGetNode(dock)) needLayout = true;
    const bool wide = vp->Size.x > 640;      // a window that opens minimised is 160 pixels wide: shares taken from it left a BROWSER of 39 pixels
    ImGui::DockSpace(dock, ImVec2(0, 0), ImGuiDockNodeFlags_PassthruCentralNode * 0);
    // layout 1 (0.0.7): slim HISTORY along the bottom, AGENT (was STATUS & COMMAND) at the bottom right - applied once to old layouts
    if (wide && (needLayout || layoutNow || (first && (!fs::exists(P(Paths::layoutFile())) || S().layoutVersion < 2)))) {
        ui::dockLayout(*this, dock, true);
        resetPanelPos = true; S().layoutVersion = 2; needLayout = layoutNow = false;
    }
    if (wide) first = false;
    ImGui::End();

    frameIn = "viewport"; ui::viewport(*this);
    frameIn = "browser"; if (S().showBrowser) ui::browser(*this);
    frameIn = "timeline"; if (S().showTimeline) ui::timeline(*this);
    frameIn = "commandDialog"; ui::commandDialog(*this);
    frameIn = "statusPanel"; if (S().showStatus) ui::statusPanel(*this);
    // TIPS panel removed in 0.0.16
    frameIn = "presentOverlay"; ui::presentOverlay(*this);
    frameIn = "settingsWindow"; if (showSettings) ui::settingsWindow(*this);
    frameIn = "aboutWindow"; if (showAbout) ui::aboutWindow(*this);
    frameIn = "controlWindow"; ui::controlWindow(*this);
    frameIn = "addinsWindow"; if (showAddins) ui::addinsWindow(*this);
    frameIn = "searchPopup"; if (showSearch) ui::searchPopup(*this);
    frameIn = "bomWindow"; if (showBom) ui::bomWindow(*this);
    frameIn = "libraryWindow"; if (showLibrary) ui::libraryWindow(*this);
    frameIn = "paramsWindow"; if (showParams) ui::paramsWindow(*this);
    frameIn = "motionWindow"; if (showMotion) ui::motionWindow(*this);
    frameIn = "makeWindow"; if (showMake) ui::makeWindow(*this);
    frameIn = "materialsWindow"; if (showMaterials) ui::materialsWindow(*this);
    frameIn = "drawingDialog"; if (showDrawingDlg) ui::drawingDialog(*this);
    frameIn = "welcome"; ui::welcome(*this);
    frameIn = "modals"; if (besideNow || (openLog && modals.empty())) ui::busyWindow(*this); else ui::modals(*this);
    if (!showSettings) capturingKey = false;   // Settings > Keyboard closed while waiting for a key
    if (showDemo) ImGui::ShowDemoWindow(&showDemo);

    frameIn = "imgui render";
    ImGui::Render();
    static unsigned filmFbo = 0, filmTex = 0; static int fw = 0, fh = 0;
    const bool off = filmPx || plat::background(); const int offW = filmPx ? filmW : (int)io.DisplaySize.x, offH = filmPx ? filmH : (int)io.DisplaySize.y;   // a hidden window has no pixels of its own
    if (off && offW > 0 && offH > 0) {
        if (!filmFbo) { glGenFramebuffers(1, &filmFbo); glGenTextures(1, &filmTex); }
        if (fw != offW || fh != offH) {
            fw = offW; fh = offH; glBindTexture(GL_TEXTURE_2D, filmTex); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, fw, fh, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glBindFramebuffer(GL_FRAMEBUFFER, filmFbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, filmTex, 0);
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, off ? filmFbo : 0);
    glViewport(0, 0, (int)io.DisplaySize.x, (int)io.DisplaySize.y);
    Col bg = S().pal().get("bg");
    glClearColor(bg.r, bg.g, bg.b, 1); glClear(GL_COLOR_BUFFER_BIT);
    frameIn = "draw data";
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    if (filmPx) {
        filmPx->resize((size_t)filmW * filmH * 4); glReadPixels(0, 0, filmW, filmH, GL_RGBA, GL_UNSIGNED_BYTE, filmPx->data()); glBindFramebuffer(GL_FRAMEBUFFER, 0);
        size_t st = (size_t)filmW * 4; std::vector<unsigned char> t(st); unsigned char* q = filmPx->data();
        for (int y = 0; y < filmH / 2; y++) { memcpy(t.data(), q + y * st, st); memcpy(q + y * st, q + (filmH - 1 - y) * st, st); memcpy(q + (filmH - 1 - y) * st, t.data(), st); }
        renderer.collectGarbage(); return;
    }
    drive::afterRender(*this);
    if (off && offW > 0 && offH > 0) livePicture(filmFbo, offW, offH);
    plat::swap();
    Recorder::frameTick();
    static int gc = 0; if (++gc % 120 == 0) renderer.collectGarbage();
    // window title
    std::string t = "4D CASE - " + doc().name + (doc().dirty ? " *" : "");
    static std::string lastT; if (t != lastT) { plat::setTitle(t); lastT = t; }
}

bool App::uiFrame(int w, int h, double dt, std::vector<unsigned char>& rgba) {
    filmW = w; filmH = h; filmDt = dt; filmPx = &rgba; redrawFrames = std::max(redrawFrames, 2); rgba.clear();
    try { frame(); } catch (...) { filmPx = nullptr; throw; }
    filmPx = nullptr; return !rgba.empty();
}

// ================================================================ shortcuts
const std::vector<std::pair<std::string, int>>& keyNames() {
    static std::vector<std::pair<std::string, int>> t;
    if (t.empty()) {
        for (int i = 0; i < 26; i++) t.push_back({std::string(1, (char)('A' + i)), ImGuiKey_A + i});
        for (int i = 0; i < 10; i++) t.push_back({std::string(1, (char)('0' + i)), ImGuiKey_0 + i});
        for (int i = 0; i < 12; i++) t.push_back({"F" + std::to_string(i + 1), ImGuiKey_F1 + i});
        std::pair<const char*, int> more[] = {
            {"`", ImGuiKey_GraveAccent}, {"/", ImGuiKey_Slash}, {"-", ImGuiKey_Minus}, {"=", ImGuiKey_Equal}, {"[", ImGuiKey_LeftBracket},
            {"]", ImGuiKey_RightBracket}, {";", ImGuiKey_Semicolon}, {"'", ImGuiKey_Apostrophe}, {",", ImGuiKey_Comma}, {".", ImGuiKey_Period},
            {"\\", ImGuiKey_Backslash}, {"Space", ImGuiKey_Space}, {"Del", ImGuiKey_Delete}, {"Insert", ImGuiKey_Insert}, {"Home", ImGuiKey_Home},
            {"End", ImGuiKey_End}, {"PageUp", ImGuiKey_PageUp}, {"PageDown", ImGuiKey_PageDown}, {"Backspace", ImGuiKey_Backspace},
            {"Left", ImGuiKey_LeftArrow}, {"Right", ImGuiKey_RightArrow}, {"Up", ImGuiKey_UpArrow}, {"Down", ImGuiKey_DownArrow},
            {"Esc", ImGuiKey_Escape}, {"Enter", ImGuiKey_Enter}, {"Tab", ImGuiKey_Tab}};
        for (auto& m : more) t.push_back({m.first, m.second});
    }
    return t;
}

bool keyMatches(const std::string& key) {
    if (key.empty()) return false;
    ImGuiIO& io = ImGui::GetIO();
    bool ctrl = false, shift = false, alt = false;
    std::string k = key;
    for (;;) {
        if (startsWith(k, "Ctrl+")) { ctrl = true; k = k.substr(5); }
        else if (startsWith(k, "Shift+")) { shift = true; k = k.substr(6); }
        else if (startsWith(k, "Alt+")) { alt = true; k = k.substr(4); }
        else break;
    }
    if (io.KeyCtrl != ctrl || io.KeyShift != shift || io.KeyAlt != alt) return false;
    if (k == "Delete") k = "Del";
    if (k.size() == 1) k = std::string(1, (char)toupper(k[0]));
    for (auto& n : keyNames()) if (n.first == k) return ImGui::IsKeyPressed((ImGuiKey)n.second, false);
    return false;
}

const std::vector<AppShortcut>& appShortcuts() {
    static const std::vector<AppShortcut> v = {
        {"app.undo", "Undo", "Ctrl+Z"}, {"app.redo", "Redo", "Ctrl+Y"}, {"app.save", "Save", "Ctrl+S"}, {"app.saveAs", "Save As", "Ctrl+Shift+S"},
        {"app.new", "New design", "Ctrl+N"}, {"app.open", "Open", "Ctrl+O"}, {"app.close", "Close design tab", "Ctrl+W"},
        {"app.fit", "Zoom to fit", "F6"}, {"app.fullscreen", "Full screen", "Ctrl+Shift+F"}, {"app.record", "Screen recording", "Ctrl+Shift+R"},
        {"app.command", "Command line", "`"}, {"app.search", "Toolbox search", "S"}, {"app.addins", "Scripts and add-ins", "Shift+S"},
        {"app.visibility", "Show / hide selected bodies", "V"}, {"app.hide", "Hide selected bodies", "H"}, {"app.group", "Group selected bodies", "Ctrl+G"}, {"app.tutorial", "Tutorial", ""}};
    return v;
}

std::string appKey(const std::string& id) {
    auto it = S().keymap.find(id);
    if (it != S().keymap.end()) return it->second;
    for (auto& a : appShortcuts()) if (a.id == id) return a.def;
    return "";
}

std::string toolHotkeyLabel(const ToolDef& d) {
    auto it = S().keymap.find(d.id);
    return it != S().keymap.end() ? it->second : d.key;
}

void App::handleShortcuts() {
    ImGuiIO& io = ImGui::GetIO();
    if (besideNow || io.WantTextInput || !modals.empty() || (showWelcome && welcomeFocused) || capturingKey) return;
    auto K = [](const char* id) { return keyMatches(appKey(id)); };
    bool redoAlias = !S().keymap.count("app.redo") && keyMatches("Ctrl+Shift+Z");      // second default, until remapped
    bool cmdAlias = !S().keymap.count("app.command") && keyMatches("/");
    if (K("app.undo")) { undo(); return; }
    if (K("app.redo") || redoAlias) { redo(); return; }
    if (K("app.save")) { saveDoc(false); return; }
    if (K("app.saveAs")) { saveDoc(true); return; }
    if (K("app.new")) { newTab(); return; }
    if (K("app.open")) { std::string p = plat::openDialog("4D CASE design|*.case|All supported|*.case;*.step;*.stp;*.iges;*.igs;*.x_t;*.xmt_txt;*.brep;*.stl;*.obj;*.fbx;*.blend;*.dxf;*.dwg", "Open"); if (!p.empty()) deferred.push_back([this, p] { openInteractive(p); }); return; }
    if (K("app.close")) { closeTab(active); return; }
    if (K("app.fullscreen")) { plat::setFullscreen(!plat::isFullscreen()); return; }
    if (K("app.record")) { if (Recorder::active()) Recorder::stop(); else Recorder::start(Paths::videos()); return; }
    if (K("app.fit")) { fitView(); return; }
    if (K("app.group")) {   // Ctrl+G: the selected bodies become a new group
        std::vector<int> ids; for (auto& s : sel()) if (s.kind == PK::Body) ids.push_back(s.owner);
        if (!ids.empty()) Log::info("bodies grouped as %s", groupBodies(ids).c_str());
        return;
    }
    if (K("app.tutorial")) { showWelcome = true; welcomePage = 0; return; }
    if (K("app.command") || cmdAlias) { S().showStatus = true; focusCmd = true; return; }
    // Ctrl+V with a picture on the clipboard (screenshot, copied image, image files): attach it to the next AGENT message
    if (!agentPanelFocused && keyMatches("Ctrl+V") && agent().pasteClipboard()) { S().showStatus = true; agentShowChat = true; focusCmd = true; return; }
    if (keyMatches("Esc")) {
        if (tool) endTool(false);
        else if (!sel().empty()) clearSelection();
        else if (inSketch()) finishSketch(true);
        return;
    }
    if (keyMatches("Enter") && tool) { if (tool->ok(*this)) endTool(true); return; }
    // Enter with no active command repeats the last one (never while a menu or focused control owns Enter)
    if (keyMatches("Enter") && !io.NavVisible && !showSearch && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
        const ToolDef* d = findTool(lastTool);
        bool sketchTool = d && d->ws == "SKETCH";
        if (d && d->make && d->implemented && sketchTool == inSketch() && (sketchTool || d->ws == tab().workspace || d->ws == "SOLID")) { startTool(d->id); return; }
    }
    // form: 1 / 2 / 3 switch the smooth preview of the selected forms (cage / smooth + cage / smooth)
    if (inForm() && !io.KeyCtrl && !io.KeyAlt && !io.KeyShift && (!tool || !tool->wantsDigits())) {
        for (int lv = 1; lv <= 3; lv++)
            if (ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_0 + lv), false) || ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_Keypad0 + lv), false)) {
                setFormDisplay(lv); ImGui::GetIO().InputQueueCharacters.resize(0); return;
            }
    }
    if (tool && !io.KeyCtrl) {
        for (ImGuiKey k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; k = (ImGuiKey)(k + 1))
            if (ImGui::IsKeyPressed(k, false) && tool->onKey(*this, k)) return;
    }
    // a number typed while a tool panel is open goes into its first number field (no click on the field needed)
    if (tool && tool->hasPanel() && S().showCommandDialog && !io.KeyCtrl && !io.KeyAlt) {
        char c = 0;
        for (int i = 0; i < 10 && !c; i++)
            if (ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_0 + i), false) || ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_Keypad0 + i), false)) c = (char)('0' + i);
        if (!c && (ImGui::IsKeyPressed(ImGuiKey_Period, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadDecimal, false))) c = '.';
        if (!c && (ImGui::IsKeyPressed(ImGuiKey_Minus, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract, false))) c = '-';
        if (c && !io.KeyShift) { W::typeAhead(c); ImGui::GetIO().InputQueueCharacters.resize(0); requestRedraw(); return; }
    }
    auto T = [](const char* id) { const ToolDef* d = findTool(id); return d && keyMatches(toolHotkeyLabel(*d)); };
    if (K("app.search")) { showSearch = true; return; }
    if (K("app.addins")) { showAddins = true; return; }
    if (T("sel.window") && !inForm()) { selectionMode = "window"; Log::info("Window selection"); return; }
    if (T("sel.freeform") && !inForm()) { selectionMode = "freeform"; Log::info("Freeform selection"); return; }
    if (K("app.visibility")) {   // toggle visibility of selected bodies
        auto ids = selectedBodies(); if (!ids.empty()) { for (int id : ids) call("body.visible", {{"id", id}, {"toggle", true}}); return; }
    }
    if (K("app.hide") && !ui::selectedBodyIds(*this).empty()) { ui::hideBodies(*this, ui::selectedBodyIds(*this)); return; }
    if (T("sk.construction") && inSketch()) { runAction("sk.construction"); return; }
    if (T("so.delete")) { runAction("so.delete"); return; }
    for (auto& d : toolDefs()) {
        std::string k = toolHotkeyLabel(d);
        if (k.empty() || S().hiddenTools.count(d.id)) continue;
        bool sketchTool = d.ws == "SKETCH";
        if (sketchTool != inSketch() && d.id != "sketch.create") continue;
        if (!sketchTool && d.ws != tab().workspace && d.ws != "SOLID") continue;
        if (keyMatches(k)) { if (d.make) startTool(d.id); else runAction(d.id); return; }
    }
    // sketch shortcuts (C, L, R, ...) outside a sketch ask for a plane first, then start that tool
    if (!inSketch()) for (auto& d : toolDefs()) {
        if (d.ws != "SKETCH" || !d.make || S().hiddenTools.count(d.id)) continue;
        std::string k = toolHotkeyLabel(d);
        if (!k.empty() && keyMatches(k)) { startTool(d.id); return; }
    }
}

void App::undo() {
    if (inSketch()) { auto* s = sketch(); if (!s->undo.empty()) { s->redo.push_back(s->data.toJson().dump()); s->data.fromJson(json::parse(s->undo.back())); s->undo.pop_back(); sketchChanged(); } return; }
    if (auto* f = form()) {
        if (tool && !tool->undoKeepsTool()) endTool(false);
        if (f->undo.empty()) { Log::info("Nothing to undo in this form"); return; }
        f->redo.push_back(formSnapshot()); formRestore(f->undo.back()); f->undo.pop_back();
        if (tool) tool->onSelection(*this);
        Log::cmd("undo"); return;
    }
    if (tool) endTool(false);
    if (doc().undo()) { afterModelChange(); Log::cmd("undo"); }
}
void App::redo() {
    if (inSketch()) { auto* s = sketch(); if (!s->redo.empty()) { s->undo.push_back(s->data.toJson().dump()); s->data.fromJson(json::parse(s->redo.back())); s->redo.pop_back(); sketchChanged(); } return; }
    if (auto* f = form()) {
        if (tool && !tool->undoKeepsTool()) endTool(false);
        if (f->redo.empty()) return;
        f->undo.push_back(formSnapshot()); formRestore(f->redo.back()); f->redo.pop_back();
        if (tool) tool->onSelection(*this);
        Log::cmd("redo"); return;
    }
    if (doc().redo()) { afterModelChange(); Log::cmd("redo"); }
}

// ================================================================ documents
DocTab& App::newTab(const std::string& name) {
    auto t = std::make_unique<DocTab>();
    t->doc = std::make_unique<Document>();
    int n = 1; for (auto& x : tabs) if (startsWith(x->doc->name, "Untitled")) n++;
    t->doc->name = name.empty() ? strf("Untitled%s", n > 1 ? strf(" %d", n).c_str() : "") : name;
    t->doc->initOrientation(S().upAxis);
    t->cam.persp = S().perspective;
    t->cam.dist = 250;
    tabs.push_back(std::move(t));
    if (tool) endTool(false);
    active = (int)tabs.size() - 1;
    homeView(tab().cam, false);
    requestRedraw();
    return *tabs.back();
}

bool App::openFile(const std::string& path) {
    for (size_t i = 0; i < tabs.size(); i++) if (tabs[i]->doc->path == path) { active = (int)i; return true; }
    auto t = std::make_unique<DocTab>();
    t->doc = std::make_unique<Document>();
    std::string err, failed; const double t0 = nowSec();
    // The file is read, built and meshed beside the window. The window shows an empty design of that name meanwhile: it never touches the
    // shapes, meshes and parameters the worker is making
    if (tool) endTool(false);
    const int before = active; auto wait = std::make_unique<DocTab>(); wait->doc = std::make_unique<Document>(); wait->doc->name = fileStem(path); wait->cam.persp = S().perspective; homeView(wait->cam, false);
    tabs.push_back(std::move(wait)); active = (int)tabs.size() - 1;
    Document* d = t->doc.get(); bool ok = false;
    const bool ran = besideWindow("OPENING " + fileName(path), [&] {
        if (!d->load(path, &err)) return;
        ModelState& st = const_cast<ModelState&>(d->state()); if (work::stopped()) return;
        ensureMeshes(st.bodies);
        for (auto& b : st.bodies) if (b.visible && !b.meshOnly && !b.mesh && !work::stopped()) { work::Item line("Meshing " + b.name); work::step("Meshing " + b.name, 0.98f); ensureMesh(b); }
        ok = true;
    }, failed);
    tabs.pop_back(); active = std::clamp(before, 0, (int)tabs.size() - 1);
    if (failed == "canceled") { Log::info("Opening %s canceled", path.c_str()); return false; }
    if (!ran || !ok) { if (err.empty()) err = failed.empty() ? "cannot open the file" : failed; if (!ran) work::add("Opening " + fileName(path), false, err); Log::error("Open %s: %s", path.c_str(), err.c_str()); return false; }
    t->cam.persp = S().perspective;
    // replace a pristine untitled tab
    if (tabs.size() == 1 && tabs[0]->doc->feats().empty() && !tabs[0]->doc->dirty && tabs[0]->doc->path.empty()) tabs.clear();
    tabs.push_back(std::move(t));
    active = (int)tabs.size() - 1;
    homeView(tab().cam, false);
    doc().state();
    fitView(false);
    work::add(strf("Opened: %d bodies, %d steps", (int)doc().state().bodies.size(), (int)doc().feats().size()));
    Log::info("Opened %s in %.1f s", path.c_str(), nowSec() - t0);
    return true;
}

bool App::saveDoc(bool saveAs) {
    if (inSketch()) finishSketch(true);
    std::string p = doc().path;
    if (saveAs || p.empty()) {
        p = plat::saveDialog("4D CASE design|*.case", doc().name + ".case", "Save design");
        if (p.empty()) return false;
    }
    std::string err;
    if (!doc().save(p, &err)) { Log::error("Save failed: %s", err.c_str()); return false; }
    Log::info("Saved %s", p.c_str());
    return true;
}

void App::ask(const std::string& title, const std::string& text, std::vector<std::string> buttons, std::function<void(int)> done,
              std::function<void()> body) {
    modals.push_back({title, text, std::move(buttons), std::move(done), std::move(body)});
    requestRedraw();
}

void App::closeTab(int i, bool confirmed) {
    if (i < 0 || i >= (int)tabs.size()) return;
    if (tabs[i]->doc->dirty && !confirmed) {
        Document* d = tabs[i]->doc.get();
        ask("CLOSE DESIGN", "Close '" + d->name + "' without saving?", {"Close", "Cancel"}, [this, d](int b) {
            if (b != 0) return;
            for (size_t k = 0; k < tabs.size(); k++) if (tabs[k]->doc.get() == d) { closeTab((int)k, true); break; }
        });
        return;
    }
    if (i == active && tool) endTool(false);
    tabs.erase(tabs.begin() + i);
    if (tabs.empty()) newTab();
    active = std::min(active, (int)tabs.size() - 1);
}

App::ImportOpts App::defaultImportOpts(const std::string& ext) {
    ImportOpts o;
    o.fileUp = ext == "obj" ? 'Y' : 'Z';   // OBJ is usually Y up; CAD exchange formats and STL are usually Z up
    if (ext == "fbx" || ext == "blend") o.units = "from file";   // the readers turn the file's axes to Z up
    auto up = S().importPrefs.find(ext + ".up");
    if (up != S().importPrefs.end()) o.fileUp = normAxis(up->second);
    auto un = S().importPrefs.find(ext + ".units");
    if (un != S().importPrefs.end()) o.units = un->second;
    return o;
}

static double unitScale(const std::string& u) { return u == "cm" ? 10.0 : u == "m" ? 1000.0 : u == "in" ? 25.4 : 1.0; }

// X / Y / Z radio row; returns true when changed
static bool axisRadio(const char* label, const char* id, char& axis) {
    ImGui::TextUnformatted(label);
    ImGui::SameLine(170 * S().uiScale);
    bool ch = false;
    const char ax[] = {'X', 'Y', 'Z'};
    for (int i = 0; i < 3; i++) {
        if (i) ImGui::SameLine();
        std::string l = std::string(1, ax[i]) + " up##" + id;
        if (ImGui::RadioButton(l.c_str(), axis == ax[i])) { axis = ax[i]; ch = true; }
    }
    return ch;
}

void App::importInteractive(const std::string& path) {
    std::string e = fileExt(path);
    // closed formats: say so up front instead of a log line after the options dialog
    if (e == "x_b" || e == "xmt_bin" || e == "sldprt" || e == "sldasm" || e == "ipt" || e == "prt") {
        bool ps = e[0] == 'x';
        ask(ps ? "BINARY PARASOLID FILE" : "NATIVE CAD FILE",
            std::string(ps ? "This is a binary Parasolid file (.x_b). 4D CASE reads the text form of Parasolid (.x_t)."
                           : "This is a native file of another CAD program; its format is closed, so 4D CASE cannot read it.") +
            "\n\nIn the program that made the file, export STEP (.step / .stp), Parasolid text (.x_t) or IGES, and open that here: STEP and .x_t keep the exact solid geometry.",
            {"OK"}, [](int) {});
        return;
    }
    bool is3D = e != "dxf" && e != "dwg";
    if (!is3D) { importFile(path, defaultImportOpts(e)); return; }
    bool mesh = e == "stl" || e == "obj" || e == "fbx" || e == "blend";
    bool scene = e == "fbx" || e == "blend";      // units and axes come from the file; the units can be overridden
    auto o = std::make_shared<ImportOpts>(defaultImportOpts(e));
    ask("IMPORT OPTIONS", fileName(path), {"Import", "Cancel"}, [this, path, o, e, mesh](int b) {
        if (b != 0) return;
        S().importPrefs[e + ".up"] = std::string(1, o->fileUp);
        if (mesh) S().importPrefs[e + ".units"] = o->units;
        auto opt = *o; deferred.push_back([this, path, opt] { importFile(path, opt); });      // not inside this frame: the box with the progress needs frames of its own
    }, [this, o, mesh, scene] {
        ImGui::TextDisabled("This design is %c up", upAxis());
        ImGui::Spacing();
        axisRadio("File orientation", "imp", o->fileUp);
        if (mesh) {
            const char* us[] = {"mm", "cm", "m", "in", "from file"};
            int nu = scene ? 5 : 4;
            int cur = 0; for (int i = 0; i < nu; i++) if (o->units == us[i]) cur = i;
            ImGui::TextUnformatted("File units");
            ImGui::SameLine(170 * S().uiScale);
            ImGui::SetNextItemWidth(120 * S().uiScale);
            if (ImGui::Combo("##impunits", &cur, us, nu)) o->units = us[cur];
            if (scene) ImGui::TextDisabled("FBX / Blender: axes are read from the file (shown Z up), units too unless you pick one.");
        }
        if (o->fileUp != upAxis()) ImGui::TextDisabled("The model is turned 90 deg so its %c axis points up (%c).", o->fileUp, upAxis());
    });
}

void App::openInteractive(const std::string& path) {
    if (fileExt(path) != "case") { importInteractive(path); return; }
    if (!openFile(path)) return;
    Document* d = &doc();
    auto ax = std::make_shared<char>(normAxis(d->upAxis));
    ask("OPEN OPTIONS", fileName(path), {"OK", "Cancel"}, [this, d, ax](int b) {
        if (b != 0) return;
        for (size_t k = 0; k < tabs.size(); k++) if (tabs[k]->doc.get() == d) { active = (int)k; setOrientation(*ax); break; }
    }, [ax] {
        axisRadio("Modeling orientation", "open", *ax);
        ImGui::TextDisabled("Changes the view (top, ground grid, view cube); geometry is not moved.");
    });
}

bool App::besideWindow(const std::string& title, const std::function<void()>& job, std::string& err) {
    ImGuiContext* g = ImGui::GetCurrentContext();
    if (besideNow || filmPx || !g || g->WithinFrameScope) return Crash::guard(title.c_str(), job, &err);
    work::begin(title); besideNow = true; openLog = !byScript; openTitle = title;
    std::atomic<bool> done{false}; bool ok = false;
    std::thread th([&] { ok = Crash::guard(title.c_str(), job, &err); done = true; plat::wake(); });
    while (!done) {
        if (!plat::pump(true, 40)) { work::stop(); std::this_thread::sleep_for(std::chrono::milliseconds(20)); }      // the window is being closed: stop first, the main loop does the rest
        if (!Crash::guard("frame", [&] { frame(); })) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    th.join(); besideNow = false;
    if (work::stopped()) { ok = false; err = "canceled"; }
    work::end(); requestRedraw(3);
    return ok;
}

bool App::importFile(const std::string& path) { return importFile(path, defaultImportOpts(fileExt(path))); }

bool App::importFile(const std::string& path, const ImportOpts& opt) {
    // orientation: turn the file's up axis onto the design's up axis (90 deg about their cross product)
    json rot = nullptr;
    char du = upAxis();
    if (opt.fileUp != du) {
        auto vec = [](char a) { return a == 'X' ? gp_Vec(1, 0, 0) : a == 'Y' ? gp_Vec(0, 1, 0) : gp_Vec(0, 0, 1); };
        gp_Vec ax = vec(opt.fileUp).Crossed(vec(du));
        rot = {{"axis", {ax.X(), ax.Y(), ax.Z()}}, {"deg", 90.0}};
    }
    std::string ext = fileExt(path); const int had = doc().marker();
    double scale = (ext == "stl" || ext == "obj") ? unitScale(opt.units) : 1.0;
    // everything slow happens beside the window: reading, checking, the copy for the design, the display meshes. The design is changed afterwards, here
    struct Solid { std::string blob, key; json p; TopoDS_Shape shape; };
    io::ImportResult r; std::vector<Solid> solids; std::vector<ReadyMesh> ready; std::string failed; const double quality = S().meshQuality, t0 = nowSec();
    auto job = [&] {
        if (!io::importFile(path, r)) { if (r.error.empty()) r.error = "cannot read the file"; return; }
        if (r.is2D || r.isMesh) return;
        std::vector<std::pair<TopoDS_Shape, std::string>> bodies; const double t1 = nowSec();
        for (size_t i = 0; i < r.shapes.size() && !work::stopped(); i++) {
            work::step("Preparing the design", 0.58f);
            work::Item line("Preparing the design"); Solid s; s.blob = io::shapeToBlob(r.shapes[i]); if (work::stopped()) return;
            s.p = {{"blob", Document::blobKey("shape", s.blob)}, {"name", r.names[i]}, {"fmt", ext}, {"rot", rot}, {"scale", scale}};
            if (i == 0 && !r.partNames.empty()) { s.p["names"] = r.partNames; s.p["whole"] = true; }   // STEP parts: one body each, by name
            s.key = importKey(s.p, s.blob); s.shape = importShape(s.p, s.blob);
            for (auto& b : importBodies(s.p, s.shape)) bodies.push_back(b);
            solids.push_back(std::move(s));
        }
        const double t2 = nowSec(); ready = meshBeside(bodies, quality);
        Log::info("Import: prepared in %.1f s, %d of %d bodies meshed in %.1f s", t2 - t1, (int)ready.size(), (int)bodies.size(), nowSec() - t2);
    };
    if (!besideWindow("OPENING " + fileName(path), job, failed)) {
        if (failed == "canceled") { Log::info("Import of %s canceled", fileName(path).c_str()); return false; }
        r.error = failed;
    }
    if (!r.error.empty()) { if (!failed.empty()) work::add("Opening " + fileName(path), false, r.error); Log::error("Import %s: %s", fileName(path).c_str(), r.error.c_str()); return false; }
    if (r.is2D) {
        if (inSketch()) {
            sketchCheckpoint();
            SketchData& d = sketch()->data;
            std::map<int, int> remap;
            for (auto& p : r.sketch.pts) remap[p.id] = d.addPt(p.x, p.y);
            for (auto e : r.sketch.ents) { for (auto& p : e.p) p = remap[p]; e.id = d.next++; d.ents.push_back(e); }
            sketchChanged();
        } else {
            json p = {{"plane", {{"c", groundPlaneId(upAxis())}}}, {"data", r.sketch.toJson()}};
            gp_Ax3 ax; planeOf(doc().state(), p["plane"], ax); p["ax3"] = ax3ToJson(ax);
            addFeature("sketch", fileStem(path), p);
        }
        Log::info("Imported 2D %s", fileName(path).c_str());
    } else if (r.isMesh && !r.meshes.empty()) {
        // OBJ / FBX / BLEND: one mesh body per object, in a browser group named after the file
        if (opt.units != "from file") scale = unitScale(opt.units) / (r.unitMM > 0 ? r.unitMM : 1.0);
        std::string grp = fileStem(path);
        float mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f};
        size_t tris = 0;
        for (size_t i = 0; i < r.meshes.size(); i++) {
            std::string key = doc().addBlob("mesh", meshToBlob(*r.meshes[i]));
            int fid = addFeature("import", r.names[i], {{"blob", key}, {"mesh", true}, {"name", r.names[i]}, {"fmt", ext}, {"rot", rot}, {"scale", scale}});
            for (auto& b : doc().state().bodies) if (b.ownerFeature == fid) {
                doc().bodyProps[b.id].group = grp;
                if (b.mesh) for (int k = 0; k < 3; k++) { mn[k] = std::min(mn[k], b.mesh->bbMin[k]); mx[k] = std::max(mx[k], b.mesh->bbMax[k]); }
            }
            tris += r.meshes[i]->idx.size() / 3;
            r.meshes[i].reset();
        }
        Log::info("Imported %s: %s; %zu triangles; size %.0f x %.0f x %.0f mm", fileName(path).c_str(), r.note.c_str(), tris, mx[0] - mn[0], mx[1] - mn[1], mx[2] - mn[2]);
        float big = std::max({mx[0] - mn[0], mx[1] - mn[1], mx[2] - mn[2]});
        if (big < 20 || big > 100000) Log::warn("%s is %.0f mm across: if that is not its real size, import again with another File units choice", fileName(path).c_str(), big);
    } else if (r.isMesh) {
        std::string key = doc().addBlob("mesh", meshToBlob(*r.mesh));
        addFeature("import", fileStem(path), {{"blob", key}, {"mesh", true}, {"name", fileStem(path)}, {"fmt", fileExt(path)}, {"rot", rot}, {"scale", scale}});
        Log::info("Imported mesh %s (%zu triangles)", fileName(path).c_str(), r.mesh->idx.size() / 3);
    } else {
        adoptMeshes(ready, quality);
        for (size_t i = 0; i < solids.size(); i++) {
            doc().blobs[solids[i].p["blob"].get<std::string>()] = std::move(solids[i].blob);
            adoptImport(solids[i].key, solids[i].shape);
            addFeature("import", r.names[i], solids[i].p);
        }
        Log::info("Imported %s in %.0f s", fileName(path).c_str(), nowSec() - t0);
    }
    {   // the last line of the list: what is in the design now, or why the kernel refused it
        doc().state(); std::string bad; for (int i = had; i < (int)doc().feats().size(); i++) if (!doc().feats()[i].error.empty()) bad = doc().feats()[i].name + ": " + doc().feats()[i].error;
        work::add(strf("In the design: %d bodies, %d sketches", (int)doc().state().bodies.size(), (int)doc().state().sketches.size()), bad.empty(), bad);
    }
    fitView();
    return true;
}

bool App::exportFile(const std::string& path, bool selectionOnly, double quality) {
    std::vector<const Body*> bodies;
    const ModelState& st = doc().state();
    auto ids = selectionOnly ? selectedBodies() : std::vector<int>();
    for (auto& b : st.bodies) if (b.visible && (ids.empty() || std::find(ids.begin(), ids.end(), b.id) != ids.end())) bodies.push_back(&b);
    std::string err;
    if (!io::exportFile(path, bodies, err, quality)) { Log::error("Export failed: %s", err.c_str()); return false; }
    Log::info("Exported %d bodies to %s", (int)bodies.size(), path.c_str());
    return true;
}

bool App::exportDrawing(const std::string& path) {
    if (fileExt(path) == "dxf" && inSketch()) { if (!writeFile(path, io::writeDxfSketch(sketch()->data))) { Log::error("Cannot write %s", path.c_str()); return false; } Log::info("Sketch exported to %s", path.c_str()); return true; }
    try { drawing({{"auto", json::object()}, {"path", path}}); return true; } catch (const std::exception& e) { Log::error("Drawing export failed: %s", e.what()); return false; }
}

// engineering drawing from a JSON description (docs/DRAWING.md); {"auto":{...}} lets 4D CASE lay out the first sheet
json App::drawing(json spec) {
    std::vector<io::DrawBody> B; bool all = jget(spec, "hiddenbodies", false);
    for (auto& b : doc().state().bodies) {
        if (!(b.visible || all) || (b.shape.IsNull() && !b.mesh)) continue;
        io::DrawBody d; d.shape = b.shape; if (b.shape.IsNull()) d.mesh = b.mesh.get();
        auto it = doc().bodyProps.find(b.id); d.name = b.name; d.material = "Steel";
        if (it != doc().bodyProps.end()) { auto& q = it->second; if (!q.name.empty()) d.name = q.name; d.material = q.material; if (q.color.a > 0) { d.color[0] = q.color.r; d.color[1] = q.color.g; d.color[2] = q.color.b; } }
        for (auto& m : ui::materials()) if (m.name == d.material) d.density = m.density;
        B.push_back(d);
    }
    if (!spec.contains("path") && spec.contains("paths") && !spec["paths"].empty()) spec["path"] = spec["paths"].at(0);
    std::string path = spec.contains("path") ? spec["path"].get<std::string>() : "";
    for (auto& q : spec.contains("paths") ? spec["paths"] : json::array({path})) c4dfolder::check(q.get<std::string>());
    Activity act("Drawing " + fileName(path));
    if (spec.contains("auto")) { json o = spec["auto"]; if (!o.contains("title")) o["title"] = doc().name; json s = io::autoDrawing(B, o, upAxis()); s["path"] = spec.at("path"); if (spec.contains("paths")) s["paths"] = spec["paths"]; spec = s; }
    json r = io::drawSheets(B, spec, upAxis(), Paths::resources() + "/fonts");
    Log::info("Drawing: %d sheet(s), %s", (int)r["sheets"].size(), r["files"].dump().c_str());
    for (auto& w : r["warnings"]) Log::warn("Drawing: %s", w.get<std::string>().c_str());
    return r;
}

// ================================================================ model
const ModelState& App::displayState() {
    const ModelState& base = doc().state();
    if (tool) if (const ModelState* p = tool->preview()) { tintBodies = tool->tinted(); return *p; }
    tintBodies.clear();
    if (!inSketch() && !inForm()) return base;
    // the copy of the whole model is made only when the model or the session changes, not every frame
    size_t nvis = 0; for (auto& b : base.bodies) nvis += b.visible;
    std::array<size_t, 8> stamp = {(size_t)&base, (size_t)doc().regenCount(), (size_t)doc().marker(), (size_t)sketch(), (size_t)form(),
                                   base.bodies.size() * 131 + nvis, base.sketches.size() * 131 + base.forms.size(), (size_t)&doc()};
    if (stamp != dcStamp) { displayCache = base; dcStamp = stamp; }
    if (auto* s = sketch()) {
        int fid = s->fid >= 0 ? s->fid : -2;
        SketchObj so; so.fid = fid; so.name = "Sketch"; so.plane = s->plane; so.data = s->data;
        if (s->profRev != s->rev) { s->profiles = skProfiles(s->data, s->plane); s->profRev = s->rev; }
        so.profiles = s->profiles;
        static std::shared_ptr<std::vector<std::shared_ptr<MeshData>>> profCache; static int profCacheRev = -1; static const void* profOwner = nullptr;
        if (profCacheRev != s->rev || profOwner != s) { ensureProfileMeshes(so); profCache = so.profMesh; profCacheRev = s->rev; profOwner = s; }
        so.profMesh = profCache;
        bool found = false;
        for (auto& x : displayCache.sketches) if (x.fid == fid) { x = so; found = true; }
        if (!found) displayCache.sketches.push_back(so);
    }
    if (auto* f = form()) {
        displayCache.forms.erase(std::remove_if(displayCache.forms.begin(), displayCache.forms.end(), [&](const FormObj& o) { return o.fid == f->fid; }), displayCache.forms.end());
        for (auto& o : f->forms) { if (!o.mesh || o.meshDisp != o.display) { o.mesh = o.cage.displayMesh(o.display); o.meshDisp = o.display; } displayCache.forms.push_back(o); }
    }
    return displayCache;
}

int App::addFeature(const std::string& type, const std::string& name, const json& p) {
    std::set<int> before; for (auto& b : doc().state().bodies) before.insert(b.id);
    int fid = doc().addFeature(type, name, p);
    {   // new bodies join the group being built (API "group" for this call, else the active group of the browser)
        const std::string& g = !pendingGroup.empty() ? pendingGroup : activeGroup;
        if (!g.empty()) for (auto& b : doc().state().bodies) if (!before.count(b.id) && doc().bodyProps[b.id].group.empty()) { doc().bodyProps[b.id].group = g; doc().dirty = true; }
    }
    // consumed sketches are hidden by Document::applyVisibility (time-aware)
    doc().state();
    Feature* f = doc().feature(fid);
    if (f && !f->error.empty()) Log::error("%s failed: %s", f->name.c_str(), f->error.c_str());
    afterModelChange();
    return fid;
}

std::vector<int> App::groupMembers(const std::string& g) {
    std::vector<int> v;
    for (auto& b : doc().state().bodies) { auto it = doc().bodyProps.find(b.id); if (it != doc().bodyProps.end() && groupHas(it->second.group, g)) v.push_back(b.id); }
    return v;
}

// a bare name that is already the name of one component somewhere in the tree means that component (scripts keep working after sorting)
std::string App::groupPath(const std::string& g) {
    if (g.empty() || g.find('/') != std::string::npos) return g; std::string hit; int n = 0;
    for (auto& kv : doc().bodyProps) { const std::string& q = kv.second.group; if (q == g) return g; if (groupLeaf(q) == g && q != hit) { if (doc().state().body(kv.first)) { hit = q; n++; } } }
    if (n == 1) return hit; auto& T = doc().groupHome; auto it = T.find(g); return it != T.end() ? it->second : g;
}

// sorts a component or an assembly under another assembly ("" = top level); returns the new path
std::string App::groupInto(const std::string& path, const std::string& parent) {
    std::string to = parent.empty() ? groupLeaf(path) : parent + "/" + groupLeaf(path); if (to == path || parent == path || startsWith(parent + "/", path + "/")) return path; groupRepath(path, to); return to;
}
void App::groupRepath(const std::string& from, const std::string& to) {
    auto fix = [&](std::string& g) { if (g == from) g = to; else if (startsWith(g, from + "/")) g = to.empty() ? g.substr(from.size() + 1) : to + g.substr(from.size()); };
    for (auto& kv : doc().bodyProps) fix(kv.second.group); for (auto& kv : doc().groupHome) fix(kv.second); fix(activeGroup);
    for (auto& br : doc().branches) for (auto& f : br.features) if (f.p.contains("groups") && f.p["groups"].is_array()) for (auto& x : f.p["groups"]) if (x.is_string()) { std::string g = x; fix(g); x = g; }
    doc().dirty = true; requestRedraw();
}

std::string App::groupBodies(const std::vector<int>& ids, std::string name) {
    if (name.empty()) {   // next free "Group N"
        std::set<std::string> used; for (auto& kv : doc().bodyProps) used.insert(kv.second.group);
        for (int n = 1;; n++) { name = "Group " + std::to_string(n); if (!used.count(name)) break; }
    }
    name = groupPath(name); for (int id : ids) doc().bodyProps[id].group = name;
    doc().dirty = true; requestRedraw();
    return name;
}

void App::afterModelChange() {
    // drop selections that no longer exist
    const ModelState& st = doc().state();
    for (auto it = sel().begin(); it != sel().end();) {
        bool ok = true;
        if (it->kind == PK::Face || it->kind == PK::Edge || it->kind == PK::Vertex || it->kind == PK::Body) ok = st.body(it->owner) != nullptr;
        it = ok ? std::next(it) : sel().erase(it);
    }
    requestRedraw(3);
}

// ================================================================ tools
void App::startTool(const std::string& id) {
    const ToolDef* d = findTool(id);
    if (!d) { Log::warn("unknown tool %s", id.c_str()); return; }
    if (tool) endTool(false);
    if (!d->implemented) { Log::warn("%s is registered but not implemented in %s yet (planned).", d->label.c_str(), C4D_VERSION); return; }
    // a sketch drawing tool outside a sketch: pick the plane / planar face first (Create Sketch), then run it
    // (the canvas picks its own plane, and editing an existing feature never asks)
    if (d->ws == "SKETCH" && d->make && !inSketch() && id != "sk.canvas" && tab().editFeature < 0) {
        pendingSketchTool = id;
        startTool("sketch.create");
        if (inSketch() && !pendingSketchTool.empty()) { std::string t = pendingSketchTool; pendingSketchTool.clear(); startTool(t); }
        return;
    }
    if (d->action) { d->action(*this); lastTool = id; return; }
    if (!d->make) return;
    tool = d->make();
    tool->def = d;
    lastTool = id;
    Log::cmd("%s", d->label.c_str());
    Crash::guard(d->label.c_str(), [&] { tool->begin(*this); });
    if (tool && tool->done) endTool(true);
    requestRedraw();
}

void App::endTool(bool commit) {
    if (!tool) return;
    auto t = std::move(tool);
    if (!commit) t->cancel(*this);
    t->end(*this);
    if (tab().editFeature >= 0) {
        if (tab().savedMarker >= 0) doc().setMarker(tab().savedMarker);
        tab().editFeature = -1; tab().savedMarker = -1;
    }
    requestRedraw();
}

bool App::runAction(const std::string& id) {
    const ToolDef* d = findTool(id);
    if (!d) return false;
    if (d->action) { Crash::guard(d->label.c_str(), [&] { d->action(*this); }); return true; }
    startTool(id);
    return true;
}

void App::editFeature(int fid) {
    Feature* f = doc().feature(fid);
    if (!f) return;
    if (f->type == "sketch") { beginSketch(f->p.value("plane", json()), fid); return; }
    if (f->type == "form") { beginForm(fid); return; }
    std::string tid = toolForFeature(f->type, f->p);
    if (tid.empty()) { Log::warn("No editor for %s yet — use the cmd line: feature.update", f->type.c_str()); return; }
    int idx = doc().indexOf(fid);
    tab().savedMarker = doc().marker();
    doc().setMarker(idx);
    tab().editFeature = fid;
    startTool(tid);
    if (!tool) { doc().setMarker(tab().savedMarker); tab().editFeature = -1; tab().savedMarker = -1; }
}

// ================================================================ selection
void App::select(const Sel& s0, bool add, bool toggle) {
    Sel s = s0; if (s.kind == PK::Body) s.sub = 0;
    if (!s.valid()) { if (!add && !toggle) clearSelection(); return; }
    if (toggle) { if (sel().count(s)) sel().erase(s); else sel().insert(s); }
    else if (add) sel().insert(s);
    else { sel().clear(); sel().insert(s); }
    if (tool) tool->onSelection(*this);
    requestRedraw();
}
void App::clearSelection() { sel().clear(); if (tool) tool->onSelection(*this); requestRedraw(); }

std::vector<int> App::selectedBodies(bool allIfNone) {
    std::set<int> ids;
    const ModelState& st = doc().state();
    for (auto& s : sel()) if ((s.kind == PK::Body || s.kind == PK::Face || s.kind == PK::Edge || s.kind == PK::Vertex) && st.body(s.owner)) ids.insert(s.owner);
    if (ids.empty() && allIfNone) for (auto& b : st.bodies) if (b.visible) ids.insert(b.id);
    return std::vector<int>(ids.begin(), ids.end());
}

// ================================================================ sketch session
void App::lookAt(const gp_Ax3& pl) {
    gp_Dir n = pl.Direction(), y = pl.YDirection();
    // keep the design's up axis pointing up on screen unless the sketch plane faces it
    V3 up(y.X(), y.Y(), y.Z()), wu = worldUp();
    V3 nn(n.X(), n.Y(), n.Z());
    if (std::fabs(nn.dot(wu)) < 0.9) up = (wu - nn * nn.dot(wu)).norm();
    tab().cam.setView(V3(-n.X(), -n.Y(), -n.Z()), up);
    tab().cam.target = V3(pl.Location().X(), pl.Location().Y(), pl.Location().Z());
}

void App::beginSketch(const json& planeRef, int existingFid, bool look) {
    if (inSketch()) finishSketch(true);
    if (tool) endTool(false);
    auto s = std::make_unique<SketchSession>();
    s->planeRef = planeRef;
    if (existingFid >= 0) {
        Feature* f = doc().feature(existingFid); if (!f) return;
        int idx = doc().indexOf(existingFid);
        tab().savedMarker = doc().marker();
        doc().setMarker(idx + 1);
        s->fid = existingFid;
        s->data.fromJson(f->p.value("data", json::object()));
        const SketchObj* so = doc().state().sketch(existingFid);
        s->plane = so ? so->plane : jsonToAx3(f->p.value("ax3", json()));
        s->planeRef = f->p.value("plane", json());
    } else {
        gp_Ax3 ax;
        if (!planeOf(doc().state(), planeRef, ax)) { Log::warn("Select a plane or planar face for the sketch"); return; }
        s->plane = ax; s->isNew = true;
    }
    ensureSketchOrigin(s->data, s->plane);
    tab().sketch = std::move(s);
    tab().sel.clear();
    if (look) lookAt(tab().sketch->plane);
    Log::info("Sketch mode — L line, R rectangle, C circle, D dimension, P project, Esc to finish");
    requestRedraw();
}

void App::sketchCheckpoint() {
    if (auto* s = sketch()) { s->undo.push_back(s->data.toJson().dump()); if ((int)s->undo.size() > S().undoLimit) s->undo.pop_front(); s->redo.clear(); }
}
void App::sketchChanged() { if (auto* s = sketch()) { s->rev++; requestRedraw(); } }

void App::finishSketch(bool commit) {
    if (!inSketch()) return;
    if (tool) endTool(true);
    auto s = std::move(tab().sketch);
    if (commit) {
        json p = {{"plane", s->planeRef}, {"ax3", ax3ToJson(s->plane)}, {"data", s->data.toJson()}};
        if (s->fid >= 0) {
            doc().updateFeature(s->fid, p);
            if (tab().savedMarker >= 0) { doc().setMarker(std::max(tab().savedMarker, doc().indexOf(s->fid) + 1)); tab().savedMarker = -1; }
            doc().state();
        } else if (s->data.userEntCount() > 0) {
            addFeature("sketch", doc().uniqueName("Sketch"), p);
        }
    } else if (tab().savedMarker >= 0) { doc().setMarker(tab().savedMarker); tab().savedMarker = -1; }
    tab().sel.clear();
    afterModelChange();
}

// ================================================================ form session
void App::beginForm(int existingFid) {
    if (inSketch()) finishSketch(true);
    if (inForm()) finishForm(true);
    auto f = std::make_unique<FormSession>();
    if (existingFid >= 0) {
        Feature* ft = doc().feature(existingFid); if (!ft) return;
        f->fid = existingFid;
        tab().savedMarker = doc().marker();
        doc().setMarker(doc().indexOf(existingFid));
        int k = 0;
        for (auto& cj : ft->p.value("cages", json::array())) {
            FormObj o; o.id = existingFid * 100 + k++; o.fid = existingFid; o.name = jget(cj, "name", std::string("Form")); o.cage.fromJson(cj.value("cage", json::object()));
            o.display = jget(cj, "disp", 2);
            f->forms.push_back(o);
        }
    }
    tab().form = std::move(f);
    tab().workspace = "FORM";
    Log::info("Form environment — create a primitive, Edit Form to shape it, Finish Form when done");
}

std::string App::formSnapshot(int skipId) {
    json a = json::array();
    if (auto* f = form()) for (auto& o : f->forms) if (o.id != skipId)
        a.push_back({{"id", o.id}, {"fid", o.fid}, {"name", o.name}, {"vis", o.visible}, {"disp", o.display}, {"cage", o.cage.toJson()}});
    return a.dump();
}

void App::formRestore(const std::string& snap) {
    auto* f = form(); if (!f) return;
    std::vector<FormObj> forms;
    for (auto& j : json::parse(snap)) {
        FormObj o; o.id = j["id"]; o.fid = j["fid"]; o.name = j["name"]; o.visible = j["vis"]; o.display = jget(j, "disp", 2);
        o.cage.fromJson(j["cage"]); forms.push_back(o);
    }
    f->forms = forms; f->rev++;
    // keep only selections that still exist
    for (auto it = sel().begin(); it != sel().end();) {
        const FormObj* fo = nullptr; for (auto& o : f->forms) if (o.id == it->owner) fo = &o;
        bool ok = it->kind == PK::Body ? fo != nullptr
                : it->kind == PK::FormVert ? fo && it->sub < fo->cage.nv()
                : it->kind == PK::FormFace ? fo && it->sub < (int)fo->cage.f.size()
                : it->kind == PK::FormEdge ? fo && it->sub < (int)fo->cage.edges().size() : true;
        if (ok) ++it; else it = sel().erase(it);
    }
    requestRedraw();
}

void App::formCheckpoint(int skipId) {
    auto* f = form(); if (!f) return;
    f->undo.push_back(formSnapshot(skipId));
    while ((int)f->undo.size() > std::max(1, S().undoLimit)) f->undo.pop_front();
    f->redo.clear(); f->rev++;
}

void App::setFormDisplay(int level) {
    auto* f = form(); if (!f) return;
    std::set<int> ids; for (auto& s : sel()) for (auto& o : f->forms) if (o.id == s.owner) ids.insert(o.id);
    for (auto& o : f->forms) if (ids.empty() || ids.count(o.id)) o.display = level;
    static const char* names[] = {"", "1  cage (unsmoothed)", "2  smooth + cage", "3  smooth"};
    Log::info("Smooth preview %s%s", names[level], ids.empty() ? "" : "  (selected forms)");
    requestRedraw();
}

void App::finishForm(bool commit) {
    if (!inForm()) return;
    if (tool) endTool(true);
    auto f = std::move(tab().form);
    tab().workspace = "SOLID";
    if (!commit) { if (tab().savedMarker >= 0) { doc().setMarker(tab().savedMarker); tab().savedMarker = -1; } return; }
    json cages = json::array();
    for (auto& o : f->forms) cages.push_back({{"name", o.name}, {"disp", o.display}, {"cage", o.cage.toJson()}});
    if (f->fid >= 0) {
        doc().updateFeature(f->fid, {{"cages", cages}});
        if (tab().savedMarker >= 0) { doc().setMarker(tab().savedMarker); tab().savedMarker = -1; }
        doc().state();
    } else if (!f->forms.empty()) addFeature("form", doc().uniqueName("Form"), {{"cages", cages}});
    afterModelChange();
}

// ================================================================ view
bool App::originVisible() {
    for (auto& c : doc().state().constructs) if (c.id < 0 && c.id >= -3 && c.visible) return true;
    return false;
}
void App::setOriginVisible(bool on) {
    for (int id = -1; id >= -7; id--) doc().setVisible("c:" + std::to_string(id), on && (id >= -3 || id == -7));
    doc().state(); requestRedraw();
}

void App::fitView(bool animate, bool selectionOnly) {
    if (camLock) { applyCamLock(); requestRedraw(); return; }   // view.lock: the view stays where the film put it
    const ModelState& st = displayState();
    std::set<int> bodyIds, sketchIds;
    if (selectionOnly) for (auto& s : sel()) {
        if (s.kind == PK::Body || s.kind == PK::Face || s.kind == PK::Edge || s.kind == PK::Vertex) bodyIds.insert(s.owner);
        else if (s.kind == PK::Sketch || s.kind == PK::SkEnt || s.kind == PK::Profile) sketchIds.insert(s.owner);
    }
    bool filt = !bodyIds.empty() || !sketchIds.empty();
    V3 a(1e30, 1e30, 1e30), b(-1e30, -1e30, -1e30);
    bool any = false;
    auto add = [&](double x, double y, double z) { a = V3(std::min(a.x, x), std::min(a.y, y), std::min(a.z, z)); b = V3(std::max(b.x, x), std::max(b.y, y), std::max(b.z, z)); any = true; };
    if (!filt) ensureMeshes(const_cast<std::vector<Body>&>(st.bodies));
    for (auto& bd : st.bodies) {
        if (!bd.visible || (filt && !bodyIds.count(bd.id))) continue;
        if (!bd.meshOnly) ensureMesh(const_cast<Body&>(bd));
        if (bd.mesh && bd.mesh->bbMax[0] >= bd.mesh->bbMin[0]) { add(bd.mesh->bbMin[0], bd.mesh->bbMin[1], bd.mesh->bbMin[2]); add(bd.mesh->bbMax[0], bd.mesh->bbMax[1], bd.mesh->bbMax[2]); }
    }
    for (auto& s : st.sketches) if (!filt || sketchIds.count(s.fid)) for (auto& e : s.data.ents) if (!s.data.isOriginEnt(e)) for (auto& p : s.data.tess(e, 16)) { gp_Pnt w = toWorld(s.plane, p.X(), p.Y()); add(w.X(), w.Y(), w.Z()); }
    if (!filt) for (auto& f : st.forms) for (int i = 0; i < f.cage.nv(); i++) add(f.cage.v[3 * i], f.cage.v[3 * i + 1], f.cage.v[3 * i + 2]);
    if (!filt) for (auto& c : st.canvases) if (c.visible) for (int k = 0; k < 4; k++) {   // reference images count too
        gp_Pnt w = toWorld(c.plane, c.x + (k & 1 ? c.w : 0), c.y + (k & 2 ? c.h : 0)); add(w.X(), w.Y(), w.Z());
    }
    if (frameBox) { a = frameMin; b = frameMax; any = true; frameBox = false; }
    if (!any) { a = V3(-50, -50, -50); b = V3(50, 50, 50); }
    // the AGENT panel floating over the right part of the viewport: centre the design in the free part
    double shift = 0, freeW = 0;
    panelShift(shift, freeW);
    tab().cam.fit(a, b, animate, shift, freeW);
    requestRedraw();
}

void App::panelShift(double& shift, double& freeW) const {
    shift = 0; freeW = 0;
    if (S().showStatus && agentPanelX1 > agentPanelX0) {
        float vr = vpX + vpW, x0 = std::max(agentPanelX0, vpX + vpW * 0.45f);
        if (agentPanelX0 > vpX + vpW * 0.45f && agentPanelX0 < vr && agentPanelX1 >= vr - 40) { shift = (vr - x0) * 0.5; freeW = (x0 - vpX) * 0.94; }
    }
}

// view.lock: every frame the aim point sits at the same screen spot (the centre of the part AGENT leaves free) at the
// same distance, whatever the view direction; orbiting and new bodies never zoom, pan or hop the view
void App::applyCamLock() {
    if (!camLock || tabs.empty()) return;
    Camera& c = tab().cam;
    double shift = camLockShift, freeW = 0;
    if (shift < 0) panelShift(shift, freeW);
    Quat q = c.rot;
    double px = c.vpH > 0 ? 2 * camLockDist * std::tan(c.fovy / 2) / c.vpH : 0;
    c.target = camLockTarget + q.rotate(V3(1, 0, 0)) * (shift * px);
    c.dist = camLockDist;
    if (c.animating) { c.tFrom = c.tTo = c.target; c.dFrom = c.dTo = c.dist; }
}

bool App::toScreen(const V3& p, ImVec2& out) const {
    double sx, sy;
    if (tabs.empty() || !tabs[active]->cam.project(p, sx, sy)) return false;
    out = ImVec2(vpX + (float)sx, vpY + (float)sy);
    return true;
}

bool App::screenshot(const std::string& path) {
    if (!c4dfolder::mayStore(path)) { Log::error("%s", c4dfolder::refusal(path).c_str()); return false; }
    std::vector<unsigned char> px;
    if (!renderer.readPixels(px)) return false;
    auto ext = path.size() > 4 ? path.substr(path.size() - 4) : std::string();
    for (auto& ch : ext) ch = (char)tolower(ch);
    if (ext == ".tga") return stbi_write_tga(path.c_str(), renderer.width(), renderer.height(), 4, px.data()) != 0;   // fast: frame sequences
    if (ext == ".bmp") return stbi_write_bmp(path.c_str(), renderer.width(), renderer.height(), 4, px.data()) != 0;
    return stbi_write_png(path.c_str(), renderer.width(), renderer.height(), 4, px.data(), renderer.width() * 4) != 0;
}

// ================================================================ requests / processes
void App::postRequest(ApiRequest r) { std::lock_guard<std::mutex> lk(reqMx); requests.push_back(std::move(r)); plat::wake(); }

void App::processRequests() {
    std::deque<ApiRequest> q;
    { std::lock_guard<std::mutex> lk(reqMx); q.swap(requests); }
    while (!q.empty()) {
        ApiRequest& r = q.front();
        // tempo: while the AGENT is building, design-changing commands wait so each step can be seen
        bool design = agent().active() && !isAgentReadOnly(r.method);
        bool paced = design && S().agentTempo > 0;
        if (paced && nowSec() < agentNextStep) {
            std::lock_guard<std::mutex> lk(reqMx);
            requests.insert(requests.begin(), std::make_move_iterator(q.begin()), std::make_move_iterator(q.end()));
            requestRedraw(2);
            return;
        }
        if ((r.method == "app.screenshot" || r.method == "shot" || r.method == "screenshot") && tabs.size()) {
            noHoverUntil = nowSec() + 2.0;
            if (!lastFrameHoverFree) {   // the last frame showed a hover highlight: draw one without it first
                std::lock_guard<std::mutex> lk(reqMx);
                requests.insert(requests.begin(), std::make_move_iterator(q.begin()), std::make_move_iterator(q.end()));
                requestRedraw(2);
                return;
            }
        }
        json res;
        Crash::guard(("api " + r.method).c_str(), [&] { api::Remote remote; res = call(r.method, r.params); });
        if (r.reply) r.reply(res);
        if (paced) agentNextStep = nowSec() + S().agentTempo;
        if (design) {
            // an agent connected through MCP: every design command shows as a step in the AGENT chat
            if (agent().external && !agent().running() && r.method != "ui.film" && r.method != "view.film") agent().step(agentStepText(r.method, r.params) + (res.value("ok", false) ? "" : "   (failed)"));
            // follow the build: the camera keeps the whole design in view
            if (S().agentFollow && res.value("ok", false) && !inSketch()) fitView(true);
        }
        requestRedraw(3);
        q.pop_front();
    }
}

void App::pollProcesses() {
    for (auto it = processes.begin(); it != processes.end();) {
        auto& p = *it;
        for (auto& l : p->takeLines()) Log::info("[%s] %s", p->name.c_str(), l.c_str());
        if (!p->running()) {
            for (auto& l : p->takeLines()) Log::info("[%s] %s", p->name.c_str(), l.c_str());
            Log::info("[%s] exited (%d)", p->name.c_str(), p->exitCode());
            it = processes.erase(it);
        } else ++it;
    }
}

static std::string pythonCmd() {
    if (!S().pythonExe.empty()) return "\"" + S().pythonExe + "\"";
    if (!plat::findOnPath("py").empty()) return "py -3";
    if (!plat::findOnPath("python").empty()) return "python";
    // MSYS2 UCRT64 python, installed by scripts/setup_windows.ps1
    const char* msys = std::getenv("MSYS2_ROOT");
    std::string mp = std::string(msys ? msys : "C:\\msys64") + "\\ucrt64\\bin\\python.exe";
    if (fs::exists(P(mp))) return "\"" + mp + "\"";
    return "";
}

bool App::spawnPython(const std::string& script, const std::string& name, const std::vector<std::string>& args) {
    std::string py = pythonCmd();
    if (py.empty()) { Log::error("Python not found. Install Python 3 or set its path in SETTINGS > Control."); return false; }
    std::string cmd = py + " -u \"" + script + "\"";
    for (auto& a : args) cmd += " \"" + a + "\"";
    auto p = std::make_unique<plat::Process>();
    p->name = name;
    std::vector<std::pair<std::string, std::string>> env = {
        {"CASE4D_PORT", std::to_string(serverPort > 0 ? serverPort : S().serverPort)}, {"PYTHONPATH", Paths::python()}, {"CASE4D_ROOT", Paths::root()}, {"PYTHONIOENCODING", "utf-8"}};
    if (!p->start(cmd, c4dfolder::place("", Paths::root()), env)) { Log::error("Cannot start %s", cmd.c_str()); return false; }
    Log::info("Started %s", name.c_str());
    processes.push_back(std::move(p));
    return true;
}

// MCP config for Claude Code: the 4dcase server (python/mcp/case4d_mcp.py) talking to this instance's API port
std::string App::writeMcpConfig() {
    std::string mcpCfg = Paths::temp() + "/mcp_config.json";
    std::string py = pythonCmd();
    std::string cmd = "python"; json args = json::array();
    if (startsWith(py, "\"")) cmd = py.substr(1, py.size() - 2);
    else if (py == "py -3") { cmd = "py"; args.push_back("-3"); }
    else if (!py.empty()) cmd = py;
    args.push_back(Paths::python() + "/mcp/case4d_mcp.py");
    int port = serverPort > 0 ? serverPort : S().serverPort;
    json cfg = {{"mcpServers", {{"4dcase", {{"command", cmd}, {"args", args},
                {"env", {{"CASE4D_PORT", std::to_string(port)}, {"CASE4D_ROOT", Paths::root()}, {"PYTHONIOENCODING", "utf-8"}}}}}}}};
    writeFile(mcpCfg, cfg.dump(2));
    return mcpCfg;
}

void App::startSession(bool mcp) {
    if (mcp && !c4dui::control().mcp()) mcp = false;      // no work folder, no server
    sessionStarted = true; offline = !mcp;
    if (mcp) {
        if (!api::serverRunning()) api::startServer(serverPort);
        Log::info("MCP session: local server on 127.0.0.1:%d for Claude, open source models and Python add-ins. SETTINGS > Control shows how to connect.", serverPort);
    } else {
        api::stopServer();
        Log::info("Manual session: no server, no AI, nothing goes on the network. SETTINGS > Control changes it.");
    }
    requestRedraw();
}

bool App::allowNet(const char* what) {
    if (sessionStarted && !offline) return true;
    Log::warn(sessionStarted ? "%s is off in manual mode (SETTINGS > Control changes it)" : "%s needs MCP: choose Claude or an open source model first", what);
    needMcp(what);
    return false;
}

bool App::needMcp(const std::string& what, std::function<void()> then) {
    if (sessionStarted && !offline) return true;
    for (auto& m : modals) if (m.title == "MCP NEEDED") return false;   // one box at a time
    ask("MCP NEEDED",
        what + " needs the local MCP server, and it is off in manual mode.\n\nWho should work with 4D CASE? The server listens on 127.0.0.1 only.",
        {"Claude", "Open source model", "Stay manual"}, [this, then](int b) {
            if (b == 2) return;
            if (ui::chooseMode(*this, b == 0 ? "claude" : "open") && then) then();
        });
    return false;
}

std::string App::claudeExe() const { return S().claudeExe.empty() ? plat::findOnPath("claude") : S().claudeExe; }

// PowerShell window running Claude Code with the 4D CASE MCP server attached; /login there signs in (opens the browser)
void App::openClaudeConsole() {
    if (!allowNet("Claude + MCP")) return;
    std::string exe = claudeExe();
    if (exe.empty()) {
        Log::error("Claude Code CLI not found - opening the install page. After installing, press this button again.");
        plat::openUrl("https://code.claude.com/docs/en/setup");
        return;
    }
    std::string cfg = writeMcpConfig();
    auto q = [](std::string s) { for (size_t i = 0; (i = s.find('\'', i)) != std::string::npos; i += 2) s.insert(i, "'"); return "'" + s + "'"; };
    std::string ps = "& { $Host.UI.RawUI.WindowTitle = '4D CASE - Claude Code + MCP'; "
                     "Write-Host '4D CASE MCP server (4dcase) is attached to this Claude Code session.' -ForegroundColor Cyan; "
                     "Write-Host 'Not signed in? Type /login (it opens your browser). Type /mcp to check the 4dcase server.' -ForegroundColor Cyan; "
                     "Write-Host 'Then ask, e.g.: make a 40 x 30 x 20 box with 3 mm fillets' -ForegroundColor Cyan; "
                     "& " + q(exe) + " --mcp-config " + q(cfg) + " }";
    std::string cmd = "powershell.exe -NoExit -ExecutionPolicy Bypass -Command \"" + ps + "\"";
    if (!plat::openConsole(cmd, c4dfolder::ready() ? c4dfolder::root() : Paths::root())) { Log::error("Cannot open PowerShell"); return; }
    Log::info("Claude Code opened in PowerShell with the 4dcase MCP server (sign in with /login if asked)");
}

// ?question in the command line, the claude API method and unknown commands go to the AGENT conversation
void App::askClaude(const std::string& prompt) {
    S().showStatus = true; agentShowChat = true;
    agent().send(*this, prompt);
}

std::string App::runCommandLine(const std::string& line) { return api::runCommandLine(*this, line); }
json App::call(const std::string& method, const json& params) { return api::call(*this, method, params); }

} // namespace c4d

namespace c4d { void c4dResetQuit() { plat::resetQuitFlag(); } }
