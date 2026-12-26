#include "render/Denoiser.h"
#include <OpenImageDenoise/oidn.h>
#include <chrono>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace cr {

#ifdef _WIN32
// The same filter on the graphics card. The Blender in this package brings Open Image Denoise with its CUDA part; it is loaded
// from there, so nothing has to be shipped twice. No card, no Blender or an error: the CPU does it as before. C4DR_DENOISE=cpu switches it off.
namespace {
struct GpuFilter {
    std::mutex mu;
    bool tried = false, good = false;
    OIDNDevice dev = nullptr;
    OIDNBuffer buf[4] = {nullptr, nullptr, nullptr, nullptr};
    OIDNFilter flt = nullptr;
    int w = 0, h = 0, q = -1, have = -1;
#define CR_OIDN(n) decltype(&::n) n##_ = nullptr;
#define CR_OIDN_ALL CR_OIDN(oidnNewDevice) CR_OIDN(oidnCommitDevice) CR_OIDN(oidnGetDeviceError) CR_OIDN(oidnNewBuffer) CR_OIDN(oidnReleaseBuffer) \
    CR_OIDN(oidnWriteBuffer) CR_OIDN(oidnReadBuffer) CR_OIDN(oidnNewFilter) CR_OIDN(oidnReleaseFilter) CR_OIDN(oidnSetFilterImage) \
    CR_OIDN(oidnSetFilterBool) CR_OIDN(oidnSetFilterInt) CR_OIDN(oidnCommitFilter) CR_OIDN(oidnExecuteFilter)
    CR_OIDN_ALL
#undef CR_OIDN
    bool open() {
        if (tried) return good;
        tried = true;
        const char* e = std::getenv("C4DR_DENOISE");
        if (e && std::string(e) == "cpu") return false;
        wchar_t p[2048];
        DWORD n = GetModuleFileNameW(nullptr, p, 2048);
        if (!n || n >= 2048) return false;
        std::wstring d(p, n);
        for (int i = 0; i < 2; ++i) { size_t k = d.find_last_of(L"\\/"); if (k == std::wstring::npos) return false; d.resize(k); }
        d += L"\\blender\\blender.shared\\OpenImageDenoise.dll";
        HMODULE m = LoadLibraryExW(d.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!m) return false;
#define CR_OIDN(n) n##_ = (decltype(n##_))(void*)GetProcAddress(m, #n); if (!n##_) return false;
        CR_OIDN_ALL
#undef CR_OIDN
        dev = oidnNewDevice_(OIDN_DEVICE_TYPE_CUDA);
        if (!dev) return false;
        oidnCommitDevice_(dev);
        good = oidnGetDeviceError_(dev, nullptr) == OIDN_ERROR_NONE;
        std::fprintf(stderr, "noise filter: %s\n", good ? "graphics card" : "CPU");
        return good;
    }
    void drop() {
        if (flt) oidnReleaseFilter_(flt);
        flt = nullptr;
        for (auto& b : buf) { if (b) oidnReleaseBuffer_(b); b = nullptr; }
    }
    bool run(int W, int H, const float* c, const float* a, const float* n, float* out, bool hq) {
        std::lock_guard<std::mutex> l(mu);
        if (!open()) return false;
        size_t bytes = (size_t)W * H * 12;
        int hv = (a ? 1 : 0) | (n ? 2 : 0);
        const float* src[3] = {c, a, n};
        if (W != w || H != h || q != (int)hq || have != hv || !flt) {
            drop();
            w = W; h = H; q = (int)hq; have = hv;
            const char* nm[4] = {"color", "albedo", "normal", "output"};
            flt = oidnNewFilter_(dev, "RT");
            for (int i = 0; i < 4 && flt; ++i) {
                if (i < 3 && !src[i]) continue;
                buf[i] = oidnNewBuffer_(dev, bytes);
                if (!buf[i]) return fail();
                oidnSetFilterImage_(flt, nm[i], buf[i], OIDN_FORMAT_FLOAT3, W, H, 0, 0, 0);
            }
            if (!flt) return fail();
            oidnSetFilterBool_(flt, "hdr", true);
            oidnSetFilterInt_(flt, "quality", hq ? OIDN_QUALITY_HIGH : OIDN_QUALITY_BALANCED);
            oidnCommitFilter_(flt);
        }
        for (int i = 0; i < 3; ++i) if (src[i]) oidnWriteBuffer_(buf[i], 0, bytes, src[i]);
        oidnExecuteFilter_(flt);
        oidnReadBuffer_(buf[3], 0, bytes, out);
        const char* msg = nullptr;
        if (oidnGetDeviceError_(dev, &msg) != OIDN_ERROR_NONE) { std::fprintf(stderr, "noise filter on the graphics card: %s\n", msg ? msg : "?"); return fail(); }
        return true;
    }
    bool fail() { oidnGetDeviceError_(dev, nullptr); drop(); return false; }     // this picture goes to the CPU, the next one tries the card again
};
GpuFilter& gpuFilter() { static GpuFilter* g = new GpuFilter; return *g; }        // never destroyed: the driver may be gone at exit
}
#endif

bool Denoiser::init(std::string& err) {
    OIDNDevice dev = oidnNewDevice(OIDN_DEVICE_TYPE_CPU);
    if (!dev) {
        const char* m = nullptr;
        oidnGetDeviceError(nullptr, &m);
        err = std::string("Open Image Denoise: no device (") + (m ? m : "?") + ")";
        return false;
    }
    oidnCommitDevice(dev);
    const char* msg = nullptr;
    if (oidnGetDeviceError(dev, &msg) != OIDN_ERROR_NONE) { err = std::string("Open Image Denoise: ") + (msg ? msg : "?"); oidnReleaseDevice(dev); return false; }
    device_ = dev;
    return true;
}

void Denoiser::shutdown() {
    if (worker_.joinable()) worker_.join();
    if (fence_) { glDeleteSync((GLsync)fence_); fence_ = nullptr; }
    for (int i = 0; i < 3; ++i) if (pbo_[i]) { glUnmapNamedBuffer(pbo_[i]); glDeleteBuffers(1, &pbo_[i]); pbo_[i] = 0; }
    if (device_) oidnReleaseDevice((OIDNDevice)device_);
    device_ = nullptr;
}

void Denoiser::readTarget(RenderTarget& t, std::vector<float>& color, std::vector<float>& albedo, std::vector<float>& normal) {
    size_t n = (size_t)t.w * t.h;
    std::vector<float> tmp(n * 4);
    auto read = [&](GLuint tex, std::vector<float>& dst, bool norm) {
        glGetTextureImage(tex, 0, GL_RGBA, GL_FLOAT, (GLsizei)(tmp.size() * 4), tmp.data());
        dst.resize(n * 3);
        for (size_t i = 0; i < n; ++i) {
            float w = tmp[i * 4 + 3];
            float inv = w > 0 ? 1.f / w : 0.f;
            float x = tmp[i * 4] * inv, y = tmp[i * 4 + 1] * inv, z = tmp[i * 4 + 2] * inv;
            if (norm) { float l = std::sqrt(x * x + y * y + z * z); if (l > 1e-6f) { x /= l; y /= l; z /= l; } }
            dst[i * 3] = x; dst[i * 3 + 1] = y; dst[i * 3 + 2] = z;
        }
    };
    read(t.accum, color, false);
    read(t.albedo, albedo, false);
    read(t.normal, normal, true);
}

bool Denoiser::denoiseNow(int w, int h, const float* color, const float* albedo, const float* normal, float* out, bool hq) {
    if (!device_) return false;
    auto t0 = std::chrono::steady_clock::now();
#ifdef _WIN32
    if (gpuFilter().run(w, h, color, albedo, normal, out, hq)) {
        lastMs_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return true;
    }
#endif
    OIDNDevice dev = (OIDNDevice)device_;
    OIDNFilter f = oidnNewFilter(dev, "RT");
    oidnSetSharedFilterImage(f, "color", (void*)color, OIDN_FORMAT_FLOAT3, w, h, 0, 0, 0);
    if (albedo) oidnSetSharedFilterImage(f, "albedo", (void*)albedo, OIDN_FORMAT_FLOAT3, w, h, 0, 0, 0);
    if (normal) oidnSetSharedFilterImage(f, "normal", (void*)normal, OIDN_FORMAT_FLOAT3, w, h, 0, 0, 0);
    oidnSetSharedFilterImage(f, "output", out, OIDN_FORMAT_FLOAT3, w, h, 0, 0, 0);
    oidnSetFilterBool(f, "hdr", true);
    oidnSetFilterInt(f, "quality", hq ? OIDN_QUALITY_HIGH : OIDN_QUALITY_BALANCED);
    oidnCommitFilter(f);
    oidnExecuteFilter(f);
    const char* msg = nullptr;
    bool ok = oidnGetDeviceError(dev, &msg) == OIDN_ERROR_NONE;
    oidnReleaseFilter(f);
    lastMs_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return ok;
}

// Viewport denoise without stalls: the three buffers are copied into persistently mapped pixel buffers on the GPU,
// a fence tells when they have arrived, then a worker converts and filters straight from the mapped memory.
bool Denoiser::submit(RenderTarget& t, uint64_t generation) {
    if (!device_ || running_ || readPending_) return false;
    if (worker_.joinable()) worker_.join();
    size_t bytes = (size_t)t.w * t.h * 16;
    if (bytes != pboBytes_) {
        for (int i = 0; i < 3; ++i) {
            if (pbo_[i]) { glUnmapNamedBuffer(pbo_[i]); glDeleteBuffers(1, &pbo_[i]); pbo_[i] = 0; mapped_[i] = nullptr; }
            glCreateBuffers(1, &pbo_[i]);
            GLbitfield fl = GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
            glNamedBufferStorage(pbo_[i], (GLsizeiptr)bytes, nullptr, fl | GL_CLIENT_STORAGE_BIT);
            mapped_[i] = (const float*)glMapNamedBufferRange(pbo_[i], 0, (GLsizeiptr)bytes, fl);
        }
        pboBytes_ = bytes;
    }
    GLuint tex[3] = {t.accum, t.albedo, t.normal};
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    for (int i = 0; i < 3; ++i) {
        glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo_[i]);
        glGetTextureImage(tex[i], 0, GL_RGBA, GL_FLOAT, (GLsizei)bytes, nullptr);
    }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    fence_ = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    readPending_ = true;
    pendW_ = t.w; pendH_ = t.h; pendGen_ = generation;
    submittedSpp_ = t.spp;
    return true;
}

void Denoiser::startWorker() {
    int w = pendW_, h = pendH_;
    uint64_t generation = pendGen_;
    const float* src[3] = {mapped_[0], mapped_[1], mapped_[2]};
    running_ = true;
    worker_ = std::thread([this, w, h, generation, src]() {
        size_t n = (size_t)w * h;
        std::vector<float> color(n * 3), albedo(n * 3), normal(n * 3), out(n * 3);
        for (size_t i = 0; i < n; ++i) {
            for (int b = 0; b < 3; ++b) {
                const float* q = src[b] + i * 4;
                float inv = q[3] > 0 ? 1.f / q[3] : 0.f;
                float x = q[0] * inv, y = q[1] * inv, z = q[2] * inv;
                if (b == 2) { float l = std::sqrt(x * x + y * y + z * z); if (l > 1e-6f) { x /= l; y /= l; z /= l; } }
                std::vector<float>& d = b == 0 ? color : (b == 1 ? albedo : normal);
                d[i * 3] = x; d[i * 3 + 1] = y; d[i * 3 + 2] = z;
            }
        }
        bool ok = denoiseNow(w, h, color.data(), albedo.data(), normal.data(), out.data(), false);
        if (ok) {   // pack as RGBA on this thread so the GL thread only uploads
            std::vector<float> rgba(n * 4);
            for (size_t i = 0; i < n; ++i) { rgba[i * 4] = out[i * 3]; rgba[i * 4 + 1] = out[i * 3 + 1]; rgba[i * 4 + 2] = out[i * 3 + 2]; rgba[i * 4 + 3] = 1.f; }
            std::lock_guard<std::mutex> l(mu_);
            out_ = std::move(rgba); outW_ = w; outH_ = h; outGen_ = generation; outReady_ = true;
        }
        running_ = false;
    });
}

bool Denoiser::poll(RenderTarget& t, uint64_t generation) {
    if (readPending_ && fence_) {
        GLenum r = glClientWaitSync((GLsync)fence_, 0, 0);
        if (r == GL_ALREADY_SIGNALED || r == GL_CONDITION_SATISFIED) {
            glDeleteSync((GLsync)fence_); fence_ = nullptr;
            readPending_ = false;
            if (pendGen_ == generation) startWorker();
        }
    }
    std::lock_guard<std::mutex> l(mu_);
    if (!outReady_) return false;
    outReady_ = false;
    if (outGen_ != generation || outW_ != t.w || outH_ != t.h) return false;
    glTextureSubImage2D(t.denoised, 0, 0, 0, t.w, t.h, GL_RGBA, GL_FLOAT, out_.data());
    t.hasDenoised = true;
    t.denoisedAtSpp = submittedSpp_;
    return true;
}

}
