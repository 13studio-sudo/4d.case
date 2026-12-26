// 4D CASE — modeling orientation frames (X, Y or Z up). View only: geometry is never rotated by these.
// right x up = -back, so FRONT looks along +back, TOP looks along -up with back pointing up on screen.
#pragma once
#include <string>

namespace c4d {

struct OrientFrame { double up[3], right[3], back[3]; };

inline OrientFrame orientFrame(char axis) {
    switch (axis) {
    case 'X': return {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    case 'Y': return {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}};   // Y up: FRONT = +Z
    default:  return {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}};    // Z up: FRONT = -Y
    }
}

// origin plane (construct id) perpendicular to the up axis: XY = -1, XZ = -2, YZ = -3
inline int groundPlaneId(char axis) { return axis == 'X' ? -3 : axis == 'Y' ? -2 : -1; }

inline char normAxis(const std::string& s) { return s == "X" ? 'X' : s == "Y" ? 'Y' : 'Z'; }

} // namespace c4d
