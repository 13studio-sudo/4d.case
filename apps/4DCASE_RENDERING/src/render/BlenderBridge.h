// Final-frame rendering in Blender Cycles: exports the studio (OBJ + JSON) and runs Blender in the background
// with resources/blender/render_scene.py. Uses the bundled blender\ folder, else an installed Blender.
#pragma once
#include "scene/Scene.h"
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace cr {

struct BlenderSettings {
    int width = 3840, height = 2160;
    int samples = 512;
    bool denoise = true;
    bool gpu = true;
    std::string outPath;          // .png
    bool keepBlend = true;        // also save the .blend next to the image
};

class BlenderBridge {
public:
    ~BlenderBridge();
    static std::string findBlender(const std::string& appDir);
    bool start(const Scene& s, const BlenderSettings& bs, const std::string& appDir, std::string& err);
    void cancel();
    bool running() const { return running_.load(); }
    float progress() const { return progress_.load(); }
    std::string status();
    std::string log();
    std::string output() const { return out_; }
    bool succeeded() const { return ok_.load(); }
    void join();
private:
    std::thread th_;
    std::atomic<bool> running_{false}, ok_{false}, cancel_{false};
    std::atomic<float> progress_{0.f};
    std::mutex mu_;
    std::string status_, log_, out_;
    void* process_ = nullptr;
};

bool exportStudio(const Scene& s, const std::string& dir, const BlenderSettings& bs, std::string& jsonPath, std::string& err);

}
