// 4D CASE — file import / export.
//   3D import : step stp iges igs brep obj stl fbx blend  (x_t / sldprt: proprietary, see notes)
//   2D import : dxf dwg (dwg via external converter)
//   3D export : step stp iges igs obj stl brep
//   drawings  : pdf svg dxf, see Sheet.h
#pragma once
#include <string>
#include <vector>
#include <memory>
#include "kernel/Model.h"

namespace c4d {
namespace io {

struct ImportResult {
    std::vector<TopoDS_Shape> shapes;
    std::vector<std::string> names;
    std::vector<std::string> partNames; // STEP: the name of each top-level piece of shapes[0] (a compound), in order
    std::shared_ptr<MeshData> mesh;     // OBJ / STL
    std::vector<std::shared_ptr<MeshData>> meshes;   // FBX / BLEND: one per mesh object (names[i]), mm, Z up
    double unitMM = 1.0;                // FBX / BLEND: mm per file unit as the file declares it
    bool isMesh = false;
    bool is2D = false;
    SketchData sketch;                  // DXF / DWG
    std::string error;
    std::string note;
};

std::string importFilter();             // for file dialogs
bool importFile(const std::string& path, ImportResult& r);
bool exportFile(const std::string& path, const std::vector<const Body*>& bodies, std::string& err, double quality = 0.8);   // quality of stl and obj; 0 = the mesh on the screen


// 2D helpers
bool readDxf(const std::string& text, SketchData& out, std::string& err);
std::string writeDxfSketch(const SketchData& sk);

// mesh files
std::shared_ptr<MeshData> readStl(const std::string& data, std::string& err);
std::shared_ptr<MeshData> readObj(const std::string& data, std::string& err);
struct ObjPart { std::string name; std::vector<float> pos; std::vector<uint32_t> idx; };
bool readObjParts(const std::string& data, std::vector<ObjPart>& parts, size_t& twins, std::string& err);   // one part per group, shared triangles kept once
std::vector<ObjPart> looseParts(const MeshData& m);
std::shared_ptr<MeshData> meshFromArrays(std::vector<float> pos, std::vector<float> nrm, std::vector<uint32_t> idx);
bool writeStl(const std::string& path, const std::vector<std::shared_ptr<MeshData>>& meshes);
bool writeObj(const std::string& path, const std::vector<std::shared_ptr<MeshData>>& meshes, const std::vector<std::string>& names);

std::string shapeToBlob(const TopoDS_Shape& s);

} // namespace io
} // namespace c4d
