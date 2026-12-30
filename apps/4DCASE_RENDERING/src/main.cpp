// 4D CASE RENDERING - entry point: window, OpenGL 4.6 context, Dear ImGui, main loop.
// Options: <scene.4dcr | model file>   open at start
//          --selftest <report.txt>     engine stability / performance test, then exit (exit code 0 = pass)
//          --uishot <file.png> [0|1|2]  picture of the whole window in a workspace, no window on screen, then exits
//          --autotest <seconds>        drives the UI (orbit, selections, light edits) for N seconds, then exits
#include "OcctFix.h"
#include "App.h"
#include "util/Utf8.h"
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include "stb_image_write.h"
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <windows.h>
#include <shellapi.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <vector>
#include <cstdio>
#include <cmath>

namespace fs = std::filesystem;
static bool gBackground = false;   // scripts: no window, no message boxes
static void note(HWND h, const wchar_t* text, const wchar_t* title, UINT flags) { if (!gBackground) MessageBoxW(h, text, title, flags); }
static cr::App* gApp = nullptr;

static void savePicture(const std::string& file, int w, int h) {
    std::vector<unsigned char> px((size_t)w * h * 4);
    glReadBuffer(GL_BACK); glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    for (size_t i = 3; i < px.size(); i += 4) px[i] = 255;
    stbi_flip_vertically_on_write(1);
    stbi_write_png(file.c_str(), w, h, 4, px.data(), w * 4);
}

// --uiscript <file>: a test of the interface in the hidden window. One command a line, the next one after three frames:
//   move x y | down [button] | up [button] | click x y | dblclick x y | wheel d | key Ctrl+Shift+S | text abc | wait n | shot file.png | state file.json | preset-out f | preset-in f | reset | window render|grabber|import|about | quit
struct UiScript {
    std::vector<std::string> lines; size_t at = 0; int hold = 0; std::string shot; std::vector<std::function<void()>> later;
    bool load(const std::string& p) { std::ifstream f(cr::u8path(p)); std::string l; while (std::getline(f, l)) { if (!l.empty() && l.back() == '\r') l.pop_back(); if (!l.empty() && l[0] != '#') lines.push_back(l); } return !lines.empty(); }
    bool step(cr::App& app) {      // before NewFrame; false: the end
        ImGuiIO& io = ImGui::GetIO();
        if (!later.empty()) { auto f = later.front(); later.erase(later.begin()); f(); return true; }
        if (hold > 0) { --hold; return true; }
        if (at >= lines.size()) return false;
        std::istringstream s(lines[at++]); std::string c; s >> c; hold = 3;
        if (c == "move") { float x = 0, y = 0; s >> x >> y; io.AddMousePosEvent(x, y); }
        else if (c == "down" || c == "up") { int b = 0; s >> b; io.AddMouseButtonEvent(b, c == "down"); }
        else if (c == "click" || c == "dblclick") {
            float x = 0, y = 0; s >> x >> y; io.AddMousePosEvent(x, y); auto idle = [] {};
            later = {idle, idle};
            for (int i = 0; i < (c == "click" ? 1 : 2); ++i) { later.push_back([] { ImGui::GetIO().AddMouseButtonEvent(0, true); }); later.push_back([] { ImGui::GetIO().AddMouseButtonEvent(0, false); }); }
        }
        else if (c == "wheel") { float d = 0; s >> d; io.AddMouseWheelEvent(0, d); }
        else if (c == "key") {
            std::string k; s >> k; std::vector<ImGuiKey> down;
            for (;;) { if (k.rfind("Ctrl+", 0) == 0) { down.push_back(ImGuiMod_Ctrl); k = k.substr(5); } else if (k.rfind("Shift+", 0) == 0) { down.push_back(ImGuiMod_Shift); k = k.substr(6); } else break; }
            for (int i = ImGuiKey_NamedKey_BEGIN; i < ImGuiKey_NamedKey_END; ++i) if (k == ImGui::GetKeyName((ImGuiKey)i)) down.push_back((ImGuiKey)i);
            for (auto d : down) io.AddKeyEvent(d, true);
            later = {[down] { for (auto d : down) ImGui::GetIO().AddKeyEvent(d, false); }};
        }
        else if (c == "text") { std::string t; std::getline(s, t); if (!t.empty()) io.AddInputCharactersUTF8(t.c_str() + 1); }
        else if (c == "wait") s >> hold;
        else if (c == "shot") s >> shot;
        else if (c == "state") { std::string f; s >> f; std::ofstream(cr::u8path(f)) << app.uiState(); }
        else if (c == "preset-out" || c == "preset-in") { std::string f; s >> f; if (c == "preset-out") app.exportPreset(f); else app.importPreset(f); }
        else if (c == "reset") app.resetSettings();
        else if (c == "window") { std::string f; s >> f; if (f == "render") app.openRender(); else if (f == "grabber") app.showGrabber = true; else if (f == "import") app.showImport = true; else if (f == "about") app.showAbout = true; }
        else if (c == "quit") return false;
        return true;
    }
};
static std::string gLive;          // background mode: a small picture of the hidden window for 4D CASE HUB
static void livePicture(const std::string& root, int w, int h) {
    static double last = -10; if (glfwGetTime() - last < 4 || w < 64 || h < 64) return;
    last = glfwGetTime(); std::error_code ec;
    if (gLive.empty()) {
        fs::path d = cr::u8path(root) / "temp"; fs::create_directories(d, ec); std::vector<fs::path> old;
        for (fs::directory_iterator it(d, ec), end; !ec && it != end; it.increment(ec)) if (cr::u8str(it->path().filename()).rfind("live_", 0) == 0) old.push_back(it->path());
        for (auto& o : old) fs::remove(o, ec);
        gLive = cr::u8str(d / ("live_" + std::to_string(GetCurrentProcessId()) + ".jpg"));
    }
    std::vector<unsigned char> px((size_t)w * h * 4); glReadBuffer(GL_BACK); glPixelStorei(GL_PACK_ALIGNMENT, 1); glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    int f = std::max(1, w / 720), W = w / f, H = h / f; std::vector<unsigned char> o((size_t)W * H * 3);
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) for (int c = 0; c < 3; ++c) {
        int a = 0; for (int j = 0; j < f; ++j) for (int i = 0; i < f; ++i) a += px[((size_t)(h - 1 - y * f - j) * w + x * f + i) * 4 + c];
        o[((size_t)y * W + x) * 3 + c] = (unsigned char)(a / (f * f));
    }
    std::string jpg; stbi_flip_vertically_on_write(0); stbi_write_jpg_to_func([](void* c, void* d, int n) { ((std::string*)c)->append((char*)d, n); }, &jpg, W, H, 3, o.data(), 82);
    std::string t = gLive + ".tmp"; { std::ofstream s(cr::u8path(t), std::ios::binary); s.write(jpg.data(), (std::streamsize)jpg.size()); if (!s) return; }
    fs::rename(cr::u8path(t), cr::u8path(gLive), ec);
}
static std::wstring gCrashDir;

static LONG WINAPI crashHandler(EXCEPTION_POINTERS* ep) {
    std::wstring path = gCrashDir + L"\\crash.txt";
    FILE* f = _wfopen(path.c_str(), L"w");
    if (f) {
        fprintf(f, "4D CASE RENDERING crashed: exception 0x%08lX at %p\n", ep->ExceptionRecord->ExceptionCode, ep->ExceptionRecord->ExceptionAddress);
        HMODULE mod = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)ep->ExceptionRecord->ExceptionAddress, &mod);
        wchar_t name[MAX_PATH] = L"";
        if (mod) GetModuleFileNameW(mod, name, MAX_PATH);
        fprintf(f, "module: %ls (+0x%llx)\n", name, (unsigned long long)((char*)ep->ExceptionRecord->ExceptionAddress - (char*)mod));
        fclose(f);
    }
    note(nullptr, (L"4D CASE RENDERING stopped unexpectedly.\nA report was written to\n" + path).c_str(), L"4D CASE RENDERING", MB_ICONERROR);
    return EXCEPTION_EXECUTE_HANDLER;
}

static void glfwError(int code, const char* msg) { fprintf(stderr, "GLFW %d: %s\n", code, msg); }

int main(int argc, char** argv) {
    occtfix::install();      // before anything uses the geometry kernel
    // arguments as UTF-8
    int wargc = 0;
    LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
    std::vector<std::string> args;
    for (int i = 0; i < wargc; ++i) args.push_back(cr::u8str(fs::path(wargv[i])));
    LocalFree(wargv);
    (void)argc; (void)argv;

    std::string startFile, selftestReport;
    std::string uiShot;
    int uiShotSpace = 0;
    std::string uiShotMaterial;     // --uishot-material <name>: with its editor open
    UiScript script; bool scripted = false;
    std::string uiShotPage, uiShotMenu, uiShotTheme;   // --uishot-settings <page>, --uishot-menu file|view, --uishot-theme light|dark
    bool uiShotControl = false, uiShotAbout = false, uiShotMax = false;     // --uishot-control: with the start choice open, --uishot-about: with ABOUT open
    int uiShotStudio = -1, uiShotFrames = 0;   // --uishot-studio 0..18, --uishot-frames 400: more samples before the picture
    float uiShotScale = 0;          // --uishot-scale 1.25
    double autotest = 0;
    for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "--selftest" && i + 1 < args.size()) selftestReport = args[++i];
        else if (args[i] == "--autotest" && i + 1 < args.size()) autotest = std::atof(args[++i].c_str());
        else if (args[i] == "--uishot" && i + 1 < args.size()) {
            uiShot = args[++i];
            if (i + 1 < args.size() && args[i + 1].size() == 1 && args[i + 1][0] >= '0' && args[i + 1][0] <= '2') uiShotSpace = args[++i][0] - '0';
        }
        else if (args[i] == "--uishot-material" && i + 1 < args.size()) uiShotMaterial = args[++i];
        else if (args[i] == "--uiscript" && i + 1 < args.size()) { scripted = script.load(args[++i]); gBackground = true; }
        else if (args[i] == "--uishot-settings" && i + 1 < args.size()) uiShotPage = args[++i];
        else if (args[i] == "--uishot-control") uiShotControl = true;
        else if (args[i] == "--uishot-about") uiShotAbout = true;
        else if (args[i] == "--uishot-max") uiShotMax = true;      // the title bar of a maximised window
        else if (args[i] == "--uishot-studio" && i + 1 < args.size()) uiShotStudio = std::atoi(args[++i].c_str());
        else if (args[i] == "--uishot-frames" && i + 1 < args.size()) uiShotFrames = std::atoi(args[++i].c_str());
        else if (args[i] == "--uishot-menu" && i + 1 < args.size()) uiShotMenu = args[++i];
        else if (args[i] == "--uishot-theme" && i + 1 < args.size()) uiShotTheme = args[++i];
        else if (args[i] == "--uishot-scale" && i + 1 < args.size()) uiShotScale = (float)std::atof(args[++i].c_str());
        else if (args[i].rfind("--", 0) != 0) startFile = args[i];
    }
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::string exeDir = cr::u8str(fs::path(exe).parent_path());
    {
        wchar_t* appdata = nullptr; size_t n = 0;
        _wdupenv_s(&appdata, &n, L"APPDATA");
        fs::path d = appdata ? fs::path(appdata) / "13STUDIO" / "4DCASE_RENDERING" : fs::path(exe).parent_path();
        free(appdata);
        std::error_code ec; fs::create_directories(d, ec);
        gCrashDir = d.wstring();
    }
    SetUnhandledExceptionFilter(crashHandler);
    SetProcessDPIAware();

    // background mode for scripts (C4DR_BACKGROUND=1 or =1600x960, or --background): the window is never shown and never gets the focus
    int bgW = 1600, bgH = 960;
    if (const char* e = getenv("C4DR_BACKGROUND")) if (*e && std::string(e) != "0") { gBackground = true; int w = 0, h = 0; if (sscanf(e, "%dx%d", &w, &h) == 2 && w >= 800 && h >= 500 && w <= 8192 && h <= 8192) { bgW = w; bgH = h; } }
    for (auto& a : args) if (a == "--background") gBackground = true;
    if (gBackground) SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    glfwSetErrorCallback(glfwError);
    if (!glfwInit()) { note(nullptr, L"Could not start the window system (GLFW).", L"4D CASE RENDERING", MB_ICONERROR); return 1; }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);   // our own title row, like 4D CASE
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    if (gBackground) { glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE); glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE); glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE); glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_FALSE); }
    if (!selftestReport.empty() || !uiShot.empty()) glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow* win = glfwCreateWindow(gBackground ? bgW : 1600, gBackground ? bgH : 960, "4D CASE RENDERING", nullptr, nullptr);
    if (!win) {
        note(nullptr, L"The graphics driver does not offer OpenGL 4.6.\nUpdate the GPU driver (NVIDIA / AMD / Intel) and try again.",
                    L"4D CASE RENDERING", MB_ICONERROR);
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(win);
    glfwSwapInterval(getenv("C4DR_FILM") ? 0 : 1);
    glewExperimental = GL_TRUE;
    if (glewInit() != GLEW_OK) { note(nullptr, L"OpenGL loader failed.", L"4D CASE RENDERING", MB_ICONERROR); return 1; }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    ImGui_ImplGlfw_InitForOpenGL(win, true);
    ImGui_ImplOpenGL3_Init("#version 460");

    cr::App app;
    gApp = &app;
    app.scripted = gBackground || !selftestReport.empty();
    if (!uiShot.empty()) app.holdSettings = true;   // a picture: no server, no start choice
    std::string err;
    bool isModel = false;
    if (!startFile.empty()) {
        std::string ext = cr::u8str(cr::u8path(startFile).extension());
        for (auto& c : ext) c = (char)std::tolower((unsigned char)c);
        isModel = ext != ".4dcr" && ext != ".3dcr";
    }
    if (!app.init(win, exeDir, isModel ? std::string() : startFile, err)) {
        note(nullptr, cr::u8path("4D CASE RENDERING could not start:\n" + err).wstring().c_str(), L"4D CASE RENDERING", MB_ICONERROR);
        return 1;
    }
    if (isModel) app.onDrop({startFile});
    if (selftestReport.empty() && uiShot.empty() && !gBackground) { app.guardWindow(); app.maximizeWindow(true); }
    if (!uiShot.empty()) {
        app.workspace = uiShotSpace; app.holdSettings = true; app.uiShotMenu = uiShotMenu;
        app.showAbout = uiShotAbout; app.maximized = uiShotMax;
        if (!uiShotPage.empty()) { app.showSettings = true; app.settingsUi.page = uiShotPage; }
        if (uiShotControl) app.showControl = true;
        if (uiShotStudio >= 0) app.applyStudioPreset(uiShotStudio);
        if (!uiShotTheme.empty()) c4dui::look().theme = uiShotTheme;
        if (uiShotScale > 0) c4dui::look().uiScale = c4dui::snapScale(uiShotScale);
        c4dui::touch();
        io.IniFilename = nullptr;    // the picture shows the standard panel layout
        app.resetLayout();
    }
    if (!uiShotMaterial.empty()) if (auto m = app.library.find(uiShotMaterial)) app.openMaterialEditor(*m);

    if (!selftestReport.empty()) {
        std::string rep;
        bool ok = app.selfTest(rep);
        std::ofstream f(cr::u8path(selftestReport));
        f << rep;
        fputs(rep.c_str(), stdout);
        app.shutdown();
        ImGui_ImplOpenGL3_Shutdown(); ImGui_ImplGlfw_Shutdown(); ImGui::DestroyContext();
        glfwDestroyWindow(win); glfwTerminate();
        return ok ? 0 : 3;
    }

    glfwSetDropCallback(win, [](GLFWwindow*, int n, const char** paths) {
        std::vector<std::string> v;
        for (int i = 0; i < n; ++i) v.push_back(paths[i]);
        if (gApp) gApp->onDrop(v);
    });
    glfwSetWindowCloseCallback(win, [](GLFWwindow* w) {
        if (gApp && !gApp->wantsClose()) { glfwSetWindowShouldClose(w, 0); gApp->requestClose(); }
    });

    double t0 = glfwGetTime();
    long frames = 0;
    double frameMsMax = 0, frameMsSum = 0;
    bool autoDone = false;
    while (!app.wantsClose()) {
        glfwPollEvents();
        if (glfwGetWindowAttrib(win, GLFW_ICONIFIED)) { glfwWaitEventsTimeout(0.1); continue; }
        double fs0 = glfwGetTime();
        if (scripted && !script.step(app)) break;
        app.preFrame();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        if (autotest > 0) {
            // scripted UI exercise: orbit, select parts and lights, nudge a light, swap a material
            double t = glfwGetTime() - t0;
            app.scene.camera.yaw += 0.6f;
            app.scene.camera.pitch = 8.f + 6.f * (float)std::sin(t * 0.7);
            app.scene.touchCam();
            app.interacting = (frames % 240) < 120;
            app.lastInteract = glfwGetTime();
            if (frames % 90 == 0 && !app.scene.model.parts.empty()) app.sel = {cr::Selection::Part, (int)(frames / 90 % app.scene.model.parts.size())};
            if (frames % 150 == 0 && !app.scene.lights.empty()) {
                auto& l = app.scene.lights[frames / 150 % app.scene.lights.size()];
                l.azimuth += 10; l.updateXform(); app.scene.touchLights();
            }
            if (frames % 400 == 0) app.assignMaterial((int)(frames / 400 % std::max<size_t>(1, app.scene.model.parts.size())),
                                                      *app.library.items[frames / 400 % app.library.items.size()]);
            if (t > autotest) autoDone = true;
        }
        app.followScreen();
        app.frame();
        ImGui::Render();
        int w, h;
        glfwGetFramebufferSize(win, &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(0.07f, 0.07f, 0.08f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (!script.shot.empty()) { savePicture(script.shot, w, h); script.shot.clear(); }
        if (!uiShot.empty() && frames >= (uiShotFrames > 0 ? uiShotFrames : uiShotMaterial.empty() ? 60 : 200)) {
            savePicture(uiShot, w, h);
            break;
        }
        if (gBackground) livePicture(app.rootDir, w, h);
        glfwSwapBuffers(win);
        double fms = (glfwGetTime() - fs0) * 1000.0;
        ++frames; frameMsSum += fms; frameMsMax = std::max(frameMsMax, frames > 30 ? fms : 0.0);
        if (autoDone) break;
        if (glfwWindowShouldClose(win) && autotest > 0) break;
    }
    if (autotest > 0) {
        double el = glfwGetTime() - t0;
        printf("autotest: %ld frames in %.1f s, %.1f fps average, worst frame %.1f ms, GL error 0x%x\n", frames, el, frames / el, frameMsMax, glGetError());
        std::ofstream f(fs::path(gCrashDir) / "autotest.txt");
        f << "frames " << frames << " seconds " << el << " fps " << frames / el << " worst_ms " << frameMsMax << "\n";
    }
    if (!gLive.empty()) { std::error_code ec; fs::remove(cr::u8path(gLive), ec); }
    app.shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}
