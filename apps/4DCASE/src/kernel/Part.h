// 4D CASE - parts from one description: a list of primitives, profiles, gears, pulleys, belts, springs, patterns,
// fillets and chamfers that is evaluated as one timeline step (feature type "part", docs/PART.md).
#pragma once
#include <string>
#include <vector>
#include "core/Json.h"
#include "kernel/Model.h"
#include <gp_Ax2.hxx>
#include <gp_Trsf.hxx>
#include <TopoDS_Shape.hxx>

namespace c4d {
// ops -> one shape. Throws std::runtime_error naming the operation that failed.
TopoDS_Shape partShape(const ModelState& st, const json& ops);
TopoDS_Shape partSoft(const TopoDS_Shape& s, const json& op, const std::string& name);      // small radius on all edges of about 90 degrees
// {at:[x,y,z], ax:"x"|"-y"|[dx,dy,dz], x:[..]} -> frame; {rot:[rx,ry,rz]} is applied in the frame (degrees, x then y then z)
gp_Ax2 partFrame(const json& j);
// the pitch line of a toothed belt around pulleys (listed counter-clockwise, all inside the loop); s runs along it
struct BeltPath { struct C { double x, y, r; }; std::vector<C> c; std::vector<double> a0, a1, segL, arcL; double L = 0, p = 3, pp = 3; int teeth = 0;
    explicit BeltPath(const json& j);
    gp_Pnt at(double s, double off, double* dir = nullptr) const;   // off: outward; dir: travel direction (rad)
    void nearest(double x, double y, double& s, double& off) const; };
gp_Trsf partPlace(const json& j);          // from the origin frame to partFrame(j); mirror: "xz" | "yz" | "xy"
}
