#include "App.h"
#include "Icons.h"
#include "Theme.h"
#include "Util.h"
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>

using util::fmt;

static const ImU32 kBcCol[] = {IM_COL32(70, 140, 255, 255), IM_COL32(235, 80, 70, 255), IM_COL32(120, 170, 110, 255), IM_COL32(175, 130, 230, 255), IM_COL32(230, 200, 90, 255)};

static uint32_t withAlpha(ImU32 c, float a) {
    ImVec4 v = ImGui::ColorConvertU32ToFloat4(c);
    return rgba8(v.x, v.y, v.z, a);
}

// ================================================================ GPU sync
void App::syncGpu() {
    if (!geomDirty_) return;
    geomDirty_ = false;
    // parts: re-upload only when the mesh object changed (transforms go through the model matrix)
    static std::vector<const TriMesh*> uploaded;
    if (uploaded.size() != model_.parts.size()) {
        for (auto& g : partGpu_) g.release();
        partGpu_.clear();
        partGpu_.resize(model_.parts.size());
        uploaded.assign(model_.parts.size(), nullptr);
    }
    static float upCrease = -1.f;   // command "crease": draw every part again with the new sharp-edge angle
    if (upCrease != renderer_.crease()) { uploaded.assign(model_.parts.size(), nullptr); upCrease = renderer_.crease(); }
    for (size_t i = 0; i < model_.parts.size(); ++i) {
        const TriMesh* m = model_.parts[i].mesh.get();
        if (uploaded[i] == m) continue;
        renderer_.upload(partGpu_[i], m->verts, m->tris, nullptr, &m->triRegion, (int)m->regions.size());
        uploaded[i] = m;
        if (model_.parts[i].regionVisible.size() != m->regions.size()) model_.parts[i].regionVisible.assign(m->regions.size(), true);
    }
}

void App::surfaceScalars(const Surface& s, const std::string& field, std::vector<float>& out) const {
    out.assign(s.pts.size(), 0.f);
    auto get = [&](const char* a, const char* b) -> const SurfaceField* {
        auto it = s.fields.find(a);
        if (it != s.fields.end()) return &it->second;
        it = s.fields.find(b);
        return it != s.fields.end() ? &it->second : nullptr;
    };
    bool les = model_.solver.runLes && !instant_;   // instant on: the LES fields of this time step, not their running mean
    const SurfaceField* U = les ? get("UMean", "U") : get("U", "UMean");
    const SurfaceField* p = les ? get("pMean", "p") : get("p", "pMean");
    const SurfaceField* Q = get("Q", "Q");
    const SurfaceField* W = get("vorticity", "vorticity");
    double qinf = 0.5 * model_.flow.U * model_.flow.U;
    for (size_t i = 0; i < s.pts.size(); ++i) {
        float v = 0;
        if (field == "Cp" && p && i < p->data.size()) v = (float)(p->data[i] / qinf);
        else if (field == "p" && p && i < p->data.size()) v = p->data[i] * (float)model_.flow.rho;   // kinematic -> Pa
        else if (field == "|U|" && U && 3 * i + 2 < U->data.size()) v = std::sqrt(U->data[3 * i] * U->data[3 * i] + U->data[3 * i + 1] * U->data[3 * i + 1] + U->data[3 * i + 2] * U->data[3 * i + 2]);
        else if (field == "Ux" && U && 3 * i < U->data.size()) v = U->data[3 * i];
        else if (field == "Q" && Q && i < Q->data.size()) v = Q->data[i];
        else if (field == "Wx" && W && 3 * i < W->data.size()) v = W->data[3 * i];   // vorticity x (1/s)
        out[i] = std::isfinite(v) ? v : 0.f;
    }
}

void App::syncResultSurfaces() {
    for (SurfaceView& v : surfViews_) {
        const Surface* s = results_.surface(v.name);
        if (!s) { if (v.gpu.vao) v.gpu.release(); continue; }
        if (!v.dirty && v.gpu.vao) continue;
        v.dirty = false;
        std::vector<float> sc;
        surfaceScalars(*s, v.field, sc);
        if (v.autoRange && !sc.empty()) {
            std::vector<float> t = sc;
            size_t a = t.size() / 100, b = t.size() - 1 - t.size() / 100;
            std::nth_element(t.begin(), t.begin() + a, t.end());
            float lo = t[a];
            std::nth_element(t.begin(), t.begin() + b, t.end());
            float hi = t[b];
            if (v.field == "Cp") { lo = std::max(lo, -2.5f); hi = std::min(std::max(hi, 0.5f), 1.0f); }
            if (v.field == "|U|" || v.field == "Ux") {
                // paper style: 0 .. 1.4 U (reverse flow shown down to -0.9 U when present)
                float U = (float)model_.flow.U;
                lo = v.field == "Ux" ? std::max(std::min(0.f, lo), -0.9f * U) : 0.f;
                hi = 1.4f * U;
            }
            if (v.field == "Wx") { float m = std::max(std::fabs(lo), std::fabs(hi)); lo = -m; hi = m; }   // symmetric about 0
            if (hi - lo < 1e-9f) hi = lo + 1;
            v.lo = lo; v.hi = hi;
        }
        renderer_.upload(v.gpu, s->pts, s->tris, &sc);
    }
}

// ================================================================ scene
static void boxEdges(std::vector<LineVert>& L, const V3& a, const V3& b, uint32_t c) {
    V3 p[8] = {{a.x, a.y, a.z}, {b.x, a.y, a.z}, {b.x, b.y, a.z}, {a.x, b.y, a.z}, {a.x, a.y, b.z}, {b.x, a.y, b.z}, {b.x, b.y, b.z}, {a.x, b.y, b.z}};
    int e[24] = {0, 1, 1, 2, 2, 3, 3, 0, 4, 5, 5, 6, 6, 7, 7, 4, 0, 4, 1, 5, 2, 6, 3, 7};
    for (int i = 0; i < 24; ++i) L.push_back({p[e[i]], c});
}
static void quad(std::vector<LineVert>& T, V3 a, V3 b, V3 c, V3 d, uint32_t col) {
    T.push_back({a, col}); T.push_back({b, col}); T.push_back({c, col});
    T.push_back({a, col}); T.push_back({c, col}); T.push_back({d, col});
}

void App::sceneLines(std::vector<LineVert>& L, std::vector<LineVert>& F) {
    const Domain& d = model_.domain;
    V3 a = d.lo, b = d.hi;
    // ground grid (1 m) inside the tunnel
    if (showGrid_) {
        auto gc = [](const char* k) { c4dui::Col c = c4dui::look().pal().get(k); return rgba8(c.r, c.g, c.b, c.a * c4dui::look().gridOpacity); };
        uint32_t g1 = gc("grid"), g5 = gc("gridMajor");
        for (float x = std::ceil(a.x); x <= b.x + 1e-4f; x += 1) L.push_back({V3(x, a.y, a.z + 0.001f), ((int)std::round(x)) % 5 == 0 ? g5 : g1}), L.push_back({V3(x, b.y, a.z + 0.001f), ((int)std::round(x)) % 5 == 0 ? g5 : g1});
        for (float y = std::ceil(a.y); y <= b.y + 1e-4f; y += 1) L.push_back({V3(a.x, y, a.z + 0.001f), ((int)std::round(y)) % 5 == 0 ? g5 : g1}), L.push_back({V3(b.x, y, a.z + 0.001f), ((int)std::round(y)) % 5 == 0 ? g5 : g1});
    }
    if (showTunnel_) boxEdges(L, a, b, sel_.kind == SelKind::Domain ? rgba8(1, 0.47f, 0.09f, 1) : withAlpha(theme::kText, 0.55f));
    if (showBC_) {
        auto sa = [&](int i, float base) { return (sel_.kind == SelKind::Patch && sel_.index == i) ? std::min(0.75f, base * 3.2f) : base; };
        quad(F, V3(a.x, a.y, a.z), V3(a.x, b.y, a.z), V3(a.x, b.y, b.z), V3(a.x, a.y, b.z), withAlpha(kBcCol[0], sa(0, 0.28f)));  // inlet
        quad(F, V3(b.x, a.y, a.z), V3(b.x, b.y, a.z), V3(b.x, b.y, b.z), V3(b.x, a.y, b.z), withAlpha(kBcCol[1], sa(1, 0.28f)));  // outlet
        quad(F, V3(a.x, a.y, a.z), V3(b.x, a.y, a.z), V3(b.x, b.y, a.z), V3(a.x, b.y, a.z), withAlpha(kBcCol[2], sa(2, 0.16f)));  // ground
        quad(F, V3(a.x, a.y, b.z), V3(b.x, a.y, b.z), V3(b.x, b.y, b.z), V3(a.x, b.y, b.z), withAlpha(kBcCol[3], sa(3, 0.07f)));  // top
        quad(F, V3(a.x, a.y, a.z), V3(b.x, a.y, a.z), V3(b.x, a.y, b.z), V3(a.x, a.y, b.z), withAlpha(kBcCol[4], sa(4, 0.06f)));  // sides
        quad(F, V3(a.x, b.y, a.z), V3(b.x, b.y, a.z), V3(b.x, b.y, b.z), V3(a.x, b.y, b.z), withAlpha(kBcCol[4], sa(4, 0.06f)));
        // inflow arrows on the inlet
        uint32_t ac = withAlpha(kBcCol[0], 0.95f);
        float len = std::max(0.6f, (b.x - a.x) * 0.045f);
        for (int iy = 1; iy <= 3; ++iy)
            for (int iz = 1; iz <= 3; ++iz) {
                V3 p(a.x, a.y + (b.y - a.y) * iy / 4.f, a.z + (b.z - a.z) * iz / 4.f);
                V3 q = p + V3(len, 0, 0);
                L.push_back({p, ac}); L.push_back({q, ac});
                L.push_back({q, ac}); L.push_back({q + V3(-len * 0.3f, len * 0.15f, 0), ac});
                L.push_back({q, ac}); L.push_back({q + V3(-len * 0.3f, -len * 0.15f, 0), ac});
            }
        // outflow arrows
        uint32_t oc = withAlpha(kBcCol[1], 0.8f);
        for (int iy = 1; iy <= 3; iy += 2) {
            V3 p(b.x - len, a.y + (b.y - a.y) * iy / 4.f, a.z + (b.z - a.z) * 0.5f), q = p + V3(len, 0, 0);
            L.push_back({p, oc}); L.push_back({q, oc});
            L.push_back({q, oc}); L.push_back({q + V3(-len * 0.3f, len * 0.15f, 0), oc});
            L.push_back({q, oc}); L.push_back({q + V3(-len * 0.3f, -len * 0.15f, 0), oc});
        }
    }
    if (showBoxes_)
        for (size_t i = 0; i < model_.boxes.size(); ++i) {
            const RefBox& r = model_.boxes[i];
            if (!r.visible) continue;
            bool s = sel_.kind == SelKind::Box && sel_.index == (int)i;
            boxEdges(L, r.lo, r.hi, s ? rgba8(1, 0.6f, 0.2f, 1) : rgba8(1, 0.47f, 0.09f, r.name == "nearBox" ? 0.55f : 0.75f));
            if (s) quad(F, r.lo, V3(r.hi.x, r.lo.y, r.lo.z), V3(r.hi.x, r.hi.y, r.lo.z), V3(r.lo.x, r.hi.y, r.lo.z), rgba8(1, 0.47f, 0.09f, 0.12f));
        }
    // location in mesh + moment centre markers
    auto cross3 = [&](V3 p, float k, uint32_t c) {
        L.push_back({p - V3(k, 0, 0), c}); L.push_back({p + V3(k, 0, 0), c});
        L.push_back({p - V3(0, k, 0), c}); L.push_back({p + V3(0, k, 0), c});
        L.push_back({p - V3(0, 0, k), c}); L.push_back({p + V3(0, 0, k), c});
    };
    if (ws_ == Workspace::Mesh) cross3(model_.mesh.locationInMesh, 0.25f, rgba8(0.3f, 1, 0.4f, 1));
    if (sel_.kind == SelKind::Reference) cross3(model_.ref.CofR, 0.15f, rgba8(1, 1, 0.3f, 1));
}

void App::renderScene(int w, int h) {
    syncGpu();
    syncResultSurfaces();
    applyBackground();
    renderer_.begin(w, h, cam_);
    std::vector<LineVert> lines, faces;
    sceneLines(lines, faces);
    renderer_.drawLines(lines, 1.f, true);
    bool resultsMode = ws_ == Workspace::Results && showResults_;
    const SurfaceView* vehView = nullptr;
    for (auto& v : surfViews_) if (v.name == "vehicle" && v.visible && v.gpu.vao) vehView = &v;
    // vehicle geometry: smooth (the imported parts) or as snappyHexMesh meshed it (geoDisplay_)
    bool domain = geoDisplay_ == GeoDisplay::Domain && ensureMeshView() && domainAvailable();
    // MESH, WIRE and DOMAIN draw the vehicle as snappyHexMesh meshed it: domain cells and vehicle cells
    bool meshGeo = geoDisplay_ != GeoDisplay::Smooth && ensureMeshView();
    if (domain) drawDomainMesh();
    if (showGeometry_ && !(resultsMode && vehView) && meshGeo) drawMeshGeometry(false);
    else if (showGeometry_ && !(resultsMode && vehView)) {
        for (size_t i = 0; i < model_.parts.size() && i < partGpu_.size(); ++i) {
            const Part& p = model_.parts[i];
            if (!p.visible) continue;
            DrawStyle st;
            st.model = p.transform();
            st.regionVisible = p.regionVisible;
            st.color = resultsMode ? V3(0.86f, 0.86f, 0.87f) : (p.inForces ? V3(0.66f, 0.68f, 0.72f) : V3(0.5f, 0.5f, 0.55f));
            if (p.inForces || resultsMode) st.color = geoSurfaceColor(st.color);
            if ((sel_.kind == SelKind::Part || sel_.kind == SelKind::Region) && sel_.index == (int)i) st.highlight = V3(0.16f, 0.07f, 0.0f);
            if (sel_.kind == SelKind::Region && sel_.index == (int)i) {
                // draw the region in accent, the rest normal
                std::vector<bool> others = st.regionVisible, only(p.regionVisible.size(), false);
                if (sel_.sub >= 0 && sel_.sub < (int)only.size()) { only[sel_.sub] = true; others[sel_.sub] = false; }
                st.regionVisible = others;
                st.highlight = V3();
                renderer_.drawMesh(partGpu_[i], st);
                st.regionVisible = only;
                st.color = V3(1, 0.55f, 0.2f);
                renderer_.drawMesh(partGpu_[i], st);
                continue;
            }
            renderer_.drawMesh(partGpu_[i], st);
        }
    }
    drawMeshInScene();
    if (resultsMode) {
        // 0.6.2: opaque surfaces first, then the see-through ones (opacity < 1). A see-through surface first fills the
        // depth buffer, then is blended where it is the nearest layer: one clean layer over the vehicle and the planes,
        // the same every frame (no sorting of the triangles, no speckle where the surface folds over itself)
        for (int pass = 0; pass < 2; ++pass)
            for (const SurfaceView& v : surfViews_) {
                if (!v.visible || !v.gpu.vao) continue;
                if (domain && v.name.rfind("plane", 0) == 0) continue;   // the domain cells take the planes' place
                bool see = v.opacity < 0.999f;
                if (see != (pass == 1)) continue;
                DrawStyle st;
                st.scalar = true;
                st.lo = v.lo; st.hi = v.hi;
                st.map = v.cmap;
                st.bands = (float)(v.bands >= 0 ? v.bands : bands_);
                bool plane = v.name.rfind("plane", 0) == 0;
                st.lighting = !plane;
                if (see) {
                    DrawStyle d = st;
                    d.depthOnly = true;
                    renderer_.drawMesh(v.gpu, d);
                    st.alpha = v.opacity;
                }
                renderer_.drawMesh(v.gpu, st);
            }
        if (meshGeo && vehView) drawMeshGeometry(true);   // cell edges over the field on the vehicle
    }
    drawStreamInScene();
    renderer_.drawTriangles(faces, true, false);
    vpTex_ = renderer_.end();
}

// ================================================================ viewport window
void App::fitView() {
    Box3 b = model_.geometryBounds();
    if (!b.valid()) { b.add(model_.domain.lo); b.add(model_.domain.hi); }
    else { V3 s = b.size(); b.lo = b.lo - s * 0.35f; b.hi = b.hi + s * 0.35f; }
    float aspect = vpSize_.y > 0 ? vpSize_.x / vpSize_.y : 1.6f;
    cam_.fit(b, aspect);
}

bool App::pick(float nx, float ny, Selection& out, V3* hit3) {
    V3 o, d;
    float aspect = vpSize_.y > 0 ? vpSize_.x / vpSize_.y : 1;
    cam_.ray(nx, ny, aspect, o, d);
    float best = 1e30f;
    bool hit = false;
    for (size_t i = 0; i < model_.parts.size(); ++i) {
        const Part& p = model_.parts[i];
        if (!p.visible) continue;
        M4 xf = p.transform(), inv = xf.inverse();
        V3 lo = inv.point(o), ld = inv.dir(d);
        const TriMesh& m = *p.mesh;
        for (size_t t = 0; t < m.triCount(); ++t) {
            if (!p.regionVisible.empty() && m.triRegion[t] < p.regionVisible.size() && !p.regionVisible[m.triRegion[t]]) continue;
            const V3 &A = m.verts[m.tris[3 * t]], &B = m.verts[m.tris[3 * t + 1]], &C = m.verts[m.tris[3 * t + 2]];
            V3 e1 = B - A, e2 = C - A, pv = cross(ld, e2);
            float det = dot(e1, pv);
            if (std::fabs(det) < 1e-12f) continue;
            float id = 1.f / det;
            V3 tv = lo - A;
            float u = dot(tv, pv) * id;
            if (u < 0 || u > 1) continue;
            V3 qv = cross(tv, e1);
            float v = dot(ld, qv) * id;
            if (v < 0 || u + v > 1) continue;
            float tt = dot(e2, qv) * id;
            if (tt > 0 && tt < best) {
                best = tt; out = {SelKind::Region, (int)i, (int)m.triRegion[t]}; hit = true;
                if (hit3) *hit3 = xf.point(lo + ld * tt);
            }
        }
    }
    return hit;
}

void App::drawViewport() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("Viewport", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImVec2 origin = ImGui::GetCursorScreenPos();
    ImVec2 size = ImGui::GetContentRegionAvail();
    if (size.x < 16 || size.y < 16) { ImGui::End(); return; }
    bool firstSize = vpSize_.x == 0;
    vpOrigin_ = origin;
    vpSize_ = size;
    if (firstSize && !cameraSet_) { fitView(); if (zoomAfterFit_ > 0) cam_.distance /= zoomAfterFit_; }
    float fbScale = ImGui::GetIO().DisplayFramebufferScale.x;
    renderScene((int)(size.x * fbScale), (int)(size.y * fbScale));
    ImGui::Image((ImTextureID)(intptr_t)vpTex_, size, ImVec2(0, 1), ImVec2(1, 0));
    vpHovered_ = ImGui::IsItemHovered();
    drawLabels(origin, size);
    drawLegend(origin, size);
    drawGizmo(origin, size);
    drawPlaneGizmo(origin, size);
    drawStreamSeeds(origin, size);
    drawViewCube(origin, size);
    drawNavBar(origin, size);
    viewportInput(origin, size);
    // axis triad
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float fs = ImGui::GetFontSize();
    const float u = c4dui::look().scale();
    ImVec2 c(origin.x + 36 * u, origin.y + size.y - 36 * u);
    V3 axes[3] = {V3(1, 0, 0), V3(0, 1, 0), V3(0, 0, 1)};
    ImU32 cols[3] = {c4dui::col("axisX"), c4dui::col("axisY"), c4dui::col("axisZ")};
    const char* names[3] = {"X", "Y", "Z"};
    for (int i = 0; i < 3; ++i) {
        float x = dot(axes[i], cam_.right()), y = -dot(axes[i], cam_.up());
        ImVec2 e(c.x + x * 22 * u, c.y + y * 22 * u);
        dl->AddLine(c, e, cols[i], 2);
        dl->AddText(ImVec2(e.x + 2, e.y - fs * 0.5f), cols[i], names[i]);
    }
    // run overlay
    if (pipeline_ && pipeline_->running()) {
        int cur = pipeline_->currentStep();
        auto st = pipeline_->steps();
        std::string t = cur >= 0 && cur < (int)st.size() ? st[cur].title : "";
        std::string msg = "RUNNING  " + t + "  " + util::fmtDuration(pipeline_->elapsed());
        ImVec2 ts = ImGui::CalcTextSize(msg.c_str());
        ImVec2 p(origin.x + size.x * 0.5f - ts.x * 0.5f, origin.y + fs * 0.6f);
        dl->AddRectFilled(ImVec2(p.x - fs * 0.6f, p.y - fs * 0.3f), ImVec2(p.x + ts.x + fs * 0.6f, p.y + ts.y + fs * 0.3f), theme::kActiveBg);
        dl->AddText(p, theme::kIcon, msg.c_str());
    }
    ImGui::End();
}

void App::drawLabels(ImVec2 o, ImVec2 size) {
    if (!showLabels_) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float sc = 1.f / ImGui::GetIO().DisplayFramebufferScale.x;
    auto label = [&](V3 p, const std::string& text, ImU32 col) {
        float x, y;
        if (!renderer_.project(p, x, y)) return;
        x = o.x + x * sc; y = o.y + y * sc;
        if (x < o.x || y < o.y || x > o.x + size.x || y > o.y + size.y) return;
        ImVec2 ts = ImGui::CalcTextSize(text.c_str());
        dl->AddRectFilled(ImVec2(x - 4, y - 2), ImVec2(x + ts.x + 4, y + ts.y + 2), IM_COL32(20, 21, 24, 190));
        dl->AddText(ImVec2(x, y), col, text.c_str());
    };
    const Domain& d = model_.domain;
    if (showBC_) {
        ImGui::PushFont(theme::fontSmall);
        label(V3(d.lo.x, 0.5f * (d.lo.y + d.hi.y), d.lo.z + (d.hi.z - d.lo.z) * 0.62f), fmt("INLET  U = %.0f m/s", model_.flow.U), kBcCol[0]);
        label(V3(d.hi.x, 0.5f * (d.lo.y + d.hi.y), d.lo.z + (d.hi.z - d.lo.z) * 0.62f), "OUTLET  p = 0", kBcCol[1]);
        label(V3(d.lo.x + (d.hi.x - d.lo.x) * 0.7f, d.lo.y, d.lo.z), std::string("GROUND  ") + groundBCName(d.ground), kBcCol[2]);
        label(V3(0.5f * (d.lo.x + d.hi.x), 0.5f * (d.lo.y + d.hi.y), d.hi.z), std::string("TOP  ") + sideBCName(d.top), kBcCol[3]);
        label(V3(0.5f * (d.lo.x + d.hi.x), d.lo.y, d.lo.z + (d.hi.z - d.lo.z) * 0.85f), std::string("SIDES  ") + sideBCName(d.sides), kBcCol[4]);
        ImGui::PopFont();
    }
    if (showBoxes_) {
        ImGui::PushFont(theme::fontSmall);
        for (auto& b : model_.boxes)
            if (b.visible) label(V3(b.hi.x, b.lo.y, b.hi.z), fmt("%s  L%d", b.name.c_str(), b.level), theme::kIcon);
        ImGui::PopFont();
    }
}

void App::drawLegend(ImVec2 o, ImVec2 size) {
    if (ws_ != Workspace::Results) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float fs = ImGui::GetFontSize();
    float x = o.x + fs * 1.0f, y = o.y + fs * 1.0f;
    int n = 0;
    for (size_t vi = 0; vi < surfViews_.size(); ++vi) {
        const SurfaceView& v = surfViews_[vi];
        if (!v.visible || !v.gpu.vao) continue;
        if (domainShown() && v.name.rfind("plane", 0) == 0) continue;   // hidden behind the domain cells
        if (n >= 3) break;
        float W = fs * 13, H = fs * 0.8f;
        ImVec2 r0(x - fs * 0.4f, y - fs * 0.3f), r1(x + W + fs * 0.4f, y + H + fs * 2.4f);
        bool hov = ImGui::IsMouseHoveringRect(r0, r1);
        dl->AddRectFilled(r0, r1, theme::plate(210));
        if (hov) {
            dl->AddRect(r0, r1, theme::kAccent);
            ImGui::SetTooltip("Double-click: color map, field and range");
            if (ImGui::IsMouseDoubleClicked(0)) { presetView_ = (int)vi; presetPick_ = (int)v.cmap; skipPickFrame_ = frameNo_; }
            if (ImGui::IsMouseClicked(0) || ImGui::IsMouseReleased(0)) skipPickFrame_ = frameNo_;
        }
        std::string title = v.label + "  [" + v.field + (v.field == "|U|" || v.field == "Ux" ? " m/s" : v.field == "p" ? " Pa" : v.field == "Q" ? " 1/s2" : v.field == "Wx" ? " 1/s" : "") + "]";
        ImGui::PushFont(theme::fontSmall);
        dl->AddText(ImVec2(x, y), theme::kText, title.c_str());
        float by = y + fs * 1.1f;
        int segs = 64;
        for (int i = 0; i < segs; ++i) {
            float t0 = (float)i / segs, t1 = (float)(i + 1) / segs;
            int nb = v.bands >= 0 ? v.bands : bands_;
            float tt = nb > 0 ? (std::floor(t0 * nb) + 0.5f) / nb : t0;
            V3 c = colorMapSample(v.cmap, tt);
            dl->AddRectFilled(ImVec2(x + W * t0, by), ImVec2(x + W * t1 + 1, by + H), IM_COL32((int)(c.x * 255), (int)(c.y * 255), (int)(c.z * 255), 255));
        }
        dl->AddText(ImVec2(x, by + H + 1), theme::kTextDim, fmt("%.3g", v.lo).c_str());
        std::string hs = fmt("%.3g", v.hi);
        dl->AddText(ImVec2(x + W - ImGui::CalcTextSize(hs.c_str()).x, by + H + 1), theme::kTextDim, hs.c_str());
        std::string ms = fmt("%.3g", 0.5f * (v.lo + v.hi));
        dl->AddText(ImVec2(x + W * 0.5f - ImGui::CalcTextSize(ms.c_str()).x * 0.5f, by + H + 1), theme::kTextDim, ms.c_str());
        ImGui::PopFont();
        y += H + fs * 3.2f;
        ++n;
    }
    // summary badge
    if (summary_.valid) {
        std::string s = fmt("Cl %+.4f   Cd %.4f   Cm %+.4f   Downforce %.0f N   L/D %+.3f   (%.0f m/s)", summary_.Cl, summary_.Cd, summary_.Cm, summary_.downforce,
                            summary_.Cd != 0 ? summary_.Cl / summary_.Cd : 0.0, model_.flow.U);
        ImVec2 ts = ImGui::CalcTextSize(s.c_str());
        // centred, but kept right of the colour legends (top left)
        ImVec2 p(std::max(o.x + size.x * 0.5f - ts.x * 0.5f, o.x + fs * 15.5f), o.y + fs * ((pipeline_ && pipeline_->running()) ? 2.6f : 0.6f));
        dl->AddRectFilled(ImVec2(p.x - fs * 0.6f, p.y - fs * 0.3f), ImVec2(p.x + ts.x + fs * 0.6f, p.y + ts.y + fs * 0.3f), theme::plate(220));
        dl->AddText(p, theme::kText, s.c_str());
    }
}

// the view cube of 4D CASE: click a face, an edge or a corner, drag to orbit
void App::drawViewCube(ImVec2 o, ImVec2 size) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float u = c4dui::look().scale(), g = c4dui::look().gizmoSize * u, s = g * 0.27f;
    const ImVec2 c(o.x + size.x - g * 0.62f, o.y + g * 0.62f), mp = ImGui::GetIO().MousePos;
    struct Face { V3 n; const char* name; };
    static const Face faces[6] = {{V3(0, 0, 1), "TOP"}, {V3(0, 0, -1), "BOTTOM"}, {V3(0, -1, 0), "FRONT"}, {V3(0, 1, 0), "BACK"}, {V3(1, 0, 0), "RIGHT"}, {V3(-1, 0, 0), "LEFT"}};
    const V3 rt = cam_.right(), up = cam_.up(), fw = cam_.forward();
    auto proj = [&](V3 p) { return ImVec2(c.x + dot(p, rt) * s, c.y - dot(p, up) * s); };
    auto depth = [&](V3 p) { return -dot(p, fw); };   // towards the viewer
    const bool free = vpHovered_ && dragMode_ == 0 && ImGui::IsWindowHovered();
    const bool zone = std::hypot(mp.x - c.x, mp.y - c.y) < g * 0.55f;
    static V3 press;          // the direction under the pointer when the button went down
    static bool pressed = false, moved = false;
    V3 hover;
    bool hot = false, point = false;
    if (zone && free) {       // corners and edges first, then faces
        float best = 7 * u;
        for (int x = -1; x <= 1; ++x) for (int y = -1; y <= 1; ++y) for (int z = -1; z <= 1; ++z) {
            V3 d((float)x, (float)y, (float)z);
            if ((x != 0) + (y != 0) + (z != 0) < 2 || depth(d) <= 0) continue;
            ImVec2 q = proj(d);
            float dd = std::hypot(mp.x - q.x, mp.y - q.y);
            if (dd < best) { best = dd; hover = d; hot = point = true; }
        }
    }
    int order[6] = {0, 1, 2, 3, 4, 5};
    std::sort(order, order + 6, [&](int a, int b) { return depth(faces[a].n) < depth(faces[b].n); });
    for (int i : order) {
        const V3 n = faces[i].n;
        const float z = depth(n);
        if (z <= 0.01f) continue;
        const V3 a = std::fabs(n.x) > 0.5f ? V3(0, 1, 0) : V3(1, 0, 0), b = cross(n, a);
        ImVec2 q[4] = {proj(n + a + b), proj(n - a + b), proj(n - a - b), proj(n + a - b)};
        bool in = zone && free && !point && (ImTriangleContainsPoint(q[0], q[1], q[2], mp) || ImTriangleContainsPoint(q[0], q[2], q[3], mp));
        if (in) { hover = n; hot = true; }
        const float shade = 0.35f + 0.65f * z;
        dl->AddQuadFilled(q[0], q[1], q[2], q[3], in ? c4dui::col("accent", 0.75f) : c4dui::col("textDim", 0.22f + 0.38f * shade));
        dl->AddPolyline(q, 4, c4dui::col("textDim", 0.9f), ImDrawFlags_Closed, 1.f);
        const ImVec2 ts = ImGui::CalcTextSize(faces[i].name), m = proj(n);
        const float k = std::min(0.8f, s * 1.25f / std::max(1.f, ts.x));
        if (z > 0.35f) dl->AddText(nullptr, ImGui::GetFontSize() * k, ImVec2(m.x - ts.x * k / 2, m.y - ts.y * k / 2), c4dui::col("text", std::min(1.f, z * 1.4f)), faces[i].name);
    }
    if (point) dl->AddCircleFilled(proj(hover), 5 * u, theme::kAccent);
    // home, at the top left of the cube
    const float hs = 15 * u;
    const ImVec2 hp(c.x - g * 0.55f, c.y - g * 0.55f);
    const bool home = vpHovered_ && dragMode_ == 0 && ImRect(hp, ImVec2(hp.x + hs, hp.y + hs)).Contains(mp);
    const ImU32 hc = home ? theme::kAccent : theme::kTextDim;
    drawIcon(dl, Icon::Home, hp, hs, hc, hc);
    if (home) {
        ImGui::SetTooltip("Home view");
        if (ImGui::IsMouseClicked(0)) homeView();
        skipPickFrame_ = frameNo_;
    }
    if (zone && free) skipPickFrame_ = frameNo_;
    if (zone && free && !home && ImGui::IsMouseClicked(0)) { dragMode_ = 4; press = hover; pressed = hot; moved = false; }
    if (dragMode_ == 4) {
        skipPickFrame_ = frameNo_;
        const ImVec2 d = ImGui::GetIO().MouseDelta;
        if (ImGui::IsMouseDown(0)) {
            moved = moved || ImGui::IsMouseDragging(0, 3);
            if (moved) cam_.orbit(d.x * 0.6f, d.y * 0.6f);
        } else {
            dragMode_ = 0;
            if (pressed && !moved) {
                const V3 n = normalize(press);
                const bool pole = std::fabs(n.z) > 0.99f;
                cam_.setView(pole ? 0 : std::atan2(-n.x, -n.y) * 57.29578f, pole ? (n.z > 0 ? 89.9f : -89.9f) : std::asin(n.z) * 57.29578f);
            }
        }
    }
}

void App::drawNavBar(ImVec2 o, ImVec2 size) {
    const float sc = c4dui::look().scale(), fs = ImGui::GetFontSize(), is = 18 * sc, pad = std::max(3.f, std::round(is * 0.16f)), bw = is + 2 * pad, gap = 2 * sc;
    const int n = 6;
    // geometry display switch (SMOOTH | MESH | WIRE | DOMAIN) to the right of the buttons, behind a thin divider
    ImGui::PushFont(theme::fontSmall);
    const float sw = ImGui::CalcTextSize("SMOOTH").x + ImGui::CalcTextSize("MESH").x + ImGui::CalcTextSize("WIRE").x + ImGui::CalcTextSize("DOMAIN").x + fs * 5.15f + 6 + bw;
    ImGui::PopFont();
    const float w = n * bw + (n - 1) * gap + sw + 8 * sc, h = bw + 8 * sc;
    const ImVec2 b(std::round(o.x + (size.x - w) / 2), std::round(o.y + size.y - h - 8 * sc)), p(b.x + 4 * sc, b.y + 4 * sc);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(b, ImVec2(b.x + w, b.y + h), c4dui::col("panel", 0.94f));
    dl->AddRect(b, ImVec2(b.x + w, b.y + h), theme::kSplit);
    const float dx = p.x + n * (bw + gap) + fs * 0.35f;
    dl->AddLine(ImVec2(dx, p.y + 2), ImVec2(dx, p.y + bw - 2), theme::kSplit);
    drawDisplaySwitch(o, size, dx + fs * 0.45f, p.y, bw);
    auto btn = [&](int i, const char* id, Icon ic, bool act, const char* tip) {
        ImGui::SetCursorScreenPos(ImVec2(p.x + i * (bw + gap), p.y));
        return iconButton(id, ic, is, act, tip);
    };
    if (btn(0, "##nhome", Icon::Home, false, "Home view")) homeView();
    if (btn(1, "##nfit", Icon::FitView, false, "Fit   F6")) fitView();
    if (btn(2, "##npersp", Icon::Perspective, !cam_.ortho, cam_.ortho ? "Orthographic (click for perspective)" : "Perspective (click for orthographic)")) { cam_.ortho = !cam_.ortho; settings_.perspective = !cam_.ortho; }
    if (btn(3, "##ngrid", Icon::Grid, showGrid_, "Grid on / off")) { showGrid_ = !showGrid_; settingsSaveDue_ = true; }
    if (btn(4, "##nbc", Icon::Boundary, showBC_, "Boundary conditions on / off")) showBC_ = !showBC_;
    if (btn(5, "##nlab", Icon::Axes, showLabels_, "Labels on / off")) showLabels_ = !showLabels_;
}

void App::drawGizmo(ImVec2 o, ImVec2 size) {
    if (tool_ == Tool::Select) return;
    int pi = (sel_.kind == SelKind::Part || sel_.kind == SelKind::Region) ? sel_.index : (model_.parts.size() == 1 ? 0 : -1);
    if (pi < 0 || pi >= (int)model_.parts.size()) return;
    Part& part = model_.parts[pi];
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float sc = 1.f / ImGui::GetIO().DisplayFramebufferScale.x;
    Box3 b = part.mesh->bounds(part.transform());
    V3 c = b.center();
    float cx, cy;
    if (!renderer_.project(c, cx, cy)) return;
    ImVec2 C(o.x + cx * sc, o.y + cy * sc);
    float fs = ImGui::GetFontSize();
    float Lpix = fs * 5.5f;
    // world length that gives Lpix on screen
    float worldPerPix = 2 * cam_.orthoHalfHeight() / std::max(1.f, vpSize_.y);
    if (!cam_.ortho) worldPerPix *= length(c - cam_.eye()) / cam_.distance;
    float Lw = Lpix * worldPerPix;
    V3 axes[3] = {V3(1, 0, 0), V3(0, 1, 0), V3(0, 0, 1)};
    ImU32 cols[3] = {IM_COL32(230, 70, 70, 255), IM_COL32(90, 200, 90, 255), IM_COL32(70, 140, 255, 255)};
    ImVec2 mp = ImGui::GetIO().MousePos;
    int hover = -1;
    std::vector<ImVec2> ring[3];
    for (int a = 0; a < 3; ++a) {
        if (tool_ == Tool::Move) {
            float ex, ey;
            renderer_.project(c + axes[a] * Lw, ex, ey);
            ImVec2 E(o.x + ex * sc, o.y + ey * sc);
            // distance from mouse to segment
            ImVec2 d(E.x - C.x, E.y - C.y);
            float l2 = d.x * d.x + d.y * d.y;
            float t = l2 > 0 ? std::max(0.f, std::min(1.f, ((mp.x - C.x) * d.x + (mp.y - C.y) * d.y) / l2)) : 0;
            float dx = C.x + d.x * t - mp.x, dy = C.y + d.y * t - mp.y;
            if (dx * dx + dy * dy < 64 && t > 0.15f) hover = a;
        } else {
            V3 u = axes[(a + 1) % 3], v = axes[(a + 2) % 3];
            for (int k = 0; k <= 48; ++k) {
                float ang = k / 48.f * 6.2831853f;
                float x, y;
                renderer_.project(c + (u * std::cos(ang) + v * std::sin(ang)) * (Lw * 0.8f), x, y);
                ring[a].push_back(ImVec2(o.x + x * sc, o.y + y * sc));
                float dx = ring[a].back().x - mp.x, dy = ring[a].back().y - mp.y;
                if (dx * dx + dy * dy < 81) hover = a;
            }
        }
    }
    if (dragMode_ == 3) hover = gizmoAxis_;
    for (int a = 0; a < 3; ++a) {
        ImU32 col = a == hover ? theme::kIcon : cols[a];
        if (tool_ == Tool::Move) {
            float ex, ey;
            renderer_.project(c + axes[a] * Lw, ex, ey);
            ImVec2 E(o.x + ex * sc, o.y + ey * sc);
            dl->AddLine(C, E, col, a == hover ? 4.f : 2.5f);
            dl->AddCircleFilled(E, fs * 0.35f, col);
        } else {
            dl->AddPolyline(ring[a].data(), (int)ring[a].size(), col, 0, a == hover ? 4.f : 2.f);
        }
    }
    dl->AddCircleFilled(C, fs * 0.25f, IM_COL32(240, 240, 240, 255));
    // start drag
    if (hover >= 0 && dragMode_ == 0 && vpHovered_ && ImGui::IsMouseClicked(0)) {
        dragMode_ = 3;
        gizmoAxis_ = hover;
        gizmoStartT_ = part.translate;
        gizmoStartR_ = part.rotateDeg;
        gizmoStartMouse_ = mp;
    }
    if (dragMode_ == 3) {
        ImVec2 dm(mp.x - gizmoStartMouse_.x, mp.y - gizmoStartMouse_.y);
        if (tool_ == Tool::Move) {
            float ex, ey;
            renderer_.project(c + axes[gizmoAxis_] * Lw, ex, ey);
            ImVec2 d(o.x + ex * sc - C.x, o.y + ey * sc - C.y);
            float l = std::sqrt(d.x * d.x + d.y * d.y);
            if (l > 1) {
                float along = (dm.x * d.x + dm.y * d.y) / l;   // pixels along the axis
                float snap = ImGui::GetIO().KeyCtrl ? 0.05f : 0.001f;
                float dist = std::round(along / l * Lw / snap) * snap;
                part.translate = gizmoStartT_ + axes[gizmoAxis_] * dist;
            }
        } else {
            float ang = dm.x * 0.4f;
            if (ImGui::GetIO().KeyCtrl) ang = std::round(ang / 5.f) * 5.f;
            part.rotateDeg = gizmoStartR_;
            part.rotateDeg[gizmoAxis_] += ang;
            dl->AddText(ImVec2(mp.x + 14, mp.y + 4), theme::kText, fmt("%+.1f deg", ang).c_str());
        }
        if (!ImGui::IsMouseDown(0)) { dragMode_ = 0; gizmoAxis_ = -1; markDirty(); }
    }
}

void App::viewportInput(ImVec2 o, ImVec2 size) {
    ImGuiIO& io = ImGui::GetIO();
    ImVec2 mp = io.MousePos;
    float nx = (mp.x - o.x) / size.x * 2 - 1, ny = 1 - (mp.y - o.y) / size.y * 2;
    float aspect = size.x / size.y;
    if (vpHovered_ && dragMode_ == 0) {
        if (io.MouseWheel != 0) cam_.zoomAt(std::pow(0.87f, io.MouseWheel), nx, ny, aspect);
        if (ImGui::IsMouseClicked(2)) dragMode_ = io.KeyShift ? 1 : 2;
        if (ImGui::IsMouseClicked(1)) dragMode_ = 1;
        if (ImGui::IsMouseDoubleClicked(2)) fitView();
        if (streamPicking_ && ImGui::IsMouseReleased(0) && !ImGui::IsMouseDragging(0, 3) && ImGui::IsWindowHovered()) {
            // STREAMLINES: focus the stream on the clicked point of the vehicle
            Selection s;
            V3 hp;
            if (pick(nx, ny, s, &hp)) {
                Box3 g = model_.geometryBounds();
                streamFocus_ = hp;
                streamHasFocus_ = true;
                streamC_ = V3(g.lo.x - std::max(0.15f, g.size().x * 0.1f), hp.y, hp.z);   // upstream, same height and side
                streamSeedType_ = 2;
                streamPicking_ = false;
                log(fmt("Stream focus at (%.3f, %.3f, %.3f) m; seeds upstream at x = %.3f m. Apply to trace.", hp.x, hp.y, hp.z, streamC_.x));
            } else log("Click on the vehicle to focus the stream.", 1);
            skipPickFrame_ = frameNo_;
        }
        if (ImGui::IsMouseReleased(0) && !ImGui::IsMouseDragging(0, 3) && ImGui::IsWindowHovered() && skipPickFrame_ != frameNo_) {
            Selection s;
            if (pick(nx, ny, s)) {
                if (sel_.kind == SelKind::Part && sel_.index == s.index) sel_ = s;
                else if (sel_.kind == SelKind::Region && sel_.index == s.index && sel_.sub == s.sub) sel_ = {SelKind::Part, s.index, -1};
                else sel_ = {SelKind::Part, s.index, -1};
                if (io.KeyAlt) sel_ = s;
            } else if (tool_ == Tool::Select) sel_ = Selection();
        }
        // left drag on empty space orbits too (quick trackpad-friendly navigation)
        if (ImGui::IsMouseDragging(0, 4) && tool_ == Tool::Select) dragMode_ = 1;
    }
    if (dragMode_ == 1 || dragMode_ == 2) {
        ImVec2 d = io.MouseDelta;
        if (dragMode_ == 1) cam_.orbit(d.x * 0.35f, d.y * 0.35f);
        else cam_.pan(d.x, d.y, size.y);
        if (!ImGui::IsMouseDown(0) && !ImGui::IsMouseDown(1) && !ImGui::IsMouseDown(2)) dragMode_ = 0;
    }
}
