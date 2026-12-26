// 4D CASE - engineering drawing engine: views, sections, cutaways, details, dimensions, balloons, parts list, title block.
// The whole drawing is one JSON value (docs/DRAWING.md). Written as PDF (all sheets in one file), SVG or DXF (one file a sheet).
// Method: B-rep edges and silhouettes are tested against a depth buffer of the exact shape mesh, so a 200-body assembly is
// drawn in seconds. Sections never change the model: material is removed per pixel, the cut faces come from the mesh.
#pragma once
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include <TopoDS_Shape.hxx>

namespace c4d {
struct MeshData;
namespace io {

struct DrawBody {
    std::string name;
    TopoDS_Shape shape;                 // empty for a mesh body
    const MeshData* mesh = nullptr;     // mesh body
    float color[3] = {.7f, .7f, .72f};
    std::string material;
    double density = 0;                 // g/cm3, 0 = unknown
};

// returns a report: files, views (scale, visible bodies), every dimension with its measured value, warnings
nlohmann::json drawSheets(const std::vector<DrawBody>& bodies, const nlohmann::json& spec, char up, const std::string& fontDir);
// a first sheet made from the model itself: front, top, right, isometric, optional section A-A and parts list
nlohmann::json autoDrawing(const std::vector<DrawBody>& bodies, const nlohmann::json& opt, char up);

} // namespace io
} // namespace c4d
