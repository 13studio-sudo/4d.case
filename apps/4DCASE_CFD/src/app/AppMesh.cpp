// 4D CASE CFD - MESH QUALITY panel: checkMesh / snappyHexMesh numbers and the mesh drawn in the viewport
#include "App.h"
#include "Icons.h"
#include "Theme.h"
#include "Util.h"
#include <windows.h>
#include <shellapi.h>
#include <cmath>
#include <cstring>

using util::fmt;
using util::join;

static double afterColon(const std::string& l) {
    size_t k = l.find_last_of(":=");
    return k == std::string::npos ? 0 : atof(l.c_str() + k + 1);
}

static std::string findLog(const std::string& runDir, const char* id) {
    for (const std::string& f : util::listDir(join(runDir, "logs"), false, true))
        if (f.find(id) != std::string::npos) return join(join(runDir, "logs"), f);
    return {};
}

void MeshInfo::parse(const std::string& runDir) {
    *this = MeshInfo();
    std::string cm = findLog(runDir, "checkMesh");
    std::string sh = findLog(runDir, "snappy");
    if (cm.empty() || !util::fileExists(cm)) return;
    checkLog = cm;
    for (std::string l : util::split(util::readText(cm), '\n')) {
        // parallel logs prefix lines with "[n] "
        if (!l.empty() && l[0] == '[') { size_t k = l.find("] "); if (k != std::string::npos) l = l.substr(k + 2); }
        std::string t = util::trim(l);
        auto num = [&](const char* key, long& v) { if (util::startsWith(t, key)) v = atol(t.c_str() + strlen(key)); };
        num("points:", points); num("faces:", faces); num("cells:", cells);
        num("hexahedra:", hex); num("prisms:", prisms); num("wedges:", wedges); num("pyramids:", pyramids);
        num("tet wedges:", tetWedges); num("tetrahedra:", tets); num("polyhedra:", polys);
        if (t.find("Max aspect ratio") != std::string::npos) maxAspect = afterColon(t.substr(0, t.find("  ") == std::string::npos ? t.size() : t.find("  ")));
        if (util::startsWith(t, "Min volume =")) {
            minVol = atof(t.c_str() + 12);
            size_t k = t.find("Max volume =");
            if (k != std::string::npos) maxVol = atof(t.c_str() + k + 12);
        }
        if (t.find("non-orthogonality Max:") != std::string::npos) {
            size_t k = t.find("Max:");
            maxNonOrtho = atof(t.c_str() + k + 4);
            size_t a = t.find("average:");
            if (a != std::string::npos) avgNonOrtho = atof(t.c_str() + a + 8);
        }
        if (t.find("severely non-orthogonal") != std::string::npos) severeNonOrtho = (long)afterColon(t);
        if (t.find("Max skewness =") != std::string::npos) {
            size_t k = t.find("Max skewness =");
            maxSkew = atof(t.c_str() + k + 14);
            size_t c = t.find(',');
            if (c != std::string::npos) highSkew = atol(t.c_str() + c + 1);
        }
        if (util::startsWith(t, "Failed ") && t.find("mesh checks") != std::string::npos) failedChecks = atoi(t.c_str() + 7);
        if (t == "Mesh OK.") meshOk = true;
    }
    valid = cells > 0;
    if (!sh.empty()) {
        bool inLevels = false;
        for (std::string l : util::split(util::readText(sh), '\n')) {
            if (!l.empty() && l[0] == '[') { size_t k = l.find("] "); if (k != std::string::npos) l = l.substr(k + 2); }
            std::string t = util::trim(l);
            if (t.find("Cells per refinement level") != std::string::npos) { inLevels = true; levels.clear(); continue; }
            if (inLevels) {
                int lv; long n;
                if (sscanf(t.c_str(), "%d %ld", &lv, &n) == 2) { levels.push_back({lv, n}); continue; }
                inLevels = false;
            }
            if (util::startsWith(t, "Finished meshing in =")) snappySeconds = atof(t.c_str() + 21);
        }
    }
}

const char* geoDisplayName(GeoDisplay d) {
    switch (d) {
        case GeoDisplay::Mesh: return "mesh";
        case GeoDisplay::Wire: return "wire";
        case GeoDisplay::Domain: return "domain";
        default: return "smooth";
    }
}

void App::loadMeshView() {
    meshViewLoaded_ = true;
    meshViewDir_ = runDir_;
    meshViewTried_ = util::secondsSinceStart();
    meshSlice_ = Surface();
    meshSurf_ = Surface();
    meshSliceLines_.release();
    meshSurfLines_.release();
    meshSurfWire_.release();
    meshSurfCp_.release();
    meshSliceGpu_.release();
    meshSurfGpu_.release();
    meshFloor_ = Surface();
    meshFloorGpu_.release();
    meshFloorLines_.release();
    meshSliceDomLines_.release();
    if (runDir_.empty()) return;
    std::string base = join(join(runDir_, "postProcessing"), "meshSlices");
    auto times = util::listDir(base, true, false);
    if (times.empty()) return;
    std::string dir = join(base, times.front());
    std::string err;
    readVtkLegacy(join(dir, "meshY.vtk"), meshSlice_, err);
    readVtkLegacy(join(dir, "meshVehicle.vtk"), meshSurf_, err);
    auto lines = [](const Surface& s, uint32_t col, std::vector<LineVert>& out) {
        out.clear();
        out.reserve(s.edges.size());
        for (uint32_t e : s.edges) out.push_back({s.pts[e], col});
    };
    std::vector<LineVert> L;
    lines(meshSlice_, rgba8(0.08f, 0.09f, 0.1f, 0.85f), L);
    renderer_.uploadLines(meshSliceLines_, L);
    // the vehicle's surface mesh: dark edges on light faces (Mesh), light edges on the background (Wire), faint over Cp
    lines(meshSurf_, rgba8(0.16f, 0.17f, 0.19f, 0.55f), L);
    renderer_.uploadLines(meshSurfLines_, L);
    lines(meshSurf_, rgba8(0.86f, 0.88f, 0.92f, 0.80f), L);
    renderer_.uploadLines(meshSurfWire_, L);
    lines(meshSurf_, rgba8(0.05f, 0.05f, 0.06f, 0.42f), L);
    renderer_.uploadLines(meshSurfCp_, L);
    // DOMAIN: the same cells in navy (ParaView "surface with edges" look); the ground patch from this run's Mesh view
    // step, or from postProcessing/meshDomain that an older run gets on demand (startDomainJob)
    // Away from the vehicle the cut cells are hexahedra, so their edges on the plane run along x or z. The cut of a
    // decomposed run also carries the processor seams: long wavy lines across the cells. Those are left out of DOMAIN.
    {
        Box3 vehBox;
        for (const V3& p : meshSurf_.pts) vehBox.add(p);
        if (vehBox.valid()) { vehBox.lo = vehBox.lo - V3(0.12f, 0.12f, 0.12f); vehBox.hi = vehBox.hi + V3(0.12f, 0.12f, 0.12f); }
        uint32_t col = rgba8(0.13f, 0.17f, 0.52f, 0.80f);
        L.clear();
        size_t dropped = 0;
        for (size_t k = 0; k + 1 < meshSlice_.edges.size(); k += 2) {
            const V3 &a = meshSlice_.pts[meshSlice_.edges[k]], &b = meshSlice_.pts[meshSlice_.edges[k + 1]];
            V3 d = b - a;
            float m = std::max(std::fabs(d.x), std::max(std::fabs(d.y), std::fabs(d.z))), s = std::fabs(d.x) + std::fabs(d.y) + std::fabs(d.z);
            bool axis = s <= m * 1.05f + 1e-9f;
            auto inVeh = [&](const V3& p) { return vehBox.valid() && p.x >= vehBox.lo.x && p.x <= vehBox.hi.x && p.y >= vehBox.lo.y && p.y <= vehBox.hi.y && p.z >= vehBox.lo.z && p.z <= vehBox.hi.z; };
            if (!axis && !inVeh(a) && !inVeh(b)) { ++dropped; continue; }
            L.push_back({a, col}); L.push_back({b, col});
        }
        renderer_.uploadLines(meshSliceDomLines_, L);
        (void)dropped;
    }
    for (const char* sub : {"meshSlices", "meshDomain"}) {
        std::string b = join(join(runDir_, "postProcessing"), sub);
        auto ts = util::listDir(b, true, false);
        if (!ts.empty() && readVtkLegacy(join(join(b, ts.front()), "meshFloor.vtk"), meshFloor_, err) && meshFloor_.valid()) break;
        meshFloor_ = Surface();
    }
    if (meshFloor_.valid()) {
        lines(meshFloor_, rgba8(0.13f, 0.17f, 0.52f, 0.70f), L);
        renderer_.uploadLines(meshFloorLines_, L);
        renderer_.upload(meshFloorGpu_, meshFloor_.pts, meshFloor_.tris);
    }
    if (meshSlice_.valid()) renderer_.upload(meshSliceGpu_, meshSlice_.pts, meshSlice_.tris);
    if (meshSurf_.valid()) renderer_.upload(meshSurfGpu_, meshSurf_.pts, meshSurf_.tris);
    if (meshSurf_.valid() || meshSlice_.valid())
        log(fmt("Mesh view: %zu slice faces, %zu surface edges on the vehicle.", meshSlice_.edges.size() / 4, meshSurf_.edges.size() / 2));
}

// The snappyHexMesh view belongs to the open run. It is (re)loaded when the run changes and, while it is missing
// (a run still meshing), retried every 3 s so the mesh display switches on by itself once snappyHexMesh is done.
bool App::ensureMeshView() {
    double now = util::secondsSinceStart();
    if (!meshViewLoaded_ || meshViewDir_ != runDir_ || (!meshSurfGpu_.vao && !runDir_.empty() && now - meshViewTried_ > 3.0))
        loadMeshView();
    return meshSurfGpu_.vao != 0;
}

void App::setGeoDisplay(GeoDisplay d, bool quiet) {
    geoDisplay_ = d;
    if (d != GeoDisplay::Smooth) showGeometry_ = true;
    if (quiet) return;
    if (d != GeoDisplay::Smooth && !ensureMeshView())
        log(std::string("Geometry display ") + geoDisplayName(d) + ": shown once snappyHexMesh has meshed the vehicle (open a run's results, or Run).");
    else
        log(std::string("Geometry display: ") + geoDisplayName(d) + ".");
}

void App::drawMeshGeometry(bool overCp) {
    if (overCp) {   // Cp (or any field) on the vehicle is already drawn: add the cell edges on top
        geoLineTint(0.75f);
        renderer_.drawLines(meshSurfCp_, 1.f);
        renderer_.clearLineTint();
        return;
    }
    DrawStyle st;
    geoLineTint();
    if (geoDisplay_ == GeoDisplay::Wire) {
        st.depthOnly = true;   // hidden-line: the faces only hide the edges behind them
        renderer_.drawMesh(meshSurfGpu_, st);
        renderer_.drawLines(meshSurfWire_, 1.f);
        renderer_.clearLineTint();
        return;
    }
    st.color = geoSurfaceColor(V3(0.86f, 0.87f, 0.89f));
    renderer_.drawMesh(meshSurfGpu_, st);
    renderer_.drawLines(meshSurfLines_, 1.f);
    renderer_.clearLineTint();
}

void App::drawDomainMesh() {
    if (!meshFloorGpu_.vao && !domainJobOn_ && domainJobDir_ != runDir_) startDomainJob();
    DrawStyle st;
    st.color = V3(0.83f, 0.84f, 0.86f);
    st.lighting = false;
    geoLineTint();
    if (meshSliceGpu_.vao) {
        renderer_.drawMesh(meshSliceGpu_, st);
        renderer_.drawLines(meshSliceDomLines_, 1.f);
    }
    if (meshFloorGpu_.vao) {
        st.color = V3(0.70f, 0.72f, 0.76f);
        renderer_.drawMesh(meshFloorGpu_, st);
        renderer_.drawLines(meshFloorLines_, 1.f);
    }
    renderer_.clearLineTint();
}

// Runs before 0.5.12 wrote only the centre plane and the vehicle in the Mesh view step: cut the ground patch once
void App::startDomainJob() {
    domainJobDir_ = runDir_;
    if (runDir_.empty() || !util::dirExists(join(runDir_, "system"))) return;
    std::string dict = "FoamFile { version 2.0; format ascii; class dictionary; object meshDomain; }\n"
                       "functions\n{\n    meshDomain\n    {\n        type surfaces;\n        libs (sampling);\n        surfaceFormat vtk;\n"
                       "        formatOptions { vtk { format binary; legacy true; } }\n        fields (p);\n        interpolationScheme cell;\n"
                       "        surfaces\n        {\n            meshFloor\n            {\n                type patch;\n                patches (lowerWall);\n"
                       "                interpolate false;\n            }\n        }\n    }\n}\n";
    if (!mayWriteRun(runDir_)) return;
    util::writeText(join(join(runDir_, "system"), "meshDomain"), dict);
    std::string err;
    std::string cmd = postProcessCmd("-dict system/meshDomain -time 0 -fields \"(p)\"", err);
    if (cmd.empty()) { log("Domain view: " + err, 1); return; }
    if (!domainJob_.start(cmd, runDir_, engine_.env())) return;
    domainJobOn_ = true;
    log("Domain view: cutting the ground mesh of this run (postProcess)...");
}

void App::finishDomainJob() {
    if (!domainJobOn_ || !domainJob_.done()) return;
    domainJobOn_ = false;
    std::string err;
    if (!domainJob_.collect(err)) { log("Domain view: the ground mesh could not be cut: " + err, 1); return; }
    if (domainJobDir_ == runDir_) loadMeshView();
}

void App::drawPalettePopup(ImVec2 anchor) {
    ImGui::SetNextWindowPos(anchor, ImGuiCond_Appearing, ImVec2(0.5f, 1.04f));
    if (!ImGui::BeginPopup("##geopalettepop")) return;
    c4dui::sectionTitle("GEOMETRY COLORS");
    geometryColours();
    c4dui::sectionTitle("VIEWPORT BACKGROUND");
    c4dui::backgroundEditor();
    ImGui::EndPopup();
}

void App::geometryColours() {
    Settings& s = settings_;
    float fs = ImGui::GetFontSize();
    ImGuiColorEditFlags fl = ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_DisplayRGB;
    ImGui::SetNextItemWidth(fs * 14);
    if (ImGui::ColorEdit3("Surface", s.geoSurface, fl)) s.geoSurfaceSet = true;
    if (ImGui::IsItemDeactivatedAfterEdit()) saveViewSettings();
    ImGui::SetNextItemWidth(fs * 14);
    if (ImGui::ColorEdit4("Mesh lines", s.geoLine, fl | ImGuiColorEditFlags_AlphaBar)) s.geoLineSet = true;
    if (ImGui::IsItemDeactivatedAfterEdit()) saveViewSettings();
    ImGui::Spacing();
    struct Preset { const char* name; float surf[3]; float line[4]; };
    static const Preset presets[] = {
        {"Studio gray", {0.86f, 0.87f, 0.89f}, {0.16f, 0.17f, 0.19f, 0.55f}},
        {"ParaView navy", {0.86f, 0.86f, 0.86f}, {0.05f, 0.08f, 0.50f, 0.85f}},
        {"Clay", {0.80f, 0.70f, 0.58f}, {0.10f, 0.07f, 0.05f, 0.60f}},
        {"Blueprint", {0.12f, 0.27f, 0.55f}, {0.86f, 0.93f, 1.00f, 0.60f}},
        {"Graphite", {0.30f, 0.31f, 0.34f}, {0.88f, 0.89f, 0.92f, 0.45f}},
        {"Signal orange", {0.95f, 0.47f, 0.16f}, {0.12f, 0.08f, 0.05f, 0.65f}},
    };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int i = 0; i < (int)(sizeof presets / sizeof presets[0]); ++i) {
        const Preset& p = presets[i];
        if (i % 3) ImGui::SameLine();
        ImGui::PushID(i);
        ImVec2 c = ImGui::GetCursorScreenPos();
        float w = fs * 6.2f, h = fs * 2.6f;
        if (ImGui::InvisibleButton("##preset", ImVec2(w, h))) {
            for (int k = 0; k < 3; ++k) s.geoSurface[k] = p.surf[k];
            for (int k = 0; k < 4; ++k) s.geoLine[k] = p.line[k];
            s.geoSurfaceSet = s.geoLineSet = true;
            saveViewSettings();
        }
        bool hov = ImGui::IsItemHovered();
        ImU32 surf = IM_COL32((int)(p.surf[0] * 255), (int)(p.surf[1] * 255), (int)(p.surf[2] * 255), 255);
        ImU32 line = IM_COL32((int)(p.line[0] * 255), (int)(p.line[1] * 255), (int)(p.line[2] * 255), (int)(std::min(1.f, p.line[3] + 0.25f) * 255));
        ImVec2 a(c.x, c.y), b(c.x + w, c.y + h * 0.62f);
        dl->AddRectFilled(a, b, surf);
        for (float gx = a.x + w / 8; gx < b.x - 1; gx += w / 8) dl->AddLine(ImVec2(gx, a.y), ImVec2(gx, b.y), line);
        for (float gy = a.y + h * 0.62f / 3; gy < b.y - 1; gy += h * 0.62f / 3) dl->AddLine(ImVec2(a.x, gy), ImVec2(b.x, gy), line);
        dl->AddRect(a, b, hov ? theme::kIcon : theme::line(60), 0, 0, hov ? 2.f : 1.f);
        ImGui::PushFont(theme::fontSmall);
        dl->AddText(ImVec2(c.x, b.y + fs * 0.08f), hov ? theme::kIcon : theme::kText, p.name);
        ImGui::PopFont();
        ImGui::PopID();
    }
    ImGui::Spacing();
    if (ImGui::Button("Defaults")) {
        Settings d;
        for (int k = 0; k < 3; ++k) s.geoSurface[k] = d.geoSurface[k];
        for (int k = 0; k < 4; ++k) s.geoLine[k] = d.geoLine[k];
        s.geoSurfaceSet = s.geoLineSet = false;
        saveViewSettings();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("each display mode's own colors");
}

void App::applyBackground() {
    c4dui::Col t, b;
    c4dui::look().background(t, b);
    renderer_.bgTop = V3(t.r, t.g, t.b);
    renderer_.bgBottom = V3(b.r, b.g, b.b);
}

namespace {
// "0.2 0.3 0.4" (0..1) from three words, or "#336699" / "336699" from one
bool parseColour(const std::vector<std::string>& w, size_t& i, float out[3]) {
    if (i < w.size()) {
        std::string h = w[i];
        if (!h.empty() && h[0] == '#') h = h.substr(1);
        if (h.size() == 6 && h.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos) {
            unsigned v = (unsigned)strtoul(h.c_str(), nullptr, 16);
            out[0] = ((v >> 16) & 255) / 255.f; out[1] = ((v >> 8) & 255) / 255.f; out[2] = (v & 255) / 255.f;
            ++i;
            return true;
        }
    }
    if (i + 3 > w.size()) return false;
    for (int k = 0; k < 3; ++k) {
        char* end = nullptr;
        float f = strtof(w[i + k].c_str(), &end);
        if (end == w[i + k].c_str()) return false;
        out[k] = std::max(0.f, std::min(1.f, f));
    }
    i += 3;
    return true;
}
}

bool App::backgroundCommand(const std::vector<std::string>& w) {
    if (w.size() < 2 || (w[0] != "background" && w[0] != "bg")) return false;
    c4dui::Look& s = c4dui::look();
    if (w[1] == "default") s.bgMode = 0;
    else {
        size_t i = 1;
        float a[3], b[3];
        if (!parseColour(w, i, a)) { log("background: default | r g b | r g b r2 g2 b2 | #rrggbb [#rrggbb] (top then bottom)", 1); return true; }
        s.bgTop = {a[0], a[1], a[2], 1};
        s.bgMode = 1;
        if (i < w.size() && parseColour(w, i, b)) { s.bgMode = 2; s.bgBottom = {b[0], b[1], b[2], 1}; }
    }
    saveViewSettings();
    return true;
}

void App::drawMeshInScene() {
    if (!showMeshSlice_ || (geoDisplay_ == GeoDisplay::Domain && domainAvailable())) return;
    ensureMeshView();
    if (meshSliceGpu_.vao) {
        DrawStyle st;
        st.color = V3(0.86f, 0.87f, 0.89f);
        st.lighting = false;
        renderer_.drawMesh(meshSliceGpu_, st);
        renderer_.drawLines(meshSliceLines_, 1.f);
    }
}

// SMOOTH | MESH | WIRE, drawn at (x, y) with height h inside the viewport's nav bar
void App::drawDisplaySwitch(ImVec2 o, ImVec2 size, float x, float y, float h) {
    (void)o; (void)size;
    bool have = ensureMeshView();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float fs = ImGui::GetFontSize();
    const char* names[4] = {"SMOOTH", "MESH", "WIRE", "DOMAIN"};
    const char* tips[4] = {"Smooth surface: the imported geometry (D cycles the display)",
                           "Mesh: the vehicle as snappyHexMesh meshed it, faces with cell edges (D)",
                           "Wireframe: snappyHexMesh cell edges only, hidden lines removed (D)",
                           "Computational domain: the cells on the center plane and the ground, and the vehicle as meshed (D)"};
    ImGui::PushFont(theme::fontSmall);
    for (int i = 0; i < 4; ++i) {
        ImVec2 ts = ImGui::CalcTextSize(names[i]);
        float w = ts.x + fs * 1.0f;
        bool on = (int)geoDisplay_ == i;
        bool enabled = i == 0 || (i == 3 ? domainAvailable() : have);
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::PushID(i);
        bool clicked = ImGui::InvisibleButton("##geodisp", ImVec2(w, h));
        bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        if (on) dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), theme::kActiveBg);
        else if (hov && enabled) dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), theme::kHover);
        ImU32 col = !enabled ? theme::kTextDim : on ? theme::kIcon : theme::kText;
        dl->AddText(ImVec2(x + (w - ts.x) * 0.5f, y + (h - ts.y) * 0.5f), col, names[i]);
        if (hov) ImGui::SetTooltip("%s", enabled ? tips[i] : "Mesh and wireframe display appear after snappyHexMesh (Run, or open the results of an earlier run).");
        if (clicked && enabled) setGeoDisplay((GeoDisplay)i);
        x += w + 2;
    }
    ImGui::PopFont();
    // palette button: a swatch of the surface colour crossed by the mesh line colour
    {
        x += fs * 0.25f;
        float s = h;
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        bool clicked = ImGui::InvisibleButton("##geopalette", ImVec2(s, s));
        bool hov = ImGui::IsItemHovered();
        if (hov) dl->AddRectFilled(ImVec2(x, y), ImVec2(x + s, y + s), theme::kHover);
        V3 sc = geoSurfaceColor(V3(0.86f, 0.87f, 0.89f));
        const float* lc = settings_.geoLine;
        ImU32 surf = IM_COL32((int)(sc.x * 255), (int)(sc.y * 255), (int)(sc.z * 255), 255);
        ImU32 line = IM_COL32((int)(lc[0] * 255), (int)(lc[1] * 255), (int)(lc[2] * 255), 255);
        float p = s * 0.2f, q = s - 2 * p;
        ImVec2 a(x + p, y + p), b(x + s - p, y + s - p);
        dl->AddRectFilled(a, b, surf);
        for (int k = 1; k <= 2; ++k) {
            dl->AddLine(ImVec2(a.x + q * k / 3, a.y), ImVec2(a.x + q * k / 3, b.y), line, 1.2f);
            dl->AddLine(ImVec2(a.x, a.y + q * k / 3), ImVec2(b.x, a.y + q * k / 3), line, 1.2f);
        }
        dl->AddRect(a, b, theme::kIcon, 0, 0, 1.2f);
        if (hov) ImGui::SetTooltip("Colors: surface, mesh lines and background");
        if (paletteReq_ > 0 && --paletteReq_ == 0) clicked = true;   // "palette" command: opened after the start-up layout settles
        if (clicked) ImGui::OpenPopup("##geopalettepop");
        drawPalettePopup(ImVec2(x + s * 0.5f, y));
    }
}

void App::drawMeshPanel() {
    if (!showMeshPanel_) return;
    ImGui::Begin("MESH QUALITY", &showMeshPanel_);
    float fs = ImGui::GetFontSize();
    if (!runDir_.empty() && (meshInfo_.runDir != runDir_ || util::secondsSinceStart() - meshInfoTime_ > 5)) {
        // refresh while a run is going (the checkMesh log appears after snappyHexMesh)
        if (meshInfo_.runDir != runDir_ || !meshInfo_.valid) {
            meshInfo_.parse(runDir_);
            meshInfo_.runDir = runDir_;
            if (meshInfo_.valid) meshViewLoaded_ = false;
        }
        meshInfoTime_ = util::secondsSinceStart();
    }
    const MeshInfo& m = meshInfo_;
    if (!m.valid) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
        ImGui::TextWrapped("Mesh quality appears here when snappyHexMesh and checkMesh have run (Run, or open the results of an earlier run).");
        ImGui::PopStyleColor();
        ImGui::End();
        return;
    }
    ImU32 verdict = m.meshOk ? theme::kGood : (m.failedChecks > 0 ? theme::kWarn : theme::kTextDim);
    ImGui::PushFont(theme::fontBold);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(verdict), "%s", m.meshOk ? "Mesh OK (checkMesh)" : fmt("checkMesh: %d check(s) flagged", m.failedChecks).c_str());
    ImGui::PopFont();
    if (!m.meshOk) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
        ImGui::TextWrapped("snappyHexMesh meshes often flag a few skewed faces vehBox sharp geometry; the solver copes when they are few. "
                           "Hundreds of bad faces or non-orthogonality above 75 deg need finer surface levels or a cleaner geometry.");
        ImGui::PopStyleColor();
    }
    auto row = [&](const char* k, const std::string& v, ImU32 c = 0) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn(); ImGui::TextUnformatted(k);
        ImGui::TableNextColumn();
        if (c) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c), "%s", v.c_str()); else ImGui::TextUnformatted(v.c_str());
    };
    if (ImGui::BeginTable("mq", 2, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        row("Cells", fmt("%.3f million", m.cells / 1e6));
        row("Faces / points", fmt("%.2fM / %.2fM", m.faces / 1e6, m.points / 1e6));
        row("Hexahedra", fmt("%.1f %%", m.cells ? 100.0 * m.hex / m.cells : 0));
        row("Polyhedra / prisms", fmt("%ld / %ld", m.polys, m.prisms));
        row("Non-orthogonality max / avg", fmt("%.1f / %.1f deg", m.maxNonOrtho, m.avgNonOrtho), m.maxNonOrtho > 75 ? theme::kBad : m.maxNonOrtho > 65 ? theme::kWarn : theme::kGood);
        row("Severely non-orthogonal faces", fmt("%ld", m.severeNonOrtho), m.severeNonOrtho > 100 ? theme::kWarn : 0);
        row("Max skewness", fmt("%.2f  (%ld highly skewed faces)", m.maxSkew, m.highSkew), m.maxSkew > 8 ? theme::kBad : m.maxSkew > 4 ? theme::kWarn : theme::kGood);
        row("Max aspect ratio", fmt("%.1f", m.maxAspect));
        row("Cell volume min / max", fmt("%.2e / %.2e m3", m.minVol, m.maxVol), m.minVol <= 0 ? theme::kBad : 0);
        if (m.snappySeconds > 0) row("snappyHexMesh time", util::fmtDuration(m.snappySeconds));
        ImGui::EndTable();
    }
    if (!m.levels.empty()) {
        ImGui::Spacing();
        ImGui::TextDisabled("CELLS PER REFINEMENT LEVEL");
        long mx = 1;
        for (auto& lv : m.levels) mx = std::max(mx, lv.second);
        double base = model_.domain.baseCell();
        for (auto& lv : m.levels) {
            ImGui::Text("L%-2d %6.1f mm", lv.first, base / std::pow(2.0, lv.first) * 1000);
            ImGui::SameLine(fs * 7.5f);
            ImVec2 p = ImGui::GetCursorScreenPos();
            float w = (ImGui::GetContentRegionAvail().x - fs * 5) * (float)lv.second / mx;
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + fs * 0.2f), ImVec2(p.x + std::max(1.f, w), p.y + fs * 0.9f), theme::kIcon);
            ImGui::Dummy(ImVec2(w, fs));
            ImGui::SameLine();
            ImGui::TextDisabled("%.2fM", lv.second / 1e6);
        }
    }
    ImGui::Spacing();
    ImGui::TextDisabled("SHOW IN VIEWPORT");
    ImGui::Checkbox("Mesh on the center plane", &showMeshSlice_);
    ImGui::TextDisabled("GEOMETRY DISPLAY");
    {
        bool have = ensureMeshView();
        int d = (int)geoDisplay_;
        if (ImGui::RadioButton("Smooth surface", d == 0)) setGeoDisplay(GeoDisplay::Smooth);
        ImGui::SameLine();
        ImGui::BeginDisabled(!have);
        if (ImGui::RadioButton("Mesh", d == 1)) setGeoDisplay(GeoDisplay::Mesh);
        ImGui::SameLine();
        if (ImGui::RadioButton("Wireframe", d == 2)) setGeoDisplay(GeoDisplay::Wire);
        ImGui::SameLine();
        if (ImGui::RadioButton("Domain", d == 3)) setGeoDisplay(GeoDisplay::Domain);
        ImGui::EndDisabled();
        if (have) ImGui::TextDisabled("%zu points, %zu edges on the vehicle (key D cycles)", meshSurf_.pts.size(), meshSurf_.edges.size() / 2);
        if (have) ImGui::TextDisabled("Domain: %zu center-plane edges%s", meshSlice_.edges.size() / 2,
                                      meshFloorGpu_.vao ? fmt(", %zu ground edges", meshFloor_.edges.size() / 2).c_str() : domainJobOn_ ? ", cutting the ground..." : "");
    }
    if (!meshSliceGpu_.vao && meshViewLoaded_ && (showMeshSlice_ || geoDisplay_ != GeoDisplay::Smooth))
        ImGui::TextDisabled("(no mesh view: written by the 'Mesh view' step of a run)");
    if (ImGui::SmallButton("checkMesh log")) ShellExecuteW(nullptr, L"open", util::widen(m.checkLog).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    ImGui::End();
}
