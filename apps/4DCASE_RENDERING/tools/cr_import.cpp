// Command line importer: cr_import <model> [out.4dcr] [--quality 0|1|2]
// Prints the parts and, with an output path, writes a scene (with a default studio and guessed materials).
#include "OcctFix.h"
#include "io/Importer.h"
#include "io/SceneFile.h"
#include "scene/Materials.h"
#include <chrono>
#include <cstdio>
#include <cstring>

int main(int argc, char** argv) {
    occtfix::install();      // before anything uses the geometry kernel
    if (argc < 2) { std::printf("usage: cr_import <model> [out.4dcr] [--quality 0|1|2]\n"); return 2; }
    cr::ImportOptions opt;
    std::string out;
    float splitWheels = 0;
    for (int i = 2; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--quality") && i + 1 < argc) opt.quality = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--split-wheels") && i + 1 < argc) splitWheels = (float)std::atof(argv[++i]);
        else if (!std::strcmp(argv[i], "--up") && i + 1 < argc) { ++i; opt.upAxis = (argv[i][0] == 'z' || argv[i][0] == 'Z') ? 1 : 2; }
        else out = argv[i];
    }
    auto t0 = std::chrono::steady_clock::now();
    cr::Model m; std::string err;
    if (!cr::importModel(argv[1], opt, m, err)) { std::printf("IMPORT FAILED: %s\n", err.c_str()); return 1; }
    double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("imported %zu parts, %zu triangles in %.2f s\n", m.parts.size(), m.triCount(), sec);
    std::printf("bounds %.3f %.3f %.3f  ..  %.3f %.3f %.3f (m)\n", m.bmin.x, m.bmin.y, m.bmin.z, m.bmax.x, m.bmax.y, m.bmax.z);
    for (auto& n : m.importNotes) std::printf("%s\n", n.c_str());
    for (auto& p : m.parts)
        std::printf("  %-28s %6zu faces %9zu tris  colour %.2f %.2f %.2f\n", p.name.c_str(), p.faceTriStart.size(), p.triCount(),
                    p.importColor.x, p.importColor.y, p.importColor.z);
    if (splitWheels > 0) {
        std::vector<cr::Part> parts;
        for (auto& p : m.parts) {
            std::string n = p.name; for (auto& c : n) c = (char)std::tolower((unsigned char)c);
            cr::Part rim, tyre;
            if (n.find("wheel") != std::string::npos && cr::splitWheel(p, splitWheels, rim, tyre)) {
                std::printf("  split %s -> rim %zu / tyre %zu tris\n", p.name.c_str(), rim.triCount(), tyre.triCount());
                parts.push_back(std::move(rim)); parts.push_back(std::move(tyre));
            } else parts.push_back(std::move(p));
        }
        m.parts = std::move(parts);
    }
    if (!out.empty()) {
        cr::MaterialLibrary lib; lib.loadBuiltins();
        cr::Scene s;
        s.model = std::move(m);
        s.name = s.model.name;
        for (auto& p : s.model.parts) {
            cr::Material mat = cr::guessMaterial(lib, p.name, p.importColor);
            int idx = s.findMaterial(mat.name);
            p.material = idx >= 0 ? idx : s.addMaterial(mat);
        }
        s.setupDefaultStudio();
        s.frameCamera();
        s.settings.exposure = 0.3f;
        if (!cr::saveScene(out, s, err)) { std::printf("SAVE FAILED: %s\n", err.c_str()); return 1; }
        std::printf("wrote %s\n", out.c_str());
    }
    return 0;
}
