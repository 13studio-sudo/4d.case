// 4D CASE - can it be made? Wall thickness of a body and the material around every screw, both on the display triangles.
#pragma once
#include <memory>
#include <string>
#include <vector>
#include "kernel/Model.h"
#include "render/Math.h"

namespace c4d {
class Document;

// triangles in a tree: rays and "is this point inside"
class TriTree {
public:
    explicit TriTree(const MeshData& m);
    bool empty() const { return tri.empty(); }
    // nearest triangle that the ray leaves the solid through (back face), within len; returns the distance or -1
    double exit(const V3& o, const V3& d, double len, V3& n) const;
    bool inside(const V3& p) const;                       // by counting crossings, two directions must agree or a third decides
    V3 lo, hi;
private:
    struct Tri { V3 a, b, c, n; };
    struct Small {                                                                                  // half the memory: the points come from a float mesh anyway
        float v[12]; Tri get() const { return {V3(v[0], v[1], v[2]), V3(v[3], v[4], v[5]), V3(v[6], v[7], v[8]), V3(v[9], v[10], v[11])}; }
    };
    struct Node { V3 lo, hi; int l = -1, r = -1, a = 0, b = 0; };
    std::vector<Small> tri; std::vector<Node> nd; int build(int a, int b);
    bool parity(const V3& p, const V3& d) const;
};

// a place where the wall is thinner than it may be. t: smallest thickness there, area: size of the thin place (mm2, one side)
struct ThinSpot { V3 at, n; double t = 0, area = 0; };
std::vector<ThinSpot> thinWalls(const MeshData& m, double minT, double minArea = 0.4);

// a screw that does not sit well: "open" (thread or shank breaks out of a part), "thin" (less than wall mm of material around it),
// "short" (the thread holds on less than need x diameter)
struct ScrewSpot { std::string screw, body, what; V3 at; double value = 0; };
struct ScrewReport { int screws = 0; std::vector<ScrewSpot> spots; };
ScrewReport checkScrews(const ModelState& st, double wall, double need, const std::vector<std::string>& skip);

double leastWall(const std::string& material);            // mm that can be printed or milled in this material at small scale
}
