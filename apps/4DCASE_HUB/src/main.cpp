// 4D CASE HUB - Win32 window, OpenGL 3.3, Dear ImGui (same frame and look as 4D CASE CFD)
// Command line:
//   "4D CASE HUB.exe"                       the dashboard
//   --shot out.png [--size 1600x900]                render off-screen once the data is in, save a PNG and exit (tests)
//   --load-test out                               off-screen, with the real background scan: out_loading.png, out_done.png, out.txt (tests)
//   --bench out.txt                                 no window: start like the app and write how long each step takes (tests)
//   --dump out.txt                                  collect once, write what was found as text and exit (tests)
#include "gl/glload.h"
#include "MonitorApp.h"
#include "Mcp.h"
#include "app/Icons.h"
#include "app/Theme.h"
#include "app/Util.h"
#include "C4dWindow.h"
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

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

static MonitorApp* g_app = nullptr;
static HDC g_dc = nullptr;
static HGLRC g_rc = nullptr;

typedef HGLRC(WINAPI* PFNWGLCREATECONTEXTATTRIBSARBPROC)(HDC, HGLRC, const int*);
typedef BOOL(WINAPI* PFNWGLSWAPINTERVALEXTPROC)(int);
#define WGL_CONTEXT_MAJOR_VERSION_ARB 0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB 0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB 0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x00000001

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    LRESULT kept; if (c4dwin::keepOnScreen(hwnd, msg, wp, lp, kept)) return kept;
    switch (msg) {
        case WM_NCCALCSIZE:
            if (wp) {
                NCCALCSIZE_PARAMS* p = (NCCALCSIZE_PARAMS*)lp;
                if (IsZoomed(hwnd)) {
                    int fx = GetSystemMetrics(SM_CXFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                    int fy = GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                    p->rgrc[0].left += fx; p->rgrc[0].right -= fx; p->rgrc[0].top += fy; p->rgrc[0].bottom -= fy;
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
            mm->ptMinTrackSize.y = 560;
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

static bool createGL(HWND hwnd) {
    g_dc = GetDC(hwnd);
    PIXELFORMATDESCRIPTOR pfd{sizeof(pfd), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32};
    pfd.cDepthBits = 24;
    int pf = ChoosePixelFormat(g_dc, &pfd);
    if (!pf || !SetPixelFormat(g_dc, pf, &pfd)) return false;
    HGLRC tmp = wglCreateContext(g_dc);
    wglMakeCurrent(g_dc, tmp);
    auto create = (PFNWGLCREATECONTEXTATTRIBSARBPROC)(void*)wglGetProcAddress("wglCreateContextAttribsARB");
    if (create) {
        int attr[] = {WGL_CONTEXT_MAJOR_VERSION_ARB, 3, WGL_CONTEXT_MINOR_VERSION_ARB, 3, WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0};
        g_rc = create(g_dc, nullptr, attr);
    }
    wglMakeCurrent(nullptr, nullptr);
    if (g_rc) wglDeleteContext(tmp); else g_rc = tmp;
    wglMakeCurrent(g_dc, g_rc);
    if (!loadGL()) return false;
    auto swap = (PFNWGLSWAPINTERVALEXTPROC)(void*)wglGetProcAddress("wglSwapIntervalEXT");
    if (swap) swap(1);
    return true;
}

static const char* stateWord(JobState s) { return stateName(s); }

static int dump(const std::string& out) {
    Collector c;
    c.collectOnce();
    Sleep(1500);   // a second sample for CPU use
    c.collectOnce();
    auto s = c.snapshot();
    FILE* f = _wfopen(util::widen(out).c_str(), L"w");
    if (!f) return 2;
    fprintf(f, "host %s  cores %d/%d  cpu %.0f%%  ram free %.1f/%.1f GB  foam processes %d  collect %.0f ms\nqueue %s\n",
            s->host.c_str(), s->physicalCores, s->logicalCores, s->cpuPct, s->ramFreeGB, s->ramTotalGB, s->foamProcesses, s->collectMs, s->queueDir.c_str());
    for (auto& j : s->jobs) {
        fprintf(f, "\n[%s] %s\n  case %s\n  solver %s  step %s  cores %d  cpu %.2f  mem %.1f GB  live %d  queue %s order %d\n",
                stateWord(j.state), j.name.c_str(), j.caseDir.c_str(), j.solver.c_str(), j.step.c_str(), j.cores, j.cpu, j.memBytes / 1073741824.0, (int)j.live, j.id.c_str(), j.order);
        fprintf(f, "  log %s\n  exec %s\n  t0 %g  t %g  tEnd %g  progress %.4f  iter %d  rate %g/s  s/step %.2f  courant %g\n",
                j.logPath.c_str(), j.exec.c_str(), j.t0, j.t, j.tEnd, j.progress(), (int)j.iterBased, j.rate, j.secPerStep, j.courantMax);
        fprintf(f, "  elapsed %.0f s  eta %.0f s  started %s  plan %s -> %s  source %s  hist %d  tail %d\n",
                j.elapsed, j.eta, fmtClock(j.startedUnix).c_str(), fmtClock((int64_t)j.planStart).c_str(), fmtClock((int64_t)j.planEnd).c_str(), j.source.c_str(),
                (int)j.hist.size(), (int)j.tail.size());
    }
    Tools t;
    t.collectOnce();
    if (auto ts = t.snapshot())
        for (auto& x : ts->tools)
            fprintf(f, "\ntool %s  version %s  launcher %s  zip %s  running %d  window %s  port %d api %d\n", x.title.c_str(), x.version.c_str(),
                    x.launcher.c_str(), x.zip.c_str(), (int)x.running, x.windowTitle.c_str(), x.port, (int)x.apiUp);
    if (auto ts = t.snapshot())
        for (auto& x : ts->apps)
            fprintf(f, "\nbackground %s %s  project %s  document %s  pid %u  port %d  memory %.2f GB  picture %s\n", x.title.c_str(), x.version.c_str(), x.project.c_str(), x.document.c_str(),
                    x.pid, x.ports.empty() ? 0 : x.ports[0], x.memGB, x.picture.c_str());
    fclose(f);
    return 0;
}

// the start of the app without its window: when is the list there, the runs, the new cases, the sizes
static int bench(const std::string& out) {
    FILE* f = _wfopen(util::widen(out).c_str(), L"w");
    if (!f) return 2;
    auto t = [] { return util::secondsSinceStart(); };
    double t0 = t();
    Library lib;
    Collector col;
    Tools tools;
    lib.start();
    auto s = lib.snapshot();
    fprintf(f, "%7.2f s  list of the last time: %d cases\n", t() - t0, s ? (int)s->cases.size() : 0);
    col.start(3.0);
    tools.diskBusy = [&lib] { return lib.loadProgress().phase < LoadProgress::Reading; };
    tools.start();
    bool seen = false, searched = false;
    bool runs = false, logs = false, list = s != nullptr;
    int phase = -1;
    while (t() - t0 < 1800) {
        Sleep(20);
        auto c = col.snapshot();
        if (c && !runs) { runs = true; fprintf(f, "%7.2f s  runs on the screen: %d (first look %.0f ms)\n", t() - t0, (int)c->jobs.size(), c->collectMs); }
        if (c && !logs && !col.reading()) { logs = true; fprintf(f, "%7.2f s  all old logs read\n", t() - t0); }
        if (auto x = tools.snapshot(); x && !seen) { seen = true; fprintf(f, "%7.2f s  tools on the screen, %s\n", t() - t0, x->tools[0].launcher.c_str()); }
        if (!searched && tools.searched()) { searched = true; fprintf(f, "%7.2f s  drives searched for tools\n", t() - t0); }
        s = lib.snapshot();
        if (s && !list) { list = true; fprintf(f, "%7.2f s  list complete: %d cases\n", t() - t0, (int)s->cases.size()); }
        LoadProgress p = lib.loadProgress();
        if (p.phase != phase) { phase = p.phase; fprintf(f, "%7.2f s  phase %d  %d of %d\n", t() - t0, phase, p.done, p.total); fflush(f); }
        if (logs && searched && s && !s->scanning) break;
    }
    double bytes = 0;
    long long files = 0;
    if (s) for (auto& c : s->cases) { bytes += (double)c.bytes; files += std::max(0LL, c.files); }
    if (s) fprintf(f, "%7.2f s  done: search %.2f s, read %.2f s, sizes of %d cases %.2f s; %.1f GB in %lld files\n", t() - t0, s->walkSeconds, s->readSeconds, s->measured, s->sizeSeconds,
                   bytes / 1073741824.0, files);
    Sleep(7000);
    if (auto c = col.snapshot()) fprintf(f, "later look at the runs: %.0f ms\n", c->collectMs);
    FILETIME a, b, k, u;
    if (GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u))
        fprintf(f, "CPU time used: %.2f s\n", (((uint64_t)k.dwHighDateTime << 32 | k.dwLowDateTime) + ((uint64_t)u.dwHighDateTime << 32 | u.dwLowDateTime)) * 1e-7);
    fclose(f);
    col.stop();
    tools.stop();
    lib.stop();
    return 0;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    // Normal priority: the window must answer while a solver keeps every core busy. It needs well under one per cent of the CPU;
    // the threads that collect data in the background run below normal.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::string play, iniTest;   // tests: mouse steps from a file, and a layout file for --shot
    std::string shot, benchOut, dumpOut, stopCase, loadTest, hideList, settingsPage;
    bool controlTest = false, iconSheet = false, writeNow = false, mcp = false, about = false, settingsTest = false;
    int W = 1600, H = 960;
    for (int i = 1; i < argc; ++i) {
        std::string a = util::narrow(argv[i]);
        if (a == "--shot" && i + 1 < argc) shot = util::narrow(argv[++i]);
        else if (a == "--load-test" && i + 1 < argc) shot = loadTest = util::narrow(argv[++i]);
        else if (a == "--play" && i + 1 < argc) play = util::narrow(argv[++i]);
        else if (a == "--public" && i + 1 < argc) hideList = util::narrow(argv[++i]);
        else if (a == "--layout" && i + 1 < argc) iniTest = util::narrow(argv[++i]);
        else if (a == "--write-now") writeNow = true;
        else if (a == "--mcp") mcp = true;
        else if (a == "--icons") iconSheet = true;   // with --shot: every icon at four sizes (tests)
        else if (a == "--about") about = true;
        else if (a == "--control") controlTest = true;
        else if (a == "--settings") settingsTest = true;
        else if (a.rfind("--settings=", 0) == 0) { settingsTest = true; settingsPage = a.substr(11); }
        else if (a == "--stop" && i + 1 < argc) stopCase = util::narrow(argv[++i]);
        else if (a == "--bench" && i + 1 < argc) benchOut = util::narrow(argv[++i]);
        else if (a == "--dump" && i + 1 < argc) dumpOut = util::narrow(argv[++i]);
        else if (a == "--size" && i + 1 < argc) sscanf(util::narrow(argv[++i]).c_str(), "%dx%d", &W, &H);
    }
    LocalFree(argv);
    if (mcp) return runMcpServer();   // stdio MCP server for Claude Desktop / Claude Code: no window
    if (!stopCase.empty()) {   // tests: the Stop button's code path, for one case folder
        Collector c;
        c.collectOnce();
        auto s = c.snapshot();
        std::string msg = "no live run in " + stopCase;
        bool ok = false;
        std::string k = util::lower(stopCase);
        for (auto& j : s->jobs)
            if (j.live && util::lower(j.caseDir) == k) {
                msg = "roots:";
                for (auto& r : j.stopRoots) msg += " " + r.name + "(" + std::to_string(r.pid) + ")";
                std::string m2;
                ok = stopJob(j, writeNow, m2);
                msg += " | " + m2;
            }
        FILE* f = _wfopen(util::widen(dumpOut.empty() ? "stop.txt" : dumpOut).c_str(), L"w");
        if (f) { fprintf(f, "%s\n", msg.c_str()); fclose(f); }
        return ok ? 0 : 3;
    }
    if (!dumpOut.empty()) return dump(dumpOut);
    if (!benchOut.empty()) return bench(benchOut);
    bool headless = !shot.empty();

    // one dashboard per user: bring the open one to the front
    HANDLE single = CreateMutexW(nullptr, TRUE, getenv("C4D_HUB_USER_DIR") ? L"Local\\13STUDIO_4DCASE_HUB_copy" : L"Local\\13STUDIO_4DCASE_HUB");
    if (!headless && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND other = FindWindowW(L"4DCASE_HUB", nullptr);
        if (other) { ShowWindow(other, IsIconic(other) ? SW_RESTORE : SW_SHOW); SetForegroundWindow(other); }
        return 0;
    }

    WNDCLASSEXW wc{sizeof(wc), CS_OWNDC, WndProc, 0, 0, inst, LoadIconW(inst, MAKEINTRESOURCEW(1)), LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, L"4DCASE_HUB", nullptr};
    wc.hIconSm = wc.hIcon;
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(headless ? WS_EX_TOOLWINDOW : 0, L"4DCASE_HUB", L"4D CASE HUB", WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT, W, H, nullptr, nullptr, inst, nullptr);
    if (!hwnd) return 1;
    MARGINS m{0, 0, 1, 0};
    DwmExtendFrameIntoClientArea(hwnd, &m);
    DWORD square = 1;   // DWMWCP_DONOTROUND: Windows 11 must not round the window (ignored on Windows 10)
    DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &square, sizeof square);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (!createGL(hwnd)) {
        MessageBoxW(nullptr, L"OpenGL 3.3 is not available (update the graphics driver).", L"4D CASE HUB", MB_ICONERROR);
        return 1;
    }
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    static std::string ini;
    bool newLayout = false;   // first start with the default layout of 0.5.6: the panels go there once, table columns and the rest stay
    {
        std::string d = hubDataDir();
        ini = util::join(d, "layout_v5.ini");
        const std::string old = util::join(d, "layout_v4.ini");
        if ((!headless || getenv("C4D_HUB_USER_DIR")) && !util::fileExists(ini) && util::fileExists(old)) newLayout = util::writeText(ini, util::readText(old));
        std::remove(util::join(d, "layout_v1.ini").c_str());
    }
    if (headless && !iniTest.empty()) ini = iniTest;
    io.IniFilename = headless && iniTest.empty() && !getenv("C4D_HUB_USER_DIR") ? nullptr : ini.c_str();
    std::vector<std::string> steps = play.empty() ? std::vector<std::string>() : util::split(util::readText(play), '\n');
    size_t step = 0;
    int rest = 12;
    float dpi = (float)GetDpiForWindow(hwnd) / 96.f;
    if (dpi < 1) dpi = 1;
    std::string res;
    for (std::string d = util::exeDir(); !d.empty(); d = util::parent(d)) {   // next to the exe, or up the tree (dev build)
        std::string r = util::join(d, "resources");
        if (util::fileExists(util::join(util::join(r, "fonts"), "Roboto-Regular.ttf"))) { res = r; break; }
        if (util::parent(d) == d) break;
    }
    theme::loadFonts(res.c_str());
    ImGui_ImplWin32_InitForOpenGL(hwnd);
    ImGui_ImplOpenGL3_Init("#version 330");

    MonitorApp app;
    app.headless = Tools::lookOnly = headless;
    app.loadSettings(dpi);
    theme::sync();
    if (newLayout) app.resetLayout();
    if (settingsTest) app.openSettings(settingsPage.empty() ? nullptr : settingsPage.c_str());
    if (!hideList.empty()) app.hideWords = util::split(util::lower(hideList), ',');
    if (about) app.openAbout();
    if (controlTest) app.openControl();
    g_app = &app;
    app.init((HWND__*)hwnd);
    if (headless && loadTest.empty()) app.hideLoading();   // --shot shows the dashboard itself
    if (headless && loadTest.empty() && !about && !controlTest && !settingsTest) { app.collector.collectOnce();   // a picture of a window needs no search of the disks
        Sleep(1200); app.collector.collectOnce(); app.library.scanOnce(Library::Quick); app.tools.collectOnce(); }
    app.collector.start(3.0);
    app.library.start();
    app.tools.diskBusy = [&app] { return app.library.loadProgress().phase < LoadProgress::Reading; };
    app.tools.start();
    if (!headless && app.openToolsAtStart()) app.tools.openAll();
    if (!headless) {
        ShowWindow(hwnd, SW_SHOWMAXIMIZED);
        UpdateWindow(hwnd);
    }

    bool done = false;
    int frames = 0;
    double lastInput = 0;
    while (!done) {
        // idle: about 4 frames per second (enough for the pulse and the 3 s data); input: full rate
        double now = util::secondsSinceStart();
        // while the loading window is open its ring turns: smooth, 30 to 60 frames per second
        if (app.loadingVisible() && !IsIconic(hwnd)) MsgWaitForMultipleObjects(0, nullptr, FALSE, 8, QS_ALLINPUT);
        else if (!headless && now - lastInput > 1.0) MsgWaitForMultipleObjects(0, nullptr, FALSE, IsIconic(hwnd) ? 1000 : 250, QS_ALLINPUT);
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) done = true;
            if (msg.message != WM_TIMER && msg.message != WM_PAINT) lastInput = util::secondsSinceStart();
        }
        if (done) break;
        if (!headless && IsIconic(hwnd)) continue;
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplWin32_NewFrame();
        if (headless) io.DisplaySize = ImVec2((float)W, (float)H);
        app.beforeFrame();
        ImGui::NewFrame();
        app.frame();
        if (iconSheet) {
            ImDrawList* dl = ImGui::GetForegroundDrawList();
            dl->AddRectFilled(ImVec2(0, 0), io.DisplaySize, theme::kPanel);
            const float cw = W / 8.f, ch = H / 6.f;
            for (int i = 0; i <= (int)Icon::Wind; ++i) {
                float x = (i % 8) * cw + 8, y = (i / 8) * ch + 8;
                const float sz[] = {96, 48, 26, 18};
                for (float s : sz) { drawIcon(dl, (Icon)i, ImVec2(x, y), s, theme::kIcon, theme::kIconLight); if (s > 90) x += s + 14; else y += s + 8; }
            }
        }
        ImGui::Render();
        RECT rc;
        GetClientRect(hwnd, &rc);
        static unsigned fbo = 0, tex = 0;
        if (headless && !fbo) {
            glGenFramebuffers(1, &fbo);
            glGenTextures(1, &tex);
            glBindTexture(GL_TEXTURE_2D, tex);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        }
        if (headless) glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, headless ? W : rc.right, headless ? H : rc.bottom);
        glClearColor(0.106f, 0.11f, 0.122f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        ++frames;
        if (headless) {
            // --load-test: one picture per loading step, one of "loaded", one after the window closed, and the times
            static int lastPhase = -1, phaseFrames = 0;
            bool last = loadTest.empty() ? frames >= 12 : !app.loadingVisible();
            bool take = last && loadTest.empty();
            if (!steps.empty()) {   // move x y | down | up | drag x y (ten steps) | wait n | shot file
                last = take = false;
                if (--rest <= 0) {
                    rest = 2;
                    if (step >= steps.size()) last = true;
                    else {
                        const std::string& c = steps[step++];
                        float x = 0, y = 0;
                        char f[400];
                        if (sscanf(c.c_str(), "move %f %f", &x, &y) == 2) io.AddMousePosEvent(x, y);
                        else if (c.rfind("down", 0) == 0) io.AddMouseButtonEvent(0, true);
                        else if (c.rfind("up", 0) == 0) io.AddMouseButtonEvent(0, false);
                        else if (c.rfind("rdown", 0) == 0) io.AddMouseButtonEvent(1, true);
                        else if (c.rfind("rup", 0) == 0) io.AddMouseButtonEvent(1, false);
                        else if (sscanf(c.c_str(), "wait %f", &x) == 1) rest = (int)x;
                        else if (sscanf(c.c_str(), "shot %399[^\r\n]", f) == 1) { shot = f; take = true; }
                    }
                }
            }
            if (!loadTest.empty()) {
                LoadProgress lp = app.library.loadProgress();
                int ph = last ? 4 : lp.phase;
                if (ph != lastPhase) {
                    lastPhase = ph;
                    phaseFrames = 0;
                    FILE* f = _wfopen(util::widen(loadTest + ".txt").c_str(), L"a");
                    if (f) { fprintf(f, "%.2f s phase %d, %d found, frame %d\n", util::secondsSinceStart(), ph, lp.found, frames); fclose(f); }
                }
                take = last || ++phaseFrames == 8;
                shot = loadTest + "_" + std::to_string(ph) + ".png";
            }
            if (take) {
                std::vector<unsigned char> px((size_t)W * H * 4), row((size_t)W * 4);
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
                for (int y = 0; y < H / 2; ++y) {
                    memcpy(row.data(), &px[(size_t)y * W * 4], W * 4);
                    memcpy(&px[(size_t)y * W * 4], &px[(size_t)(H - 1 - y) * W * 4], W * 4);
                    memcpy(&px[(size_t)(H - 1 - y) * W * 4], row.data(), W * 4);
                }
                stbi_write_png(shot.c_str(), W, H, 4, px.data(), W * 4);
            }
            if (last) { if (io.IniFilename) ImGui::SaveIniSettingsToDisk(io.IniFilename); DestroyWindow(hwnd); }
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        } else SwapBuffers(g_dc);
        if (app.wantsClose()) DestroyWindow(hwnd);
    }
    app.shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(g_rc);
    ReleaseDC(hwnd, g_dc);
    if (single) CloseHandle(single);
    return 0;
}
