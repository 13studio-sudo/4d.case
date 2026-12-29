// 4D CASE — B-rep -> display tessellation (faces, edge polylines, vertices).
#pragma once
#include <memory>
#include <vector>
#include <string>
#include "kernel/Model.h"

namespace c4d {
std::shared_ptr<MeshData> meshShape(const TopoDS_Shape& s, double quality /*0..1*/);
std::shared_ptr<MeshData> meshFaces(const std::vector<TopoDS_Face>& faces, double quality);
void ensureMesh(Body& b);
void ensureMeshes(std::vector<Body>& bodies);   // all visible bodies without a mesh, in several threads (a large design has just been opened)
// the same for shapes that are not in the design yet, in a worker thread: meshBeside makes the meshes, adoptMeshes hands them to the window thread
struct ReadyMesh { TopoDS_Shape shape; std::shared_ptr<MeshData> mesh; std::shared_ptr<TopoMaps> maps; };
std::vector<ReadyMesh> meshBeside(const std::vector<std::pair<TopoDS_Shape, std::string>>& shapes, double quality);
void adoptMeshes(const std::vector<ReadyMesh>& v, double quality);
void ensureFlow(Body& b, double spacing);   // flow lines (trimmed isoparms about `spacing` mm apart) into b.mesh->flow
void ensureProfileMeshes(SketchObj& s);
}
