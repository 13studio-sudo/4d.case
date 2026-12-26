// 4D CASE — tool registry: every command from the reference toolset, its
// workspace/group, icon, default hotkey and the factory that builds it.
#include "tools/Tool.h"
#include "tools/Tools.h"
#include "kernel/Assembly.h"
#include "app/App.h"
#include "core/Settings.h"
#include "core/Log.h"
#include "core/Util.h"
#include "ui/UI.h"
#include "app/McMaster.h"

namespace c4d {

std::vector<ToolDef>& toolDefs() { static std::vector<ToolDef> v; return v; }
const ToolDef* findTool(const std::string& id) { for (auto& d : toolDefs()) if (d.id == id) return &d; return nullptr; }

std::vector<std::string> toolGroups(const std::string& ws) {
    if (ws == "SKETCH") return {"CREATE", "MODIFY", "INSERT"};
    if (ws == "FORM") return {"CREATE", "MODIFY", "SYMMETRY", "UTILITIES", "SELECT"};
    if (ws == "SURFACE") return {"CREATE", "MODIFY", "CONSTRUCT", "INSPECT", "INSERT", "SELECT"};
    return {"CREATE", "MODIFY", "ASSEMBLE", "CONSTRUCT", "INSPECT", "INSERT", "SELECT"};
}

std::vector<std::string> defaultPinned(const std::string& k) {
    static const std::map<std::string, std::vector<std::string>> m = {
        {"SOLID/CREATE", {"sketch.create", "so.extrude", "so.revolve", "so.sweep", "so.loft"}},
        {"SOLID/MODIFY", {"so.presspull", "so.fillet", "so.chamfer", "so.shell", "so.combine"}},
        {"SOLID/ASSEMBLE", {"as.motion", "as.play", "as.home"}},
        {"SOLID/CONSTRUCT", {"cs.offsetplane", "cs.angleplane", "cs.midplane", "cs.axis2p", "cs.ptvertex"}},
        {"SOLID/INSPECT", {"in.measure", "in.section", "in.interference", "in.com", "in.zebra"}},
        {"SOLID/INSERT", {"ins.mcmaster", "ins.library"}},
        {"SOLID/SELECT", {"sel.window", "sel.freeform"}},
        {"SURFACE/CREATE", {"su.sketch", "su.extrude", "su.revolve", "su.loft", "su.patch"}},
        {"SURFACE/MODIFY", {"su.trim", "su.extend", "su.stitch", "su.unstitch", "su.reverse"}},
        {"SURFACE/CONSTRUCT", {"cs.offsetplane", "cs.angleplane", "cs.midplane", "cs.axis2p", "cs.ptvertex"}},
        {"SURFACE/INSPECT", {"in.measure", "in.section", "in.curvmap", "in.zebra", "in.iso"}},
        {"SURFACE/INSERT", {"ins.mcmaster", "ins.library"}},
        {"SURFACE/SELECT", {"sel.window", "sel.freeform"}},
        {"FORM/CREATE", {"fo.box", "fo.plane", "fo.cylinder", "fo.sphere", "fo.face"}},
        {"FORM/MODIFY", {"fo.edit", "fo.insertedge", "fo.subdivide", "fo.crease", "fo.uncrease"}},
        {"FORM/SYMMETRY", {"fo.mirrori", "fo.circi", "fo.mirrord", "fo.circd", "fo.clearsym"}},
        {"FORM/UTILITIES", {"fo.finish", "fo.convert", "fo.classa"}},
        {"FORM/SELECT", {"sel.window", "sel.freeform"}},
        {"SKETCH/CREATE", {"sk.line", "sk.rect2", "sk.circle", "sk.arc3", "sk.dim"}},
        {"SKETCH/MODIFY", {"sk.fillet", "sk.offset", "sk.trim", "sk.extend", "sk.move"}},
        {"SKETCH/INSERT", {"sk.project", "sk.canvas", "sk.dxf", "sk.construction"}},
    };
    auto it = m.find(k); return it == m.end() ? std::vector<std::string>() : it->second;
}

static ToolDef& def(const std::string& id, const std::string& label, const std::string& ws, const std::string& group, const std::string& icon,
                    const std::string& key = "", const std::string& sub = "") {
    ToolDef d; d.id = id; d.label = label; d.ws = ws; d.group = group; d.icon = icon; d.key = key; d.sub = sub;
    toolDefs().push_back(d);
    return toolDefs().back();
}

void registerTools() {
    if (!toolDefs().empty()) return;
    toolDefs().reserve(220);
    // ================= SKETCH / CREATE
    def("sk.line", "Line", "SKETCH", "CREATE", "line", "L").make = [] { return makeSketchTool("line"); };
    def("sk.midline", "Midpoint Line", "SKETCH", "CREATE", "midline").make = [] { return makeSketchTool("midline"); };
    def("sk.rect2", "2-Point Rectangle", "SKETCH", "CREATE", "rect2", "R", "Rectangle").make = [] { return makeSketchTool("rect2"); };
    def("sk.rect3", "3-Point Rectangle", "SKETCH", "CREATE", "rect3", "", "Rectangle").make = [] { return makeSketchTool("rect3"); };
    def("sk.rectc", "Center Rectangle", "SKETCH", "CREATE", "rectc", "", "Rectangle").make = [] { return makeSketchTool("rectc"); };
    def("sk.ellipse", "Ellipse", "SKETCH", "CREATE", "ellipse").make = [] { return makeSketchTool("ellipse"); };
    def("sk.arc3", "3-Point Arc", "SKETCH", "CREATE", "arc3", "", "Arc").make = [] { return makeSketchTool("arc3"); };
    def("sk.arcc", "Center Point Arc", "SKETCH", "CREATE", "arcc", "", "Arc").make = [] { return makeSketchTool("arcc"); };
    def("sk.arct", "Tangent Arc", "SKETCH", "CREATE", "arct", "", "Arc").make = [] { return makeSketchTool("arct"); };
    def("sk.circle", "Center Diameter Circle", "SKETCH", "CREATE", "circle", "C", "Circle").make = [] { return makeSketchTool("circle"); };
    def("sk.circle2", "2-Point Circle", "SKETCH", "CREATE", "circle2", "", "Circle").make = [] { return makeSketchTool("circle2"); };
    def("sk.circle3", "3-Point Circle", "SKETCH", "CREATE", "circle3", "", "Circle").make = [] { return makeSketchTool("circle3"); };
    def("sk.circlet2", "2-Tangent Circle", "SKETCH", "CREATE", "circlet2", "", "Circle").make = [] { return makeSketchTool("circlet2"); };
    def("sk.circlet3", "3-Tangent Circle", "SKETCH", "CREATE", "circlet3", "", "Circle").make = [] { return makeSketchTool("circlet3"); };
    def("sk.polyc", "Circumscribed Polygon", "SKETCH", "CREATE", "polyc", "", "Polygon").make = [] { return makeSketchTool("polyc"); };
    def("sk.polyi", "Inscribed Polygon", "SKETCH", "CREATE", "polyi", "", "Polygon").make = [] { return makeSketchTool("polyi"); };
    def("sk.polye", "Edge Polygon", "SKETCH", "CREATE", "polye", "", "Polygon").make = [] { return makeSketchTool("polye"); };
    def("sk.slotcc", "Center to Center Slot", "SKETCH", "CREATE", "slotcc", "", "Slot").make = [] { return makeSketchTool("slotcc"); };
    def("sk.sloto", "Overall Slot", "SKETCH", "CREATE", "sloto", "", "Slot").make = [] { return makeSketchTool("sloto"); };
    def("sk.slotcp", "Center Point Slot", "SKETCH", "CREATE", "slotcp", "", "Slot").make = [] { return makeSketchTool("slotcp"); };
    def("sk.splinefit", "Fit Point Spline", "SKETCH", "CREATE", "splinefit", "", "Spline").make = [] { return makeSketchTool("splinefit"); };
    def("sk.splinectrl", "Control Point Spline", "SKETCH", "CREATE", "splinectrl", "", "Spline").make = [] { return makeSketchTool("splinectrl"); };
    def("sk.conic", "Conic Curve", "SKETCH", "CREATE", "conic").make = [] { return makeSketchTool("conic"); };
    def("sk.point", "Point", "SKETCH", "CREATE", "point").sepAfter = true;
    toolDefs().back().make = [] { return makeSketchTool("point"); };
    def("sk.mirror", "Mirror", "SKETCH", "CREATE", "mirror").make = [] { return makeSketchTool("mirror"); };
    def("sk.cpattern", "Circular Pattern", "SKETCH", "CREATE", "cpattern").make = [] { return makeSketchTool("cpattern"); };
    def("sk.rpattern", "Rectangular Pattern", "SKETCH", "CREATE", "rpattern").sepAfter = true;
    toolDefs().back().make = [] { return makeSketchTool("rpattern"); };
    def("sk.dim", "Sketch Dimension", "SKETCH", "CREATE", "dim", "D").make = [] { return makeSketchTool("dim"); };
    // ================= SKETCH / MODIFY
    def("sk.fillet", "Fillet", "SKETCH", "MODIFY", "skfillet").make = [] { return makeSketchTool("fillet"); };
    def("sk.chamfer", "Chamfer", "SKETCH", "MODIFY", "skchamfer").make = [] { return makeSketchTool("chamfer"); };
    def("sk.blend", "Blend Curve", "SKETCH", "MODIFY", "blend").make = [] { return makeSketchTool("blend"); };
    def("sk.offset", "Offset", "SKETCH", "MODIFY", "offset", "O").sepAfter = true;
    toolDefs().back().make = [] { return makeSketchTool("offset"); };
    def("sk.trim", "Trim", "SKETCH", "MODIFY", "trim", "T").make = [] { return makeSketchTool("trim"); };
    def("sk.extend", "Extend", "SKETCH", "MODIFY", "extend").make = [] { return makeSketchTool("extend"); };
    def("sk.break", "Break", "SKETCH", "MODIFY", "break").make = [] { return makeSketchTool("break"); };
    def("sk.scale", "Sketch Scale", "SKETCH", "MODIFY", "skscale").make = [] { return makeSketchTool("scale"); };
    def("sk.move", "Move/Copy", "SKETCH", "MODIFY", "move", "M").make = [] { return makeSketchTool("move"); };
    // ================= SKETCH / INSERT
    def("sk.project", "Project", "SKETCH", "INSERT", "project", "P").make = [] { return makeSketchTool("project"); };
    def("sk.canvas", "Canvas (Image)", "SKETCH", "INSERT", "canvas").make = [] { return makeCanvasTool(); };
    def("sk.dxf", "Insert DXF / DWG", "SKETCH", "INSERT", "dxf").action = [](App& a) { std::string p = plat::openDialog("DXF / DWG|*.dxf;*.dwg", "Insert DXF/DWG"); if (!p.empty()) a.importFile(p); };
    def("sk.construction", "Normal / Construction", "SKETCH", "INSERT", "construction", "X").action = [](App& a) { sketchToggleConstruction(a); };

    // ================= SOLID / CREATE
    def("sketch.create", "Create Sketch", "SOLID", "CREATE", "sketch").make = [] { return makeSketchCreate(); };
    def("form.create", "Create Form", "SOLID", "CREATE", "form").action = [](App& a) { a.beginForm(-1); };
    toolDefs().back().sepAfter = true;
    def("so.extrude", "Extrude", "SOLID", "CREATE", "extrude", "E").make = [] { return makeFeatureTool("extrude"); };
    def("so.revolve", "Revolve", "SOLID", "CREATE", "revolve").make = [] { return makeFeatureTool("revolve"); };
    def("so.sweep", "Sweep", "SOLID", "CREATE", "sweep").make = [] { return makeFeatureTool("sweep"); };
    def("so.loft", "Loft", "SOLID", "CREATE", "loft").make = [] { return makeFeatureTool("loft"); };
    def("so.rib", "Rib", "SOLID", "CREATE", "rib").make = [] { return makeFeatureTool("rib"); };
    toolDefs().back().sepAfter = true;
    def("so.thread", "Thread", "SOLID", "CREATE", "thread").make = [] { return makeFeatureTool("thread"); };
    def("so.box", "Box", "SOLID", "CREATE", "box").make = [] { return makeFeatureTool("box"); };
    def("so.cylinder", "Cylinder", "SOLID", "CREATE", "cylinder").make = [] { return makeFeatureTool("cylinder"); };
    def("so.sphere", "Sphere", "SOLID", "CREATE", "sphere").make = [] { return makeFeatureTool("sphere"); };
    toolDefs().back().sepAfter = true;
    def("so.coil", "Coil", "SOLID", "CREATE", "coil").make = [] { return makeFeatureTool("coil"); };
    def("so.pipe", "Pipe", "SOLID", "CREATE", "pipe").make = [] { return makeFeatureTool("pipe"); };
    toolDefs().back().sepAfter = true;
    def("so.mirror", "Mirror", "SOLID", "CREATE", "somirror").make = [] { return makeFeatureTool("mirror"); };
    def("so.thicken", "Thicken", "SOLID", "CREATE", "thicken").make = [] { return makeFeatureTool("thicken"); };
    def("so.boundaryfill", "Boundary Fill", "SOLID", "CREATE", "boundaryfill").make = [] { return makeFeatureTool("boundaryfill"); };
    // ================= SOLID / MODIFY
    def("so.presspull", "Press Pull", "SOLID", "MODIFY", "presspull", "Q").make = [] { return makeFeatureTool("presspull"); };
    def("so.fillet", "Fillet", "SOLID", "MODIFY", "fillet", "F").make = [] { return makeFeatureTool("fillet"); };
    def("so.chamfer", "Chamfer", "SOLID", "MODIFY", "chamfer").make = [] { return makeFeatureTool("chamfer"); };
    toolDefs().back().sepAfter = true;
    def("so.shell", "Shell", "SOLID", "MODIFY", "shell").make = [] { return makeFeatureTool("shell"); };
    def("so.draft", "Draft", "SOLID", "MODIFY", "draft").make = [] { return makeFeatureTool("draft"); };
    def("so.scale", "Scale", "SOLID", "MODIFY", "scale").make = [] { return makeFeatureTool("scale"); };
    def("so.combine", "Combine", "SOLID", "MODIFY", "combine").make = [] { return makeFeatureTool("combine"); };
    def("so.offsetface", "Offset Face", "SOLID", "MODIFY", "offsetface").make = [] { return makeFeatureTool("offsetface"); };
    toolDefs().back().sepAfter = true;
    def("so.splitface", "Split Face", "SOLID", "MODIFY", "splitface").make = [] { return makeFeatureTool("splitface"); };
    def("so.splitbody", "Split Body", "SOLID", "MODIFY", "splitbody").make = [] { return makeFeatureTool("splitbody"); };
    toolDefs().back().sepAfter = true;
    def("so.move", "Move/Copy", "SOLID", "MODIFY", "move", "M").make = [] { return makeMoveTool(false); };
    def("so.rotate", "Rotate", "SOLID", "MODIFY", "rotate", "R").make = [] { return makeMoveTool(true); };
    def("so.align", "Align", "SOLID", "MODIFY", "align").make = [] { return makeFeatureTool("align"); };
    def("so.delete", "Delete", "SOLID", "MODIFY", "delete", "Del").action = [](App& a) { deleteSelection(a); };
    def("so.remove", "Remove", "SOLID", "MODIFY", "remove").action = [](App& a) { deleteSelection(a); };
    toolDefs().back().sepAfter = true;
    def("so.material", "Physical Material", "SOLID", "MODIFY", "material").action = [](App& a) { a.showMaterials = true; };
    def("so.appearance", "Appearance", "SOLID", "MODIFY", "appearance", "A").make = [] { return makeAppearanceTool(); };
    def("so.materials", "Manage Materials", "SOLID", "MODIFY", "materials").action = [](App& a) { a.showMaterials = true; };
    toolDefs().back().sepAfter = true;
    def("so.bom", "Bill of Materials", "SOLID", "MODIFY", "bom").action = [](App& a) { a.showBom = true; };
    def("so.params", "Change Parameters", "SOLID", "MODIFY", "bom").action = [](App& a) { a.showParams = true; };
    // ================= ASSEMBLE
    def("as.motion", "Motion", "SOLID", "ASSEMBLE", "asmotion").action = [](App& a) { a.showMotion = true; };
    def("as.play", "Play / Pause Motion Study", "SOLID", "ASSEMBLE", "asplay").action = [](App& a) { Document& d = a.doc(); if (d.asmDef.is_null() || !d.asmDef.contains("studies") || d.asmDef["studies"].empty()) { a.showMotion = true; return; } AsmRun& r = asmRun(d); if (r.study.empty()) { r.study = d.asmDef["studies"].begin().key(); r.manual.clear(); r.solve(d, 0); } r.playing = !r.playing; a.requestRedraw(); };
    def("as.home", "Modelled Pose", "SOLID", "ASSEMBLE", "ashome").action = [](App& a) { if (a.doc().asmDef.is_null()) return; AsmRun& r = asmRun(a.doc()); r.playing = false; r.manual.clear(); r.study.clear(); r.home(); a.requestRedraw(); };
    // ================= CONSTRUCT
    def("cs.ucs", "User Coordinate System (UCS)", "SOLID", "CONSTRUCT", "ucs").make = [] { return makeFeatureTool("ucs"); };
    toolDefs().back().sepAfter = true;
    def("cs.offsetplane", "Offset Plane", "SOLID", "CONSTRUCT", "offsetplane").make = [] { return makeFeatureTool("cs.offsetplane"); };
    def("cs.angleplane", "Plane at Angle", "SOLID", "CONSTRUCT", "angleplane").make = [] { return makeFeatureTool("cs.angleplane"); };
    def("cs.tangentplane", "Tangent Plane", "SOLID", "CONSTRUCT", "tangentplane").make = [] { return makeFeatureTool("cs.tangentplane"); };
    def("cs.midplane", "Midplane", "SOLID", "CONSTRUCT", "midplane").make = [] { return makeFeatureTool("cs.midplane"); };
    def("cs.perpplane", "Perpendicular Plane", "SOLID", "CONSTRUCT", "perpplane").make = [] { return makeFeatureTool("cs.perpplane"); };
    def("cs.plane2e", "Plane Through Two Edges", "SOLID", "CONSTRUCT", "plane2e").make = [] { return makeFeatureTool("cs.plane2e"); };
    def("cs.plane3p", "Plane Through Three Points", "SOLID", "CONSTRUCT", "plane3p").make = [] { return makeFeatureTool("cs.plane3p"); };
    def("cs.planepath", "Plane Along Path", "SOLID", "CONSTRUCT", "planepath").make = [] { return makeFeatureTool("cs.planepath"); };
    toolDefs().back().sepAfter = true;
    def("cs.axiscyl", "Axis Through Cylinder/Cone/Torus", "SOLID", "CONSTRUCT", "axiscyl").make = [] { return makeFeatureTool("cs.axiscyl"); };
    def("cs.axisperp", "Axis Perpendicular To Face", "SOLID", "CONSTRUCT", "axisperp").make = [] { return makeFeatureTool("cs.axisperp"); };
    def("cs.axis2pl", "Axis Through Two Planes", "SOLID", "CONSTRUCT", "axis2pl").make = [] { return makeFeatureTool("cs.axis2pl"); };
    def("cs.axis2p", "Axis Through Two Points", "SOLID", "CONSTRUCT", "axis2p").make = [] { return makeFeatureTool("cs.axis2p"); };
    def("cs.axisedge", "Axis Through Edge", "SOLID", "CONSTRUCT", "axisedge").make = [] { return makeFeatureTool("cs.axisedge"); };
    toolDefs().back().sepAfter = true;
    def("cs.ptvertex", "Point At Vertex", "SOLID", "CONSTRUCT", "ptvertex").make = [] { return makeFeatureTool("cs.ptvertex"); };
    def("cs.pt2e", "Point Through Two Edges", "SOLID", "CONSTRUCT", "pt2e").make = [] { return makeFeatureTool("cs.pt2e"); };
    def("cs.pt3pl", "Point Through Three Planes", "SOLID", "CONSTRUCT", "pt3pl").make = [] { return makeFeatureTool("cs.pt3pl"); };
    def("cs.ptcenter", "Point At Center Of Circle/Sphere/Torus", "SOLID", "CONSTRUCT", "ptcenter").make = [] { return makeFeatureTool("cs.ptcenter"); };
    def("cs.ptedgeplane", "Point At Edge And Plane", "SOLID", "CONSTRUCT", "ptedgeplane").make = [] { return makeFeatureTool("cs.ptedgeplane"); };
    def("cs.ptpath", "Point Along Path", "SOLID", "CONSTRUCT", "ptpath").make = [] { return makeFeatureTool("cs.ptpath"); };
    // ================= INSPECT
    def("in.measure", "Measure", "SOLID", "INSPECT", "measure", "I").make = [] { return makeInspectTool("measure"); };
    def("in.section", "Section Analysis", "SOLID", "INSPECT", "section").make = [] { return makeInspectTool("section"); };
    def("in.interference", "Interference", "SOLID", "INSPECT", "interference").make = [] { return makeInspectTool("interference"); };
    def("in.make", "Production Check", "SOLID", "INSPECT", "makecheck").action = [](App& a) { a.showMake = true; };
    def("in.com", "Center of Mass", "SOLID", "INSPECT", "com").make = [] { return makeInspectTool("com"); };
    toolDefs().back().sepAfter = true;
    def("in.comb", "Curvature Comb Analysis", "SOLID", "INSPECT", "comb").make = [] { return makeInspectTool("comb"); };
    def("in.curvmap", "Curvature Map Analysis", "SOLID", "INSPECT", "curvmap").action = [](App& a) { a.tab().analysis = a.tab().analysis == 2 ? 0 : 2; a.requestRedraw(); };
    def("in.draft", "Draft Analysis", "SOLID", "INSPECT", "draftan").make = [] { return makeInspectTool("draft"); };
    toolDefs().back().sepAfter = true;
    def("in.iso", "Isocurve Analysis", "SOLID", "INSPECT", "isocurve").make = [] { return makeInspectTool("iso"); };
    def("in.zebra", "Zebra Analysis", "SOLID", "INSPECT", "zebra").action = [](App& a) { a.tab().analysis = a.tab().analysis == 1 ? 0 : 1; a.requestRedraw(); };
    // ================= SELECT
    // ================= INSERT
    { auto& d = def("ins.mcmaster", "Insert McMaster-Carr Component", "SOLID", "INSERT", "mcmaster");
      d.tip = "Opens McMaster-Carr. Pick a part, choose 3-D STEP under CAD and press Download: the part is inserted here and kept in the LIBRARY.";
      d.action = [](App& a) { mcm::open(a); }; }
    { auto& d = def("ins.library", "Library", "SOLID", "INSERT", "library");
      d.tip = "Parts kept in Documents\\4D CASE\\library (McMaster-Carr downloads and your own STEP / IGES files).";
      d.action = [](App& a) { a.showLibrary = !a.showLibrary; }; }
    def("sel.window", "Window Selection", "SOLID", "SELECT", "selwindow", "1").action = [](App& a) { a.selectionMode = "window"; };
    def("sel.freeform", "Freeform Selection", "SOLID", "SELECT", "selfree", "2").action = [](App& a) { a.selectionMode = "freeform"; };

    // ================= SURFACE / CREATE
    def("su.sketch", "Create Sketch", "SURFACE", "CREATE", "sketch").make = [] { return makeSketchCreate(); };
    def("su.form", "Create Form", "SURFACE", "CREATE", "form").action = [](App& a) { a.beginForm(-1); };
    def("su.derive", "Derive", "SURFACE", "CREATE", "derive").action = [](App& a) { deriveFromOtherTab(a); };
    toolDefs().back().sepAfter = true;
    def("su.extrude", "Extrude", "SURFACE", "CREATE", "extrude").make = [] { return makeFeatureTool("su.extrude"); };
    def("su.revolve", "Revolve", "SURFACE", "CREATE", "revolve").make = [] { return makeFeatureTool("su.revolve"); };
    def("su.sweep", "Sweep", "SURFACE", "CREATE", "sweep").make = [] { return makeFeatureTool("su.sweep"); };
    def("su.loft", "Loft", "SURFACE", "CREATE", "loft").make = [] { return makeFeatureTool("su.loft"); };
    def("su.patch", "Patch", "SURFACE", "CREATE", "patch").make = [] { return makeFeatureTool("patch"); };
    def("su.ruled", "Ruled", "SURFACE", "CREATE", "ruled").make = [] { return makeFeatureTool("ruled"); };
    def("su.offset", "Offset", "SURFACE", "CREATE", "soffset").make = [] { return makeFeatureTool("soffset"); };
    toolDefs().back().sepAfter = true;
    def("su.pattern", "Pattern", "SURFACE", "CREATE", "spattern").make = [] { return makeFeatureTool("pattern"); };
    def("su.mirror", "Mirror", "SURFACE", "CREATE", "somirror").make = [] { return makeFeatureTool("mirror"); };
    toolDefs().back().sepAfter = true;
    def("su.thicken", "Thicken", "SURFACE", "CREATE", "thicken").make = [] { return makeFeatureTool("thicken"); };
    def("su.boundaryfill", "Boundary Fill", "SURFACE", "CREATE", "boundaryfill").make = [] { return makeFeatureTool("boundaryfill"); };
    // ================= SURFACE / MODIFY
    def("su.presspull", "Press Pull", "SURFACE", "MODIFY", "presspull").make = [] { return makeFeatureTool("presspull"); };
    def("su.fillet", "Fillet", "SURFACE", "MODIFY", "fillet").make = [] { return makeFeatureTool("fillet"); };
    def("su.chamfer", "Chamfer", "SURFACE", "MODIFY", "chamfer").make = [] { return makeFeatureTool("chamfer"); };
    toolDefs().back().sepAfter = true;
    def("su.trim", "Trim", "SURFACE", "MODIFY", "strim").make = [] { return makeFeatureTool("trim"); };
    def("su.untrim", "Untrim", "SURFACE", "MODIFY", "untrim").make = [] { return makeFeatureTool("untrim"); };
    def("su.extend", "Extend", "SURFACE", "MODIFY", "sextend").make = [] { return makeFeatureTool("extend"); };
    def("su.stitch", "Stitch", "SURFACE", "MODIFY", "stitch").make = [] { return makeFeatureTool("stitch"); };
    def("su.unstitch", "Unstitch", "SURFACE", "MODIFY", "unstitch").make = [] { return makeFeatureTool("unstitch"); };
    def("su.reverse", "Reverse Normal", "SURFACE", "MODIFY", "reverse").make = [] { return makeFeatureTool("reverse"); };
    toolDefs().back().sepAfter = true;
    def("su.scale", "Scale", "SURFACE", "MODIFY", "scale").make = [] { return makeFeatureTool("scale"); };
    def("su.splitface", "Split Face", "SURFACE", "MODIFY", "splitface").make = [] { return makeFeatureTool("splitface"); };
    def("su.splitbody", "Split Body", "SURFACE", "MODIFY", "splitbody").make = [] { return makeFeatureTool("splitbody"); };

    // ================= FORM
    def("fo.sketch", "Create Sketch", "FORM", "CREATE", "sketch").make = [] { return makeSketchCreate(); };
    toolDefs().back().sepAfter = true;
    def("fo.box", "Box", "FORM", "CREATE", "fbox").make = [] { return makeFormTool("box"); };
    def("fo.plane", "Plane", "FORM", "CREATE", "fplane").make = [] { return makeFormTool("plane"); };
    def("fo.cylinder", "Cylinder", "FORM", "CREATE", "fcyl").make = [] { return makeFormTool("cylinder"); };
    def("fo.sphere", "Sphere", "FORM", "CREATE", "fsphere").make = [] { return makeFormTool("sphere"); };
    toolDefs().back().sepAfter = true;
    def("fo.pipe", "Pipe", "FORM", "CREATE", "fpipe").make = [] { return makeFormTool("pipe"); };
    def("fo.face", "Face", "FORM", "CREATE", "fface").make = [] { return makeFormTool("face"); };
    toolDefs().back().sepAfter = true;
    def("fo.extrude", "Extrude", "FORM", "CREATE", "extrude").make = [] { return makeFormTool("extrude"); };
    def("fo.revolve", "Revolve", "FORM", "CREATE", "revolve").make = [] { return makeFormTool("revolve"); };
    def("fo.sweep", "Sweep", "FORM", "CREATE", "sweep").make = [] { return makeFormTool("sweep"); };
    def("fo.loft", "Loft", "FORM", "CREATE", "loft").make = [] { return makeFormTool("loft"); };
    def("fo.edit", "Edit Form", "FORM", "MODIFY", "fedit").make = [] { return makeFormTool("edit"); };
    def("fo.pencil", "Pencil", "FORM", "MODIFY", "fpencil").make = [] { return makeFormTool("pencil"); };
    def("fo.editcurve", "Edit By Curve", "FORM", "MODIFY", "feditcurve").make = [] { return makeFormTool("editcurve"); };
    toolDefs().back().implemented = false;
    def("fo.insertedge", "Insert Edge", "FORM", "MODIFY", "finsertedge").make = [] { return makeFormTool("insertedge"); };
    def("fo.subdivide", "Subdivide", "FORM", "MODIFY", "fsubdivide").make = [] { return makeFormTool("subdivide"); };
    def("fo.insertpoint", "Insert Point", "FORM", "MODIFY", "finsertpoint").make = [] { return makeFormTool("insertpoint"); };
    def("fo.mergeedge", "Merge Edge", "FORM", "MODIFY", "fmergeedge").make = [] { return makeFormTool("mergeedge"); };
    toolDefs().back().implemented = false;
    def("fo.bridge", "Bridge", "FORM", "MODIFY", "fbridge").make = [] { return makeFormTool("bridge"); };
    def("fo.fillhole", "Fill Hole", "FORM", "MODIFY", "ffillhole").make = [] { return makeFormTool("fillhole"); };
    toolDefs().back().sepAfter = true;
    def("fo.weld", "Weld Vertices", "FORM", "MODIFY", "fweld").make = [] { return makeFormTool("weld"); };
    def("fo.unweld", "UnWeld Edges", "FORM", "MODIFY", "funweld").make = [] { return makeFormTool("unweld"); };
    toolDefs().back().implemented = false;
    def("fo.crease", "Crease", "FORM", "MODIFY", "fcrease").make = [] { return makeFormTool("crease"); };
    def("fo.uncrease", "UnCrease", "FORM", "MODIFY", "funcrease").make = [] { return makeFormTool("uncrease"); };
    def("fo.bevel", "Bevel Edge", "FORM", "MODIFY", "fbevel").make = [] { return makeFormTool("bevel"); };
    def("fo.slide", "Slide Edge", "FORM", "MODIFY", "fslide").make = [] { return makeFormTool("slide"); };
    toolDefs().back().implemented = false;
    toolDefs().back().sepAfter = true;
    def("fo.thicken", "Thicken", "FORM", "MODIFY", "thicken").make = [] { return makeFormTool("thicken"); };
    def("fo.mirrori", "Mirror - Internal", "FORM", "SYMMETRY", "fmirrori").make = [] { return makeFormTool("mirrori"); };
    def("fo.circi", "Circular - Internal", "FORM", "SYMMETRY", "fcirci").make = [] { return makeFormTool("circi"); };
    def("fo.mirrord", "Mirror - Duplicate", "FORM", "SYMMETRY", "fmirrord").make = [] { return makeFormTool("mirrord"); };
    def("fo.circd", "Circular - Duplicate", "FORM", "SYMMETRY", "fcircd").make = [] { return makeFormTool("circd"); };
    def("fo.clearsym", "Clear Symmetry", "FORM", "SYMMETRY", "fclearsym").make = [] { return makeFormTool("clearsym"); };
    def("fo.finish", "Finish Form", "FORM", "UTILITIES", "finish").action = [](App& a) { a.finishForm(true); };
    def("fo.convert", "Convert to Body", "FORM", "UTILITIES", "fconvert").action = [](App& a) { formConvert(a); };
    def("fo.classa", "Convert Class-A (G3)", "FORM", "UTILITIES", "fconvert").action = [](App& a) { formConvert(a, true); };

    for (auto& d : toolDefs()) if (d.tip.empty()) d.tip = d.label + (d.key.empty() ? "" : "  (" + d.key + ")");
}

// ================================================================ widgets
namespace W {
// type-ahead state: characters typed with no field active wait for the panel's first number field, which takes focus
// and starts with them (the old value is replaced, like a selected field)
static std::string g_typed;          // waiting characters
static bool g_firstSeen = false;     // the first number field of this frame's panel has been drawn
static ImGuiID g_typeTarget = 0;     // field being focused; characters keep collecting until it is active
void typeAhead(char c) { if (g_typed.size() < 60) g_typed += c; }
void panelBegin() { g_firstSeen = false; }
void panelEnd() { if (!g_firstSeen) { g_typed.clear(); g_typeTarget = 0; } }   // the panel has no number field

static int caretEndCb(ImGuiInputTextCallbackData* d) {
    if (d->EventFlag == ImGuiInputTextFlags_CallbackAlways && d->UserData) {
        bool* once = (bool*)d->UserData;
        if (*once) { d->CursorPos = d->SelectionStart = d->SelectionEnd = d->BufTextLen; *once = false; }
    }
    return 0;
}

static bool exprField(const char* label, json& p, const char* key, double def, ExprKind kind) {
    ImGui::PushID(key);
    bool first = !g_firstSeen; g_firstSeen = true;
    static std::map<std::string, std::string> bufs;
    std::string id = std::string(label) + key;
    auto it = p.find(key);
    std::string shown;
    if (it != p.end() && it->is_string()) shown = it->get<std::string>();
    else {
        double v = it != p.end() && it->is_number() ? it->get<double>() : def;
        shown = kind == ExprKind::Length ? fmtLen(v, true) : kind == ExprKind::Angle ? strf("%g deg", v) : strf("%g", v);
    }
    char buf[96]; snprintf(buf, sizeof buf, "%s", shown.c_str());
    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(label); ImGui::SameLine(ImGui::GetWindowWidth() * 0.42f);
    ImGui::SetNextItemWidth(-1);
    bool changed = false;
    ImGuiID fid = ImGui::GetID("##v");
    static bool caretOnce = false;
    if (first && (!g_typed.empty() || g_typeTarget == fid)) {
        // typed with no field active: this field takes focus and starts with those characters
        ImGuiIO& io = ImGui::GetIO();
        for (ImWchar ch : io.InputQueueCharacters) if (ch >= 32 && ch < 127 && g_typed.size() < 60) g_typed += (char)ch;
        io.InputQueueCharacters.resize(0);
        if (!g_typed.empty()) snprintf(buf, sizeof buf, "%s", g_typed.c_str());
        if (g_typeTarget != fid) { g_typeTarget = fid; ImGui::SetKeyboardFocusHere(); }
        caretOnce = true;
    }
    bool entered = ImGui::InputText("##v", buf, sizeof buf, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_CallbackAlways, caretEndCb, &caretOnce);
    ui::uiMark(std::string("field:") + label);
    if (g_typeTarget == fid && ImGui::IsItemActive()) { g_typeTarget = 0; g_typed.clear(); }
    if (entered || ImGui::IsItemDeactivatedAfterEdit()) {
        double v; std::string err;
        if (Expr::eval(buf, kind, v, &err)) {
            bool named = false; for (char c : std::string(buf)) if (isalpha((unsigned char)c) && !strchr("mcinftdegra ", c)) named = true;
            if (named) p[key] = std::string(buf); else p[key] = v;
            changed = true;
        } else Log::warn("%s: %s", label, err.c_str());
    }
    // drag on the label area to scrub the value (mouse direct manipulation)
    ImGui::PopID();
    return changed;
}
bool length(const char* l, json& p, const char* k, double d) { return exprField(l, p, k, d, ExprKind::Length); }
bool angle(const char* l, json& p, const char* k, double d) { return exprField(l, p, k, d, ExprKind::Angle); }
bool number(const char* l, json& p, const char* k, double d) { return exprField(l, p, k, d, ExprKind::Scalar); }
bool check(const char* l, json& p, const char* k, bool d) { bool v = jget(p, k, d); bool ch = ImGui::Checkbox(l, &v); ui::uiMark(std::string("check:") + l); if (ch) { p[k] = v; return true; } return false; }
bool combo(const char* l, json& p, const char* k, const std::vector<std::pair<std::string, std::string>>& items) {
    std::string cur = jget(p, k, items.empty() ? std::string() : items[0].first);
    std::string curLabel = cur; for (auto& it : items) if (it.first == cur) curLabel = it.second;
    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(l); ImGui::SameLine(ImGui::GetWindowWidth() * 0.42f);
    ImGui::SetNextItemWidth(-1);
    bool ch = false;
    bool openc = ImGui::BeginCombo((std::string("##") + k).c_str(), curLabel.c_str());
    ui::uiMark(std::string("field:") + l);
    ui::uiMarkRect(std::string("value:") + l + ":" + cur, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());   // scripts can check the choice
    if (openc) {
        for (auto& it : items) { if (ImGui::Selectable(it.second.c_str(), it.first == cur)) { p[k] = it.first; ch = true; } ui::uiMark(std::string("option:") + l + ":" + it.first); }
        ImGui::EndCombo();
    }
    return ch;
}
bool selButton(const char* label, int count, bool active) {
    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(label); ImGui::SameLine(ImGui::GetWindowWidth() * 0.42f);
    std::string t = count ? strf("%d selected", count) : "Select";
    if (active) { ImGui::PushStyleColor(ImGuiCol_Button, ui::colv("accent", 0.45f)); }
    bool r = ImGui::Button((t + "##" + label).c_str(), ImVec2(-1, 0));
    ui::uiMark(std::string("sel:") + label);
    if (active) ImGui::PopStyleColor();
    return r;
}
void hint(const char* t) { ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)); ImGui::TextWrapped("%s", t); ImGui::PopStyleColor(); }
} // namespace W

} // namespace c4d
