// 4D CASE - assembly: components made of bodies, joints modelled in the zero pose, drivers, couplings (gears, belts,
// racks), springs that stretch, running belts and motion studies. The definition is plain json saved in the design ("asm",
// docs/ASSEMBLY.md); AsmRun solves the pose. The model itself never moves: poses are display transforms.
#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "core/Json.h"
#include "render/Math.h"
#include "kernel/Model.h"
#include "kernel/Part.h"

namespace c4d {
class Document;

struct AsmPose { Quat q; V3 p; V3 pt(const V3& v) const { return q.rotate(v) + p; } V3 dir(const V3& v) const { return q.rotate(v); } M4 mat() const; };

class AsmRun {
public:
    struct Comp { std::string name; std::vector<int> bodies; AsmPose pose; bool ground = false, known = false; int island = -1; };
    enum T { Fixed, Rev, Slide, Cyl, Ball, Planar, Inline, Pin };
    struct Joint { std::string name; T type; int a = 0, b = 0; V3 P, X, Y, Z, UB; bool lim = false; double lo = 0, hi = 0; bool drv = false; double val = 0; bool known = false; };
    struct Couple { std::string name; std::vector<std::pair<int, double>> t; double c = 0; bool used = false; };
    struct Spring { int body, a, b; V3 A, B; };
    struct Belt { int body; std::shared_ptr<BeltPath> path; gp_Trsf F, Fi; int joint; double r; std::shared_ptr<MeshData> src, fine, out; std::vector<float> sv; std::vector<std::vector<float>> es; double last = 1e300; };

    std::vector<Comp> comps; std::vector<Joint> joints; std::vector<Couple> couples; std::vector<Spring> springs; std::vector<Belt> belts;
    std::map<int, M4> poses;                              // body id -> display transform (bodies at rest are left out)
    std::map<int, std::shared_ptr<MeshData>> meshes;      // body id -> replaced display mesh (running belts)
    std::map<std::string, double> manual;                 // joint -> value set by hand (slider, asm.drive)
    std::string study, error; double t = 0, dur = 4, worst = 0; std::string worstName; bool playing = false, on = false; double speed = 1;

    void compile(Document& d);                            // after a change of the definition or the model
    bool solve(Document& d, double time);                 // time in study units 0..1; false when a joint cannot be closed
    void home();                                          // back to the modelled pose
    int joint(const std::string& n) const; int comp(const std::string& n) const;
    double value(int j) const;                            // angle in degrees or travel in mm, measured on the pose
    json report() const;
private:
    struct Island { std::vector<int> comps, joints, couples, edge; std::map<int, double> last; };
    std::vector<Island> islands;
    int resid(const Joint& j, const AsmPose& a, const AsmPose& b, double* r) const;
    double raw(const Joint& j, const AsmPose& a, const AsmPose& b) const;
    void newton(Island& I);
    void propagate(const std::map<int, double>& drive);
    void publish(Document& d); void refineBelt(Belt& B);
};

AsmRun& asmRun(Document& d);                              // one per open design, compiled when needed
void asmFree(int uid);
}
