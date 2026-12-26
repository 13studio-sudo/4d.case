// 4D CASE — B-rep -> display tessellation (faces, edge polylines, vertices).
#pragma once
#include <memory>
#include "kernel/Model.h"

namespace c4d {
std::shared_ptr<MeshData> meshShape(const TopoDS_Shape& s, double quality /*0..1*/);
std::shared_ptr<MeshData> meshFaces(const std::vector<TopoDS_Face>& faces, double quality);
void ensureMesh(Body& b);
void ensureMeshes(std::vector<Body>& bodies);   // all visible bodies without a mesh, in several threads (a large design has just been opened)
void ensureFlow(Body& b, double spacing);   // flow lines (trimmed isoparms about `spacing` mm apart) into b.mesh->flow
void ensureProfileMeshes(SketchObj& s);
}
