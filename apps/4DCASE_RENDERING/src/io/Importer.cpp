#include <windows.h>      // first: Open CASCADE switches off parts of it
#include "io/Importer.h"

#include <STEPCAFControl_Reader.hxx>
#include <IGESCAFControl_Reader.hxx>
#include <RWGltf_CafReader.hxx>
#include <RWObj_CafReader.hxx>
#include <RWStl.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <BRepBndLib.hxx>
#include <Bnd_Box.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepLib_ToolTriangulatedShape.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <Geom_RectangularTrimmedSurface.hxx>
#include <ShapeAnalysis_FreeBounds.hxx>
#include <ShapeBuild_ReShape.hxx>
#include <ShapeFix_Edge.hxx>
#include <ShapeFix_Face.hxx>
#include <TopAbs.hxx>
#include <TopExp.hxx>
#include <TopTools_HSequenceOfShape.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Wire.hxx>
#include <Poly.hxx>
#include <Poly_Triangulation.hxx>
#include <TDocStd_Document.hxx>
#include <TDataStd_Name.hxx>
#include <XCAFApp_Application.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <XCAFPrs_DocumentExplorer.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TDF_LabelSequence.hxx>
#include <Message.hxx>
#include <Message_ProgressRange.hxx>
#include <Message_ProgressIndicator.hxx>
#include <Interface_Static.hxx>

#include <glm/gtx/component_wise.hpp>
#include <filesystem>
#include "util/Utf8.h"
#include <fstream>
#include <algorithm>
#include <cstring>
#include <unordered_map>

namespace fs = std::filesystem;
namespace cr {

std::string supportedImportFilter() {
    return "STEP / IGES / glTF / OBJ / STL / BREP (*.step;*.stp;*.iges;*.igs;*.gltf;*.glb;*.obj;*.stl;*.brep)";
}

static std::string lower(std::string s) { for (auto& c : s) c = (char)std::tolower((unsigned char)c); return s; }

static std::string codePageName(const std::string& raw) {
    std::vector<UINT> pages{CP_UTF8}; const UINT own = GetACP(); if (own == 932 || own == 936 || own == 949 || own == 950) pages.push_back(own);
    for (UINT p : {950u, 936u, 932u, 1252u}) pages.push_back(p);
    for (UINT p : pages) {
        const int n = MultiByteToWideChar(p, MB_ERR_INVALID_CHARS, raw.data(), (int)raw.size(), nullptr, 0); if (n <= 0) continue;
        std::wstring w(n, 0); MultiByteToWideChar(p, 0, raw.data(), (int)raw.size(), w.data(), n);
        const int m = WideCharToMultiByte(CP_UTF8, 0, w.data(), n, nullptr, 0, nullptr, nullptr); std::string s(m, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), n, s.data(), m, nullptr, nullptr); return s;
    }
    return "Part";
}
static std::string labelName(const TDF_Label& l) {
    Handle(TDataStd_Name) n;
    if (!l.IsNull() && l.FindAttribute(TDataStd_Name::GetID(), n)) {
        // Asian versions of other programs write names in the code page of Windows (Big5, GBK, Shift-JIS): then every "letter" is one byte of it
        const TCollection_ExtendedString& w = n->Get(); bool bytes = true, pair = false; std::string raw;
        for (int i = 1; i <= w.Length() && bytes; i++) { const int c = w.Value(i); bytes = c < 256; raw += (char)(unsigned char)c; if (i > 1 && c >= 128 && w.Value(i - 1) >= 128) pair = true; }
        if (bytes && pair) return codePageName(raw);
        TCollection_AsciiString a(w);
        return a.ToCString();
    }
    return {};
}

// ---- faces that did not mesh (mirrored parts): found by their area and rebuilt
static double meshArea(const TopoDS_Shape& s) {
    double sum = 0;
    for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) {
        TopLoc_Location l;
        Handle(Poly_Triangulation) t = BRep_Tool::Triangulation(TopoDS::Face(ex.Current()), l);
        if (t.IsNull()) continue;
        for (int i = 1; i <= t->NbTriangles(); ++i) {
            int a, b, c; t->Triangle(i).Get(a, b, c);
            sum += 0.5 * gp_Vec(t->Node(a), t->Node(b)).Crossed(gp_Vec(t->Node(a), t->Node(c))).Magnitude();
        }
    }
    return sum;
}
static double exactArea(const TopoDS_Shape& s) { GProp_GProps g; BRepGProp::SurfaceProperties(s, g, 1e-4); return std::abs(g.Mass()); }
static bool meshFits(double mesh, double exact) { return std::abs(mesh - exact) <= 0.25 * exact + 0.02; }   // mm2

// A face around a cylinder, cone or ring whose edge loop runs the wrong way (STEP files of mirrored parts): take the seam and the
// collapsed edges out, join the other edges to loops again and let Open CASCADE set the seam. Null when that does not help.
static TopoDS_Shape rebuildFace(const TopoDS_Face& face, double defl, double ang) {
    const TopoDS_Face f = TopoDS::Face(face.Oriented(TopAbs_FORWARD));
    TopLoc_Location loc;
    Handle(Geom_Surface) surf = BRep_Tool::Surface(f, loc);
    if (surf.IsNull() || !(surf->IsUClosed() || surf->IsVClosed())) return {};
    surf = Handle(Geom_Surface)::DownCast(surf->Copy());        // a new surface: the old parameter curves are not taken over
    if (surf->IsUClosed() && surf->IsVClosed() && surf->IsVPeriodic()) {        // a ring: keep the band of this face, so that one seam is left
        double u0, u1, v0, v1; BRepTools::UVBounds(f, u0, u1, v0, v1);
        const double p = surf->VPeriod(), room = std::min(0.05 * p, 0.45 * (p - (v1 - v0)));
        if (room < 1e-3 * p) return {};
        surf = new Geom_RectangularTrimmedSurface(surf, v0 - room, v1 + room, Standard_False);
    }
    BRep_Builder b;
    TopoDS_Face nf;
    b.MakeFace(nf, surf, loc, BRep_Tool::Tolerance(f));
    Handle(TopTools_HSequenceOfShape) open = new TopTools_HSequenceOfShape, wires;
    int loops = 0;
    for (TopExp_Explorer ex(f, TopAbs_EDGE); ex.More(); ex.Next()) {
        const TopoDS_Edge& e = TopoDS::Edge(ex.Current());
        if (BRep_Tool::Degenerated(e) || BRep_Tool::IsClosed(e, f)) continue;
        if (TopExp::FirstVertex(e).IsSame(TopExp::LastVertex(e))) { TopoDS_Wire w; b.MakeWire(w); b.Add(w, e); w.Closed(true); b.Add(nf, w); ++loops; }
        else open->Append(e);
    }
    if (open->Length()) {
        ShapeAnalysis_FreeBounds::ConnectEdgesToWires(open, 1e-5, Standard_True, wires);
        for (int i = 1; i <= wires->Length(); ++i, ++loops) b.Add(nf, wires->Value(i));
    }
    if (!loops) return {};
    ShapeFix_Edge fe;
    for (TopExp_Explorer x(nf, TopAbs_EDGE); x.More(); x.Next()) fe.FixAddPCurve(TopoDS::Edge(x.Current()), nf, Standard_False, Precision::Confusion());
    Handle(ShapeFix_Face) fix = new ShapeFix_Face(nf);
    fix->SetContext(new ShapeBuild_ReShape);     // without it the repair of a cone tip ends the program
    fix->FixAddNaturalBoundMode() = 0;
    fix->Perform();
    TopoDS_Shape r = fix->Result();
    if (r.IsNull() || r.ShapeType() != TopAbs_FACE) r = fix->Face();
    if (r.IsNull() || !BRepCheck_Analyzer(r).IsValid()) return {};
    BRepMesh_IncrementalMesh mesher(r, defl, Standard_False, ang, Standard_False);
    const double m = meshArea(r);
    return m > 0 && meshFits(m, exactArea(r)) ? r : TopoDS_Shape();
}

struct FaceRepair {
    std::unordered_map<const void*, TopoDS_Shape> rebuilt;      // by the face's shared geometry, without its place in the assembly
    std::unordered_map<const void*, bool> seen;
    int lost = 0;
    void check(const TopoDS_Shape& s, double defl, double ang) {
        for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) {
            TopoDS_Face f = TopoDS::Face(ex.Current().Located(TopLoc_Location()));
            if (!seen.emplace(f.TShape().get(), true).second) continue;
            try {
                TopLoc_Location l;
                Handle(Poly_Triangulation) t = BRep_Tool::Triangulation(f, l);
                const bool empty = t.IsNull() || t->NbTriangles() == 0;
                if (!empty) {                    // only faces that close around themselves go wrong without an error
                    Handle(Geom_Surface) g = BRep_Tool::Surface(f, l);
                    if (g.IsNull() || !(g->IsUClosed() || g->IsVClosed())) continue;
                }
                const double ea = exactArea(f), ma = empty ? 0 : meshArea(f);
                if (empty ? ea < 0.01 : meshFits(ma, ea)) continue;
                TopoDS_Shape r = rebuildFace(f, defl, ang);
                if (getenv("CR_VERBOSE")) fprintf(stderr, "face with area %.3f meshed as %.3f: %s\n", ea, ma, r.IsNull() ? "not repaired" : "repaired");
                if (!r.IsNull()) rebuilt[f.TShape().get()] = r;
                else if (empty) ++lost;
            } catch (Standard_Failure&) {}
        }
    }
};

// Adds every triangulated face of `shape` (already located) to the part.
static void appendShape(const TopoDS_Shape& shape, Part& part, bool keepUV, const FaceRepair& repair) {
    for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next()) {
        TopoDS_Face face = TopoDS::Face(ex.Current());
        if (auto it = repair.rebuilt.find(face.TShape().get()); it != repair.rebuilt.end()) {
            const TopAbs_Orientation o = TopAbs::Compose(it->second.Orientation(), face.Orientation());
            face = TopoDS::Face(it->second.Located(face.Location() * it->second.Location()).Oriented(o));
        }
        TopLoc_Location loc;
        Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, loc);
        if (tri.IsNull() || tri->NbTriangles() == 0) continue;
        if (!tri->HasNormals()) {
            TopLoc_Location sl;
            if (!BRep_Tool::Surface(face, sl).IsNull()) BRepLib_ToolTriangulatedShape::ComputeNormals(face, tri);
            else Poly::ComputeNormals(tri);
        }
        const gp_Trsf tr = loc.Transformation();
        const bool rev = face.Orientation() == TopAbs_REVERSED;
        const uint32_t base = (uint32_t)part.pos.size();
        part.faceTriStart.push_back((uint32_t)(part.idx.size() / 3));
        const int nn = tri->NbNodes();
        const bool uv = keepUV && tri->HasUVNodes();
        for (int i = 1; i <= nn; ++i) {
            gp_Pnt p = tri->Node(i).Transformed(tr);
            part.pos.emplace_back((float)p.X(), (float)p.Y(), (float)p.Z());
            gp_Dir d = tri->HasNormals() ? tri->Normal(i) : gp_Dir(0, 0, 1);
            gp_Vec v(d); v.Transform(tr);
            glm::vec3 n((float)v.X(), (float)v.Y(), (float)v.Z());
            float len = glm::length(n);
            n = len > 1e-12f ? n / len : glm::vec3(0, 0, 1);
            if (rev) n = -n;
            part.nrm.push_back(n);
            if (uv) { gp_Pnt2d t = tri->UVNode(i); part.uv.emplace_back((float)t.X(), (float)t.Y()); }
        }
        const int nt = tri->NbTriangles();
        for (int i = 1; i <= nt; ++i) {
            int a, b, c;
            tri->Triangle(i).Get(a, b, c);
            if (rev) std::swap(b, c);
            part.idx.push_back(base + a - 1); part.idx.push_back(base + b - 1); part.idx.push_back(base + c - 1);
        }
    }
    if (keepUV && part.uv.size() != part.pos.size()) part.uv.clear();
}

namespace {
struct ProgressBridge : public Message_ProgressIndicator {
    ImportProgress* p; float lo, hi;
    ProgressBridge(ImportProgress* pp, float a, float b) : p(pp), lo(a), hi(b) {}
    void Show(const Message_ProgressScope&, const Standard_Boolean) override {
        if (p) p->fraction = lo + (hi - lo) * (float)GetPosition();
    }
    Standard_Boolean UserBreak() override { return p && p->cancel.load(); }
};
}

bool importModel(const std::string& path, const ImportOptions& opt, Model& out, std::string& err, ImportProgress* prog) {
    auto stage = [&](const char* s, float f) { if (prog) { prog->setStage(s); prog->fraction = f; } };
    out = Model{};
    out.sourcePath = path;
    out.name = fs::path(path).stem().string();
    std::string ext = lower(fs::path(path).extension().string());
    if (!fs::exists(cr::u8path(path))) { err = "File not found: " + path; return false; }

    bool isBrep = (ext == ".step" || ext == ".stp" || ext == ".iges" || ext == ".igs" || ext == ".brep");
    bool zUp = true;   // what OCCT hands us
    double unitScale = 1.0;

    try {
        if (ext == ".stl") {
            stage("Reading STL", 0.1f);
            Handle(Poly_Triangulation) tri = RWStl::ReadFile(path.c_str());
            if (tri.IsNull()) { err = "Could not read STL."; return false; }
            Poly::ComputeNormals(tri);
            Part p; p.name = out.name;
            for (int i = 1; i <= tri->NbNodes(); ++i) {
                gp_Pnt q = tri->Node(i); gp_Dir d = tri->Normal(i);
                p.pos.emplace_back((float)q.X(), (float)q.Y(), (float)q.Z());
                p.nrm.emplace_back((float)d.X(), (float)d.Y(), (float)d.Z());
            }
            for (int i = 1; i <= tri->NbTriangles(); ++i) {
                int a, b, c; tri->Triangle(i).Get(a, b, c);
                p.idx.push_back(a - 1); p.idx.push_back(b - 1); p.idx.push_back(c - 1);
            }
            out.parts.push_back(std::move(p));
        } else {
            Handle(XCAFApp_Application) app = XCAFApp_Application::GetApplication();
            Handle(TDocStd_Document) doc;
            app->NewDocument("BinXCAF", doc);
            Handle(ProgressBridge) pb = new ProgressBridge(prog, 0.02f, 0.55f);
            Message_ProgressRange range = pb->Start();

            if (ext == ".step" || ext == ".stp") {
                stage("Reading STEP", 0.02f);
                STEPCAFControl_Reader r;
                r.SetColorMode(true); r.SetNameMode(true); r.SetLayerMode(false);
                if (r.ReadFile(path.c_str()) != IFSelect_RetDone) { err = "STEP reader could not open the file."; return false; }
                {   // Autodesk (Fusion 360, Inventor) and SolidWorks-style exports are usually Y up
                    std::ifstream hf(cr::u8path(path), std::ios::binary);
                    std::string head(4096, '\0'); hf.read(head.data(), head.size());
                    std::string h = lower(head);
                    if (h.find("autodesk translation framework") != std::string::npos || h.find("fusion") != std::string::npos)
                        zUp = false;
                }
                stage("Transferring STEP", 0.2f);
                if (!r.Transfer(doc, range)) { err = "STEP transfer failed."; return false; }
            } else if (ext == ".iges" || ext == ".igs") {
                stage("Reading IGES", 0.02f);
                IGESCAFControl_Reader r;
                r.SetColorMode(true); r.SetNameMode(true);
                if (r.ReadFile(path.c_str()) != IFSelect_RetDone) { err = "IGES reader could not open the file."; return false; }
                stage("Transferring IGES", 0.2f);
                if (!r.Transfer(doc, range)) { err = "IGES transfer failed."; return false; }
            } else if (ext == ".gltf" || ext == ".glb") {
                stage("Reading glTF", 0.05f);
                RWGltf_CafReader r;
                r.SetSystemLengthUnit(1.0);
                r.SetSystemCoordinateSystem(RWMesh_CoordinateSystem_Zup);
                r.SetDocument(doc);
                r.SetParallel(true);
                if (!r.Perform(TCollection_AsciiString(path.c_str()), range)) { err = "glTF reader failed."; return false; }
            } else if (ext == ".obj") {
                stage("Reading OBJ", 0.05f);
                RWObj_CafReader r;
                r.SetSystemLengthUnit(1.0);
                r.SetDocument(doc);
                if (!r.Perform(TCollection_AsciiString(path.c_str()), range)) { err = "OBJ reader failed."; return false; }
                zUp = false; // OBJ is usually Y up
            } else if (ext == ".brep") {
                stage("Reading BREP", 0.05f);
                TopoDS_Shape s; BRep_Builder bb;
                if (!BRepTools::Read(s, path.c_str(), bb)) { err = "BREP read failed."; return false; }
                Handle(XCAFDoc_ShapeTool) st = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
                TDF_Label l = st->AddShape(s, false);
                TDataStd_Name::Set(l, TCollection_ExtendedString(out.name.c_str()));
            } else {
                err = "Unsupported file type: " + ext;
                return false;
            }
            if (prog && prog->cancel) { err = "Cancelled."; return false; }

            Handle(XCAFDoc_ShapeTool) st = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
            TDF_LabelSequence free;
            st->GetFreeShapes(free);
            if (free.IsEmpty()) { err = "The file holds no shapes."; return false; }

            FaceRepair repair;
            if (isBrep) {
                Bnd_Box box;
                for (int i = 1; i <= free.Length(); ++i) BRepBndLib::Add(XCAFDoc_ShapeTool::GetShape(free(i)), box);
                double diag = box.IsVoid() ? 1000.0 : std::sqrt(box.SquareExtent());
                double rel = opt.quality == 0 ? 0.0012 : (opt.quality == 1 ? 0.00035 : 0.00012);
                double ang = opt.quality == 0 ? 0.5 : (opt.quality == 1 ? 0.25 : 0.12);
                stage("Tessellating surfaces", 0.6f);
                for (int i = 1; i <= free.Length(); ++i) {
                    TopoDS_Shape s = XCAFDoc_ShapeTool::GetShape(free(i));
                    BRepMesh_IncrementalMesh mesher(s, diag * rel, Standard_False, ang, Standard_True);
                    repair.check(s, diag * rel, ang);
                    if (prog) prog->fraction = 0.6f + 0.25f * (float)i / free.Length();
                    if (prog && prog->cancel) { err = "Cancelled."; return false; }
                }
            }

            stage("Collecting parts", 0.86f);
            XCAFPrs_DocumentExplorer expl(doc, XCAFPrs_DocumentExplorerFlags_OnlyLeafNodes);
            int unnamed = 0;
            for (; expl.More(); expl.Next()) {
                const XCAFPrs_DocumentNode& node = expl.Current();
                TopoDS_Shape shape = XCAFDoc_ShapeTool::GetShape(node.RefLabel);
                if (shape.IsNull()) continue;
                shape = shape.Located(node.Location);
                Part p;
                p.name = labelName(node.Label);
                std::string refName = labelName(node.RefLabel);
                if (p.name.empty() || p.name.rfind("=>", 0) == 0 || p.name.find("NAUO") != std::string::npos) p.name = refName;
                if (p.name.empty()) p.name = "Part " + std::to_string(++unnamed);
                std::string grp;
                for (int d = 0; d < expl.CurrentDepth(); ++d) {
                    std::string n = labelName(expl.Current(d).RefLabel);
                    if (!n.empty()) grp += (grp.empty() ? "" : "/") + n;
                }
                p.group = grp;
                if (node.Style.IsSetColorSurf()) {
                    Quantity_Color c = node.Style.GetColorSurf();
                    p.importColor = glm::vec3((float)c.Red(), (float)c.Green(), (float)c.Blue()); // linear RGB
                }
                // a part made of several solids becomes one part per solid (e.g. fairing + screen)
                TopoDS_Shape def = XCAFDoc_ShapeTool::GetShape(node.RefLabel);
                std::vector<TopoDS_Shape> solids;
                for (TopExp_Explorer ex(def, TopAbs_SOLID); ex.More(); ex.Next()) solids.push_back(ex.Current());
                if (solids.size() > 1) {
                    int k = 0;
                    for (auto& so : solids) {
                        Part q = p;
                        TDF_Label sub;
                        std::string sn;
                        if (st->FindSubShape(node.RefLabel, so, sub)) sn = labelName(sub);
                        ++k;
                        q.name = p.name + " / " + (sn.empty() ? "Body" + std::to_string(k) : sn);
                        if (sn == "Body1" || sn.empty()) q.name = p.name + " / Body" + std::to_string(k);
                        appendShape(so.Located(node.Location * def.Location().Inverted() * so.Location()), q, !isBrep, repair);
                        if (!q.idx.empty()) out.parts.push_back(std::move(q));
                    }
                } else {
                    appendShape(shape, p, !isBrep, repair);
                    if (!p.idx.empty()) out.parts.push_back(std::move(p));
                }
            }
            if (!repair.rebuilt.empty()) out.importNotes.push_back(std::to_string(repair.rebuilt.size()) + " face(s) of the file had an edge running the wrong way (mirrored parts) and were rebuilt");
            if (repair.lost) out.importNotes.push_back("Warning: " + std::to_string(repair.lost) + " face(s) of the file could not be meshed and are missing. Repair the part or export it again.");
            app->Close(doc);
        }
    } catch (Standard_Failure& f) {
        err = std::string("Open CASCADE error: ") + (f.GetMessageString() ? f.GetMessageString() : "?");
        return false;
    } catch (std::exception& e) {
        err = e.what();
        return false;
    }
    if (out.parts.empty()) { err = "No triangles were produced (the file has no surfaces?)."; return false; }

    {
        std::string rep;
        removeDuplicateFaces(out, &rep);
        removeOverlappingTriangles(out, &rep);
        if (getenv("CR_VERBOSE") && !rep.empty()) fputs(rep.c_str(), stderr);
    }
    // ---- faceted bodies (mesh-converted CAD, STL): weld and smooth with a crease angle
    for (auto& p : out.parts) {
        p.computeBounds();
        size_t df = 0;
        size_t dt = removeDuplicateTriangles(p);
        if (getenv("CR_VERBOSE") && (df || dt)) fprintf(stderr, "%s: removed %zu duplicate faces, %zu triangles\n", p.name.c_str(), df, dt);
        // OBJ meshes (CAD / CFD exports) too: OCCT averages their normals straight across sharp edges, which shades
        // a wheel-arch rim or a panel cut as a saw-tooth band
        bool faceted = ext == ".stl" || ext == ".obj" || (isBrep && p.faceTriStart.size() * 10 > p.triCount() * 3 && p.triCount() > 200);
        if (faceted) { p.computeBounds(); smoothNormals(p, 35.f); }
    }

    // ---- units and axes
    stage("Placing in the studio", 0.92f);
    glm::vec3 bmin(1e30f), bmax(-1e30f);
    for (auto& p : out.parts) for (auto& v : p.pos) { bmin = glm::min(bmin, v); bmax = glm::max(bmax, v); }
    float size = glm::compMax(bmax - bmin);
    switch (opt.units) {
        case 1: unitScale = 0.001; break;
        case 2: unitScale = 0.01; break;
        case 3: unitScale = 1.0; break;
        case 4: unitScale = 0.0254; break;
        default:
            // STEP / IGES come in millimetres from Open CASCADE; meshes: guess from the size (a vehicle is 0.3 .. 30 m)
            if (isBrep) unitScale = 0.001;
            else if (size > 300.f) unitScale = 0.001;
            else if (size > 40.f) unitScale = 0.01;
            else unitScale = 1.0;
    }
    if (opt.upAxis == 1) zUp = true; else if (opt.upAxis == 2) zUp = false;
    const float s = (float)unitScale;
    for (auto& p : out.parts) {
        for (auto& v : p.pos) { v *= s; if (zUp) v = glm::vec3(v.x, v.z, -v.y); }
        if (zUp) for (auto& n : p.nrm) n = glm::vec3(n.x, n.z, -n.y);
        p.computeBounds();
    }
    out.computeBounds();
    glm::vec3 shift(0);
    if (opt.centre) { shift.x = -(out.bmin.x + out.bmax.x) * 0.5f; shift.z = -(out.bmin.z + out.bmax.z) * 0.5f; }
    if (opt.placeOnFloor) shift.y = -out.bmin.y;
    if (shift != glm::vec3(0)) {
        for (auto& p : out.parts) { for (auto& v : p.pos) v += shift; p.computeBounds(); }
        out.computeBounds();
    }
    for (auto& p : out.parts) p.name = cleanPartName(p.name);
    stage("Done", 1.f);
    return true;
}

// ------------------------------------------------------------------ mesh cache
static const uint32_t kMagic = 0x4D524333; // "3CRM"
template <class T> static void wr(std::ofstream& f, const T& v) { f.write((const char*)&v, sizeof(T)); }
template <class T> static void rd(std::ifstream& f, T& v) { f.read((char*)&v, sizeof(T)); }
static void wrs(std::ofstream& f, const std::string& s) { uint32_t n = (uint32_t)s.size(); wr(f, n); f.write(s.data(), n); }
static void rds(std::ifstream& f, std::string& s) { uint32_t n = 0; rd(f, n); if (n > (1u << 20)) n = 0; s.resize(n); f.read(s.data(), n); }
template <class T> static void wrv(std::ofstream& f, const std::vector<T>& v) { uint32_t n = (uint32_t)v.size(); wr(f, n); f.write((const char*)v.data(), sizeof(T) * n); }
template <class T> static bool rdv(std::ifstream& f, std::vector<T>& v) { uint32_t n = 0; rd(f, n); if (n > (1u << 28)) return false; v.resize(n); f.read((char*)v.data(), sizeof(T) * n); return (bool)f; }

bool saveMeshCache(const std::string& path, const Model& m) {
    std::ofstream f(cr::u8path(path), std::ios::binary);
    if (!f) return false;
    wr(f, kMagic); wr(f, (uint32_t)1);
    wrs(f, m.name); wrs(f, m.sourcePath);
    wr(f, (uint32_t)m.parts.size());
    for (auto& p : m.parts) {
        wrs(f, p.name); wrs(f, p.group); wr(f, p.importColor);
        wrv(f, p.pos); wrv(f, p.nrm); wrv(f, p.uv); wrv(f, p.idx);
    }
    return (bool)f;
}

bool loadMeshCache(const std::string& path, Model& m) {
    std::ifstream f(cr::u8path(path), std::ios::binary);
    if (!f) return false;
    uint32_t magic = 0, ver = 0, n = 0;
    rd(f, magic); rd(f, ver);
    if (magic != kMagic || ver != 1) return false;
    m = Model{};
    rds(f, m.name); rds(f, m.sourcePath);
    rd(f, n);
    if (n > 100000) return false;
    m.parts.resize(n);
    for (auto& p : m.parts) {
        rds(f, p.name); rds(f, p.group); rd(f, p.importColor);
        if (!rdv(f, p.pos) || !rdv(f, p.nrm) || !rdv(f, p.uv) || !rdv(f, p.idx)) return false;
        for (auto i : p.idx) if (i >= p.pos.size()) return false;
        p.computeBounds();
    }
    m.computeBounds();
    return true;
}

} // namespace cr
