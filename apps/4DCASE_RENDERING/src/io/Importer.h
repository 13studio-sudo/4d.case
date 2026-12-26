// Model import through Open CASCADE: STEP, IGES (B-rep, meshed here), glTF / GLB, OBJ, STL, PLY (meshes).
#pragma once
#include "scene/Scene.h"
#include <atomic>
#include <functional>
#include <mutex>
#include <string>

namespace cr {

struct ImportOptions {
    int units = 0;        // 0 auto, 1 mm, 2 cm, 3 m, 4 inch
    int upAxis = 0;       // 0 auto, 1 Z up, 2 Y up
    int quality = 1;      // tessellation: 0 draft, 1 fine, 2 ultra
    bool placeOnFloor = true;
    bool centre = true;
};

struct ImportProgress {
    std::atomic<float> fraction{0.f};
    std::atomic<bool> cancel{false};
    void setStage(const std::string& s) { std::lock_guard<std::mutex> l(mu); stage_ = s; }
    std::string stage() { std::lock_guard<std::mutex> l(mu); return stage_; }
private:
    std::mutex mu;
    std::string stage_;
};

// Reads the file into a model (parts in metres, Y up). Thread-safe (no GL calls).
bool importModel(const std::string& path, const ImportOptions& opt, Model& out, std::string& err, ImportProgress* prog = nullptr);

// Binary mesh cache (.4dcrm) for instant reloads.
bool saveMeshCache(const std::string& path, const Model& m);
bool loadMeshCache(const std::string& path, Model& m);

std::string supportedImportFilter(); // for the file dialog

} // namespace cr
