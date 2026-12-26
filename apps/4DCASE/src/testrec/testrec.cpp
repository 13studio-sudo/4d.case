// 4D CASE — test recorder: an independent program that records the whole screen (all monitors, with the
// mouse cursor) to a video, so a design session (pasting a reference image into AGENT, Claude building the
// model step by step) can be watched later. It keeps recording even if 4D CASE closes.
//
//   4DCASE_testrec.exe --out <path without extension> [--fps 20] [--max 3600] [--quality 75] [--stop <event name>] [--pause <event name>]
//                      [--chapter <event name>] [--part 600]
//   4DCASE_testrec.exe --combine <path without extension>      (rebuilds the full video from <out>.chapters.json)
// While the pause event is signalled no frames are taken: the video simply skips that time (4D CASE pauses it while nothing
// happens, e.g. while Claude is thinking).
//
// Writes <out>.mp4 (H.264 through Windows Media Foundation) or, where that encoder is not available, <out>.avi
// (MJPEG). Stops when the named event is signalled (4D CASE: test stop), on Ctrl+Shift+F12, or after --max seconds.
// Prints "saved <file> <frames> <seconds>" when the file is complete, and logs to <out>.log. The video has a constant frame
// rate: when capturing is slower than --fps (a 4K screen), the last picture is held so the duration is always right.
//
// Chapters: the video is written one file per chapter in <out>_chapters/ ("01 Start.mp4", "02 Clarify.mp4", ...). 4D CASE
// writes the next chapter's title to <out>.chapter and signals the chapter event (a plan task starts); a chapter longer than
// --part seconds goes on in a new file. Each file is finished as soon as its chapter ends, so a crash loses at most one
// chapter. At the end the chapters are joined into <out>.mp4 without re-encoding (or <out>.avi), with <out>.chapters.json,
// <out>.chapters.txt (m:ss title - YouTube chapters) and <out>.ffmeta; when ffmpeg is on the PATH the chapter marks are
// put into the MP4 too. Delete entries in <out>.chapters.json and run --combine to rebuild the full video without them.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#include "rec/AviWriter.h"
#include "nlohmann/json.hpp"

using namespace c4d;

static double now() { static LARGE_INTEGER f = [] { LARGE_INTEGER x; QueryPerformanceFrequency(&x); return x; }(); LARGE_INTEGER c; QueryPerformanceCounter(&c); return (double)c.QuadPart / f.QuadPart; }
static std::wstring W(const std::string& s) { return AviWriter::wpath(s); }
static void say(const char* fmt, ...) { va_list a; va_start(a, fmt); vprintf(fmt, a); va_end(a); printf("\n"); fflush(stdout); }

// ---------------------------------------------------------------- H.264 / MP4 (Media Foundation)
struct Mp4Writer {
    IMFSinkWriter* w = nullptr; DWORD stream = 0; int width = 0, height = 0, fps = 20; bool mf = false; int frames = 0;
    bool open(const std::string& path, int W_, int H_, int fps_) {
        width = W_; height = H_; fps = fps_;
        if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) return false;
        mf = true;
        IMFAttributes* attr = nullptr;
        MFCreateAttributes(&attr, 1);
        // the software encoder: hardware encoders gave up part way through long screen recordings (0.0.11: a 16 s video)
        if (attr) attr->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, FALSE);
        HRESULT hr = MFCreateSinkWriterFromURL(W(path).c_str(), nullptr, attr, &w);
        if (attr) attr->Release();
        if (FAILED(hr)) return false;
        IMFMediaType* out = nullptr; IMFMediaType* in = nullptr;
        UINT32 bitrate = (UINT32)std::min<double>(20e6, std::max<double>(4e6, width * (double)height * fps * 0.12));
        bool ok = SUCCEEDED(MFCreateMediaType(&out))
            && SUCCEEDED(out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video)) && SUCCEEDED(out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264))
            && SUCCEEDED(out->SetUINT32(MF_MT_AVG_BITRATE, bitrate)) && SUCCEEDED(out->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive))
            && SUCCEEDED(MFSetAttributeSize(out, MF_MT_FRAME_SIZE, width, height)) && SUCCEEDED(MFSetAttributeRatio(out, MF_MT_FRAME_RATE, fps, 1))
            && SUCCEEDED(MFSetAttributeRatio(out, MF_MT_PIXEL_ASPECT_RATIO, 1, 1)) && SUCCEEDED(w->AddStream(out, &stream))
            && SUCCEEDED(MFCreateMediaType(&in))
            && SUCCEEDED(in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video)) && SUCCEEDED(in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12))
            && SUCCEEDED(in->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive))
            && SUCCEEDED(in->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709))
            && SUCCEEDED(MFSetAttributeSize(in, MF_MT_FRAME_SIZE, width, height)) && SUCCEEDED(MFSetAttributeRatio(in, MF_MT_FRAME_RATE, fps, 1))
            && SUCCEEDED(MFSetAttributeRatio(in, MF_MT_PIXEL_ASPECT_RATIO, 1, 1)) && SUCCEEDED(w->SetInputMediaType(stream, in, nullptr))
            && SUCCEEDED(w->BeginWriting());
        if (out) out->Release(); if (in) in->Release();
        if (!ok) { w->Release(); w = nullptr; }
        return ok;
    }
    // bgra: top-down 32-bit screen pixels (width x height, stride width*4) -> NV12 (BT.709, video range), kept as the
    // last frame; put(k) writes it as frame k of a constant-frame-rate stream (repeats cost almost nothing to encode)
    std::vector<BYTE> nv12;
    void convert(const unsigned char* bgra) {
        nv12.resize((size_t)width * height * 3 / 2);
        BYTE* Y = nv12.data(); BYTE* UV = Y + (size_t)width * height;
        for (int y = 0; y < height; y++) {
            const unsigned char* row = bgra + (size_t)y * width * 4;
            BYTE* yr = Y + (size_t)y * width;
            for (int x = 0; x < width; x++) { int b = row[4 * x], g = row[4 * x + 1], r = row[4 * x + 2]; yr[x] = (BYTE)((47 * r + 157 * g + 16 * b + 4096) >> 8); }
            if (y & 1) continue;
            const unsigned char* row2 = row + (size_t)width * 4;
            BYTE* uv = UV + (size_t)(y / 2) * width;
            for (int x = 0; x < width; x += 2) {
                int b = (row[4 * x] + row[4 * x + 4] + row2[4 * x] + row2[4 * x + 4]) >> 2;
                int g = (row[4 * x + 1] + row[4 * x + 5] + row2[4 * x + 1] + row2[4 * x + 5]) >> 2;
                int r = (row[4 * x + 2] + row[4 * x + 6] + row2[4 * x + 2] + row2[4 * x + 6]) >> 2;
                uv[x] = (BYTE)std::max(0, std::min(255, (-26 * r - 87 * g + 112 * b + 32768) >> 8));
                uv[x + 1] = (BYTE)std::max(0, std::min(255, (112 * r - 102 * g - 10 * b + 32768) >> 8));
            }
        }
    }
    HRESULT last = S_OK;
    bool put(long long k) {
        if (nv12.empty()) return true;
        DWORD size = (DWORD)nv12.size();
        IMFMediaBuffer* buf = nullptr; IMFSample* s = nullptr; BYTE* p = nullptr;
        if (FAILED(last = MFCreateMemoryBuffer(size, &buf))) return false;
        if (FAILED(last = buf->Lock(&p, nullptr, nullptr))) { buf->Release(); return false; }
        memcpy(p, nv12.data(), size);
        buf->Unlock(); buf->SetCurrentLength(size);
        LONGLONG t0 = k * 10000000LL / fps, t1 = (k + 1) * 10000000LL / fps;
        bool ok = SUCCEEDED(last = MFCreateSample(&s)) && SUCCEEDED(last = s->AddBuffer(buf))
               && SUCCEEDED(last = s->SetSampleTime(t0)) && SUCCEEDED(last = s->SetSampleDuration(t1 - t0))
               && SUCCEEDED(last = w->WriteSample(stream, s));
        if (s) s->Release(); buf->Release();
        if (ok) frames++;
        return ok;
    }
    bool close() {
        bool ok = true;
        if (w) { ok = SUCCEEDED(w->Finalize()); w->Release(); w = nullptr; }
        if (mf) { MFShutdown(); mf = false; }
        return ok;
    }
};

static void jpgWrite(void* ctx, void* data, int size) { auto* v = (std::vector<unsigned char>*)ctx; v->insert(v->end(), (unsigned char*)data, (unsigned char*)data + size); }

static std::string strf(const char* fmt, ...) { char b[1024]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a); return b; }
static std::string U8(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0'); if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &s[0], n, nullptr, nullptr); return s;
}
static bool readAll(const std::string& path, std::string& out) {
    FILE* f = _wfopen(W(path).c_str(), L"rb"); if (!f) return false;
    out.clear(); char b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) out.append(b, n); fclose(f); return true;
}
static bool writeAll(const std::string& path, const std::string& s) {
    FILE* f = _wfopen(W(path).c_str(), L"wb"); if (!f) return false; fwrite(s.data(), 1, s.size(), f); fclose(f); return true;
}
static bool exists(const std::string& path) { return GetFileAttributesW(W(path).c_str()) != INVALID_FILE_ATTRIBUTES; }
// a chapter title as a file name: no \ / : * ? " < > |, at most ~48 bytes (never cut inside a UTF-8 character)
static std::string safeName(std::string s) {
    for (auto& c : s) if ((unsigned char)c < 32 || strchr("<>:\"/\\|?*", c)) c = ' ';
    if (s.size() > 48) { size_t n = 48; while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--; s.resize(n); }
    while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    size_t a = s.find_first_not_of(' '); s = a == std::string::npos ? "" : s.substr(a);
    return s.empty() ? "chapter" : s;
}
static std::string hms(double t) { int s = (int)(t + 0.5); return s >= 3600 ? strf("%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60) : strf("%d:%02d", s / 60, s % 60); }

struct Part { std::string file, title; long long k0 = 0, frames = 0; bool mp4 = true, ok = true; };

// ---------------------------------------------------------------- joining chapters
// MP4: the H.264 samples are copied as they are (no re-encoding), with the times moved along part after part
static bool joinMp4(const std::vector<std::string>& files, const std::string& outFile, std::string& err) {
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) { err = "Media Foundation is not available"; return false; }
    IMFSinkWriter* sw = nullptr; DWORD si = 0; LONGLONG offset = 0; bool ok = true;
    const DWORD VS = (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM;
    for (size_t i = 0; i < files.size() && ok; i++) {
        IMFSourceReader* rd = nullptr; IMFMediaType* nt = nullptr;
        if (FAILED(MFCreateSourceReaderFromURL(W(files[i]).c_str(), nullptr, &rd))) { err = "cannot read " + files[i]; ok = false; break; }
        rd->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE); rd->SetStreamSelection(VS, TRUE);
        if (FAILED(rd->GetNativeMediaType(VS, 0, &nt)) || FAILED(rd->SetCurrentMediaType(VS, nullptr, nt))) { err = "no video in " + files[i]; ok = false; }
        if (ok && !sw) {
            HRESULT hr = MFCreateSinkWriterFromURL(W(outFile).c_str(), nullptr, nullptr, &sw);
            if (SUCCEEDED(hr)) hr = sw->AddStream(nt, &si);
            if (SUCCEEDED(hr)) hr = sw->SetInputMediaType(si, nt, nullptr);
            if (SUCCEEDED(hr)) hr = sw->BeginWriting();
            if (FAILED(hr)) { err = strf("cannot write the MP4 (hr 0x%08lx)", (unsigned long)hr); ok = false; }
        }
        LONGLONG end = offset, first = -1;
        while (ok) {
            DWORD idx = 0, flags = 0; LONGLONG ts = 0; IMFSample* smp = nullptr;
            if (FAILED(rd->ReadSample(VS, 0, &idx, &flags, &ts, &smp))) { err = "cannot read a frame of " + files[i]; ok = false; break; }
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) { if (smp) smp->Release(); break; }
            if (!smp) continue;
            if (first < 0) first = ts;
            LONGLONG d = 0; smp->GetSampleDuration(&d);
            LONGLONG t = ts - first + offset;
            smp->SetSampleTime(t);
            HRESULT hr = sw->WriteSample(si, smp);
            if (FAILED(hr)) { err = strf("cannot copy a frame (hr 0x%08lx)", (unsigned long)hr); ok = false; }
            end = std::max(end, t + d);
            smp->Release();
        }
        offset = end;
        if (nt) nt->Release(); if (rd) rd->Release();
    }
    if (sw) { if (ok && FAILED(sw->Finalize())) { err = "cannot finish the MP4"; ok = false; } sw->Release(); }
    MFShutdown();
    if (!ok) DeleteFileW(W(outFile).c_str());
    return ok;
}
// AVI (MJPEG, written by AviWriter): the frame chunks are copied into one file
static bool joinAvi(const std::vector<std::string>& files, const std::string& outFile, int fps, std::string& err) {
    AviWriter w; bool opened = false;
    for (auto& fn : files) {
        std::string d; if (!readAll(fn, d) || d.size() < 12 || memcmp(d.data(), "RIFF", 4)) { err = "cannot read " + fn; return false; }
        if (!opened) {   // size from the stream format
            size_t at = d.find("strf"); if (at == std::string::npos || at + 20 > d.size()) { err = "not an AVI: " + fn; return false; }
            int32_t ww, hh; memcpy(&ww, d.data() + at + 12, 4); memcpy(&hh, d.data() + at + 16, 4);
            if (!w.open(outFile, ww, hh, fps)) { err = "cannot write " + outFile; return false; }
            opened = true;
        }
        size_t mv = d.find("movi"); if (mv == std::string::npos || mv < 8) { err = "no frames in " + fn; w.close(fps); return false; }
        uint32_t lsz; memcpy(&lsz, d.data() + mv - 4, 4);
        size_t p = mv + 4, endp = std::min(d.size(), mv + (size_t)lsz);
        std::vector<unsigned char> fr;
        while (p + 8 <= endp) {
            uint32_t sz; memcpy(&sz, d.data() + p + 4, 4);
            if (p + 8 + sz > d.size()) break;
            if (!memcmp(d.data() + p, "00dc", 4)) { fr.assign(d.begin() + p + 8, d.begin() + p + 8 + sz); w.frame(fr); }
            p += 8 + sz + (sz & 1);
        }
    }
    if (opened) w.close(fps);
    return opened;
}
static std::wstring findFfmpeg() { wchar_t b[MAX_PATH]; return SearchPathW(nullptr, L"ffmpeg.exe", nullptr, MAX_PATH, b, nullptr) ? std::wstring(b) : L""; }
static bool runWait(const std::wstring& cmdline, DWORD ms) {
    STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{}; std::wstring c = cmdline;
    if (!CreateProcessW(nullptr, &c[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return false;
    DWORD r = WaitForSingleObject(pi.hProcess, ms), code = 1;
    if (r != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 1); else GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return r == WAIT_OBJECT_0 && code == 0;
}

// chapters.json / .txt / .ffmeta, then the full video. Returns the video file (or the chapters folder when they stay apart).
template <class Log>
static std::string finish(const std::string& out, const std::string& chapDir, std::vector<Part>& parts, int fps, bool& failed, Log log) {
    std::vector<Part> good; for (auto& p : parts) if (p.frames > 0 && exists(p.file)) good.push_back(p);
    if (good.empty()) { failed = true; log("error no chapter was written"); return ""; }
    bool allMp4 = true, allAvi = true; for (auto& p : good) { allMp4 &= p.mp4; allAvi &= !p.mp4; }
    std::string video = out + (allAvi ? ".avi" : ".mp4");
    nlohmann::json cj = {{"video", video}, {"fps", fps}, {"chapters", nlohmann::json::array()}};
    std::string txt, meta = ";FFMETADATA1\n";
    double t = 0;
    for (size_t i = 0; i < good.size(); i++) {
        double secs = (double)good[i].frames / fps;
        std::string name = good[i].file.substr(good[i].file.find_last_of("\\/") + 1);
        cj["chapters"].push_back({{"n", (int)i + 1}, {"title", good[i].title}, {"file", name}, {"start", std::round(t * 100) / 100}, {"seconds", std::round(secs * 100) / 100}, {"frames", good[i].frames}});
        txt += hms(t) + " " + good[i].title + "\n";
        meta += strf("[CHAPTER]\nTIMEBASE=1/1000\nSTART=%lld\nEND=%lld\n", (long long)(t * 1000), (long long)((t + secs) * 1000)) + "title=" + good[i].title + "\n";
        t += secs;
    }
    writeAll(out + ".chapters.json", cj.dump(1)); writeAll(out + ".chapters.txt", txt); writeAll(out + ".ffmeta", meta);
    if (good.size() == 1) {   // one chapter: it is the video
        if (MoveFileExW(W(good[0].file).c_str(), W(video).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
            RemoveDirectoryW(W(chapDir).c_str());
            return video;
        }
        log("error cannot move %s to %s", good[0].file.c_str(), video.c_str()); failed = true; return good[0].file;
    }
    if (!allMp4 && !allAvi) { log("chapters kept apart in %s (MP4 and AVI mixed: the H.264 encoder stopped part way)", chapDir.c_str()); failed = true; return chapDir; }
    std::vector<std::string> files; for (auto& p : good) files.push_back(p.file);
    std::string err; bool ok = allMp4 ? joinMp4(files, video, err) : joinAvi(files, video, fps, err);
    std::wstring ff = findFfmpeg();
    if (!ok && allMp4 && !ff.empty()) {   // ffmpeg concat (stream copy) as the second way
        std::string list; for (auto& f : files) { std::string q = f; for (auto& c : q) if (c == '\\') c = '/'; list += "file '" + q + "'\n"; }
        writeAll(out + ".concat.txt", list);
        ok = runWait(L"\"" + ff + L"\" -y -v error -f concat -safe 0 -i \"" + W(out + ".concat.txt") + L"\" -c copy \"" + W(video) + L"\"", 600000);
        DeleteFileW(W(out + ".concat.txt").c_str());
        if (ok) log("joined with ffmpeg (Media Foundation: %s)", err.c_str());
    }
    if (!ok) { log("error joining the chapters (%s) - they are kept in %s", err.c_str(), chapDir.c_str()); failed = true; return chapDir; }
    log("joined %d chapters into %s (%s)", (int)files.size(), video.c_str(), hms(t).c_str());
    if (allMp4 && !ff.empty()) {   // chapter marks inside the MP4 (players show them on the timeline)
        std::string tmp = out + "_marks.mp4";
        if (runWait(L"\"" + ff + L"\" -y -v error -i \"" + W(video) + L"\" -i \"" + W(out + ".ffmeta") + L"\" -map 0 -map_metadata 1 -map_chapters 1 -c copy \"" + W(tmp) + L"\"", 600000)
            && MoveFileExW(W(tmp).c_str(), W(video).c_str(), MOVEFILE_REPLACE_EXISTING)) log("chapter marks added to the MP4 (ffmpeg)");
        else DeleteFileW(W(tmp).c_str());
    }
    return video;
}

// --combine <out>: the full video again from <out>.chapters.json (entries deleted there are left out)
static int combineMode(const std::string& out) {
    auto log = [](const char* fmt, auto... a) { say(fmt, a...); };
    std::string js; if (!readAll(out + ".chapters.json", js)) { say("error cannot read %s.chapters.json", out.c_str()); return 2; }
    nlohmann::json cj = nlohmann::json::parse(js, nullptr, false);
    if (cj.is_discarded() || !cj.contains("chapters")) { say("error %s.chapters.json is not valid", out.c_str()); return 2; }
    int fps = cj.value("fps", 20);
    std::string chapDir = out + "_chapters";
    std::vector<Part> parts;
    for (auto& c : cj["chapters"]) {
        Part p; p.title = c.value("title", std::string("chapter")); p.file = chapDir + "\\" + c.value("file", std::string()); p.frames = c.value("frames", 0LL);
        p.mp4 = p.file.size() > 4 && _stricmp(p.file.c_str() + p.file.size() - 4, ".mp4") == 0;
        if (!exists(p.file)) { say("skipped (missing): %s", p.file.c_str()); continue; }
        parts.push_back(p);
    }
    if (parts.size() == 1) {   // keep the chapter file: copy it as the video
        std::string v = out + (parts[0].mp4 ? ".mp4" : ".avi");
        bool ok = CopyFileW(W(parts[0].file).c_str(), W(v).c_str(), FALSE);
        say(ok ? "saved %s" : "error cannot write %s", v.c_str()); return ok ? 0 : 1;
    }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool failed = false; std::string v = finish(out, chapDir, parts, fps, failed, log);
    CoUninitialize();
    say("%s %s", failed ? "saved-with-errors" : "saved", v.c_str());
    return failed ? 1 : 0;
}

int main(int argc, char** argv) {
    std::string out, stopName, pauseName, chapName, combine; int fps = 20, quality = 75; double maxSec = 3600, partMax = 600;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--out") out = next(); else if (a == "--fps") fps = atoi(next().c_str()); else if (a == "--max") maxSec = atof(next().c_str());
        else if (a == "--quality") quality = atoi(next().c_str()); else if (a == "--stop") stopName = next(); else if (a == "--pause") pauseName = next();
        else if (a == "--chapter") chapName = next(); else if (a == "--part") partMax = atof(next().c_str()); else if (a == "--combine") combine = next();
    }
    if (!combine.empty()) return combineMode(combine);
    if (out.empty()) { say("usage: 4DCASE_testrec --out <path without extension> [--fps 20] [--max 3600] [--stop <event>] [--pause <event>] [--chapter <event>] [--part 600]\n"
                           "       4DCASE_testrec --combine <path without extension>"); return 2; }
    fps = std::max(2, std::min(60, fps)); quality = std::max(20, std::min(95, quality)); partMax = std::max(10.0, partMax);
    SetProcessDPIAware();   // capture real pixels on scaled displays
    HANDLE stopEv = stopName.empty() ? nullptr : OpenEventW(SYNCHRONIZE, FALSE, W(stopName).c_str());
    HANDLE pauseEv = pauseName.empty() ? nullptr : OpenEventW(SYNCHRONIZE, FALSE, W(pauseName).c_str());
    HANDLE chapEv = chapName.empty() ? nullptr : OpenEventW(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, W(chapName).c_str());
    RegisterHotKey(nullptr, 1, MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT, VK_F12);

    int sx = GetSystemMetrics(SM_XVIRTUALSCREEN), sy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int sw = GetSystemMetrics(SM_CXVIRTUALSCREEN), sh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    // large screens are scaled down (box filter) to at most 1920 wide: crisp, light to encode, plays everywhere
    int step = std::max(1, (sw + 1919) / 1920);
    int ow = (sw / step) & ~1, oh = (sh / step) & ~1;
    FILE* lg = _wfopen(W(out + ".log").c_str(), L"w");
    auto log = [&](const char* fmt, auto... args) {
        say(fmt, args...);
        if (lg) { fprintf(lg, "%9.2f  ", now()); fprintf(lg, fmt, args...); fprintf(lg, "\n"); fflush(lg); }
    };
    HDC screen = GetDC(nullptr), mem = CreateCompatibleDC(screen);
    BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = sw; bi.bmiHeader.biHeight = -sh;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = SelectObject(mem, bmp);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::string chapDir = out + "_chapters";
    log("recording %dx%d (screen %dx%d) %d fps, chapters in %s", ow, oh, sw, sh, fps, chapDir.c_str());

    Mp4Writer mp4; AviWriter avi; bool useMp4 = true, partOpen = false;
    std::vector<Part> parts;
    std::string chapTitle = "Start", title = chapTitle; int sub = 1;
    long long k = 0, captured = 0, repeats = 0;   // k: frames in the full video so far (constant frame rate)
    bool stop = false, failed = false, haveLast = false;
    auto openPart = [&]() -> bool {
        CreateDirectoryW(W(chapDir).c_str(), nullptr);
        Part p; p.title = title; p.k0 = k; p.mp4 = useMp4;
        std::string stem = chapDir + "\\" + strf("%02d ", (int)parts.size() + 1) + safeName(title);
        // a title the file system will not take: the file is named by its number only
        { FILE* t = _wfopen(W(stem + ".tmp").c_str(), L"wb"); if (t) { fclose(t); DeleteFileW(W(stem + ".tmp").c_str()); } else stem = chapDir + "\\" + strf("%02d chapter", (int)parts.size() + 1); }
        p.file = stem + ".mp4";
        if (useMp4 && !mp4.open(p.file, ow, oh, fps)) { mp4.close(); DeleteFileW(W(p.file).c_str()); useMp4 = p.mp4 = false; log("H.264 not available - MJPEG AVI"); }
        if (!useMp4) { p.file = stem + ".avi"; if (!avi.open(p.file, ow, oh, fps)) { log("error cannot write %s", p.file.c_str()); return false; } }
        parts.push_back(p); partOpen = true;
        log("chapter %d \"%s\" at %s -> %s", (int)parts.size(), title.c_str(), hms((double)k / fps).c_str(), p.file.c_str());
        return true;
    };
    auto closePart = [&]() {
        if (!partOpen) return;
        Part& p = parts.back(); p.frames = k - p.k0; partOpen = false;
        if (p.mp4) { if (!mp4.close()) { p.ok = false; failed = true; log("error finishing %s", p.file.c_str()); } }
        else avi.close((double)fps);
    };

    std::vector<unsigned char> small((size_t)ow * oh * 4), rgb((size_t)ow * oh * 3), jpg, lastJpg;
    double t0 = now(), next = t0, pausedTotal = 0, pauseStart = -1, lastStat = t0;
    while (!stop) {
        MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) if (m.message == WM_HOTKEY) stop = true;
        if (stopEv && WaitForSingleObject(stopEv, 0) == WAIT_OBJECT_0) stop = true;
        double t = now();
        if (t - t0 >= maxSec) stop = true;
        if (stop) break;
        if (chapEv && WaitForSingleObject(chapEv, 0) == WAIT_OBJECT_0) {   // next chapter: its title is in <out>.chapter
            ResetEvent(chapEv);
            std::string nt; readAll(out + ".chapter", nt);
            while (!nt.empty() && (nt.back() == '\n' || nt.back() == '\r' || nt.back() == ' ')) nt.pop_back();
            if (!nt.empty() && nt != chapTitle) {
                if (partOpen && k > parts.back().k0) closePart();
                else if (partOpen) { closePart(); log("chapter \"%s\" had no frames", parts.back().title.c_str()); }
                chapTitle = title = nt; sub = 1;
            }
        }
        if (pauseEv && WaitForSingleObject(pauseEv, 0) == WAIT_OBJECT_0) { if (pauseStart < 0) { pauseStart = t; log("pause at %s of video", hms(t - t0 - pausedTotal).c_str()); } Sleep(15); continue; }
        if (pauseStart >= 0) { pausedTotal += t - pauseStart; pauseStart = -1; next = t; log("resume (paused %.1f s so far)", pausedTotal); }
        double v = t - t0 - pausedTotal;   // video clock: paused time is cut out
        if (t < next) { Sleep((DWORD)std::max(1.0, (next - t) * 1000)); continue; }
        next += 1.0 / fps; if (next < t) next = t + 1.0 / fps;
        if (partOpen && k - parts.back().k0 >= (long long)(partMax * fps)) { closePart(); title = chapTitle + strf(" (%d)", ++sub); }   // a long chapter goes on in a new file
        BitBlt(mem, 0, 0, sw, sh, screen, sx, sy, SRCCOPY | CAPTUREBLT);
        CURSORINFO ci{}; ci.cbSize = sizeof ci;
        if (GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING)) {
            ICONINFO ii; if (GetIconInfo(ci.hCursor, &ii)) {
                DrawIconEx(mem, ci.ptScreenPos.x - sx - (int)ii.xHotspot, ci.ptScreenPos.y - sy - (int)ii.yHotspot, ci.hCursor, 0, 0, 0, nullptr, DI_NORMAL);
                if (ii.hbmMask) DeleteObject(ii.hbmMask); if (ii.hbmColor) DeleteObject(ii.hbmColor);
            }
        }
        GdiFlush();
        const unsigned char* src = (const unsigned char*)bits;
        if (step > 1) {   // box filter step x step
            int n = step * step;
            for (int y = 0; y < oh; y++) for (int x = 0; x < ow; x++) {
                unsigned acc[4] = {0, 0, 0, 0};
                for (int yy = 0; yy < step; yy++) { const unsigned char* q = src + ((size_t)(y * step + yy) * sw + (size_t)x * step) * 4; for (int xx = 0; xx < step; xx++, q += 4) { acc[0] += q[0]; acc[1] += q[1]; acc[2] += q[2]; } }
                unsigned char* d = &small[((size_t)y * ow + x) * 4]; d[0] = (unsigned char)(acc[0] / n); d[1] = (unsigned char)(acc[1] / n); d[2] = (unsigned char)(acc[2] / n); d[3] = 255;
            }
        } else for (int y = 0; y < oh; y++) memcpy(&small[(size_t)y * ow * 4], src + (size_t)y * sw * 4, (size_t)ow * 4);
        captured++;
        long long want = (long long)(v * fps);   // the frame this capture belongs to
        if (!partOpen && !openPart()) break;
        if (parts.back().mp4) {
            long long k0 = parts.back().k0;
            bool ok = true;
            while (ok && k < want && haveLast) { ok = mp4.put(k - k0); k++; repeats++; }   // hold the previous picture until now
            if (ok) { mp4.convert(small.data()); ok = mp4.put(k - k0); if (ok) { k++; haveLast = true; } }
            if (!ok) {
                // never lose the rest of the session: finish this chapter's MP4 and go on in AVI files
                log("error H.264 encoder stopped (hr 0x%08lx) at %s - going on in MJPEG AVI", (unsigned long)mp4.last, hms(v).c_str());
                closePart(); useMp4 = false; failed = true; title = chapTitle + " (cont)";
                if (!openPart()) break;
            }
        }
        if (!parts.back().mp4) {
            for (int y = 0; y < oh; y++) for (int x = 0; x < ow; x++) {
                const unsigned char* q = &small[((size_t)y * ow + x) * 4]; unsigned char* d = &rgb[((size_t)y * ow + x) * 3];
                d[0] = q[2]; d[1] = q[1]; d[2] = q[0];
            }
            jpg.clear(); stbi_write_jpg_to_func(jpgWrite, &jpg, ow, oh, 3, rgb.data(), quality);
            while (k < want && !lastJpg.empty()) { avi.frame(lastJpg); k++; repeats++; }
            avi.frame(jpg); k++; lastJpg = jpg;
        }
        if (t - lastStat > 60) { lastStat = t; log("%s of video, %lld frames (%lld captured, %lld held), chapter %d", hms(v).c_str(), k, captured, repeats, (int)parts.size()); }
    }
    if (pauseStart >= 0) pausedTotal += now() - pauseStart;
    closePart();
    SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem); ReleaseDC(nullptr, screen);
    if (stopEv) CloseHandle(stopEv);
    if (pauseEv) CloseHandle(pauseEv);
    if (chapEv) CloseHandle(chapEv);
    std::string file = finish(out, chapDir, parts, fps, failed, log);
    CoUninitialize();
    double dur = (double)k / fps;
    log("%s %s %lld frames, %.1f s of video (%.1f s paused, %lld captures, %d chapters)", failed ? "saved-with-errors" : "saved", file.c_str(), k, dur, pausedTotal, captured, (int)parts.size());
    if (lg) fclose(lg);
    return failed ? 1 : 0;
}
