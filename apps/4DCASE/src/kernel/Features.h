// 4D CASE — helpers shared by feature executors, tools and the API.
#pragma once
#include <vector>
#include <string>
#include <memory>
#include "core/Json.h"
#include "core/Expr.h"
#include "kernel/Model.h"
#include <gp_Ax1.hxx>
#include <TopoDS_Wire.hxx>

namespace c4d {
class Document;
struct Feature;

std::vector<std::string> featureTypes();
double fval(const json& p, const char* key, double def, ExprKind kind);

bool planeOf(const ModelState& st, const json& ref, gp_Ax3& out);
bool axisOf(const ModelState& st, const json& ref, gp_Ax1& out);
bool pointOf(const ModelState& st, const json& ref, gp_Pnt& out);
std::vector<TopoDS_Face> profilesOf(const ModelState& st, const json& arr);
json profileRef(const ModelState& st, int sketchFid, int idx);
gp_Dir faceNormal(const TopoDS_Face& f);
TopoDS_Wire wireOf(const ModelState& st, const json& arr);

// an import in two halves: importShape and importBodies need nothing of the design (worker thread), adoptImport hands the shape to the window thread
std::string importKey(const json& p, const std::string& blob);
TopoDS_Shape importShape(const json& p, const std::string& blob);
std::vector<std::pair<TopoDS_Shape, std::string>> importBodies(const json& p, const TopoDS_Shape& s);
void adoptImport(const std::string& key, const TopoDS_Shape& s);

// mesh <-> blob / brep (MeshIO.cpp)
std::shared_ptr<MeshData> meshFromBlob(const std::string& blob);
std::string meshToBlob(const MeshData& m);
TopoDS_Shape brepFromMesh(const MeshData& m);

} // namespace c4d
