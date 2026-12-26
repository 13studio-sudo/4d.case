// Intel Open Image Denoise on the CPU (RT filter with albedo + normal), async for the viewport.
#pragma once
#include "render/PathTracer.h"
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

namespace cr {

class Denoiser {
public:
    bool init(std::string& err);
    void shutdown();
    // Viewport: read back the target and denoise in the background (ignored while one is running).
    bool submit(RenderTarget& t, uint64_t generation);
    // Uploads a finished result into t.denoised if it belongs to `generation`. Returns true when uploaded.
    bool poll(RenderTarget& t, uint64_t generation);
    bool busy() const { return running_.load() || readPending_; }
    // Offline: synchronous, high quality. Buffers are RGB float (w*h*3).
    bool denoiseNow(int w, int h, const float* color, const float* albedo, const float* normal, float* out, bool hq);
    double lastMs() const { return lastMs_; }
    // helper: read target buffers as RGB float averaged over spp
    static void readTarget(RenderTarget& t, std::vector<float>& color, std::vector<float>& albedo, std::vector<float>& normal);
private:
    void startWorker();
    void* device_ = nullptr;
    GLuint pbo_[3] = {0, 0, 0};
    const float* mapped_[3] = {nullptr, nullptr, nullptr};
    size_t pboBytes_ = 0;
    void* fence_ = nullptr;
    bool readPending_ = false;
    int pendW_ = 0, pendH_ = 0;
    uint64_t pendGen_ = 0;
    std::thread worker_;
    std::atomic<bool> running_{false};
    std::mutex mu_;
    std::vector<float> out_;
    int outW_ = 0, outH_ = 0;
    uint64_t outGen_ = 0;
    bool outReady_ = false;
    int submittedSpp_ = 0;
    double lastMs_ = 0;
};

}
