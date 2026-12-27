#include "CaseIO.h"
#include "FoamDict.h"
#include "../app/Util.h"
#include <cmath>
#include <set>
#include <sstream>
#include <windows.h>
#include <regex>
#include <functional>

using util::fmt;

// ============================================================== import
static std::string findCaseDir(const std::string& dir) {
    if (util::fileExists(util::join(dir, "system\\blockMeshDict"))) return dir;
    for (const std::string& d : util::listDir(dir, true, false)) {
        std::string c = util::join(dir, d);
        if (util::fileExists(util::join(c, "system\\blockMeshDict"))) return c;
    }
    for (const std::string& d : util::listDir(dir, true, false)) {  // one more level (zip root folder)
        std::string c = findCaseDir(util::join(dir, d));
        if (!c.empty()) return c;
    }
    return {};
}

static std::string findSurfaceFile(const std::string& caseDir, const std::string& file) {
    const char* subdirs[] = {"constant\\triSurface", "constant\\geometry", "model", "."};
    for (const char* s : subdirs) {
        std::string p = util::join(util::join(caseDir, s), file);
        if (util::fileExists(p)) return p;
        if (util::fileExists(p + ".gz")) return p + ".gz";
    }
    return {};
}

static SideBC sideFromType(const std::string& t) {
    if (t == "symmetryPlane" || t == "symmetry") return SideBC::Symmetry;
    if (t == "slip") return SideBC::Slip;
    return SideBC::ZeroGradient;
}

bool importFoamCase(const std::string& dirIn, CaseModel& m, ImportReport& rep, std::string& err) {
    std::string dir = findCaseDir(dirIn);
    if (dir.empty()) { err = "No OpenFOAM case (system/blockMeshDict) found in " + dirIn; return false; }
    rep.caseDir = dir;
    std::string les = util::join(util::parent(dir), "lesFiles");
    if (util::dirExists(les)) rep.lesDir = les;

    m = CaseModel();
    m.sourceCase = dirIn;
    m.name = util::filename(dirIn);
    m.tier = Tier::Original;

    // ---- domain from blockMeshDict
    auto bm = parseFoamFile(util::join(dir, "system\\blockMeshDict"));
    if (!bm) { err = "Cannot read blockMeshDict"; return false; }
    double conv = bm->num("convertToMeters", bm->num("scale", 1.0));
    if (const FoamNode* v = bm->find("vertices")) {
        auto n = v->numbers();
        Box3 b;
        for (size_t i = 0; i + 2 < n.size(); i += 3) b.add(V3((float)(n[i] * conv), (float)(n[i + 1] * conv), (float)(n[i + 2] * conv)));
        if (b.valid()) { m.domain.lo = b.lo; m.domain.hi = b.hi; }
    }
    if (const FoamNode* bl = bm->find("blocks")) {
        // hex (0 1 2 3 4 5 6 7) (35 10 15) simpleGrading (1 1 1)
        auto n = bl->numbers();
        if (n.size() >= 11) { m.domain.nx = (int)n[8]; m.domain.ny = (int)n[9]; m.domain.nz = (int)n[10]; }
    }
    // ---- BC types from 0/U
    std::string zero = util::dirExists(util::join(dir, "0.orig")) ? util::join(dir, "0.orig") : util::join(dir, "0");
    auto U = parseFoamFile(util::join(zero, "U"));
    if (U) {
        const FoamNode* bf = U->find("boundaryField");
        V3 inl = U->vec("boundaryField/inlet/value", V3(0, 0, 0));
        if (length(inl) < 1e-6f) inl = U->vec("flowVelocity", U->vec("internalField", V3(100, 0, 0)));
        m.flow.U = length(inl);
        m.caseU = m.flow.U;
        if (bf) {
            std::string g = U->str("boundaryField/lowerWall/type");
            if (g == "fixedValue" || g == "movingWallVelocity") m.domain.ground = GroundBC::Moving;
            else if (g == "noSlip") m.domain.ground = GroundBC::NoSlip;
            else if (g == "slip") m.domain.ground = GroundBC::Slip;
            else m.domain.ground = GroundBC::ZeroGradient;
            m.domain.top = sideFromType(U->str("boundaryField/upperWall/type"));
            std::string side = U->str("boundaryField/front/type");
            if (side.empty()) {
                for (auto& c : bf->children)
                    if (c->key.find("front") != std::string::npos) side = c->str("type");
            }
            m.domain.sides = sideFromType(side);
        }
    }
    {
        auto bmTop = bm->path("boundary");
        (void)bmTop;  // patch types (symmetryPlane) are consistent with the U file in the tutorial
    }
    // ---- transport
    auto tp = parseFoamFile(util::join(dir, "constant\\transportProperties"));
    if (tp) m.flow.nu = tp->num("nu", 1.5e-5);
    // ---- force reference values
    std::string fcPath = util::join(dir, "system\\forceCoeffs");
    auto fc = parseFoamFile(fcPath);
    const FoamNode* fcd = nullptr;
    if (fc) for (auto& c : fc->children) if (c->isDict && c->str("type") == "forceCoeffs") fcd = c.get();
    if (!fcd) {
        auto cd = parseFoamFile(util::join(dir, "system\\controlDict"));
        (void)cd;
    }
    if (fcd) {
        m.ref.Aref = fcd->num("Aref", 0.75);
        m.ref.lRef = fcd->num("lRef", 1.42);
        m.ref.CofR = fcd->vec("CofR", m.ref.CofR);
        double mag = fcd->num("magUInf", m.flow.U);
        if (std::fabs(mag - m.flow.U) > 1e-6) rep.notes.push_back(fmt("magUInf in forceCoeffs (%.4g) differs from the inlet speed (%.4g).", mag, m.flow.U));
    }
    // ---- controlDict: steady iterations
    auto cd = parseFoamFile(util::join(dir, "system\\controlDict"));
    if (cd) m.solver.steadyIters = (int)cd->num("endTime", 500);
    auto turb = parseFoamFile(util::join(dir, "constant\\momentumTransport"));
    if (!turb) turb = parseFoamFile(util::join(dir, "constant\\turbulenceProperties"));
    if (turb) {
        std::string model = turb->str("RAS/model", turb->str("RAS/RASModel"));
        if (model == "kOmegaSST") m.solver.ras = RasModel::kOmegaSST;
        else if (model == "SpalartAllmaras") m.solver.ras = RasModel::SpalartAllmaras;
        else if (!model.empty()) m.solver.ras = RasModel::kEpsilon;
    }
    // the case's own parallel plan (tutorials: decomposeParDict.6, .hierarchical, .ptscotch ...)
    {
        std::unique_ptr<FoamNode> dp;
        for (const char* f : {"decomposeParDict", "decomposeParDict.hierarchical", "decomposeParDict.ptscotch", "decomposeParDict.6"})
            if (!dp) { auto t = parseFoamFile(util::join(dir, std::string("system\\") + f)); if (t && t->find("numberOfSubdomains")) dp = std::move(t); }
        for (const std::string& f : util::listDir(util::join(dir, "system"), false, true))
            if (!dp && util::startsWith(f, "decomposeParDict")) { auto t = parseFoamFile(util::join(util::join(dir, "system"), f)); if (t && t->find("numberOfSubdomains")) dp = std::move(t); }
        if (dp) {
            int n = (int)dp->num("numberOfSubdomains", 8);
            if (n > 0) m.solver.nProcs = n;
            std::string meth = dp->str("method");
            m.solver.decompMethod = meth == "hierarchical" ? 1 : meth == "simple" ? 2 : 0;
            const FoamNode* co = dp->find(meth + "Coeffs");
            if (!co) co = dp->find("coeffs");
            if (co) {
                V3 nn = co->vec("n", V3(0, 0, 0));
                if (nn.x * nn.y * nn.z == n) { m.solver.decompN[0] = (int)nn.x; m.solver.decompN[1] = (int)nn.y; m.solver.decompN[2] = (int)nn.z; }
                std::string ord = co->str("order");
                if (!ord.empty()) m.solver.decompOrder = ord;
            }
        }
    }
    // ---- LES stage files
    if (!rep.lesDir.empty()) {
        m.solver.runLes = true;
        auto lc = parseFoamFile(util::join(rep.lesDir, "controlDict"));
        if (lc) { m.solver.dt = lc->num("deltaT", 1e-4); m.solver.endTime = lc->num("endTime", 1.0); m.solver.writeEvery = (int)lc->num("writeInterval", 1000); }
        auto lt = parseFoamFile(util::join(rep.lesDir, "momentumTransport"));
        if (!lt) lt = parseFoamFile(util::join(rep.lesDir, "turbulenceProperties"));
        if (lt) {
            std::string model = lt->str("LES/model", lt->str("LES/LESModel"));
            if (model == "Smagorinsky") m.solver.les = LesModel::Smagorinsky;
            else if (model == "WALE") m.solver.les = LesModel::WALE;
            else m.solver.les = LesModel::SpalartAllmarasDDES;
        }
        m.solver.avgStart = std::min(m.solver.endTime * 0.5, 0.1 * std::max(1.0, m.solver.endTime / 0.3));
    }
    // ---- geometry + refinement from snappyHexMeshDict
    auto sh = parseFoamFile(util::join(dir, "system\\snappyHexMeshDict"));
    if (!sh) { err = "Cannot read snappyHexMeshDict"; return false; }
    m.mesh.locationInMesh = sh->vec("castellatedMeshControls/locationInMesh", m.mesh.locationInMesh);
    m.mesh.nCellsBetweenLevels = (int)sh->num("castellatedMeshControls/nCellsBetweenLevels", 3);
    m.mesh.resolveFeatureAngle = sh->num("castellatedMeshControls/resolveFeatureAngle", 60);
    m.mesh.layers = sh->str("addLayers") == "true";
    if (const FoamNode* ft = sh->path("castellatedMeshControls/features")) m.needFeatures = ft->value.find("file") != std::string::npos;
    m.mesh.nearBox = false;
    const FoamNode* geo = sh->find("geometry");
    const FoamNode* rs = sh->path("castellatedMeshControls/refinementSurfaces");
    const FoamNode* rr = sh->path("castellatedMeshControls/refinementRegions");
    if (geo) {
        for (auto& g : geo->children) {
            std::string type = g->str("type");
            if (type == "triSurfaceMesh") {
                std::string file = g->str("file", g->key);
                std::string name = g->str("name", g->key);
                if (util::endsWith(name, ".obj") || util::endsWith(name, ".stl")) name = util::stem(name);
                std::string path = findSurfaceFile(dir, file);
                if (path.empty()) { err = "Geometry file not found: " + file; return false; }
                Part p;
                p.name = sanitizeName(name);
                p.sourcePath = path;
                p.foamFile = file;
                try { p.mesh = std::make_shared<TriMesh>(loadMesh(path)); } catch (std::exception& e) { err = e.what(); return false; }
                p.regionVisible.assign(p.mesh->regions.size(), true);
                if (rs) if (const FoamNode* lv = rs->find(name)) {
                    auto n = numbersIn(lv->str("level"));
                    if (n.size() >= 2) { p.levelMin = (int)n[0]; p.levelMax = (int)n[1]; }
                }
                p.pivot = p.mesh->bounds().center();
                p.pivot.z = p.mesh->bounds().lo.z;
                m.parts.push_back(std::move(p));
            } else if (type == "searchableBox" || type == "box") {
                RefBox b;
                b.name = g->key;
                b.lo = g->vec("min", b.lo);
                b.hi = g->vec("max", b.hi);
                if (rr) if (const FoamNode* r = rr->find(g->key)) {
                    auto n = numbersIn(r->str("levels"));
                    if (n.size() >= 2) b.level = (int)n[1];
                }
                m.boxes.push_back(b);
            }
        }
    }
    if (m.parts.empty()) { err = "The case has no triSurfaceMesh geometry"; return false; }

    // ---- checks worth telling the user
    std::vector<const TriMesh*> ms; std::vector<M4> xs;
    for (auto& p : m.parts) { ms.push_back(p.mesh.get()); xs.push_back(p.transform()); }
    double A = projectedArea(ms, xs, V3(1, 0, 0), 0.003);
    if (std::fabs(A - m.ref.Aref) / std::max(1e-9, A) > 0.08)
        rep.notes.push_back(fmt("Aref in the case is %.3f m^2; the vehicle's frontal area measures %.3f m^2. "
                                "Coefficients use the case value (scale them by Aref if you compare with another area).", m.ref.Aref, A));
    int lmax = 0;
    for (auto& p : m.parts) lmax = std::max(lmax, p.levelMax);
    double h = m.domain.baseCell() / std::pow(2.0, lmax);
    rep.notes.push_back(fmt("Smallest cell %.2f mm. Estimated mesh %.1f million cells (about %.0f GB RAM for meshing).",
                            h * 1000, m.estimateCells() / 1e6, m.estimateMemoryGB()));
    if (m.solver.runLes) {
        double co = m.flow.U * m.solver.dt / h;
        if (co > 1.5)
            rep.notes.push_back(fmt("LES time step %.0e s gives a Courant number of about %.1f at the finest cells (PISO is usually kept below 1).",
                                    m.solver.dt, co));
        rep.notes.push_back(std::string("LES model in the case: ") + lesName(m.solver.les) + ". The paper uses Smagorinsky LES and k-omega SST RANS.");
    }
    if (m.solver.ras != RasModel::kOmegaSST)
        rep.notes.push_back(std::string("RANS model in the case: ") + rasName(m.solver.ras) + " (the paper uses k-omega SST).");
    if (m.domain.ground == GroundBC::Moving)
        rep.notes.push_back("Ground moves with the air (rolling road).");
    return true;
}

// the end of the old path (obj\car.obj, then car.obj) under the folder of the case and the four folders above it
static std::string findMoved(const std::string& old, const std::string& caseDir) {
    if (old.empty() || caseDir.empty()) return {};
    std::vector<std::string> tails;
    std::string tail = util::filename(old), up = util::parent(old);
    for (int i = 0; i < 6; ++i) {
        tails.insert(tails.begin(), tail);
        std::string f = util::filename(up);
        if (f.empty() || f.find(':') != std::string::npos) break;
        tail = util::join(f, tail); up = util::parent(up);
    }
    std::string d = caseDir;
    for (int i = 0; i < 5 && !d.empty(); ++i) {
        for (auto& t : tails) { if (i && t == tails.back()) break; std::string f = util::join(d, t); if (util::fileExists(f)) return f; }   // the bare name counts beside the case only
        std::string n = util::parent(d); if (n == d) break; d = n;
    }
    return {};
}

bool loadPartMeshes(CaseModel& m, std::string& err, const std::string& caseDir, std::vector<std::string>* moved) {
    for (Part& p : m.parts) {
        if (p.mesh) continue;
        if (!util::fileExists(p.sourcePath)) {
            std::string f = findMoved(p.sourcePath, caseDir);
            if (f.empty()) { err = "the model file of part " + p.name + " is missing: " + (p.sourcePath.empty() ? std::string("no file named in the case") : p.sourcePath); return false; }
            if (moved) moved->push_back("The model of part " + p.name + " was found at " + f + " (the case names " + p.sourcePath + "). Save the case to keep the new place.");
            p.sourcePath = f;
        }
        try {
            p.mesh = std::make_shared<TriMesh>(loadMesh(p.sourcePath));
            p.regionVisible.assign(p.mesh->regions.size(), true);
        } catch (std::exception& e) {
            err = e.what();
            return false;
        }
    }
    return true;
}

static const char* kReserved[] = {"inlet", "outlet", "lowerWall", "upperWall", "front", "back", "default"};

bool addGeometry(CaseModel& m, const std::string& path, float unitScale, bool place, std::string& err) {
    Part p;
    try { p.mesh = std::make_shared<TriMesh>(loadMesh(path)); } catch (std::exception& e) { err = e.what(); return false; }
    p.sourcePath = path;
    p.name = sanitizeName(util::stem(path));
    for (const char* r : kReserved) if (p.name == r) p.name = "body_" + p.name;
    std::set<std::string> used;
    for (auto& q : m.parts) used.insert(q.name);
    std::string base = p.name;
    for (int i = 2; used.count(p.name); ++i) p.name = base + std::to_string(i);
    p.scale = unitScale;
    p.regionVisible.assign(p.mesh->regions.size(), true);
    Box3 b = p.mesh->bounds();
    p.pivot = V3(b.center().x, b.center().y, b.lo.z);
    if (place) {
        // put the vehicle on the ground, centred on y = 0, nose at x = 0
        p.translate = V3(-b.lo.x * unitScale, -b.center().y * unitScale, -b.lo.z * unitScale);
        p.translate = p.translate - V3(0, 0, 0);
        // pivot-based transform: translate is applied after rotation about the pivot; compensate the pivot offset
        p.translate = V3(-b.lo.x * unitScale + (p.pivot.x * unitScale - p.pivot.x * unitScale), p.translate.y, p.translate.z);
    }
    p.levelMin = 7; p.levelMax = 8;
    if (m.tier == Tier::Paper) { p.levelMin = 8; p.levelMax = 9; }
    bool first = m.parts.empty();
    m.parts.push_back(std::move(p));
    if (first && place) {
        m.defaultBoxesAroundGeometry();
        m.applyTier(m.tier == Tier::Original ? Tier::Quick : m.tier);
        Box3 g = m.geometryBounds();
        m.ref.CofR = V3(g.center().x, 0, g.lo.z);
        m.ref.lRef = std::max(0.1f, g.size().x * 0.7f);
    }
    m.dirty = true;
    return true;
}

// ============================================================== export
static std::string header(const char* cls, const char* object, const char* location = nullptr) {
    std::string s =
        "/*--------------------------------*- C++ -*----------------------------------*\\\n"
        "  Written by 4D CASE CFD " CFD_VERSION ". OpenFOAM v2306+ (openfoam.com) syntax.\n"
        "\\*---------------------------------------------------------------------------*/\n"
        "FoamFile\n{\n    version     2.0;\n    format      ascii;\n";
    s += fmt("    class       %s;\n", cls);
    if (location) s += fmt("    location    \"%s\";\n", location);
    s += fmt("    object      %s;\n}\n\n", object);
    return s;
}
static std::string vstr(const V3& v) { return fmt("(%.6g %.6g %.6g)", v.x, v.y, v.z); }

std::string forcePatchRegex(const CaseModel& m) {
    std::string r;
    for (const Part& p : m.parts)
        if (p.inForces) r += (r.empty() ? "" : "|") + p.name;
    if (r.empty()) return "none";
    return "(" + r + ").*";
}
static std::string allPartsRegex(const CaseModel& m) {
    std::string r;
    for (const Part& p : m.parts) r += (r.empty() ? "" : "|") + p.name;
    return "\"(" + r + ").*\"";
}

enum class Role { Inlet, Outlet, Moving, NoSlipWall, Slip, ZeroGrad, Symmetry, Vehicle };

struct PatchDef { std::string name; std::string type; Role role; std::string faces; };

static std::vector<PatchDef> patchDefs(const CaseModel& m) {
    auto sideRole = [](SideBC b) { return b == SideBC::Symmetry ? Role::Symmetry : b == SideBC::Slip ? Role::Slip : Role::ZeroGrad; };
    auto sideType = [](SideBC b) { return b == SideBC::Symmetry ? "symmetryPlane" : "patch"; };
    Role gr = m.domain.ground == GroundBC::Moving ? Role::Moving : m.domain.ground == GroundBC::NoSlip ? Role::NoSlipWall
            : m.domain.ground == GroundBC::Slip ? Role::Slip : Role::ZeroGrad;
    const char* gt = (gr == Role::Moving || gr == Role::NoSlipWall) ? "wall" : "patch";
    return {
        {"front", sideType(m.domain.sides), sideRole(m.domain.sides), "(3 7 6 2)"},
        {"back", sideType(m.domain.sides), sideRole(m.domain.sides), "(1 5 4 0)"},
        {"inlet", "patch", Role::Inlet, "(0 4 7 3)"},
        {"outlet", "patch", Role::Outlet, "(2 6 5 1)"},
        {"lowerWall", gt, gr, "(0 3 2 1)"},
        {"upperWall", sideType(m.domain.top), sideRole(m.domain.top), "(4 5 6 7)"},
    };
}

// boundary condition text for one field on one role
static std::string bc(const std::string& field, Role r, const CaseModel& m) {
    const double U = m.flow.U;
    std::string inletVal;
    if (field == "U") inletVal = fmt("uniform (%.6g 0 0)", U);
    else if (field == "k") inletVal = fmt("uniform %.6g", m.flow.k());
    else if (field == "omega") inletVal = fmt("uniform %.6g", m.flow.omega());
    else if (field == "nuTilda") inletVal = fmt("uniform %.6g", m.flow.nuTilda());
    else if (field == "epsilon") inletVal = fmt("uniform %.6g", 0.09 * m.flow.k() * m.flow.omega());
    else inletVal = "uniform 0";
    switch (r) {
        case Role::Symmetry: return "type symmetryPlane;";
        case Role::Inlet:
            if (field == "p") return "type zeroGradient;";
            if (field == "nut") return "type calculated; value uniform 0;";
            return "type fixedValue; value " + inletVal + ";";
        case Role::Outlet:
            if (field == "p") return "type fixedValue; value uniform 0;";
            if (field == "nut") return "type calculated; value uniform 0;";
            if (field == "U") return "type inletOutlet; inletValue uniform (0 0 0); value " + inletVal + ";";
            return "type inletOutlet; inletValue " + inletVal + "; value " + inletVal + ";";
        case Role::ZeroGrad:
        case Role::Slip:
            // The paper's "zero gradient" tunnel walls: zero gradient for every quantity except no flow through the wall
            // (a pure zeroGradient velocity lets air enter through the sides and diverges on bluff cars).
            if (field == "U") return "type slip;";
            if (field == "nut") return "type calculated; value uniform 0;";
            return "type zeroGradient;";
        case Role::Moving:
        case Role::NoSlipWall:
        case Role::Vehicle:
            if (field == "U") {
                if (r == Role::Moving) return fmt("type fixedValue; value uniform (%.6g 0 0);", U);
                return "type noSlip;";
            }
            if (field == "p") return "type zeroGradient;";
            if (field == "k") return "type kqRWallFunction; value " + inletVal + ";";
            if (field == "omega") return "type omegaWallFunction; value " + inletVal + ";";
            if (field == "epsilon") return "type epsilonWallFunction; value " + inletVal + ";";
            if (field == "nut") return "type nutUSpaldingWallFunction; value uniform 0;";
            if (field == "nuTilda") return "type fixedValue; value uniform 0;";
            return "type zeroGradient;";
    }
    return "type zeroGradient;";
}

static std::string fieldFile(const std::string& field, const CaseModel& m) {
    bool vec = field == "U";
    std::string dims = field == "U" ? "[0 1 -1 0 0 0 0]" : field == "p" ? "[0 2 -2 0 0 0 0]" : field == "k" ? "[0 2 -2 0 0 0 0]"
                     : field == "omega" ? "[0 0 -1 0 0 0 0]" : field == "epsilon" ? "[0 2 -3 0 0 0 0]" : "[0 2 -1 0 0 0 0]";
    std::string internal;
    if (field == "U") internal = fmt("uniform (%.6g 0 0)", m.flow.U);
    else if (field == "k") internal = fmt("uniform %.6g", m.flow.k());
    else if (field == "omega") internal = fmt("uniform %.6g", m.flow.omega());
    else if (field == "epsilon") internal = fmt("uniform %.6g", 0.09 * m.flow.k() * m.flow.omega());
    else if (field == "nuTilda") internal = fmt("uniform %.6g", m.flow.nuTilda());
    else internal = "uniform 0";
    std::string s = header(vec ? "volVectorField" : "volScalarField", field.c_str(), "0");
    s += "dimensions      " + dims + ";\n\ninternalField   " + internal + ";\n\nboundaryField\n{\n";
    for (const PatchDef& p : patchDefs(m)) s += "    " + p.name + "\n    {\n        " + bc(field, p.role, m) + "\n    }\n";
    // rotating wall regions (wheels): exact patch names come before the catch-all of the vehicle
    if (field == "U")
        for (const Part& p : m.parts)
            for (const Rotation& r : p.rotations)
                s += fmt("    %s_%s\n    {\n        type rotatingWallVelocity; origin %s; axis %s; omega %.8g; value uniform (0 0 0);\n    }\n",
                         p.name.c_str(), r.region.c_str(), vstr(r.origin).c_str(), vstr(r.axis).c_str(), r.omega);
    s += "    " + allPartsRegex(m) + "\n    {\n        " + bc(field, Role::Vehicle, m) + "\n    }\n";
    s += "    \"proc.*\"\n    {\n        type processor;\n    }\n}\n";
    return s;
}

static std::string blockMeshDict(const CaseModel& m) {
    const V3 &a = m.domain.lo, &b = m.domain.hi;
    std::string s = header("dictionary", "blockMeshDict");
    s += "scale 1;\n\nvertices\n(\n";
    V3 v[8] = {{a.x, a.y, a.z}, {b.x, a.y, a.z}, {b.x, b.y, a.z}, {a.x, b.y, a.z}, {a.x, a.y, b.z}, {b.x, a.y, b.z}, {b.x, b.y, b.z}, {a.x, b.y, b.z}};
    for (auto& p : v) s += "    " + vstr(p) + "\n";
    s += ");\n\nblocks\n(\n" + fmt("    hex (0 1 2 3 4 5 6 7) (%d %d %d) simpleGrading (1 1 1)\n", m.domain.nx, m.domain.ny, m.domain.nz) + ");\n\nedges\n(\n);\n\nboundary\n(\n";
    for (const PatchDef& p : patchDefs(m)) s += "    " + p.name + "\n    {\n        type " + p.type + ";\n        faces\n        (\n            " + p.faces + "\n        );\n    }\n";
    s += ");\n";
    return s;
}

static std::string snappyDict(const CaseModel& m) {
    std::string s = header("dictionary", "snappyHexMeshDict");
    s += fmt("castellatedMesh true;\nsnap            true;\naddLayers       %s;\n\ngeometry\n{\n", m.mesh.layers ? "true" : "false");
    for (const Part& p : m.parts) s += "    " + p.name + "\n    {\n        type triSurfaceMesh;\n        file \"" + p.name + ".obj\";\n    }\n";
    for (const RefBox& b : m.boxes) s += "    " + sanitizeName(b.name) + "\n    {\n        type searchableBox;\n        min " + vstr(b.lo) + ";\n        max " + vstr(b.hi) + ";\n    }\n";
    s += "}\n\ncastellatedMeshControls\n{\n    maxLocalCells 20000000;\n    maxGlobalCells 200000000;\n    minRefinementCells 10;\n    maxLoadUnbalance 0.10;\n";
    s += fmt("    nCellsBetweenLevels %d;\n\n    features\n    (\n", m.mesh.nCellsBetweenLevels);
    if (m.mesh.featureLevel > 0)
        for (const Part& p : m.parts) s += fmt("        { file \"%s.eMesh\"; level %d; }\n", p.name.c_str(), m.mesh.featureLevel);
    s += "    );\n\n    refinementSurfaces\n    {\n";
    for (const Part& p : m.parts) s += fmt("        %s\n        {\n            level (%d %d);\n            patchInfo { type wall; }\n        }\n", p.name.c_str(), p.levelMin, p.levelMax);
    s += fmt("    }\n\n    resolveFeatureAngle %.6g;\n\n    refinementRegions\n    {\n", m.mesh.resolveFeatureAngle);
    for (const RefBox& b : m.boxes) s += fmt("        %s\n        {\n            mode inside;\n            levels ((1E15 %d));\n        }\n", sanitizeName(b.name).c_str(), b.level);
    s += "    }\n\n    locationInMesh " + vstr(m.mesh.locationInMesh) + ";\n    allowFreeStandingZoneFaces false;\n}\n\n";
    s += "snapControls\n{\n    nSmoothPatch 3;\n    tolerance 2.0;\n    nSolveIter 50;\n    nRelaxIter 5;\n    nFeatureSnapIter 10;\n"
         "    implicitFeatureSnap true;\n    explicitFeatureSnap " + std::string(m.mesh.featureLevel > 0 ? "true" : "false") + ";\n    multiRegionFeatureSnap false;\n}\n\n";
    const bool absLayers = m.mesh.firstLayer > 0;   // 0.6.3: wall-resolved layers from an absolute first cell (y+ ~ 1)
    s += std::string("addLayersControls\n{\n    relativeSizes ") + (absLayers ? "false" : "true") + ";\n    layers\n    {\n";
    std::string layerRegex = allPartsRegex(m);
    if (m.mesh.groundLayers && m.domain.ground != GroundBC::Slip && m.domain.ground != GroundBC::ZeroGradient)
        layerRegex = "\"(lowerWall|" + layerRegex.substr(2);   // 0.6.4: "(lowerWall|car).*" as the motorBike tutorial does
    s += fmt("        %s\n        {\n            nSurfaceLayers %d;\n        }\n    }\n", layerRegex.c_str(), m.mesh.nLayers);
    if (absLayers)
        s += fmt("    expansionRatio %.6g;\n    firstLayerThickness %.6g;\n    minThickness %.6g;\n    nGrow 0;\n    featureAngle 180;\n    slipFeatureAngle 30;\n"
                 "    nRelaxIter 5;\n    nSmoothSurfaceNormals 1;\n    nSmoothNormals 3;\n    nSmoothThickness 10;\n    maxFaceThicknessRatio 0.5;\n"
                 "    maxThicknessToMedialRatio 0.6;\n    minMedialAxisAngle 90;\n    nBufferCellsNoExtrude 0;\n    nLayerIter 50;\n    nRelaxedIter 20;\n}\n\n",
                 m.mesh.expansion, m.mesh.firstLayer, 0.5 * m.mesh.firstLayer);
    else
    s += fmt("    expansionRatio %.6g;\n    finalLayerThickness %.6g;\n    minThickness 0.1;\n    nGrow 0;\n    featureAngle 130;\n    slipFeatureAngle 30;\n"
             "    nRelaxIter 3;\n    nSmoothSurfaceNormals 1;\n    nSmoothNormals 3;\n    nSmoothThickness 10;\n    maxFaceThicknessRatio 0.5;\n"
             "    maxThicknessToMedialRatio 0.3;\n    minMedialAxisAngle 90;\n    nBufferCellsNoExtrude 0;\n    nLayerIter 50;\n    nRelaxedIter 20;\n}\n\n",
             m.mesh.expansion, m.mesh.finalLayer);
    s += "meshQualityControls\n{\n    maxNonOrtho 65;\n    maxBoundarySkewness 20;\n    maxInternalSkewness 4;\n    maxConcave 80;\n    minVol 1e-13;\n"
         "    minTetQuality 1e-15;\n    minArea -1;\n    minTwist 0.02;\n    minDeterminant 0.001;\n    minFaceWeight 0.05;\n    minVolRatio 0.01;\n"
         "    minTriangleTwist -1;\n    nSmoothScale 4;\n    errorReduction 0.75;\n    relaxed\n    {\n        maxNonOrtho 75;\n    }\n}\n\n"
         "writeFlags\n(\n    scalarLevels\n    layerSets\n    layerFields\n);\n\nmergeTolerance 1e-6;\n";
    return s;
}

static std::string functionsFile(const CaseModel& m, bool les) {
    const char* sfx = les ? "LES" : "";
    std::string patches = "(\"" + forcePatchRegex(m) + "\")";
    std::string s = header("dictionary", les ? "functionsLES" : "functions");
    // forces + coefficients on the whole vehicle
    s += fmt("forceCoeffs%s\n{\n    type            forceCoeffs;\n    libs            (forces);\n    writeControl    timeStep;\n    writeInterval   1;\n"
             "    log             false;\n    patches         %s;\n    rho             rhoInf;\n    rhoInf          %.6g;\n"
             "    CofR            %s;\n    liftDir         (0 0 1);\n    dragDir         (1 0 0);\n    pitchAxis       (0 1 0);\n"
             "    magUInf         %.6g;\n    lRef            %.6g;\n    Aref            %.6g;\n}\n\n",
             sfx, patches.c_str(), m.flow.rho, vstr(m.ref.CofR).c_str(), m.flow.U, m.ref.lRef, m.ref.Aref);
    s += fmt("forces%s\n{\n    type            forces;\n    libs            (forces);\n    writeControl    timeStep;\n    writeInterval   1;\n"
             "    log             false;\n    patches         %s;\n    rho             rhoInf;\n    rhoInf          %.6g;\n    CofR            %s;\n}\n\n",
             sfx, patches.c_str(), m.flow.rho, vstr(m.ref.CofR).c_str());
    // per-region breakdown (e.g. wing, fairing, rider)
    int n = 0;
    for (const Part& p : m.parts) {
        if (!p.inForces || !p.mesh) continue;
        for (const std::string& r : p.mesh->regions) {
            if (++n > 24) break;
            s += fmt("forces%s_%s_%s\n{\n    type            forces;\n    libs            (forces);\n    writeControl    timeStep;\n    writeInterval   %d;\n"
                     "    log             false;\n    patches         (%s_%s);\n    rho             rhoInf;\n    rhoInf          %.6g;\n    CofR            %s;\n}\n\n",
                     sfx, p.name.c_str(), r.c_str(), 10, p.name.c_str(), r.c_str(), m.flow.rho, vstr(m.ref.CofR).c_str());
        }
    }
    if (les) {
        s += fmt("fieldAverage1\n{\n    type            fieldAverage;\n    libs            (fieldFunctionObjects);\n    writeControl    writeTime;\n"
                 "    timeStart       %.6g;\n    fields\n    (\n        U { mean on; prime2Mean off; base time; }\n        p { mean on; prime2Mean off; base time; }\n    );\n}\n\n",
                 m.solver.avgStart);
    }
    // surfaces (and the Q field they need) are sampled m.post.frames times per run, so the results can be played back
    int steps = les ? (int)std::lround(m.solver.endTime / std::max(1e-12, m.solver.dt)) : m.solver.steadyIters;
    int every = std::max(1, steps / std::max(1, m.post.frames));
    std::string ctl = fmt("    executeControl  timeStep;\n    executeInterval %d;\n    writeControl    timeStep;\n    writeInterval   %d;\n", every, every);
    // Q is computed at the sampling steps but written only with the fields (else every sample adds a time folder)
    s += "Q1\n{\n    type            Q;\n    libs            (fieldFunctionObjects);\n" + fmt("    executeControl  timeStep;\n    executeInterval %d;\n", every) +
         "    writeControl    writeTime;\n}\n\n";
    if (les)   // vorticity (x component on the centre plane, like a DDES study's middle panel), at the sampling steps
        s += "vorticity1\n{\n    type            vorticity;\n    libs            (fieldFunctionObjects);\n" + fmt("    executeControl  timeStep;\n    executeInterval %d;\n", every) +
             "    writeControl    writeTime;\n}\n\n";
    s += "yPlus1\n{\n    type            yPlus;\n    libs            (fieldFunctionObjects);\n    executeControl  writeTime;\n    writeControl    writeTime;\n}\n\n";
    std::string fields = les ? "(p U Q vorticity UMean pMean)" : "(p U Q)";
    s += "surfaces\n{\n    type            surfaces;\n    libs            (sampling);\n" + ctl +
         ""
         "    surfaceFormat   vtk;\n    formatOptions\n    {\n        vtk\n        {\n            format binary;\n            legacy true;\n        }\n    }\n"
         "    fields          " + fields + ";\n    interpolationScheme cellPoint;\n\n    surfaces\n    {\n";
    s += "        vehicle\n        {\n            type        patch;\n            patches     " + patches + ";\n            interpolate false;\n        }\n";
    auto plane = [&](const char* name, V3 pt, V3 nrm) {
        s += fmt("        %s\n        {\n            type        cuttingPlane;\n            planeType   pointAndNormal;\n"
                 "            pointAndNormalDict\n            {\n                point  %s;\n                normal %s;\n            }\n"
                 "            interpolate true;\n        }\n", name, vstr(pt).c_str(), vstr(nrm).c_str());
    };
    plane("planeY", V3(0, (float)m.post.cutY, 0), V3(0, 1, 0));
    plane("planeZ", V3(0, 0, (float)m.post.cutZ), V3(0, 0, 1));
    plane("planeX", V3((float)m.post.cutX, 0, 0), V3(1, 0, 0));
    s += fmt("        isoQ\n        {\n            type        isoSurface;\n            isoField    Q;\n            isoValue    %.6g;\n"
             "            interpolate true;\n            regularise  true;\n            bounds      %s %s;\n        }\n",
             m.post.qIso, vstr(m.domain.lo + V3(0.01f, 0.01f, 0.001f)).c_str(), vstr(m.domain.hi - V3(0.01f, 0.01f, 0.01f)).c_str());
    s += "    }\n}\n";
    return s;
}

// Mesh view after snappyHexMesh: the cells cut by the centre plane and the vehicle's surface mesh, as polygons.
// Run with: postProcess -dict system/meshSlices -time 0
static std::string meshSlicesFile(const CaseModel& m) {
    std::string patches = "(\"" + forcePatchRegex(m) + "\")";
    std::string s = header("dictionary", "meshSlices", "system");
    s += "functions\n{\n    meshSlices\n    {\n        type            surfaces;\n        libs            (sampling);\n        surfaceFormat   vtk;\n"
         "        formatOptions { vtk { format binary; legacy true; } }\n        fields          (p);\n        interpolationScheme cell;\n        surfaces\n        {\n";
    s += fmt("            meshY\n            {\n                type        cuttingPlane;\n                planeType   pointAndNormal;\n"
             "                pointAndNormalDict { point (0 %.6g 0); normal (0 1 0); }\n                interpolate false;\n            }\n", m.post.cutY);
    s += "            meshFloor\n            {\n                type        patch;\n                patches     (lowerWall);\n                interpolate false;\n            }\n";
    s += "            meshVehicle\n            {\n                type        patch;\n                patches     " + patches + ";\n                interpolate false;\n            }\n";
    s += "        }\n    }\n}\n";
    return s;
}

// the steady fields are written 20 times in a run (every 25 of 500 iterations), all kept
int steadyWriteEvery(const CaseModel& m) { return std::max(1, m.solver.steadyIters / 20); }

static std::string controlDictSteady(const CaseModel& m) {
    std::string s = header("dictionary", "controlDict", "system");
    s += fmt("application     simpleFoam;\nstartFrom       latestTime;\nstartTime       0;\nstopAt          endTime;\nendTime         %d;\n"
             "deltaT          1;\nwriteControl    timeStep;\nwriteInterval   %d;\npurgeWrite      0;\nwriteFormat     ascii;\nwritePrecision  8;\n"
             "writeCompression off;\ntimeFormat      general;\ntimePrecision   8;\nrunTimeModifiable true;\n\nfunctions\n{\n    #include \"functions\"\n}\n",
             m.solver.steadyIters, steadyWriteEvery(m));
    return s;
}
// a short LES still writes its fields at the end (streamlines and ParaView need them)
static int lesWriteEvery(const CaseModel& m) {
    int steps = std::max(1, (int)std::lround(m.solver.endTime / std::max(1e-12, m.solver.dt)));
    return std::min(std::max(1, m.solver.writeEvery), steps);
}
static std::string controlDictLes(const CaseModel& m) {
    std::string s = header("dictionary", "controlDict", "system");
    s += fmt("application     pisoFoam;\nstartFrom       latestTime;\nstartTime       0;\nstopAt          endTime;\nendTime         %.8g;\n"
             "deltaT          %.8g;\nwriteControl    timeStep;\nwriteInterval   %d;\npurgeWrite      0;\nwriteFormat     ascii;\nwritePrecision  8;\n"
             "writeCompression off;\ntimeFormat      general;\ntimePrecision   8;\nrunTimeModifiable true;\n\nfunctions\n{\n    #include \"functionsLES\"\n}\n",
             m.solver.endTime, m.solver.dt, lesWriteEvery(m));
    return s;
}

static std::string fvSchemesSteady(const CaseModel& m) {
    std::string conv = m.solver.upwind ? "bounded Gauss upwind" : "bounded Gauss linearUpwindV grad(U)";
    std::string s = header("dictionary", "fvSchemes", "system");
    s += "ddtSchemes\n{\n    default         steadyState;\n}\n\ngradSchemes\n{\n    default         Gauss linear;\n    grad(U)         cellLimited Gauss linear 1;\n}\n\n";
    s += "divSchemes\n{\n    default         none;\n    div(phi,U)      " + conv + ";\n    div(phi,k)      bounded Gauss upwind;\n"
         "    div(phi,omega)  bounded Gauss upwind;\n    div(phi,epsilon) bounded Gauss upwind;\n    div(phi,nuTilda) bounded Gauss upwind;\n"
         "    div((nuEff*dev2(T(grad(U))))) Gauss linear;\n}\n\n";
    s += "laplacianSchemes\n{\n    default         Gauss linear limited corrected 0.33;\n}\n\ninterpolationSchemes\n{\n    default         linear;\n}\n\n"
         "snGradSchemes\n{\n    default         limited corrected 0.33;\n}\n\nwallDist\n{\n    method          meshWave;\n}\n";
    return s;
}
static std::string fvSchemesLes(const CaseModel& m) {
    std::string conv = m.solver.upwind ? "Gauss upwind" : "Gauss LUST unlimitedGrad(U)";
    std::string s = header("dictionary", "fvSchemes", "system");
    s += "ddtSchemes\n{\n    default         backward;\n}\n\ngradSchemes\n{\n    default         Gauss linear;\n    grad(nuTilda)   cellLimited Gauss linear 1;\n    grad(U)         cellLimited Gauss linear 1;\n}\n\n";
    s += "divSchemes\n{\n    default         none;\n    div(phi,U)      " + conv + ";\n    div(phi,k)      Gauss limitedLinear 1;\n"
         "    div(phi,nuTilda) Gauss limitedLinear 1;\n    div((nuEff*dev2(T(grad(U))))) Gauss linear;\n}\n\n";
    s += "laplacianSchemes\n{\n    default         Gauss linear limited corrected 0.33;\n}\n\ninterpolationSchemes\n{\n    default         linear;\n}\n\n"
         "snGradSchemes\n{\n    default         limited corrected 0.33;\n}\n\nwallDist\n{\n    method          meshWave;\n}\n";
    return s;
}
static std::string fvSolutionSteady() {
    std::string s = header("dictionary", "fvSolution", "system");
    s += "solvers\n{\n    p\n    {\n        solver          GAMG;\n        smoother        GaussSeidel;\n        tolerance       1e-7;\n        relTol          0.05;\n    }\n\n"
         "    Phi\n    {\n        $p;\n    }\n\n    \"(U|k|omega|epsilon|nuTilda)\"\n    {\n        solver          smoothSolver;\n        smoother        GaussSeidel;\n"
         "        tolerance       1e-8;\n        relTol          0.1;\n        nSweeps         1;\n    }\n}\n\n"
         "SIMPLE\n{\n    nNonOrthogonalCorrectors 0;\n    consistent      yes;\n    residualControl\n    {\n        p               1e-5;\n        U               1e-6;\n"
         "        \"(k|omega|epsilon|nuTilda)\" 1e-6;\n    }\n}\n\npotentialFlow\n{\n    nNonOrthogonalCorrectors 10;\n}\n\n"
         "relaxationFactors\n{\n    equations\n    {\n        U               0.9;\n        \".*\"            0.7;\n    }\n}\n";
    return s;
}
// PBiCGStab for the velocity: Gauss-Seidel sweeps diverged in the first step at a Courant number of 12 (LUST)
static std::string fvSolutionLes() {
    std::string s = header("dictionary", "fvSolution", "system");
    s += "solvers\n{\n    p\n    {\n        solver          GAMG;\n        smoother        GaussSeidel;\n        tolerance       1e-6;\n        relTol          0.05;\n    }\n\n"
         "    pFinal\n    {\n        $p;\n        relTol          0;\n    }\n\n    \"(U|k|nuTilda)\"\n    {\n        solver          PBiCGStab;\n        preconditioner  DILU;\n"
         "        tolerance       1e-6;\n        relTol          0;\n    }\n}\n\n"
         "PISO\n{\n    nCorrectors     3;\n    nNonOrthogonalCorrectors 1;\n    pRefCell        0;\n    pRefValue       0;\n}\n";
    return s;
}
static std::string turbulenceRas(const CaseModel& m) {
    std::string s = header("dictionary", "turbulenceProperties", "constant");
    s += fmt("simulationType  RAS;\n\nRAS\n{\n    RASModel        %s;\n    turbulence      on;\n    printCoeffs     on;\n}\n", rasName(m.solver.ras));
    return s;
}
static std::string turbulenceLes(const CaseModel& m) {
    std::string s = header("dictionary", "turbulenceProperties", "constant");
    s += fmt("simulationType  LES;\n\nLES\n{\n    LESModel        %s;\n    turbulence      on;\n    printCoeffs     on;\n", lesName(m.solver.les));
    if (m.solver.les == LesModel::Smagorinsky)
        s += "    delta           vanDriest;\n    vanDriestCoeffs\n    {\n        delta           cubeRootVol;\n        cubeRootVolCoeffs\n        {\n            deltaCoeff 1;\n        }\n"
             "        Aplus           26;\n        Cdelta          0.158;\n        calcInterval    1;\n    }\n";
    else
        s += "    delta           cubeRootVol;\n";
    s += "    cubeRootVolCoeffs\n    {\n        deltaCoeff      1;\n    }\n    SmagorinskyCoeffs\n    {\n        Ck              0.094;\n        Ce              1.048;\n    }\n}\n";
    return s;
}
static std::string decomposeDict(const CaseModel& m, int n) {
    std::string s = header("dictionary", "decomposeParDict", "system");
    int meth = m.solver.decompMethod;
    const int* d = m.solver.decompN;
    if (meth != 0 && d[0] * d[1] * d[2] != n) meth = 0;   // inconsistent split: fall back to scotch
    const char* names[] = {"scotch", "hierarchical", "simple"};
    s += fmt("numberOfSubdomains %d;\n\nmethod          %s;\n", n, names[meth]);
    if (meth == 1) s += fmt("\nhierarchicalCoeffs\n{\n    n               (%d %d %d);\n    order           %s;\n}\n", d[0], d[1], d[2], m.solver.decompOrder.c_str());
    if (meth == 2) s += fmt("\nsimpleCoeffs\n{\n    n               (%d %d %d);\n}\n", d[0], d[1], d[2]);
    return s;
}
static std::string featureDict(const CaseModel& m) {
    std::string s = header("dictionary", "surfaceFeatureExtractDict", "system");
    for (const Part& p : m.parts)
        s += p.name + ".obj\n{\n    extractionMethod    extractFromSurface;\n    includedAngle       150;\n    subsetFeatures\n    {\n        nonManifoldEdges no;\n        openEdges yes;\n    }\n    writeObj            no;\n}\n\n";
    return s;
}

static bool writeReplicaCase(const CaseModel& m, const std::string& out, const WriteOptions& opt, std::string& err);

bool writeFoamCase(const CaseModel& m, const std::string& out, const WriteOptions& opt, std::string& err) {
    if (m.replica()) return writeReplicaCase(m, out, opt, err);
    std::string v = m.validate();
    if (!v.empty()) { err = v; return false; }
    if (!util::makeDirs(out)) { err = "Cannot create " + out; return false; }
    std::string sys = util::join(out, "system"), con = util::join(out, "constant"), tri = util::join(con, "triSurface"), zero = util::join(out, "0.orig");
    util::makeDirs(sys); util::makeDirs(tri); util::makeDirs(zero);
    bool ok = true;
    try {
        for (const Part& p : m.parts) saveObj(*p.mesh, util::join(tri, p.name + ".obj"), p.transform());
    } catch (std::exception& e) { err = e.what(); return false; }
    ok &= util::writeText(util::join(sys, "blockMeshDict"), blockMeshDict(m));
    ok &= util::writeText(util::join(sys, "snappyHexMeshDict"), snappyDict(m));
    ok &= util::writeText(util::join(sys, "surfaceFeatureExtractDict"), featureDict(m));
    ok &= util::writeText(util::join(sys, "decomposeParDict"), decomposeDict(m, std::max(1, opt.nProcs)));
    ok &= util::writeText(util::join(sys, "functions"), functionsFile(m, false));
    ok &= util::writeText(util::join(sys, "functionsLES"), functionsFile(m, true));
    ok &= util::writeText(util::join(sys, "meshSlices"), meshSlicesFile(m));
    ok &= util::writeText(util::join(sys, "controlDict"), controlDictSteady(m));
    ok &= util::writeText(util::join(sys, "fvSchemes"), fvSchemesSteady(m));
    ok &= util::writeText(util::join(sys, "fvSolution"), fvSolutionSteady());
    // LES files kept beside, used by the LES stage
    std::string lesDir = util::join(out, "lesFiles");
    ok &= util::writeText(util::join(lesDir, "controlDict"), controlDictLes(m));
    ok &= util::writeText(util::join(lesDir, "fvSchemes"), fvSchemesLes(m));
    ok &= util::writeText(util::join(lesDir, "fvSolution"), fvSolutionLes());
    ok &= util::writeText(util::join(lesDir, "turbulenceProperties"), turbulenceLes(m));
    ok &= util::writeText(util::join(con, "turbulenceProperties"), turbulenceRas(m));
    ok &= util::writeText(util::join(con, "transportProperties"),
                          header("dictionary", "transportProperties", "constant") + fmt("transportModel  Newtonian;\n\nnu              %.6g;\n", m.flow.nu));
    const char* fields[] = {"U", "p", "k", "omega", "nut", "nuTilda"};
    for (const char* f : fields) ok &= util::writeText(util::join(zero, f), fieldFile(f, m));
    ok &= util::writeText(util::join(out, "case.foam"), "");
    ok &= util::writeText(util::join(out, "4dcase_cfd.json"), m.toJson());
    // A plain shell script so the case can be run by hand too
    std::string ar = "#!/bin/sh\n# Written by 4D CASE CFD. Run inside an OpenFOAM v2306+ environment.\ncd ${0%/*} || exit 1\n. ${WM_PROJECT_DIR:?}/bin/tools/RunFunctions\n";
    if (m.mesh.featureLevel > 0) ar += "runApplication surfaceFeatureExtract\n";
    ar += "runApplication blockMesh\n";
    if (opt.nProcs > 1)
        ar += "runApplication decomposePar -force\nrunParallel snappyHexMesh -overwrite\nrestore0Dir -processor\nrunParallel checkMesh\nrunParallel potentialFoam\nrunParallel simpleFoam\n"
              "runApplication reconstructParMesh -constant\nrunApplication reconstructPar\n";
    else
        ar += "runApplication snappyHexMesh -overwrite\nrestore0Dir\nrunApplication checkMesh\nrunApplication potentialFoam\nrunApplication simpleFoam\n";
    ok &= util::writeText(util::join(out, "Allrun"), ar);
    if (!ok) err = "Could not write all case files to " + out;
    return ok;
}

// DDES start: the Spalart-Allmaras working variable takes the converged RANS eddy viscosity, nuTilda = nut (away from
// walls nut = nuTilda fv1 with fv1 -> 1). The new file is nuTilda's header and boundary conditions (as in 0.orig) with
// the internal values of the RANS nut.
static bool nuTildaFromNut(const std::string& timeDir, std::string& err) {
    std::string nut = util::readText(util::join(timeDir, "nut")), nt = util::readText(util::join(timeDir, "nuTilda"));
    size_t a = nut.find("internalField"), b = nut.find("boundaryField", a == std::string::npos ? 0 : a);
    size_t c = nt.find("internalField"), d = nt.find("boundaryField", c == std::string::npos ? 0 : c);
    if (a == std::string::npos || b == std::string::npos || c == std::string::npos || d == std::string::npos) {
        err = "Cannot read nut / nuTilda in " + timeDir;
        return false;
    }
    if (!util::writeText(util::join(timeDir, "nuTilda"), nt.substr(0, c) + nut.substr(a, b - a) + nt.substr(d))) {
        err = "Cannot write nuTilda in " + timeDir;
        return false;
    }
    return true;
}

// The other steady times go to RANS/ beside them (OpenFOAM reads only folders named by a number): the LES starts from its
// latest time, so a steady time left here (760 of 800, say) would be taken as its start and end it at once.
static bool stashSteadyTimes(const std::string& root, std::string& err) {
    for (const std::string& d : util::listDir(root, true, false)) {
        char* e; double t = strtod(d.c_str(), &e);
        if (d.empty() || *e != 0 || t <= 0) continue;
        std::string keep = util::join(root, "RANS"), dst = util::join(keep, d);
        util::makeDirs(keep);
        util::removeTree(dst);
        if (!MoveFileW(util::widen(util::join(root, d)).c_str(), util::widen(dst).c_str())) {
            err = "Cannot move the steady time " + d + " to " + keep;
            return false;
        }
    }
    return true;
}

bool writeLesStage(const CaseModel& m, const std::string& out, std::string& err) {
    std::string lesDir = util::join(out, "lesFiles");
    bool ok = true;
    ok &= util::copyFile(util::join(lesDir, "controlDict"), util::join(out, "system\\controlDict"));
    ok &= util::copyFile(util::join(lesDir, "fvSchemes"), util::join(out, "system\\fvSchemes"));
    ok &= util::copyFile(util::join(lesDir, "fvSolution"), util::join(out, "system\\fvSolution"));
    ok &= util::copyFile(util::join(lesDir, "turbulenceProperties"), util::join(out, "constant\\turbulenceProperties"));
    // in every processor directory (or the case itself): latest steady time -> 0
    std::vector<std::string> roots;
    for (const std::string& d : util::listDir(out, true, false))
        if (util::startsWith(d, "processor")) roots.push_back(util::join(out, d));
    if (roots.empty()) roots.push_back(out);
    for (const std::string& r : roots) {
        double best = -1; std::string bestDir;
        for (const std::string& d : util::listDir(r, true, false)) {
            char* e; double t = strtod(d.c_str(), &e);
            if (*e == 0 && t > best) { best = t; bestDir = d; }
        }
        if (best <= 0 && util::fileExists(util::join(util::join(r, "0"), "U")) && util::fileExists(util::join(util::join(r, "0"), "nut")))
            continue;   // 0.5.17: already switched (an LES that stopped before its first write starts again from the same fields)
        if (best <= 0) { err = "No converged RANS result to start the LES from in " + r; return false; }
        std::string z = util::join(r, "0"), src = util::join(r, bestDir);
        // keep nuTilda (DDES needs it) from the initial directory
        if (util::fileExists(util::join(z, "nuTilda")) && !util::fileExists(util::join(src, "nuTilda")))
            util::copyFile(util::join(z, "nuTilda"), util::join(src, "nuTilda"));
        util::removeTree(z);
        util::removeTree(util::join(src, "uniform"));
        std::error_code ec;
        if (!MoveFileW(util::widen(src).c_str(), util::widen(z).c_str())) { err = "Cannot rename " + src + " to 0"; return false; }
        if (m.solver.les == LesModel::SpalartAllmarasDDES && !m.replica() && util::fileExists(util::join(z, "nut")) &&
            util::fileExists(util::join(z, "nuTilda")) && !nuTildaFromNut(z, err))
            return false;
        if (!stashSteadyTimes(r, err)) return false;
    }
    if (!stashSteadyTimes(out, err)) return false;   // RANS times already collected from the processor folders
    if (!ok) err = "Could not copy the LES control files";
    return ok;
}

// ============================================================== benchmark replica
// The source case's own dictionaries, made to run with OpenFOAM v2606 on Windows:
//  - momentumTransport (OpenFOAM 8) -> turbulenceProperties (RASModel / LESModel keys)
//  - controlDict: our function objects (forces, coefficients, surfaces, Q), ascii with 10 digits
//    (6-digit ascii is coarser than snappyHexMesh's merge tolerance and is refused), our decomposition
//  - the geometry written from the loaded (and possibly moved) parts under the file name the case expects
static std::string replaceBlock(const std::string& text, const std::string& key, const std::string& replacement) {
    // find "key" followed by "{" at depth 0 and replace through the matching "}"
    size_t p = 0;
    while ((p = text.find(key, p)) != std::string::npos) {
        bool startOk = p == 0 || isspace((unsigned char)text[p - 1]);
        size_t q = p + key.size();
        while (q < text.size() && isspace((unsigned char)text[q])) ++q;
        if (startOk && q < text.size() && text[q] == '{') {
            int depth = 0;
            size_t e = q;
            for (; e < text.size(); ++e) {
                if (text[e] == '{') ++depth;
                else if (text[e] == '}' && --depth == 0) break;
            }
            return text.substr(0, p) + replacement + text.substr(std::min(text.size(), e + 1));
        }
        p = q;
    }
    return text + "\n" + replacement + "\n";
}
static std::string removeEntryList(const std::string& text, const std::string& key) {
    // remove "key ( ... );" (e.g. cacheTemporaryObjects)
    size_t p = text.find(key);
    if (p == std::string::npos) return text;
    size_t q = text.find('(', p);
    if (q == std::string::npos) return text;
    int depth = 0;
    size_t e = q;
    for (; e < text.size(); ++e) {
        if (text[e] == '(') ++depth;
        else if (text[e] == ')' && --depth == 0) break;
    }
    size_t semi = text.find(';', e);
    return text.substr(0, p) + text.substr(semi == std::string::npos ? text.size() : semi + 1);
}
static std::string setEntry(const std::string& text, const std::string& key, const std::string& value) {
    // (no regex_replace: a value starting with digits would be read as a group number, e.g. "$3" + "500")
    std::regex re("(^|\\n)(\\s*)" + key + "(\\s+)([^;\\n]*);");
    std::smatch mm;
    if (std::regex_search(text, mm, re)) {
        size_t vpos = (size_t)mm.position(4), vlen = (size_t)mm.length(4);
        return text.substr(0, vpos) + value + text.substr(vpos + vlen);
    }
    // insert after the FoamFile header
    size_t h = text.find("FoamFile");
    size_t e = h == std::string::npos ? 0 : text.find('}', h) + 1;
    return text.substr(0, e) + "\n" + key + " " + value + ";\n" + text.substr(e);
}
static std::string toTurbulenceProperties(std::string t) {
    t = std::regex_replace(t, std::regex("object(\\s+)momentumTransport;"), "object$1turbulenceProperties;");
    bool les = t.find("simulationType") != std::string::npos && std::regex_search(t, std::regex("simulationType\\s+LES"));
    std::regex modelKey("(\\n\\s*)model(\\s+\\w+\\s*;)");
    if (!std::regex_search(t, std::regex("(RASModel|LESModel)\\s"))) t = std::regex_replace(t, modelKey, les ? "$1LESModel$2" : "$1RASModel$2", std::regex_constants::format_first_only);
    return t;
}
static std::string controlDictFor(std::string t, const char* functionsFile, double endTime, double deltaT, double writeEvery, bool les) {
    // the tutorial's blended convection scheme reads a field that this function object calculates: it stays (0.2.3)
    const char* keep = "#include \"stabilizationSchemes\"";
    std::string kept = t.find(keep) == std::string::npos ? "" : std::string("\n    ") + keep;
    t = replaceBlock(t, "functions", std::string("functions\n{\n    #include \"") + functionsFile + "\"" + kept + "\n}");
    t = removeEntryList(t, "cacheTemporaryObjects");
    t = setEntry(t, "writeFormat", "ascii");
    t = setEntry(t, "writePrecision", "10");
    t = setEntry(t, "writeCompression", "off");
    t = setEntry(t, "startFrom", les ? "startTime" : "latestTime");
    t = setEntry(t, "endTime", fmt("%.10g", endTime));
    if (les) t = setEntry(t, "deltaT", fmt("%.10g", deltaT));
    t = setEntry(t, "writeControl", "timeStep");
    t = setEntry(t, "writeInterval", fmt("%.10g", writeEvery));
    t = setEntry(t, "purgeWrite", "0");   // every written time stays (peer review)
    return t;
}

static bool writeReplicaCase(const CaseModel& m, const std::string& out, const WriteOptions& opt, std::string& err) {
    std::string src = findCaseDir(m.sourceCase);
    if (src.empty()) { err = "The benchmark case files are missing: " + m.sourceCase; return false; }
    std::string lesSrc = util::join(util::parent(src), "lesFiles");
    bool hasLes = util::dirExists(lesSrc);
    if (!util::makeDirs(out)) { err = "Cannot create " + out; return false; }
    std::string sys = util::join(out, "system"), con = util::join(out, "constant"), tri = util::join(con, "triSurface");
    util::makeDirs(sys);
    util::makeDirs(util::join(out, "lesFiles"));
    bool ok = true;
    // system: everything except decomposition (ours) and the old function-object includes stay as files (unused)
    for (const std::string& f : util::listDir(util::join(src, "system"), false, true))
        if (!util::startsWith(f, "decomposeParDict")) ok &= util::copyFile(util::join(util::join(src, "system"), f), util::join(sys, f));
    for (const std::string& d : util::listDir(util::join(src, "system"), true, false))
        ok &= util::copyTree(util::join(util::join(src, "system"), d), util::join(sys, d));
    // constant: all but meshes and surfaces
    util::makeDirs(tri);
    for (const std::string& f : util::listDir(util::join(src, "constant"), false, true)) {
        std::string t = util::readText(util::join(util::join(src, "constant"), f));
        if (f == "momentumTransport") ok &= util::writeText(util::join(con, "turbulenceProperties"), toTurbulenceProperties(t));
        else ok &= util::writeText(util::join(con, f), t);
    }
    // initial conditions
    std::string zsrc = util::dirExists(util::join(src, "0.orig")) ? util::join(src, "0.orig") : util::join(src, "0");
    ok &= util::copyTree(zsrc, util::join(out, "0.orig"));
    // inlet speed changed in 4D CASE CFD: rewrite every (U0 0 0) vector in the initial conditions (inlet, internal
    // field, moving ground, outlet inletOutlet value, include/initialConditions) to the new speed
    if (m.caseU > 0 && std::fabs(m.flow.U - m.caseU) > 1e-9) {
        std::function<void(const std::string&)> walk = [&](const std::string& dir) {
            for (const std::string& d : util::listDir(dir, true, false)) walk(util::join(dir, d));
            for (const std::string& f : util::listDir(dir, false, true)) {
                std::string p = util::join(dir, f), t = util::readText(p), r;
                std::regex vec("\\(\\s*([-+0-9.eE]+)\\s+([-+0-9.eE]+)\\s+([-+0-9.eE]+)\\s*\\)");
                size_t last = 0;
                for (std::sregex_iterator it(t.begin(), t.end(), vec), e; it != e; ++it) {
                    double x = atof((*it)[1].str().c_str()), y = atof((*it)[2].str().c_str()), z = atof((*it)[3].str().c_str());
                    r += t.substr(last, (size_t)it->position(0) - last);
                    if (std::fabs(x - m.caseU) < 1e-9 * std::max(1.0, m.caseU) && y == 0 && z == 0) r += fmt("(%.10g 0 0)", m.flow.U);
                    else r += it->str(0);
                    last = (size_t)(it->position(0) + it->length(0));
                }
                r += t.substr(last);
                if (r != t) util::writeText(p, r);
            }
        };
        walk(util::join(out, "0.orig"));
    }
    // geometry as loaded (keeps the user's moves / rotations), same file names as the case expects
    try {
        for (const Part& p : m.parts) {
            std::string fn = p.foamFile.empty() ? p.name + ".obj" : p.foamFile;
            if (util::endsWith(util::lower(fn), ".gz")) fn = fn.substr(0, fn.size() - 3);
            if (!util::endsWith(util::lower(fn), ".obj")) fn = util::stem(fn) + ".obj";
            saveObj(*p.mesh, util::join(tri, fn), p.transform());
        }
    } catch (std::exception& e) { err = e.what(); return false; }
    // snappyHexMeshDict: v2606 spells one layer key differently (only read when layers are on)
    {
        std::string sh = util::readText(util::join(sys, "snappyHexMeshDict"));
        if (sh.find("minMedianAxisAngle") != std::string::npos && sh.find("minMedialAxisAngle") == std::string::npos)
            sh = util::replaceAll(sh, "minMedianAxisAngle", "minMedialAxisAngle");
        // the levels set in MESH settings (the case's own values unless the user changed them)
        auto setAfter = [&](const std::string& section, const std::string& name, const std::string& key, const std::string& value) {
            size_t s0 = sh.find(section);
            if (s0 == std::string::npos) return;
            std::regex nameRe("(^|[\\s\\{])\"?" + name + "\"?\\s*\\{");
            std::smatch mm;
            std::string tail = sh.substr(s0);
            if (!std::regex_search(tail, mm, nameRe)) return;
            size_t n0 = s0 + (size_t)mm.position(0);
            // the entry itself, at the start of a line (comments also contain the word "level")
            std::regex keyRe("\\n[ \\t]*" + key + "[ \\t(]");
            std::string rest = sh.substr(n0);
            if (!std::regex_search(rest, mm, keyRe)) return;
            size_t k = n0 + (size_t)mm.position(0) + mm.str(0).find(key);
            size_t semi = sh.find(';', k);
            if (semi == std::string::npos) return;
            sh = sh.substr(0, k) + key + " " + value + sh.substr(semi);
        };
        for (const Part& p : m.parts) setAfter("refinementSurfaces", p.name, "level", fmt("(%d %d)", p.levelMin, p.levelMax));
        for (const RefBox& b : m.boxes) setAfter("refinementRegions", b.name, "levels", fmt("((1E15 %d))", b.level));
        sh = setEntry(sh, "addLayers", m.mesh.layers ? "true" : "false");
        sh = setEntry(sh, "nCellsBetweenLevels", fmt("%d", m.mesh.nCellsBetweenLevels));
        ok &= util::writeText(util::join(sys, "snappyHexMeshDict"), sh);
    }
    ok &= util::writeText(util::join(sys, "decomposeParDict"), decomposeDict(m, std::max(1, opt.nProcs)));
    ok &= util::writeText(util::join(sys, "functions"), functionsFile(m, false));
    ok &= util::writeText(util::join(sys, "functionsLES"), functionsFile(m, true));
    ok &= util::writeText(util::join(sys, "meshSlices"), meshSlicesFile(m));
    std::string cd = util::readText(util::join(util::join(src, "system"), "controlDict"));
    ok &= util::writeText(util::join(sys, "controlDict"), controlDictFor(cd, "functions", m.solver.steadyIters, 1, m.solver.steadyIters, false));
    // LES stage files
    std::string lesOut = util::join(out, "lesFiles");
    if (hasLes) {
        std::string lcd = util::readText(util::join(lesSrc, "controlDict"));
        ok &= util::writeText(util::join(lesOut, "controlDict"), controlDictFor(lcd, "functionsLES", m.solver.endTime, m.solver.dt, lesWriteEvery(m), true));
        for (const char* f : {"fvSchemes", "fvSolution"})
            if (util::fileExists(util::join(lesSrc, f))) ok &= util::copyFile(util::join(lesSrc, f), util::join(lesOut, f));
        std::string tp = util::readText(util::join(lesSrc, "turbulenceProperties"));
        if (tp.empty()) tp = util::readText(util::join(lesSrc, "momentumTransport"));
        ok &= util::writeText(util::join(lesOut, "turbulenceProperties"), toTurbulenceProperties(tp));
    } else {
        ok &= util::writeText(util::join(lesOut, "controlDict"), controlDictLes(m));
        ok &= util::writeText(util::join(lesOut, "fvSchemes"), fvSchemesLes(m));
        ok &= util::writeText(util::join(lesOut, "fvSolution"), fvSolutionLes());
        ok &= util::writeText(util::join(lesOut, "turbulenceProperties"), turbulenceLes(m));
    }
    ok &= util::writeText(util::join(out, "case.foam"), "");
    ok &= util::writeText(util::join(out, "4dcase_cfd.json"), m.toJson());
    ok &= util::writeText(util::join(out, "README_benchmark.txt"),
                          "Replica of " + src + " written by 4D CASE CFD for OpenFOAM v2606 (Windows).\n"
                          "Same mesh settings, boundary conditions, schemes, solvers and turbulence models as the source.\n"
                          "Changed: function objects (system/functions*), decomposition, ascii output with 10 digits,\n"
                          "momentumTransport -> turbulenceProperties (OpenFOAM 8 -> v2606 keyword).\n");
    if (!ok) err = "Could not write all benchmark files to " + out;
    return ok;
}
bool applyGpuSolver(const std::string& caseDir) {
    // appended entries merge into the existing dictionaries (OpenFOAM keeps the tolerances, replaces the solver)
    const char* petsc =
        "\n// 4D CASE CFD: GPU pressure solver (petsc4Foam, PETSc with CUDA)\n"
        "solvers\n{\n"
        "    p      { solver petsc; petsc { options { ksp_type cg; pc_type gamg; mat_type aijcusparse; vec_type cuda; }\n"
        "             caching { matrix { update always; } preconditioner { update always; } } } }\n"
        "    pFinal { solver petsc; petsc { options { ksp_type cg; pc_type gamg; mat_type aijcusparse; vec_type cuda; }\n"
        "             caching { matrix { update always; } preconditioner { update always; } } } }\n"
        "}\n";
    bool ok = true;
    for (const char* sub : {"system", "lesFiles"}) {
        std::string d = util::join(caseDir, sub);
        std::string fs = util::join(d, "fvSolution"), cd = util::join(d, "controlDict");
        if (util::fileExists(fs)) ok &= util::writeText(fs, util::readText(fs) + petsc);
        if (util::fileExists(cd)) ok &= util::writeText(cd, util::readText(cd) + "\nlibs (petscFoam);   // 4D CASE CFD: GPU pressure solver\n");
    }
    return ok;
}
