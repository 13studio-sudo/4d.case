// 4D CASE CFD - triangle surface mesh with named regions (STL solids / OBJ groups)
#pragma once
#include "Vec.h"
#include <string>
#include <vector>
#include <cstdint>

struct TriMesh {
    std::vector<V3> verts;
    std::vector<uint32_t> tris;          // 3 indices per triangle
    std::vector<uint16_t> triRegion;     // region index per triangle
    std::vector<std::string> regions;    // region names (OBJ groups / STL solids)

    size_t triCount() const { return tris.size() / 3; }
    Box3 bounds() const;
    Box3 bounds(const M4& xf) const;
    void clear() { verts.clear(); tris.clear(); triRegion.clear(); regions.clear(); areaCache_ = -1; }
    // Total surface area (m^2); kept until the triangles change (the setup panel asks for it every frame)
    double area() const;
    // Whether every edge is shared by exactly two triangles (watertight check, after welding by index)
    size_t openEdgeCount() const;
    // Merge coincident vertices (tolerance in model units)
    void weld(float tol);

private:
    mutable double areaCache_ = -1;
    mutable size_t areaTris_ = 0, areaVerts_ = 0;
    mutable const void* areaData_ = nullptr;
};

// Load STL (ascii or binary), OBJ, and their .gz variants. Throws std::runtime_error on failure.
TriMesh loadMesh(const std::string& path);
// Save as OBJ with one group per region; xf applied to the points; scale converts to metres.
void saveObj(const TriMesh& m, const std::string& path, const M4& xf, const std::string& regionPrefix = "");
void saveStlAscii(const TriMesh& m, const std::string& path, const M4& xf);

// Projected (frontal) area onto the plane normal to dir, by rasterising on a grid of cell size h (m).
double projectedArea(const std::vector<const TriMesh*>& meshes, const std::vector<M4>& xfs, V3 dir, double h,
                     double* outHeight = nullptr, double* outWidth = nullptr);

// Read a whole file, transparently gunzipping *.gz
std::string readFileMaybeGz(const std::string& path);
