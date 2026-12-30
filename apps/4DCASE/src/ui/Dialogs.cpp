// 4D CASE — Settings (appearance, colours, panels, toolbox, keys, integrations,
// presets zip, reset), About, Scripts & Add-ins, Bill of Materials, Manage
// Materials, 2D drawing export.
#include "ui/UI.h"
#include "ui/suite/C4dSuite.h"
#include "core/Orient.h"
#include "app/App.h"
#include "core/Log.h"
#include "core/Paths.h"
#include "core/Util.h"
#include "core/Work.h"
#include "core/Zip.h"
#include "api/Api.h"
#include "app/Drive.h"
#include "app/McMaster.h"
#include "rec/Recorder.h"
#include "imgui_internal.h"
#include "io/IO.h"
#include "kernel/Assembly.h"
#include "kernel/Measure.h"
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <Bnd_Box.hxx>
#include <BRepBndLib.hxx>

namespace c4d {
namespace ui {

static void sectionTitle(const char* t) { ImGui::Spacing(); ImGui::TextColored(colv("accent"), "%s", t); ImGui::Separator(); }

void backgroundEditor() {
    Settings& s = S();
    float u = S().uiScale;
    if (ImGui::RadioButton("Theme", s.bgMode == 0)) s.bgMode = 0;
    ImGui::SameLine();
    if (ImGui::RadioButton("Solid", s.bgMode == 1)) s.bgMode = 1;
    ImGui::SameLine();
    if (ImGui::RadioButton("Gradient", s.bgMode == 2)) s.bgMode = 2;
    ImGuiColorEditFlags fl = ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_DisplayRGB;
    auto edit = [&](const char* label, Col& c) {
        float v[3] = {c.r, c.g, c.b};
        ImGui::SetNextItemWidth(220 * u);
        if (ImGui::ColorEdit3(label, v, fl)) c = Col{v[0], v[1], v[2], 1};
    };
    if (s.bgMode == 0) ImGui::TextDisabled("The theme's own gradient (SETTINGS > Colors: Viewport top / bottom)");
    else if (s.bgMode == 1) edit("Color##bg", s.bgTop);
    else { edit("Top##bg", s.bgTop); edit("Bottom##bg", s.bgBottom); }
    struct P { const char* name; int mode; unsigned top, bot; };
    static const P presets[] = {{"Black", 1, 0x000000, 0x000000}, {"White", 1, 0xFFFFFF, 0xFFFFFF}, {"Studio", 2, 0x3B3E44, 0x17181B},
                                {"Paper", 2, 0xF7F7F5, 0xCCCED4}, {"Midnight", 2, 0x1A2138, 0x03050D}, {"Sky", 2, 0x8CADD9, 0xEDF2F7}};
    auto hexc = [](unsigned v) { return Col{((v >> 16) & 255) / 255.f, ((v >> 8) & 255) / 255.f, (v & 255) / 255.f, 1}; };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int i = 0; i < 6; i++) {
        const P& p = presets[i];
        if (i) ImGui::SameLine();
        ImGui::PushID(i);
        ImVec2 a = ImGui::GetCursorScreenPos();
        float w = 46 * u, h = 30 * u;
        if (ImGui::InvisibleButton("##bgp", ImVec2(w, h))) { s.bgMode = p.mode; s.bgTop = hexc(p.top); s.bgBottom = hexc(p.bot); }
        bool hv = ImGui::IsItemHovered();
        if (hv) ImGui::SetTooltip("%s", p.name);
        auto c32 = [](unsigned v) { return IM_COL32((v >> 16) & 255, (v >> 8) & 255, v & 255, 255); };
        dl->AddRectFilledMultiColor(a, ImVec2(a.x + w, a.y + h), c32(p.top), c32(p.top), c32(p.bot), c32(p.bot));
        dl->AddRect(a, ImVec2(a.x + w, a.y + h), hv ? col("accent") : col("border"), 0, 0, hv ? 2.f : 1.f);
        ImGui::PopID();
    }
}

static bool exportPreset(const std::string& path) {
    std::vector<ZipEntry> z;
    z.push_back({"manifest.json", json{{"app", "4D CASE"}, {"version", C4D_VERSION}, {"date", timeStamp()}, {"studio", "13STUDIO"}}.dump(2)});
    z.push_back({"settings.json", S().toJson().dump(2)});
    size_t n = 0; const char* ini = ImGui::SaveIniSettingsToMemory(&n);
    z.push_back({"layout.ini", std::string(ini, n)});
    return zipWrite(path, z);
}
static bool importPreset(App& app, const std::string& path) {
    std::vector<ZipEntry> z; std::string err;
    if (!zipRead(path, z, &err)) { Log::error("preset: %s", err.c_str()); return false; }
    bool own = true;
    if (auto* s = zipFind(z, "settings.json")) { try {
            json j = json::parse(s->data), m = json::object(), all = S().toJson();
            if (auto* q = zipFind(z, "manifest.json")) m = json::parse(q->data);
            own = m.value("app", std::string("4D CASE")) == "4D CASE";
            if (own) S().fromJson(j); else { all.update(c4dui::presetLook(j)); S().fromJson(all); }      // from another app: only colors, sizes and keys
        } catch (std::exception& e) { Log::error("preset settings: %s", e.what()); return false; } }
    if (auto* l = own ? zipFind(z, "layout.ini") : nullptr) { std::string ini = l->data; app.pendingLayoutReset = [ini] { ImGui::LoadIniSettingsFromMemory(ini.c_str(), ini.size()); }; }
    applyStyle();
    S().save(Paths::settingsFile());
    Log::info("Preset imported from %s", path.c_str());
    return true;
}

// ---------------------------------------------------------------- Settings > Keyboard
// Click a shortcut, press the new key (with Ctrl / Shift / Alt if wanted). Esc cancels, x clears, the arrow restores the
// default. Keys used twice in the same context are flagged.
static std::string g_capture;   // keymap id waiting for a key

static std::string captureKey() {
    ImGuiIO& io = ImGui::GetIO();
    for (auto& n : keyNames()) {
        ImGuiKey k = (ImGuiKey)n.second;
        if (k == ImGuiKey_Escape || k == ImGuiKey_Enter || k == ImGuiKey_Tab || !ImGui::IsKeyPressed(k, false)) continue;   // fixed keys
        std::string s;
        if (io.KeyCtrl) s += "Ctrl+";
        if (io.KeyShift) s += "Shift+";
        if (io.KeyAlt) s += "Alt+";
        return s + n.first;
    }
    return "";
}

static void keyboardPage(App& app) {
    float sc = S().uiScale;
    struct Row { std::string id, label, ctx, def, cur; bool tool; };
    std::vector<Row> rows;
    for (auto& a : appShortcuts()) rows.push_back({a.id, a.label, "Application", a.def, appKey(a.id), false});
    for (auto& d : toolDefs()) rows.push_back({d.id, d.label, d.ws, d.key, toolHotkeyLabel(d), true});
    // conflicts: application keys are global; tool keys clash within the sketch or within the model workspaces
    auto ctxOf = [](const Row& r) { return r.ctx == "Application" ? 0 : r.ctx == "SKETCH" ? 1 : 2; };
    auto clash = [&](const Row& r) {
        std::string who;
        if (r.cur.empty()) return who;
        for (auto& o : rows) {
            if (&o == &r || o.cur.empty() || lower(o.cur) != lower(r.cur)) continue;
            int a = ctxOf(r), b = ctxOf(o);
            if (a == 0 || b == 0 || a == b) { if (!who.empty()) who += ", "; who += o.label; }
        }
        return who;
    };

    sectionTitle("KEYBOARD SHORTCUTS");
    ImGui::TextDisabled("Click a shortcut and press the new key (Ctrl / Shift / Alt allowed). Esc cancels.");
    static char filter[64] = "";
    ImGui::SetNextItemWidth(220 * sc); ImGui::InputTextWithHint("##f", "filter commands or keys", filter, sizeof filter);
    ImGui::SameLine();
    if (ImGui::Button("Reset all shortcuts")) app.ask("RESET SHORTCUTS", "Restore every shortcut to its default?", {"Reset", "Cancel"}, [](int b) { if (b == 0) S().keymap.clear(); });
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("Fixed: Esc cancel / leave sketch  |  Enter OK / repeat last command  |  Tab next typed field  |  middle mouse pan, Shift+middle orbit, wheel zoom");
    ImGui::PopTextWrapPos();

    // key capture for the row being edited
    app.capturingKey = !g_capture.empty();
    if (!g_capture.empty()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) g_capture.clear();
        else {
            std::string k = captureKey();
            if (!k.empty()) {
                std::string def;
                for (auto& r : rows) if (r.id == g_capture) def = r.def;
                if (k == def) S().keymap.erase(g_capture); else S().keymap[g_capture] = k;
                g_capture.clear();
            }
        }
    }

    ImGui::BeginChild("##keys", ImVec2(0, 0), ImGuiChildFlags_Borders);
    std::string f = lower(filter), lastCtx;
    if (ImGui::BeginTable("##kt", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Command", ImGuiTableColumnFlags_WidthStretch, 1.6f);
        ImGui::TableSetupColumn("Shortcut", ImGuiTableColumnFlags_WidthFixed, 150 * sc);
        ImGui::TableSetupColumn("##act", ImGuiTableColumnFlags_WidthFixed, 52 * sc);
        ImGui::TableSetupColumn("##note", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        for (auto& r : rows) {
            if (f[0] && lower(r.label).find(f) == std::string::npos && lower(r.cur).find(f) == std::string::npos && lower(r.ctx).find(f) == std::string::npos) continue;
            if (r.ctx != lastCtx) {
                lastCtx = r.ctx;
                ImGui::TableNextRow(); ImGui::TableSetColumnIndex(0);
                ImGui::TextColored(colv("accent"), "%s", r.ctx.c_str());
            }
            ImGui::TableNextRow();
            ImGui::PushID(r.id.c_str());
            ImGui::TableSetColumnIndex(0); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(r.label.c_str());
            ImGui::TableSetColumnIndex(1);
            bool cap = g_capture == r.id;
            if (cap) { ImGui::PushStyleColor(ImGuiCol_Button, colv("accent", 0.85f)); ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1)); }
            std::string lbl = cap ? std::string("press a key...") : r.cur.empty() ? std::string("-") : r.cur;
            if (ImGui::Button((lbl + "##k").c_str(), ImVec2(-1, 0))) g_capture = cap ? std::string() : r.id;
            if (cap) ImGui::PopStyleColor(2);
            ImGui::TableSetColumnIndex(2);
            bool overridden = S().keymap.count(r.id) > 0;
            if (!r.cur.empty()) { if (ImGui::SmallButton("x")) { S().keymap[r.id] = ""; if (cap) g_capture.clear(); } if (ImGui::IsItemHovered()) ImGui::SetTooltip("No shortcut"); }
            if (overridden) { if (!r.cur.empty()) ImGui::SameLine(); if (ImGui::SmallButton("<")) S().keymap.erase(r.id); if (ImGui::IsItemHovered()) ImGui::SetTooltip("Default: %s", r.def.empty() ? "none" : r.def.c_str()); }
            ImGui::TableSetColumnIndex(3);
            std::string c = clash(r);
            if (!c.empty()) { ImGui::AlignTextToFramePadding(); ImGui::TextColored(colv("error"), "also: %s", c.c_str()); }
            else if (r.tool && !r.cur.empty() && r.ctx != "SKETCH") ImGui::TextDisabled("%s", "");
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
}

static void settingsPage(App& app, const std::string& pg, bool& restyle);   // one page, drawn inside the shared window
void settingsWindow(App& app) {
    syncLook();
    static bool restyle;
    restyle = false;
    static c4dui::SettingsUi ui;
    if (ui.pages.empty())
        for (const char* n : {"General", "Control", "Appearance", "Colors", "Recorder", "Panels", "Toolbox", "Keyboard", "Presets"}) {
            const std::string pg = n;
            ui.pages.push_back({pg, [&app, pg] { settingsPage(app, pg, restyle); }});
        }
    if (app.settingsPage != "Keyboard") { g_capture.clear(); app.capturingKey = false; }
    ui.page = app.settingsPage;
    c4dui::settingsWindow(&app.showSettings, ui);
    app.settingsPage = ui.page;
    if (restyle) applyStyle();
    static double lastSave = 0;
    if (nowSec() - lastSave > 2) { S().save(Paths::settingsFile()); lastSave = nowSec(); }
}

static void settingsPage(App& app, const std::string& pg, bool& restyle) {
    if (pg == "General") {
        sectionTitle("UNITS & MODELING");
        const char* units[] = {"mm", "cm", "m", "in", "ft"}; int u = 0; for (int i = 0; i < 5; i++) if (S().units == units[i]) u = i;
        if (ImGui::Combo("Default units", &u, units, 5)) S().units = units[u];
        sliderInt("Display precision", &S().displayPrecision, 0, 6);
        ImGui::InputInt("Undo steps", &S().undoLimit); S().undoLimit = std::max(1, std::min(10000, S().undoLimit));
        { float q = (float)S().meshQuality; if (sliderFloat("Mesh display quality", &q, 0, 1)) S().meshQuality = q; }
        ImGui::Checkbox("Smooth imported meshes (OBJ, STL, FBX)", &S().meshSmooth);
        if (S().meshSmooth) { float q = (float)S().meshAngle; if (sliderFloat("Keep edges sharper than (degrees)", &q, 5, 90)) S().meshAngle = std::round(q); }
        sectionTitle("START");
        ImGui::TextDisabled("Manual, Claude or an open source model: page Control.");
        ImGui::TextDisabled("File > Tutorial shows the tour any time.");
        sectionTitle("NAVIGATION");
        const char* ups[] = {"X up", "Y up", "Z up"};
        const char ax[] = {'X', 'Y', 'Z'};
        int up = normAxis(S().upAxis) == 'X' ? 0 : normAxis(S().upAxis) == 'Y' ? 1 : 2;
        if (ImGui::Combo("Default modeling orientation", &up, ups, 3)) S().upAxis = std::string(1, ax[up]);
        int cur = app.upAxis() == 'X' ? 0 : app.upAxis() == 'Y' ? 1 : 2;
        if (ImGui::Combo("This design's orientation", &cur, ups, 3)) app.setOrientation(ax[cur]);
        ImGui::Checkbox("Constrained orbit (turntable)", &S().orbitConstrained);
        ImGui::Checkbox("Invert wheel zoom (wheel up zooms out)", &S().invertZoom);
        sliderFloat("Wheel zoom sensitivity", &S().wheelZoomSpeed, 0.1f, 5.0f, "%.2fx");
        if (ImGui::Checkbox("Perspective camera", &S().perspective)) for (auto& t : app.tabs) t->cam.persp = S().perspective;
        sectionTitle("MOVE / ROTATE GIZMO");
        {
            static const float mv[] = {0.1f, 0.5f, 1, 2, 5, 10, 20, 50, 100};
            static const char* mvl[] = {"0.1 mm", "0.5 mm", "1 mm", "2 mm", "5 mm", "10 mm", "20 mm", "50 mm", "100 mm"};
            int mi = 2; for (int i = 0; i < 9; i++) if (std::fabs(S().moveStep - mv[i]) < std::fabs(S().moveStep - mv[mi])) mi = i;
            if (ImGui::Combo("Shift move step", &mi, mvl, 9)) S().moveStep = mv[mi];
            static const float rv[] = {1, 5, 10, 15, 30, 45, 60, 90};
            static const char* rvl[] = {"1 deg", "5 deg", "10 deg", "15 deg", "30 deg", "45 deg", "60 deg", "90 deg"};
            int ri = 3; for (int i = 0; i < 8; i++) if (std::fabs(S().rotateStep - rv[i]) < std::fabs(S().rotateStep - rv[ri])) ri = i;
            if (ImGui::Combo("Shift rotate step", &ri, rvl, 8)) S().rotateStep = rv[ri];
            ImGui::TextDisabled("M move / R rotate (one gizmo): drag an arrow or plane to move, a ring to rotate; hold Shift for steps.");
        }
        ImGui::TextDisabled("Orbit: Shift + middle drag  |  Pan: middle drag  |  Zoom: wheel  |  Fit: F6");
        sectionTitle("AGENT");
        ImGui::SliderFloat("Step tempo", &S().agentTempo, 0.0f, 5.0f, S().agentTempo <= 0 ? "full speed" : "%.1f s");
        ImGui::TextDisabled("Pause between the design steps the agent builds, so each step can be watched (0 = full speed).");
        ImGui::Checkbox("Camera follows the build", &S().agentFollow);
        sectionTitle("CLAUDE SESSION");
        ImGui::Checkbox("Record the screen during a Claude session", &S().driveRecord);
        ImGui::Checkbox("Show clicks and keys while Claude drives", &S().drivePresent);
        {
            // bridge folder: type / paste a path or Browse; the mark shows whether the route works (refreshed every second)
            static char fb[512]; static bool init = false;
            static drive::Probe pr; static double lastProbe = -10;
            if (!init) { snprintf(fb, sizeof fb, "%s", S().driveFolder.c_str()); init = true; }
            float bw = ImGui::CalcTextSize("Browse...").x + ImGui::GetStyle().FramePadding.x * 2;
            ImGui::SetNextItemWidth(std::max(120.f, ImGui::CalcItemWidth() - bw - ImGui::GetStyle().ItemSpacing.x));
            if (ImGui::InputTextWithHint("##bridge", "bridge in the work folder", fb, sizeof fb)) { S().driveFolder = fb; lastProbe = -10; }
            ImGui::SameLine();
            if (ImGui::Button("Browse...")) {
                std::string f = drive::pickFolder("Bridge folder for the Claude session (a folder Claude can open)");
                if (!f.empty()) { snprintf(fb, sizeof fb, "%s", f.c_str()); S().driveFolder = f; lastProbe = -10; }
            }
            ImGui::SameLine(); ImGui::TextUnformatted("Bridge folder");
            if (nowSec() - lastProbe > 1.0) { pr = drive::probe(S().driveFolder); lastProbe = nowSec(); }
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImVec2 p = ImGui::GetCursorScreenPos(); float h = ImGui::GetTextLineHeight(), r = h * 0.42f; ImVec2 c(p.x + r + 1, p.y + h / 2);
            ImU32 cc = pr.state == 2 ? col("ok") : pr.state == 1 ? col("accent") : col("error");
            dl->AddCircleFilled(c, r, cc);
            if (pr.state > 0) { dl->AddLine(ImVec2(c.x - r * 0.5f, c.y), ImVec2(c.x - r * 0.1f, c.y + r * 0.42f), IM_COL32(255, 255, 255, 255), 2); dl->AddLine(ImVec2(c.x - r * 0.1f, c.y + r * 0.42f), ImVec2(c.x + r * 0.55f, c.y - r * 0.45f), IM_COL32(255, 255, 255, 255), 2); }
            else { dl->AddLine(ImVec2(c.x - r * 0.45f, c.y - r * 0.45f), ImVec2(c.x + r * 0.45f, c.y + r * 0.45f), IM_COL32(255, 255, 255, 255), 2); dl->AddLine(ImVec2(c.x + r * 0.45f, c.y - r * 0.45f), ImVec2(c.x - r * 0.45f, c.y + r * 0.45f), IM_COL32(255, 255, 255, 255), 2); }
            ImGui::Dummy(ImVec2(2 * r + 6, h)); ImGui::SameLine();
            ImGui::TextColored(pr.state == 2 ? colv("ok") : pr.state == 1 ? colv("text") : colv("error"), "%s", pr.text.c_str());
            ImGui::SameLine(); ImGui::TextDisabled("(%s)", drive::folder().c_str());
        }
        ImGui::TextDisabled("Claude reaches 4D CASE through this folder (messages, actions, screenshots); it must be one Claude can\n"
                            "open (the first time, Claude asks you to allow it). With MCP it is a folder inside the work folder, and session videos go to videos beside it.\n"
                            "While Claude drives: Esc stops it, P pauses, shaking the mouse hard pauses.");
    } else if (pg == "Appearance") {
        sectionTitle("THEME");
        int th = S().theme == "light" ? 1 : 0;
        if (ImGui::RadioButton("Dark", th == 0)) { S().theme = "dark"; restyle = true; } ImGui::SameLine();
        if (ImGui::RadioButton("Light", th == 1)) { S().theme = "light"; restyle = true; }
        sectionTitle("SIZES");
        {
            // UI scale: fixed steps only
            static const float steps[] = {1.0f, 1.25f, 1.5f, 1.75f, 2.0f, 2.25f, 2.5f, 3.0f};
            static const char* labels[] = {"100%", "125%", "150%", "175%", "200%", "225%", "250%", "300%"};
            int cur = 0;
            for (int i = 0; i < 8; i++) if (std::fabs(S().uiScale - steps[i]) < std::fabs(S().uiScale - steps[cur])) cur = i;
            if (ImGui::Combo("UI scale", &cur, labels, 8)) { S().uiScale = steps[cur]; restyle = true; }
        }
        restyle |= sliderFloat("Font size", &S().fontSize, 10, 26, "%.0f px");
        sliderFloat("Toolbar icon size", &S().iconSize, 16, 48, "%.0f px");
        sliderFloat("Vertex size", &S().vertexSize, 2, 16, "%.1f px");
        sliderFloat("Edge width", &S().edgeWidth, 0.5f, 5, "%.1f px");
        sliderFloat("Sketch line width", &S().sketchLineWidth, 0.5f, 6, "%.1f px");
        sliderFloat("View cube size", &S().gizmoSize, 60, 220, "%.0f px");
        sliderFloat("Grid opacity", &S().gridOpacity, 0, 1);
        ImGui::Checkbox("Show grid", &S().showGrid);
        sectionTitle("SECTION VIEWS");
        cutStyleCombo();
        sectionTitle("VIEWPORT BACKGROUND");
        backgroundEditor();
    } else if (pg == "Colors") {
        sectionTitle(S().theme == "light" ? "LIGHT PALETTE" : "DARK PALETTE");
        Palette& P = S().pal();
        for (auto& k : Palette::keys()) {
            Col& c = P.c[k.first];
            float v[4] = {c.r, c.g, c.b, c.a};
            if (ImGui::ColorEdit4(k.second.c_str(), v, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar)) { c = Col{v[0], v[1], v[2], v[3]}; restyle = true; }
        }
        if (ImGui::Button("Reset palette")) { if (S().theme == "light") S().light = Palette::lightDefault(); else S().dark = Palette::darkDefault(); restyle = true; }
    } else if (pg == "Panels") {
        c4dui::panelsPage({{"Browser", &S().showBrowser}, {"History / Timeline", &S().showTimeline}, {"Agent", &S().showStatus}, {"Command dialog", &S().showCommandDialog}},
                          [&app] { app.pendingLayoutReset = [&app] { ImGui::ClearIniSettings(); app.requestRedraw(); }; });
    } else if (pg == "Toolbox") {
        sectionTitle("SHORTCUT AREA");
        if (sliderInt("Default shortcuts per group", &S().shortcutsPerGroup, 0, 12)) {}
        c4dui::note("Drag tools from a group's dropdown onto the icon row to pin them; drag an icon out of the toolbar to unpin. Unchecked tools are hidden everywhere.");
        if (ImGui::Button("Reset toolbox")) { S().pinned.clear(); S().hiddenTools.clear(); }
        for (const char* ws : {"SOLID", "SURFACE", "FORM", "SKETCH"}) {
            if (!ImGui::TreeNode(ws)) continue;
            for (auto& g : toolGroups(ws)) {
                if (!ImGui::TreeNode((std::string(ws) + "/" + g).c_str(), "%s", g.c_str())) continue;
                std::string key = std::string(ws) + "/" + g;
                auto& pins = S().pinned[key];
                if (pins.empty()) pins = defaultPinned(key);
                for (auto& d : toolDefs()) {
                    if (d.ws != ws || d.group != g) continue;
                    bool vis = !S().hiddenTools.count(d.id);
                    ImGui::PushID(d.id.c_str());
                    if (ImGui::Checkbox("##v", &vis)) { if (vis) S().hiddenTools.erase(d.id); else S().hiddenTools.insert(d.id); }
                    ImGui::SameLine();
                    bool pin = std::find(pins.begin(), pins.end(), d.id) != pins.end();
                    if (ImGui::Checkbox("pin", &pin)) { if (pin) pins.push_back(d.id); else pins.erase(std::remove(pins.begin(), pins.end(), d.id), pins.end()); }
                    ImGui::SameLine();
                    ImGui::Text("%s%s", d.label.c_str(), d.implemented ? "" : "   (planned)");
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }
            ImGui::TreePop();
        }
    } else if (pg == "Keyboard") {
        keyboardPage(app);
    } else if (pg == "Control") {
        controlPage(app);
    } else if (pg == "Recorder") {
        sectionTitle("SCREEN RECORDER");
        sliderInt("Frames per second", &S().recFps, 2, 30);
        sliderInt("JPEG quality", &S().recQuality, 20, 95);
        if (ImGui::Button(Recorder::active() ? "Stop recording" : "Start recording")) { if (Recorder::active()) Recorder::stop(); else Recorder::start(Paths::videos()); }
        ImGui::SameLine(); if (ImGui::Button("Open temp/video")) plat::openFolder(Paths::videos());
        ImGui::TextDisabled("Records the full screen (MJPEG .avi) plus a .events.jsonl log of commands and\nerrors, so sessions can be reviewed later to find bugs and UX improvements.");
    } else if (pg == "Presets") {
        static c4dui::PresetUi P;
        P.exportFile = [] { std::string p = plat::saveDialog("4D CASE preset|*.zip", "4DCASE_preset.zip", "Export preset"); if (!p.empty() && exportPreset(p)) Log::info("Preset exported to %s", p.c_str()); };
        P.importFile = [&app] { std::string p = plat::openDialog("4D CASE preset|*.zip", "Import preset"); if (!p.empty()) importPreset(app, p); };
        P.reset = [&app, &restyle] { S().reset(); S().uiScale = c4dui::snapScale(plat::dpiScale()); restyle = true; app.pendingLayoutReset = [] { ImGui::ClearIniSettings(); }; S().save(Paths::settingsFile()); Log::info("All settings reset to defaults"); };
        c4dui::presetsPage(P);
    }
}

void addinsWindow(App& app) {
    ImGui::SetNextWindowSize(ImVec2(560 * S().uiScale, 420 * S().uiScale), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("SCRIPTS AND ADD-INS", &app.showAddins, ImGuiWindowFlags_NoDocking)) { ImGui::End(); return; }
    ImGui::TextDisabled("Python add-ins live in %s — each folder has manifest.json + main.py.", Paths::addins().c_str());
    if (ImGui::Button("Open folder")) plat::openFolder(Paths::addins());
    ImGui::SameLine();
    static char newName[64] = "MyAddin";
    ImGui::SetNextItemWidth(140 * S().uiScale); ImGui::InputText("##nn", newName, sizeof newName); ImGui::SameLine();
    ImGui::BeginDisabled(c4dfolder::on());      // it writes into the program folder
    const bool make = ImGui::Button("Create from template");
    ImGui::EndDisabled();
    if (c4dfolder::on()) ImGui::TextDisabled("With MCP the app writes only into the work folder. New add-ins are made in manual mode.");
    if (make) {
        std::string dir = Paths::addins() + "/" + newName; std::error_code ec; fs::create_directories(P(dir), ec);
        writeFile(dir + "/manifest.json", json{{"name", newName}, {"description", "My 4D CASE add-in"}, {"entry", "main.py"}, {"autostart", false}}.dump(2));
        writeFile(dir + "/main.py", "\"\"\"4D CASE add-in.\"\"\"\nimport case4d\n\napp = case4d.connect()\napp.log(text=\"hello from " + std::string(newName) + "\")\napp.box(w=30, d=20, h=10)\napp.fillet(r=2)\n");
        Log::info("Add-in template created in %s", dir.c_str());
    }
    ImGui::Separator();
    std::error_code ec;
    if (ImGui::BeginTable("##addins", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn("Name"); ImGui::TableSetupColumn("Description"); ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 120 * S().uiScale);
        ImGui::TableHeadersRow();
        for (auto& e : fs::directory_iterator(P(Paths::addins()), ec)) {
            if (!e.is_directory()) continue;
            std::string name = U8(e.path().filename()), desc, mf;
            if (readFile(U8(e.path()) + "/manifest.json", mf)) { try { auto j = json::parse(mf); desc = j.value("description", std::string()); } catch (...) {} }
            ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextUnformatted(name.c_str());
            ImGui::TableNextColumn(); ImGui::TextDisabled("%s", desc.c_str());
            ImGui::TableNextColumn(); ImGui::PushID(name.c_str());
            bool running = false; for (auto& p : app.processes) if (p->name == name) running = true;
            if (running) { if (ImGui::SmallButton("Stop")) for (auto& p : app.processes) if (p->name == name) p->kill(); }
            else if (ImGui::SmallButton("Run")) app.call("addin.run", {{"name", name}});
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (!app.processes.empty()) {
        ImGui::Separator(); ImGui::TextDisabled("Running processes");
        for (auto& p : app.processes) { ImGui::BulletText("%s", p->name.c_str()); ImGui::SameLine(); ImGui::PushID(p.get()); if (ImGui::SmallButton("kill")) p->kill(); ImGui::PopID(); }
    }
    ImGui::End();
}

// SOLID > ASSEMBLE > Motion: play the studies of an assembly, move its driven joints by hand, look at joint values and clashes
void motionWindow(App& app) {
    float sc = S().uiScale; ImGui::SetNextWindowSize(ImVec2(400 * sc, 560 * sc), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("MOTION", &app.showMotion, ImGuiWindowFlags_NoDocking)) { ImGui::End(); return; }
    Document& d = app.doc();
    if (d.asmDef.is_null()) { ImGui::TextWrapped("This design has no joints yet. Components, joints, gear ratios and motion studies are set with the command asm.set (docs/ASSEMBLY.md), by a script or by Claude."); ImGui::End(); return; }
    AsmRun& r = asmRun(d); static json res; static double resT = -1; static int resDoc = -1; if (resDoc != d.uid) { res = json(); resDoc = d.uid; }
    if (!r.error.empty()) ImGui::TextColored(colv("error"), "%s", r.error.c_str());
    // study and play bar
    sectionTitle("MOTION STUDY"); ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##study", r.study.empty() ? "Move by hand" : r.study.c_str())) {
        if (ImGui::Selectable("Move by hand", r.study.empty())) { r.playing = false; r.study.clear(); r.solve(d, 0); app.requestRedraw(); }
        if (d.asmDef.contains("studies")) for (auto& kv : d.asmDef["studies"].items()) if (ImGui::Selectable(kv.key().c_str(), kv.key() == r.study)) { r.study = kv.key(); r.manual.clear(); r.solve(d, 0); r.playing = true; app.requestRedraw(); }
        ImGui::EndCombo(); }
    uiMark("motion.study");
    float bw = (ImGui::GetContentRegionAvail().x - 2 * ImGui::GetStyle().ItemSpacing.x) / 3; ImGui::BeginDisabled(r.study.empty());
    if (ImGui::Button(r.playing ? "Pause" : "Play", ImVec2(bw, 0))) { r.playing = !r.playing; app.requestRedraw(); } uiMark("motion.play"); ImGui::SameLine();
    if (ImGui::Button("To start", ImVec2(bw, 0))) { r.playing = false; r.solve(d, 0); app.requestRedraw(); } ImGui::EndDisabled(); ImGui::SameLine();
    if (ImGui::Button("Modelled pose", ImVec2(bw, 0))) { r.playing = false; r.manual.clear(); r.study.clear(); r.home(); app.requestRedraw(); } uiMark("motion.home");
    float lw = 92 * sc; auto row = [&](const char* n) { ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(n); ImGui::SameLine(lw); ImGui::SetNextItemWidth(-1); };
    if (!r.study.empty()) { float t = float(r.t * r.dur), sp = (float)r.speed; row("Time"); if (sliderFloat("##time", &t, 0, (float)r.dur, "%.2f s")) { r.playing = false; r.solve(d, t / r.dur); app.requestRedraw(); } uiMark("motion.time"); row("Speed"); if (sliderFloat("##speed", &sp, 0.05f, 4, "%.2f x")) r.speed = sp; }
    // driven joints
    sectionTitle("DRIVEN JOINTS"); bool moved = false;
    for (size_t i = 0; i < r.joints.size(); i++) { auto& j = r.joints[i]; if (!j.drv) continue; ImGui::PushID((int)i); bool rot = j.type == AsmRun::Rev; float v = (float)r.value((int)i), lo = j.lim ? (float)j.lo : rot ? -180.f : -10.f, hi = j.lim ? (float)j.hi : rot ? 180.f : 10.f;
        ImGui::AlignTextToFramePadding(); bool hand = r.manual.count(j.name) > 0; ImGui::TextColored(hand ? colv("accent") : colv("text"), "%s", j.name.c_str()); ImGui::SameLine(150 * sc); ImGui::SetNextItemWidth(-1);
        if (sliderFloat("##v", &v, lo, hi, rot ? "%.1f deg" : "%.2f mm")) { r.manual[j.name] = v; r.playing = false; moved = true; } uiMark("motion.joint." + j.name); ImGui::PopID(); }
    if (moved) { r.solve(d, r.t); app.requestRedraw(); }
    if (!r.manual.empty() && ImGui::Button("Release all")) { r.manual.clear(); r.solve(d, r.t); app.requestRedraw(); }
    // state
    sectionTitle("STATE"); int moving = 0; for (auto& c : r.comps) moving += !c.ground;
    ImGui::Text("%d moving groups, %d joints, %d ratios, %d belts", moving, (int)r.joints.size(), (int)r.couples.size(), (int)r.belts.size());
    bool good = r.worst < 1e-3; ImGui::TextColored(good ? colv("text") : colv("error"), good ? "All joints closed" : "Joint %s is open by %.3f mm", r.worstName.c_str(), r.worst);
    if (ImGui::Button("Check clashes in this pose")) { r.playing = false; double t0 = nowSec(); res = api::call(app, "asm.check", json{{"skip", json::array({"group:*screws"})}}); resT = nowSec() - t0; } uiMark("motion.check"); 
    if (res.is_object()) { const json& q = res.contains("result") ? res["result"] : res; if (q.contains("clashes")) { ImGui::Text("%d pairs checked in %.1f s, %d clashes", q.value("pairs", 0), resT, (int)q["clashes"].size());
        for (auto& c : q["clashes"]) { double v = c.value("vol", 0.0); if (c.contains("depth")) ImGui::BulletText("%s / %s: %.2f mm deep", c["a"].get<std::string>().c_str(), c["b"].get<std::string>().c_str(), c.value("depth", 0.0)); else if (v < 0) ImGui::BulletText("%s / %s: not decided", c["a"].get<std::string>().c_str(), c["b"].get<std::string>().c_str()); else ImGui::BulletText("%s / %s: %.2f mm3", c["a"].get<std::string>().c_str(), c["b"].get<std::string>().c_str(), v); } } }
    if (ImGui::CollapsingHeader("All joints")) if (ImGui::BeginTable("##joints", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders)) {
        ImGui::TableSetupColumn("Joint"); ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 62 * sc); ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, 84 * sc); ImGui::TableHeadersRow();
        static const char* tn[] = {"fixed", "revolute", "slide", "cylinder", "ball", "planar", "inline", "pin"};
        for (size_t i = 0; i < r.joints.size(); i++) { auto& j = r.joints[i]; ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextUnformatted(j.name.c_str()); ImGui::TableNextColumn(); ImGui::TextDisabled("%s", tn[(int)j.type]); ImGui::TableNextColumn(); if (j.type == AsmRun::Rev) ImGui::Text("%.1f deg", r.value((int)i)); else if (j.type == AsmRun::Slide || j.type == AsmRun::Cyl) ImGui::Text("%.2f mm", r.value((int)i)); }
        ImGui::EndTable(); }
    ImGui::End();
}

void paramsWindow(App& app) {
    float sc = S().uiScale;
    ImGui::SetNextWindowSize(ImVec2(460 * sc, 380 * sc), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("PARAMETERS", &app.showParams, ImGuiWindowFlags_NoDocking)) { ImGui::End(); return; }
    ImGui::TextDisabled("User parameters. Feature values can use them: WB/2, rim_d + 2*84, spokes");
    auto& P = app.doc().params;
    std::string del, changed; double nv = 0;
    if (ImGui::BeginTable("##params", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_ScrollY, ImVec2(0, -34 * sc))) {
        ImGui::TableSetupColumn("Name"); ImGui::TableSetupColumn("Value (mm / deg / count)"); ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 24 * sc);
        ImGui::TableHeadersRow();
        for (auto& kv : P) {
            ImGui::TableNextRow(); ImGui::PushID(kv.first.c_str());
            ImGui::TableNextColumn(); ImGui::TextUnformatted(kv.first.c_str());
            ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1);
            double v = kv.second;
            if (ImGui::InputDouble("##v", &v, 0, 0, "%.3f", ImGuiInputTextFlags_EnterReturnsTrue) && v != kv.second) { changed = kv.first; nv = v; }
            ImGui::TableNextColumn(); if (ImGui::SmallButton("x")) del = kv.first;
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    static char nm[48] = ""; static double val = 0;
    ImGui::SetNextItemWidth(140 * sc); ImGui::InputTextWithHint("##nm", "name", nm, sizeof nm); ImGui::SameLine();
    ImGui::SetNextItemWidth(110 * sc); ImGui::InputDouble("##val", &val, 0, 0, "%.3f"); ImGui::SameLine();
    if (ImGui::Button("Add") && nm[0]) { changed = nm; nv = val; nm[0] = 0; }
    if (!changed.empty() || !del.empty()) {
        app.doc().checkpoint();
        if (!del.empty()) P.erase(del); else P[changed] = nv;
        app.doc().invalidateFrom(0); app.doc().dirty = true; app.afterModelChange();
    }
    ImGui::End();
}

void bomWindow(App& app) {
    ImGui::SetNextWindowSize(ImVec2(640 * S().uiScale, 360 * S().uiScale), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("BILL OF MATERIALS", &app.showBom, ImGuiWindowFlags_NoDocking)) { ImGui::End(); return; }
    const ModelState& st = app.doc().state();
    std::string csv = "Body,Material,Density g/cm3,Volume cm3,Mass g,Size X,Size Y,Size Z\n";
    double total = 0;
    if (ImGui::BeginTable("##bom", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_Resizable)) {
        for (auto* h : {"Body", "Material", "Volume (cm3)", "Mass (g)", "Size (mm)", "Visible"}) ImGui::TableSetupColumn(h);
        ImGui::TableHeadersRow();
        for (auto& b : st.bodies) {
            if (b.shape.IsNull()) continue;
            GProp_GProps g; measure::volume(b.shape, g);
            double vol = std::fabs(g.Mass()) / 1000.0;
            auto it = app.doc().bodyProps.find(b.id);
            std::string mat = it != app.doc().bodyProps.end() ? it->second.material : "Steel";
            const Material* m = findMaterial(mat); double rho = m ? m->density : 7.85;
            Bnd_Box bb; BRepBndLib::Add(b.shape, bb); double x0, y0, z0, x1, y1, z1; bb.Get(x0, y0, z0, x1, y1, z1);
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(b.name.c_str());
            ImGui::TableNextColumn(); ImGui::TextUnformatted(mat.c_str());
            ImGui::TableNextColumn(); ImGui::Text("%.3f", vol);
            ImGui::TableNextColumn(); ImGui::Text("%.2f", vol * rho);
            ImGui::TableNextColumn(); ImGui::Text("%.1f x %.1f x %.1f", x1 - x0, y1 - y0, z1 - z0);
            ImGui::TableNextColumn(); ImGui::TextUnformatted(b.visible ? "yes" : "no");
            total += vol * rho;
            csv += strf("%s,%s,%.3f,%.4f,%.3f,%.3f,%.3f,%.3f\n", b.name.c_str(), mat.c_str(), rho, vol, vol * rho, x1 - x0, y1 - y0, z1 - z0);
        }
        ImGui::EndTable();
    }
    ImGui::Text("Total mass: %.2f g", total);
    if (ImGui::Button("Export CSV...")) { std::string p = plat::saveDialog("CSV|*.csv", app.doc().name + "_BOM.csv", "Export BOM"); if (!p.empty()) writeFile(p, csv); }
    ImGui::SameLine(); if (ImGui::Button("Copy")) plat::setClipboard(csv);
    ImGui::End();
}

void libraryWindow(App& app) {
    float sc = S().uiScale;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + 340 * sc, vp->Pos.y + vp->Size.y * 0.22f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(560 * sc, 420 * sc), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("LIBRARY", &app.showLibrary, ImGuiWindowFlags_NoDocking)) { ImGui::End(); return; }
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1.0f, 0.478f, 0.094f, 1));   // #FF7A18
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 0.56f, 0.25f, 1));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0, 0, 0, 1));
    if (ImGui::Button("McMaster-Carr")) mcm::open(app);
    ImGui::PopStyleColor(3);
    uiMark("library:mcmaster");
    ImGui::SameLine(); if (ImGui::Button("Open folder")) { std::error_code ec; fs::create_directories(P(mcm::partsDir()), ec); plat::openFolder(mcm::libraryDir()); }
    ImGui::SameLine(); static char q[96] = ""; ImGui::SetNextItemWidth(-1); ImGui::InputTextWithHint("##libq", "search", q, sizeof q);
    ImGui::PushTextWrapPos(0); ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", mcm::watching() ? "Downloads from the McMaster-Carr window (CAD: 3-D STEP or 3-D IGES) are inserted and kept here."
                                        : "Click McMaster-Carr, pick a part, choose 3-D STEP under CAD and Download: it is inserted into the design.");
    ImGui::PopStyleColor(); ImGui::PopTextWrapPos();
    const auto& items = mcm::items();
    std::string ql = lower(q);
    if (items.empty()) ImGui::TextDisabled("The library is empty.");
    else if (ImGui::BeginTable("##lib", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable, ImVec2(0, -1))) {
        ImGui::TableSetupColumn("Part", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Folder", ImGuiTableColumnFlags_WidthFixed, 110 * sc);
        ImGui::TableSetupColumn("Format", ImGuiTableColumnFlags_WidthFixed, 56 * sc);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 60 * sc);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();
        std::string act, actPath;
        for (size_t i = 0; i < items.size(); i++) {
            const auto& it = items[i];
            if (!ql.empty() && lower(it.name).find(ql) == std::string::npos && lower(it.folder).find(ql) == std::string::npos) continue;
            ImGui::PushID((int)i);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (ImGui::Selectable(it.name.c_str(), false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap | ImGuiSelectableFlags_AllowDoubleClick) &&
                ImGui::IsMouseDoubleClicked(0)) { act = it.ext; actPath = it.path; }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\n%.1f KB  -  double-click to insert", it.path.c_str(), it.bytes / 1024.0);
            ImGui::TableNextColumn(); ImGui::TextDisabled("%s", it.folder.c_str());
            ImGui::TableNextColumn(); ImGui::TextDisabled("%s", it.ext.c_str());
            ImGui::TableNextColumn();
            if (ImGui::SmallButton(it.ext == "case" ? "Open" : "Insert")) { act = it.ext; actPath = it.path; }
            ImGui::PopID();
        }
        ImGui::EndTable();
        if (!actPath.empty()) {
            if (act == "case") { App* a = &app; app.deferred.push_back([a, actPath] { a->openFile(actPath); }); }
            else { App* a = &app; app.deferred.push_back([a, actPath] { if (a->importFile(actPath)) Log::info("Inserted %s from the library", fileStem(actPath).c_str()); }); }
        }
    }
    ImGui::End();
}

bool cutStyleCombo() {
    static const char* n[] = {"Plain, color of the part", "4D CASE colors, hatched", "Hatched, color of the part"};
    ImGui::SetNextItemWidth(ImGui::CalcTextSize(n[1]).x + ImGui::GetFrameHeight() + 16); bool c = ImGui::Combo("Cut faces", &S().cutStyle, n, 3); uiMark("settings.cutStyle"); return c;
}

void materialsWindow(App& app) {
    ImGui::SetNextWindowSize(ImVec2(480 * S().uiScale, 420 * S().uiScale), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("MANAGE MATERIALS", &app.showMaterials, ImGuiWindowFlags_NoDocking)) { ImGui::End(); return; }
    auto ids = app.selectedBodies();
    ImGui::TextDisabled("%d body(ies) selected — click Assign to apply", (int)ids.size());
    auto& M = materials();
    for (size_t i = 0; i < M.size(); i++) {
        ImGui::PushID((int)i);
        float c[3] = {M[i].r, M[i].g, M[i].b};
        if (ImGui::ColorEdit3("##c", c, ImGuiColorEditFlags_NoInputs)) { M[i].r = c[0]; M[i].g = c[1]; M[i].b = c[2]; }
        ImGui::SameLine(); char nb[64]; snprintf(nb, sizeof nb, "%s", M[i].name.c_str()); ImGui::SetNextItemWidth(160 * S().uiScale);
        if (ImGui::InputText("##n", nb, sizeof nb)) M[i].name = nb;
        ImGui::SameLine(); float d = (float)M[i].density; ImGui::SetNextItemWidth(90 * S().uiScale);
        if (ImGui::DragFloat("##d", &d, 0.01f, 0.01f, 30, "%.2f g/cm3")) M[i].density = d;
        ImGui::SameLine();
        if (ImGui::SmallButton("Assign") && !ids.empty()) {
            for (int id : ids) { auto& bp = app.doc().bodyProps[id]; bp.material = M[i].name; bp.color = Col{M[i].r, M[i].g, M[i].b, 1}; }
            app.doc().dirty = true; Log::info("Material %s assigned to %d body(ies)", M[i].name.c_str(), (int)ids.size());
        }
        ImGui::PopID();
    }
    if (ImGui::Button("Add material")) M.push_back({"New material", 1.0, 0.7f, 0.7f, 0.7f});
    ImGui::End();
}

void drawingDialog(App& app) {
    ImGui::SetNextWindowSize(ImVec2(380 * S().uiScale, 0), ImGuiCond_Always);
    if (!ImGui::Begin("2D TECHNICAL DRAWING", &app.showDrawingDlg, ImGuiWindowFlags_NoDocking)) { ImGui::End(); return; }
    static int sheet = 1; static bool hidden = false, iso = true, section = false, bom = false; static char num[40] = "", mat[40] = "", by[40] = "13STUDIO";
    const char* sheets[] = {"A4", "A3", "A2", "A1", "A0"};
    ImGui::Combo("Sheet", &sheet, sheets, 5);
    ImGui::Checkbox("Hidden lines (dashed)", &hidden);
    ImGui::Checkbox("Isometric view, shaded", &iso);
    ImGui::Checkbox("Section A-A with hatching", &section);
    ImGui::Checkbox("Parts list", &bom);
    ImGui::InputText("Number", num, sizeof num); ImGui::InputText("Material", mat, sizeof mat); ImGui::InputText("Drawn by", by, sizeof by);
    ImGui::TextDisabled("Third-angle views, overall sizes, title block. Sheets with details,\ntolerances and balloons: ask Claude (command: drawing).");
    auto run = [&](const char* ext) {
        std::string p = plat::saveDialog(std::string(ext) + "|*." + ext, app.doc().name + "_drawing." + ext, "Export drawing");
        if (p.empty()) return;
        json o = {{"size", sheets[sheet]}, {"hidden", hidden}, {"iso", iso}, {"section", section}, {"bom", bom}, {"title", app.doc().name}, {"number", num[0] ? num : "-"}, {"material", mat[0] ? mat : "-"}, {"author", by}};
        try { app.drawing({{"auto", o}, {"path", p}}); } catch (const std::exception& e) { Log::error("Drawing failed: %s", e.what()); }
    };
    if (ImGui::Button("Export PDF...")) run("pdf");
    ImGui::SameLine();
    if (ImGui::Button("Export SVG...")) run("svg");
    ImGui::SameLine();
    if (ImGui::Button("Export DXF...")) run("dxf");
    ImGui::End();
}

// ---------------------------------------------------------------- long work beside the window (App::besideWindow)
// A box with a turning ring, the step at work, a bar and one line for each thing done: OK or FAILED, with its time. The list can be scrolled
// while the file opens. Afterwards it stays, as a normal window that blocks nothing, until the person closes it.
static void ring(ImDrawList* dl, ImVec2 c, float r, float th, float part, bool turn) {
    dl->PathArcTo(c, r, 0, 6.2832f, 40); dl->PathStroke(ImGui::GetColorU32(ImGuiCol_FrameBg), 0, th);
    const float a = turn ? (float)std::fmod(nowSec() * 4.5, 6.283185307) : -1.5708f, len = turn ? 1.9f : 6.2832f * part;
    if (len > 0) { dl->PathArcTo(c, r, a, a + len, 40); dl->PathStroke(col("accent"), 0, th); }
}
void busyWindow(App& app) {
    const work::State s = work::state(); if (!s.on && !app.openLog) return;
    const float sc = S().uiScale; const bool on = s.on; int failed = 0; double took = 0; bool canceled = false;
    work::look([&](const std::vector<work::Line>& v, double t, int f) { failed = f; took = t; for (auto& l : v) if (l.state == 3) canceled = true; });
    const std::string file = app.openTitle.rfind("OPENING ", 0) == 0 ? app.openTitle.substr(8) : app.openTitle;
    const std::string title = on ? s.title + "###c4dbusy" : (canceled ? "CANCELED " : failed ? "OPENED WITH FAULTS " : "OPENED ") + file + "###c4dopened";
    if (on && !ImGui::IsPopupOpen(title.c_str())) ImGui::OpenPopup(title.c_str());
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float W = std::min(640 * sc, vp->Size.x - 40 * sc), H = std::min(300 * sc, vp->Size.y * 0.45f);
    ImGui::SetNextWindowPos(vp->GetCenter(), on ? ImGuiCond_Always : ImGuiCond_Appearing, ImVec2(0.5f, 0.5f)); ImGui::SetNextWindowSize(ImVec2(W, 0));
    const ImGuiWindowFlags fl = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking;
    bool stay = true; const bool shown = on ? ImGui::BeginPopupModal(title.c_str(), nullptr, fl | ImGuiWindowFlags_NoMove) : ImGui::Begin(title.c_str(), &stay, fl);
    if (shown) {
        const ImGuiStyle& st = ImGui::GetStyle(); ImDrawList* dl = ImGui::GetWindowDrawList();
        ImGui::Dummy(ImVec2(0, 4 * sc));
        const float lh = ImGui::GetTextLineHeight(), R = 15 * sc; const ImVec2 p0 = ImGui::GetCursorScreenPos(); const float full = ImGui::GetContentRegionAvail().x;
        // ring, step, time and percent
        const double sec = on ? nowSec() - s.since : std::max(0.0, took); const std::string t = strf("%d:%02d", (int)sec / 60, (int)sec % 60), pc = strf("%d%%", (int)(100 * std::clamp(on ? s.part : 1.f, 0.f, 1.f)));
        const ImVec2 rc(p0.x + R + 1, p0.y + R + 1); ring(dl, rc, R, 3 * sc, 1, on);
        const std::string now = !on ? (canceled ? "Canceled, the design was not changed" : failed ? strf("%d of the lines failed", failed) : "Everything OK") : s.stopping ? "Stopping after this step..." : s.stage.empty() ? "Starting" : s.stage;
        const float tx = p0.x + 2 * R + 14 * sc, bar = 6 * sc, tw = ImGui::CalcTextSize(t.c_str()).x;
        dl->PushClipRect(ImVec2(tx, p0.y), ImVec2(p0.x + full - tw - 50 * sc, p0.y + 40 * sc), true); dl->AddText(ImVec2(tx, p0.y), col(!on && failed && !canceled ? "error" : "text"), now.c_str()); dl->PopClipRect();
        dl->AddText(ImVec2(p0.x + full - tw, p0.y), ImGui::GetColorU32(ImGuiCol_TextDisabled), t.c_str());
        if (on) dl->AddText(ImVec2(p0.x + full - tw - 12 * sc - ImGui::CalcTextSize(pc.c_str()).x, p0.y), col("text"), pc.c_str());
        const float by = p0.y + 2 * R - bar + 2;
        dl->AddRectFilled(ImVec2(tx, by), ImVec2(p0.x + full, by + bar), ImGui::GetColorU32(ImGuiCol_FrameBg));
        dl->AddRectFilled(ImVec2(tx, by), ImVec2(tx + (p0.x + full - tx) * std::clamp(on ? s.part : canceled ? 0.f : 1.f, 0.f, 1.f), by + bar), col("accent"));
        ImGui::Dummy(ImVec2(full, 2 * R + 6 * sc));
        // the list
        if (ImGui::BeginChild("##lines", ImVec2(0, H), ImGuiChildFlags_Borders)) {
            const bool atEnd = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - lh;
            work::look([&](const std::vector<work::Line>& v, double, int) {
                ImDrawList* d = ImGui::GetWindowDrawList(); const float w = ImGui::GetContentRegionAvail().x, cT = 62 * sc, cS = 74 * sc;
                ImGuiListClipper cl; cl.Begin((int)v.size(), lh + st.ItemSpacing.y);
                while (cl.Step()) for (int i = cl.DisplayStart; i < cl.DisplayEnd; i++) {
                    const work::Line& l = v[i]; const ImVec2 q = ImGui::GetCursorScreenPos(); const float xs = q.x + w - cT - cS;
                    const std::string txt = l.note.empty() ? l.text : l.text + ": " + l.note;
                    d->PushClipRect(q, ImVec2(xs - 8 * sc, q.y + lh), true); d->AddText(q, col(l.state == 2 ? "error" : "text"), txt.c_str()); d->PopClipRect();
                    if (!l.state) ring(d, ImVec2(xs + 7 * sc, q.y + lh / 2), 5 * sc, 2 * sc, 0, true);
                    else d->AddText(ImVec2(xs, q.y), l.state == 3 ? ImGui::GetColorU32(ImGuiCol_TextDisabled) : col(l.state == 1 ? "ok" : "error"), l.state == 1 ? "OK" : l.state == 2 ? "FAILED" : "CANCELED");
                    if (l.from > 0) { const std::string e = strf("%.1f s", (l.state ? l.to : nowSec()) - l.from); d->AddText(ImVec2(q.x + w - ImGui::CalcTextSize(e.c_str()).x, q.y), ImGui::GetColorU32(ImGuiCol_TextDisabled), e.c_str()); }
                    ImGui::Dummy(ImVec2(w, lh)); if (ImGui::IsItemHovered() && ImGui::CalcTextSize(txt.c_str()).x > xs - 8 * sc - q.x) ImGui::SetTooltip("%s", txt.c_str());
                }
            });
            if (atEnd) ImGui::SetScrollHereY(1.f);      // follows the last line until the person scrolls up
        }
        ImGui::EndChild(); uiMark("busy.lines");
        ImGui::Dummy(ImVec2(0, 4 * sc));
        const float bw = 96 * sc; ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - bw);
        if (on) { ImGui::BeginDisabled(s.stopping); if (ImGui::Button("Cancel", ImVec2(bw, 0))) work::stop(); ImGui::EndDisabled(); uiMark("busy.cancel"); }
        else {
            if (ImGui::Button("Close", ImVec2(bw, 0))) stay = false; uiMark("busy.close");
            if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsKeyPressed(ImGuiKey_Enter))) stay = false;
        }
        if (on) ImGui::EndPopup();
    }
    if (!on) { ImGui::End(); if (!stay) { app.openLog = false; work::clear(); } }
    if (on) app.requestRedraw(2);
}

// ---------------------------------------------------------------- app modals
// Same window chrome as the floating panels (title bar, close box, sharp edges); one at a time, in order.
void modals(App& app) {
    if (app.modals.empty()) return;
    App::Modal& m = app.modals.front();
    std::string id = m.title + "###c3dmodal";
    if (!ImGui::IsPopupOpen(id.c_str())) ImGui::OpenPopup(id.c_str());
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(360 * S().uiScale, 0), ImVec2(720 * S().uiScale, vp->Size.y * 0.8f));
    bool open = true;
    int pressed = -1;
    if (ImGui::BeginPopupModal(id.c_str(), &open, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::Dummy(ImVec2(0, 4 * S().uiScale));
        if (!m.text.empty()) { ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 520 * S().uiScale); ImGui::TextUnformatted(m.text.c_str()); ImGui::PopTextWrapPos(); }
        if (m.body) { ImGui::Spacing(); m.body(); }
        ImGui::Dummy(ImVec2(0, 8 * S().uiScale));
        // buttons right-aligned, default one in the accent colour
        float bw = 96 * S().uiScale, sp = ImGui::GetStyle().ItemSpacing.x;
        float total = m.buttons.size() * bw + (m.buttons.size() - 1) * sp;
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - total));
        for (size_t i = 0; i < m.buttons.size(); i++) {
            if (i) ImGui::SameLine();
            bool def = i == 0;
            if (def) { ImGui::PushStyleColor(ImGuiCol_Button, colv("accent", 0.85f)); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colv("accent")); ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1)); }
            if (ImGui::Button(m.buttons[i].c_str(), ImVec2(bw, 0))) pressed = (int)i;
            if (def) ImGui::PopStyleColor(3);
        }
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsAnyItemActive()) {
            if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)) pressed = 0;
            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) pressed = (int)m.buttons.size() - 1;
        }
        if (pressed >= 0) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (!open) pressed = (int)m.buttons.size() - 1;
    if (pressed >= 0) {
        auto done = std::move(m.done);
        app.modals.erase(app.modals.begin());
        if (done) done(pressed);
        app.requestRedraw();
    }
}

} // namespace ui
} // namespace c4d
