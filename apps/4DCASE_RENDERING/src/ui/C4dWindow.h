#pragma once
// Keeps the main window on the screen, in all four apps. A script or an MCP helper can ask for any window size; one that does not know
// about the display scale of Windows asks for 3840 x 2160 and gets 5760 x 3240 at 150 %. Also after a change of the display or its scale.
// Moving and sizing by hand stays free. A hidden window (background mode, films) may have any size.
// Use: first line of the window procedure:  LRESULT r; if (c4dwin::keepOnScreen(h, msg, wp, lp, r)) return r;
#include <windows.h>
#include <algorithm>
namespace c4dwin {
constexpr UINT kAgain = WM_APP + 0x3C4D;      // look again, after the display has changed
inline bool byHand(int set = -1) { static bool moving = false; if (set >= 0) moving = set != 0; return moving || ((GetKeyState(VK_LBUTTON) & 0x8000) && (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000)); }      // the button must be down in this app, not in another one
// the nearest place and size on one screen; true when r had to change. Windows itself lets a maximised or snapped window stand out by its invisible border
inline bool fit(RECT& r, UINT dpi) {
    MONITORINFO mi{}; mi.cbSize = sizeof mi; if (!GetMonitorInfoW(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &mi)) return false;
    const LONG b = 12 * (LONG)std::max<UINT>(96, dpi) / 96; const RECT &m = mi.rcMonitor, &k = mi.rcWork;
    if (r.left >= m.left - b && r.top >= m.top - b && r.right <= m.right + b && r.bottom <= m.bottom + b) return false;
    const LONG w = std::min(r.right - r.left, k.right - k.left), h = std::min(r.bottom - r.top, k.bottom - k.top);
    r.left = std::clamp(r.left, k.left, k.right - w); r.top = std::clamp(r.top, k.top, k.bottom - h); r.right = r.left + w; r.bottom = r.top + h; return true;
}
inline bool keepOnScreen(HWND h, UINT msg, WPARAM wp, LPARAM lp, LRESULT& out, WNDPROC next = DefWindowProcW) {
    if (msg == WM_ENTERSIZEMOVE || msg == WM_EXITSIZEMOVE) { byHand(msg == WM_ENTERSIZEMOVE); return false; }
    if (msg == WM_DISPLAYCHANGE || msg == WM_DPICHANGED || (msg == WM_SETTINGCHANGE && wp == SPI_SETWORKAREA)) { PostMessageW(h, kAgain, 0, 0); return false; }
    if (msg == kAgain) {
        RECT r; if (IsWindowVisible(h) && !IsIconic(h) && !IsZoomed(h) && GetWindowRect(h, &r) && fit(r, GetDpiForWindow(h))) SetWindowPos(h, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
        out = 0; return true;
    }
    if (msg != WM_WINDOWPOSCHANGING || !IsWindowVisible(h) || IsIconic(h) || byHand()) return false;
    out = CallWindowProcW(next, h, msg, wp, lp);
    WINDOWPOS* p = (WINDOWPOS*)lp; const UINT both = SWP_NOMOVE | SWP_NOSIZE; if ((p->flags & both) == both || p->x <= -32000) return true;      // -32000: being minimised
    RECT c; GetWindowRect(h, &c); if (p->flags & SWP_NOMOVE) { p->x = c.left; p->y = c.top; } if (p->flags & SWP_NOSIZE) { p->cx = c.right - c.left; p->cy = c.bottom - c.top; }
    RECT r{p->x, p->y, p->x + p->cx, p->y + p->cy}; if (fit(r, GetDpiForWindow(h))) { p->x = r.left; p->y = r.top; p->cx = r.right - r.left; p->cy = r.bottom - r.top; p->flags &= ~both; }
    return true;
}
}
