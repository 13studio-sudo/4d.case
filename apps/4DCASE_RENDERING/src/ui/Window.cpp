// Borderless window like 4D CASE: our own title row with minimise / maximise / close, native move by dragging
// the empty part of the title row, resizing from the window edges.
#include "App.h"
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include "C4dWindow.h"

namespace cr {

static GLFWmonitor* monitorOf(GLFWwindow* w) {
    int wx, wy, ww, wh;
    glfwGetWindowPos(w, &wx, &wy);
    glfwGetWindowSize(w, &ww, &wh);
    int cx = wx + ww / 2, cy = wy + wh / 2, n = 0;
    GLFWmonitor** mons = glfwGetMonitors(&n);
    for (int i = 0; i < n; ++i) {
        int mx, my, mw, mh;
        glfwGetMonitorWorkarea(mons[i], &mx, &my, &mw, &mh);
        if (cx >= mx && cx < mx + mw && cy >= my && cy < my + mh) return mons[i];
    }
    return glfwGetPrimaryMonitor();
}

static WNDPROC gNext = nullptr;
static bool gDisplayChanged = false;
static LRESULT CALLBACK guardProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == c4dwin::kAgain) gDisplayChanged = true;
    LRESULT r; if (c4dwin::keepOnScreen(h, msg, wp, lp, r, gNext)) return r;
    return CallWindowProcW(gNext, h, msg, wp, lp);
}
void App::guardWindow() { if (!gNext) gNext = (WNDPROC)SetWindowLongPtrW(glfwGetWin32Window(win_), GWLP_WNDPROC, (LONG_PTR)guardProc); }

void App::followScreen() {
    HWND h = glfwGetWin32Window(win_);
    if (!gNext || !(maximized || fullscreen_) || IsIconic(h) || !IsWindowVisible(h)) { gDisplayChanged = false; return; }
    MONITORINFO mi{}; mi.cbSize = sizeof mi; RECT r;
    if (!GetWindowRect(h, &r) || !GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) return;
    const RECT& t = fullscreen_ ? mi.rcMonitor : mi.rcWork;
    if (EqualRect(&r, &t)) { gDisplayChanged = false; return; }
    if (gDisplayChanged) { gDisplayChanged = false; SetWindowPos(h, nullptr, t.left, t.top, t.right - t.left, t.bottom - t.top, SWP_NOZORDER | SWP_NOACTIVATE); }
    else if (!fullscreen_) maximized = false;      // a script gave it another size: the button offers Maximise again
}

GLFWmonitor* App::windowMonitor() const { return monitorOf(win_); }

void App::maximizeWindow(bool on) {
    if (on == maximized) return;
    if (on) {
        glfwGetWindowPos(win_, &restoreRect_[0], &restoreRect_[1]);
        glfwGetWindowSize(win_, &restoreRect_[2], &restoreRect_[3]);
        int mx, my, mw, mh;
        glfwGetMonitorWorkarea(monitorOf(win_), &mx, &my, &mw, &mh);
        glfwSetWindowPos(win_, mx, my);
        glfwSetWindowSize(win_, mw, mh);
    } else {
        int w = restoreRect_[2], h = restoreRect_[3];
        if (w < 400 || h < 300) {
            int mx, my, mw, mh;
            glfwGetMonitorWorkarea(monitorOf(win_), &mx, &my, &mw, &mh);
            w = mw * 3 / 4; h = mh * 3 / 4;
            restoreRect_[0] = mx + mw / 8; restoreRect_[1] = my + mh / 8;
        }
        glfwSetWindowSize(win_, w, h);
        glfwSetWindowPos(win_, restoreRect_[0], restoreRect_[1]);
    }
    maximized = on;
}

void App::beginWindowMove() {
    HWND h = glfwGetWin32Window(win_);
    if (maximized) {
        // dragging a maximised window: restore it under the cursor first (like Windows does)
        POINT pt; GetCursorPos(&pt);
        maximizeWindow(false);
        int w, hh; glfwGetWindowSize(win_, &w, &hh);
        glfwSetWindowPos(win_, pt.x - w / 2, pt.y - 12);
    }
    ReleaseCapture();
    SendMessageW(h, WM_SYSCOMMAND, 0xF012 /* SC_MOVE | HTCAPTION */, 0);
    // the move loop swallows the mouse-up: tell ImGui the button is released
    ImGui::GetIO().AddMouseButtonEvent(0, false);
}

// edges: 1 left, 2 right, 4 top, 8 bottom
void App::updateWindowResize() {
    if (maximized) { resizeEdges_ = 0; return; }
    ImGuiIO& io = ImGui::GetIO();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImVec2 m = io.MousePos;
    float b = 6.f;
    if (!resizing_) {
        int e = 0;
        if (m.x >= vp->Pos.x && m.x < vp->Pos.x + b) e |= 1;
        if (m.x <= vp->Pos.x + vp->Size.x && m.x > vp->Pos.x + vp->Size.x - b) e |= 2;
        if (m.y >= vp->Pos.y && m.y < vp->Pos.y + b) e |= 4;
        if (m.y <= vp->Pos.y + vp->Size.y && m.y > vp->Pos.y + vp->Size.y - b) e |= 8;
        resizeEdges_ = e;
        if (e && ImGui::IsMouseClicked(0)) {
            resizing_ = true;
            POINT pt; GetCursorPos(&pt);
            resizeStart_[0] = pt.x; resizeStart_[1] = pt.y;
            glfwGetWindowPos(win_, &resizeRect_[0], &resizeRect_[1]);
            glfwGetWindowSize(win_, &resizeRect_[2], &resizeRect_[3]);
        }
    }
    int e = resizeEdges_;
    if (e == 1 || e == 2) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    else if (e == 4 || e == 8) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    else if (e == 5 || e == 10) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
    else if (e == 6 || e == 9) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNESW);
    if (resizing_) {
        if (!ImGui::IsMouseDown(0)) { resizing_ = false; return; }
        POINT pt; GetCursorPos(&pt);
        int dx = pt.x - resizeStart_[0], dy = pt.y - resizeStart_[1];
        int x = resizeRect_[0], y = resizeRect_[1], w = resizeRect_[2], h = resizeRect_[3];
        const int minW = 900, minH = 600;
        if (e & 1) { int nw = std::max(minW, w - dx); x += w - nw; w = nw; }
        if (e & 2) w = std::max(minW, w + dx);
        if (e & 4) { int nh = std::max(minH, h - dy); y += h - nh; h = nh; }
        if (e & 8) h = std::max(minH, h + dy);
        glfwSetWindowPos(win_, x, y);
        glfwSetWindowSize(win_, w, h);
    }
}

}
