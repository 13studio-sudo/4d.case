// Offline renders: hi-res stills and videos (turntable, camera orbit, camera path through saved views).
// Runs in small time slices on the GL thread so the UI stays live and shows the progress.
#pragma once
#include <vector>
#include <memory>
#include <thread>
#include <atomic>
#include "render/PathTracer.h"
#include "render/Denoiser.h"
#include "render/VideoWriter.h"
#include <chrono>
#include <string>

namespace cr {

struct StillSettings {
    int width = 3840, height = 2160;
    int samples = 512;
    float timeLimit = 0.f;        // seconds, 0 = none
    bool denoise = true;
    int format = 0;               // 0 PNG, 1 JPEG, 2 HDR (linear), 3 PNG + HDR
    std::string outPath;          // full file path without forced extension
};

struct VideoSettings {
    int width = 1920, height = 1080;
    int fps = 30;
    float seconds = 8.f;
    int samplesPerFrame = 128;
    bool denoise = true;
    int motion = 0;               // 0 turntable (model spins), 1 camera orbit, 2 camera path through saved views
    float degrees = 360.f;
    bool mp4 = true;
    bool pngSequence = true;
    int bitrateMbps = 40;
    std::string outDir;
    std::string baseName = "render";
};

class RenderJob {
public:
    enum class Kind { None, Still, Video };
    bool startStill(const Scene& s, const StillSettings& st, std::string& err);
    bool startVideo(const Scene& s, const VideoSettings& vs, std::string& err);
    // Advances the job by ~budgetMs of GPU work. Returns false when nothing is running.
    bool step(PathTracer& pt, Denoiser& dn, Scene& scene, double budgetMs = 45.0);
    void cancel(Scene& scene);
    bool running() const { return kind_ != Kind::None; }
    Kind kind() const { return kind_; }
    float progress() const;
    std::string status() const { return status_; }
    std::string lastOutput() const { return lastOutput_; }
    // film: the noise filter and the file of a picture run beside the next one
    void pump(PathTracer& pt, bool wait = false);
    int pending() const { return tail_ ? 1 : 0; }
    std::string timing_; double tWait_ = 0, tGpu_ = 0, treeSec_ = 0; int steps_ = 0;
    std::string error() const { return error_; }
    RenderTarget& target() { return target_; }
    double elapsed() const;
    double eta() const;
    int frameIndex() const { return frame_; }
    int frameCount() const { return frames_; }

private:
    void applyFrameMotion(Scene& scene, int frame);
    void restoreScene(Scene& scene);
    bool finishImage(PathTracer& pt, Denoiser& dn, Scene& scene, std::string& file, bool video);
    struct Tail { int w = 0, h = 0, stage = 0; std::vector<float> raw[3], rgba; std::vector<uint8_t> px; RenderSettings rs; std::string file, error, timing; double tDen = 0; std::atomic<bool> ready{false}; std::thread th; };
    std::unique_ptr<Tail> tail_;
    void startTail(Denoiser& dn, Scene& scene);
    Kind kind_ = Kind::None;
    StillSettings still_;
    VideoSettings video_;
    RenderTarget target_;
    VideoWriter mp4_;
    Camera savedCam_;
    glm::mat4 savedModel_{1.f};
    std::vector<SavedView> path_;
    int samplesGoal_ = 0;
    int frame_ = 0, frames_ = 1;
    int nextRow_ = 0, rowsPerTile_ = 256;
    bool frameStarted_ = false;
    std::chrono::steady_clock::time_point t0_, frameT0_;
    std::string status_, lastOutput_, error_;
};

std::string defaultRenderFolder();   // Documents\4D CASE RENDERING\renders
std::string timestamp();

}
