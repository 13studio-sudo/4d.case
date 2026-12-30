#ifdef _WIN32
#include "ui/suite/C4dWindow.h"
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <map>
#include <atomic>
#include <cmath>
#include <algorithm>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commdlg.h>
#include "app/Platform.h"
#include "core/Util.h"
#include "core/Log.h"
#include <glad/glad.h>
#include "stb_image.h"
#include "imgui.h"
#include "imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace c4d {
namespace plat {

static HWND s_hwnd = nullptr;
static HDC s_dc = nullptr;
static HGLRC s_rc = nullptr;
static bool s_quit = false;
static std::function<bool(int, int)> s_caption;
static int s_captionH = 34;
static bool s_fullscreen = false;
static WINDOWPLACEMENT s_prevPlacement{sizeof(WINDOWPLACEMENT)};
static std::vector<std::string> s_dropped;

static std::wstring W(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n); return w;
}
static std::string U(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr); return s;
}

static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    LRESULT kept; if (c4dwin::keepOnScreen(h, msg, wp, lp, kept)) return kept;
    if (ImGui_ImplWin32_WndProcHandler(h, msg, wp, lp)) return 1;
    switch (msg) {
    case WM_NCCALCSIZE:
        if (wp == TRUE && !s_fullscreen) {
            // client area covers the whole window; when maximized keep it inside the monitor
            NCCALCSIZE_PARAMS* p = (NCCALCSIZE_PARAMS*)lp;
            if (IsZoomed(h)) {
                // maximised: the client area is exactly the monitor's work area. The frame metrics depend on the DPI context
                // of the calling thread (5, 8 or 11 px at 150 %), which shifted the whole UI by 3 px now and then
                MONITORINFO mi{sizeof(mi)};
                if (GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) p->rgrc[0] = mi.rcWork;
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
        if (s_fullscreen) return HTCLIENT;
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        RECT rc; GetWindowRect(h, &rc);
        int b = (int)(6 * dpiScale());
        if (!IsZoomed(h)) {
            bool l = pt.x < rc.left + b, r = pt.x >= rc.right - b, t = pt.y < rc.top + b, bo = pt.y >= rc.bottom - b;
            if (t && l) return HTTOPLEFT; if (t && r) return HTTOPRIGHT; if (bo && l) return HTBOTTOMLEFT; if (bo && r) return HTBOTTOMRIGHT;
            if (l) return HTLEFT; if (r) return HTRIGHT; if (t) return HTTOP; if (bo) return HTBOTTOM;
        }
        POINT cp = pt; ScreenToClient(h, &cp);
        if (cp.y < s_captionH && s_caption && s_caption(cp.x, cp.y)) return HTCAPTION;
        return HTCLIENT;
    }
    case WM_NCACTIVATE: return DefWindowProcW(h, msg, wp, -1);
    case WM_GETMINMAXINFO: { MINMAXINFO* mm = (MINMAXINFO*)lp; mm->ptMinTrackSize.x = 800; mm->ptMinTrackSize.y = 500; return 0; }
    case WM_DROPFILES: {
        HDROP d = (HDROP)wp; UINT n = DragQueryFileW(d, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < n; i++) { wchar_t buf[MAX_PATH * 2]; DragQueryFileW(d, i, buf, MAX_PATH * 2); s_dropped.push_back(U(buf)); }
        DragFinish(d); return 0;
    }
    case WM_SYSCOMMAND: if ((wp & 0xfff0) == SC_KEYMENU) return 0; break;
    case WM_CLOSE: s_quit = true; return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

// ---------------------------------------------------------------- background mode
static int s_bg = -1, s_bgW = 1700, s_bgH = 1100;
static std::string s_bgClip;
void setBackground(const std::string& size) {
    s_bg = 1; int w = 0, h = 0;
    if (sscanf(size.c_str(), "%dx%d", &w, &h) == 2 && w >= 800 && h >= 500 && w <= 8192 && h <= 8192) { s_bgW = w; s_bgH = h; }
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
}
bool background() {
    if (s_bg < 0) { const char* e = getenv("C4D_BACKGROUND"); if (e && *e && std::string(e) != "0") setBackground(e); else s_bg = 0; }
    return s_bg == 1;
}
void backgroundRest() {
    static ULONGLONG last = 0; glFlush();
    ULONGLONG now = GetTickCount64(); if (now - last < 16) Sleep((DWORD)(16 - (now - last)));
    last = GetTickCount64();
}
void wake() { if (s_hwnd) PostMessageW(s_hwnd, WM_NULL, 0, 0); }
static std::map<FILE*, HANDLE> s_pipes;
FILE* openPipe(const std::string& cmdline) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE}; HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 1 << 20)) return nullptr;
    SetHandleInformation(wr, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si{}; si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = rd; si.hStdOutput = nul; si.hStdError = nul;
    PROCESS_INFORMATION pi{}; std::wstring c = W(cmdline);
    BOOL ok = CreateProcessW(nullptr, &c[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(rd); if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) { CloseHandle(wr); return nullptr; }
    CloseHandle(pi.hThread);
    int fd = _open_osfhandle((intptr_t)wr, 0); FILE* f = fd < 0 ? nullptr : _fdopen(fd, "wb");
    if (!f) { if (fd >= 0) _close(fd); else CloseHandle(wr); TerminateProcess(pi.hProcess, 1); CloseHandle(pi.hProcess); return nullptr; }
    s_pipes[f] = pi.hProcess; return f;
}
int closePipe(FILE* f) {
    if (!f) return -1;
    fclose(f); auto it = s_pipes.find(f); if (it == s_pipes.end()) return -1;
    DWORD code = 1; WaitForSingleObject(it->second, INFINITE); GetExitCodeProcess(it->second, &code); CloseHandle(it->second); s_pipes.erase(it);
    return (int)code;
}

typedef HGLRC(WINAPI* PFNWGLCREATECONTEXTATTRIBSARBPROC_)(HDC, HGLRC, const int*);
typedef BOOL(WINAPI* PFNWGLSWAPINTERVALEXTPROC_)(int);

bool createWindow(const char* title, int w, int h) {
    ImGui_ImplWin32_EnableDpiAwareness();
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW; wc.lpfnWndProc = WndProc; wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"4DCASE_WND";
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)); wc.hIconSm = wc.hIcon;
    RegisterClassExW(&wc);
    float s = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY));
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    w = std::min((int)(w * s), (int)(wa.right - wa.left)); h = std::min((int)(h * s), (int)(wa.bottom - wa.top));
    int x = wa.left + ((wa.right - wa.left) - w) / 2, y = wa.top + ((wa.bottom - wa.top) - h) / 2;
    if (background()) { x = wa.left; y = wa.top; w = s_bgW; h = s_bgH; }
    s_hwnd = CreateWindowExW(background() ? WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE : WS_EX_APPWINDOW | WS_EX_ACCEPTFILES, wc.lpszClassName, W(title).c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             x, y, w, h, nullptr, nullptr, inst, nullptr);
    if (!s_hwnd) return false;
    MARGINS m{0, 0, 0, 1}; DwmExtendFrameIntoClientArea(s_hwnd, &m);
    DWORD corner = 1; /* DWMWCP_DONOTROUND */ DwmSetWindowAttribute(s_hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof corner);
    BOOL dark = TRUE; DwmSetWindowAttribute(s_hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    SetWindowPos(s_hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

    s_dc = GetDC(s_hwnd);
    PIXELFORMATDESCRIPTOR pfd{sizeof(pfd), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32};
    pfd.cDepthBits = 24; pfd.cStencilBits = 8; pfd.iLayerType = PFD_MAIN_PLANE;
    int pf = ChoosePixelFormat(s_dc, &pfd); SetPixelFormat(s_dc, pf, &pfd);
    HGLRC tmp = wglCreateContext(s_dc); wglMakeCurrent(s_dc, tmp);
    auto createAttribs = (PFNWGLCREATECONTEXTATTRIBSARBPROC_)wglGetProcAddress("wglCreateContextAttribsARB");
    if (createAttribs) {
        const int attr[] = {0x2091, 3, 0x2092, 3, 0x9126, 0x00000001, 0}; // major 3, minor 3, core profile
        HGLRC rc = createAttribs(s_dc, nullptr, attr);
        if (rc) { wglMakeCurrent(nullptr, nullptr); wglDeleteContext(tmp); s_rc = rc; wglMakeCurrent(s_dc, s_rc); }
        else s_rc = tmp;
    } else s_rc = tmp;
    if (!gladLoadGL()) { if (!background()) MessageBoxA(s_hwnd, "OpenGL 3.3 is required.", "4D CASE", MB_ICONERROR); return false; }
    auto swapInterval = (PFNWGLSWAPINTERVALEXTPROC_)wglGetProcAddress("wglSwapIntervalEXT");
    if (swapInterval) swapInterval(1);
    Log::info("OpenGL %s | %s", (const char*)glGetString(GL_VERSION), (const char*)glGetString(GL_RENDERER));
    if (background()) { Log::info("Background mode: %d x %d, no window on the screen", s_bgW, s_bgH); return true; }
    ShowWindow(s_hwnd, getenv("C4D_WINDOWED") ? SW_SHOWNORMAL : SW_SHOWMAXIMIZED);
    UpdateWindow(s_hwnd);
    return true;
}

void destroyWindow() {
    wglMakeCurrent(nullptr, nullptr);
    if (s_rc) wglDeleteContext(s_rc);
    if (s_hwnd) { ReleaseDC(s_hwnd, s_dc); DestroyWindow(s_hwnd); }
}

void* nativeWindow() { return s_hwnd; }

bool pump(bool wait, int timeoutMs) {
    if (wait) MsgWaitForMultipleObjects(0, nullptr, FALSE, timeoutMs, QS_ALLINPUT);
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) return false;
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    return !s_quit;
}
void swap() { if (background()) backgroundRest(); else SwapBuffers(s_dc); }
void requestQuit() { s_quit = true; }
void resetQuitFlag() { s_quit = false; }
float dpiScale() { return s_hwnd ? ImGui_ImplWin32_GetDpiScaleForHwnd(s_hwnd) : 1.f; }
void minimize() { if (background()) return; ShowWindow(s_hwnd, SW_MINIMIZE); }
void toggleMaximize() { if (background()) return; ShowWindow(s_hwnd, IsZoomed(s_hwnd) ? SW_RESTORE : SW_MAXIMIZE); }
bool isMaximized() { return IsZoomed(s_hwnd); }
bool isFullscreen() { return s_fullscreen; }
void setFullscreen(bool on) {
    if (on == s_fullscreen || background()) return;
    s_fullscreen = on;
    if (on) {
        GetWindowPlacement(s_hwnd, &s_prevPlacement);
        MONITORINFO mi{sizeof mi}; GetMonitorInfoW(MonitorFromWindow(s_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
        SetWindowLongW(s_hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(s_hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED);
    } else {
        SetWindowLongW(s_hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VISIBLE);
        SetWindowPlacement(s_hwnd, &s_prevPlacement);
        SetWindowPos(s_hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    }
}
void setTitle(const std::string& t) { SetWindowTextW(s_hwnd, W(t).c_str()); }
void setCaptionTest(std::function<bool(int, int)> fn) { s_caption = std::move(fn); }
void setCaptionHeight(int px) { s_captionH = px; }

std::string exeDir() {
    wchar_t buf[MAX_PATH * 2]; GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    std::wstring p(buf); size_t k = p.find_last_of(L"\\/"); return U(p.substr(0, k));
}
std::string documentsDir() {
    wchar_t* path = nullptr; std::string r;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &path))) { r = U(path); CoTaskMemFree(path); }
    return r;
}
std::string userDir() {
    // C4D_USER_DIR: a test or second copy keeps its settings and layout apart from the designer's own
    if (const wchar_t* o = _wgetenv(L"C4D_USER_DIR")) if (*o) return U(o);
    wchar_t* path = nullptr; std::string r;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &path))) { r = U(path) + "\\13STUDIO\\4DCASE"; CoTaskMemFree(path); }
    return r;
}

static std::wstring filterW(const std::string& f) {
    std::wstring w = W(f); for (auto& c : w) if (c == L'|') c = 0; w.push_back(0); w.push_back(0); return w;
}
// While Claude drives, a file dialog runs on its own thread and this thread keeps pumping, so Claude can type the
// file name into the dialog (the designer sees the same modal dialog as always).
static std::function<void()> s_modalPump;
void setModalPump(std::function<void()> fn) { s_modalPump = std::move(fn); }
struct DialogJob { OPENFILENAMEW* of; bool save; BOOL r; };
static DWORD WINAPI dialogThread(LPVOID p) {
    auto* j = (DialogJob*)p;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    j->r = j->save ? GetSaveFileNameW(j->of) : GetOpenFileNameW(j->of);
    CoUninitialize();
    return 0;
}
static BOOL runFileDialog(OPENFILENAMEW& of, bool save) {
    if (background()) { Log::warn("Background mode: no file dialog; use doc.open, doc.save, import or export with a path"); return FALSE; }
    if (!s_modalPump) return save ? GetSaveFileNameW(&of) : GetOpenFileNameW(&of);
    DialogJob job{&of, save, FALSE};
    HANDLE th = CreateThread(nullptr, 0, dialogThread, &job, 0, nullptr);
    if (!th) return save ? GetSaveFileNameW(&of) : GetOpenFileNameW(&of);
    EnableWindow(s_hwnd, FALSE);
    bool quit = false; int quitCode = 0;
    while (MsgWaitForMultipleObjects(1, &th, FALSE, 25, QS_ALLINPUT) != WAIT_OBJECT_0) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { if (m.message == WM_QUIT) { quit = true; quitCode = (int)m.wParam; continue; } TranslateMessage(&m); DispatchMessageW(&m); }
        if (s_modalPump) s_modalPump();
    }
    CloseHandle(th);
    EnableWindow(s_hwnd, TRUE); SetForegroundWindow(s_hwnd);
    if (quit) PostQuitMessage(quitCode);
    return job.r;
}

std::string openDialog(const std::string& filter, const std::string& title) {
    wchar_t file[4096] = {0};
    std::wstring flt = filterW(filter), t = W(title);
    OPENFILENAMEW of{sizeof of}; of.hwndOwner = s_hwnd; of.lpstrFilter = flt.c_str(); of.lpstrFile = file; of.nMaxFile = 4096;
    of.lpstrTitle = t.c_str(); of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    return runFileDialog(of, false) ? U(file) : std::string();
}
std::string saveDialog(const std::string& filter, const std::string& defName, const std::string& title) {
    wchar_t file[4096] = {0};
    std::wstring dn = W(c4dfolder::startName(defName)); wcsncpy(file, dn.c_str(), 4095);
    std::wstring flt = filterW(filter), t = W(title);
    std::string ext = fileExt(defName); std::wstring we = W(ext);
    OPENFILENAMEW of{sizeof of}; of.hwndOwner = s_hwnd; of.lpstrFilter = flt.c_str(); of.lpstrFile = file; of.nMaxFile = 4096;
    of.lpstrTitle = t.c_str(); of.lpstrDefExt = we.empty() ? nullptr : we.c_str(); of.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (!runFileDialog(of, true)) return std::string();
    return c4dfolder::picked(U(file)) ? U(file) : std::string();
}

void setClipboard(const std::string& s) {
    if (background()) { s_bgClip = s; return; }
    if (!OpenClipboard(s_hwnd)) return;
    EmptyClipboard();
    std::wstring w = W(s);
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * 2);
    if (g) { memcpy(GlobalLock(g), w.c_str(), (w.size() + 1) * 2); GlobalUnlock(g); SetClipboardData(CF_UNICODETEXT, g); }
    CloseClipboard();
}
std::string getClipboard() {
    if (background()) return s_bgClip;
    std::string r;
    if (!OpenClipboard(s_hwnd)) return r;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) { const wchar_t* p = (const wchar_t*)GlobalLock(h); if (p) r = U(p); GlobalUnlock(h); }
    CloseClipboard();
    return r;
}
void openUrl(const std::string& url) { if (background()) { Log::warn("Background mode: not opened: %s", url.c_str()); return; } ShellExecuteW(nullptr, L"open", W(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
bool openConsole(const std::string& commandLine, const std::string& cwd) {
    if (background()) return false;
    STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
    std::wstring cmd = W(commandLine), dir = W(cwd);
    BOOL ok = CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, dir.empty() ? nullptr : dir.c_str(), &si, &pi);
    if (!ok) return false;
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return true;
}
void openFolder(const std::string& path) { if (background()) return; std::string p = path; for (auto& c : p) if (c == '/') c = '\\'; ShellExecuteW(nullptr, L"open", W(p).c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
std::string findOnPath(const std::string& exe) {
    wchar_t buf[MAX_PATH * 2];
    for (const wchar_t* ext : {L".exe", L".cmd", L".bat", L""}) if (SearchPathW(nullptr, W(exe).c_str(), ext, MAX_PATH * 2, buf, nullptr)) return U(buf);
    return {};
}
std::vector<std::string> droppedFiles() { auto v = s_dropped; s_dropped.clear(); return v; }

bool clipboardImage(std::vector<unsigned char>& rgba, int& w, int& h) {
    if (background()) return false;
    if (!OpenClipboard(s_hwnd)) return false;
    bool ok = false;
    UINT png = RegisterClipboardFormatW(L"PNG");
    if (png && IsClipboardFormatAvailable(png)) {   // browsers and the snipping tool also offer PNG (keeps transparency)
        if (HANDLE hd = GetClipboardData(png)) {
            const unsigned char* p = (const unsigned char*)GlobalLock(hd); SIZE_T n = GlobalSize(hd); int c = 0;
            unsigned char* px = p ? stbi_load_from_memory(p, (int)n, &w, &h, &c, 4) : nullptr;
            if (p) GlobalUnlock(hd);
            if (px) { rgba.assign(px, px + (size_t)w * h * 4); stbi_image_free(px); ok = true; }
        }
    }
    UINT fmt = IsClipboardFormatAvailable(CF_DIBV5) ? CF_DIBV5 : IsClipboardFormatAvailable(CF_DIB) ? CF_DIB : 0;
    if (!ok && fmt) {
        if (HANDLE hd = GetClipboardData(fmt)) {
            const BITMAPINFOHEADER* bh = (const BITMAPINFOHEADER*)GlobalLock(hd);
            if (bh && (bh->biBitCount == 24 || bh->biBitCount == 32) && (bh->biCompression == BI_RGB || bh->biCompression == BI_BITFIELDS) && bh->biWidth > 0 && bh->biHeight != 0) {
                w = bh->biWidth; h = std::abs(bh->biHeight); bool bottomUp = bh->biHeight > 0; int bpp = bh->biBitCount;
                const unsigned char* bits = (const unsigned char*)bh + bh->biSize + (bh->biCompression == BI_BITFIELDS && bh->biSize == sizeof(BITMAPINFOHEADER) ? 12 : 0);
                size_t stride = ((size_t)w * bpp + 31) / 32 * 4;
                rgba.resize((size_t)w * h * 4);
                bool anyAlpha = false;
                for (int y = 0; y < h; y++) {
                    const unsigned char* row = bits + stride * (bottomUp ? h - 1 - y : y);
                    for (int x = 0; x < w; x++) {
                        const unsigned char* q = row + (size_t)x * (bpp / 8); unsigned char* d = &rgba[((size_t)y * w + x) * 4];
                        d[0] = q[2]; d[1] = q[1]; d[2] = q[0]; d[3] = bpp == 32 ? q[3] : 255;
                        if (bpp == 32 && q[3]) anyAlpha = true;
                    }
                }
                if (bpp == 32 && !anyAlpha) for (size_t i = 3; i < rgba.size(); i += 4) rgba[i] = 255;   // 32-bit DIBs often carry no alpha
                ok = true;
            }
            if (bh) GlobalUnlock(hd);
        }
    }
    CloseClipboard();
    return ok;
}

std::vector<std::string> clipboardFiles() {
    std::vector<std::string> v;
    if (!IsClipboardFormatAvailable(CF_HDROP) || !OpenClipboard(s_hwnd)) return v;
    if (HANDLE hd = GetClipboardData(CF_HDROP)) {
        HDROP d = (HDROP)hd; UINT n = DragQueryFileW(d, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < n; i++) { wchar_t buf[MAX_PATH * 2]; if (DragQueryFileW(d, i, buf, MAX_PATH * 2)) v.push_back(U(buf)); }
    }
    CloseClipboard();
    return v;
}

void* createEvent(const std::string& name) { return CreateEventW(nullptr, TRUE, FALSE, W(name).c_str()); }
void setEvent(void* ev) { if (ev) SetEvent((HANDLE)ev); }
void closeHandle(void* h) { if (h) CloseHandle((HANDLE)h); }
void* startDetached(const std::string& cmdline, const std::string& cwd) {
    STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
    std::wstring cmd = W(cmdline), wd = W(cwd);
    if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_BREAKAWAY_FROM_JOB, nullptr, wd.empty() ? nullptr : wd.c_str(), &si, &pi)
        && !CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, wd.empty() ? nullptr : wd.c_str(), &si, &pi)) return nullptr;
    CloseHandle(pi.hThread);
    return pi.hProcess;
}
bool processRunning(void* h) { return h && WaitForSingleObject((HANDLE)h, 0) == WAIT_TIMEOUT; }

// ---------------------------------------------------------------- Process
Process::~Process() { kill(); if (reader.joinable()) reader.join(); }

bool Process::start(const std::string& cmdline, const std::string& cwd, const std::vector<std::pair<std::string, std::string>>& env) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE outR, outW, inR, inW;
    if (!CreatePipe(&outR, &outW, &sa, 0)) return false;
    SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
    if (!CreatePipe(&inR, &inW, &sa, 0)) return false;
    SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{sizeof si}; si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
    si.hStdOutput = outW; si.hStdError = outW; si.hStdInput = inR;
    PROCESS_INFORMATION pi{};
    // environment block: inherit + overrides
    std::wstring block;
    if (!env.empty()) {
        wchar_t* e = GetEnvironmentStringsW();
        for (wchar_t* p = e; *p; p += wcslen(p) + 1) {
            std::wstring kv = p; bool overridden = false;
            for (auto& o : env) if (_wcsnicmp(kv.c_str(), (W(o.first) + L"=").c_str(), o.first.size() + 1) == 0) overridden = true;
            if (!overridden) { block += kv; block.push_back(0); }
        }
        FreeEnvironmentStringsW(e);
        for (auto& o : env) { block += W(o.first) + L"=" + W(o.second); block.push_back(0); }
        block.push_back(0);
    }
    std::wstring cmd = W(cmdline), wd = W(cwd);
    BOOL ok = CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | (env.empty() ? 0 : CREATE_UNICODE_ENVIRONMENT),
                             env.empty() ? nullptr : (void*)block.c_str(), wd.empty() ? nullptr : wd.c_str(), &si, &pi);
    CloseHandle(outW); CloseHandle(inR);
    if (!ok) { CloseHandle(outR); CloseHandle(inW); return false; }
    // a job object, so kill() also ends grandchildren (claude.cmd -> node) that hold the output pipe open
    hJob = CreateJobObjectW(nullptr, nullptr);
    if (hJob) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{}; li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject((HANDLE)hJob, JobObjectExtendedLimitInformation, &li, sizeof li);
        if (!AssignProcessToJobObject((HANDLE)hJob, pi.hProcess)) { CloseHandle((HANDLE)hJob); hJob = nullptr; }
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    hProc = pi.hProcess; hOut = outR; hIn = inW; alive = true;
    reader = std::thread([this] {
        std::string cur; char buf[4096]; DWORD n;
        while (ReadFile((HANDLE)hOut, buf, sizeof buf, &n, nullptr) && n) {
            for (DWORD i = 0; i < n; i++) {
                if (buf[i] == '\n') { std::lock_guard<std::mutex> lk(mx); if (!cur.empty() && cur.back() == '\r') cur.pop_back(); lines.push_back(cur); cur.clear(); }
                else cur += buf[i];
            }
        }
        if (!cur.empty()) { std::lock_guard<std::mutex> lk(mx); lines.push_back(cur); }
        alive = false;
    });
    return true;
}
bool Process::running() {
    if (!hProc) return false;
    DWORD c = 0; GetExitCodeProcess((HANDLE)hProc, &c);
    if (c == STILL_ACTIVE) return true;
    code = (int)c; return false;
}
void Process::kill() {
    if (hJob) { TerminateJobObject((HANDLE)hJob, 1); CloseHandle((HANDLE)hJob); hJob = nullptr; }
    if (hProc) { if (running()) TerminateProcess((HANDLE)hProc, 1); CloseHandle((HANDLE)hProc); hProc = nullptr; }
    if (hIn) { CloseHandle((HANDLE)hIn); hIn = nullptr; }
    if (reader.joinable()) reader.join();
    if (hOut) { CloseHandle((HANDLE)hOut); hOut = nullptr; }
}
void Process::closeInput() { if (hIn) { CloseHandle((HANDLE)hIn); hIn = nullptr; } }
std::vector<std::string> Process::takeLines() {
    std::lock_guard<std::mutex> lk(mx); std::vector<std::string> v(lines.begin(), lines.end()); lines.clear(); return v;
}


// ================================================================ Claude drives: injected input, takeover watch
namespace input {
static std::atomic<int> s_events{0};
static std::atomic<bool> s_textActive{false}, s_armed{false};
static std::atomic<int> s_lastX{-100000}, s_lastY{-100000};   // where we last put the cursor
static HANDLE s_watch = nullptr; static DWORD s_watchTid = 0;

// background mode: a cursor of our own (client px = "screen" px) and a key table of this thread; nothing reaches Windows' real input
static int s_bx = 0, s_by = 0;
static void bgKey(int vk, bool down) {
    BYTE ks[256]; if (!GetKeyboardState(ks)) memset(ks, 0, sizeof ks);
    BYTE v = down ? 0x80 : 0; ks[vk & 255] = v;
    if (vk == VK_CONTROL) ks[VK_LCONTROL] = v; if (vk == VK_SHIFT) ks[VK_LSHIFT] = v; if (vk == VK_MENU) ks[VK_LMENU] = v;
    SetKeyboardState(ks);
    bool ctrl = ks[VK_CONTROL] & 0x80, alt = ks[VK_MENU] & 0x80, shift = ks[VK_SHIFT] & 0x80;
    bool ext = vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN || vk == VK_HOME || vk == VK_END || vk == VK_PRIOR || vk == VK_NEXT || vk == VK_INSERT || vk == VK_DELETE;
    LPARAM lp = 1 | ((LPARAM)(MapVirtualKeyW((UINT)vk, MAPVK_VK_TO_VSC) & 0xff) << 16) | (ext ? 1 << 24 : 0) | (down ? 0 : (LPARAM)0xC0000000);
    ImGui_ImplWin32_WndProcHandler(s_hwnd, down ? WM_KEYDOWN : WM_KEYUP, (WPARAM)vk, lp);
    if (down && !ctrl && !alt) { wchar_t u[4]; int n = ToUnicode((UINT)vk, (lp >> 16) & 0xff, ks, u, 4, 0); (void)shift; for (int i = 0; i < n; i++) if (u[i] >= 32) ImGui::GetIO().AddInputCharacterUTF16(u[i]); }
}
bool clientToScreen(float x, float y, int& sx, int& sy) {
    if (background()) { sx = (int)std::lround(x); sy = (int)std::lround(y); return true; }
    if (!s_hwnd) return false;
    POINT p{(LONG)std::lround(x), (LONG)std::lround(y)};
    if (!ClientToScreen(s_hwnd, &p)) return false;
    sx = p.x; sy = p.y; return true;
}
bool cursorPos(int& sx, int& sy) { if (background()) { sx = s_bx; sy = s_by; return true; } POINT p; if (!GetCursorPos(&p)) return false; sx = p.x; sy = p.y; return true; }
void moveTo(int sx, int sy) { if (background()) { s_bx = sx; s_by = sy; ImGui::GetIO().AddMousePosEvent((float)sx, (float)sy); return; } s_lastX = sx; s_lastY = sy; SetCursorPos(sx, sy); }   // Windows sends the move to the window under it
static void sendOne(INPUT& i) { SendInput(1, &i, sizeof(INPUT)); }
void button(int b, bool down) {
    if (background()) { ImGui::GetIO().AddMouseButtonEvent(b == 1 ? 1 : b == 2 ? 2 : 0, down); return; }
    INPUT i{}; i.type = INPUT_MOUSE;
    i.mi.dwFlags = b == 1 ? (down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP) : b == 2 ? (down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP)
                          : (down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP);
    sendOne(i);
}
void wheel(int clicks) { if (background()) { ImGui::GetIO().AddMouseWheelEvent(0.f, (float)clicks); return; } INPUT i{}; i.type = INPUT_MOUSE; i.mi.dwFlags = MOUSEEVENTF_WHEEL; i.mi.mouseData = (DWORD)(clicks * WHEEL_DELTA); sendOne(i); }
static bool extendedKey(int vk) {
    switch (vk) { case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
                  case VK_INSERT: case VK_DELETE: case VK_RCONTROL: case VK_RMENU: case VK_DIVIDE: return true; }
    return false;
}
void key(int vk, bool down) {
    if (background()) { bgKey(vk, down); return; }
    INPUT i{}; i.type = INPUT_KEYBOARD; i.ki.wVk = (WORD)vk; i.ki.wScan = (WORD)MapVirtualKeyW((UINT)vk, MAPVK_VK_TO_VSC);
    i.ki.dwFlags = (down ? 0 : KEYEVENTF_KEYUP) | (extendedKey(vk) ? KEYEVENTF_EXTENDEDKEY : 0);
    sendOne(i);
}
void unicode(unsigned ch) {
    if (ch == '\n' || ch == '\r') { key(VK_RETURN, true); key(VK_RETURN, false); return; }
    if (ch == '\t') { key(VK_TAB, true); key(VK_TAB, false); return; }
    if (background()) { ImGui::GetIO().AddInputCharacter(ch); return; }
    wchar_t u[2]; int n = 1;
    if (ch >= 0x10000) { ch -= 0x10000; u[0] = (wchar_t)(0xD800 + (ch >> 10)); u[1] = (wchar_t)(0xDC00 + (ch & 0x3FF)); n = 2; } else u[0] = (wchar_t)ch;
    for (int k = 0; k < n; k++) {
        INPUT i[2]{};
        for (int j = 0; j < 2; j++) { i[j].type = INPUT_KEYBOARD; i[j].ki.wScan = u[k]; i[j].ki.dwFlags = KEYEVENTF_UNICODE | (j ? KEYEVENTF_KEYUP : 0); }
        SendInput(2, i, sizeof(INPUT));
    }
}
int vkOf(const std::string& n0) {
    std::string n = lower(n0);
    if (n.size() == 1) {
        char c = n[0];
        if (c >= 'a' && c <= 'z') return 'A' + (c - 'a');
        if (c >= '0' && c <= '9') return c;
        switch (c) { case '-': return VK_OEM_MINUS; case '=': case '+': return VK_OEM_PLUS; case '.': return VK_OEM_PERIOD; case ',': return VK_OEM_COMMA;
                     case '/': return VK_OEM_2; case ';': return VK_OEM_1; case '[': return VK_OEM_4; case ']': return VK_OEM_6; case '\\': return VK_OEM_5;
                     case '\'': return VK_OEM_7; case '`': return VK_OEM_3; case ' ': return VK_SPACE; }
        return 0;
    }
    static const std::pair<const char*, int> t[] = {
        {"escape", VK_ESCAPE}, {"esc", VK_ESCAPE}, {"enter", VK_RETURN}, {"return", VK_RETURN}, {"tab", VK_TAB}, {"space", VK_SPACE},
        {"backspace", VK_BACK}, {"delete", VK_DELETE}, {"del", VK_DELETE}, {"insert", VK_INSERT}, {"home", VK_HOME}, {"end", VK_END},
        {"pageup", VK_PRIOR}, {"pagedown", VK_NEXT}, {"left", VK_LEFT}, {"right", VK_RIGHT}, {"up", VK_UP}, {"down", VK_DOWN},
        {"ctrl", VK_CONTROL}, {"control", VK_CONTROL}, {"shift", VK_SHIFT}, {"alt", VK_MENU}};
    for (auto& e : t) if (n == e.first) return e.second;
    if (n.size() >= 2 && n[0] == 'f') { int k = atoi(n.c_str() + 1); if (k >= 1 && k <= 12) return VK_F1 + k - 1; }
    return 0;
}
bool foreground() {   // 4D CASE or one of its dialogs (a file dialog Claude types into)
    if (background()) return true;
    HWND f = GetForegroundWindow();
    return s_hwnd && f && (f == s_hwnd || GetAncestor(f, GA_ROOTOWNER) == s_hwnd);
}
bool bringToFront() {
    if (!s_hwnd) return false;
    if (background()) return true;
    if (IsIconic(s_hwnd)) ShowWindow(s_hwnd, SW_RESTORE);
    if (foreground()) return true;
    HWND fg = GetForegroundWindow(); DWORD ft = fg ? GetWindowThreadProcessId(fg, nullptr) : 0, me = GetCurrentThreadId();
    if (ft && ft != me) AttachThreadInput(me, ft, TRUE);
    SetForegroundWindow(s_hwnd); BringWindowToTop(s_hwnd); SetFocus(s_hwnd);
    if (ft && ft != me) AttachThreadInput(me, ft, FALSE);
    if (GetForegroundWindow() != s_hwnd) {
        // Alt held while switching unlocks SetForegroundWindow; its release lands here (SC_KEYMENU is ignored), not in the other app
        key(VK_MENU, true); SetForegroundWindow(s_hwnd); key(VK_MENU, false);
    }
    return GetForegroundWindow() == s_hwnd;
}
bool ownsPoint(int sx, int sy) {
    if (background()) return true;
    HWND w = WindowFromPoint(POINT{sx, sy});
    return w && GetAncestor(w, GA_ROOT) == s_hwnd;
}

static LRESULT CALLBACK kbHook(int code, WPARAM wp, LPARAM lp) {
    static bool swallowEsc = false, swallowP = false;
    if (code == HC_ACTION && s_armed) {
        auto* k = (KBDLLHOOKSTRUCT*)lp;
        if (!(k->flags & LLKHF_INJECTED)) {
            bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN, up = wp == WM_KEYUP || wp == WM_SYSKEYUP;
            bool mods = ((GetAsyncKeyState(VK_CONTROL) | GetAsyncKeyState(VK_MENU) | GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) != 0;
            bool ours = GetForegroundWindow() == s_hwnd || (GetAncestor(GetForegroundWindow(), GA_ROOTOWNER) == s_hwnd);
            if (k->vkCode == VK_ESCAPE) {
                if (down && ours && !mods) { s_events |= 1; swallowEsc = true; return 1; }
                if (up && swallowEsc) { swallowEsc = false; return 1; }
            }
            if (k->vkCode == 'P') {
                if (down && ours && !mods && !s_textActive) { if (!swallowP) s_events |= 2; swallowP = true; return 1; }
                if (up && swallowP) { swallowP = false; return 1; }
            }
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}
// A slight touch of the mouse does nothing; a hard shake (fast back-and-forth) takes the cursor back from Claude.
struct MoveSample { DWORD t; int dx, dy; };
static MoveSample s_ring[1024]; static int s_ringN = 0;
static bool shaken(DWORD now) {
    double len = 0; int revX = 0, revY = 0, sx = 0, sy = 0;
    for (int k = 0; k < 1024 && k < s_ringN; k++) {
        const MoveSample& e = s_ring[(s_ringN - 1 - k) & 1023];
        if (now - e.t > 700) break;
        len += std::hypot((double)e.dx, (double)e.dy);
        int gx = e.dx > 2 ? 1 : e.dx < -2 ? -1 : 0, gy = e.dy > 2 ? 1 : e.dy < -2 ? -1 : 0;
        if (gx && sx && gx != sx) revX++;
        if (gx) sx = gx;
        if (gy && sy && gy != sy) revY++;
        if (gy) sy = gy;
    }
    double need = 900.0 * GetDpiForSystem() / 96.0;   // px of travel within 0.7 s, with at least 3 reversals
    return len > need && (revX >= 3 || revY >= 3);
}
static LRESULT CALLBACK msHook(int code, WPARAM wp, LPARAM lp) {
    static POINT prev{-100000, -100000};
    if (code == HC_ACTION && s_armed) {
        auto* m = (MSLLHOOKSTRUCT*)lp;
        if (!(m->flags & (LLMHF_INJECTED | 0x2 /* LLMHF_LOWER_IL_INJECTED */))) {
            if (wp == WM_MOUSEMOVE) {
                bool ownLanding = std::abs(m->pt.x - s_lastX) <= 2 && std::abs(m->pt.y - s_lastY) <= 2;
                if (!ownLanding && prev.x > -100000) {
                    int dx = m->pt.x - prev.x, dy = m->pt.y - prev.y;
                    DWORD now = GetTickCount();   // (the event's own time stamp is not reliable everywhere)
                    if (std::abs(dx) + std::abs(dy) < 400) { s_ring[s_ringN & 1023] = {now, dx, dy}; s_ringN++; }
                    if (shaken(now)) { s_events |= 4; s_ringN = 0; }
                }
                prev = m->pt;
            } else if (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN) s_events |= 8;
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}
static DWORD WINAPI watchMain(LPVOID) {
    MSG m; PeekMessageW(&m, nullptr, WM_USER, WM_USER, PM_NOREMOVE);   // this thread's message queue
    HINSTANCE inst = GetModuleHandleW(nullptr);
    HHOOK kb = SetWindowsHookExW(WH_KEYBOARD_LL, kbHook, inst, 0), ms = SetWindowsHookExW(WH_MOUSE_LL, msHook, inst, 0);
    if (!kb || !ms) Log::warn("Claude drive: keyboard / mouse watch unavailable (Esc and P work inside 4D CASE only)");
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {}
    if (kb) UnhookWindowsHookEx(kb);
    if (ms) UnhookWindowsHookEx(ms);
    return 0;
}
void startWatch() {
    if (s_watch || background()) return;   // no hooks on the PC's mouse and keyboard
    s_events = 0; s_ringN = 0;
    s_watch = CreateThread(nullptr, 0, watchMain, nullptr, 0, &s_watchTid);
}
void stopWatch() {
    if (!s_watch) return;
    s_armed = false;
    for (int i = 0; i < 20 && !PostThreadMessageW(s_watchTid, WM_QUIT, 0, 0); i++) Sleep(10);
    WaitForSingleObject(s_watch, 2000); CloseHandle(s_watch); s_watch = nullptr;
}
int takeUserEvents() { return s_events.exchange(0); }
void setTextActive(bool on) { s_textActive = on; }
void setArmed(bool on) { s_armed = on; s_ringN = 0; s_events = 0; }
} // namespace input

// ================================================================ Claude drives: the orange frame and the control bar
// Two layered windows owned by the main window: a click-through glow ring around it and a small bar with Pause and
// Stop. Both are excluded from screen capture (WDA_EXCLUDEFROMCAPTURE), so recordings show 4D CASE without them.
static HWND s_frameWnd = nullptr, s_barWnd = nullptr;
static int s_ovState = -1, s_barHover = 0;
static std::string s_ovText;
static RECT s_ovRect{0, 0, 0, 0};
static RECT s_btnPause{0, 0, 0, 0}, s_btnStop{0, 0, 0, 0};
static std::atomic<int> s_barClicks{0};
static bool s_ovHidden = true;
static void paintBar();

static LRESULT CALLBACK ovProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_NCHITTEST: if (h == s_frameWnd) return HTTRANSPARENT; break;
    case WM_SETCURSOR: SetCursor(LoadCursor(nullptr, IDC_ARROW)); return TRUE;
    case WM_LBUTTONUP: if (h == s_barWnd) { POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}; if (PtInRect(&s_btnStop, p)) s_barClicks |= 1; else if (PtInRect(&s_btnPause, p)) s_barClicks |= 2; } return 0;
    case WM_MOUSEMOVE: if (h == s_barWnd) {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}; int hv = PtInRect(&s_btnStop, p) ? 1 : PtInRect(&s_btnPause, p) ? 2 : 0;
        if (hv != s_barHover) { s_barHover = hv; paintBar(); }
        TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t);
        return 0; }
        break;
    case WM_MOUSELEAVE: if (h == s_barWnd && s_barHover) { s_barHover = 0; paintBar(); } return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}
static HWND makeOverlay(bool clickThrough) {
    static bool reg = false;
    HINSTANCE inst = GetModuleHandleW(nullptr);
    if (!reg) { WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = ovProc; wc.hInstance = inst; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"4DCASE_ClaudeDrive"; RegisterClassExW(&wc); reg = true; }
    DWORD ex = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | (clickThrough ? WS_EX_TRANSPARENT : 0);
    HWND w = CreateWindowExW(ex, L"4DCASE_ClaudeDrive", L"", WS_POPUP, 0, 0, 1, 1, s_hwnd, nullptr, inst, nullptr);
    if (w && !SetWindowDisplayAffinity(w, WDA_EXCLUDEFROMCAPTURE)) s_ovHidden = false;
    return w;
}
static void pushLayered(HWND w, int x, int y, int cw, int ch, const uint32_t* px) {
    BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = cw; bi.bmiHeader.biHeight = -ch; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    HDC sdc = GetDC(nullptr), mdc = CreateCompatibleDC(sdc); void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mdc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bmp && bits) {
        memcpy(bits, px, (size_t)cw * ch * 4);
        HGDIOBJ old = SelectObject(mdc, bmp);
        POINT dst{x, y}, src{0, 0}; SIZE sz{cw, ch}; BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(w, sdc, &dst, &sz, mdc, &src, 0, &bf, ULW_ALPHA);
        SelectObject(mdc, old);
    }
    if (bmp) DeleteObject(bmp);
    DeleteDC(mdc); ReleaseDC(nullptr, sdc);
}
static uint32_t premul(int r, int g, int b, double a) {
    a = std::max(0.0, std::min(1.0, a)); int A = (int)(a * 255 + 0.5);
    return ((uint32_t)A << 24) | ((uint32_t)(r * A / 255) << 16) | ((uint32_t)(g * A / 255) << 8) | (uint32_t)(b * A / 255);
}
static void paintFrame(const RECT& rc) {
    float s = dpiScale();
    int G = (int)(16 * s), W = rc.right - rc.left, H = rc.bottom - rc.top, cw = W + 2 * G, ch = H + 2 * G;
    if (W <= 0 || H <= 0) return;
    bool paused = s_ovState == 2;
    int R = paused ? 150 : 255, Gc = paused ? 150 : 119, B = paused ? 160 : 23;   // #FF7A18
    std::vector<uint32_t> px((size_t)cw * ch, 0);
    double core = 2.2 * s, glowOut = 6.0 * s, glowIn = 5.0 * s;
    auto put = [&](int x, int y) {
        // signed distance to the window edge: < 0 inside
        double ox = std::max({(double)(G - x), 0.0, (double)(x - (G + W - 1))}), oy = std::max({(double)(G - y), 0.0, (double)(y - (G + H - 1))});
        double d;
        if (ox > 0 || oy > 0) d = std::hypot(ox, oy);
        else d = -std::min({(double)(x - G), (double)(G + W - 1 - x), (double)(y - G), (double)(G + H - 1 - y)});
        double a = d <= 0 && d > -core ? 0.95 : d > 0 ? 0.55 * std::exp(-d / glowOut) : 0.42 * std::exp((d + core) / glowIn);
        if (a > 0.01) px[(size_t)y * cw + x] = premul(R, Gc, B, a);
    };
    int band = 2 * G;
    for (int y = 0; y < ch; y++) {
        if (y < band || y >= ch - band) { for (int x = 0; x < cw; x++) put(x, y); }
        else { for (int x = 0; x < band; x++) put(x, y); for (int x = cw - band; x < cw; x++) put(x, y); }
    }
    pushLayered(s_frameWnd, rc.left - G, rc.top - G, cw, ch, px.data());
}
static double rrCover(double x, double y, double w, double h, double r) {
    // antialiased coverage of pixel centre (x, y) in a rounded rect [0, w] x [0, h]
    double cx = std::min(std::max(x, r), w - r), cy = std::min(std::max(y, r), h - r);
    double d = std::hypot(x - cx, y - cy) - r;
    return std::max(0.0, std::min(1.0, 0.5 - d));
}
static void paintBar() {
    if (!s_barWnd) return;
    float s = dpiScale();
    std::wstring text = W(s_ovText);
    const wchar_t* pauseT = s_ovState == 2 ? L"Resume   P" : L"Pause   P";
    const wchar_t* stopT = L"Stop   Esc";
    HDC sdc = GetDC(nullptr), mdc = CreateCompatibleDC(sdc);
    HFONT font = CreateFontW(-(int)(13 * s), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    HGDIOBJ of = SelectObject(mdc, font);
    SIZE ts{}, ps{}, ss{}; GetTextExtentPoint32W(mdc, text.c_str(), (int)text.size(), &ts);
    GetTextExtentPoint32W(mdc, pauseT, (int)wcslen(pauseT), &ps); GetTextExtentPoint32W(mdc, stopT, (int)wcslen(stopT), &ss);
    int h = (int)(32 * s), pad = (int)(12 * s), dot = (int)(10 * s), bp = (int)(12 * s), gap = (int)(8 * s), bh = (int)(22 * s);
    int w = pad + dot + gap + ts.cx + 2 * gap + ps.cx + 2 * bp + gap + ss.cx + 2 * bp + pad;
    int by = (h - bh) / 2;
    int px0 = pad + dot + gap + ts.cx + 2 * gap; s_btnPause = {px0, by, px0 + ps.cx + 2 * bp, by + bh};
    int sx0 = s_btnPause.right + gap; s_btnStop = {sx0, by, sx0 + ss.cx + 2 * bp, by + bh};
    BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    void* bits = nullptr; HBITMAP bmp = CreateDIBSection(mdc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) { SelectObject(mdc, of); DeleteObject(font); DeleteDC(mdc); ReleaseDC(nullptr, sdc); return; }
    HGDIOBJ ob = SelectObject(mdc, bmp);
    uint32_t* p = (uint32_t*)bits;
    bool paused = s_ovState == 2;
    // background, dot, buttons (our own antialiasing), then text with GDI, then alpha from the shape
    std::vector<float> cover((size_t)w * h);
    auto mix = [](uint32_t c, int r, int g, int b, double a) {
        int cr = (c >> 16) & 255, cg = (c >> 8) & 255, cb = c & 255;
        return (uint32_t)(((int)(cr + (r - cr) * a) << 16) | ((int)(cg + (g - cg) * a) << 8) | (int)(cb + (b - cb) * a));
    };
    double rr = h / 2.0;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        double fx = x + 0.5, fy = y + 0.5;
        double c = rrCover(fx, fy, w, h, rr), inner = rrCover(fx - 1.2 * s, fy - 1.2 * s, w - 2.4 * s, h - 2.4 * s, rr - 1.2 * s);
        cover[(size_t)y * w + x] = (float)c;
        uint32_t col = 0xFF7A18;                                     // outline
        col = mix(col, 28, 28, 32, inner);                          // body
        double dc = std::hypot(fx - (pad + dot / 2.0), fy - h / 2.0);
        double da = std::max(0.0, std::min(1.0, dot / 2.0 - dc + 0.5));
        col = mix(col, paused ? 150 : 255, paused ? 150 : 119, paused ? 160 : 23, da);
        auto btn = [&](const RECT& r, int cr, int cg, int cb) {
            double a = rrCover(fx - r.left, fy - r.top, r.right - r.left, r.bottom - r.top, (r.bottom - r.top) / 2.0);
            col = mix(col, cr, cg, cb, a);
        };
        btn(s_btnPause, s_barHover == 2 ? 82 : 58, s_barHover == 2 ? 82 : 58, s_barHover == 2 ? 90 : 64);
        btn(s_btnStop, s_barHover == 1 ? 255 : 235, s_barHover == 1 ? 140 : 104, s_barHover == 1 ? 60 : 16);
        p[(size_t)y * w + x] = col;
    }
    SetBkMode(mdc, TRANSPARENT);
    SetTextColor(mdc, RGB(240, 240, 242));
    RECT tr{pad + dot + gap, 0, pad + dot + gap + ts.cx + 4, h}; DrawTextW(mdc, text.c_str(), -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
    DrawTextW(mdc, pauseT, -1, &s_btnPause, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    SetTextColor(mdc, RGB(255, 255, 255));
    DrawTextW(mdc, stopT, -1, &s_btnStop, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    GdiFlush();
    for (size_t i = 0; i < (size_t)w * h; i++) {
        uint32_t c = p[i] & 0xFFFFFF; int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
        p[i] = premul(r, g, b, cover[i]);
    }
    RECT mr; GetClientRect(s_hwnd, &mr); POINT tl{0, 0}; ClientToScreen(s_hwnd, &tl);
    int x = tl.x + (mr.right - w) / 2, y = tl.y + (int)(3 * s);
    POINT dst{x, y}, src{0, 0}; SIZE sz{w, h}; BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(s_barWnd, sdc, &dst, &sz, mdc, &src, 0, &bf, ULW_ALPHA);
    SelectObject(mdc, ob); DeleteObject(bmp); SelectObject(mdc, of); DeleteObject(font); DeleteDC(mdc); ReleaseDC(nullptr, sdc);
    // the bar's buttons in its own coordinates (hit tests)
}
void driveOverlay(bool on, int state, const std::string& text) {
    if (!on) {
        if (s_frameWnd) DestroyWindow(s_frameWnd);
        if (s_barWnd) DestroyWindow(s_barWnd);
        s_frameWnd = s_barWnd = nullptr; s_ovState = -1; s_ovText.clear(); s_ovRect = {0, 0, 0, 0}; s_barHover = 0;
        return;
    }
    if (!s_hwnd || background()) return;
    if (!s_frameWnd) { s_ovHidden = true; s_frameWnd = makeOverlay(true); s_barWnd = makeOverlay(false); s_ovRect = {0, 0, 0, 0}; }
    if (!s_frameWnd || !s_barWnd) return;
    bool vis = IsWindowVisible(s_hwnd) && !IsIconic(s_hwnd);
    if (!vis) { ShowWindow(s_frameWnd, SW_HIDE); ShowWindow(s_barWnd, SW_HIDE); s_ovRect = {0, 0, 0, 0}; return; }
    RECT cr; GetClientRect(s_hwnd, &cr); POINT tl{0, 0}; ClientToScreen(s_hwnd, &tl);
    RECT rc{tl.x, tl.y, tl.x + cr.right, tl.y + cr.bottom};
    bool moved = !EqualRect(&rc, &s_ovRect), restyle = state != s_ovState, retext = text != s_ovText;
    s_ovState = state; s_ovText = text;
    if (moved || restyle) paintFrame(rc);
    if (moved || restyle || retext) paintBar();
    if (moved) {
        s_ovRect = rc;
        ShowWindow(s_frameWnd, SW_SHOWNOACTIVATE); ShowWindow(s_barWnd, SW_SHOWNOACTIVATE);
        SetWindowPos(s_frameWnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowPos(s_barWnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}
int driveOverlayClicks() { return s_barClicks.exchange(0); }
bool driveOverlayHidden() { return s_ovHidden; }

} // namespace plat
} // namespace c4d
#endif
