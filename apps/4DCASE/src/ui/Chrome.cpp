// 4D CASE — title bar (app-drawn, tabs, window buttons), workspace toolbar
// with per-group shortcut areas (drag tools in/out), toolbox search (S).
#include "ui/UI.h"
#include "ui/suite/C4dSuite.h"
#include "app/App.h"
#include "core/Log.h"
#include "core/Paths.h"
#include "core/Util.h"
#include "rec/Recorder.h"
#include "io/IO.h"
#include "api/Api.h"
#include "imgui_internal.h"

namespace c4d {
namespace ui {

static void hole(App& app) { ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(); app.captionHoles.push_back({a.x, b.x}); }

static void fileMenu(App& app) {
    if (ImGui::MenuItem("New Design", appKey("app.new").c_str())) app.newTab();
    if (ImGui::MenuItem("Open...", appKey("app.open").c_str())) { std::string p = plat::openDialog("4D CASE design|*.case", "Open design"); if (!p.empty()) { App* a = &app; app.deferred.push_back([a, p] { a->openInteractive(p); }); } }
    if (ImGui::MenuItem("Save", appKey("app.save").c_str())) app.saveDoc(false);
    if (ImGui::MenuItem("Save As...", appKey("app.saveAs").c_str())) app.saveDoc(true);
    ImGui::Separator();
    if (ImGui::MenuItem("Import 3D / 2D...")) { std::string p = plat::openDialog(io::importFilter(), "Import"); if (!p.empty()) { App* a = &app; app.deferred.push_back([a, p] { a->importInteractive(p); }); } }
    if (ImGui::BeginMenu("Export")) {
        auto ex = [&](const char* label, const char* ext, bool sel) {
            if (ImGui::MenuItem(label)) { std::string p = plat::saveDialog(std::string(label) + "|*." + ext, app.doc().name + "." + ext, "Export"); if (!p.empty()) app.exportFile(p, sel); }
        };
        ex("STEP", "step", false); ex("IGES", "iges", false); ex("STL", "stl", false); ex("OBJ", "obj", false); ex("BREP", "brep", false);
        ImGui::Separator();
        if (ImGui::MenuItem("Selected bodies as STEP...")) { std::string p = plat::saveDialog("STEP|*.step", app.doc().name + ".step", "Export selection"); if (!p.empty()) app.exportFile(p, true); }
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem("2D Technical Drawing (PDF / DXF)...")) app.showDrawingDlg = true;
    ImGui::Separator();
    if (ImGui::MenuItem("Scripts and Add-Ins...", appKey("app.addins").c_str())) app.showAddins = true;
    if (ImGui::MenuItem(Recorder::active() ? "Stop Screen Recording" : "Start Screen Recording", appKey("app.record").c_str())) { if (Recorder::active()) Recorder::stop(); else Recorder::start(Paths::videos()); }
    if (ImGui::BeginMenu("Folders")) {
        if (ImGui::MenuItem("temp/error")) plat::openFolder(Paths::errors());
        if (ImGui::MenuItem("temp/video")) plat::openFolder(Paths::videos());
        if (ImGui::MenuItem("Add-ins")) plat::openFolder(Paths::addins());
        if (ImGui::MenuItem("User settings")) plat::openFolder(Paths::user());
        ImGui::EndMenu();
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Settings...")) app.showSettings = true;
    if (ImGui::MenuItem("Tutorial...", appKey("app.tutorial").c_str())) { app.showWelcome = true; app.welcomePage = 0; }
    if (ImGui::MenuItem("About 4D CASE")) app.showAbout = true;
    ImGui::Separator();
    if (ImGui::MenuItem("Exit")) plat::requestQuit();
}

static void viewMenu(App& app) {
    ImGui::MenuItem("Browser", nullptr, &S().showBrowser);
    ImGui::MenuItem("History / Timeline", nullptr, &S().showTimeline);
    ImGui::MenuItem("Agent", appKey("app.command").c_str(), &S().showStatus);
    ImGui::MenuItem("Show clicks and keys", nullptr, &S().presentMode);
    ImGui::MenuItem("Command Dialog", nullptr, &S().showCommandDialog);
    ImGui::Separator();
    ImGui::MenuItem("Grid", nullptr, &S().showGrid);
    if (ImGui::BeginMenu("Background")) { backgroundEditor(); ImGui::EndMenu(); }
    if (ImGui::MenuItem("Perspective", nullptr, app.tab().cam.persp)) { app.tab().cam.persp = !app.tab().cam.persp; S().perspective = app.tab().cam.persp; }
    if (ImGui::MenuItem("Zoom to Fit", appKey("app.fit").c_str())) app.fitView();
    if (ImGui::MenuItem("Home View")) app.homeView(app.tab().cam);
    if (ImGui::MenuItem("Full Screen", appKey("app.fullscreen").c_str(), plat::isFullscreen())) plat::setFullscreen(!plat::isFullscreen());
    ImGui::Separator();
    if (ImGui::MenuItem("Reset Panel Layout")) app.pendingLayoutReset = [&app] { ImGui::ClearIniSettings(); app.requestRedraw(); };
}

void titleBar(App& app) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    float h = std::round(36 * S().uiScale);
    app.titleH = h;
    plat::setCaptionHeight((int)h);
    app.captionHoles.clear();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(ImVec2(vp->Size.x, h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8 * S().uiScale, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, colv("bg"));
    ImGui::Begin("##title", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float isz = h * 0.5f;
    float y0 = (h - isz) / 2;
    // logo + name
    ImVec2 p = ImGui::GetWindowPos();
    syncLook();
    const float x = c4dui::titleBrand(dl, p, "4D CASE");
    ImGui::SetCursorScreenPos(ImVec2(x, p.y + (h - ImGui::GetFrameHeight()) / 2));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0);
    if (ImGui::Button("File")) ImGui::OpenPopup("##file");
    hole(app);
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + 2)); ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8 * S().uiScale, 8 * S().uiScale)); if (ImGui::BeginPopup("##file")) { fileMenu(app); ImGui::EndPopup(); } ImGui::PopStyleVar();
    ImGui::SameLine();
    if (ImGui::Button("View")) ImGui::OpenPopup("##view");
    ImGui::PopStyleVar();
    hole(app);
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + 2)); ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8 * S().uiScale, 8 * S().uiScale)); if (ImGui::BeginPopup("##view")) { viewMenu(app); ImGui::EndPopup(); } ImGui::PopStyleVar();
    ImGui::SameLine(0, 10);
    float bs = std::round(16 * S().uiScale);
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, p.y + (h - bs - 2 * std::max(3.f, bs * 0.16f)) / 2));
    if (iconButton("save", "save", bs, false, "Save (Ctrl+S)")) app.saveDoc(false); hole(app); ImGui::SameLine(0, 2);
    if (iconButton("undo", "undo", bs, false, "Undo (Ctrl+Z)", app.doc().canUndo() || app.inSketch())) app.undo();
    hole(app); ImGui::SameLine(0, 2);
    if (iconButton("redo", "redo", bs, false, "Redo (Ctrl+Y)", app.doc().canRedo() || app.inSketch())) app.redo();
    hole(app); ImGui::SameLine(0, 14);

    // document tabs
    float tabsX = ImGui::GetCursorScreenPos().x;
    float right = p.x + vp->Size.x - (3 * (h * 1.3f)) - 140 * S().uiScale;
    int closeIdx = -1;
    for (int i = 0; i < (int)app.tabs.size(); i++) {
        auto& d = *app.tabs[i]->doc;
        std::string label = d.name + (d.dirty ? " *" : "");
        ImVec2 ts = ImGui::CalcTextSize(label.c_str());
        float w = ts.x + 34 * S().uiScale;
        if (tabsX + w > right) break;
        ImVec2 a(tabsX, p.y + 5 * S().uiScale), b(tabsX + w, p.y + h);
        bool act = i == app.active;
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##tab", ImVec2(w - 20 * S().uiScale, b.y - a.y))) { if (app.tool) app.endTool(false); app.active = i; }
        bool hv = ImGui::IsItemHovered();
        if (hv && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) closeIdx = i;
        hole(app);
        dl->AddRectFilled(a, b, act ? col("panel") : hv ? col("buttonHover") : col("bg"));
        if (act) dl->AddLine(a, ImVec2(b.x, a.y), col("accent"), 2);
        dl->AddText(ImVec2(a.x + 10 * S().uiScale, a.y + (b.y - a.y - ts.y) / 2), act ? col("text") : col("textDim"), label.c_str());
        ImGui::SetCursorScreenPos(ImVec2(b.x - 20 * S().uiScale, a.y + (b.y - a.y - 14 * S().uiScale) / 2));
        if (ImGui::InvisibleButton("##x", ImVec2(14 * S().uiScale, 14 * S().uiScale))) closeIdx = i;
        hole(app);
        ImVec2 xa = ImGui::GetItemRectMin(), xb = ImGui::GetItemRectMax();
        ImU32 xc = ImGui::IsItemHovered() ? col("accent") : col("textDim");
        dl->AddLine(ImVec2(xa.x + 3, xa.y + 3), ImVec2(xb.x - 3, xb.y - 3), xc, 1.3f); dl->AddLine(ImVec2(xb.x - 3, xa.y + 3), ImVec2(xa.x + 3, xb.y - 3), xc, 1.3f);
        ImGui::PopID();
        tabsX = b.x + 2;
    }
    ImGui::SetCursorScreenPos(ImVec2(tabsX + 4, p.y + (h - bs - 2 * std::max(3.f, bs * 0.16f)) / 2));
    if (iconButton("newtab", "plus", bs, false, "New design (Ctrl+N)")) app.newTab();
    hole(app);
    if (closeIdx >= 0) app.closeTab(closeIdx);

    // right side: recording indicator, server, settings, window buttons
    float bw = h * 1.3f;
    float rx = p.x + vp->Size.x - 3 * bw;
    float cx = rx - 8;
    auto rightIcon = [&](const char* id, const char* icon, const char* tip, bool active) {
        float s = std::round(16 * S().uiScale), pad = std::max(3.f, s * 0.16f), w = s + 2 * pad;
        cx -= w + 2;
        ImGui::SetCursorScreenPos(ImVec2(cx, p.y + (h - w) / 2));
        bool r = iconButton(id, icon, s, active, tip);
        hole(app);
        return r;
    };
    if (rightIcon("set", "gear", "Settings", false)) app.showSettings = true;
    if (rightIcon("rec", "rec", Recorder::active() ? "Stop recording (Ctrl+Shift+R)" : "Record screen to temp/video (Ctrl+Shift+R)", Recorder::active())) {
        if (Recorder::active()) Recorder::stop(); else Recorder::start(Paths::videos());
    }
    if (Recorder::active()) {
        std::string t = strf("REC %02d:%02d", (int)Recorder::elapsed() / 60, (int)Recorder::elapsed() % 60);
        cx -= ImGui::CalcTextSize(t.c_str()).x + 8;
        dl->AddText(ImVec2(cx, p.y + (h - ImGui::GetFontSize()) / 2), col("error"), t.c_str());
    }
    if (rightIcon("addins", "python", "Scripts and Add-Ins (Shift+S)", false)) app.showAddins = true;
    const std::string act = Log::activity(nullptr);
    c4dui::stateDot(dl, ImVec2(cx - 12 * S().uiScale, p.y + h / 2), col(act.empty() ? "ok" : "accent"), act.empty() ? "Ready" : act.c_str());
    // window buttons
    const int wb = c4dui::windowButtons(dl, ImVec2(p.x + vp->Size.x, p.y), h, plat::isMaximized());
    for (int i = 0; i < 3; i++) {      // the title row does not move the window here
        ImGui::SetCursorScreenPos(ImVec2(rx + i * bw, p.y));
        ImGui::Dummy(ImVec2(bw, h));
        hole(app);
    }
    if (wb == 1) plat::minimize(); else if (wb == 2) plat::toggleMaximize(); else if (wb == 3) plat::requestQuit();
    ImGui::PopStyleColor();
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

// ---------------------------------------------------------------- toolbar
static std::vector<const ToolDef*> toolsIn(const std::string& ws, const std::string& group) {
    std::vector<const ToolDef*> v;
    for (auto& d : toolDefs()) if (d.ws == ws && d.group == group) v.push_back(&d);
    if (v.empty()) for (auto& d : toolDefs()) if (d.ws == "SOLID" && d.group == group) v.push_back(&d);
    return v;
}

static std::vector<std::string>& pinsFor(const std::string& key, const std::vector<const ToolDef*>& all) {
    auto it = S().pinned.find(key);
    if (it == S().pinned.end()) {
        std::vector<std::string> d;
        for (auto& id : defaultPinned(key)) if ((int)d.size() < S().shortcutsPerGroup) d.push_back(id);
        if (d.empty()) for (auto* t : all) if ((int)d.size() < S().shortcutsPerGroup) d.push_back(t->id);
        S().pinned[key] = d;
        return S().pinned[key];
    }
    return it->second;
}

static std::string s_dragPin, s_dragPinGroup;
static bool s_pinDelivered = false;

static void runTool(App& app, const ToolDef& d) {
    if (d.make) app.startTool(d.id); else if (d.action) app.runAction(d.id);
}

static void toolMenuItem(App& app, const ToolDef& d) {
    if (S().hiddenTools.count(d.id)) return;
    float s = std::round(16 * S().uiScale);
    ImVec2 p = ImGui::GetCursorScreenPos();
    std::string key = toolHotkeyLabel(d);
    std::string label = "        " + d.label + (d.implemented ? "" : "  (planned)");
    ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0, 0.5f)); bool run = ImGui::Selectable((label + "##" + d.id).c_str(), false, 0, ImVec2(0, s + 4)); ImGui::PopStyleVar(); if (run) runTool(app, d);
    uiMark("menu:" + d.id);
    if (ImGui::BeginDragDropSource()) {
        ImGui::SetDragDropPayload("C4D_TOOL", d.id.c_str(), d.id.size() + 1);
        ImGui::Text("Pin %s to the shortcut area", d.label.c_str());
        ImGui::EndDragDropSource();
    }
    if (!d.tip.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", d.tip.c_str());
    drawIcon(ImGui::GetWindowDrawList(), d.icon, ImVec2(p.x + 2, p.y + 2), s, d.implemented ? col("text") : col("textDim"), col("accent"));
    if (!key.empty()) {
        ImVec2 ks = ImGui::CalcTextSize(key.c_str());
        ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + ImGui::GetContentRegionAvail().x - ks.x, p.y + 2), col("textDim"), key.c_str());
    }
    if (d.sepAfter) ImGui::Separator();
}

static void menuWidth() { ImGui::SetNextWindowSizeConstraints(ImVec2(240 * S().uiScale, 0), ImVec2(420 * S().uiScale, 4000)); }

static void groupMenu(App& app, const std::vector<const ToolDef*>& all) {
    std::string currentSub;
    for (size_t i = 0; i < all.size(); i++) {
        const ToolDef& d = *all[i];
        if (S().hiddenTools.count(d.id)) continue;
        if (!d.sub.empty()) {
            if (d.sub == currentSub) continue;
            currentSub = d.sub;
            float s = std::round(16 * S().uiScale);
            ImVec2 p = ImGui::GetCursorScreenPos();
            // icon of the first visible member
            menuWidth();
            bool open = ImGui::BeginMenu(("        " + d.sub + "##" + d.sub).c_str());
            uiMark("sub:" + d.sub);   // a submenu (Spline, Circle ...) for scripts: hover it to open
            if (open) {
                for (size_t k = i; k < all.size() && all[k]->sub == d.sub; k++) toolMenuItem(app, *all[k]);
                ImGui::EndMenu();
            }
            drawIcon(ImGui::GetWindowDrawList(), d.icon, ImVec2(p.x + 2, p.y + 2), s, col("text"), col("accent"));
            continue;
        }
        currentSub.clear();
        toolMenuItem(app, d);
    }
}

void toolbar(App& app) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    float sc = S().uiScale;
    float icon = std::round(S().iconSize * sc);
    float tabH = std::round(24 * sc);
    float h = tabH + icon + 2 * std::max(3.f, icon * 0.16f) + ImGui::GetFontSize() + 12 * sc;
    app.toolbarH = h;
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x, vp->Pos.y + app.titleH));
    ImGui::SetNextWindowSize(ImVec2(vp->Size.x, h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::Begin("##toolbar", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetWindowPos();
    dl->AddRectFilled(p, ImVec2(p.x + vp->Size.x, p.y + tabH), col("bg"));
    dl->AddLine(ImVec2(p.x, p.y + h - 1), ImVec2(p.x + vp->Size.x, p.y + h - 1), col("border"));

    // workspace tabs
    std::vector<std::string> tabs;
    if (app.inSketch()) tabs = {"SKETCH"};
    else if (app.inForm()) tabs = {"FORM"};
    else tabs = {"SOLID", "SURFACE", "FORM"};
    std::string& ws = app.tab().workspace;
    std::string cur = app.inSketch() ? "SKETCH" : app.inForm() ? "FORM" : ws;
    if (!app.inForm() && cur == "FORM") cur = ws = "FORM";
    float tx = p.x + 10 * sc;
    for (auto& t : tabs) {
        ImVec2 ts = ImGui::CalcTextSize(t.c_str());
        ImVec2 a(tx, p.y), b(tx + ts.x + 24 * sc, p.y + tabH);
        ImGui::SetCursorScreenPos(a);
        if (ImGui::InvisibleButton(("##ws" + t).c_str(), ImVec2(b.x - a.x, b.y - a.y))) {
            if (t == "FORM" && !app.inForm()) app.beginForm(-1);
            else if (!app.inSketch() && !app.inForm()) ws = t;
        }
        bool act = t == cur, hv = ImGui::IsItemHovered();
        if (act) { dl->AddRectFilled(a, b, col("panel")); dl->AddLine(ImVec2(a.x, b.y - 2), ImVec2(b.x, b.y - 2), col("accent"), 2); }
        else if (hv) dl->AddRectFilled(a, b, col("buttonHover"));
        dl->AddText(ImVec2(a.x + 12 * sc, a.y + (tabH - ts.y) / 2), act ? col("text") : col("textDim"), t.c_str());
        tx = b.x + 2;
    }

    // groups
    float gx = p.x + 10 * sc, gy = p.y + tabH + 4 * sc;
    auto groups = toolGroups(cur);
    for (auto& g : groups) {
        auto all = toolsIn(cur, g);
        if (all.empty()) continue;
        std::string key = cur + "/" + g;
        auto& pins = pinsFor(key, all);
        float pad = std::max(3.f, icon * 0.16f), cell = icon + 2 * pad;
        // shortcut area
        float x = gx;
        int visible = 0;
        ImGui::PushID(key.c_str());
        for (size_t i = 0; i < pins.size(); i++) {
            const ToolDef* d = findTool(pins[i]);
            if (!d || S().hiddenTools.count(d->id)) continue;
            ImGui::SetCursorScreenPos(ImVec2(x, gy));
            std::string tip = d->label + (toolHotkeyLabel(*d).empty() ? "" : "  (" + toolHotkeyLabel(*d) + ")") + (d->implemented ? "" : "\nplanned for a later version") + "\nDrag out of the toolbar to unpin";
            bool act = app.tool && app.tool->def == d;
            if (d->id == "sel.window") act = app.selectionMode == "window";
            if (d->id == "sel.freeform") act = app.selectionMode == "freeform";
            if (iconButton(d->id.c_str(), d->icon, icon, act, tip.c_str(), d->implemented)) runTool(app, *d);
            if (ImGui::BeginDragDropSource()) {
                s_dragPin = d->id; s_dragPinGroup = key; s_pinDelivered = false;
                ImGui::SetDragDropPayload("C4D_PIN", d->id.c_str(), d->id.size() + 1);
                ImGui::Text("Move / drop outside to unpin: %s", d->label.c_str());
                ImGui::EndDragDropSource();
            }
            x += cell; visible++;
        }
        float areaW = std::max(cell * std::max(1, visible), ImGui::CalcTextSize((g + "  v").c_str()).x + 8 * sc);
        // drop target covering the shortcut row
        ImGui::SetCursorScreenPos(ImVec2(gx, gy));
        ImGui::Dummy(ImVec2(areaW + cell * 0.5f, cell));
        if (ImGui::BeginDragDropTarget()) {
            float mx = ImGui::GetIO().MousePos.x;
            int at = std::max(0, std::min((int)pins.size(), (int)((mx - gx) / cell + 0.5f)));
            if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload("C4D_TOOL")) {
                std::string id((const char*)pl->Data);
                const ToolDef* d = findTool(id);
                if (d && std::find(pins.begin(), pins.end(), id) == pins.end() && (d->groupKey() == key || toolsIn(cur, g).end() != std::find(toolsIn(cur, g).begin(), toolsIn(cur, g).end(), d)))
                    pins.insert(pins.begin() + std::min(at, (int)pins.size()), id);
                else if (d && std::find(pins.begin(), pins.end(), id) == pins.end()) pins.insert(pins.begin() + std::min(at, (int)pins.size()), id);
            }
            if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload("C4D_PIN")) {
                std::string id((const char*)pl->Data);
                s_pinDelivered = true;
                if (s_dragPinGroup == key) {
                    auto it = std::find(pins.begin(), pins.end(), id);
                    if (it != pins.end()) { int from = (int)(it - pins.begin()); pins.erase(it); if (at > from) at--; pins.insert(pins.begin() + std::min(at, (int)pins.size()), id); }
                } else if (std::find(pins.begin(), pins.end(), id) == pins.end()) pins.insert(pins.begin() + std::min(at, (int)pins.size()), id);
            }
            ImGui::EndDragDropTarget();
        }
        // group label with dropdown
        float ly = gy + cell + 2 * sc;
        ImGui::SetCursorScreenPos(ImVec2(gx, ly));
        std::string label = g;
        ImVec2 ls = ImGui::CalcTextSize(label.c_str());
        if (ImGui::InvisibleButton("##grp", ImVec2(areaW, ls.y + 4 * sc))) ImGui::OpenPopup("##gm");
        uiMark("grp:" + key);
        bool hv = ImGui::IsItemHovered();
        ImVec2 la = ImGui::GetItemRectMin();
        if (hv) dl->AddRectFilled(la, ImGui::GetItemRectMax(), col("buttonHover"));
        dl->AddText(ImVec2(la.x + 4 * sc, la.y + 2 * sc), hv ? col("accent") : col("textDim"), label.c_str());
        drawIcon(dl, "chev", ImVec2(la.x + 8 * sc + ls.x, la.y + 2 * sc + ls.y * 0.15f), ls.y * 0.7f, hv ? col("accent") : col("textDim"), col("accent"));
        ImGui::SetNextWindowPos(ImVec2(la.x, la.y + ls.y + 6 * sc));
        menuWidth();
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8 * sc, 8 * sc)); if (ImGui::BeginPopup("##gm")) { groupMenu(app, all); ImGui::EndPopup(); } ImGui::PopStyleVar();
        ImGui::PopID();
        gx += areaW + 12 * sc;
        dl->AddLine(ImVec2(gx - 6 * sc, gy + 2), ImVec2(gx - 6 * sc, ly + ls.y), col("border"));
    }
    // add-in commands
    if (!app.addinCommands.empty() && !app.inSketch()) {
        float pad = std::max(3.f, icon * 0.16f), cell = icon + 2 * pad;
        float x = gx;
        for (auto& c : app.addinCommands) {
            ImGui::SetCursorScreenPos(ImVec2(x, gy));
            if (iconButton(("ai_" + c.first).c_str(), "python", icon, false, c.second.c_str())) { app.addinEvents.push_back({{"type", "command"}, {"id", c.first}}); Log::cmd("add-in command %s", c.first.c_str()); }
            x += cell;
        }
        ImGui::SetCursorScreenPos(ImVec2(gx, gy + cell + 2 * sc));
        ImGui::TextDisabled("ADD-INS");
        gx = x + 12 * sc;
    }
    // finish buttons (contextual)
    if (app.inSketch() || app.inForm()) {
        const char* lbl = app.inSketch() ? "FINISH SKETCH" : "FINISH FORM";
        float pad = std::max(3.f, icon * 0.16f), cell = icon + 2 * pad;
        ImGui::SetCursorScreenPos(ImVec2(gx + 8 * sc, gy));
        if (iconButton("finish", "finish", icon, true, "Finish (Esc)")) { if (app.inSketch()) app.finishSketch(true); else app.finishForm(true); }
        ImGui::SetCursorScreenPos(ImVec2(gx, gy + cell + 2 * sc));
        ImGui::TextColored(colv("accent"), "%s", lbl);
    }
    // drag-out unpin
    if (!s_dragPin.empty() && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        if (!s_pinDelivered) {
            auto& pins = S().pinned[s_dragPinGroup];
            pins.erase(std::remove(pins.begin(), pins.end(), s_dragPin), pins.end());
            Log::info("Unpinned %s", s_dragPin.c_str());
        }
        s_dragPin.clear();
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

// ---------------------------------------------------------------- search (S)
void searchPopup(App& app) {
    static char buf[128] = "";
    static int selIdx = 0;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x / 2, vp->Pos.y + vp->Size.y * 0.22f), ImGuiCond_Always, ImVec2(0.5f, 0));
    ImGui::SetNextWindowSize(ImVec2(420 * S().uiScale, 0));
    if (!ImGui::IsPopupOpen("##search")) { ImGui::OpenPopup("##search"); buf[0] = 0; selIdx = 0; }
    if (ImGui::BeginPopup("##search")) {
        ImGui::TextDisabled("TOOLBOX  (Enter to run, Esc to close)");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##q", "search tools...", buf, sizeof buf);
        std::string q = lower(buf);
        std::vector<const ToolDef*> hits;
        for (auto& d : toolDefs()) {
            if (S().hiddenTools.count(d.id)) continue;
            if (app.inSketch() != (d.ws == "SKETCH") && d.id != "sketch.create") continue;
            if (q.empty() || lower(d.label).find(q) != std::string::npos || lower(d.id).find(q) != std::string::npos) hits.push_back(&d);
            if (hits.size() >= 14) break;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) selIdx = std::min((int)hits.size() - 1, selIdx + 1);
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) selIdx = std::max(0, selIdx - 1);
        selIdx = std::max(0, std::min(selIdx, (int)hits.size() - 1));
        bool run = ImGui::IsKeyPressed(ImGuiKey_Enter);
        for (int i = 0; i < (int)hits.size(); i++) {
            const ToolDef& d = *hits[i];
            float s = std::round(16 * S().uiScale);
            ImVec2 pp = ImGui::GetCursorScreenPos();
            std::string l = "      " + d.label + "   " + d.ws + " / " + d.group;
            if (ImGui::Selectable((l + "##s" + d.id).c_str(), i == selIdx) || (run && i == selIdx)) {
                app.showSearch = false; ImGui::CloseCurrentPopup(); runTool(app, d); break;
            }
            drawIcon(ImGui::GetWindowDrawList(), d.icon, ImVec2(pp.x + 2, pp.y + 1), s, col("text"), col("accent"));
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) { app.showSearch = false; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    } else app.showSearch = false;
}

float historyHeight() {
    ImGuiStyle& st = ImGui::GetStyle(); float sc = S().uiScale;
    return ImGui::GetFrameHeight() * 2 + st.WindowPadding.y * 2 + st.ItemSpacing.y * 2 + 34 * sc;   // title, branch bar, step strip
}

void dockLayout(App& app, unsigned dockId, bool reset) {
    ImGuiID dock = dockId;
    ImGui::DockBuilderRemoveNode(dock);
    ImGui::DockBuilderAddNode(dock, ImGuiDockNodeFlags_DockSpace);
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::DockBuilderSetNodeSize(dock, ImVec2(vp->Size.x, vp->Size.y - app.titleH - app.toolbarH));
    // HISTORY spans the full width along the bottom; BROWSER sits left above it
    ImGuiID left, main, bottom;
    float dockH = std::max(200.f, vp->Size.y - app.titleH - app.toolbarH);
    float histH = historyHeight();   // slim: branch bar + one strip of steps
    ImGui::DockBuilderSplitNode(dock, ImGuiDir_Down, std::min(0.4f, histH / dockH), &bottom, &main);
    ImGui::DockBuilderSplitNode(main, ImGuiDir_Left, 0.17f, &left, &main);
    ImGui::DockBuilderDockWindow("BROWSER", left);
    ImGui::DockBuilderDockWindow("HISTORY", bottom);
    ImGui::DockBuilderDockWindow("Viewport", main);
    ImGui::DockBuilderFinish(dock);
    (void)reset;
}

} // namespace ui
} // namespace c4d
