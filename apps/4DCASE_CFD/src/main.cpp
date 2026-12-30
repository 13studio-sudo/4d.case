// 4D CASE CFD - Win32 window, OpenGL 3.3 context, Dear ImGui, main loop
// Command line:
//   4DCASE_CFD.exe [case]                      case = "sample" (default), an OpenFOAM case folder or a .cfdcase file
//   --shot out.png [--ws setup|mesh|solve|results] [--size 1600x900] [--results RUNDIR]
//   --offscreen 3840x2160 [--api-port 47421]   no window on screen: frames are drawn offscreen with the person's panel
//                                              layout (read only) and saved by the API "snap" (films without the screen)
//                                              render off-screen, save the viewport as PNG and exit (tests)
#include "gl/glload.h"
#include "app/App.h"
#include "app/Theme.h"
#include "app/Util.h"
#include "ui3d/C4dWindow.h"
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_win32.h>
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <cstdio>
#include <cstring>
#include <stb_image_write.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

static App* g_app = nullptr;
static HDC g_dc = nullptr;
static HGLRC g_rc = nullptr;
static bool g_headless = false;

typedef HGLRC(WINAPI* PFNWGLCREATECONTEXTATTRIBSARBPROC)(HDC, HGLRC, const int*);
typedef BOOL(WINAPI* PFNWGLSWAPINTERVALEXTPROC)(int);
#define WGL_CONTEXT_MAJOR_VERSION_ARB 0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB 0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB 0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x00000001

static LONG WINAPI crashHandler(EXCEPTION_POINTERS* e) {
    std::string p = util::join(util::appDataDir(), "crash_" + util::nowStamp() + ".txt");
    FILE* f = _wfopen(util::widen(p).c_str(), L"w");
    if (f) {
        fprintf(f, "4D CASE CFD %s crashed\nexception 0x%08lX at %p\n", CFD_VERSION, e->ExceptionRecord->ExceptionCode, e->ExceptionRecord->ExceptionAddress);
        fclose(f);
    }
    if (!g_headless)
        MessageBoxW(nullptr, util::widen("4D CASE CFD stopped unexpectedly.\nA report was written to:\n" + p).c_str(), L"4D CASE CFD", MB_ICONERROR);
    return EXCEPTION_EXECUTE_HANDLER;
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    LRESULT kept; if (c4dwin::keepOnScreen(hwnd, msg, wp, lp, kept)) return kept;
    switch (msg) {
        case WM_SYSCOMMAND:
            // a lone Alt press would start the (invisible) window menu loop: Windows then holds the UI thread until the
            // next key, and the app (and its local API) stops answering
            if ((wp & 0xFFF0) == SC_KEYMENU) return 0;
            break;
        case WM_NCCALCSIZE:
            if (wp) {
                // remove the standard frame but keep a thin resize border when not maximised
                NCCALCSIZE_PARAMS* p = (NCCALCSIZE_PARAMS*)lp;
                if (IsZoomed(hwnd)) {
                    // maximised: the client area is exactly the monitor's work area. The frame metrics depend on the DPI context
                    // of the calling thread (5, 8 or 11 px at 150 %), which shifted the whole UI by 3 px now and then
                    MONITORINFO mi{sizeof(mi)};
                    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) p->rgrc[0] = mi.rcWork;
                    else {
                        int fx = GetSystemMetrics(SM_CXFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                        int fy = GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                        p->rgrc[0].left += fx; p->rgrc[0].right -= fx; p->rgrc[0].top += fy; p->rgrc[0].bottom -= fy;
                    }
                }
                return 0;
            }
            break;
        case WM_NCHITTEST: {
            POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd, &pt);
            RECT rc;
            GetClientRect(hwnd, &rc);
            const int b = 6;
            if (!IsZoomed(hwnd)) {
                bool L = pt.x < b, R = pt.x >= rc.right - b, T = pt.y < b, B = pt.y >= rc.bottom - b;
                if (T && L) return HTTOPLEFT;
                if (T && R) return HTTOPRIGHT;
                if (B && L) return HTBOTTOMLEFT;
                if (B && R) return HTBOTTOMRIGHT;
                if (L) return HTLEFT;
                if (R) return HTRIGHT;
                if (T) return HTTOP;
                if (B) return HTBOTTOM;
            }
            if (g_app && g_app->titleBarHit((float)pt.x, (float)pt.y)) return HTCAPTION;
            return HTCLIENT;
        }
        case WM_GETMINMAXINFO: {
            MINMAXINFO* mm = (MINMAXINFO*)lp;
            mm->ptMinTrackSize.x = 900;
            mm->ptMinTrackSize.y = 600;
            return 0;
        }
        case WM_DROPFILES: {
            HDROP h = (HDROP)wp;
            UINT n = DragQueryFileW(h, 0xFFFFFFFF, nullptr, 0);
            std::vector<std::string> files;
            for (UINT i = 0; i < n; ++i) {
                wchar_t buf[MAX_PATH];
                DragQueryFileW(h, i, buf, MAX_PATH);
                files.push_back(util::narrow(buf));
            }
            DragFinish(h);
            if (g_app) g_app->onDropFiles(files);
            return 0;
        }
        case WM_CLOSE:
            if (g_app) { g_app->requestClose(); return 0; }
            break;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return true;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static bool createGL(HWND hwnd, std::string& err) {
    g_dc = GetDC(hwnd);
    PIXELFORMATDESCRIPTOR pfd{sizeof(pfd), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32};
    pfd.cDepthBits = 24;
    pfd.cStencilBits = 8;
    int pf = ChoosePixelFormat(g_dc, &pfd);
    if (!pf || !SetPixelFormat(g_dc, pf, &pfd)) { err = "No OpenGL pixel format"; return false; }
    HGLRC tmp = wglCreateContext(g_dc);
    wglMakeCurrent(g_dc, tmp);
    auto create = (PFNWGLCREATECONTEXTATTRIBSARBPROC)wglGetProcAddress("wglCreateContextAttribsARB");
    if (create) {
        int attr[] = {WGL_CONTEXT_MAJOR_VERSION_ARB, 3, WGL_CONTEXT_MINOR_VERSION_ARB, 3, WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0};
        g_rc = create(g_dc, nullptr, attr);
    }
    wglMakeCurrent(nullptr, nullptr);
    if (g_rc) wglDeleteContext(tmp); else g_rc = tmp;
    wglMakeCurrent(g_dc, g_rc);
    if (!loadGL()) { err = "OpenGL 3.3 is not available (update the graphics driver)"; return false; }
    auto swap = (PFNWGLSWAPINTERVALEXTPROC)wglGetProcAddress("wglSwapIntervalEXT");
    if (swap) swap(1);
    return true;
}

// --offscreen: a small picture of the hidden window for 4D CASE HUB, <program folder>\temp\live_<pid>.jpg, every 4 s
static std::filesystem::path g_live;
static void livePicture(int w, int h) {
    namespace fs = std::filesystem;
    static ULONGLONG last = 0;
    if (GetTickCount64() - last < 4000 || w < 64 || h < 64) return;
    last = GetTickCount64();
    std::error_code ec;
    if (g_live.empty()) {
        std::string exe = util::exeDir();
        fs::path dir = fs::path(util::widen(util::lower(util::filename(exe)) == "bin" ? util::parent(exe) : exe)) / "temp";
        fs::create_directories(dir, ec);
        std::vector<fs::path> old;   // left by copies that were ended: not written for a minute
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code e2;
            auto t = fs::last_write_time(it->path(), e2);
            if (it->path().filename().wstring().rfind(L"live_", 0) == 0 && !e2 && fs::file_time_type::clock::now() - t > std::chrono::minutes(1)) old.push_back(it->path());
        }
        for (auto& o : old) fs::remove(o, ec);
        g_live = dir / ("live_" + std::to_string(GetCurrentProcessId()) + ".jpg");
    }
    std::vector<unsigned char> px((size_t)w * h * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    const int f = std::max(1, w / 720), W = w / f, H = h / f;
    std::vector<unsigned char> o((size_t)W * H * 3);
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) for (int c = 0; c < 3; ++c) {
        int a = 0;
        for (int j = 0; j < f; ++j) for (int i = 0; i < f; ++i) a += px[((size_t)(h - 1 - y * f - j) * w + x * f + i) * 4 + c];
        o[((size_t)y * W + x) * 3 + c] = (unsigned char)(a / (f * f));
    }
    std::string jpg;
    stbi_write_jpg_to_func([](void* c, void* d, int n) { ((std::string*)c)->append((char*)d, n); }, &jpg, W, H, 3, o.data(), 82);
    fs::path tmp = g_live;
    tmp += ".tmp";
    {
        std::ofstream s(tmp, std::ios::binary);
        s.write(jpg.data(), (std::streamsize)jpg.size());
        if (!s) return;
    }
    fs::rename(tmp, g_live, ec);   // the HUB never sees half a picture
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    SetUnhandledExceptionFilter(crashHandler);
    DisableProcessWindowsGhosting();     // no "Not Responding" ghost window with a standard title bar (screen films)
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::string shot, startCase, results;
    std::vector<std::string> cmds;
    int stress = 0;
    std::string stressGeom;
    Workspace ws = Workspace::Setup;
    int W = 1600, H = 960;
    bool offscreen = false;
    int apiPort = 0;
    for (int i = 1; i < argc; ++i) {
        std::string a = util::narrow(argv[i]);
        if (a == "--shot" && i + 1 < argc) shot = util::narrow(argv[++i]);
        else if (a == "--results" && i + 1 < argc) results = util::narrow(argv[++i]);
        else if (a == "--ws" && i + 1 < argc) {
            std::string w = util::narrow(argv[++i]);
            ws = w == "mesh" ? Workspace::Mesh : w == "solve" ? Workspace::Solve : w == "results" ? Workspace::Results : Workspace::Setup;
        } else if (a == "--size" && i + 1 < argc) {
            std::string s = util::narrow(argv[++i]);
            sscanf(s.c_str(), "%dx%d", &W, &H);
        } else if (a == "--offscreen" && i + 1 < argc) {   // films: no window on screen, frames saved by the API "snap"
            std::string s = util::narrow(argv[++i]);
            sscanf(s.c_str(), "%dx%d", &W, &H);
            offscreen = true;
        } else if (a == "--api-port" && i + 1 < argc) apiPort = _wtoi(argv[++i]);
        else if (a == "--cmd" && i + 1 < argc) cmds.push_back(util::narrow(argv[++i]));
        else if (a == "--stress" && i + 1 < argc) stress = _wtoi(argv[++i]);
        else if (a == "--stress-geom" && i + 1 < argc) stressGeom = util::narrow(argv[++i]);
        else if (a.size() && a[0] != '-') startCase = a;
    }
    bool mcp = false;
    for (int i = 1; i < argc; ++i) mcp |= wcscmp(argv[i], L"--mcp") == 0;
    LocalFree(argv);
    if (mcp) return runCfdMcpServer();   // stdio MCP server for Claude Desktop / Claude Code: no window
    g_headless = !shot.empty() || offscreen || stress > 0;   // the stress test too: no window on the person's screen

    WNDCLASSEXW wc{sizeof(wc), CS_OWNDC, WndProc, 0, 0, inst, LoadIconW(inst, MAKEINTRESOURCEW(1)), LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, L"4DCASE_CFD", nullptr};
    wc.hIconSm = wc.hIcon;
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(WS_EX_ACCEPTFILES | (g_headless ? WS_EX_TOOLWINDOW : 0), L"4DCASE_CFD", L"4D CASE CFD",
                                WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, W, H, nullptr, nullptr, inst, nullptr);
    if (!hwnd) return 1;
    MARGINS m{0, 0, 1, 0};
    DwmExtendFrameIntoClientArea(hwnd, &m);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    std::string err;
    if (!createGL(hwnd, err)) {
        MessageBoxW(nullptr, util::widen(err).c_str(), L"4D CASE CFD", MB_ICONERROR);
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    static std::string ini = util::join(util::appDataDir(), "layout_v5.ini");
    for (const char* oldIni : {"layout.ini", "layout_v2.ini", "layout_v3.ini", "layout_v4.ini"})   // earlier layouts
        std::remove(util::join(util::appDataDir(), oldIni).c_str());
    io.IniFilename = g_headless ? nullptr : ini.c_str();
    // offscreen films use the person's panel layout, read only (the film frames match the app on screen)
    if (offscreen && util::fileExists(ini)) ImGui::LoadIniSettingsFromDisk(ini.c_str());
    // The UI scale setting (SETTINGS > Appearance) alone sizes the UI, as in 4D CASE, so the same percentage looks the same
    // in both apps whatever the Windows display scale is.
    {
        Settings st;
        st.load();
        if (!g_headless && !util::fileExists(util::join(util::appDataDir(), "settings.json")))   // the first start takes the Windows display scale
            c4dui::look().uiScale = c4dui::snapScale(GetDpiForWindow(hwnd) / 96.f), c4dui::touch();
    }
    std::string res = util::join(util::exeDir(), "resources");
    if (!util::dirExists(res)) res = util::join(util::parent(util::exeDir()), "resources");
    theme::loadFonts(res.c_str());
    theme::apply();
    ImGui_ImplWin32_InitForOpenGL(hwnd);
    ImGui_ImplOpenGL3_Init("#version 330");

    App app;
    app.shotPath = shot;
    app.offscreen = offscreen;
    if (apiPort > 0) app.apiPort = apiPort;
    app.startCase = startCase;
    app.startWs = ws;
    app.startCommands = cmds;
    app.stressFrames = stress;
    app.stressGeometry = stressGeom;
    app.stressResults = results;
    g_app = &app;
    if (!app.init((HWND__*)hwnd, err)) {
        MessageBoxW(nullptr, util::widen("Start failed: " + err).c_str(), L"4D CASE CFD", MB_ICONERROR);
        return 1;
    }
    if (!results.empty() && stress == 0) app.onDropFiles({results});
    app.runStartCommands();
    if (!g_headless) {
        ShowWindow(hwnd, SW_SHOWMAXIMIZED);
        UpdateWindow(hwnd);
    }

    bool done = false;
    int frames = 0;
    while (!done) {
        MSG msg;
        bool idle = true;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) done = true;
            idle = false;
        }
        if (done) break;
        if (!g_headless && IsIconic(hwnd)) { Sleep(30); continue; }
        app.beforeFrame();   // a new UI scale, theme or panel layout, between two frames
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplWin32_NewFrame();
        if (g_headless) io.DisplaySize = ImVec2((float)W, (float)H);
        LARGE_INTEGER q0, q1, qf;
        QueryPerformanceCounter(&q0);
        ImGui::NewFrame();
        app.frame();
        ImGui::Render();
        RECT rc;
        GetClientRect(hwnd, &rc);
        static unsigned shotFbo = 0, shotTex = 0;
        if (g_headless && !shotFbo) {
            glGenFramebuffers(1, &shotFbo);
            glGenTextures(1, &shotTex);
            glBindTexture(GL_TEXTURE_2D, shotTex);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glBindFramebuffer(GL_FRAMEBUFFER, shotFbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, shotTex, 0);
        }
        if (g_headless) glBindFramebuffer(GL_FRAMEBUFFER, shotFbo);
        glViewport(0, 0, g_headless ? W : rc.right, g_headless ? H : rc.bottom);
        const ImVec4 cc = ImGui::ColorConvertU32ToFloat4(theme::kTitle);
        glClearColor(cc.x, cc.y, cc.z, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glFinish();
        QueryPerformanceCounter(&q1);
        QueryPerformanceFrequency(&qf);
        {
            double ms = (q1.QuadPart - q0.QuadPart) * 1000.0 / qf.QuadPart;
            if (frames > 5) { app.frameMsSum += ms; app.frameMsMax = std::max(app.frameMsMax, ms); app.frameCount++; }
        }
        ++frames;
        if (offscreen) {
            // API "snap": the frame just drawn goes to a JPG / PNG, then the call is answered
            std::string sp = app.snapPath();
            if (!sp.empty()) {
                std::vector<unsigned char> px((size_t)W * H * 4), row((size_t)W * 4);
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
                for (int y = 0; y < H / 2; ++y) {
                    memcpy(row.data(), &px[(size_t)y * W * 4], W * 4);
                    memcpy(&px[(size_t)y * W * 4], &px[(size_t)(H - 1 - y) * W * 4], W * 4);
                    memcpy(&px[(size_t)(H - 1 - y) * W * 4], row.data(), W * 4);
                }
                std::string lo = util::lower(sp);
                bool jpg = lo.size() > 4 && (lo.substr(lo.size() - 4) == ".jpg" || lo.substr(lo.size() - 5) == ".jpeg");
                if (jpg) {   // RGB for JPEG
                    for (size_t i = 0, n = (size_t)W * H; i < n; ++i) { px[3 * i] = px[4 * i]; px[3 * i + 1] = px[4 * i + 1]; px[3 * i + 2] = px[4 * i + 2]; }
                }
                bool ok = jpg ? stbi_write_jpg(sp.c_str(), W, H, 3, px.data(), app.snapQuality()) != 0
                              : stbi_write_png(sp.c_str(), W, H, 4, px.data(), W * 4) != 0;
                app.snapDone(ok);
            } else Sleep(1);
            livePicture(W, H);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        } else if (g_headless && stress == 0) {
            // the results surfaces load in the background: wait until they are in, then save the whole window
            if ((frames >= 150 && !app.busy()) || (frames >= 40 && !app.busy() && app.idleForShot())) {
                std::vector<unsigned char> px((size_t)W * H * 4), row((size_t)W * 4);
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
                for (int y = 0; y < H / 2; ++y) {
                    memcpy(row.data(), &px[(size_t)y * W * 4], W * 4);
                    memcpy(&px[(size_t)y * W * 4], &px[(size_t)(H - 1 - y) * W * 4], W * 4);
                    memcpy(&px[(size_t)(H - 1 - y) * W * 4], row.data(), W * 4);
                }
                stbi_write_png(shot.c_str(), W, H, 4, px.data(), W * 4);
                DestroyWindow(hwnd);
            }
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        } else if (g_headless) glBindFramebuffer(GL_FRAMEBUFFER, 0);
        else SwapBuffers(g_dc);
        if (app.wantsClose()) DestroyWindow(hwnd);
        (void)idle;
    }
    if (!g_live.empty()) { std::error_code ec; std::filesystem::remove(g_live, ec); }
    app.shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(g_rc);
    ReleaseDC(hwnd, g_dc);
    return 0;
}
