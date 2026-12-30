// 4D CASE — viewport panel: scene image, navigation (MMB pan,
// Shift+MMB orbit, wheel zoom-to-cursor), view cube gizmo (drag to orbit,
// click faces/corners, home), click / window / freeform selection, sketch
// dimension labels, tool overlays and the right-click menu.
#include "kernel/Assembly.h"
#include "api/Api.h"
#include "ui/UI.h"
#include "core/Orient.h"
#include "app/App.h"
#include "kernel/Features.h"
#include "core/Log.h"
#include "core/Expr.h"
#include "core/Util.h"
#include "imgui_internal.h"
#include "ImGuizmo.h"
#include "tools/Tools.h"
#include "ui/ShowOnly.h"
#include "app/Agent.h"
#include <cmath>
#include <gp_Pln.hxx>

namespace c4d {
namespace ui {

// ---------------------------------------------------------------- view cube
struct CubeFace { V3 n; const char* label; };

static bool gizmo(App& app, ImDrawList* dl, ImVec2 c, float g, bool mouseFree) {
    Camera& cam = app.tab().cam;
    OrientFrame fr = orientFrame(app.upAxis());
    V3 fUp(fr.up[0], fr.up[1], fr.up[2]), fRight(fr.right[0], fr.right[1], fr.right[2]), fBack(fr.back[0], fr.back[1], fr.back[2]);
    std::vector<CubeFace> faces = {{fUp, "TOP"}, {-fUp, "BOTTOM"}, {-fBack, "FRONT"}, {fBack, "BACK"}, {fRight, "RIGHT"}, {-fRight, "LEFT"}};
    Quat inv = cam.rot.conj();
    float s = g * 0.27f;
    auto proj = [&](const V3& v, float* depth = nullptr) { V3 q = inv.rotate(v); if (depth) *depth = (float)q.z; return ImVec2(c.x + (float)q.x * s, c.y - (float)q.y * s); };
    ImVec2 mouse = ImGui::GetIO().MousePos;
    bool inZone = std::hypot(mouse.x - c.x, mouse.y - c.y) < g * 0.55f;
    static bool dragging = false; static ImVec2 last; static bool moved = false;
    // faces sorted back to front
    struct FD { int i; float z; ImVec2 q[4]; };
    std::vector<FD> fds;
    for (int i = 0; i < 6; i++) {
        V3 n = faces[i].n;
        V3 u = std::fabs(n.x) > 0.5 ? V3(0, 1, 0) : V3(1, 0, 0);
        V3 w = n.cross(u);
        FD f; f.i = i; proj(n, &f.z);
        V3 corners[4] = {n + u + w, n - u + w, n - u - w, n + u - w};
        for (int k = 0; k < 4; k++) f.q[k] = proj(corners[k]);
        fds.push_back(f);
    }
    std::sort(fds.begin(), fds.end(), [](const FD& a, const FD& b) { return a.z < b.z; });
    auto inside = [](ImVec2 p, const ImVec2* q) {
        bool in = false;
        for (int i = 0, j = 3; i < 4; j = i++) if (((q[i].y > p.y) != (q[j].y > p.y)) && (p.x < (q[j].x - q[i].x) * (p.y - q[i].y) / (q[j].y - q[i].y + 1e-6f) + q[i].x)) in = !in;
        return in;
    };
    // hover detection: corners first, then faces
    // corners (8) and edge midpoints (12) are picked as directions; faces by polygon
    int hoverFace = -1, hoverCorner = -1;
    std::vector<V3> cornerDirs;
    for (int x = -1; x <= 1; x++) for (int y = -1; y <= 1; y++) for (int z = -1; z <= 1; z++) {
        int nz = (x != 0) + (y != 0) + (z != 0);
        if (nz >= 2) cornerDirs.push_back(V3(x, y, z));
    }
    static int pressFace = -1, pressCorner = -1;
    if (inZone && mouseFree && !dragging) {
        float best = 7 * S().uiScale;
        for (int k = 0; k < (int)cornerDirs.size(); k++) {
            float dz; ImVec2 q = proj(cornerDirs[k], &dz);
            float dd = std::hypot(mouse.x - q.x, mouse.y - q.y);
            if (dz > 0 && dd < best) { best = dd; hoverCorner = k; }
        }
        if (hoverCorner < 0) for (int k = 5; k >= 0; k--) if (fds[k].z > 0 && inside(mouse, fds[k].q)) { hoverFace = fds[k].i; break; }
    }
    if (dragging) { hoverFace = pressFace; hoverCorner = pressCorner; }
    for (auto& f : fds) {
        if (f.z <= 0.01f) continue;
        bool hv = f.i == hoverFace;
        float shade = 0.35f + 0.65f * f.z;
        ImU32 fill = hv ? col("accent", 0.75f) : col("textDim", 0.22f + 0.38f * shade);
        dl->AddConvexPolyFilled(f.q, 4, fill);
        dl->AddPolyline(f.q, 4, col("textDim", 0.9f), ImDrawFlags_Closed, 1.0f);
        const char* lab = faces[f.i].label;
        ImVec2 cc((f.q[0].x + f.q[2].x) / 2, (f.q[0].y + f.q[2].y) / 2);
        ImVec2 ts = ImGui::CalcTextSize(lab);
        float fs = std::min(0.8f, (s * 1.25f) / std::max(1.f, ts.x));
        if (f.z > 0.35f) dl->AddText(nullptr, ImGui::GetFontSize() * fs, ImVec2(cc.x - ts.x * fs / 2, cc.y - ts.y * fs / 2), col("text", std::min(1.f, f.z * 1.4f)), lab);
        if (f.z > 0.2f) uiMarkRect("cube:" + lower(lab), ImVec2(cc.x - 5, cc.y - 5), ImVec2(cc.x + 5, cc.y + 5));   // scripted / Claude clicks
    }
    uiMarkRect("win:cube", ImVec2(c.x - g * 0.62f, c.y - g * 0.62f), ImVec2(c.x + g * 0.62f, c.y + g * 0.62f));
    if (hoverCorner >= 0) { ImVec2 q = proj(cornerDirs[hoverCorner]); dl->AddCircleFilled(q, 5 * S().uiScale, col("accent")); }
    // axis stubs
    auto axisLine = [&](V3 d, const char* key) { ImVec2 a = proj(V3(-1, -1, -1) * 1.15), b = proj(V3(-1, -1, -1) * 1.15 + d * 1.0); (void)a; (void)b; (void)key; };
    axisLine(V3(1, 0, 0), "axisX");
    // home icon
    float hs = 15 * S().uiScale;
    ImVec2 hp(c.x - g * 0.55f, c.y - g * 0.55f);
    bool homeHover = mouseFree && mouse.x >= hp.x && mouse.x <= hp.x + hs && mouse.y >= hp.y && mouse.y <= hp.y + hs;
    drawIcon(dl, "home", hp, hs, homeHover ? col("accent") : col("textDim"), col("accent"));
    uiMarkRect("cube:home", hp, ImVec2(hp.x + hs, hp.y + hs));
    if (homeHover) ImGui::SetTooltip("Home view");
    bool consumed = false;
    if (homeHover && ImGui::IsMouseClicked(0)) { app.homeView(cam); app.fitView(); consumed = true; }
    // roll arrow: one curved arrow over the cube's top-right corner; a click turns the view 90 deg clockwise about the view axis
    int rollHover = -1;   // 0 = counter-clockwise, 1 = clockwise
    {
        float R = g * 0.56f, th = 1.6f * S().uiScale, hw = 3.6f * S().uiScale;   // arrow scaled to 40 %
        const float D2R = 3.14159265f / 180.f;
        struct Arc { float a0, a1; };                     // screen angles (y down): -90 = up, 0 = right
        Arc arcs[2] = {{0.f, 0.f}, {-68.f, -46.4f}};      // [1] runs down from the top (clockwise), 40 % of the old arrow; [0] unused (one direction only)
        for (int k = 1; k < 2; k++) {
            float a0 = arcs[k].a0, a1 = arcs[k].a1;
            float am = std::atan2(mouse.y - c.y, mouse.x - c.x) / D2R, rr = std::hypot(mouse.x - c.x, mouse.y - c.y);
            float lo = std::min(a0, a1) - 4, hi = std::max(a0, a1) + 4;
            if (mouseFree && !dragging && std::fabs(rr - R) < 9 * S().uiScale && am >= lo && am <= hi) rollHover = k;
        }
        for (int k = 1; k < 2; k++) {
            float a0 = arcs[k].a0, a1 = arcs[k].a1;
            ImU32 cl = rollHover == k ? col("accent") : col("textDim");
            dl->PathClear();
            for (int i = 0; i <= 16; i++) { float a = (a0 + (a1 - a0) * i / 16.f) * D2R; dl->PathLineTo(ImVec2(c.x + R * cosf(a), c.y + R * sinf(a))); }
            dl->PathStroke(cl, 0, th);
            float a = a1 * D2R, dir = a1 > a0 ? 1.f : -1.f;
            ImVec2 tip(c.x + R * cosf(a), c.y + R * sinf(a));
            ImVec2 t(-sinf(a) * dir, cosf(a) * dir), nrm(cosf(a), sinf(a));      // tangent along the arrow, radial normal
            dl->AddTriangleFilled(ImVec2(tip.x + t.x * hw * 1.4f, tip.y + t.y * hw * 1.4f),
                                  ImVec2(tip.x + nrm.x * hw, tip.y + nrm.y * hw), ImVec2(tip.x - nrm.x * hw, tip.y - nrm.y * hw), cl);
            float am = (a0 + a1) / 2 * D2R;
            ImVec2 m(c.x + R * cosf(am), c.y + R * sinf(am));
            uiMarkRect(k ? "cube:roll_cw" : "cube:roll_ccw", ImVec2(m.x - 6, m.y - 6), ImVec2(m.x + 6, m.y + 6));
        }
        if (rollHover >= 0) ImGui::SetTooltip(rollHover ? "Rotate the view 90 deg clockwise" : "Rotate the view 90 deg counter-clockwise");
        if (rollHover >= 0 && ImGui::IsMouseClicked(0)) {
            V3 r = cam.right();
            cam.setView(cam.forward(), rollHover ? r * -1.0 : r);
            app.requestRedraw(); consumed = true;
        }
    }
    // drag to orbit / click to snap
    if (inZone && mouseFree && ImGui::IsMouseClicked(0) && !homeHover && rollHover < 0) { dragging = true; moved = false; last = mouse; consumed = true; pressFace = hoverFace; pressCorner = hoverCorner; }
    if (dragging) {
        consumed = true;
        if (ImGui::IsMouseDown(0)) {
            ImVec2 d(mouse.x - last.x, mouse.y - last.y);
            if (std::fabs(d.x) + std::fabs(d.y) > 0.5f) { if (std::hypot(mouse.x - c.x, mouse.y - c.y) > 0 || moved) { moved = moved || std::fabs(d.x) + std::fabs(d.y) > 2; if (moved) cam.orbit(d.x * 1.6, d.y * 1.6, app.worldUp(), S().orbitConstrained); } }
            last = mouse;
        } else {
            dragging = false;
            if (!moved) {
                if (hoverCorner >= 0) {
                    V3 d = cornerDirs[hoverCorner]; V3 up = app.worldUp();
                    // an edge parallel to the up axis' plane normal (e.g. top-front) still needs a usable up vector
                    if (std::fabs(d.norm().dot(up)) > 0.99) up = fBack;
                    cam.setView(-d, up);
                } else if (hoverFace >= 0) {
                    V3 n = faces[hoverFace].n; V3 up = app.worldUp();
                    if (std::fabs(n.dot(up)) > 0.9) up = n.dot(fUp) > 0 ? fBack : -fBack;
                    cam.setView(-n, up);
                }
            }
        }
        app.requestRedraw();
    }
    if (inZone && mouseFree) consumed = true;
    return consumed || dragging;
}

// ---------------------------------------------------------------- sketch dimensions
static void sketchDims(App& app, ImDrawList* dl, bool& mouseUsed) {
    SketchSession* s = app.sketch(); if (!s) return;
    SketchData& d = s->data;
    static int editing = -1; static char buf[64]; static bool openEdit = false;
    static int draggingDim = -1;
    ImVec2 mouse = ImGui::GetIO().MousePos;
    auto W = [&](double x, double y) { ImVec2 o; app.toScreen(toWorld(s->plane, x, y), o); return o; };
    double px = app.tab().cam.pixelSize(app.tab().cam.target);
    for (auto& c : d.cons) {
        if (!c.isDim()) continue;
        double ax = 0, ay = 0, bx = 0, by = 0; bool radial = false;
        auto P = [&](int id, double& x, double& y) { if (auto* p = d.pt(id)) { x = p->x; y = p->y; return true; } return false; };
        if ((c.t == "distance" || c.t == "hdistance" || c.t == "vdistance") && c.a.size() >= 2) { P(c.a[0], ax, ay); P(c.a[1], bx, by); }
        else if (c.t == "length" && !c.a.empty()) { const SkEnt* e = d.ent(c.a[0]); if (!e || e->p.size() < 2) continue; P(e->p[0], ax, ay); P(e->p[1], bx, by); }
        else if ((c.t == "radius" || c.t == "diameter") && !c.a.empty()) {
            const SkEnt* e = d.ent(c.a[0]); if (!e) continue; P(e->p[0], ax, ay); double r = d.radiusOf(*e);
            bx = ax + r * 0.7071; by = ay + r * 0.7071; radial = true;
        } else if (c.t == "angle" && c.a.size() >= 2) {
            const SkEnt *e0 = d.ent(c.a[0]), *e1 = d.ent(c.a[1]); if (!e0 || !e1) continue;
            P(e0->p[0], ax, ay); double x1, y1; P(e1->p[0], x1, y1); bx = ax; by = ay; ax = (ax + x1) / 2; ay = (ay + y1) / 2;
        } else if (c.t == "pointLineDist" && c.a.size() >= 2) { P(c.a[0], ax, ay); const SkEnt* e = d.ent(c.a[1]); if (!e) continue; double x0, y0, x1, y1; P(e->p[0], x0, y0); P(e->p[1], x1, y1); bx = (x0 + x1) / 2; by = (y0 + y1) / 2; }
        else continue;
        // label at midpoint + perpendicular offset
        double mx = (ax + bx) / 2, my = (ay + by) / 2;
        double dx = bx - ax, dy = by - ay, L = std::hypot(dx, dy);
        double nx = L > 1e-9 ? -dy / L : 0, ny = L > 1e-9 ? dx / L : 1;
        double off = 18 * px;
        if (c.lx == 0 && c.ly == 0 && !radial) {
            if (c.t == "hdistance") { c.lx = 0; c.ly = std::max(ay, by) - my + off; }        // above the higher point
            else if (c.t == "vdistance") { c.ly = 0; c.lx = std::min(ax, bx) - mx - off; }   // left of the leftmost point
            else { c.lx = nx * off; c.ly = ny * off; }
        }
        ImVec2 A = W(ax, ay), B = W(bx, by), M = W(mx + c.lx, my + c.ly);
        // fixed decimals with the unit ("80.00 mm", "45.0 deg")
        std::string txt = c.t == "angle" ? strf("%.1f deg", std::fabs(c.v))
                        : std::string(c.t == "diameter" ? "D " : c.t == "radius" ? "R " : "") + strf("%.*f %s", S().displayPrecision, toDisplay(std::fabs(c.v)), S().units.c_str());
        ImVec2 ts = ImGui::CalcTextSize(txt.c_str());
        ImVec2 ra(M.x - ts.x / 2 - 4, M.y - ts.y / 2 - 2), rb(M.x + ts.x / 2 + 4, M.y + ts.y / 2 + 2);
        bool hv = mouse.x >= ra.x && mouse.x <= rb.x && mouse.y >= ra.y && mouse.y <= rb.y && ImGui::IsWindowHovered();
        ImU32 lc = col("dimension", 0.7f);
        if (!radial && c.t != "angle") {
            ImVec2 A2 = W(ax + c.lx, ay + c.ly), B2 = W(bx + c.lx, by + c.ly);
            if (c.t == "hdistance") { A2 = W(ax, my + c.ly); B2 = W(bx, my + c.ly); }        // horizontal dimension line
            else if (c.t == "vdistance") { A2 = W(mx + c.lx, ay); B2 = W(mx + c.lx, by); }   // vertical dimension line
            dl->AddLine(A, A2, lc, 1); dl->AddLine(B, B2, lc, 1); dl->AddLine(A2, B2, lc, 1);
            // arrowheads at both ends of the dimension line
            float ddx = B2.x - A2.x, ddy = B2.y - A2.y, dl2 = std::sqrt(ddx * ddx + ddy * ddy);
            if (dl2 > 4) {
                float ux = ddx / dl2, uy = ddy / dl2, al = std::min(8.f * S().uiScale, dl2 * 0.35f), aw = al * 0.42f;
                auto arrow = [&](ImVec2 tip, float sx, float sy) {
                    ImVec2 b(tip.x + sx * al, tip.y + sy * al);
                    dl->AddTriangleFilled(tip, ImVec2(b.x - sy * aw, b.y + sx * aw), ImVec2(b.x + sy * aw, b.y - sx * aw), lc);
                };
                arrow(A2, ux, uy); arrow(B2, -ux, -uy);
            }
        } else dl->AddLine(A, M, lc, 1);
        dl->AddRectFilled(ra, rb, hv ? col("accent", 0.85f) : col("panel", 0.85f));
        dl->AddText(ImVec2(M.x - ts.x / 2, M.y - ts.y / 2), hv ? IM_COL32_WHITE : col("dimension"), txt.c_str());
        if (hv) { mouseUsed = true; ImGui::SetTooltip("Double-click to edit, drag to move"); }
        if (hv && ImGui::IsMouseDoubleClicked(0)) { editing = c.id; openEdit = true; snprintf(buf, sizeof buf, "%s", c.expr.empty() ? fmtLen(std::fabs(c.v), false).c_str() : c.expr.c_str()); }
        else if (hv && ImGui::IsMouseClicked(0)) draggingDim = c.id;
        if (draggingDim == c.id) {
            mouseUsed = true;
            if (ImGui::IsMouseDown(0)) {
                V3 o, dir; app.tab().cam.ray(mouse.x - app.vpX, mouse.y - app.vpY, o, dir);
                gp_Pln pl(s->plane); gp_Dir n = pl.Axis().Direction();
                double den = dir.x * n.X() + dir.y * n.Y() + dir.z * n.Z();
                if (std::fabs(den) > 1e-9) {
                    gp_Pnt q = pl.Location(); double t = ((q.X() - o.x) * n.X() + (q.Y() - o.y) * n.Y() + (q.Z() - o.z) * n.Z()) / den;
                    gp_Pnt2d sp = toSketch(s->plane, gp_Pnt(o.x + dir.x * t, o.y + dir.y * t, o.z + dir.z * t));
                    c.lx = sp.X() - mx; c.ly = sp.Y() - my;
                }
            } else draggingDim = -1;
        }
    }
    if (app.pendingDimEdit >= 0) { if (SkCon* c = d.con(app.pendingDimEdit)) { editing = c->id; openEdit = true; snprintf(buf, sizeof buf, "%s", fmtLen(std::fabs(c->v), false).c_str()); } app.pendingDimEdit = -1; }
    if (openEdit) { ImGui::OpenPopup("##dimedit"); openEdit = false; }
    if (ImGui::BeginPopup("##dimedit")) {
        SkCon* c = d.con(editing);
        if (!c) { ImGui::CloseCurrentPopup(); }
        else {
            ImGui::TextDisabled("%s", c->t.c_str());
            if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
            ImGui::SetNextItemWidth(160 * S().uiScale);
            if (ImGui::InputText("##v", buf, sizeof buf, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) {
                double v; std::string err;
                if (Expr::eval(buf, c->t == "angle" ? ExprKind::Angle : ExprKind::Length, v, &err)) {
                    app.sketchCheckpoint();
                    double sign = c->v < 0 ? -1 : 1;
                    c->v = (c->t == "hdistance" || c->t == "vdistance" || c->t == "angle" || c->t == "pointLineDist") ? sign * std::fabs(v) : v;
                    bool hasName = false; for (char ch : std::string(buf)) if (isalpha((unsigned char)ch)) hasName = true;
                    c->expr = hasName ? buf : "";
                    double res = d.solve();
                    if (res > 1e-4) Log::warn("dimension could not be fully satisfied (residual %.3g) — sketch may be over-constrained", res);
                    app.sketchChanged();
                    ImGui::CloseCurrentPopup();
                } else Log::warn("bad value: %s", err.c_str());
            }
            if (ImGui::SmallButton("Delete dimension")) { app.sketchCheckpoint(); d.removeCon(editing); app.sketchChanged(); ImGui::CloseCurrentPopup(); }
        }
        ImGui::EndPopup();
    }
}

// ---------------------------------------------------------------- main
static unsigned defaultMask(App& app) {
    if (app.tool) return app.tool->pickMask(app);
    if (app.inSketch()) return PM_SkEnt | PM_SkPt | PM_Profile | PM_Face | PM_Edge | PM_Vertex | PM_CPlane | PM_CAxis | PM_CPoint;
    if (app.inForm()) return PM_FormVert | PM_FormEdge | PM_FormFace | PM_Body;
    return PM_Face | PM_Edge | PM_Vertex | PM_CPlane | PM_CAxis | PM_CPoint | PM_SkEnt | PM_Profile | PM_Body | PM_Canvas;
}

static void contextMenu(App& app) {
    if (ImGui::BeginPopup("##vpctx")) {
        if (!app.lastTool.empty()) { const ToolDef* d = findTool(app.lastTool); if (d && ImGui::MenuItem(("Repeat " + d->label).c_str(), "Enter")) app.startTool(d->id); }
        if (ImGui::MenuItem("Undo", "Ctrl+Z")) app.undo();
        if (ImGui::MenuItem("Redo", "Ctrl+Y")) app.redo();
        ImGui::Separator();
        if (app.inSketch()) {
            if (ImGui::MenuItem("Line", "L")) app.startTool("sk.line");
            if (ImGui::MenuItem("2-Point Rectangle", "R")) app.startTool("sk.rect2");
            if (ImGui::MenuItem("Center Diameter Circle", "C")) app.startTool("sk.circle");
            if (ImGui::MenuItem("Sketch Dimension", "D")) app.startTool("sk.dim");
            if (ImGui::MenuItem("Trim", "T")) app.startTool("sk.trim");
            if (ImGui::MenuItem("Toggle Construction", "X")) app.runAction("sk.construction");
            if (ImGui::MenuItem("Delete", "Del")) app.runAction("so.delete");
            ImGui::Separator();
            if (ImGui::MenuItem("Finish Sketch", "Esc")) app.finishSketch(true);
        } else {
            if (ImGui::MenuItem("Create Sketch")) app.startTool("sketch.create");
            if (ImGui::MenuItem("Extrude", "E")) app.startTool("so.extrude");
            if (ImGui::MenuItem("Press Pull", "Q")) app.startTool("so.presspull");
            if (ImGui::MenuItem("Fillet", "F")) app.startTool("so.fillet");
            if (ImGui::MenuItem("Move/Copy", "M")) app.startTool("so.move");
            if (ImGui::MenuItem("Appearance", "A")) app.startTool("so.appearance");
            if (ImGui::MenuItem("Measure", "I")) app.startTool("in.measure");
            if (!app.sel().empty() && ImGui::MenuItem("Delete", "Del")) app.runAction("so.delete");
            std::vector<int> bodies = selectedBodyIds(app);
            ImGui::Separator();
            if (ImGui::MenuItem("Find in browser", nullptr, false, !bodies.empty())) findInBrowser(app, bodies);
            if (ImGui::MenuItem("Hide", appKey("app.hide").c_str(), false, !bodies.empty())) hideBodies(app, bodies);
            if (ImGui::MenuItem("Show only", nullptr, false, !bodies.empty())) showOnly(app, bodies);
            if (ImGui::MenuItem("Show all")) showAll(app);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Zoom to Fit", "F6")) app.fitView();
        if (ImGui::MenuItem("Home View")) app.homeView(app.tab().cam);
        if (ImGui::MenuItem("Perspective", nullptr, app.tab().cam.persp)) { app.tab().cam.persp = !app.tab().cam.persp; S().perspective = app.tab().cam.persp; }
        if (ImGui::MenuItem("Grid", nullptr, S().showGrid)) S().showGrid = !S().showGrid;
        ImGui::EndPopup();
    }
}

void viewport(App& app) {
    ImGui::SetNextWindowSize(ImVec2(900, 600), ImGuiCond_FirstUseEver);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool vis = ImGui::Begin("Viewport", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse);
    ImGui::PopStyleVar();
    if (!vis) { ImGui::End(); return; }
    ImVec2 pos = ImGui::GetCursorScreenPos(), size = ImGui::GetContentRegionAvail();
    size.x = std::max(size.x, 16.f); size.y = std::max(size.y, 16.f);
    app.vpX = pos.x; app.vpY = pos.y; app.vpW = size.x; app.vpH = size.y;
    DocTab& tab = app.tab();
    Camera& cam = tab.cam;
    cam.vpW = (int)size.x; cam.vpH = (int)size.y; cam.aspect = size.x / size.y;
    app.renderer.resize((int)size.x, (int)size.y);
    if (app.spinUntil > 0) {   // render benchmark: a turntable, one step per frame
        if (nowSec() < app.spinUntil) { cam.orbit(3.0, 0, app.worldUp(), true); app.spinFrames++; app.requestRedraw(); }
        else app.spinUntil = -nowSec();
    }

    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 mouse = io.MousePos;
    bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                   mouse.x >= pos.x && mouse.y >= pos.y && mouse.x < pos.x + size.x && mouse.y < pos.y + size.y && !ImGui::IsAnyItemHovered();
    // ImGui popups / other windows on top should block
    if (ImGui::GetTopMostPopupModal()) hovered = false;
    double mx = mouse.x - pos.x, my = mouse.y - pos.y;

    // ---- build draw context
    DrawCtx ctx;
    ctx.selection = &tab.sel;
    ctx.canvasFade = app.canvasFade;
    ctx.hover = nowSec() < app.noHoverUntil ? Sel() : tab.hover;   // screenshots: no hover highlight
    app.lastFrameHoverFree = !ctx.hover.valid();
    ctx.pickMask = defaultMask(app);
    ctx.activeSketch = app.inSketch() ? (app.sketch()->fid >= 0 ? app.sketch()->fid : -2) : -1;
    ctx.showProfiles = app.tool ? app.tool->showProfiles(app) : false;
    ctx.formEdit = app.inForm() ? 1 : -1;
    ctx.analysis = tab.analysis;
    ctx.pullDir = tab.pullDir;
    ctx.clip = tab.clip; for (int i = 0; i < 4; i++) ctx.clipPlane[i] = tab.clipPlane[i];
    ctx.doc = &app.doc();
    if (!app.doc().asmDef.is_null()) { AsmRun& r = asmRun(app.doc()); if (r.playing && r.dur > 0) { static double last = 0; double n = nowSec(), dt = n - last; last = n; if (dt > 0.25) dt = 1.0 / 60; double q = r.t + dt * r.speed / r.dur; r.solve(app.doc(), q - std::floor(q)); app.requestRedraw(); }
        if (r.on && !app.inSketch()) { ctx.poses = &r.poses; ctx.meshes = &r.meshes; } }
    ctx.lines = tab.analysisLines;
    if (app.inForm()) ctx.formEdit = -2;   // edit every form in session
    app.suppressGizmo = app.inForm() && hovered && ImGui::IsMouseDoubleClicked(0) && tab.hover.kind == PK::FormEdge;
    dl->ChannelsSplit(2);
    dl->ChannelsSetCurrent(1);
    if (app.tool) app.tool->overlay(app, dl, ctx);   // may rebuild the tool preview: fetch the display state after it
    dl->ChannelsSetCurrent(0);
    const ModelState& st = app.displayState();
    ctx.tint = app.tintBodies;
    ctx.upAxis = app.upAxis();
    // the ID buffer is needed only while the pointer is over the viewport or the API may pick, and not mid camera animation
    ctx.pickPass = (hovered || api::pending() || app.tool) && !cam.animating;

    app.renderer.render(st, cam, ctx);
    ImGui::Image((ImTextureID)(intptr_t)app.renderer.colorTexture(), size, ImVec2(0, 1), ImVec2(1, 0));
    dl->ChannelsMerge();

    // ---- gizmo (top-right)
    float g = S().gizmoSize * S().uiScale;
    ImVec2 gc(pos.x + size.x - g * 0.62f, pos.y + g * 0.62f);
    bool gizmoUsed = gizmo(app, dl, gc, g, hovered);
    // axis triad (bottom-left)
    {
        ImVec2 o(pos.x + 36 * S().uiScale, pos.y + size.y - 36 * S().uiScale);
        Quat inv = cam.rot.conj(); float L = 22 * S().uiScale;
        const char* lab[3] = {"X", "Y", "Z"}; const char* key[3] = {"axisX", "axisY", "axisZ"};
        V3 ax[3] = {V3(1, 0, 0), V3(0, 1, 0), V3(0, 0, 1)};
        for (int i = 0; i < 3; i++) { V3 q = inv.rotate(ax[i]); ImVec2 e(o.x + (float)q.x * L, o.y - (float)q.y * L); dl->AddLine(o, e, col(key[i]), 2); dl->AddText(ImVec2(e.x + 2, e.y - 7), col(key[i]), lab[i]); }
    }
    // sketch info + dims
    bool dimMouse = false;
    if (app.inSketch()) {
        sketchDims(app, dl, dimMouse);
        static int dof = 0; static int dofRev = -1;
        if (dofRev != app.sketch()->rev) { dof = app.sketch()->data.dof(); dofRev = app.sketch()->rev; }
        std::string info = app.sketch()->data.userEntCount() == 0 ? "Sketch  |  empty" : dof == 0 ? "Sketch fully constrained" : strf("Sketch  |  %d degrees of freedom", dof);
        dl->AddText(ImVec2(pos.x + 12, pos.y + 10), dof == 0 ? col("ok") : col("textDim"), info.c_str());
    }
    // the agent at work: current plan task and the last step, top left
    if (agent().active() && !app.inSketch()) {
        const Agent& ag = agent();
        std::string task; int ti = 0, n = (int)ag.plan.size(), done = 0;
        for (int i = 0; i < n; i++) { if (ag.plan[i].status == "done") done++; if (ag.plan[i].status == "active" && task.empty()) { task = ag.plan[i].title; ti = i + 1; } }
        std::string stepTxt; for (int i = (int)ag.msgs.size() - 1; i >= 0; i--) if (ag.msgs[i].kind == AgentMsg::Step) { stepTxt = ag.msgs[i].text; break; }
        std::string l1 = task.empty() ? (n ? strf("AGENT  -  plan %d / %d done", done, n) : std::string("AGENT")) : strf("AGENT  -  %d / %d  %s", ti, n, task.c_str());
        if (stepTxt.size() > 90) stepTxt = stepTxt.substr(0, 90) + "...";
        float sc2 = S().uiScale, pad = 8 * sc2;
        ImVec2 t1 = ImGui::CalcTextSize(l1.c_str()), t2 = stepTxt.empty() ? ImVec2(0, 0) : ImGui::CalcTextSize(("> " + stepTxt).c_str());
        ImVec2 o(pos.x + 12 * sc2, pos.y + 34 * sc2);
        float w = std::max(t1.x, t2.x) + 2 * pad, h = t1.y + (stepTxt.empty() ? 0 : t2.y + 3 * sc2) + 2 * pad;
        dl->AddRectFilled(o, ImVec2(o.x + w, o.y + h), col("panel", 0.88f));
        dl->AddRectFilled(o, ImVec2(o.x + 3 * sc2, o.y + h), col("accent"));
        dl->AddText(ImVec2(o.x + pad, o.y + pad), col("accent"), l1.c_str());
        if (!stepTxt.empty()) dl->AddText(ImVec2(o.x + pad, o.y + pad + t1.y + 3 * sc2), col("textDim"), ("> " + stepTxt).c_str());
    }
    if (tab.analysis) {
        const char* names[] = {"", "ZEBRA ANALYSIS", "CURVATURE MAP", "DRAFT ANALYSIS", "ISOCURVE ANALYSIS", ""};   // metal studio: a look, no label
        dl->AddText(ImVec2(pos.x + 12, pos.y + size.y - 24), col("accent"), names[tab.analysis]);
    }
    // marker rolled back warning (not while a feature is being edited: the edit moves the marker itself)
    if (app.doc().marker() < (int)app.doc().feats().size() && app.tab().editFeature < 0 && !app.inSketch())
    {
        const char* t = "History marker rolled back - drag it to the end in HISTORY";
        dl->AddText(ImVec2(pos.x + (size.x - ImGui::CalcTextSize(t).x) / 2, pos.y + size.y - 66 * S().uiScale), col("accent"), t);
    }

    // ---- navigation bar (bottom centre): home, fit, perspective, grid, origin, zoom window
    {
        float sc = S().uiScale, is = 18 * sc, pad = std::max(3.f, is * 0.16f), bw = is + pad * 2, gap = 2 * sc;
        const int n = 6;
        float w = n * bw + (n - 1) * gap + 8 * sc, h = bw + 8 * sc;
        ImVec2 bp(pos.x + (size.x - w) / 2, pos.y + size.y - h - 8 * sc);
        dl->AddRectFilled(bp, ImVec2(bp.x + w, bp.y + h), col("panel", 0.94f));
        dl->AddRect(bp, ImVec2(bp.x + w, bp.y + h), col("border"));
        ImGui::SetCursorScreenPos(ImVec2(bp.x + 4 * sc, bp.y + 4 * sc));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, 0));
        if (iconButton("##nb_home", "home", is, false, "Home view")) { app.homeView(cam); app.fitView(); }
        ImGui::SameLine();
        if (iconButton("##nb_fit", "fit", is, false, "Fit (selected objects, or everything)   F6")) app.fitView(true, true);
        ImGui::SameLine();
        if (iconButton("##nb_persp", "persp", is, cam.persp, cam.persp ? "Perspective (click for orthographic)" : "Orthographic (click for perspective)")) {
            cam.persp = !cam.persp; S().perspective = cam.persp; app.requestRedraw();
        }
        ImGui::SameLine();
        if (iconButton("##nb_grid", "grid", is, S().showGrid, "Grid on / off")) { S().showGrid = !S().showGrid; app.requestRedraw(); }
        ImGui::SameLine();
        bool ov = app.originVisible();
        if (iconButton("##nb_origin", "origin", is, ov, "Origin planes on / off")) app.setOriginVisible(!ov);
        ImGui::SameLine();
        if (iconButton("##nb_zoomw", "zoomwin", is, app.zoomWindowMode, "Zoom window: drag a box to zoom into   (Esc cancels)")) app.zoomWindowMode = !app.zoomWindowMode;
        ImGui::PopStyleVar();
        if (app.zoomWindowMode && ImGui::IsKeyPressed(ImGuiKey_Escape)) app.zoomWindowMode = false;
    }

    // ---- input
    ViewInput in;
    in.mx = mx; in.my = my; in.inside = hovered;
    in.shift = io.KeyShift; in.ctrl = io.KeyCtrl; in.alt = io.KeyAlt;
    cam.ray(mx, my, in.rayO, in.rayD);
    static bool lDown = false, dragging = false, regionSel = false, toolDrag = false, panning = false, orbiting = false, skDrag = false, zoomWin = false;
    static bool swallowRelease = false;
    static ImVec2 down; static std::vector<float> lasso;
    bool usesGizmo = app.tool && app.tool->usesGizmo();
    bool blocked = gizmoUsed || dimMouse || (usesGizmo && (ImGuizmo::IsOver() || ImGuizmo::IsUsing()));
    if (hovered && !blocked && !dragging) {
        V3 w; Sel h = app.renderer.pickAt((int)mx, (int)my, &w, std::max(3, (int)(5 * S().uiScale)));
        if (h.kind == PK::Body) h.sub = 0;
        if (!(h == tab.hover)) { tab.hover = h; app.requestRedraw(); }
        in.hasPos = app.renderer.depthAt((int)mx, (int)my, in.pos);
    } else if (!hovered && tab.hover.valid() && !dragging) { tab.hover = Sel(); app.requestRedraw(); }
    in.hover = tab.hover;

    if (hovered && !blocked) {
        // a locked view (view.lock: films, scripted screenshots) gives the camera back as soon as the user zooms or pans
        if (app.camLock && (io.MouseWheel != 0 || ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) {
            app.camLock = false; Log::info("View unlocked (it was locked by a script or film)");
        }
        // zoom
        if (io.MouseWheel != 0) { cam.zoom((S().invertZoom ? -io.MouseWheel : io.MouseWheel) * S().wheelZoomSpeed, mx, my); app.requestRedraw(); }
        // middle: pan / shift+middle: orbit
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) { if (io.KeyShift) orbiting = true; else panning = true; }
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Middle)) app.fitView();   // double-click the wheel to fit
        if (ImGui::IsMouseClicked(0)) { lDown = true; down = mouse; dragging = false; regionSel = false; toolDrag = false; skDrag = false; lasso.clear(); }
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            // right-click on a body that is not selected: select it first, so the menu acts on what is under the cursor
            const Sel hv = tab.hover;
            if (!app.tool && !app.inSketch() && !app.inForm() && hv.valid() && hv.owner >= 0 &&
                (hv.kind == PK::Body || hv.kind == PK::Face || hv.kind == PK::Edge || hv.kind == PK::Vertex)) {
                std::vector<int> cur = selectedBodyIds(app);
                if (std::find(cur.begin(), cur.end(), hv.owner) == cur.end()) app.select(Sel{PK::Body, hv.owner, 0}, false, false);
            }
            ImGui::OpenPopup("##vpctx");
        }
    }
    if (panning || orbiting) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) { panning = orbiting = false; }
        else {
            if (orbiting || (panning && io.KeyShift)) cam.orbit(io.MouseDelta.x, io.MouseDelta.y, app.worldUp(), S().orbitConstrained);
            else cam.pan(io.MouseDelta.x, io.MouseDelta.y);
            app.requestRedraw();
        }
    }
    if (app.tool && hovered && !blocked) app.tool->onMove(app, in);
    if (lDown) {
        float dd = std::hypot(mouse.x - down.x, mouse.y - down.y);
        in.dragX0 = down.x - pos.x; in.dragY0 = down.y - pos.y;
        if (!dragging && dd > 4 && ImGui::IsMouseDown(0)) {
            dragging = true;
            in.dragStart = true; in.dragging = true;
            zoomWin = false;
            if (app.zoomWindowMode) zoomWin = true;
            else if (app.tool && app.tool->onDrag(app, in)) toolDrag = true;
            else if (!app.tool && app.inSketch() && sketchDragHandler(app, in)) skDrag = true;
            else regionSel = true;
        } else if (dragging && ImGui::IsMouseDown(0)) {
            in.dragging = true;
            if (toolDrag && app.tool) app.tool->onDrag(app, in);
            if (skDrag) sketchDragHandler(app, in);
            if (regionSel && app.selectionMode == "freeform") { if (lasso.empty() || std::hypot(lasso[lasso.size() - 2] - mx, lasso.back() - my) > 3) { lasso.push_back((float)mx); lasso.push_back((float)my); } }
        }
        if (zoomWin && ImGui::IsMouseDown(0)) {
            ImGui::GetForegroundDrawList()->AddRectFilled(down, mouse, col("accent", 0.12f));
            ImGui::GetForegroundDrawList()->AddRect(down, mouse, col("accent"), 0, 0, 1.2f);
        }
        if (regionSel && ImGui::IsMouseDown(0)) {
            bool crossing = mouse.x < down.x;
            if (app.selectionMode == "freeform" && lasso.size() >= 4) {
                double sx = 0; for (size_t i = 0; i < lasso.size(); i += 2) sx += lasso[i];
                crossing = sx / (lasso.size() / 2) < lasso[0];
                std::vector<ImVec2> pts; for (size_t i = 0; i < lasso.size(); i += 2) pts.push_back(ImVec2(pos.x + lasso[i], pos.y + lasso[i + 1]));
                ImGui::GetForegroundDrawList()->AddPolyline(pts.data(), (int)pts.size(), crossing ? IM_COL32(80, 200, 120, 255) : col("accent"), ImDrawFlags_Closed, 1.5f);
            } else {
                ImU32 c = crossing ? IM_COL32(80, 200, 120, 255) : col("accent");
                ImGui::GetForegroundDrawList()->AddRectFilled(down, mouse, (c & 0x00FFFFFF) | 0x22000000);
                ImGui::GetForegroundDrawList()->AddRect(down, mouse, c, 0, 0, 1.2f);
            }
        }
        if (!ImGui::IsMouseDown(0)) {
            lDown = false;
            if (dragging) {
                if (zoomWin) {
                    // zoom so the dragged box fills the view
                    double x0 = down.x - pos.x, y0 = down.y - pos.y, rw = std::fabs(mx - x0), rh = std::fabs(my - y0);
                    V3 o, d; cam.ray((x0 + mx) / 2, (y0 + my) / 2, o, d);
                    V3 fw = cam.forward();
                    V3 hit = cam.persp ? o + d * ((cam.target - o).dot(fw) / std::max(1e-9, d.dot(fw))) : o + fw * (cam.target - o).dot(fw);
                    double f = std::max(rw / size.x, rh / size.y);
                    cam.animating = false; cam.target = hit; cam.dist = std::max(1e-3, cam.dist * std::max(0.01, f));
                    app.zoomWindowMode = false; zoomWin = false; app.requestRedraw();
                }
                else if (toolDrag) { in.dragEnd = true; if (app.tool) app.tool->onDrag(app, in); }
                else if (skDrag) { in.dragEnd = true; sketchDragHandler(app, in); }
                else if (regionSel) {
                    // left->right = window (only what lies wholly inside), right->left = crossing (anything visible it touches)
                    bool freeform = app.selectionMode == "freeform";
                    double rx0 = down.x - pos.x, ry0 = down.y - pos.y, rx1 = mx, ry1 = my;
                    if (rx0 > rx1) std::swap(rx0, rx1); if (ry0 > ry1) std::swap(ry0, ry1);
                    bool fully = mouse.x >= down.x;
                    if (freeform && lasso.size() >= 4) { double sx = 0; for (size_t i = 0; i < lasso.size(); i += 2) sx += lasso[i]; fully = sx / (lasso.size() / 2) >= lasso[0]; }
                    RegionStats rs;
                    std::set<Sel> got = freeform ? app.renderer.pickLasso(lasso, false, &rs)
                                                 : app.renderer.pickRect((int)(down.x - pos.x), (int)(down.y - pos.y), (int)mx, (int)my, false, &rs);
                    auto inRegion = [&](double x, double y) {
                        if (!freeform) return x >= rx0 && x <= rx1 && y >= ry0 && y <= ry1;
                        size_t n = lasso.size() / 2; bool c = false;
                        for (size_t i = 0, j = n - 1; i < n; j = i++) {
                            double xi = lasso[2 * i], yi = lasso[2 * i + 1], xj = lasso[2 * j], yj = lasso[2 * j + 1];
                            if (((yi > y) != (yj > y)) && (x < (xj - xi) * (y - yi) / (yj - yi + 1e-9) + xi)) c = !c;
                        }
                        return c;
                    };
                    auto ptIn = [&](double x, double y, double z) { double sx, sy; return cam.project(V3(x, y, z), sx, sy) && inRegion(sx, sy); };
                    auto pixelsInside = [&](const Sel& s) { auto it = rs.find(s); return it == rs.end() || it->second.second == 0; };
                    const ModelState& vst = app.displayState();
                    auto formOf = [&](int id) -> const FormObj* { for (auto& f : vst.forms) if (f.id == id) return &f; return nullptr; };
                    std::map<int, bool> bodyInside;   // body id -> wholly inside (window mode)
                    auto meshInside = [&](const MeshData* m) {
                        if (!m) return false;
                        size_t n = m->pos.size() / 3, step = std::max<size_t>(1, n / 200000);
                        for (size_t i = 0; i < n; i += step) if (!ptIn(m->pos[3 * i], m->pos[3 * i + 1], m->pos[3 * i + 2])) return false;
                        return true;
                    };
                    auto wholeBody = [&](int id) {
                        auto it = bodyInside.find(id); if (it != bodyInside.end()) return it->second;
                        bool r;
                        if (const Body* b = vst.body(id)) r = meshInside(b->mesh.get());
                        else if (const FormObj* f = formOf(id)) { r = true; for (int i = 0; i < f->cage.nv() && r; i++) r = ptIn(f->cage.v[3 * i], f->cage.v[3 * i + 1], f->cage.v[3 * i + 2]); if (r && f->mesh) r = meshInside(f->mesh.get()); }
                        else r = false;
                        return bodyInside[id] = r;
                    };
                    std::map<int, std::vector<std::pair<int, int>>> formEdges;
                    auto formInside = [&](const Sel& s) {
                        const FormObj* f = formOf(s.owner); if (!f) return false;
                        const FormCage& c = f->cage;
                        auto vIn = [&](int v) { return v >= 0 && v < c.nv() && ptIn(c.v[3 * v], c.v[3 * v + 1], c.v[3 * v + 2]); };
                        if (s.kind == PK::FormVert) return vIn(s.sub);
                        if (s.kind == PK::FormEdge) {
                            auto& E = formEdges[s.owner]; if (E.empty()) E = c.edges();
                            return s.sub >= 0 && s.sub < (int)E.size() && vIn(E[s.sub].first) && vIn(E[s.sub].second);
                        }
                        if (s.sub < 0 || s.sub >= (int)c.f.size()) return false;
                        for (int v : c.f[s.sub]) if (!vIn(v)) return false;
                        return true;
                    };
                    if (!io.KeyShift && !io.KeyCtrl) tab.sel.clear();
                    std::set<Sel> picked;
                    for (auto s : got) {
                        if (app.inSketch()) {
                            if (fully && !pixelsInside(s)) continue;
                            if ((s.kind == PK::SkEnt || s.kind == PK::SkPt) && s.owner == ctx.activeSketch) {
                                const SketchData& sd = app.sketch()->data;   // origin point / axes are not swept up by a window
                                if (s.kind == PK::SkEnt && sd.ent(s.sub) && sd.isOriginEnt(*sd.ent(s.sub))) continue;
                                if (s.kind == PK::SkPt && s.sub == sd.originPt) continue;
                                picked.insert(s);
                            }
                            continue;
                        }
                        if (app.inForm()) {
                            if ((s.kind == PK::FormVert || s.kind == PK::FormEdge || s.kind == PK::FormFace) && (!fully || formInside(s))) picked.insert(s);
                            else if (s.kind == PK::Body && formOf(s.owner) && (!fully || wholeBody(s.owner))) picked.insert(s);
                            continue;
                        }
                        if (s.kind == PK::Face || s.kind == PK::Edge || s.kind == PK::Vertex || s.kind == PK::Body) {
                            s = Sel{PK::Body, s.owner, 0};
                            if (fully && !wholeBody(s.owner)) continue;
                        } else if ((s.kind == PK::CPlane || s.kind == PK::CAxis || s.kind == PK::CPoint) && s.owner < 0) continue;   // origin is never swept up
                        else if (fully && !pixelsInside(s)) continue;
                        picked.insert(s);
                    }
                    for (auto& s : picked) {
                        if (io.KeyCtrl) { if (tab.sel.count(s)) tab.sel.erase(s); else tab.sel.insert(s); } else tab.sel.insert(s);
                    }
                    if (app.tool) app.tool->onSelection(app);
                    Log::debug("%s %s selection: %d items", app.selectionMode.c_str(), fully ? "window" : "crossing", (int)picked.size());
                }
            } else if (swallowRelease) {
                swallowRelease = false;   // release of a double-click that already opened a dimension
            } else if (hovered && !blocked) {
                in.clicked = true;
                bool used = app.tool && app.tool->onClick(app, in);
                if (!used && (!app.tool || app.tool->selects())) {
                    Sel h = tab.hover;
                    // in sketch mode only the active sketch is selectable as curves
                    if (h.valid()) app.select(h, io.KeyShift, io.KeyCtrl);
                    else if (!io.KeyShift && !io.KeyCtrl) app.clearSelection();
                }
            }
            dragging = false; regionSel = false; toolDrag = false; skDrag = false; lasso.clear();
        }
    }
    if (((hovered && !blocked) || app.suppressGizmo) && ImGui::IsMouseDoubleClicked(0)) {
        in.dbl = true;
        Sel h = tab.hover;
        // sketch: double-click a curve to dimension it (any time, also while a drawing tool is active)
        if (app.inSketch() && h.kind == PK::SkEnt && (!app.tool || app.tool->allowDblDim())) {
            if (app.tool) app.tool->resetDraft(app);
            if (sketchQuickDim(app, {h})) swallowRelease = true;
        }
        if (app.inForm() && h.kind == PK::FormEdge && (!app.tool || app.tool->selects())) {
            formSelectLoop(app, h, false, io.KeyShift || io.KeyCtrl);   // double-click an edge: its whole loop
            swallowRelease = true;
        }
        else if (!app.tool && !app.inSketch() && h.kind == PK::SkEnt) app.beginSketch(json(), h.owner);
        else if (!app.tool && !app.inSketch() && (h.kind == PK::Face || h.kind == PK::Edge || h.kind == PK::Body)) {
            app.select(Sel{PK::Body, h.owner, 0}, io.KeyShift, false);
            app.revealBody = h.owner; S().showBrowser = true;   // show it in the browser
            swallowRelease = true;                                 // the release must not re-select the face / edge
        }
    }
    app.input = in;
    contextMenu(app);
    // hover tooltip
    if (hovered && tab.hover.valid() && !dragging && !app.tool && io.MouseDelta.x == 0 && io.MouseDelta.y == 0) {
        static double still = 0; still += app.frameTime;
    }
    ImGui::End();
}

} // namespace ui
} // namespace c4d
