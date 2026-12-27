#include "CaseModel.h"
#include "../app/Util.h"
#include <nlohmann/json.hpp>
#include <cmath>

using json = nlohmann::json;

const char* tierName(Tier t) {
    switch (t) {
        case Tier::Quick: return "Quick validation (RANS, ~2M cells)";
        case Tier::Paper: return "Paper fidelity (~10-15M cells)";
        case Tier::Original: return "As in the case files";
        default: return "Custom";
    }
}
const char* sideBCName(SideBC b) {
    switch (b) {
        case SideBC::ZeroGradient: return "Zero gradient, no through-flow (paper)";
        case SideBC::Symmetry: return "Symmetry plane";
        default: return "Slip wall";
    }
}
const char* groundBCName(GroundBC b) {
    switch (b) {
        case GroundBC::ZeroGradient: return "Zero gradient, no through-flow (paper)";
        case GroundBC::Moving: return "Moving ground (road speed)";
        case GroundBC::NoSlip: return "Stationary no-slip";
        default: return "Slip";
    }
}
const char* rasName(RasModel m) {
    switch (m) {
        case RasModel::kOmegaSST: return "kOmegaSST";
        case RasModel::SpalartAllmaras: return "SpalartAllmaras";
        default: return "realizableKE";
    }
}
const char* lesName(LesModel m) {
    switch (m) {
        case LesModel::Smagorinsky: return "Smagorinsky";
        case LesModel::WALE: return "WALE";
        default: return "SpalartAllmarasDDES";
    }
}

double Flow::omega() const {
    const double Cmu25 = std::pow(0.09, 0.25);
    return std::sqrt(k()) / (Cmu25 * lengthScale);
}

M4 Part::transform() const {
    M4 r = M4::rotZ(rotateDeg.z) * M4::rotY(rotateDeg.y) * M4::rotX(rotateDeg.x);
    // p' = T + R*(s*p - s*pivot) + s*pivot
    V3 sp = pivot * scale;
    return M4::translate(translate + sp) * r * M4::translate(-sp) * M4::scale(V3(scale, scale, scale));
}

std::string sanitizeName(const std::string& s) {
    std::string r;
    for (char c : s) r += (isalnum((unsigned char)c) || c == '_') ? c : '_';
    if (r.empty() || isdigit((unsigned char)r[0])) r = "part_" + r;
    return r;
}

Box3 CaseModel::geometryBounds() const {
    Box3 b;
    for (const Part& p : parts)
        if (p.mesh) b.add(p.mesh->bounds(p.transform()));
    return b;
}

void CaseModel::defaultBoxesAroundGeometry() {
    Box3 g = geometryBounds();
    if (!g.valid()) return;
    V3 s = g.size();
    boxes.clear();
    RefBox wake;
    wake.name = "refinementBox";
    wake.lo = V3(g.lo.x - 0.5f * s.x, g.lo.y - 0.6f * s.y - 0.2f, domain.lo.z);
    wake.hi = V3(g.hi.x + 3.0f * s.x, g.hi.y + 0.6f * s.y + 0.2f, g.hi.z + 1.0f * s.z);
    boxes.push_back(wake);
    RefBox near;
    near.name = "nearBox";
    near.lo = V3(g.lo.x - 0.15f * s.x, g.lo.y - 0.25f * s.y, domain.lo.z);
    near.hi = V3(g.hi.x + 0.8f * s.x, g.hi.y + 0.25f * s.y, g.hi.z + 0.3f * s.z);
    near.level = mesh.nearLevel;
    boxes.push_back(near);
    // a point well inside the fluid: above and beside the vehicle
    mesh.locationInMesh = V3(g.hi.x + 0.37f * s.x + 0.0123f, g.hi.y + 0.71f * s.y + 0.0137f, g.center().z + 0.0071f);
}

void CaseModel::applyTier(Tier t) {
    tier = t;
    if (t == Tier::Quick) {
        for (Part& p : parts) { p.levelMin = 7; p.levelMax = 8; }
        for (RefBox& b : boxes) b.level = (b.name == "nearBox") ? 5 : 4;
        mesh.nearLevel = 5;
        solver.runLes = false;
        solver.steadyIters = 800;
        // an LES on this mesh: half a cell per time step (the snapped cells are up to 5 times smaller than the nominal
        // one, so the highest Courant number is about 2.5; with 1e-4 s at 100 m/s it was 12 and the LES diverged)
        double dt = 0.5 * minCellSize() / std::max(1e-9, (double)flow.U);
        if (dt < solver.dt) {
            double p = std::pow(10.0, std::floor(std::log10(dt)));
            dt = std::floor(dt / p * 2 + 0.2) / 2 * p;   // 1, 1.5, 2, 2.5 ... x 10^n
            solver.writeEvery = (int)std::lround(solver.writeEvery * solver.dt / dt);
            solver.dt = dt;
        }
    } else if (t == Tier::Paper) {
        for (Part& p : parts) { p.levelMin = 8; p.levelMax = 9; }
        for (RefBox& b : boxes) b.level = (b.name == "nearBox") ? 6 : 5;
        mesh.nearLevel = 6;
        solver.runLes = true;
        solver.steadyIters = 600;
    }
}

double CaseModel::minCellSize() const {
    int lmax = 0;
    for (const Part& p : parts) lmax = std::max(lmax, p.levelMax);
    return domain.baseCell() / std::pow(2.0, lmax);
}

double CaseModel::estimateCells() const {
    double base = domain.baseCell();
    double cells = (double)domain.nx * domain.ny * domain.nz;
    // boxes: count finest-first, nested volumes not double counted (approximate: subtract inner box volume)
    std::vector<const RefBox*> bs;
    for (const RefBox& b : boxes) bs.push_back(&b);
    std::sort(bs.begin(), bs.end(), [](const RefBox* a, const RefBox* b) { return a->level > b->level; });
    double innerVol = 0;
    int boxLevel = 0;
    for (const RefBox* b : bs) {
        V3 s = b->hi - b->lo;
        double vol = std::max(0.0, (double)s.x * s.y * s.z);
        double h = base / std::pow(2.0, b->level);
        cells += std::max(0.0, vol - innerVol) / (h * h * h);
        innerVol = std::max(innerVol, vol);
        boxLevel = std::max(boxLevel, b->level);
    }
    const double n = mesh.nCellsBetweenLevels;
    for (const Part& p : parts) {
        if (!p.mesh) continue;
        double A = p.mesh->area() * p.scale * p.scale;
        for (int l = boxLevel + 1; l <= p.levelMax; ++l) {
            double h = base / std::pow(2.0, l);
            double band = (l == p.levelMax) ? (p.levelMax > p.levelMin ? 0.5 * (1 + n) : (1 + n)) : (l >= p.levelMin ? n + 0.5 * (1 + n) : n);
            cells += A * band / (h * h);
        }
    }
    if (mesh.layers) {
        for (const Part& p : parts)
            if (p.mesh) {
                double A = p.mesh->area() * p.scale * p.scale;
                double h = base / std::pow(2.0, p.levelMax);
                cells += A / (h * h) * mesh.nLayers;
            }
    }
    // calibrated against real snappyHexMesh counts: tutorial bike L5-6 0.355M, benchmark bike L7-8 1.66M,
    // L9-10 15.09M (the formula over-counts the finest bands more as the level rises)
    int lmax = 0;
    for (const Part& p : parts) lmax = std::max(lmax, p.levelMax);
    return cells * 0.69 * std::pow(0.77, lmax - 8);
}

double CaseModel::estimateHours(bool les, int nc) const {
    double c = estimateCells();
    // measured on a Ryzen 7 5800X with the native Windows OpenFOAM v2606 (serial): simpleFoam ~2e5 cell-iterations/s,
    // snappyHexMesh ~3000 cells/s; parallel efficiency ~70 %
    double cores = std::max(1, nc < 0 ? solver.nProcs : nc);
    double speed = cores > 1 ? 0.7 * cores : 1.0;
    double rate = 2.0e5 * speed;
    double t = c / (3000.0 * speed);    // snappyHexMesh
    t += solver.steadyIters * c / rate;
    if (les && solver.runLes) t += (solver.endTime / std::max(1e-9, solver.dt)) * c * 1.6 / rate;
    return t / 3600.0;
}

std::string CaseModel::validate() const {
    if (parts.empty()) return "Add a vehicle (File > Import Vehicle) first.";
    if (replica()) return {};   // a benchmark case runs as its authors set it up (wheels may cut the ground slightly)
    Box3 g = geometryBounds();
    if (!g.valid()) return "The geometry is empty.";
    auto inside = [&](const V3& p, const V3& lo, const V3& hi) {
        return p.x > lo.x && p.y > lo.y && p.z >= lo.z && p.x < hi.x && p.y < hi.y && p.z < hi.z;
    };
    if (!inside(g.lo, domain.lo, domain.hi) || !inside(g.hi, domain.lo, domain.hi))
        return "The vehicle sticks out of the wind tunnel. Move it or enlarge the domain.";
    if (g.lo.z < domain.lo.z - 1e-4) return "The vehicle goes below the ground. Lift it so the tyres touch z = 0.";
    V3 L = mesh.locationInMesh;
    if (!inside(L, domain.lo, domain.hi)) return "The location in mesh lies outside the domain.";
    if (inside(L, g.lo, g.hi)) return "The location in mesh lies inside the vehicle's bounding box. Move it into the air.";
    if (ref.Aref <= 0 || ref.lRef <= 0) return "Reference area and length must be positive.";
    if (flow.U <= 0) return "Inlet speed must be positive.";
    for (const Part& p : parts)
        if (p.levelMax < p.levelMin) return "Surface level max is below min for " + p.name + ".";
    return {};
}

// ---------------------------------------------------------------- JSON
static json v3j(const V3& v) { return json::array({v.x, v.y, v.z}); }
static V3 jv3(const json& j, V3 d) {
    if (!j.is_array() || j.size() != 3) return d;
    return V3(j[0].get<float>(), j[1].get<float>(), j[2].get<float>());
}

std::string CaseModel::toJson() const {
    json j;
    j["format"] = "4DCASE_CFD";
    j["version"] = 1;
    j["name"] = name;
    j["sourceCase"] = sourceCase;
    j["tier"] = (int)tier;
    json ps = json::array();
    for (const Part& p : parts) {
        json q;
        q["name"] = p.name; q["source"] = p.sourcePath; q["foamFile"] = p.foamFile;
        q["translate"] = v3j(p.translate); q["rotate"] = v3j(p.rotateDeg); q["pivot"] = v3j(p.pivot);
        q["scale"] = p.scale; q["visible"] = p.visible; q["inForces"] = p.inForces;
        q["levelMin"] = p.levelMin; q["levelMax"] = p.levelMax;
        if (!p.rotations.empty()) {
            json rs = json::array();
            for (const Rotation& r : p.rotations)
                rs.push_back({{"region", r.region}, {"origin", v3j(r.origin)}, {"axis", v3j(r.axis)}, {"omega", r.omega}});
            q["rotations"] = rs;
        }
        ps.push_back(q);
    }
    j["parts"] = ps;
    json bs = json::array();
    for (const RefBox& b : boxes) bs.push_back({{"name", b.name}, {"lo", v3j(b.lo)}, {"hi", v3j(b.hi)}, {"level", b.level}, {"visible", b.visible}});
    j["boxes"] = bs;
    j["domain"] = {{"lo", v3j(domain.lo)}, {"hi", v3j(domain.hi)}, {"n", {domain.nx, domain.ny, domain.nz}},
                   {"ground", (int)domain.ground}, {"top", (int)domain.top}, {"sides", (int)domain.sides}};
    j["flow"] = {{"U", flow.U}, {"nu", flow.nu}, {"rho", flow.rho}, {"I", flow.intensity}, {"L", flow.lengthScale}};
    j["ref"] = {{"Aref", ref.Aref}, {"lRef", ref.lRef}, {"CofR", v3j(ref.CofR)}, {"auto", ref.autoArea}};
    j["mesh"] = {{"nBetween", mesh.nCellsBetweenLevels}, {"layers", mesh.layers}, {"nLayers", mesh.nLayers},
                 {"expansion", mesh.expansion}, {"finalLayer", mesh.finalLayer}, {"firstLayer", mesh.firstLayer}, {"groundLayers", mesh.groundLayers}, {"featureLevel", mesh.featureLevel},
                 {"location", v3j(mesh.locationInMesh)}, {"nearLevel", mesh.nearLevel}};
    j["solver"] = {{"ras", (int)solver.ras}, {"iters", solver.steadyIters}, {"les", solver.runLes}, {"lesModel", (int)solver.les},
                   {"dt", solver.dt}, {"endTime", solver.endTime}, {"avgStart", solver.avgStart}, {"nProcs", solver.nProcs},
                   {"writeEvery", solver.writeEvery}, {"upwind", solver.upwind},
                   {"decompMethod", solver.decompMethod}, {"decompN", {solver.decompN[0], solver.decompN[1], solver.decompN[2]}},
                   {"decompOrder", solver.decompOrder}, {"mpiArgs", solver.mpiArgs}, {"hosts", solver.hosts}, {"normalPriority", solver.normalPriority}, {"device", solver.device}};
    j["post"] = {{"qIso", post.qIso}, {"cutY", post.cutY}, {"cutZ", post.cutZ}, {"cutX", post.cutX}, {"reconstruct", post.reconstruct}, {"exportVtk", post.exportVtk}};
    j["bench"] = {{"active", bench.active}, {"id", (int)bench.id}, {"Cd", bench.Cd}, {"Cl", bench.Cl}, {"label", bench.label}};
    j["needFeatures"] = needFeatures;
    j["caseU"] = caseU;
    return j.dump(2);
}

bool CaseModel::fromJson(const std::string& text, std::string& err) {
    try {
        json j = json::parse(text);
        const std::string format = j.value("format", "");
        if (format != "4DCASE_CFD" && format != "3DCASE_CFD") { err = "Not a 4D CASE CFD case file"; return false; }
        name = j.value("name", "Untitled");
        sourceCase = j.value("sourceCase", "");
        tier = (Tier)j.value("tier", 0);
        parts.clear();
        for (auto& q : j["parts"]) {
            Part p;
            p.name = q.value("name", "part");
            p.sourcePath = q.value("source", "");
            p.foamFile = q.value("foamFile", "");
            p.translate = jv3(q["translate"], {}); p.rotateDeg = jv3(q["rotate"], {}); p.pivot = jv3(q["pivot"], {});
            p.scale = q.value("scale", 1.f); p.visible = q.value("visible", true); p.inForces = q.value("inForces", true);
            p.levelMin = q.value("levelMin", 7); p.levelMax = q.value("levelMax", 8);
            if (q.contains("rotations"))
                for (auto& r : q["rotations"]) {
                    Rotation x;
                    x.region = r.value("region", ""); x.origin = jv3(r["origin"], x.origin); x.axis = jv3(r["axis"], x.axis);
                    x.omega = r.value("omega", 0.0);
                    p.rotations.push_back(x);
                }
            parts.push_back(p);
        }
        boxes.clear();
        for (auto& q : j["boxes"]) {
            RefBox b;
            b.name = q.value("name", "box"); b.lo = jv3(q["lo"], b.lo); b.hi = jv3(q["hi"], b.hi);
            b.level = q.value("level", 4); b.visible = q.value("visible", true);
            boxes.push_back(b);
        }
        auto& d = j["domain"];
        domain.lo = jv3(d["lo"], domain.lo); domain.hi = jv3(d["hi"], domain.hi);
        if (d["n"].is_array()) { domain.nx = d["n"].at(0); domain.ny = d["n"].at(1); domain.nz = d["n"].at(2); }
        domain.ground = (GroundBC)d.value("ground", 0); domain.top = (SideBC)d.value("top", 0); domain.sides = (SideBC)d.value("sides", 0);
        auto& f = j["flow"];
        flow.U = f.value("U", 100.0); flow.nu = f.value("nu", 1.5e-5); flow.rho = f.value("rho", 1.225);
        flow.intensity = f.value("I", 0.004); flow.lengthScale = f.value("L", 0.5);
        auto& r = j["ref"];
        ref.Aref = r.value("Aref", 0.52); ref.lRef = r.value("lRef", 1.42); ref.CofR = jv3(r["CofR"], ref.CofR); ref.autoArea = r.value("auto", false);
        auto& m = j["mesh"];
        mesh.nCellsBetweenLevels = m.value("nBetween", 3); mesh.layers = m.value("layers", false); mesh.nLayers = m.value("nLayers", 3);
        mesh.expansion = m.value("expansion", 1.2); mesh.finalLayer = m.value("finalLayer", 0.4); mesh.firstLayer = m.value("firstLayer", 0.0); mesh.groundLayers = m.value("groundLayers", false); mesh.featureLevel = m.value("featureLevel", 0);
        mesh.locationInMesh = jv3(m["location"], mesh.locationInMesh); mesh.nearLevel = m.value("nearLevel", 5);
        auto& s = j["solver"];
        solver.ras = (RasModel)s.value("ras", 0); solver.steadyIters = s.value("iters", 800); solver.runLes = s.value("les", false);
        solver.les = (LesModel)s.value("lesModel", 0); solver.dt = s.value("dt", 1e-4); solver.endTime = s.value("endTime", 0.3);
        solver.avgStart = s.value("avgStart", 0.1); solver.nProcs = s.value("nProcs", 8); solver.writeEvery = s.value("writeEvery", 1000);
        solver.upwind = s.value("upwind", false);
        solver.decompMethod = s.value("decompMethod", 0);
        if (s.contains("decompN") && s["decompN"].is_array() && s["decompN"].size() == 3) for (int k = 0; k < 3; ++k) solver.decompN[k] = s["decompN"].at(k);
        solver.decompOrder = s.value("decompOrder", std::string("xyz"));
        solver.mpiArgs = s.value("mpiArgs", std::string());
        solver.hosts = s.value("hosts", std::string());
        solver.normalPriority = s.value("normalPriority", false);
        solver.device = s.value("device", 0);
        auto& p = j["post"];
        post.qIso = p.value("qIso", 20000.0); post.cutY = p.value("cutY", 0.0); post.cutZ = p.value("cutZ", 0.4); post.cutX = p.value("cutX", 1.0);
        post.reconstruct = p.value("reconstruct", true); post.exportVtk = p.value("exportVtk", false);
        auto& b = j["bench"];
        bench.active = b.value("active", false); bench.Cd = b.value("Cd", 0.319); bench.Cl = b.value("Cl", -0.086);
        bench.label = b.value("label", bench.label);
        if (b.value("id", 0) > 0) { bench.setFor((BenchId)b.value("id", 0)); bench.active = b.value("active", false); }
        needFeatures = j.value("needFeatures", false);
        caseU = j.value("caseU", 0.0);
        return true;
    } catch (std::exception& e) {
        err = e.what();
        return false;
    }
}

const char* benchFolder(BenchId b) {
    switch (b) {
        case BenchId::RL9_10: return "LES_RL9-10_v100ms";
        case BenchId::TutorialSimple: return "motorBike_simpleFoam_v2606";
        case BenchId::TutorialLes: return "motorBike_pisoFoam_LES_v2606";
        default: return "";
    }
}
const char* benchTitle(BenchId b) {
    switch (b) {
        case BenchId::RL9_10: return "LES_RL9-10_v100ms (paper case, 100 m/s, RANS + LES)";
        case BenchId::TutorialSimple: return "OpenFOAM motorBike tutorial, simpleFoam RANS (20 m/s)";
        case BenchId::TutorialLes: return "OpenFOAM motorBike tutorial, pisoFoam LES (20 m/s)";
        default: return "";
    }
}

void BenchmarkTarget::setFor(BenchId b) {
    id = b;
    active = b != BenchId::None;
    hasCm = false;
    CdWingless = ClWingless = 0;
    switch (b) {
        case BenchId::RL9_10:
            label = "Chien & Wang 2024 (J. Mechanics 40:313-324), closed wing, LES on 14.9M cells, 100 m/s";
            source = "Paper Table: Cd 0.319, Cl -0.086 (time-averaged LES). Coefficients use the case's Aref 0.75 m2.";
            Cd = 0.319; Cl = -0.086; CdWingless = 0.272; ClWingless = 0.033;
            tolerance = 0.10; clBand = 0.03;
            break;
        case BenchId::TutorialSimple:
            label = "OpenFOAM motorBike tutorial, simpleFoam k-omega SST, 20 m/s, Aref 0.75 m2";
            source = "Published runs: Cd 0.41-0.42, Cl 0.06-0.07, Cm 0.15-0.16 (Vespa Labs OF 2.1.1; ENCCS v1912; AIP Conf. Proc. 2020). "
                     "v2606 on a reference PC (8-core Ryzen 7 5800X): Cd 0.417, Cl 0.074, Cm 0.154.";
            Cd = 0.416; Cl = 0.066; Cm = 0.151; hasCm = true;
            tolerance = 0.05; clBand = 0.02;
            break;
        case BenchId::TutorialLes:
            label = "OpenFOAM motorBike tutorial, pisoFoam Spalart-Allmaras DDES, 20 m/s, Aref 0.75 m2";
            source = "No published value for this case. Reference: v2606 run on a reference PC (8-core Ryzen 7 5800X) (3.2M cells, mean of 0.05-0.15 s): "
                     "Cd 0.455, Cl 0.069, Cm 0.178; its steady SA start gave Cd 0.476.";
            Cd = 0.455; Cl = 0.069; Cm = 0.178; hasCm = true;
            tolerance = 0.05; clBand = 0.02;
            break;
        default: break;
    }
}