// 4D CASE — minimal MJPEG .avi writer (Windows), shared by the built-in recorder and the test recorder.
#pragma once
#ifdef _WIN32
#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>
#include <utility>
#include <algorithm>

namespace c4d {

struct AviWriter {
    static std::wstring wpath(const std::string& u8) {
        int n = MultiByteToWideChar(CP_UTF8, 0, u8.c_str(), -1, nullptr, 0);
        std::wstring w(n > 0 ? n - 1 : 0, L'\0'); if (n > 0) MultiByteToWideChar(CP_UTF8, 0, u8.c_str(), -1, &w[0], n); return w;
    }
    FILE* f = nullptr;
    int w = 0, h = 0, frames = 0;
    long moviStart = 0, avihPos = 0, strhPos = 0, riffSizePos = 0, moviSizePos = 0;
    std::vector<std::pair<uint32_t, uint32_t>> index;   // offset, size
    void u32(uint32_t v) { fwrite(&v, 4, 1, f); }
    void u16(uint16_t v) { fwrite(&v, 2, 1, f); }
    void fcc(const char* s) { fwrite(s, 4, 1, f); }
    bool open(const std::string& path, int W, int H, int fps) {
        f = _wfopen(wpath(path).c_str(), L"wb"); if (!f) return false;
        w = W; h = H;
        fcc("RIFF"); riffSizePos = ftell(f); u32(0); fcc("AVI ");
        fcc("LIST"); u32(4 + 8 + 56 + 8 + 4 + 8 + 56 + 8 + 40); fcc("hdrl");
        fcc("avih"); u32(56); avihPos = ftell(f);
        u32(1000000 / fps); u32(0); u32(0); u32(0x10); u32(0); u32(0); u32(1); u32(w * h * 3); u32(w); u32(h); u32(0); u32(0); u32(0); u32(0);
        fcc("LIST"); u32(4 + 8 + 56 + 8 + 40); fcc("strl");
        fcc("strh"); u32(56); strhPos = ftell(f);
        fcc("vids"); fcc("MJPG"); u32(0); u16(0); u16(0); u32(0); u32(1); u32(fps); u32(0); u32(0); u32(w * h * 3); u32(0xFFFFFFFF); u32(0);
        u16(0); u16(0); u16((uint16_t)w); u16((uint16_t)h);
        fcc("strf"); u32(40); u32(40); u32(w); u32(h); u16(1); u16(24); fcc("MJPG"); u32(w * h * 3); u32(0); u32(0); u32(0); u32(0);
        fcc("LIST"); moviSizePos = ftell(f); u32(0); fcc("movi"); moviStart = ftell(f) - 4;
        return true;
    }
    void frame(const std::vector<unsigned char>& jpg) {
        uint32_t off = (uint32_t)(ftell(f) - moviStart);
        fcc("00dc"); u32((uint32_t)jpg.size()); fwrite(jpg.data(), 1, jpg.size(), f);
        if (jpg.size() & 1) fputc(0, f);
        index.push_back({off, (uint32_t)jpg.size()});
        frames++;
    }
    void close(double fps) {
        if (!f) return;
        long moviEnd = ftell(f);
        fcc("idx1"); u32((uint32_t)index.size() * 16);
        for (auto& e : index) { fcc("00dc"); u32(0x10); u32(e.first); u32(e.second); }
        long end = ftell(f);
        int rate = std::max(1, (int)(fps + 0.5));
        fseek(f, riffSizePos, SEEK_SET); u32((uint32_t)(end - 8));
        fseek(f, moviSizePos, SEEK_SET); u32((uint32_t)(moviEnd - moviSizePos - 4));
        fseek(f, avihPos, SEEK_SET); u32(1000000 / rate);
        fseek(f, avihPos + 16, SEEK_SET); u32(frames);
        fseek(f, strhPos + 24, SEEK_SET); u32(rate);
        fseek(f, strhPos + 32, SEEK_SET); u32(frames);
        fclose(f); f = nullptr;
    }
};


} // namespace c4d
#endif
