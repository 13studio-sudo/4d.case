#ifdef _WIN32
#include <windows.h>
#endif
#include "io/IO.h"
#include "io/SceneIO.h"
#include "io/Parasolid.h"
#include "kernel/Features.h"
#include "kernel/Mesher.h"
#include "core/Util.h"
#include "core/Log.h"
#include "core/Paths.h"
#include "core/Settings.h"
#include "core/Work.h"
#include "core/Crash.h"
#include <unordered_set>
#include <Message_ProgressIndicator.hxx>
#include <Message_ProgressScope.hxx>
#include <cmath>
#include <map>
#include <sstream>
#include <STEPControl_Reader.hxx>
#include <STEPControl_Writer.hxx>
#include <IGESControl_Reader.hxx>
#include <IGESCAFControl_Reader.hxx>
#include <IGESControl_Writer.hxx>
#include <IGESControl_Controller.hxx>
#include <Interface_Static.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <TopExp_Explorer.hxx>
#include <TopExp.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <ShapeFix_Shape.hxx>
#include <STEPCAFControl_Reader.hxx>
#include <STEPCAFControl_Writer.hxx>
#include <XCAFApp_Application.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <TDocStd_Document.hxx>
#include <TDataStd_Name.hxx>
#include <TDF_LabelSequence.hxx>
#include <TCollection_AsciiString.hxx>
#include <TopoDS_Iterator.hxx>
#include <functional>

namespace c4d {
namespace io {

std::string importFilter() {
    return "All supported|*.step;*.stp;*.iges;*.igs;*.x_t;*.xmt_txt;*.brep;*.obj;*.stl;*.fbx;*.blend;*.dxf;*.dwg|"
           "STEP|*.step;*.stp|IGES|*.iges;*.igs|Parasolid|*.x_t;*.xmt_txt|OBJ|*.obj|STL|*.stl|FBX|*.fbx|Blender|*.blend|DXF / DWG (2D)|*.dxf;*.dwg|BREP|*.brep|All files|*.*";
}
std::string shapeToBlob(const TopoDS_Shape& s) {
    std::ostringstream os; BRepTools::Write(s, os); return os.str();
}

static std::string labelName(const TDF_Label& l) {
    Handle(TDataStd_Name) n;
    if (l.IsNull() || !l.FindAttribute(TDataStd_Name::GetID(), n)) return std::string();
    // Asian versions of other programs write names in the code page of Windows (Big5, GBK, Shift-JIS), not as the standard says: then
    // every "letter" is one byte of it. Two such bytes in a row are such text, one alone is a letter with an accent.
    const TCollection_ExtendedString& w = n->Get(); bool bytes = true, pair = false; std::string s;
    for (int i = 1; i <= w.Length() && bytes; i++) { const int c = w.Value(i); bytes = c < 256; if (i > 1 && c >= 128 && w.Value(i - 1) >= 128) pair = true; }
    if (bytes && pair) { for (int i = 1; i <= w.Length(); i++) s += (char)(unsigned char)w.Value(i); s = xtText(s); }
    else { std::vector<char> b(w.LengthOfCString() + 1, 0); Standard_PCharacter q = b.data(); w.ToUTF8CString(q); s = b.data(); }
    // names a STEP writer makes up for itself are no names
    if (s.rfind("=>", 0) == 0 || s.find("NAUO") != std::string::npos || s == "SOLID" || s == "SHELL") return std::string();
    return s;
}

// tells the window how far the kernel is (its own count, mapped to a part of the whole job) and stops it on Cancel
struct StepWatch : Message_ProgressIndicator {
    std::string stage; float from, to;
    StepWatch(const std::string& s, float a, float b) : stage(s), from(a), to(b) {}
    Standard_Boolean UserBreak() override { return work::stopped(); }
    void Show(const Message_ProgressScope&, const Standard_Boolean) override { work::step(stage, from + (to - from) * (float)GetPosition()); }
};

// The parts of a large file are checked in several threads. Parts that share a face, edge or corner with another one wait for a single
// pass: the repair may write into them.
static void fixParts(std::vector<TopoDS_Shape>& v, const std::vector<std::string>& names) {
    auto fix = [&](size_t i) { work::Item line("Checking " + names[i]); TopoDS_Shape in = v[i]; try { ShapeFix_Shape fx(in); fx.Perform(); v[i] = fx.Shape(); } catch (const Standard_Failure&) { v[i] = in; line.fail("used as it is in the file"); } };
    std::unordered_set<const void*> taken; std::vector<size_t> own, rest;
    for (size_t i = 0; i < v.size(); i++) {
        TopTools_IndexedMapOfShape m; TopExp::MapShapes(v[i], m); bool free = true;
        for (int k = 1; k <= m.Extent() && free; k++) free = !taken.count(m(k).TShape().get());
        for (int k = 1; k <= m.Extent(); k++) taken.insert(m(k).TShape().get());
        (free ? own : rest).push_back(i);
    }
    // a part whose pieces a later part uses again must not run beside it either: the later one waits, and starts when all others are done
    if (own.size() < 12) { for (size_t i = 0; i < v.size() && !work::stopped(); i++) { work::step(strf("Checking part %d of %d", (int)i + 1, (int)v.size()), 0.50f + 0.08f * i / v.size()); fix(i); } return; }
    work::many(own.size(), [&](size_t k) { fix(own[k]); }, "Checking part", 0.50f, 0.58f);
    for (size_t i : rest) { if (work::stopped()) return; fix(i); }
}

static double fileMB(const std::string& p) { std::error_code ec; auto n = fs::file_size(P(p), ec); return ec ? 0 : n / 1048576.0; }

// the parts of a document read with names: shape in its place, and name
static std::vector<std::pair<TopoDS_Shape, std::string>> documentParts(const Handle(TDocStd_Document)& doc, const std::function<bool(const TopoDS_Shape&)>& wanted = nullptr) {
    Handle(XCAFDoc_ShapeTool) st = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
    TDF_LabelSequence roots; st->GetFreeShapes(roots);
    std::vector<std::pair<TopoDS_Shape, std::string>> parts;
    std::function<void(const TDF_Label&, const TopLoc_Location&, const std::string&)> walk =
        [&](const TDF_Label& l, const TopLoc_Location& loc, const std::string& given) {
            if (st->IsAssembly(l)) {
                TDF_LabelSequence comps; st->GetComponents(l, comps);
                for (int i = 1; i <= comps.Length(); i++) {
                    TDF_Label ref; if (!st->GetReferredShape(comps(i), ref)) continue;
                    std::string n = labelName(ref); if (n.empty()) n = labelName(comps(i));
                    walk(ref, loc * st->GetLocation(comps(i)), n);
                }
                return;
            }
            TopoDS_Shape s = st->GetShape(l); if (s.IsNull()) return;
            if (!loc.IsIdentity()) s = s.Moved(loc);
            std::string n = given.empty() ? labelName(l) : given;
            parts.push_back({s, n});
        };
    for (int i = 1; i <= roots.Length(); i++) if (!wanted || wanted(st->GetShape(roots(i)))) walk(roots(i), TopLoc_Location(), labelName(roots(i)));
    return parts;
}

// STEP with its product structure (names of the parts): one compound whose top-level pieces are the parts, so one
// import feature gives one body per part, named as in the file. Plain reader as a fallback.
static bool importStep(const std::string& path, ImportResult& r) {
    try {
        Handle(TDocStd_Document) doc;
        XCAFApp_Application::GetApplication()->NewDocument("MDTV-XCAF", doc);
        STEPCAFControl_Reader rd; rd.SetNameMode(true); rd.SetColorMode(false); rd.SetLayerMode(false);
        double t0 = nowSec(); work::step("Reading the file", 0.f); bool read = false;
        { work::Item line(strf("Reading the file, %.1f MB", fileMB(path))); read = rd.ReadFile(path.c_str()) == IFSelect_RetDone; if (!read) line.fail("not a readable STEP file"); }
        const double t1 = nowSec();
        if (work::stopped()) { r.error = "canceled"; return false; }
        Handle(StepWatch) watch = new StepWatch("Building the shapes", 0.15f, 0.50f);
        bool built = false; if (read) { work::Item line("Building the shapes"); built = rd.Transfer(doc, watch->Start()); if (!built) line.fail("no shapes with part names"); }
        const double t2 = nowSec();
        if (work::stopped()) { r.error = "canceled"; return false; }
        if (built) {
            auto parts = documentParts(doc);
            if (!parts.empty()) {
                TopoDS_Compound c; BRep_Builder bb; bb.MakeCompound(c);
                int k = 0; std::vector<TopoDS_Shape> fixed; std::vector<std::string> names;
                for (size_t q = 0; q < parts.size(); q++) { fixed.push_back(parts[q].first); names.push_back(parts[q].second.empty() ? strf("part %d", (int)q + 1) : parts[q].second); }
                fixParts(fixed, names); if (work::stopped()) { r.error = "canceled"; return false; }
                Log::info("STEP: %d parts, file read in %.1f s, shapes built in %.1f s, checked in %.1f s", (int)parts.size(), t1 - t0, t2 - t1, nowSec() - t2);
                for (size_t q = 0; q < parts.size(); q++) {
                    auto& pr = parts[q];
                    bb.Add(c, fixed[q]);
                    r.partNames.push_back(pr.second.empty() ? fileStem(path) + strf(" %d", ++k) : pr.second);
                }
                r.shapes.push_back(parts.size() == 1 ? TopoDS_Shape(TopoDS_Iterator(c).Value()) : TopoDS_Shape(c));
                r.names.push_back(parts.size() == 1 && !parts[0].second.empty() ? parts[0].second : fileStem(path));
                if (parts.size() == 1) r.partNames.clear();
                return true;
            }
        }
    } catch (const Standard_Failure&) { r.shapes.clear(); r.names.clear(); r.partNames.clear(); }
    if (work::stopped()) { r.error = "canceled"; return false; }
    work::step("Reading the file again, without its part names", 0.f); work::Item again("Reading the file again, without its part names");
    STEPControl_Reader rd;
    if (rd.ReadFile(path.c_str()) != IFSelect_RetDone) { r.error = "cannot read STEP file"; again.fail(r.error); return false; }
    rd.TransferRoots();
    for (int i = 1; i <= rd.NbShapes(); i++) {
        TopoDS_Shape s = rd.Shape(i); if (s.IsNull()) continue;
        ShapeFix_Shape fx(s); fx.Perform();
        r.shapes.push_back(fx.Shape()); r.names.push_back(fileStem(path) + (rd.NbShapes() > 1 ? strf(" %d", i) : ""));
    }
    if (r.shapes.empty()) { r.error = "STEP file contains no shapes"; again.fail(r.error); return false; }
    return true;
}

static bool importIges(const std::string& path, ImportResult& r) {
    try {   // with the names of the parts; the plain reader below when that gives nothing
        Handle(TDocStd_Document) doc; XCAFApp_Application::GetApplication()->NewDocument("MDTV-XCAF", doc);
        IGESCAFControl_Reader rd; rd.SetNameMode(true); rd.SetColorMode(false); rd.SetLayerMode(false);
        if (rd.ReadFile(path.c_str()) != IFSelect_RetDone) { r.error = "cannot read IGES file"; return false; }
        if (work::stopped()) { r.error = "canceled"; return false; }
        Handle(StepWatch) watch = new StepWatch("Building the shapes", 0.10f, 0.55f);
        const bool built = rd.Transfer(doc, watch->Start()); if (work::stopped()) { r.error = "canceled"; return false; }
        // the document also holds groups that only serve as a pattern for others: they would stand there twice, at the wrong place. The reader's own list decides
        auto placed = [&](const TopoDS_Shape& x) { for (int i = 1; i <= rd.NbShapes(); i++) if (rd.Shape(i).IsSame(x)) return true; return false; };
        auto parts = built ? documentParts(doc, placed) : std::vector<std::pair<TopoDS_Shape, std::string>>(); bool named = false; for (auto& p : parts) named |= !p.second.empty();
        const TopoDS_Shape whole = built ? rd.OneShape() : TopoDS_Shape(); auto count = [](const TopoDS_Shape& x) { int n = 0; if (!x.IsNull()) for (TopExp_Explorer e(x, TopAbs_FACE); e.More(); e.Next()) n++; return n; };
        int faces = 0; for (auto& p : parts) faces += count(p.first);
        if (faces != count(whole)) {      // names do not fit the parts: all parts at their place, without names
            Log::info("IGES: %d faces by name, %d in the file: opened without the names", faces, count(whole));
            if (!whole.IsNull()) { r.shapes.push_back(whole); r.names.push_back(fileStem(path)); return true; }
        } else if (parts.size() > 1 && named) {
            TopoDS_Compound c; BRep_Builder bb; bb.MakeCompound(c); int k = 0;
            for (auto& p : parts) { bb.Add(c, p.first); r.partNames.push_back(p.second.empty() ? fileStem(path) + strf(" %d", ++k) : p.second); }
            r.shapes.push_back(c); r.names.push_back(fileStem(path)); return true;
        }
    } catch (const Standard_Failure&) { r.shapes.clear(); r.names.clear(); r.partNames.clear(); }
    IGESControl_Reader rd;
    if (rd.ReadFile(path.c_str()) != IFSelect_RetDone) { r.error = "cannot read IGES file"; return false; }
    rd.TransferRoots();
    TopoDS_Shape s = rd.OneShape();
    if (s.IsNull()) { r.error = "IGES file contains no shapes"; return false; }
    r.shapes.push_back(s); r.names.push_back(fileStem(path));
    return true;
}

// Parasolid text (.x_t), read by our own reader: one compound whose top-level pieces are the parts, placed and named as in the file
static bool importParasolid(const std::string& path, ImportResult& r) {
    std::string d; std::vector<XtPart> parts; XtReport rep; const double t0 = nowSec();
    { work::Item line(strf("Reading the file, %.1f MB", fileMB(path))); if (!readFile(path, d)) { r.error = "cannot read file"; line.fail(r.error); return false; } }
    {
        work::step("Building the shapes", 0.1f); work::Item line("Building the shapes");
        const bool ok = readParasolid(d, parts, rep, r.error);
        if (work::stopped()) { r.error = "canceled"; return false; }
        if (!ok || parts.empty()) { if (r.error.empty()) r.error = "the file holds no parts"; line.fail(r.error); return false; }
    }
    for (auto& n : rep.notes) { Log::warn("%s: %s", fileName(path).c_str(), n.c_str()); work::add(n, false, "see the log"); }
    r.note = strf("%d parts from %d bodies, %d faces", rep.parts, rep.bodies, rep.faces); if (rep.lostFaces) r.note += strf(", %d faces could not be built", rep.lostFaces);
    Log::info("Parasolid %s: %s, in %.1f s", rep.version.c_str(), r.note.c_str(), nowSec() - t0);
    if (parts.size() == 1) { r.shapes.push_back(parts[0].shape); r.names.push_back(parts[0].name.empty() ? fileStem(path) : parts[0].name); return true; }
    TopoDS_Compound c; BRep_Builder bb; bb.MakeCompound(c); int k = 0;
    for (auto& p : parts) { bb.Add(c, p.shape); r.partNames.push_back(p.name.empty() ? fileStem(path) + strf(" %d", ++k) : p.name); }
    r.shapes.push_back(c); r.names.push_back(fileStem(path));
    return true;
}

#ifdef _WIN32
static int runHidden(const std::string& cmdline, DWORD timeoutMs) {
    STARTUPINFOW si{}; si.cb = sizeof si; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::wstring w = P(cmdline).wstring();
    if (!CreateProcessW(nullptr, &w[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return -1;
    WaitForSingleObject(pi.hProcess, timeoutMs);
    DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    return (int)code;
}
#endif

static bool importDwg(const std::string& path, ImportResult& r) {
    // DWG is a closed format: convert with an external tool when available
    // (LibreDWG dwg2dxf, or ODA File Converter), then read the DXF.
    std::string out = Paths::temp() + "/dwg_" + fileStem(path) + ".dxf";
    std::vector<std::string> tools = {Paths::root() + "/tools/dwg2dxf.exe", Paths::exeDir() + "/dwg2dxf.exe", "dwg2dxf"};
#ifdef _WIN32
    for (auto& t : tools) {
        if (t.find('/') != std::string::npos && !fs::exists(P(t))) continue;
        int rc = runHidden("\"" + t + "\" -y -o \"" + out + "\" \"" + path + "\"", 60000);
        if (rc == 0 && fs::exists(P(out))) break;
    }
#endif
    std::string txt;
    if (!readFile(out, txt)) {
        r.error = "DWG needs a converter: put LibreDWG's dwg2dxf.exe in 4D_CASE/tools/ (or save as DXF from your CAD app)";
        return false;
    }
    if (!readDxf(txt, r.sketch, r.error)) return false;
    r.is2D = true;
    return true;
}

static bool importAny(const std::string& path, ImportResult& r);
bool importFile(const std::string& path, ImportResult& r) {
    const std::string e = fileExt(path); if (e == "step" || e == "stp" || e == "x_t" || e == "xmt_txt") return importAny(path, r);      // has its own lines
    work::step("Reading the file"); work::Item line(strf("Reading the file, %.1f MB", fileMB(path)));
    const bool ok = importAny(path, r); if (!ok) line.fail(r.error.empty() ? "cannot read the file" : r.error);
    return ok;
}
static bool importAny(const std::string& path, ImportResult& r) {
    std::string ext = fileExt(path);
    Activity a("Importing " + fileName(path));
    try {
        if (ext == "step" || ext == "stp") return importStep(path, r);
        if (ext == "iges" || ext == "igs") return importIges(path, r);
        if (ext == "brep") {
            TopoDS_Shape s; BRep_Builder b; std::string d;
            if (!readFile(path, d)) { r.error = "cannot read file"; return false; }
            std::istringstream is(d); BRepTools::Read(s, is, b);
            if (s.IsNull()) { r.error = "invalid BREP"; return false; }
            r.shapes.push_back(s); r.names.push_back(fileStem(path)); return true;
        }
        if (ext == "stl" || ext == "obj") {
            std::string d; if (!readFile(path, d)) { r.error = "cannot read file"; return false; }
            if (ext == "obj") {   // one body per object / group
                std::vector<ObjPart> ps; size_t twins = 0; if (!readObjParts(d, ps, twins, r.error)) return false;
                d.clear(); d.shrink_to_fit();
                if (ps.size() <= 400) {
                    for (auto& o : ps) { std::vector<float> p, n; std::vector<uint32_t> ix; creaseNormals(o.pos, o.idx, 40.f, p, n, ix); r.meshes.push_back(meshFromArrays(std::move(p), std::move(n), std::move(ix))); r.names.push_back(ps.size() == 1 && o.name == "default" ? fileStem(path) : o.name); }
                    r.isMesh = true; r.note = strf("%d groups", (int)ps.size()); if (twins) r.note += strf(", %zu triangles were in two groups and are kept once", twins);
                    return true;
                }
                if (!readFile(path, d)) { r.error = "cannot read file"; return false; }   // too many groups for the browser: one mesh
            }
            r.mesh = ext == "stl" ? readStl(d, r.error) : readObj(d, r.error);
            if (!r.mesh) return false;
            r.isMesh = true; r.names.push_back(fileStem(path)); return true;
        }
        if (ext == "fbx" || ext == "blend") {
            std::string d; if (!readFile(path, d)) { r.error = "cannot read file"; return false; }
            std::vector<SceneMesh> ms; SceneInfo info;
            if (!(ext == "fbx" ? readFbx(d, ms, info, r.error) : readBlend(d, ms, info, r.error))) return false;
            d.clear(); d.shrink_to_fit();
            r.unitMM = info.unitMM;
            for (auto& m : ms) {
                std::vector<float> p, n; std::vector<uint32_t> ix;
                creaseNormals(m.pos, m.idx, 40.f, p, n, ix);              // smooth shading, hard edges kept
                r.meshes.push_back(meshFromArrays(std::move(p), std::move(n), std::move(ix)));
                r.names.push_back(m.name);
            }
            r.isMesh = true;
            r.note = strf("%d mesh objects, %s, file up axis %s", (int)ms.size(), info.units.c_str(), info.up.c_str());
            if (info.skipped) r.note += strf(", %d other objects skipped", info.skipped);
            if (!info.note.empty()) r.note += ", " + info.note;
            return true;
        }
        if (ext == "dxf") {
            std::string d; if (!readFile(path, d)) { r.error = "cannot read file"; return false; }
            if (!readDxf(d, r.sketch, r.error)) return false;
            r.is2D = true; return true;
        }
        if (ext == "dwg") return importDwg(path, r);
        if (ext == "x_t" || ext == "xmt_txt") return importParasolid(path, r);
        if (ext == "x_b" || ext == "xmt_bin") {
            r.error = "This is binary Parasolid. Save it as Parasolid text (.x_t) or STEP in the program that made it, and import that.";
            return false;
        }
        if (ext == "sldprt") {
            r.error = "SOLIDWORKS .sldprt is a closed format (needs SOLIDWORKS / Document Manager). Save as STEP from SOLIDWORKS and import that.";
            return false;
        }
        r.error = "unsupported file type ." + ext;
        return false;
    } catch (const Standard_Failure& e) { r.error = std::string("OCCT: ") + e.GetMessageString(); }
    catch (const std::exception& e) { r.error = e.what(); }
    return false;
}

bool exportFile(const std::string& path, const std::vector<const Body*>& bodies, std::string& err, double quality) {
    std::string ext = fileExt(path);
    if (!c4dfolder::mayWrite(path)) { err = c4dfolder::refusal(path); return false; }
    if (bodies.empty()) { err = "nothing to export"; return false; }
    Activity a("Exporting " + fileName(path));
    try {
        if (ext == "stl" || ext == "obj") {
            std::vector<std::shared_ptr<MeshData>> meshes; std::vector<std::string> names;
            for (auto* b : bodies) {
                std::shared_ptr<MeshData> m = b->meshOnly || (quality <= 0 && b->mesh) ? b->mesh : meshShape(b->shape, quality <= 0 ? 0.4 : quality);
                if (m && !m->idx.empty()) { meshes.push_back(m); names.push_back(b->name); }
            }
            bool ok = ext == "stl" ? writeStl(path, meshes) : writeObj(path, meshes, names);
            if (!ok) err = "cannot write " + path;
            return ok;
        }
        TopoDS_Compound c; BRep_Builder bb; bb.MakeCompound(c);
        int n = 0;
        for (auto* b : bodies) if (!b->shape.IsNull()) { bb.Add(c, b->shape); n++; }
        if (!n) { err = "mesh bodies can only be exported as STL/OBJ"; return false; }
        TopoDS_Shape s = n == 1 ? bodies[0]->shape : TopoDS_Shape(c);
        if (ext == "step" || ext == "stp") {
            // one assembly named after the file, one named part per body (solids and surface bodies alike), so
            // other CAD, 4D CASE RENDERING and 4D CASE itself get the bodies back by name
            Interface_Static::SetCVal("write.step.unit", "MM");
            Interface_Static::SetCVal("write.step.product.name", fileStem(path).c_str());
            Handle(TDocStd_Document) doc;
            XCAFApp_Application::GetApplication()->NewDocument("MDTV-XCAF", doc);
            Handle(XCAFDoc_ShapeTool) st = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
            TDF_Label top = st->NewShape();
            TDataStd_Name::Set(top, TCollection_ExtendedString(fileStem(path).c_str(), Standard_True));
            for (auto* b : bodies) {
                if (b->shape.IsNull()) continue;
                TDF_Label part = st->AddShape(b->shape, Standard_False);
                TDataStd_Name::Set(part, TCollection_ExtendedString(b->name.c_str(), Standard_True));
                st->AddComponent(top, part, TopLoc_Location());
            }
            st->UpdateAssemblies();
            STEPCAFControl_Writer w; w.SetNameMode(true); w.SetColorMode(false); w.SetLayerMode(false);
            if (!w.Transfer(doc, STEPControl_AsIs)) { err = "STEP transfer failed"; return false; }
            if (w.Write(path.c_str()) != IFSelect_RetDone) { err = "cannot write " + path; return false; }
            return true;
        }
        if (ext == "iges" || ext == "igs") {
            IGESControl_Controller::Init();
            IGESControl_Writer w("MM", 1);
            w.AddShape(s); w.ComputeModel();
            if (!w.Write(path.c_str())) { err = "cannot write " + path; return false; }
            return true;
        }
        if (ext == "brep") { if (!writeFile(path, shapeToBlob(s))) { err = "cannot write"; return false; } return true; }
        err = "unsupported export type ." + ext;
    } catch (const Standard_Failure& e) { err = std::string("OCCT: ") + e.GetMessageString(); }
    catch (const std::exception& e) { err = e.what(); }
    return false;
}

// ================================================================ DXF
namespace {
struct DxfPair { int code; std::string val; };
struct PointCache {
    SketchData& sk; std::map<std::pair<long long, long long>, int> m;
    explicit PointCache(SketchData& s) : sk(s) {}
    int get(double x, double y) {
        auto k = std::make_pair((long long)std::llround(x * 1e5), (long long)std::llround(y * 1e5));
        auto it = m.find(k); if (it != m.end()) return it->second;
        int id = sk.addPt(x, y); m[k] = id; return id;
    }
};
void bulgeArc(PointCache& pc, SketchData& sk, double x0, double y0, double x1, double y1, double b) {
    if (std::fabs(b) < 1e-9) { sk.addLine(pc.get(x0, y0), pc.get(x1, y1)); return; }
    double th = 4 * std::atan(b), c = std::hypot(x1 - x0, y1 - y0); if (c < 1e-12) return;
    double r = c / (2 * std::sin(th / 2));
    double mx = (x0 + x1) / 2, my = (y0 + y1) / 2, h = r * std::cos(th / 2);
    double ux = -(y1 - y0) / c, uy = (x1 - x0) / c;   // left normal
    double cx = mx + ux * h, cy = my + uy * h;
    if (b > 0) sk.addArc(pc.get(cx, cy), pc.get(x0, y0), pc.get(x1, y1));
    else sk.addArc(pc.get(cx, cy), pc.get(x1, y1), pc.get(x0, y0));
}
}

bool readDxf(const std::string& text, SketchData& sk, std::string& err) {
    std::vector<DxfPair> pr;
    {
        std::istringstream is(text); std::string a, b;
        while (std::getline(is, a) && std::getline(is, b)) {
            a = trim(a); b = trim(b);
            if (a.empty()) continue;
            try { pr.push_back({std::stoi(a), b}); } catch (...) { err = "not an ASCII DXF (binary DXF unsupported)"; return false; }
        }
    }
    double scale = 1.0;
    for (size_t i = 0; i + 1 < pr.size(); i++) if (pr[i].code == 9 && pr[i].val == "$INSUNITS") {
        int u = atoi(pr[i + 1].val.c_str());
        scale = u == 1 ? 25.4 : u == 2 ? 304.8 : u == 5 ? 10 : u == 6 ? 1000 : 1;
    }
    PointCache pc(sk);
    size_t i = 0;
    while (i < pr.size() && !(pr[i].code == 2 && pr[i].val == "ENTITIES")) i++;
    if (i >= pr.size()) i = 0;
    auto D = [&](const std::string& s) { return atof(s.c_str()) * scale; };
    int count = 0;
    while (i < pr.size()) {
        if (pr[i].code != 0) { i++; continue; }
        std::string type = pr[i].val; i++;
        if (type == "ENDSEC" || type == "EOF") break;
        std::map<int, std::vector<std::string>> g;
        std::vector<std::pair<int, std::string>> seq;
        while (i < pr.size() && pr[i].code != 0) { g[pr[i].code].push_back(pr[i].val); seq.push_back({pr[i].code, pr[i].val}); i++; }
        auto f = [&](int c, double d = 0) { auto it = g.find(c); return it == g.end() ? d : atof(it->second[0].c_str()); };
        if (type == "LINE") { sk.addLine(pc.get(f(10) * scale, f(20) * scale), pc.get(f(11) * scale, f(21) * scale)); count++; }
        else if (type == "CIRCLE") { sk.addCircle(pc.get(f(10) * scale, f(20) * scale), f(40) * scale); count++; }
        else if (type == "ARC") {
            double cx = f(10) * scale, cy = f(20) * scale, r = f(40) * scale, a0 = f(50) * M_PI / 180, a1 = f(51) * M_PI / 180;
            sk.addArc(pc.get(cx, cy), pc.get(cx + r * cos(a0), cy + r * sin(a0)), pc.get(cx + r * cos(a1), cy + r * sin(a1))); count++;
        } else if (type == "POINT") { sk.addPoint(pc.get(f(10) * scale, f(20) * scale)); count++; }
        else if (type == "LWPOLYLINE") {
            std::vector<double> xs, ys, bs; bool closed = ((int)f(70)) & 1;
            for (auto& kv : seq) {
                if (kv.first == 10) { xs.push_back(D(kv.second)); bs.push_back(0); }
                else if (kv.first == 20) ys.push_back(D(kv.second));
                else if (kv.first == 42 && !bs.empty()) bs.back() = atof(kv.second.c_str());
            }
            size_t n = std::min(xs.size(), ys.size());
            for (size_t k = 0; k + 1 < n; k++) bulgeArc(pc, sk, xs[k], ys[k], xs[k + 1], ys[k + 1], bs[k]);
            if (closed && n > 2) bulgeArc(pc, sk, xs[n - 1], ys[n - 1], xs[0], ys[0], bs[n - 1]);
            count++;
        } else if (type == "POLYLINE") {
            bool closed = ((int)f(70)) & 1;
            std::vector<double> xs, ys, bs;
            while (i < pr.size()) {
                if (pr[i].code == 0 && pr[i].val == "VERTEX") {
                    i++; double x = 0, y = 0, b = 0;
                    while (i < pr.size() && pr[i].code != 0) { if (pr[i].code == 10) x = D(pr[i].val); else if (pr[i].code == 20) y = D(pr[i].val); else if (pr[i].code == 42) b = atof(pr[i].val.c_str()); i++; }
                    xs.push_back(x); ys.push_back(y); bs.push_back(b);
                } else if (pr[i].code == 0 && pr[i].val == "SEQEND") { i++; while (i < pr.size() && pr[i].code != 0) i++; break; }
                else i++;
            }
            size_t n = xs.size();
            for (size_t k = 0; k + 1 < n; k++) bulgeArc(pc, sk, xs[k], ys[k], xs[k + 1], ys[k + 1], bs[k]);
            if (closed && n > 2) bulgeArc(pc, sk, xs[n - 1], ys[n - 1], xs[0], ys[0], bs[n - 1]);
            count++;
        } else if (type == "ELLIPSE") {
            double cx = f(10) * scale, cy = f(20) * scale, mx = f(11) * scale, my = f(21) * scale, ratio = f(40, 1);
            int c = pc.get(cx, cy), m = sk.addPt(cx + mx, cy + my);
            sk.addEllipse(c, m, std::hypot(mx, my) * ratio); count++;
        } else if (type == "SPLINE") {
            std::vector<int> fit, ctrl; std::vector<double> fx, fy, cxs, cys;
            for (auto& kv : seq) {
                if (kv.first == 11) fx.push_back(D(kv.second)); else if (kv.first == 21) fy.push_back(D(kv.second));
                else if (kv.first == 10) cxs.push_back(D(kv.second)); else if (kv.first == 20) cys.push_back(D(kv.second));
            }
            if (fx.size() >= 2 && fx.size() == fy.size()) { for (size_t k = 0; k < fx.size(); k++) fit.push_back(pc.get(fx[k], fy[k])); sk.addSpline(fit, false); }
            else if (cxs.size() >= 2 && cxs.size() == cys.size()) { for (size_t k = 0; k < cxs.size(); k++) ctrl.push_back(sk.addPt(cxs[k], cys[k])); sk.addSpline(ctrl, true); }
            count++;
        }
    }
    if (!count) { err = "no supported 2D entities found (LINE, ARC, CIRCLE, POLYLINE, ELLIPSE, SPLINE, POINT)"; return false; }
    Log::info("DXF: %d entities imported (scale %.3g)", count, scale);
    return true;
}

std::string writeDxfSketch(const SketchData& sk) {
    std::ostringstream o;
    auto pair = [&](int c, const std::string& v) { o << c << "\n" << v << "\n"; };
    auto num = [&](int c, double v) { o << c << "\n" << strf("%.6f", v) << "\n"; };
    pair(0, "SECTION"); pair(2, "HEADER"); pair(9, "$INSUNITS"); pair(70, "4"); pair(0, "ENDSEC");
    pair(0, "SECTION"); pair(2, "ENTITIES");
    for (auto& e : sk.ents) {
        if (sk.isOriginEnt(e)) continue;   // origin point / axes are references, not drawing geometry
        std::string layer = e.cons ? "CONSTRUCTION" : "0";
        if (e.t == SkT::Line) { auto a = sk.P(e.p[0]), b = sk.P(e.p[1]); pair(0, "LINE"); pair(8, layer); num(10, a.X()); num(20, a.Y()); num(30, 0); num(11, b.X()); num(21, b.Y()); num(31, 0); }
        else if (e.t == SkT::Circle) { auto c = sk.P(e.p[0]); pair(0, "CIRCLE"); pair(8, layer); num(10, c.X()); num(20, c.Y()); num(30, 0); num(40, e.r); }
        else if (e.t == SkT::Arc) {
            auto c = sk.P(e.p[0]), s = sk.P(e.p[1]), en = sk.P(e.p[2]);
            pair(0, "ARC"); pair(8, layer); num(10, c.X()); num(20, c.Y()); num(30, 0); num(40, c.Distance(s));
            num(50, std::atan2(s.Y() - c.Y(), s.X() - c.X()) * 180 / M_PI); num(51, std::atan2(en.Y() - c.Y(), en.X() - c.X()) * 180 / M_PI);
        } else if (e.t == SkT::Point) { auto c = sk.P(e.p[0]); pair(0, "POINT"); pair(8, layer); num(10, c.X()); num(20, c.Y()); num(30, 0); }
        else {
            auto t = sk.tess(e, 96);
            for (size_t k = 1; k < t.size(); k++) { pair(0, "LINE"); pair(8, layer); num(10, t[k - 1].X()); num(20, t[k - 1].Y()); num(30, 0); num(11, t[k].X()); num(21, t[k].Y()); num(31, 0); }
        }
    }
    pair(0, "ENDSEC"); pair(0, "EOF");
    return o.str();
}

} // namespace io
} // namespace c4d
