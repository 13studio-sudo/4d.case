// 4D CASE: reads Parasolid text files (.x_t, "XT" format) without the Parasolid kernel.
// The format is described by Siemens in the "Parasolid XT Format Reference". Exact geometry: planes, cylinders, cones, spheres, tori,
// splines, extruded, revolved and offset surfaces. Rebuilt as splines: curves where two surfaces meet, and rolling-ball blends.
#pragma once
#include <string>
#include <vector>
#include <TopoDS_Shape.hxx>

namespace c4d {
namespace io {
struct XtPart { TopoDS_Shape shape; std::string name; };                     // one placed body of the assembly, mm
struct XtReport { std::string version; int bodies = 0, parts = 0, faces = 0, lostFaces = 0, wires = 0, roughEdges = 0; double worst = 0; std::vector<std::string> notes; };
bool readParasolid(const std::string& data, std::vector<XtPart>& parts, XtReport& rep, std::string& err);
std::string xtText(const std::string& raw);                                    // a name of the file as UTF-8 (old files use the code page of their writer)
}
}
