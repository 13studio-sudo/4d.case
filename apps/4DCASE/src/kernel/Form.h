// 4D CASE — FORM workspace: polygon control cage + Catmull-Clark subdivision
// (subdivision-cage freeform modeling). The cage is plain data so it serializes
// into the timeline; the smooth surface is derived.
#pragma once
#include <vector>
#include <set>
#include <map>
#include <utility>
#include <string>
#include "core/Json.h"
#include <TopoDS_Shape.hxx>

namespace c4d {

struct MeshData;

struct FormCage {
    std::vector<double> v;                       // xyz per vertex
    std::vector<std::vector<int>> f;             // polygons (CCW, outward)
    std::set<std::pair<int, int>> crease;        // sharp edges (a<b)
    std::map<std::pair<int, int>, double> creaseW; // semi-sharp edges (a<b): sharpness in subdivision levels (0 smooth .. 1 firm .. 3+ near sharp),
                                                   // varied along a line it fades a crease in and out (a tapered character line)
    int symmetry = 0;                            // 0 none, 1 mirror X, 2 mirror Y, 3 mirror Z
    double symOff = 0;                           // mirror plane: coordinate (symmetry-1) == symOff
    int circular = 0;                            // >1 : circular symmetry count about Z

    int nv() const { return (int)v.size() / 3; }
    void addV(double x, double y, double z) { v.push_back(x); v.push_back(y); v.push_back(z); }
    static std::pair<int, int> E(int a, int b) { return a < b ? std::make_pair(a, b) : std::make_pair(b, a); }
    std::vector<std::pair<int, int>> edges() const;

    // primitives
    static FormCage box(double w, double d, double h, int sx = 2, int sy = 2, int sz = 2);
    static FormCage plane(double w, double d, int sx = 4, int sy = 4);
    static FormCage cylinder(double r, double h, int seg = 8, int rings = 2);
    static FormCage sphere(double r, int seg = 8);
    static FormCage sphere(double r, int sx, int sy, int sz);       // quad ball with faces per axis

    // edits
    void translate(const std::vector<int>& verts, double dx, double dy, double dz);
    void subdivideFaces(const std::vector<int>& faces);           // split quads 2x2
    void insertEdgeLoop(int a, int b, double t = 0.5);            // ring split through edge (a,b)
    void bevelEdge(int a, int b, double t = 0.2);
    void fillHole();
    void weld(double tol);
    void deleteFaces(const std::vector<int>& faces);
    void extrudeFaces(const std::vector<int>& faces, double dist);
    void applySymmetry(int movedVertex);
    void setSymmetry(int axis1);                                  // 0 off, 1..3 mirror plane through the cage centre
    std::vector<int> mirrorMap(double tol = 1e-3) const;          // partner across the plane (self = on the plane, -1 none)
    std::vector<int> edgeLoop(int edge) const;                    // edge indices along the loop through edge
    std::vector<int> edgeRing(int edge) const;                    // edge indices across the quad ring
    int splitEdge(int a, int b, double t);                        // new vertex on edge a->b at t (faces and creases follow)
    bool splitFace(int va, int vb);                               // new edge va-vb across a face holding both
    bool dissolveEdge(int a, int b);                              // merge the two faces on edge a-b

    // derived
    void subdivide(int levels, std::vector<double>& outV, std::vector<std::vector<int>>& outF,
                   std::set<std::pair<int, int>>* outCrease = nullptr) const;
    void limitPositions(std::vector<double>& V, const std::vector<std::vector<int>>& F, const std::set<std::pair<int, int>>& C) const;
    // levels of Catmull-Clark; limit: push to the limit surface; normals never blend across creases (flat: across any edge)
    std::shared_ptr<MeshData> buildMesh(int levels, bool limit = true, bool flat = false) const;
    int smoothLevels() const;                                     // display levels for this cage size
    std::shared_ptr<MeshData> displayMesh(int display) const;     // 1 cage (faceted), 2 / 3 smooth
    TopoDS_Shape toBRep(int levels) const;                        // smooth B-spline solid / shell (faceted if that fails)
    TopoDS_Shape toBRepFaceted(int levels) const;                 // triangles of the limit mesh

    // continuity ("G" marks on edges): 0 sharp crease, 1 tangent (firm semi-sharp), 2 curvature (soft), 3 smooth (faired)
    int edgeClass(int a, int b) const;
    void setContinuity(const std::vector<std::pair<int, int>>& edges, int g);
    void fair(const std::vector<int>& verts, int iters = 16);      // bi-Laplacian relax: curvature-rate bumps out; borders slide
    int tangentHandle(int v) const;                               // inner neighbour setting the cross tangent at border vertex v (-1 none)
    bool setTangent(int v, double dx, double dy, double dz, double len = 0);   // handle direction (out of the surface); len 0 = keep
    TopoDS_Shape toClassA(json* report = nullptr) const;          // one quintic B-spline per grid region: C4 inside (G3); G marks lower knot continuity

    json toJson() const;
    void fromJson(const json& j);
};

const json& classAReport();
json analyzeContinuity(const TopoDS_Shape& sh, double tolGap = 0.01, double tolDeg = 0.1, double tolK = 1e-4);   // G0 / G1 / G2 per edge, C^k inside faces                                       // last Class-A conversion: degree, poles, deviation, G lines

} // namespace c4d
