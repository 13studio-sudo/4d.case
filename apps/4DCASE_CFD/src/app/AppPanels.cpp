#include "App.h"
#include "Icons.h"
#include "Theme.h"
#include "Util.h"
#include <imgui_internal.h>
#include <windows.h>
#include <shellapi.h>
#include <commdlg.h>
#include <cmath>

using util::fmt;
using util::join;

static const char* kPatchNames[] = {"inlet", "outlet", "lowerWall (ground)", "upperWall (top)", "front / back (sides)"};
static const ImU32 kPatchColors[] = {IM_COL32(70, 140, 255, 255), IM_COL32(235, 80, 70, 255), IM_COL32(120, 170, 110, 255),
                                     IM_COL32(175, 130, 230, 255), IM_COL32(230, 200, 90, 255)};

static void sectionHeader(const char* text) {
    ImGui::PushFont(theme::fontBold);
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}
static void help(const char* t) {
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28);
        ImGui::TextUnformatted(t);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}
static bool dragV3(const char* label, V3& v, float speed, const char* f = "%.3f") {
    float a[3] = {v.x, v.y, v.z};
    bool ch = ImGui::DragFloat3(label, a, speed, 0, 0, f);
    if (ch) v = V3(a[0], a[1], a[2]);
    return ch;
}

std::string _folderDialog(HWND__* hwnd, const wchar_t* title);
std::string _openCaseDialog(HWND__* hwnd) {
    wchar_t buf[MAX_PATH] = {0};
    OPENFILENAMEW of{};
    of.lStructSize = sizeof(of);
    of.hwndOwner = (HWND)hwnd;
    of.lpstrFilter = L"4D CASE CFD case (*.cfdcase)\0*.cfdcase\0";
    of.lpstrFile = buf;
    of.nMaxFile = MAX_PATH;
    of.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&of) ? util::narrow(buf) : std::string();
}
std::string _savePngDialog(HWND__* hwnd) {
    wchar_t buf[MAX_PATH] = L"viewport.png";
    OPENFILENAMEW of{};
    of.lStructSize = sizeof(of);
    of.hwndOwner = (HWND)hwnd;
    of.lpstrFilter = L"PNG image (*.png)\0*.png\0";
    of.lpstrFile = buf;
    of.nMaxFile = MAX_PATH;
    of.lpstrDefExt = L"png";
    of.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
    return GetSaveFileNameW(&of) ? util::narrow(buf) : std::string();
}
// ================================================================ browser
void App::drawBrowser() {
    ImGui::Begin("BROWSER");
    ImGuiTreeNodeFlags base = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
    auto leaf = [&](const char* label, Selection s, bool* eye = nullptr, ImU32 swatch = 0) {
        ImGui::PushID(label);
        ImGui::PushID(s.index * 131 + s.sub + (int)s.kind * 7919);
        if (eye) {
            ImVec2 p = ImGui::GetCursorScreenPos();
            float sz = ImGui::GetFontSize();
            if (ImGui::InvisibleButton("##eye", ImVec2(sz, sz))) *eye = !*eye;
            drawIcon(ImGui::GetWindowDrawList(), *eye ? Icon::Eye : Icon::EyeOff, ImVec2(p.x, p.y + sz * 0.05f), sz * 0.9f, *eye ? theme::kIconLight : theme::kTextDim, 0);
            ImGui::SameLine(0, 4);
        }
        if (swatch) {
            ImVec2 p = ImGui::GetCursorScreenPos();
            float sz = ImGui::GetFontSize();
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + sz * 0.2f), ImVec2(p.x + sz * 0.6f, p.y + sz * 0.8f), swatch);
            ImGui::Dummy(ImVec2(sz * 0.6f, sz));
            ImGui::SameLine(0, 4);
        }
        bool selected = sel_ == s;
        if (ImGui::Selectable(label, selected)) sel_ = s;
        ImGui::PopID();
        ImGui::PopID();
    };
    std::string root = model_.name + (model_.dirty ? " *" : "");
    ImGui::SetNextItemOpen(true, ImGuiCond_Once);
    if (ImGui::TreeNodeEx("##root", base | ImGuiTreeNodeFlags_DefaultOpen, "%s", root.c_str())) {
        ImGui::SetNextItemOpen(true, ImGuiCond_Once);
        if (ImGui::TreeNodeEx("Wind tunnel", base, "Wind tunnel  %.0f x %.0f x %.0f m", model_.domain.hi.x - model_.domain.lo.x,
                              model_.domain.hi.y - model_.domain.lo.y, model_.domain.hi.z - model_.domain.lo.z)) {
            if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) sel_ = {SelKind::Domain, -1, -1};
            leaf("Domain and inlet", {SelKind::Domain, -1, -1}, &showTunnel_);
            ImGui::SetNextItemOpen(true, ImGuiCond_Once);
            if (ImGui::TreeNodeEx("Boundary conditions", base)) {
                for (int i = 0; i < 5; ++i) leaf(kPatchNames[i], {SelKind::Patch, i, -1}, i == 0 ? &showBC_ : nullptr, kPatchColors[i]);
                ImGui::TreePop();
            }
            ImGui::TreePop();
        }
        ImGui::SetNextItemOpen(true, ImGuiCond_Once);
        if (ImGui::TreeNodeEx("Geometry", base, "Geometry (%zu)", model_.parts.size())) {
            for (size_t i = 0; i < model_.parts.size(); ++i) {
                Part& p = model_.parts[i];
                ImGui::PushID((int)i);
                ImVec2 cp = ImGui::GetCursorScreenPos();
                float sz = ImGui::GetFontSize();
                bool open = ImGui::TreeNodeEx("##part", base | (sel_.kind == SelKind::Part && sel_.index == (int)i ? ImGuiTreeNodeFlags_Selected : 0), "    %s", p.name.c_str());
                if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) sel_ = {SelKind::Part, (int)i, -1};
                // eye over the label start
                ImVec2 ep(cp.x + ImGui::GetTreeNodeToLabelSpacing(), cp.y);
                ImGui::SetCursorScreenPos(ep);
                if (ImGui::InvisibleButton("##peye", ImVec2(sz, sz))) { p.visible = !p.visible; }
                drawIcon(ImGui::GetWindowDrawList(), p.visible ? Icon::Eye : Icon::EyeOff, ImVec2(ep.x, ep.y + sz * 0.05f), sz * 0.9f, p.visible ? theme::kIconLight : theme::kTextDim, 0);
                if (open) {
                    for (size_t r = 0; r < p.mesh->regions.size(); ++r) {
                        bool v = r < p.regionVisible.size() ? (bool)p.regionVisible[r] : true;
                        bool v0 = v;
                        leaf(p.mesh->regions[r].c_str(), {SelKind::Region, (int)i, (int)r}, &v);
                        if (v != v0 && r < p.regionVisible.size()) p.regionVisible[r] = v;
                    }
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
            if (model_.parts.empty()) {
                ImGui::TextDisabled("  no vehicle yet");
                ImGui::SameLine();
                if (ImGui::SmallButton("Import...")) importGeometryDialog();
            }
            ImGui::TreePop();
        }
        ImGui::SetNextItemOpen(true, ImGuiCond_Once);
        if (ImGui::TreeNodeEx("Refinement", base, "Refinement regions (%zu)", model_.boxes.size())) {
            for (size_t i = 0; i < model_.boxes.size(); ++i) {
                std::string l = fmt("%s  (level %d)", model_.boxes[i].name.c_str(), model_.boxes[i].level);
                leaf(l.c_str(), {SelKind::Box, (int)i, -1}, &model_.boxes[i].visible);
            }
            ImGui::TreePop();
        }
        leaf("Reference values", {SelKind::Reference, -1, -1});
        leaf("Mesh settings", {SelKind::Solver, 1, -1});
        leaf("Solver", {SelKind::Solver, 0, -1});
        if (!results_.caseDir.empty()) {
            ImGui::SetNextItemOpen(true, ImGuiCond_Once);
            if (ImGui::TreeNodeEx("Results", base, "Results  %s", results_.surfaceTime.empty() ? "" : ("t = " + results_.surfaceTime).c_str())) {
                for (size_t i = 0; i < surfViews_.size(); ++i) leaf(surfViews_[i].label.c_str(), {SelKind::Surface, (int)i, -1}, &surfViews_[i].visible);
                ImGui::TreePop();
            }
        }
        ImGui::TreePop();
    }
    ImGui::End();
}

// ================================================================ CASE SETUP (OCV-style numbered sections + selected item)
void App::drawProperties() {
    ImGui::Begin("CASE SETUP");
    float fs = ImGui::GetFontSize();
    ImGui::PushItemWidth(-fs * 7.5f);
    // ---- selected item
    bool shown = true;
    switch (sel_.kind) {
        case SelKind::Part: case SelKind::Region:
            if (sel_.index >= 0 && sel_.index < (int)model_.parts.size()) propsPart(model_.parts[sel_.index], sel_.index); else shown = false;
            break;
        case SelKind::Box:
            if (sel_.index >= 0 && sel_.index < (int)model_.boxes.size()) propsBox(model_.boxes[sel_.index], sel_.index); else shown = false;
            break;
        case SelKind::Domain: propsDomain(); break;
        case SelKind::Patch: propsPatch(sel_.index); break;
        case SelKind::Reference: propsReference(); break;
        case SelKind::Solver: if (sel_.index == 1) propsMesh(); else propsSolver(); break;
        default: shown = false;
    }
    if (shown) { ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing(); }
    drawSetupSections();
    ImGui::PopItemWidth();
    ImGui::End();
}

void App::propsPart(Part& p, int index) {
    sectionHeader(("PART  " + p.name).c_str());
    bool ch = false;
    Box3 b = p.mesh->bounds(p.transform());
    ImGui::TextDisabled("%zu triangles, %zu regions", p.mesh->triCount(), p.mesh->regions.size());
    ImGui::TextDisabled("Size %.3f x %.3f x %.3f m", b.size().x, b.size().y, b.size().z);
    ch |= dragV3("Position (m)", p.translate, 0.01f);
    ch |= dragV3("Rotation (deg)", p.rotateDeg, 0.25f, "%.2f");
    ImGui::TextDisabled("Rotate 90:");
    const char* ax[] = {"X", "Y", "Z"};
    for (int a = 0; a < 3; ++a) {
        ImGui::SameLine();
        ImGui::PushID(a);
        if (ImGui::SmallButton(fmt("%s-", ax[a]).c_str())) { p.rotateDeg[a] -= 90; ch = true; }
        ImGui::SameLine(0, 2);
        if (ImGui::SmallButton(fmt("%s+", ax[a]).c_str())) { p.rotateDeg[a] += 90; ch = true; }
        ImGui::PopID();
    }
    float sc = p.scale;
    const char* units[] = {"m (x1)", "mm (x0.001)", "cm (x0.01)", "inch (x0.0254)"};
    int u = std::fabs(sc - 0.001f) < 1e-7f ? 1 : std::fabs(sc - 0.01f) < 1e-7f ? 2 : std::fabs(sc - 0.0254f) < 1e-7f ? 3 : 0;
    if (ImGui::Combo("File units", &u, units, 4)) { float ns[] = {1, 0.001f, 0.01f, 0.0254f}; p.scale = ns[u]; ch = true; }
    if (ImGui::DragFloat("Scale", &p.scale, 0.0005f, 1e-5f, 1000.f, "%.5f")) ch = true;
    if (ImGui::Button("Drop to ground")) dropToGround(index);
    ImGui::SameLine();
    if (ImGui::Button("Center in tunnel")) centerInTunnel(index);
    ImGui::SameLine();
    if (ImGui::Button("Reset")) { p.translate = V3(); p.rotateDeg = V3(); ch = true; }
    ImGui::Checkbox("Include in forces (Cd, Cl, Cm)", &p.inForces);
    int lv[2] = {p.levelMin, p.levelMax};
    if (ImGui::DragInt2("Surface level min/max", lv, 0.05f, 0, 14)) {
        p.levelMin = lv[0]; p.levelMax = std::max(lv[0], lv[1]);
        if (model_.sourceCase.empty() || model_.tier != Tier::Original) model_.tier = Tier::Custom;
        ch = true;
    }
    help("snappyHexMesh refinement on this surface. Cell size = base cell / 2^level. Level 8 with a 1 m base cell is 3.9 mm.");
    ImGui::TextDisabled("Surface cell %.1f - %.1f mm", model_.domain.baseCell() / std::pow(2.0, p.levelMin) * 1000, model_.domain.baseCell() / std::pow(2.0, p.levelMax) * 1000);
    if (model_.parts.size() > 1 && ImGui::Button("Remove part")) {
        model_.parts.erase(model_.parts.begin() + index);
        sel_ = Selection();
        markDirty();
        return;
    }
    if (ch) markDirty();
}

void App::propsBox(RefBox& b, int index) {
    sectionHeader(("REFINEMENT REGION  " + b.name).c_str());
    bool ch = false;
    ch |= dragV3("Min corner (m)", b.lo, 0.02f);
    ch |= dragV3("Max corner (m)", b.hi, 0.02f);
    if (ImGui::DragInt("Level", &b.level, 0.05f, 0, 12)) {
        if (model_.sourceCase.empty() || model_.tier != Tier::Original) model_.tier = Tier::Custom;
        ch = true;
    }
    ImGui::TextDisabled("Cell size inside: %.1f mm", model_.domain.baseCell() / std::pow(2.0, b.level) * 1000);
    if (ImGui::Button("Delete region")) {
        model_.boxes.erase(model_.boxes.begin() + index);
        sel_ = Selection();
        markDirty();
        return;
    }
    if (ch) markDirty();
}

void App::propsDomain() {
    sectionHeader("WIND TUNNEL");
    bool ch = false;
    ch |= dragV3("Min (m)", model_.domain.lo, 0.1f, "%.2f");
    ch |= dragV3("Max (m)", model_.domain.hi, 0.1f, "%.2f");
    int n[3] = {model_.domain.nx, model_.domain.ny, model_.domain.nz};
    if (ImGui::DragInt3("Background cells", n, 0.2f, 1, 1000)) { model_.domain.nx = n[0]; model_.domain.ny = n[1]; model_.domain.nz = n[2]; ch = true; }
    ImGui::TextDisabled("Base cell %.3f m", model_.domain.baseCell());
    float U = (float)model_.flow.U;
    if (ImGui::DragFloat("Inlet speed (m/s)", &U, 0.5f, 1, 340, "%.1f")) { model_.flow.U = U; ch = true; }
    ImGui::SameLine();
    ImGui::TextDisabled("%.0f km/h", model_.flow.U * 3.6);
    if (ImGui::Button("20 m/s")) { model_.flow.U = 20; ch = true; }
    ImGui::SameLine();
    if (ImGui::Button("60 m/s")) { model_.flow.U = 60; ch = true; }
    ImGui::SameLine();
    if (ImGui::Button("100 m/s")) { model_.flow.U = 100; ch = true; }
    ImGui::SameLine();
    ImGui::TextDisabled("(paper speeds)");
    float nu = (float)(model_.flow.nu * 1e5);
    if (ImGui::DragFloat("Air viscosity nu (1e-5 m2/s)", &nu, 0.01f, 0.5f, 5, "%.3f")) { model_.flow.nu = nu * 1e-5; ch = true; }
    float rho = (float)model_.flow.rho;
    if (ImGui::DragFloat("Air density (kg/m3)", &rho, 0.005f, 0.5f, 2, "%.3f")) { model_.flow.rho = rho; ch = true; }
    float I = (float)(model_.flow.intensity * 100);
    if (ImGui::DragFloat("Turbulence intensity (%)", &I, 0.05f, 0.01f, 20, "%.2f")) { model_.flow.intensity = I / 100; ch = true; }
    Box3 g = model_.geometryBounds();
    if (g.valid()) {
        V3 s = g.size();
        double blockage = (s.y * s.z) / ((model_.domain.hi.y - model_.domain.lo.y) * (model_.domain.hi.z - model_.domain.lo.z));
        ImGui::TextDisabled("Blockage ratio %.2f %% (keep below ~5 %%)", blockage * 100);
        double Re = model_.flow.U * model_.ref.lRef / model_.flow.nu;
        ImGui::TextDisabled("Reynolds number (lRef) %.2e", Re);
    }
    if (ImGui::Button("Paper domain 35 x 10 x 15 m")) { model_.domain.lo = V3(-12, -5, 0); model_.domain.hi = V3(23, 5, 15); model_.domain.nx = 35; model_.domain.ny = 10; model_.domain.nz = 15; ch = true; }
    if (ch) markDirty();
}

void App::propsPatch(int i) {
    sectionHeader(fmt("BOUNDARY  %s", i >= 0 && i < 5 ? kPatchNames[i] : "").c_str());
    bool ch = false;
    if (i == 0) {
        ImGui::TextWrapped("Velocity inlet: fixed U = (%.1f, 0, 0) m/s, zero-gradient pressure, k = %.3g m2/s2, omega = %.3g 1/s.",
                           model_.flow.U, model_.flow.k(), model_.flow.omega());
        float U = (float)model_.flow.U;
        if (ImGui::DragFloat("Inlet speed (m/s)", &U, 0.5f, 1, 340, "%.1f")) { model_.flow.U = U; ch = true; }
    } else if (i == 1) {
        ImGui::TextWrapped("Pressure outlet: p = 0 (gauge, i.e. 1 atm), velocity inletOutlet (no back-flow).");
    } else if (i == 2) {
        int g = (int)model_.domain.ground;
        const char* names[] = {groundBCName(GroundBC::ZeroGradient), groundBCName(GroundBC::Moving), groundBCName(GroundBC::NoSlip), groundBCName(GroundBC::Slip)};
        if (ImGui::Combo("Ground", &g, names, 4)) { model_.domain.ground = (GroundBC)g; ch = true; }
        help("Paper: all boundaries other than inlet and outlet are zero gradient. A moving ground (road at air speed) is closer to a real road and is what the LES_RL9-10 case uses.");
    } else if (i == 3) {
        int t = (int)model_.domain.top;
        const char* names[] = {sideBCName(SideBC::ZeroGradient), sideBCName(SideBC::Symmetry), sideBCName(SideBC::Slip)};
        if (ImGui::Combo("Top", &t, names, 3)) { model_.domain.top = (SideBC)t; ch = true; }
    } else if (i == 4) {
        int t = (int)model_.domain.sides;
        const char* names[] = {sideBCName(SideBC::ZeroGradient), sideBCName(SideBC::Symmetry), sideBCName(SideBC::Slip)};
        if (ImGui::Combo("Sides", &t, names, 3)) { model_.domain.sides = (SideBC)t; ch = true; }
    }
    ImGui::TextDisabled("Vehicle surfaces: no-slip walls with Spalding wall functions (any y+).");
    if (ImGui::Button("Use the paper's boundary conditions")) {
        model_.domain.ground = GroundBC::ZeroGradient; model_.domain.top = SideBC::ZeroGradient; model_.domain.sides = SideBC::ZeroGradient; ch = true;
    }
    if (ch) markDirty();
}

void App::propsReference() {
    sectionHeader("REFERENCE VALUES");
    bool ch = false;
    float A = (float)model_.ref.Aref, L = (float)model_.ref.lRef;
    if (ImGui::DragFloat("Aref, frontal area (m2)", &A, 0.001f, 0.01f, 20, "%.4f")) { model_.ref.Aref = A; model_.ref.autoArea = false; ch = true; }
    ImGui::SameLine();
    if (ImGui::SmallButton("Measure")) computeFrontalArea();
    ImGui::Checkbox("Measure Aref before each run", &model_.ref.autoArea);
    if (ImGui::DragFloat("lRef, wheelbase (m)", &L, 0.005f, 0.01f, 20, "%.3f")) { model_.ref.lRef = L; ch = true; }
    ch |= dragV3("Moment center CofR (m)", model_.ref.CofR, 0.005f);
    ImGui::TextDisabled("Lift +z, drag +x, pitch axis +y. Downforce = -Lift.");
    if (model_.bench.id == BenchId::RL9_10) ImGui::TextDisabled("The paper's coefficients match the case value 0.75 m2 (its text quotes 0.52 m2).");
    if (ch) markDirty();
}

void App::propsMesh() {
    sectionHeader("MESH SETTINGS");
    bool ch = false;
    int t = (int)model_.tier;
    const char* tiers[] = {tierName(Tier::Quick), tierName(Tier::Paper), tierName(Tier::Original), tierName(Tier::Custom)};
    if (ImGui::Combo("Preset", &t, tiers, 4)) { if (t <= 1) model_.applyTier((Tier)t); else model_.tier = (Tier)t; ch = true; }
    // refinement levels: double-click (or Ctrl+click) a number to type it, drag to change
    ImGui::Spacing();
    ImGui::TextDisabled("SURFACE REFINEMENT  (min level everywhere on the surface, max where it curves sharply)");
    double base = model_.domain.baseCell();
    bool keepReplica = !model_.sourceCase.empty() && model_.tier == Tier::Original;
    if (ImGui::BeginTable("lv", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("surface");
        ImGui::TableSetupColumn("min");
        ImGui::TableSetupColumn("max");
        ImGui::TableSetupColumn("cell size");
        ImGui::TableHeadersRow();
        for (size_t i = 0; i < model_.parts.size(); ++i) {
            Part& p = model_.parts[i];
            ImGui::PushID((int)i);
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(p.name.c_str());
            ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1);
            bool c1 = ImGui::DragInt("##min", &p.levelMin, 0.05f, 0, 14);
            ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1);
            bool c2 = ImGui::DragInt("##max", &p.levelMax, 0.05f, 0, 14);
            if (c1 || c2) {
                p.levelMin = std::max(0, std::min(14, p.levelMin));
                p.levelMax = std::max(p.levelMin, std::min(14, p.levelMax));
                if (!keepReplica) model_.tier = Tier::Custom;
                ch = true;
            }
            ImGui::TableNextColumn(); ImGui::TextDisabled("%.1f - %.1f mm", base / std::pow(2.0, p.levelMin) * 1000, base / std::pow(2.0, p.levelMax) * 1000);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::TextDisabled("REGION REFINEMENT");
    if (ImGui::BeginTable("bx", 3, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("region");
        ImGui::TableSetupColumn("level");
        ImGui::TableSetupColumn("cell size");
        ImGui::TableHeadersRow();
        for (size_t i = 0; i < model_.boxes.size(); ++i) {
            RefBox& b = model_.boxes[i];
            ImGui::PushID(1000 + (int)i);
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(b.name.c_str());
            ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1);
            if (ImGui::DragInt("##lv", &b.level, 0.05f, 0, 12)) {
                b.level = std::max(0, std::min(12, b.level));
                if (!keepReplica) model_.tier = Tier::Custom;
                ch = true;
            }
            ImGui::TableNextColumn(); ImGui::TextDisabled("%.1f mm", base / std::pow(2.0, b.level) * 1000);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::TextDisabled("Double-click a level to type it. Estimated %.1f million cells, about %.0f GB.", model_.estimateCells() / 1e6, model_.estimateMemoryGB());
    if (keepReplica) ImGui::TextDisabled("Benchmark: the case's own snappyHexMeshDict is used with these levels.");
    ImGui::Spacing();
    ch |= ImGui::SliderInt("Cells between levels", &model_.mesh.nCellsBetweenLevels, 1, 6);
    ch |= ImGui::Checkbox("Boundary layers", &model_.mesh.layers);
    if (model_.mesh.layers) {
        ch |= ImGui::SliderInt("Layers", &model_.mesh.nLayers, 1, 40);
        float e = (float)model_.mesh.expansion;
        if (ImGui::DragFloat("Expansion ratio", &e, 0.01f, 1, 2)) { model_.mesh.expansion = e; ch = true; }
        ch |= ImGui::Checkbox("Layers on the ground too", &model_.mesh.groundLayers);
        help("Adds the same layers on the ground (lowerWall), as the OpenFOAM motorBike tutorial does. Needs a wall ground "
             "(moving or no-slip).");
        float fl = (float)(model_.mesh.firstLayer * 1e6);
        if (ImGui::DragFloat("First layer (um, 0 = relative)", &fl, 0.1f, 0, 5000, "%.1f")) { model_.mesh.firstLayer = fl * 1e-6; ch = true; }
        help("0: the last layer is 0.4 of the surface cell (wall functions, y+ 30 to 300). A thickness in micrometers "
             "starts the first cell there for a resolved wall (y+ about 1 needs a few micrometers at 100 m/s).");
    }
    ch |= ImGui::SliderInt("Feature edge level (0 = off)", &model_.mesh.featureLevel, 0, 11);
    ch |= dragV3("Location in mesh (m)", model_.mesh.locationInMesh, 0.05f);
    help("Any point in the air (not inside the vehicle). snappyHexMesh keeps the region that contains it.");
    if (ch) markDirty();
}

void App::propsSolver() {
    sectionHeader("SOLVER");
    bool ch = false;
    int r = (int)model_.solver.ras;
    const char* ras[] = {"k-omega SST (paper)", "Spalart-Allmaras", "realizable k-epsilon"};
    if (ImGui::Combo("RANS model", &r, ras, 3)) { model_.solver.ras = (RasModel)r; ch = true; }
    ch |= ImGui::DragInt("Steady iterations", &model_.solver.steadyIters, 5, 50, 20000);
    ch |= ImGui::Checkbox("Then transient LES (pisoFoam)", &model_.solver.runLes);
    if (model_.solver.runLes) {
        int l = (int)model_.solver.les;
        const char* les[] = {"Smagorinsky + van Driest (paper)", "WALE", "Spalart-Allmaras DDES"};
        if (ImGui::Combo("LES model", &l, les, 3)) { model_.solver.les = (LesModel)l; ch = true; }
        float dt = (float)(model_.solver.dt * 1e4);
        if (ImGui::DragFloat("Time step (1e-4 s)", &dt, 0.01f, 0.01f, 10, "%.3f")) { model_.solver.dt = dt * 1e-4; ch = true; }
        float et = (float)model_.solver.endTime, av = (float)model_.solver.avgStart;
        if (ImGui::DragFloat("End time (s)", &et, 0.005f, 0.001f, 10, "%.3f")) { model_.solver.endTime = et; ch = true; }
        if (ImGui::DragFloat("Average from (s)", &av, 0.005f, 0, 10, "%.3f")) { model_.solver.avgStart = av; ch = true; }
        ch |= ImGui::DragInt("Write fields every (steps)", &model_.solver.writeEvery, 10, 1, 100000);
        double co = model_.courant();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(co > 1.5 ? theme::kWarn : theme::kGood), "Courant number at the finest cells about %.1f", co);
        help("U * dt / smallest cell. PISO is stable and accurate below ~1. The paper used dt = 1e-4 s.");
    }
    ch |= ImGui::Checkbox("First-order upwind convection (paper)", &model_.solver.upwind);
    help("The paper used bounded Gauss upwind. Second-order (linearUpwind / LUST) is the default here because it is more accurate on the same mesh.");
    deviceCombo();
    int np = model_.solver.nProcs;
    if (ImGui::SliderInt("CPU cores", &np, 1, 64)) { model_.solver.nProcs = np; settings_.nProcs = np; ch = true; }
    if (!engine_.canParallel()) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kWarn), "Parallel runs need Microsoft MPI (see Settings).");
    float q = (float)model_.post.qIso;
    if (ImGui::DragFloat("Q iso value (1/s2)", &q, 100, 1, 1e8, "%.0f", ImGuiSliderFlags_Logarithmic)) { model_.post.qIso = q; ch = true; }
    float cz = (float)model_.post.cutZ, cx = (float)model_.post.cutX;
    if (ImGui::DragFloat("Horizontal cut height (m)", &cz, 0.01f)) { model_.post.cutZ = cz; ch = true; }
    if (ImGui::DragFloat("Cross cut x (m)", &cx, 0.01f)) { model_.post.cutX = cx; ch = true; }
    ch |= ImGui::Checkbox("Collect results after the run (reconstructPar)", &model_.post.reconstruct);
    help("One serial OpenFOAM case in the run folder: ParaView (case.foam) and Tecplot 360 (OpenFOAM loader) open it directly.");
    ch |= ImGui::Checkbox("Export VTK of the last time step (foamToVTK)", &model_.post.exportVtk);
    help("Legacy VTK files in the VTK folder for any tool (Tecplot, ParaView, VisIt). Large: about 1 GB per 5 million cells.");
    if (ch) markDirty();
}

void App::drawSetupSections() {
    float fs = ImGui::GetFontSize();
    auto num = [&](int n, const char* title, bool ok) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetCursorScreenPos();
        dl->AddCircleFilled(ImVec2(p.x + fs * 0.6f, p.y + fs * 0.6f), fs * 0.6f, ok ? theme::kAccent : theme::kHeader);
        char b[4];
        snprintf(b, 4, "%d", n);
        ImVec2 ts = ImGui::CalcTextSize(b);
        dl->AddText(ImVec2(p.x + fs * 0.6f - ts.x * 0.5f, p.y + fs * 0.6f - ts.y * 0.5f), ok ? IM_COL32(255, 255, 255, 255) : theme::kText, b);
        ImGui::Dummy(ImVec2(fs * 1.3f, fs * 1.2f));
        ImGui::SameLine();
        ImGui::PushFont(theme::fontBold);
        bool open = ImGui::CollapsingHeader(title, ImGuiTreeNodeFlags_DefaultOpen);
        ImGui::PopFont();
        return open;
    };
    auto row = [](const char* k, const std::string& v) {
        ImGui::TextDisabled("%s", k);
        ImGui::SameLine(ImGui::GetFontSize() * 8.5f);
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(v.c_str());
        ImGui::PopTextWrapPos();
    };
    if (num(1, "Geometry", !model_.parts.empty())) {
        if (model_.parts.empty()) {
            ImGui::TextDisabled("Import a car or motorbike (STL / OBJ).");
            if (ImGui::Button("Import vehicle...")) importGeometryDialog();
        }
        for (auto& p : model_.parts) {
            Box3 b = p.mesh->bounds(p.transform());
            row(p.name.c_str(), fmt("%.2f x %.2f x %.2f m, %zu triangles", b.size().x, b.size().y, b.size().z, p.mesh->triCount()));
        }
    }
    if (num(2, "Wind tunnel and boundaries", true)) {
        const Domain& d = model_.domain;
        row("Domain", fmt("%.0f x %.0f x %.0f m", d.hi.x - d.lo.x, d.hi.y - d.lo.y, d.hi.z - d.lo.z));
        {
            ImGui::TextDisabled("Inlet speed");
            ImGui::SameLine(ImGui::GetFontSize() * 8.5f);
            float u = (float)model_.flow.U;
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5);
            if (ImGui::DragFloat("##inletU", &u, 0.5f, 1.f, 340.f, "%.1f m/s")) { model_.flow.U = std::max(1.f, u); markDirty(); }
            ImGui::SameLine();
            ImGui::TextDisabled("%.0f km/h", model_.flow.U * 3.6);
            ImGui::SameLine();
            for (int sp : {20, 60, 100}) {
                ImGui::PushID(sp);
                if (ImGui::SmallButton(fmt("%d", sp).c_str())) { model_.flow.U = sp; markDirty(); }
                ImGui::PopID();
                ImGui::SameLine(0, 2);
            }
            ImGui::NewLine();
        }
        row("Outlet", "p = 0 (1 atm)");
        row("Ground", groundBCName(d.ground));
        row("Top / sides", fmt("%s / %s", sideBCName(d.top), sideBCName(d.sides)));
        row("Vehicle", "no-slip wall");
    }
    if (num(3, "Mesh", true)) {
        row("Preset", tierName(model_.tier));
        int lmin = 99, lmax = 0;
        for (auto& p : model_.parts) { lmin = std::min(lmin, p.levelMin); lmax = std::max(lmax, p.levelMax); }
        if (lmax > 0) row("Surface level", fmt("%d - %d (%.1f mm)", lmin, lmax, model_.minCellSize() * 1000));
        for (auto& b : model_.boxes) row(b.name.c_str(), fmt("level %d (%.0f mm)", b.level, model_.domain.baseCell() / std::pow(2.0, b.level) * 1000));
        double cells = model_.estimateCells();
        row("Estimated cells", fmt("%.1f million", cells / 1e6));
        double gb = model_.estimateMemoryGB();
        row("Memory", fmt("about %.0f GB", gb));
        MEMORYSTATUSEX ms{sizeof(ms)};
        GlobalMemoryStatusEx(&ms);
        double ram = ms.ullTotalPhys / 1073741824.0;
        if (ram > 0 && gb > ram * 0.9) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kBad), "Likely more memory than this computer has (%.0f GB).", ram);
    }
    if (num(4, "Solver", true)) {
        row("RANS", fmt("simpleFoam %s, %d iterations", rasName(model_.solver.ras), model_.solver.steadyIters));
        if (model_.solver.runLes) row("LES", fmt("pisoFoam %s, dt %.0e s, %.3g s", lesName(model_.solver.les), model_.solver.dt, model_.solver.endTime));
        {
            const char* mn[] = {"scotch", "hierarchical", "simple"};
            row("Parallel", fmt("%d processes, %s%s%s", engine_.canParallel() ? model_.solver.nProcs : 1, mn[model_.solver.decompMethod],
                                model_.solver.hosts.empty() ? "" : ", cluster", engine_.canParallel() ? "" : " (MS-MPI missing)"));
            ImGui::SameLine();
            if (ImGui::SmallButton("Plan...")) showParallel_ = true;
        }
        int np = engine_.canParallel() ? model_.solver.nProcs : 1;
        row("Estimated time", util::fmtDuration(model_.estimateHours(true, np) * 3600));
    }
    if (num(5, "Reference values", true)) {
        row("Aref", fmt("%.4f m2%s", model_.ref.Aref, model_.ref.autoArea ? " (measured)" : ""));
        row("lRef", fmt("%.3f m", model_.ref.lRef));
        row("CofR", fmt("(%.3f, %.3f, %.3f)", model_.ref.CofR.x, model_.ref.CofR.y, model_.ref.CofR.z));
        row("Dynamic pressure", fmt("%.0f Pa", 0.5 * model_.flow.rho * model_.flow.U * model_.flow.U));
    }
    if (num(6, "Run", pipeline_ && pipeline_->finished())) {
        std::string v = model_.validate();
        if (!v.empty()) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kWarn), "%s", v.c_str());
        bool running = pipeline_ && pipeline_->running();
        ImGui::BeginDisabled(running || !v.empty() || !engine_.ok());
        ImGui::PushStyleColor(ImGuiCol_Button, theme::kActiveBg);
        if (ImGui::Button(model_.bench.active ? "  Run benchmark validation  " : "  Run simulation  ", ImVec2(-1, 0))) requestRun();
        ImGui::PopStyleColor();
        ImGui::EndDisabled();
        if (!engine_.ok()) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kBad), "OpenFOAM not found: Settings > General.");
        if (!runDir_.empty()) { ImGui::TextDisabled("Run folder"); ImGui::TextWrapped("%s", runDir_.c_str()); }
    }
    if (!importRep_.notes.empty() && model_.bench.active) {
        ImGui::Spacing();
        sectionHeader("BENCHMARK NOTES");
        for (auto& n : importRep_.notes) { ImGui::Bullet(); ImGui::TextWrapped("%s", n.c_str()); }
    }
}

// ================================================================ RUN panel
void App::plotSeries(const char* id, const std::vector<std::pair<std::string, std::vector<float>>>& series, const std::vector<float>& x,
                     bool logY, float height, const std::vector<ImU32>& colors) {
    ImGui::PushID(id);
    ImVec2 p = ImGui::GetCursorScreenPos();
    float W = ImGui::GetContentRegionAvail().x, H = height;
    ImGui::InvisibleButton("##plot", ImVec2(std::max(10.f, W), H));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + W, p.y + H), theme::kInput);
    float fs = ImGui::GetFontSize();
    float L = p.x + fs * 3.2f, R = p.x + W - fs * 0.5f, T = p.y + fs * 0.5f, B = p.y + H - fs * 1.3f;
    float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
    size_t n = x.size();
    for (auto& s : series)
        for (size_t i = 0; i < std::min(n, s.second.size()); ++i) {
            float v = s.second[i];
            if (logY) { if (v <= 0) continue; v = std::log10(v); }
            if (!std::isfinite(v)) continue;
            y0 = std::min(y0, v); y1 = std::max(y1, v);
        }
    if (n > 0) { x0 = x.front(); x1 = x.back(); }
    if (n < 2 || y0 > y1) {
        dl->AddText(ImVec2(L, (T + B) * 0.5f - fs * 0.5f), theme::kTextDim, "waiting for data...");
        ImGui::PopID();
        return;
    }
    if (logY) { y0 = std::floor(y0); y1 = std::ceil(y1); if (y1 - y0 < 1) y1 = y0 + 1; }
    else { float pad = (y1 - y0) * 0.08f + 1e-6f; y0 -= pad; y1 += pad; }
    if (x1 <= x0) x1 = x0 + 1;
    auto X = [&](float v) { return L + (v - x0) / (x1 - x0) * (R - L); };
    auto Y = [&](float v) { return B - (v - y0) / (y1 - y0) * (B - T); };
    // grid
    ImGui::PushFont(theme::fontSmall);
    if (logY) {
        for (int e = (int)y0; e <= (int)y1; ++e) {
            dl->AddLine(ImVec2(L, Y((float)e)), ImVec2(R, Y((float)e)), theme::line(18));
            dl->AddText(ImVec2(p.x + 4, Y((float)e) - fs * 0.45f), theme::kTextDim, fmt("1e%d", e).c_str());
        }
    } else {
        for (int k = 0; k <= 4; ++k) {
            float v = y0 + (y1 - y0) * k / 4;
            dl->AddLine(ImVec2(L, Y(v)), ImVec2(R, Y(v)), theme::line(18));
            dl->AddText(ImVec2(p.x + 4, Y(v) - fs * 0.45f), theme::kTextDim, fmt("%.3g", v).c_str());
        }
    }
    dl->AddText(ImVec2(L, B + 2), theme::kTextDim, fmt("%.4g", x0).c_str());
    std::string xe = fmt("%.4g", x1);
    dl->AddText(ImVec2(R - ImGui::CalcTextSize(xe.c_str()).x, B + 2), theme::kTextDim, xe.c_str());
    // series (decimate to the pixel width)
    float lx = L + fs * 0.3f;
    for (size_t si = 0; si < series.size(); ++si) {
        const auto& s = series[si];
        ImU32 col = colors.empty() ? theme::kIcon : colors[si % colors.size()];
        size_t m = std::min(n, s.second.size());
        size_t step = std::max<size_t>(1, m / (size_t)std::max(50.f, (R - L)));
        ImVec2 prev;
        bool have = false;
        for (size_t i = 0; i < m; i += step) {
            float v = s.second[i];
            if (logY) { if (v <= 0) { have = false; continue; } v = std::log10(v); }
            if (!std::isfinite(v)) { have = false; continue; }
            ImVec2 q(X(x[i]), Y(v));
            if (have) dl->AddLine(prev, q, col, 1.3f);
            prev = q;
            have = true;
        }
        dl->AddText(ImVec2(lx, T), col, s.first.c_str());
        lx += ImGui::CalcTextSize(s.first.c_str()).x + fs * 0.8f;
    }
    ImGui::PopFont();
    // hover readout
    if (ImGui::IsItemHovered()) {
        float mx = ImGui::GetIO().MousePos.x;
        float xv = x0 + (mx - L) / (R - L) * (x1 - x0);
        size_t i = (size_t)(std::lower_bound(x.begin(), x.end(), xv) - x.begin());
        if (i < n) {
            dl->AddLine(ImVec2(X(x[i]), T), ImVec2(X(x[i]), B), theme::line(60));
            std::string t = fmt("x = %.5g", x[i]);
            for (auto& s : series) if (i < s.second.size()) t += fmt("\n%s = %.5g", s.first.c_str(), s.second[i]);
            ImGui::SetTooltip("%s", t.c_str());
        }
    }
    ImGui::PopID();
}

void App::drawRunPanel() {
    if (!showRun_) return;
    static int seenWs = -1;   // entering SOLVE brings this tab to the front of its dock
    if (seenWs != (int)ws_) { if (ws_ == Workspace::Solve && frameNo_ > 1) ImGui::SetNextWindowFocus(); seenWs = frameNo_ > 1 ? (int)ws_ : -1; }
    ImGui::Begin("RUN PROCESS", &showRun_);
    float fs = ImGui::GetFontSize();
    if (!pipeline_) {
        ImGui::TextDisabled("No run yet. Check the CASE SETUP (right), then Run (SOLVE workspace or step 6).");
        if (!engine_.ok()) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kBad), "%s", engine_.status.c_str());
        ImGui::End();
        return;
    }
    auto steps = pipeline_->steps();
    // step strip (like the 4D CASE history timeline)
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float x = ImGui::GetCursorScreenPos().x, y = ImGui::GetCursorScreenPos().y;
    float bw = std::max(fs * 7.5f, (ImGui::GetContentRegionAvail().x - fs) / std::max<size_t>(1, steps.size()));
    for (size_t i = 0; i < steps.size(); ++i) {
        const Step& s = steps[i];
        ImU32 c = s.state == StepState::Done ? theme::kGood : s.state == StepState::Running ? theme::kAccent : s.state == StepState::Failed ? theme::kBad
                : s.state == StepState::Skipped ? theme::kTextDim : theme::kHeader;
        ImVec2 a(x + i * bw, y), b(x + (i + 1) * bw - fs * 0.3f, y + fs * 2.6f);
        dl->AddRectFilled(a, b, theme::kInput);
        dl->AddRectFilled(a, ImVec2(b.x, a.y + 3), c);
        if (s.state == StepState::Running) {
            float ph = (float)std::fmod(util::secondsSinceStart(), 1.5) / 1.5f;
            dl->AddRectFilled(ImVec2(a.x, a.y), ImVec2(a.x + (b.x - a.x) * ph, a.y + 3), IM_COL32(255, 200, 150, 255));
        }
        ImGui::PushFont(theme::fontSmall);
        std::string t = s.title;
        while (t.size() > 3 && ImGui::CalcTextSize(t.c_str()).x > bw - fs * 0.8f) t = t.substr(0, t.size() - 4) + "..";
        dl->AddText(ImVec2(a.x + fs * 0.3f, a.y + fs * 0.35f), theme::kText, t.c_str());
        std::string st = s.state == StepState::Done ? util::fmtDuration(s.tEnd - s.tStart) : s.state == StepState::Running ? util::fmtDuration(util::secondsSinceStart() - s.tStart)
                       : s.state == StepState::Failed ? "failed" : s.state == StepState::Skipped ? "skipped" : "";
        dl->AddText(ImVec2(a.x + fs * 0.3f, a.y + fs * 1.3f), c, st.c_str());
        ImGui::PopFont();
        if (ImGui::IsMouseHoveringRect(a, b) && !s.error.empty()) ImGui::SetTooltip("%s\nlog: %s", s.error.c_str(), s.logFile.c_str());
    }
    ImGui::Dummy(ImVec2(1, fs * 2.8f));
    // status line
    Residuals r = pipeline_->residuals();
    int cur = pipeline_->currentStep();
    std::string status = pipeline_->running() ? (cur >= 0 && cur < (int)steps.size() ? steps[cur].title : "") : pipeline_->finished() ? "Finished" : "Stopped";
    ImGui::Text("%s   elapsed %s", status.c_str(), util::fmtDuration(pipeline_->elapsed()).c_str());
    if (cur >= 0 && cur < (int)steps.size() && (steps[cur].id == "simple" || steps[cur].id == "piso")) {
        double end = pipeline_->planEnd(steps[cur].id);
        double t = r.simTime;
        if (end > 0) {
            float f = (float)std::min(1.0, t / end);
            double el = util::secondsSinceStart() - steps[cur].tStart;
            double eta = f > 0.01 ? el / f - el : 0;
            ImGui::SameLine();
            ImGui::ProgressBar(f, ImVec2(fs * 14, 0), fmt("%s %.5g / %.5g", steps[cur].id == "piso" ? "t" : "iter", t, end).c_str());
            if (eta > 0) { ImGui::SameLine(); ImGui::TextDisabled("about %s left", util::fmtDuration(eta).c_str()); }
        }
        if (steps[cur].id == "piso") { ImGui::SameLine(); ImGui::TextDisabled("Courant max %.2f", r.courantMax); }
    }
    ImGui::End();
}

// ---- FORCE COEFFICIENTS: Cd, Cl, Cm history (residuals have their own panel, solver output the OPENFOAM LOG panel)
void App::drawCoeffPanel() {
    if (!showCoeffs_) return;
    ImGui::Begin("FORCE COEFFICIENTS", &showCoeffs_);
    float fs = ImGui::GetFontSize();
    Series csReplay;
    const Series* csp = !results_.coeffsLes.empty() ? &results_.coeffsLes : &results_.coeffs;
    if (replayIter_ > 0 && results_.coeffsLes.empty()) {   // replay N: the history up to iteration N
        csReplay.cols = csp->cols;
        for (auto& row : csp->rows) if (!row.empty() && row[0] <= replayIter_ + 1e-6) csReplay.rows.push_back(row);
        csp = &csReplay;
    }
    const Series& cs = *csp;
    static bool skipStart = false;   // default: every iteration from the start
    ImGui::Checkbox("Skip the first 10 %", &skipStart);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Zoom the scale on the converged part (the first iterations start from potential flow).");
    if (!cs.rows.empty()) { ImGui::SameLine(); ImGui::TextDisabled("%zu %s", cs.rows.size(), results_.coeffsLes.empty() ? "iterations" : "time steps"); }
    float ph = std::max(fs * 6, ImGui::GetContentRegionAvail().y - fs * 0.5f);
    ImGui::BeginChild("##coef", ImVec2(0, ph));
    int iCd = cs.col("Cd"), iCl = cs.col("Cl"), iCm = cs.col("CmPitch");
    std::vector<std::pair<std::string, std::vector<float>>> cv;
    if (iCd >= 0) cv.push_back({"Cd", cs.column(iCd)});
    if (iCl >= 0) cv.push_back({"Cl", cs.column(iCl)});
    if (iCm >= 0) cv.push_back({"Cm", cs.column(iCm)});
    // skip the first iterations (potential-flow start transients) so the scale is readable
    std::vector<float> xs = cs.column(0);
    size_t skip = skipStart && cs.rows.size() > 40 && results_.coeffsLes.empty() ? cs.rows.size() / 10 : 0;
    if (skip) {
        xs.erase(xs.begin(), xs.begin() + skip);
        for (auto& s : cv) s.second.erase(s.second.begin(), s.second.begin() + std::min(skip, s.second.size()));
    }
    plotSeries("coeffs", cv, xs, false, ph - fs * 0.2f, {IM_COL32(255, 122, 24, 255), IM_COL32(80, 160, 255, 255), IM_COL32(110, 210, 110, 255)});
    ImGui::EndChild();
    ImGui::End();
}

// ================================================================ RESULTS panel
void App::benchmarkCard() {
    if (!model_.bench.active) return;
    const BenchmarkTarget& b = model_.bench;
    sectionHeader("BENCHMARK VALIDATION");
    ImGui::TextWrapped("%s", b.label.c_str());
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
    ImGui::TextWrapped("%s", b.source.c_str());
    ImGui::PopStyleColor();
    if (!summary_.valid) { ImGui::TextDisabled("Run the benchmark to compare."); return; }
    // Cd: relative band; Cl and Cm: absolute band (they can be near zero)
    auto line = [&](const char* name, double v, double ref, bool absolute) {
        double diff = v - ref;
        bool pass = absolute ? std::fabs(diff) <= b.clBand : std::fabs(diff) <= b.tolerance * std::fabs(ref);
        ImGui::TableNextRow();
        ImGui::TableNextColumn(); ImGui::TextUnformatted(name);
        ImGui::TableNextColumn(); ImGui::Text("%+.4f", v);
        ImGui::TableNextColumn(); ImGui::Text("%+.4f", ref);
        ImGui::TableNextColumn();
        if (absolute) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(pass ? theme::kGood : theme::kWarn), "%+.4f", diff);
        else ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(pass ? theme::kGood : theme::kWarn), "%+.1f %%", ref != 0 ? diff / std::fabs(ref) * 100 : 0);
        ImGui::TableNextColumn(); ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(pass ? theme::kGood : theme::kWarn), pass ? "pass" : "off");
    };
    if (ImGui::BeginTable("bench", 5, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("");
        ImGui::TableSetupColumn("this run");
        ImGui::TableSetupColumn("reference");
        ImGui::TableSetupColumn("diff");
        ImGui::TableSetupColumn("");
        ImGui::TableHeadersRow();
        line("Cd", summary_.Cd, b.Cd, false);
        line("Cl", summary_.Cl, b.Cl, true);
        if (b.hasCm) line("Cm", summary_.Cm, b.Cm, true);
        ImGui::EndTable();
    }
    ImGui::TextDisabled("Pass bands: Cd within %.0f %%, Cl / Cm within %.2f.", b.tolerance * 100, b.clBand);
    {
        double refU = b.id == BenchId::RL9_10 ? 100 : 20;
        if (std::fabs(model_.flow.U - refU) > 1e-6)
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kWarn), "The reference values are for %.0f m/s; this run is at %.1f m/s.", refU, model_.flow.U);
    }
    if (b.CdWingless > 0) ImGui::TextDisabled("Paper wingless: Cd %.3f, Cl %+.3f.", b.CdWingless, b.ClWingless);
    bool refIsLes = b.id != BenchId::TutorialSimple;
    if (refIsLes && !summary_.les) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kWarn), "The reference is a time-averaged LES; this is the steady RANS stage.");
    else ImGui::TextDisabled("%s", summary_.les ? "LES, time-averaged." : "Steady RANS.");
}
void App::keyResults() {
    sectionHeader("KEY RESULTS");
    if (!summary_.valid) { ImGui::TextDisabled("Cl, Cd, Cm, downforce and lift-to-drag appear here during and after a run."); return; }
    float fs = ImGui::GetFontSize();
    struct K { const char* name; std::string value; const char* unit; };
    double ld = summary_.Cd != 0 ? summary_.Cl / summary_.Cd : 0;
    K ks[] = {{"Cl", fmt("%+.4f", summary_.Cl), "lift coefficient"},
              {"Cd", fmt("%.4f", summary_.Cd), "drag coefficient"},
              {"Cm", fmt("%+.4f", summary_.Cm), "pitching moment"},
              {"Downforce", fmt("%.0f N", summary_.downforce), fmt("%.1f kgf", summary_.downforce / 9.81).c_str()},
              {"L/D", fmt("%+.3f", ld), "lift-to-drag (Cl/Cd)"}};
    std::string kg = fmt("%.1f kgf", summary_.downforce / 9.81);
    ks[3].unit = kg.c_str();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float W = ImGui::GetContentRegionAvail().x;
    int cols = W > fs * 26 ? 3 : 2;
    float cw = (W - (cols - 1) * fs * 0.4f) / cols, ch = fs * 4.0f;
    for (int i = 0; i < 5; ++i) {
        if (i % cols) ImGui::SameLine(0, fs * 0.4f);
        ImVec2 p = ImGui::GetCursorScreenPos();
        dl->AddRectFilled(p, ImVec2(p.x + cw, p.y + ch), theme::kInput);
        dl->AddText(ImVec2(p.x + fs * 0.5f, p.y + fs * 0.3f), theme::kTextDim, ks[i].name);
        ImGui::PushFont(theme::fontBig);
        dl->AddText(ImVec2(p.x + fs * 0.5f, p.y + fs * 1.15f), i == 3 || i == 4 ? theme::kIcon : theme::kText, ks[i].value.c_str());
        ImGui::PopFont();
        ImGui::PushFont(theme::fontSmall);
        dl->AddText(ImVec2(p.x + fs * 0.5f, p.y + fs * 2.75f), theme::kTextDim, ks[i].unit);
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(cw, ch));
    }
    ImGui::TextDisabled("%s at %.0f m/s (%.0f km/h); downforce = -Cl q Aref, q = %.0f Pa.", summary_.les ? "LES time mean" : "RANS",
                        model_.flow.U, model_.flow.U * 3.6, 0.5 * model_.flow.rho * model_.flow.U * model_.flow.U);
}

void App::coefficientTable() {
    sectionHeader("AERODYNAMIC COEFFICIENTS");
    if (!summary_.valid) { ImGui::TextDisabled("No force data yet."); return; }
    ImGui::TextDisabled(summary_.les ? "LES, mean over t >= %.4g s" : "RANS, mean of the last 20 %% (from iteration %.0f)", summary_.avgFrom);
    if (ImGui::BeginTable("coef", 3, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthStretch, 1.5f);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthStretch, 1.1f);
        ImGui::TableHeadersRow();
        auto row = [](const char* k, const std::string& v, const std::string& u) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(k);
            ImGui::TableNextColumn(); ImGui::PushFont(theme::fontBold); ImGui::TextUnformatted(v.c_str()); ImGui::PopFont();
            ImGui::TableNextColumn(); ImGui::TextDisabled("%s", u.c_str());
        };
        row("Cd  drag", fmt("%.4f", summary_.Cd), summary_.les ? fmt("+/- %.4f", summary_.CdStd) : "");
        row("Cl  lift", fmt("%+.4f", summary_.Cl), summary_.les ? fmt("+/- %.4f", summary_.ClStd) : "");
        row("Cm  pitch", fmt("%+.4f", summary_.Cm), "about CofR");
        row("Cl front / rear", fmt("%+.4f / %+.4f", summary_.ClF, summary_.ClR), "");
        row("|Cl / Cd|", fmt("%.3f", std::fabs(summary_.ClCd())), "paper's merit");
        row("Drag", fmt("%.1f N", summary_.drag), fmt("%.2f kgf", summary_.drag / 9.81));
        row("Downforce", fmt("%.1f N", summary_.downforce), fmt("%.2f kgf", summary_.downforce / 9.81));
        row("Drag power", fmt("%.1f kW", summary_.drag * model_.flow.U / 1000), fmt("at %.0f km/h", model_.flow.U * 3.6));
        ImGui::EndTable();
    }
    ImGui::TextDisabled("q = %.0f Pa, Aref = %.4f m2, lRef = %.3f m", 0.5 * model_.flow.rho * model_.flow.U * model_.flow.U, model_.ref.Aref, model_.ref.lRef);
    // per region breakdown
    if (!results_.parts.empty()) {
        ImGui::Spacing();
        sectionHeader("FORCE BREAKDOWN BY PART");
        double q = 0.5 * model_.flow.rho * model_.flow.U * model_.flow.U * model_.ref.Aref;
        if (ImGui::BeginTable("parts", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("region");
            ImGui::TableSetupColumn("drag N");
            ImGui::TableSetupColumn("lift N");
            ImGui::TableSetupColumn("Cd share");
            ImGui::TableHeadersRow();
            for (auto& kv : results_.parts) {
                const Series& s = kv.second;
                if (s.rows.empty()) continue;
                int ix = s.col("total_x"), iz = s.col("total_z");
                if (ix < 0) { ix = 1; iz = 3; }
                double tEnd = s.rows.back()[0];
                double from = summary_.les ? model_.solver.avgStart : tEnd - 0.2 * (tEnd - s.rows.front()[0]);
                if (from >= tEnd) from = 0.5 * (s.rows.front()[0] + tEnd);   // a run shorter than the averaging start: its second half, as in KEY RESULTS
                double fx, fz, sd;
                seriesStats(s, ix, from, fx, sd);
                seriesStats(s, iz, from, fz, sd);
                ImGui::TableNextRow();
                std::string rn = kv.first;
                for (auto& p : model_.parts) if (util::startsWith(rn, p.name + "_")) rn = rn.substr(p.name.size() + 1);
                ImGui::TableNextColumn(); ImGui::TextUnformatted(rn.c_str());
                ImGui::TableNextColumn(); ImGui::Text("%.1f", fx);
                ImGui::TableNextColumn(); ImGui::Text("%+.1f", fz);
                ImGui::TableNextColumn(); ImGui::Text("%.4f", q > 0 ? fx / q : 0);
            }
            ImGui::EndTable();
        }
    }
}

void App::drawResultsPanel() {
    ImGui::Begin("RESULTS");
    float fs = ImGui::GetFontSize();
    if (results_.caseDir.empty()) {
        ImGui::TextDisabled("Results appear here during and after a run.");
        if (ImGui::Button("Open results of an earlier run...")) {
            std::string d = _folderDialog(hwnd_, L"Run folder (with postProcessing)");
            if (!d.empty()) openResultsDir(d);
        }
        ImGui::End();
        return;
    }
    keyResults();
    ImGui::Spacing();
    benchmarkCard();
    ImGui::Spacing();
    coefficientTable();
    ImGui::Spacing();
    sectionHeader("FIELDS");
    auto times = results_.surfaceTimes();
    if (times.empty()) ImGui::TextDisabled("Pressure, velocity and Q surfaces are written when the solver writes a time.");
    else {
        int ti = 0;
        for (size_t i = 0; i < times.size(); ++i) if (times[i] == results_.surfaceTime) ti = (int)i;
        ImGui::SetNextItemWidth(fs * 8);
        if (ImGui::BeginCombo("Time", results_.surfaceTime.empty() ? "-" : results_.surfaceTime.c_str())) {
            for (size_t i = 0; i < times.size(); ++i)
                if (ImGui::Selectable(times[i].c_str(), (int)i == ti)) pendingSurfaceTime_ = times[i];
            ImGui::EndCombo();
        }
        if (surfLoading_) { ImGui::SameLine(); ImGui::TextDisabled("loading..."); }
    }
    int cm = (int)cmap_;
    std::vector<const char*> maps;
    for (int k = 0; k < colorMapCount(); ++k) maps.push_back(colorMapName((ColorMap)k));
    ImGui::SetNextItemWidth(fs * 10);
    if (ImGui::Combo("Color map (all)", &cm, maps.data(), (int)maps.size())) { cmap_ = (ColorMap)cm; for (auto& s : surfViews_) s.cmap = cmap_; }
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Double-click a legend in the viewport to change that surface's color map, field and range.");
    ImGui::SetNextItemWidth(fs * 10);
    ImGui::SliderInt("Contour bands (0 = smooth)", &bands_, 0, 32);
    for (size_t i = 0; i < surfViews_.size(); ++i) {
        SurfaceView& v = surfViews_[i];
        const Surface* s = results_.surface(v.name);
        ImGui::PushID((int)i);
        ImGui::Checkbox("##vis", &v.visible);
        ImGui::SameLine();
        ImGui::TextUnformatted(v.label.c_str());
        if (!s) { ImGui::SameLine(); ImGui::TextDisabled("(not written yet)"); ImGui::PopID(); continue; }
        ImGui::Indent(fs * 1.6f);
        const char* fields[] = {"Cp", "|U|", "Ux", "p", "Q", "Wx"};
        int f = 0;
        for (int k = 0; k < 6; ++k) if (v.field == fields[k]) f = k;
        ImGui::SetNextItemWidth(fs * 5);
        if (ImGui::Combo("Field", &f, fields, 6)) { v.field = fields[f]; v.dirty = true; v.autoRange = true; }
        ImGui::SameLine();
        if (ImGui::Checkbox("Auto range", &v.autoRange)) v.dirty = true;
        if (!v.autoRange) {
            ImGui::SetNextItemWidth(fs * 10);
            float r[2] = {v.lo, v.hi};
            if (ImGui::DragFloat2("Range", r, std::max(1e-3f, std::fabs(v.hi - v.lo) * 0.005f))) { v.lo = r[0]; v.hi = r[1]; }
        } else ImGui::TextDisabled("range %.4g .. %.4g", v.lo, v.hi);
        if (v.name == "isoQ") ImGui::TextDisabled("Q = %.0f 1/s2 (set before the run: SOLVER)", model_.post.qIso);
        if (v.name.rfind("plane", 0) == 0) {
            int ax = v.name == "planeX" ? 0 : v.name == "planeY" ? 1 : 2;
            float pv = (float)planePos(ax);
            ImGui::SetNextItemWidth(fs * 7);
            if (ImGui::DragFloat("Position (m)", &pv, 0.005f, model_.domain.lo[ax], model_.domain.hi[ax], "%.3f")) planePos(ax) = pv;
            if (ImGui::IsItemDeactivatedAfterEdit()) movePlaneTo(v.name, planePos(ax));
            ImGui::SameLine();
            if (ImGui::SmallButton("Move in view")) { sel_ = {SelKind::Surface, (int)i, -1}; v.visible = true; }
            if (resampling_ && resampleName_ == v.name) { ImGui::SameLine(); ImGui::TextDisabled("cutting..."); }
        }
        ImGui::Unindent(fs * 1.6f);
        ImGui::PopID();
    }
    ImGui::Checkbox("Show geometry under Cp", &showGeometry_);
    ImGui::End();
}

// ================================================================ STATUS & COMMAND
void App::drawStatusPanel() {
    if (!showStatus_) return;
    float fs = ImGui::GetFontSize();
    ImVec2 vpEnd(vpOrigin_.x + vpSize_.x, vpOrigin_.y + vpSize_.y);
    ImVec2 size(std::min(fs * 30, vpSize_.x * 0.45f), fs * 11.5f);
    bool& placed = statusPlaced_;
    if (vpSize_.x > 0 && frameNo_ > 3 && !placed) {
        ImGui::SetNextWindowPos(ImVec2(vpEnd.x - size.x - fs * 0.6f, vpEnd.y - size.y - fs * 0.6f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(size, ImGuiCond_Always);
        placed = true;
    }
    ImGui::SetNextWindowBgAlpha(0.96f);
    ImGui::PushStyleColor(ImGuiCol_TitleBg, theme::kHeader);
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, theme::kHeader);
    if (ImGui::Begin("STATUS & COMMAND", &showStatus_, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing)) {
        bool running = pipeline_ && pipeline_->running();
        ImU32 dot = running ? theme::kAccent : (!lastError_.empty() ? theme::kBad : theme::kGood);
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + fs * 0.35f, p.y + fs * 0.55f), fs * 0.25f, dot);
        ImGui::Dummy(ImVec2(fs * 0.8f, fs));
        ImGui::SameLine();
        ImGui::TextUnformatted(running ? "Running" : (!lastError_.empty() ? "Error (see log)" : "Ready"));
        ImGui::Checkbox("errors only", &logErrorsOnly_);
        ImGui::SameLine();
        if (ImGui::SmallButton("Copy all")) {
            std::string t;
            for (auto& l : log_) t += l.time + "  " + l.text + "\n";
            ImGui::SetClipboardText(t.c_str());
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Clear")) { log_.clear(); lastError_.clear(); }
        ImGui::SameLine();
        if (ImGui::SmallButton("Solver output")) ImGui::OpenPopup("solverout");
        if (ImGui::BeginPopup("solverout")) {
            ImGui::PushFont(theme::fontMono);
            if (pipeline_) for (auto& l : pipeline_->tail(40)) ImGui::TextUnformatted(l.c_str());
            else ImGui::TextDisabled("no run");
            ImGui::PopFont();
            ImGui::EndPopup();
        }
        ImGui::BeginChild("##log", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()), ImGuiChildFlags_Borders);
        ImGui::PushFont(theme::fontMono);
        for (auto& l : log_) {
            if (logErrorsOnly_ && l.level < 2) continue;
            ImU32 c = l.level == 2 ? theme::kBad : l.level == 1 ? theme::kWarn : theme::kText;
            ImGui::PushStyleColor(ImGuiCol_Text, c);
            ImGui::TextWrapped("%s  %s", l.time.c_str(), l.text.c_str());
            ImGui::PopStyleColor();
        }
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 2) ImGui::SetScrollHereY(1.0f);
        ImGui::PopFont();
        ImGui::EndChild();
        // command line
        char buf[256];
        snprintf(buf, sizeof buf, "%s", cmdBuf_.c_str());
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputTextWithHint("##cmd", "command (help) . run . stop . fit . area . sample", buf, sizeof buf, ImGuiInputTextFlags_EnterReturnsTrue)) {
            execCommand(buf);
            cmdBuf_.clear();
            ImGui::SetKeyboardFocusHere(-1);
        } else cmdBuf_ = buf;
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
}

// ================================================================ dialogs
void App::drawStartWindow() {
    if (!showStart_ || showDiag_ || showControl_) return;
    float fs = ImGui::GetFontSize();
    ImGui::OpenPopup("4D CASE CFD##start");
    ImGui::SetNextWindowSize(ImVec2(fs * 40, 0), ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("4D CASE CFD##start", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoTitleBar)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetCursorScreenPos();
        drawIcon(dl, Icon::Logo, p, fs * 2.6f, theme::kIcon, theme::kIcon);
        ImGui::SetCursorScreenPos(ImVec2(p.x + fs * 3.4f, p.y));
        ImGui::BeginGroup();
        ImGui::PushFont(theme::fontBig);
        ImGui::TextUnformatted("4D CASE CFD");
        ImGui::PopFont();
        ImGui::TextDisabled("Virtual wind tunnel for cars and motorbikes. OpenFOAM inside. v%s", CFD_VERSION);
        ImGui::EndGroup();
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        auto card = [&](const char* id, Icon icon, const char* title, const char* text) {
            ImVec2 a = ImGui::GetCursorScreenPos();
            float w = ImGui::GetContentRegionAvail().x, h = fs * 3.9f;
            bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
            bool hov = ImGui::IsItemHovered();
            dl->AddRectFilled(a, ImVec2(a.x + w, a.y + h), hov ? theme::kActiveBg : theme::kHeader);
            if (hov) dl->AddRect(a, ImVec2(a.x + w, a.y + h), theme::kAccent);
            drawIcon(dl, icon, ImVec2(a.x + fs * 0.7f, a.y + fs * 0.8f), fs * 2.2f, theme::kIcon, theme::kIconLight);
            ImGui::PushFont(theme::fontBold);
            dl->AddText(ImVec2(a.x + fs * 3.6f, a.y + fs * 0.55f), theme::kText, title);
            ImGui::PopFont();
            dl->AddText(nullptr, 0, ImVec2(a.x + fs * 3.6f, a.y + fs * 1.75f), theme::kTextDim, text, nullptr, w - fs * 4.2f);
            ImGui::Dummy(ImVec2(1, fs * 0.3f));
            return clicked;
        };
        if (card("##bench", Icon::Bench, "Benchmark: LES_RL9-10_v100ms  (default, loaded)",
                 "The paper case: motorbike with wing kit, 100 m/s, Spalart-Allmaras then DDES. Compare Cd / Cl with Chien & Wang 2024.")) {
            if (!(model_.bench.active && model_.bench.id == BenchId::RL9_10)) loadSample(BenchId::RL9_10);
            showStart_ = false;
            ImGui::CloseCurrentPopup();
        }
        if (card("##benchT1", Icon::Bench, "Benchmark: OpenFOAM motorBike, simpleFoam (RANS)",
                 "The OpenFOAM tutorial, k-omega SST, 20 m/s, 350k cells, about 10 min on 4 cores. Published Cd ~0.41-0.42.")) {
            loadSample(BenchId::TutorialSimple);
            showStart_ = false;
            ImGui::CloseCurrentPopup();
        }
        if (card("##benchT2", Icon::Bench, "Benchmark: OpenFOAM motorBike, pisoFoam (LES)",
                 "The OpenFOAM tutorial, Spalart-Allmaras start then DDES, 20 m/s, 3.2M cells, 0.7 s (many hours).")) {
            loadSample(BenchId::TutorialLes);
            showStart_ = false;
            ImGui::CloseCurrentPopup();
        }
        if (card("##new", Icon::Wind, "New wind tunnel case",
                 "Paper wind tunnel (35 x 10 x 15 m, fixed inlet, 1 atm outlet). Import your car or motorbike (STL / OBJ); it lands in the refinement zone.")) {
            newCase();
            showStart_ = false;
            ImGui::CloseCurrentPopup();
            importGeometryDialog();
        }
        if (card("##open", Icon::OpenCase, "Open a case or results", "A saved .cfdcase, an OpenFOAM case folder, or the folder of an earlier run.")) {
            showStart_ = false;
            ImGui::CloseCurrentPopup();
            std::string p = _openCaseDialog(hwnd_);
            if (!p.empty()) openCaseFile(p);
        }
        ImGui::Spacing();
        ImU32 ec = !engine_.ok() ? theme::kBad : engine_.canParallel() ? theme::kGood : theme::kWarn;
        ImGui::PushStyleColor(ImGuiCol_Text, ec);
        ImGui::TextWrapped("%s", engine_.status.c_str());
        ImGui::PopStyleColor();
        ImGui::Checkbox("Show at start", &settings_.showStart);
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - fs * 5);
        if (ImGui::Button("Close", ImVec2(fs * 5.5f, 0))) { showStart_ = false; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}

void App::drawImportDialog() {
    if (!showImport_) return;
    float fs = ImGui::GetFontSize();
    ImGui::OpenPopup("IMPORT VEHICLE");
    ImGui::SetNextWindowSize(ImVec2(fs * 30, 0), ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("IMPORT VEHICLE", nullptr, ImGuiWindowFlags_NoResize)) {
        ImGui::TextWrapped("%s", importPath_.c_str());
        const char* units[] = {"metres", "millimetres", "centimetres", "inches"};
        ImGui::Combo("File units", &importUnits_, units, 4);
        ImGui::TextDisabled("Z is up and the vehicle faces -X (air flows along +X).");
        ImGui::TextDisabled("It is placed on the ground at x = 0 in the refinement zone;");
        ImGui::TextDisabled("rotate it afterwards with R or the Rotation fields.");
        if (ImGui::Button("Import", ImVec2(fs * 7, 0))) {
            float sc[] = {1, 0.001f, 0.01f, 0.0254f};
            showImport_ = false;
            ImGui::CloseCurrentPopup();
            if (model_.bench.active) { newCase(); }
            importGeometry(importPath_, sc[importUnits_]);
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(fs * 7, 0))) { showImport_ = false; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}

void App::drawOpenFault() {
    if (openFault_.empty() || askQuit_ || showControl_) return;
    ImGui::OpenPopup("CASE NOT OPENED");
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("CASE NOT OPENED", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        float fs = ImGui::GetFontSize();
        ImGui::PushTextWrapPos(fs * 40); ImGui::TextUnformatted(openFault_.c_str()); ImGui::PopTextWrapPos();
        ImGui::Spacing();
        if (ImGui::Button("OK", ImVec2(fs * 7, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) { openFault_.clear(); ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}

void App::drawQuitDialog() {
    if (!askQuit_) return;
    bool running = pipeline_ && pipeline_->running();
    if (!running && !model_.dirty) { quit_ = true; askQuit_ = false; return; }
    ImGui::OpenPopup("EXIT");
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("EXIT", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (running) ImGui::TextUnformatted("A simulation is running. Exiting stops it (Resume can continue later).");
        if (model_.dirty) ImGui::TextUnformatted("The case has unsaved changes.");
        if (model_.dirty && ImGui::Button("Save and exit")) { if (saveCase(false)) { quit_ = true; askQuit_ = false; ImGui::CloseCurrentPopup(); } }
        if (model_.dirty) ImGui::SameLine();
        if (ImGui::Button("Exit")) { quit_ = true; askQuit_ = false; ImGui::CloseCurrentPopup(); }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) { askQuit_ = false; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}

// What a command takes: #lo:hi a number, %lo:hi a whole number, a|b one of these words, @ a result surface, * anything, a leading ? = may be left out.
// Returns "" when the words fit, else what is wrong. Without this "u abc" would set the wind speed to 0.
static std::string commandFault(const std::vector<std::string>& w) {
    static const std::map<std::string, const char*> takes = {
        {"u", "#0.01:1000"}, {"aref", "#0.000001:100000"}, {"iters", "%1:1000000"}, {"cores", "%1:4096"}, {"les", "on|off"}, {"levels", "%0:15 %0:15"}, {"boxlevel", "%0:15"},
        {"ws", "setup|mesh|solve|results"}, {"lesdt", "#0.000000001:1"}, {"lesend", "#0.000001:1000"}, {"avgstart", "#0:1000"}, {"frames", "%1:100000"}, {"qiso", "#0.000001:1000000000000"},
        {"lesmodel", "smagorinsky|wale|ddes"}, {"bench", "%1:3"}, {"zoom", "#0.1:100"}, {"cut", "x|y|z #-10000:10000"}, {"device", "cpu|gpu"}, {"fov", "#5:90"}, {"crease", "#0:180"},
        {"grid", "on|off"}, {"handle", "on|off"}, {"film", "on|off"}, {"instant", "on|off"}, {"mesh", "on|off"}, {"status", "on|off"}, {"theme", "dark|light"}, {"display", "smooth|mesh|wire|wireframe|domain"},
        {"streamwidth", "#0.1:50"}, {"streammode", "line|arrow"}, {"streamfocus", "#-10000:10000 #-10000:10000 #-10000:10000"}, {"sweepat", "%0:1000000"},
        {"sweep", "#-10000:10000 #-10000:10000 #-10000:10000 #-10000:10000 #-10000:10000 %1:2000 %1:100000"},
        {"camera", "#-100000:100000 #-100000:100000 #0.0001:1000000 #-100000:100000 #-100000:100000 #-100000:100000 ?0|1"},
        {"surfacecolor", "#0:1 #0:1 #0:1"}, {"linecolor", "#0:1 #0:1 #0:1 ?#0:1"}, {"replay", "%0:100000000"}, {"show", "@ on|off"}, {"field", "@ *"}, {"cmap", "@ %0:1000"}, {"opacity", "@ #0:1"}, {"range", "@ * *"}};
    auto it = takes.find(w[0]);
    if (it == takes.end()) return "";
    const auto spec = util::split(it->second, ' ');
    size_t need = 0; for (auto& s : spec) need += s[0] != '?';
    std::string form = w[0]; for (auto& s : spec) { const std::string b = s[0] == '?' ? s.substr(1) : s; form += b[0] == '#' ? " <number>" : b[0] == '%' ? " <whole number>" : b == "@" ? " <surface>" : b == "*" ? " <value>" : " " + b; if (s[0] == '?') form += " (optional)"; }
    if (w.size() - 1 < need || w.size() - 1 > spec.size()) return "Not done. Write: " + form;
    auto number = [](const std::string& t, double& v) { char* e = nullptr; v = strtod(t.c_str(), &e); return e != t.c_str() && !*e && std::isfinite(v); };
    for (size_t i = 0; i + 1 < w.size(); ++i) {
        const std::string s = spec[i][0] == '?' ? spec[i].substr(1) : spec[i], &t = w[i + 1];
        if (s == "*") continue;
        if (s == "@") { if (t != "vehicle" && t != "planeX" && t != "planeY" && t != "planeZ" && t != "isoQ") return "Not done: no surface '" + t + "'. There are vehicle, planeX, planeY, planeZ, isoQ."; continue; }
        if (s[0] == '#' || s[0] == '%') {
            const size_t k = s.find(':'); const double lo = atof(s.substr(1, k - 1).c_str()), hi = atof(s.substr(k + 1).c_str()); double v = 0;
            if (!number(t, v) || (s[0] == '%' && v != std::floor(v)) || v < lo || v > hi) return "Not done: '" + t + "' is not " + (s[0] == '%' ? "a whole number" : "a number") + " from " + s.substr(1, k - 1) + " to " + s.substr(k + 1) + ". Write: " + form;
            continue;
        }
        const auto one = util::split(s, '|');
        if (std::find(one.begin(), one.end(), t) == one.end()) return "Not done: '" + t + "' is not one of " + s + ". Write: " + form;
    }
    double a = 0, b = 0;
    if (w[0] == "levels" && atoi(w[1].c_str()) > atoi(w[2].c_str())) return "Not done: the first level must not be higher than the second.";
    if (w[0] == "range" && w[2] != "auto" && (!number(w[2], a) || !number(w[3], b) || a >= b)) return "Not done: write range <surface> <low> <high>, or range <surface> auto 0.";
    return "";
}

void App::execCommand(const std::string& line) {
    std::string c = util::trim(line);
    log("> " + c);
    std::vector<std::string> w;
    for (auto& t : util::split(c, ' ')) if (!t.empty()) w.push_back(t);      // two spaces are one
    commandFault_.clear();
    if (w.empty()) return;
    if (const std::string f = commandFault(w); !f.empty()) { commandFault_ = f; log(f, 1); return; }
    if (c == "help") log("Commands: run, stop, resume, fit, area, sample, new, import, u <m/s>, aref <m2>, quick, paper, les on|off, iters <n>, cores <n>, levels <min> <max>, boxlevel <n>, folder, paraview, ws setup|mesh|solve|results, stream, sweep x z0 z1 y0 y1 count n, sweepat k, streamrange lo hi, camera yaw pitch dist tx ty tz [ortho], film on|off, diagclose, startclose, uiscale s, theme dark|light, settings [page|off], undo, redo, panel results|setup|mesh, display smooth|mesh|wire|domain, mesh on|off, surfacecolor r g b, linecolor r g b [a], colors default, background default | r g b | #rrggbb [#rrggbb], palette, results <dir>, lesmodel smagorinsky|wale|ddes, lesdt s, lesend s, frames n, qiso q, lesrun [new case dir], casedir <dir>, instant on|off, handle on|off, fov deg, grid on|off, crease deg, about [off], field <surface> Cp||U||Ux|p|Q|Wx, cmap <surface> n, range <surface> lo hi|auto 0, opacity <surface> a, time t");
    else if (c == "run") { preflightInteractive_ = false; runCase(0); preflightInteractive_ = true; }
    else if (c == "stop") stopRun();
    else if (c == "resume") resumeRun();
    else if (c == "fit") fitView();
    else if (c == "area") computeFrontalArea();
    else if (c == "sample") loadSample(BenchId::RL9_10);
    else if (w.size() == 2 && w[0] == "bench") loadSample((BenchId)std::max(1, std::min(3, atoi(w[1].c_str()))));
    else if (c == "new") newCase();
    else if (c == "undo" || c == "redo") undoStep(c == "redo");
    else if (c == "import") importGeometryDialog();
    else if (c == "quick") { model_.applyTier(Tier::Quick); markDirty(); }
    else if (c == "paper") { model_.applyTier(Tier::Paper); markDirty(); }
    else if (c == "folder") openFolder(runDir_);
    else if (c == "paraview") openInParaView();
    else if (w.size() >= 2 && w[0] == "importfile") { std::string p = c.substr(11); float sc = 1; size_t k = p.rfind(' '); if (k != std::string::npos && atof(p.c_str() + k + 1) > 0) { sc = (float)atof(p.c_str() + k + 1); p = p.substr(0, k); } importGeometry(util::trim(p), sc); }
    else if (w.size() == 2 && w[0] == "mesh") { showMeshSlice_ = w[1] == "on"; setGeoDisplay(showMeshSlice_ ? GeoDisplay::Mesh : GeoDisplay::Smooth); }
    else if (w.size() == 4 && w[0] == "surfacecolor") {   // surfacecolor r g b (0..1)
        for (int k = 0; k < 3; ++k) settings_.geoSurface[k] = std::max(0.f, std::min(1.f, (float)atof(w[1 + k].c_str())));
        settings_.geoSurfaceSet = true; if (shotPath.empty() && !offscreen) settings_.save();   // a screenshot or film copy keeps them to itself
    }
    else if ((w.size() == 4 || w.size() == 5) && w[0] == "linecolor") {   // linecolor r g b [a] (0..1)
        for (int k = 0; k < 3; ++k) settings_.geoLine[k] = std::max(0.f, std::min(1.f, (float)atof(w[1 + k].c_str())));
        if (w.size() == 5) settings_.geoLine[3] = std::max(0.f, std::min(1.f, (float)atof(w[4].c_str())));
        settings_.geoLineSet = true; if (shotPath.empty() && !offscreen) settings_.save();   // a screenshot or film copy keeps them to itself
    }
    else if (c == "palette") paletteReq_ = 30;
    else if (backgroundCommand(w)) {}
    else if (c == "colors default" || c == "colours default") {
        Settings d;
        for (int k = 0; k < 3; ++k) settings_.geoSurface[k] = d.geoSurface[k];
        for (int k = 0; k < 4; ++k) settings_.geoLine[k] = d.geoLine[k];
        settings_.geoSurfaceSet = settings_.geoLineSet = false; if (shotPath.empty() && !offscreen) settings_.save();   // a screenshot or film copy keeps them to itself
    }
    else if (w.size() == 2 && w[0] == "display" && (w[1] == "smooth" || w[1] == "mesh" || w[1] == "wire" || w[1] == "wireframe" || w[1] == "domain"))
        setGeoDisplay(w[1] == "smooth" ? GeoDisplay::Smooth : w[1] == "mesh" ? GeoDisplay::Mesh : w[1] == "domain" ? GeoDisplay::Domain : GeoDisplay::Wire);
    else if (w.size() == 2 && w[0] == "zoom") { zoomAfterFit_ = std::max(0.1f, (float)atof(w[1].c_str())); if (vpSize_.x > 0) { fitView(); cam_.distance /= zoomAfterFit_; } }
    else if (w.size() == 3 && w[0] == "cut" && (w[1] == "x" || w[1] == "y" || w[1] == "z")) {
        int ax = w[1][0] - 'x';
        const char* nm[] = {"planeX", "planeY", "planeZ"};
        for (auto& v : surfViews_) if (v.name == nm[ax]) v.visible = true;
        movePlaneTo(nm[ax], atof(w[2].c_str()));
    }
    else if (w.size() == 2 && w[0] == "preset") { presetView_ = atoi(w[1].c_str()); if (presetView_ >= 0 && presetView_ < (int)surfViews_.size()) presetPick_ = (int)surfViews_[presetView_].cmap; }
    else if (w.size() >= 2 && w[0] == "panel") {   // panel results|setup|mesh|<window name>: bring a docked panel to the front
        std::string n = c.substr(6);
        focusPanel_ = n == "results" ? "RESULTS" : n == "setup" ? "CASE SETUP" : n == "mesh" ? "MESH QUALITY" : n;
        focusFrames_ = 3;
        const std::pair<const char*, bool*> closed[] = {{"RESIDUALS", &showResiduals_}, {"FORCE COEFFICIENTS", &showCoeffs_}, {"OPENFOAM LOG", &showLog_},
            {"RUN PROCESS", &showRun_}, {"TIME STEPS", &showTime_}, {"MESH QUALITY", &showMeshPanel_}, {"STATUS & COMMAND", &showStatus_},
            {"MCP", &showMcp_}, {"STREAMLINES", &showStream_}, {"PARALLEL COMPUTING", &showParallel_}};
        bool known = focusPanel_ == "RESULTS" || focusPanel_ == "CASE SETUP" || util::lower(focusPanel_) == "results" || util::lower(focusPanel_) == "case setup";
        if (known) focusPanel_ = util::lower(focusPanel_) == "results" ? "RESULTS" : "CASE SETUP";
        if (util::lower(focusPanel_) == "browser") { focusPanel_ = "BROWSER"; known = true; }
        for (auto& p : closed) if (util::lower(focusPanel_) == util::lower(p.first)) { focusPanel_ = p.first; *p.second = true; known = true; }   // "film on" or the person closed it
        if (!known) { commandFault_ = "Not done: no panel '" + n + "'. There are results, setup, BROWSER"; for (auto& p : closed) commandFault_ += std::string(", ") + p.first; log(commandFault_, 1); focusPanel_.clear(); focusFrames_ = 0; }
    }
    else if (c == "diag") { showDiag_ = true; diagRanAt_ = 0; }
    else if (c == "parallel") { showParallel_ = true; }
    else if (c == "stream") {   // open STREAMLINES and trace the default seeds
        showStream_ = true;
        if (!streamInit_) defaultStreamSeeds();
        streamTime_ = nearestFieldTime(results_.surfaceTime);
        streamAppliedFunc_ = streamFunc();
        streamShown_.clear();
        streamFailKey_.clear();
        finishStream();
    }
    else if (c == "play") { playing_ = true; lastFrameTime_ = 0; }
    else if (c == "runchoice") requestRun();
    else if (c == "mcp") { showMcp_ = true; mcpFocus_ = true; }
    else if (c == "runui") runCase(0);   // as the Run button (pre-run dialog when the PC is busy)
    else if (w.size() == 2 && w[0] == "device") { model_.solver.device = w[1] == "gpu" ? 1 : 0; markDirty(); }
    else if (w.size() == 3 && w[0] == "show") { for (auto& v : surfViews_) if (v.name == w[1]) v.visible = w[2] == "on"; }
    else if (w.size() == 3 && w[0] == "streamrange") {   // fixed colour range for streamlines (lo hi); "streamrange auto 0" goes back to auto
        if (w[1] == "auto") streamAuto_ = true; else { streamLo_ = (float)atof(w[1].c_str()); streamHi_ = (float)atof(w[2].c_str()); streamAuto_ = false; }
        streamShown_.clear(); finishStream();
    }
    else if (w.size() == 2 && w[0] == "streamwidth") { streamWidth_ = (float)atof(w[1].c_str()); }
    else if (w.size() == 2 && w[0] == "streammode") { streamMode_ = w[1] == "arrow" ? 1 : 0; }
    else if (w.size() == 4 && w[0] == "streamfocus") {   // focus the stream on a point (x y z): point cloud upstream of it
        if (!streamInit_) defaultStreamSeeds();
        Box3 g = model_.geometryBounds();
        streamFocus_ = V3((float)atof(w[1].c_str()), (float)atof(w[2].c_str()), (float)atof(w[3].c_str()));
        streamHasFocus_ = true;
        streamC_ = V3(g.lo.x - std::max(0.15f, g.size().x * 0.1f), streamFocus_.y, streamFocus_.z);
        streamSeedType_ = 2;
    }
    else if (w.size() == 2 && w[0] == "time") { pendingSurfaceTime_ = w[1]; }
    else if (w.size() == 8 && w[0] == "sweep") {   // sweep x z0 z1 y0 y1 count n: trace a rake at every step in one job
        sweep_.on = true; sweep_.x = (float)atof(w[1].c_str()); sweep_.z0 = (float)atof(w[2].c_str()); sweep_.z1 = (float)atof(w[3].c_str());
        sweep_.y0 = (float)atof(w[4].c_str()); sweep_.y1 = (float)atof(w[5].c_str());
        sweep_.count = std::max(1, atoi(w[6].c_str())); sweep_.n = std::max(1, atoi(w[7].c_str()));
        if (streamTime_.empty()) streamTime_ = nearestFieldTime(results_.surfaceTime);
        computeStreamSweep(streamTime_);
    }
    else if (w.size() == 2 && w[0] == "sweepat") { showSweepStep(atoi(w[1].c_str())); }
    else if ((w.size() == 7 || w.size() == 8) && w[0] == "camera") {   // camera yaw pitch distance tx ty tz [ortho 0|1]
        cam_.yaw = (float)atof(w[1].c_str()); cam_.pitch = (float)atof(w[2].c_str()); cam_.distance = (float)atof(w[3].c_str());
        cam_.target = V3((float)atof(w[4].c_str()), (float)atof(w[5].c_str()), (float)atof(w[6].c_str()));
        if (w.size() == 8) cam_.ortho = w[7] != "0";
        cameraSet_ = true;   // a start-up --cmd camera is kept: the first viewport frame does not fit over it
    }
    else if (c == "diagclose") { showDiag_ = false; }
    else if (c == "startclose") { showStart_ = false; openFault_.clear(); }
    else if (w.size() == 2 && w[0] == "status") { showStatus_ = w[1] != "off"; }   // the STATUS & COMMAND box
    else if (w.size() == 2 && w[0] == "uiscale") {   // uiscale 1.5: at once, kept in the settings
        float v = (float)atof(w[1].c_str());
        if (v < 1 || v > 3) { log("uiscale needs a value from 1 to 3 (1.5 = 150 %)", 2); return; }
        c4dui::look().uiScale = c4dui::snapScale(v);
        c4dui::touch();
        log(fmt("UI scale %d %%", (int)(c4dui::look().uiScale * 100 + 0.5f)));
    }
    else if (w.size() >= 2 && w[0] == "ui" && uiCommand(w)) {}
    else if (w.size() == 3 && w[0] == "preset") { if (w[1] == "export") exportPreset(w[2]); else importPreset(w[2]); }
    else if (w.size() == 2 && w[0] == "theme") {   // theme dark|light
        c4dui::look().theme = w[1] == "light" ? "light" : "dark";
        c4dui::touch();
    }
    else if (w.size() >= 1 && w[0] == "settings") {   // settings [page|off]
        showSettings_ = w.size() < 2 || w[1] != "off";
        for (auto& p : settingsUi_.pages) if (w.size() > 1 && util::lower(p.name) == util::lower(w[1])) settingsUi_.page = p.name;
    }
    else if (w.size() == 2 && w[0] == "handle") { planeHandle_ = w[1] != "off"; }
    else if (w.size() == 2 && w[0] == "fov") { cam_.fovy = std::max(5.f, std::min(90.f, (float)atof(w[1].c_str()))); }   // perspective view angle
    else if (w.size() == 2 && w[0] == "grid") { showGrid_ = w[1] != "off"; }
    else if (c == "control" || c == "controlclose") { showControl_ = c == "control"; }   // the start choice
    else if (w.size() >= 1 && w[0] == "about") { showAbout_ = w.size() < 2 || w[1] != "off"; }   // the About window
    else if (w.size() == 2 && w[0] == "crease") {   // sharp-edge angle of the smooth shading (deg; 0 = smooth across every edge)
        renderer_.setCrease(std::max(0.f, std::min(180.f, (float)atof(w[1].c_str()))));
        geomDirty_ = true;
        for (auto& v : surfViews_) v.dirty = true;
    }
    else if (w.size() == 2 && w[0] == "film") {   // film on|off: a clean frame for screen films (no tunnel, labels, docked panels)
        bool on = w[1] == "on";
        if (on && !film_.on) film_ = {true, {}, true, showTunnel_, showBC_, showBoxes_, showGrid_, showLabels_, showAxes_, showStatus_, showRun_, showCoeffs_, showTime_, showLog_, showResiduals_, showMcp_, showStream_};
        if (on) { showTunnel_ = showBC_ = showBoxes_ = showGrid_ = showLabels_ = showAxes_ = false;
                  showStatus_ = showRun_ = showCoeffs_ = showTime_ = showLog_ = showResiduals_ = showMcp_ = showDiag_ = showStart_ = false;
                  film_.views.clear(); for (auto& v : surfViews_) { film_.views.push_back(v.visible); if (v.name != "vehicle") v.visible = false; }
                  film_.cp = showCpOnVehicle_; showCpOnVehicle_ = false; presetView_ = -1; }
        else if (film_.on) { showTunnel_ = film_.tunnel; showBC_ = film_.bc; showBoxes_ = film_.boxes; showGrid_ = film_.grid; showLabels_ = film_.labels; showAxes_ = film_.axes;
                  showStatus_ = film_.status; showRun_ = film_.run; showCoeffs_ = film_.coeffs; showTime_ = film_.time; showLog_ = film_.logp; showResiduals_ = film_.resid; showMcp_ = film_.mcp; showStream_ = film_.stream; film_.on = false;
                  for (size_t i = 0; i < surfViews_.size() && i < film_.views.size(); ++i) surfViews_[i].visible = film_.views[i]; showCpOnVehicle_ = film_.cp; }
    }
    else if (w.size() == 2 && w[0] == "replay") {   // replay N: the run panels as they stood at iteration N (0 = off)
        replayIter_ = std::max(0, atoi(w[1].c_str()));
        if (replayIter_ > 0 && replayDir_ != runDir_) loadReplay();
        if (replayIter_ == 0) { replayShown_ = -1; logLines_.clear(); }
    }
    else if (w.size() == 2 && w[0] == "lesend") { model_.solver.endTime = atof(w[1].c_str()); markDirty(); }
    // 0.5.17: LES from an earlier RANS run, and the LES result views (Q iso-surface, vorticity, instantaneous fields)
    else if (w.size() == 2 && w[0] == "lesdt") { model_.solver.dt = atof(w[1].c_str()); markDirty(); }
    else if (w.size() == 2 && w[0] == "lesmodel") { model_.solver.les = w[1] == "wale" ? LesModel::WALE : w[1] == "ddes" ? LesModel::SpalartAllmarasDDES : LesModel::Smagorinsky; markDirty(); }
    else if (w.size() == 2 && w[0] == "frames") { model_.post.frames = std::max(1, atoi(w[1].c_str())); markDirty(); }
    else if (w.size() == 2 && w[0] == "qiso") { model_.post.qIso = atof(w[1].c_str()); markDirty(); }
    else if (w.size() == 2 && w[0] == "avgstart") { model_.solver.avgStart = atof(w[1].c_str()); markDirty(); }
    else if (c == "lesrun") runLesFromResults();
    else if (w.size() >= 2 && w[0] == "lesrun") { model_.solver.runLes = true; if (cloneRunForLes(util::trim(c.substr(7)))) runLesFromResults(); }
    else if (w.size() >= 2 && w[0] == "casedir") { nextCaseDir_ = util::trim(c.substr(8)); log("The next new run is written to " + nextCaseDir_); }
    else if (w.size() >= 2 && w[0] == "results") openResultsDir(util::trim(c.substr(8)));
    else if (w.size() == 2 && w[0] == "instant") { instant_ = w[1] == "on"; for (auto& v : surfViews_) v.dirty = true; }
    else if (w.size() == 3 && w[0] == "field") { for (auto& v : surfViews_) if (v.name == w[1]) { v.field = w[2]; v.autoRange = true; v.dirty = true; } }
    else if (w.size() == 3 && w[0] == "cmap") {   // cmap <surface> <index>: that surface's colour map
        for (auto& v : surfViews_) if (v.name == w[1]) { v.cmap = (ColorMap)std::max(0, std::min(colorMapCount() - 1, atoi(w[2].c_str()))); v.dirty = true; } }
    else if (w.size() == 3 && w[0] == "opacity") {   // opacity <surface> a (0..1): a see-through result surface (0.6.2)
        for (auto& v : surfViews_) if (v.name == w[1]) v.opacity = std::max(0.05f, std::min(1.f, (float)atof(w[2].c_str()))); }
    else if (w.size() == 4 && w[0] == "range") {   // range <surface> lo hi | range <surface> auto 0
        for (auto& v : surfViews_) if (v.name == w[1]) { if (w[2] == "auto") v.autoRange = true; else { v.autoRange = false; v.lo = (float)atof(w[2].c_str()); v.hi = (float)atof(w[3].c_str()); } v.dirty = true; } }
    else if (c == "diagopen") { diagOpenGuide_ = true; }
    else if (c == "props mesh") { sel_ = {SelKind::Solver, 1, -1}; ImGui::SetWindowFocus("CASE SETUP"); }
    else if (w.size() == 2 && w[0] == "ws") ws_ = w[1] == "mesh" ? Workspace::Mesh : w[1] == "solve" ? Workspace::Solve : w[1] == "results" ? Workspace::Results : Workspace::Setup;
    else if (w.size() == 2 && w[0] == "u") { model_.flow.U = atof(w[1].c_str()); markDirty(); }
    else if (w.size() == 2 && w[0] == "aref") { model_.ref.Aref = atof(w[1].c_str()); model_.ref.autoArea = false; markDirty(); }
    else if (w.size() == 2 && w[0] == "iters") { model_.solver.steadyIters = atoi(w[1].c_str()); markDirty(); }
    else if (w.size() == 2 && w[0] == "cores") { model_.solver.nProcs = atoi(w[1].c_str()); markDirty(); }
    else if (w.size() == 2 && w[0] == "les") { model_.solver.runLes = w[1] == "on"; markDirty(); }
    else if (w.size() == 3 && w[0] == "levels") { for (auto& p : model_.parts) { p.levelMin = atoi(w[1].c_str()); p.levelMax = atoi(w[2].c_str()); } if (model_.sourceCase.empty() || model_.tier != Tier::Original) model_.tier = Tier::Custom; markDirty(); }
    else if (w.size() == 2 && w[0] == "boxlevel") { for (auto& b : model_.boxes) b.level = atoi(w[1].c_str()); if (model_.sourceCase.empty() || model_.tier != Tier::Original) model_.tier = Tier::Custom; markDirty(); }
    else { commandFault_ = "Unknown command. Type help."; log(commandFault_, 1); }
}
// ================================================================ OPENFOAM LOG: the solver output, line by line
void App::drawLogPanel() {
    if (!showLog_) return;
    ImGui::Begin("OPENFOAM LOG", &showLog_);
    float fs = ImGui::GetFontSize();
    // pull new lines from the running pipeline
    if (pipeline_.get() != logPipe_) { logPipe_ = pipeline_.get(); logLines_.clear(); logCursor_ = 0; }
    if (replayIter_ > 0 && !replayEnd_.empty()) {   // replay N: the solver log up to the end of iteration N
        int k = std::min(replayIter_, (int)replayEnd_.size() - 1);
        if (k != replayShown_) { logLines_.assign(replayLines_.begin(), replayLines_.begin() + replayEnd_[k]); replayShown_ = k; }
    } else if (pipeline_ && logStep_ < 0) {
        std::vector<std::string> add;
        if (!pipeline_->linesSince(logCursor_, add)) logLines_.push_back("... (older lines are in the log files)");
        for (auto& l : add) logLines_.push_back(std::move(l));
        if (logLines_.size() > 60000) logLines_.erase(logLines_.begin(), logLines_.begin() + 10000);
    }
    // toolbar: live / a finished step's log file, filter, follow
    std::vector<Step> steps = pipeline_ ? pipeline_->steps() : std::vector<Step>();
    ImGui::SetNextItemWidth(fs * 16);
    std::string cur = logStep_ < 0 ? "Live output (all steps)" : (logStep_ < (int)steps.size() ? steps[logStep_].title : "?");
    if (ImGui::BeginCombo("##logsrc", cur.c_str())) {
        if (ImGui::Selectable("Live output (all steps)", logStep_ < 0)) { logStep_ = -1; logLines_.clear(); logCursor_ = 0; }
        for (size_t i = 0; i < steps.size(); ++i) {
            if (steps[i].logFile.empty() || !util::fileExists(steps[i].logFile)) continue;
            if (ImGui::Selectable(fmt("%d  %s", (int)i + 1, steps[i].title.c_str()).c_str(), logStep_ == (int)i)) {
                logStep_ = (int)i;
                logLines_ = util::split(util::readText(steps[i].logFile), '\n');
                for (auto& l : logLines_) if (!l.empty() && l.back() == '\r') l.pop_back();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    char fb[128];
    snprintf(fb, sizeof fb, "%s", logFilter_.c_str());
    ImGui::SetNextItemWidth(fs * 10);
    if (ImGui::InputTextWithHint("##logfilter", "filter (e.g. Courant, p)", fb, sizeof fb)) logFilter_ = fb;
    ImGui::SameLine();
    ImGui::Checkbox("Follow", &logFollow_);
    ImGui::SameLine();
    if (ImGui::SmallButton("Copy")) {
        std::string t;
        for (auto& l : logLines_) { t += l; t += "\n"; }
        ImGui::SetClipboardText(t.c_str());
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Logs folder") && !runDir_.empty()) openFolder(util::join(runDir_, "logs"));
    ImGui::SameLine();
    ImGui::TextDisabled("%zu lines", logLines_.size());
    // body
    ImGui::BeginChild("##loglines", ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::PushFont(theme::fontMono);
    if (logLines_.empty()) ImGui::TextDisabled(pipeline_ ? "waiting for OpenFOAM output..." : "Run a case: every line OpenFOAM prints appears here.");
    std::vector<int> idx;
    const bool filtered = !logFilter_.empty();
    if (filtered) {
        std::string f = util::lower(logFilter_);
        for (size_t i = 0; i < logLines_.size(); ++i)
            if (util::lower(logLines_[i]).find(f) != std::string::npos) idx.push_back((int)i);
    }
    int n = filtered ? (int)idx.size() : (int)logLines_.size();
    ImGuiListClipper clip;
    clip.Begin(n);
    while (clip.Step())
        for (int k = clip.DisplayStart; k < clip.DisplayEnd; ++k) {
            const std::string& l = logLines_[filtered ? idx[k] : k];
            ImU32 col = theme::kText;
            if (l.find("FATAL") != std::string::npos || l.find("rror") != std::string::npos) col = theme::kBad;
            else if (l.find("Warning") != std::string::npos || l.find("WARN") != std::string::npos) col = theme::kWarn;
            else if (util::startsWith(l, "Time = ") || util::startsWith(l, "$ ")) col = theme::kIcon;
            else if (l.find("Solving for") != std::string::npos) col = theme::kTextDim;
            ImGui::PushStyleColor(ImGuiCol_Text, col);
            ImGui::TextUnformatted(l.c_str());
            ImGui::PopStyleColor();
        }
    if (ImGui::IsWindowHovered() && ImGui::GetIO().MouseWheel > 0) logFollow_ = false;   // scrolling up pauses following
    if (logFollow_ && logStep_ < 0) ImGui::SetScrollHereY(1.0f);
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::End();
}

// ================================================================ RESIDUALS: x-y plot of the initial residuals
void App::drawResidualPanel() {
    if (!showResiduals_) return;
    ImGui::Begin("RESIDUALS", &showResiduals_);
    float fs = ImGui::GetFontSize();
    const bool replay = replayIter_ > 0 && !replayRes_.time.empty();
    if (!pipeline_ && !replay) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
        ImGui::TextWrapped("Initial residual of every field per iteration (log scale) appears here during simpleFoam / pisoFoam.");
        ImGui::PopStyleColor();
        ImGui::End();
        return;
    }
    Residuals r;
    int cur = -1;
    std::vector<Step> steps;
    std::string solver = "solver";
    if (replay) {                                  // a finished run, as it stood at iteration replayIter_
        size_t n = 0;
        while (n < replayRes_.time.size() && replayRes_.time[n] <= replayIter_ + 1e-3f) ++n;
        r.time.assign(replayRes_.time.begin(), replayRes_.time.begin() + n);
        for (auto& kv : replayRes_.series) r.series[kv.first].assign(kv.second.begin(), kv.second.begin() + std::min(n, kv.second.size()));
        r.simTime = n ? r.time.back() : 0;
        solver = "simpleFoam";
    } else {
        r = pipeline_->residuals();
        cur = pipeline_->currentStep();
        steps = pipeline_->steps();
        for (auto& s : steps) if ((s.id == "simple" || s.id == "piso") && s.state != StepState::Pending) solver = s.app;
    }
    ImGui::Text("%s", solver.c_str());
    ImGui::SameLine();
    bool les = solver == "pisoFoam";
    ImGui::TextDisabled("x: %s   y: initial residual (log)", les ? "time [s]" : "iteration");
    if (!r.time.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("  latest %s %.6g", les ? "t" : "iter", r.simTime);
        for (auto& kv : r.series)
            if (!kv.second.empty()) { ImGui::SameLine(); ImGui::TextDisabled(" %s %.2e", kv.first.c_str(), kv.second.back()); }
    }
    if (les) { ImGui::SameLine(); ImGui::TextDisabled("  Courant max %.2f", r.courantMax); }
    if (r.time.empty() && cur >= 0 && cur < (int)steps.size()) {
        ImGui::TextDisabled("Now: %s. The plot starts when the solver runs; see OPENFOAM LOG for the live output.", steps[cur].title.c_str());
    }
    std::vector<std::pair<std::string, std::vector<float>>> rs;
    for (auto& kv : r.series) rs.push_back(kv);
    float ph = std::max(fs * 6, ImGui::GetContentRegionAvail().y - fs * 0.3f);
    plotSeries("residualsPanel", rs, r.time, true, ph,
               {IM_COL32(255, 122, 24, 255), IM_COL32(80, 160, 255, 255), IM_COL32(110, 210, 110, 255), IM_COL32(230, 90, 200, 255), IM_COL32(240, 220, 80, 255), theme::kTextDim});
    ImGui::End();
}

// ---- CPU / GPU
void App::deviceCombo() {
    const char* devs[] = {"CPU (OpenFOAM, MPI)", "GPU (pressure solver, petsc4Foam)"};
    if (ImGui::Combo("Compute device", &model_.solver.device, devs, 2)) markDirty();
    if (model_.solver.device == 1 && !engine_.gpuSolver)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kWarn), "%s", engine_.gpuNote.empty() ? "GPU not checked yet (File > System Check)." : engine_.gpuNote.c_str());
    else if (model_.solver.device == 1) ImGui::TextDisabled("%s", engine_.gpuNote.c_str());
}

void App::requestRun() {
    if (model_.bench.active) runChoice_ = true; else runCase(0);
}

// benchmark validation: choose CPU or GPU before the run starts
void App::drawRunChoice() {
    if (!runChoice_) return;
    float fs = ImGui::GetFontSize();
    ImGui::OpenPopup("Run benchmark validation");
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(fs * 34, 0), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Run benchmark validation", &runChoice_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) return;
    ImGui::TextWrapped("%s", model_.bench.label.c_str());
    ImGui::Separator();
    auto card = [&](int dev, const char* title, const std::string& line1, const std::string& line2, bool enabled) {
        bool sel = model_.solver.device == dev;
        ImGui::BeginDisabled(!enabled);
        ImGui::PushID(dev);
        if (ImGui::Selectable("##card", sel, 0, ImVec2(fs * 15.5f, fs * 5.2f))) model_.solver.device = dev;
        ImVec2 a = ImGui::GetItemRectMin();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRect(a, ImGui::GetItemRectMax(), sel ? theme::kAccent : theme::kHeader, 0, 0, sel ? 2.f : 1.f);
        dl->AddText(theme::fontBold, fs * 1.15f, ImVec2(a.x + fs * 0.6f, a.y + fs * 0.4f), theme::kText, title);
        ImGui::PushFont(theme::fontSmall);
        dl->AddText(ImVec2(a.x + fs * 0.6f, a.y + fs * 1.9f), theme::kTextDim, line1.c_str());
        dl->AddText(ImVec2(a.x + fs * 0.6f, a.y + fs * 3.0f), enabled ? theme::kTextDim : theme::kWarn, line2.c_str());
        ImGui::PopFont();
        ImGui::PopID();
        ImGui::EndDisabled();
    };
    unsigned hw = std::thread::hardware_concurrency();
    int np = engine_.canParallel() ? model_.solver.nProcs : 1;
    card(0, "CPU", fmt("%d processes (%u logical cores here)", np, hw), "OpenFOAM as in the paper / tutorial", true);
    ImGui::SameLine();
    std::string g1 = engine_.gpuName.empty() ? "no NVIDIA GPU found" : engine_.gpuName + fmt(", %d GB", engine_.gpuMemMB / 1024);
    card(1, "GPU", g1, engine_.gpuSolver ? "pressure solver on the GPU (petsc4Foam)" : "needs OpenFOAM + petsc4Foam in WSL2", engine_.gpuSolver);
    if (!engine_.gpuSolver) {
        ImGui::PushTextWrapPos(fs * 32);
        ImGui::TextDisabled("%s", engine_.gpuNote.empty() ? "GPU state not checked yet (File > System Check)." : engine_.gpuNote.c_str());
        ImGui::PopTextWrapPos();
    }
    if (model_.solver.device == 1 && !engine_.gpuSolver) model_.solver.device = 0;
    ImGui::TextDisabled("Estimated time on the CPU: %s", util::fmtDuration(model_.estimateHours(model_.solver.runLes, np) * 3600).c_str());
    ImGui::Separator();
    if (ImGui::Button("  Run  ", ImVec2(fs * 8, 0))) { runChoice_ = false; ImGui::CloseCurrentPopup(); ImGui::EndPopup(); runCase(0); return; }
    ImGui::SameLine();
    if (ImGui::Button("Parallel plan...")) showParallel_ = true;
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) { runChoice_ = false; ImGui::CloseCurrentPopup(); }
    ImGui::EndPopup();
}

// ================================================================ replay: a finished run's solver log, iteration by iteration
void App::loadReplay() {
    replayDir_ = runDir_;
    replayLines_.clear(); replayEnd_.clear(); replayRes_ = Residuals(); replayShown_ = -1;
    std::string logs = util::join(runDir_, "logs"), file;
    for (const std::string& f : util::listDir(logs, false, true))
        if (util::endsWith(util::lower(f), "_simple.log") || util::endsWith(util::lower(f), "_piso.log")) file = util::join(logs, f);
    if (file.empty()) { log("replay: no solver log in " + logs, 1); return; }
    replayLines_ = util::split(util::readText(file), '\n');
    for (auto& l : replayLines_) if (!l.empty() && l.back() == '\r') l.pop_back();
    replayEnd_.push_back(0);
    for (size_t i = 0; i < replayLines_.size(); ++i) {
        const char* l = replayLines_[i].c_str();
        if (strncmp(l, "Time = ", 7) == 0) {
            if (replayRes_.time.empty()) replayEnd_[0] = i;            // the header, before iteration 1
            else replayEnd_.push_back(i);                               // the end of the previous iteration
            replayRes_.time.push_back((float)atof(l + 7));
            continue;
        }
        const char* sf = strstr(l, "Solving for ");
        if (sf && !replayRes_.time.empty()) {
            const char* ir = strstr(sf, "Initial residual = ");
            const char* comma = strchr(sf + 12, ',');
            if (ir && comma) {
                std::string field(sf + 12, comma);
                auto& v = replayRes_.series[field];
                float r = (float)atof(ir + 19);
                if (v.size() < replayRes_.time.size()) { v.resize(replayRes_.time.size() - 1, r); v.push_back(r); }
            }
        }
    }
    if (!replayRes_.time.empty()) replayEnd_.push_back(replayLines_.size());
    log(fmt("replay: %zu iterations, %zu log lines from %s", replayRes_.time.size(), replayLines_.size(), file.c_str()));
}
