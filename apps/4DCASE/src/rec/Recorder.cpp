#ifdef _WIN32
#include <windows.h>
#endif
#include "rec/Recorder.h"
#include "core/Log.h"
#include "core/Util.h"
#include "core/Settings.h"
#include "core/Json.h"
#include "stb_image_write.h"
#include "rec/AviWriter.h"
#include <thread>
#include <atomic>
#include <mutex>
#include <vector>
#include <cstdio>
#include <cstring>

namespace c4d {
namespace Recorder {

static std::atomic<bool> s_on{false};
static std::thread s_thread;
static std::string s_file, s_events;
static double s_t0 = 0;
static std::mutex s_evMx;

#ifdef _WIN32
namespace {
void jpgWrite(void* ctx, void* data, int size) { auto* v = (std::vector<unsigned char>*)ctx; v->insert(v->end(), (unsigned char*)data, (unsigned char*)data + size); }

void run(std::string path, int fps, int quality) {
    int sx = GetSystemMetrics(SM_XVIRTUALSCREEN), sy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int sw = GetSystemMetrics(SM_CXVIRTUALSCREEN), sh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    int step = sw > 2600 ? 2 : 1;                         // keep files sane on 4K / multi-monitor
    int ow = (sw / step) & ~1, oh = (sh / step) & ~1;
    HDC screen = GetDC(nullptr), mem = CreateCompatibleDC(screen);
    BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = sw; bi.bmiHeader.biHeight = -sh;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = SelectObject(mem, bmp);
    AviWriter avi;
    if (!avi.open(path, ow, oh, fps)) { Log::error("recorder: cannot write %s", path.c_str()); s_on = false; }
    std::vector<unsigned char> rgb((size_t)ow * oh * 3), jpg;
    double t0 = nowSec(), next = t0;
    while (s_on) {
        double now = nowSec();
        if (now < next) { Sleep((DWORD)std::max(1.0, (next - now) * 1000)); continue; }
        next += 1.0 / fps;
        if (next < now) next = now + 1.0 / fps;
        BitBlt(mem, 0, 0, sw, sh, screen, sx, sy, SRCCOPY | CAPTUREBLT);
        CURSORINFO ci{sizeof ci};
        if (GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING)) {
            ICONINFO ii; if (GetIconInfo(ci.hCursor, &ii)) {
                DrawIconEx(mem, ci.ptScreenPos.x - sx - (int)ii.xHotspot, ci.ptScreenPos.y - sy - (int)ii.yHotspot, ci.hCursor, 0, 0, 0, nullptr, DI_NORMAL);
                if (ii.hbmMask) DeleteObject(ii.hbmMask); if (ii.hbmColor) DeleteObject(ii.hbmColor);
            }
        }
        const unsigned char* src = (const unsigned char*)bits;
        for (int y = 0; y < oh; y++) for (int x = 0; x < ow; x++) {
            const unsigned char* p = src + ((size_t)(y * step) * sw + (size_t)x * step) * 4;
            unsigned char* d = &rgb[((size_t)y * ow + x) * 3]; d[0] = p[2]; d[1] = p[1]; d[2] = p[0];
        }
        jpg.clear();
        stbi_write_jpg_to_func(jpgWrite, &jpg, ow, oh, 3, rgb.data(), quality);
        avi.frame(jpg);
    }
    double dur = nowSec() - t0;
    avi.close(avi.frames / std::max(0.1, dur));
    SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem); ReleaseDC(nullptr, screen);
    Log::info("Recording saved: %s (%d frames, %.1f s)", path.c_str(), avi.frames, dur);
}
}
#endif

bool start(const std::string& dir) {
    if (s_on) return true;
    std::string stamp = timeStamp(true);
    s_file = dir + "/rec_" + stamp + ".avi";
    s_events = dir + "/rec_" + stamp + ".events.jsonl";
    s_t0 = nowSec();
    s_on = true;
    Log::setListener([](const LogEntry& e) {
        if (!s_on) return;
        std::lock_guard<std::mutex> lk(s_evMx);
        FILE* f = _wfopen(P(s_events).wstring().c_str(), L"ab");
        if (f) { json j = {{"t", e.t - s_t0}, {"lv", (int)e.lv}, {"msg", e.msg}}; fprintf(f, "%s\n", j.dump().c_str()); fclose(f); }
    });
#ifdef _WIN32
    s_thread = std::thread(run, s_file, std::max(2, std::min(30, S().recFps)), std::max(20, std::min(95, S().recQuality)));
#endif
    Log::info("Recording started -> %s", s_file.c_str());
    return true;
}

void stop() {
    if (!s_on) return;
    s_on = false;
    if (s_thread.joinable()) s_thread.join();
    Log::setListener(nullptr);
}
bool active() { return s_on; }
double elapsed() { return s_on ? nowSec() - s_t0 : 0; }
std::string currentFile() { return s_file; }
void frameTick() {}

} // namespace Recorder
} // namespace c4d
