// 4D CASE — scene mesh files: Autodesk FBX (binary and ASCII 7.x) and Blender .blend (2.8 - 5.x, uncompressed or gzip).
// Every mesh object comes out as its own triangle mesh in world space, millimetres, Z up (the file's axes and units are
// read from the file). Self-contained: no SDK, no Blender needed.
#pragma once
#include <memory>
#include <cstdint>
#include <string>
#include <vector>

namespace c4d {
struct MeshData;
namespace io {

struct SceneMesh {
    std::string name;
    std::vector<float> pos;          // xyz, mm, Z up
    std::vector<uint32_t> idx;       // triangles
};

struct SceneInfo {
    double unitMM = 1;               // mm per file unit, as the file declares it
    std::string units;               // e.g. "10 mm per unit"
    std::string up;                  // file's up axis, e.g. "Y"
    int skipped = 0;                 // objects not imported (cameras, lights, curves...)
    std::string note;                // unsupported modifiers etc.
};

bool readFbx(const std::string& data, std::vector<SceneMesh>& out, SceneInfo& info, std::string& err);
bool readBlend(const std::string& data, std::vector<SceneMesh>& out, SceneInfo& info, std::string& err);

// smooth normals split at creases sharper than deg: vertices are duplicated where faces meet at a crease
void creaseNormals(const std::vector<float>& pos, const std::vector<uint32_t>& idx, float deg,
                   std::vector<float>& opos, std::vector<float>& onrm, std::vector<uint32_t>& oidx);

// smooth copy of an imported mesh for the display only; edges sharper than deg stay sharp
std::shared_ptr<MeshData> smoothDisplay(const MeshData& m, double deg);
const std::shared_ptr<MeshData>& shown(const std::shared_ptr<MeshData>& m, bool smooth, double deg);

} // namespace io
} // namespace c4d
