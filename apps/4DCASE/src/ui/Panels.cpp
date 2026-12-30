// 4D CASE — Browser (object tree), History (timeline with draggable marker and
// branches), the AGENT panel (chat with Claude + log + command line), and the tool command dialog.
#include "ui/UI.h"
#include <array>
#include <memory>
#include "tools/Tools.h"
#include "ui/ShowOnly.h"
#include "app/App.h"
#include "core/Log.h"
#include "core/Paths.h"
#include "core/Util.h"
#include "api/Api.h"
#include "rec/Recorder.h"
#include "app/Agent.h"
#include "app/TestRec.h"
#include "app/Drive.h"
#include "imgui_internal.h"

namespace c4d {
namespace ui {

static const char* featureIcon(const std::string& t) {
    static const std::map<std::string, const char*> m = {
        {"sketch", "sketch"}, {"extrude", "extrude"}, {"revolve", "revolve"}, {"sweep", "sweep"}, {"loft", "loft"}, {"box", "box"},
        {"cylinder", "cylinder"}, {"sphere", "sphere"}, {"part", "combine"}, {"coil", "coil"}, {"pipe", "pipe"}, {"rib", "rib"}, {"thread", "thread"},
        {"fillet", "fillet"}, {"chamfer", "chamfer"}, {"shell", "shell"}, {"draft", "draft"}, {"scale", "scale"}, {"combine", "combine"},
        {"offsetface", "offsetface"}, {"splitbody", "splitbody"}, {"splitface", "splitface"}, {"move", "move"}, {"align", "align"},
        {"delete", "delete"}, {"mirror", "somirror"}, {"pattern", "cpattern"}, {"thicken", "thicken"}, {"boundaryfill", "boundaryfill"},
        {"cplane", "offsetplane"}, {"caxis", "axis2p"}, {"cpoint", "ptvertex"}, {"ucs", "ucs"}, {"patch", "patch"}, {"ruled", "ruled"},
        {"soffset", "soffset"}, {"stitch", "stitch"}, {"unstitch", "unstitch"}, {"reverse", "reverse"}, {"trim", "strim"}, {"untrim", "untrim"},
        {"extend", "sextend"}, {"import", "open"}, {"canvas", "canvas"}, {"form", "form"}, {"formconvert", "fconvert"}, {"meshtobrep", "fconvert"}, {"meshsplit", "fconvert"}};
    auto it = m.find(t); return it == m.end() ? "doc" : it->second;
}

// ---------------------------------------------------------------- loop pop-out
// goal + number of rounds -> loop "goal" N (0 = until stopped); shows the running loop's status with a Stop button
static void loopDialog(App& app) {
    auto goal = std::make_shared<std::array<char, 1024>>();
    auto rounds = std::make_shared<int>(3);
    static std::string lastGoal = "Fix open temp/error reports first; otherwise improve one item from the open points.";
    snprintf(goal->data(), goal->size(), "%s", lastGoal.c_str());
    bool running = api::loopStatus().find("running") != std::string::npos;
    std::vector<std::string> buttons = running ? std::vector<std::string>{"Stop loop", "Close"} : std::vector<std::string>{"Start", "Cancel"};
    app.ask("LOOP ENGINEERING", "", buttons, [&app, goal, rounds, running](int b) {
        if (b != 0) return;
        if (running) { api::loopStop(); Log::info("Loop: stop requested (finishes the current round)"); return; }
        std::string g = trim(std::string(goal->data()));
        if (g.empty()) { Log::warn("Loop: enter a goal"); return; }
        lastGoal = g;
        if (api::loopStart(app, g, std::max(0, *rounds))) Log::info("Loop started: %d round(s) - %s", *rounds, g.c_str());
    }, [goal, rounds, running] {
        ImGui::TextDisabled("Status: %s", api::loopStatus().c_str());
        if (running) { ImGui::TextUnformatted("A loop is running. Stop ends it after the current round."); return; }
        ImGui::TextUnformatted("Goal");
        ImGui::InputTextMultiline("##loopgoal", goal->data(), goal->size(), ImVec2(460 * S().uiScale, 90 * S().uiScale));
        ImGui::TextUnformatted("Rounds");
        ImGui::SameLine(80 * S().uiScale);
        ImGui::SetNextItemWidth(120 * S().uiScale);
        ImGui::InputInt("##looprounds", rounds.get());
        if (*rounds < 0) *rounds = 0;
        ImGui::SameLine(); ImGui::TextDisabled(*rounds == 0 ? "(until stopped)" : "round(s)");
        ImGui::TextDisabled("Each round: Claude Code edits, builds into temp/bin_next, smoke-tests, commits.\nLogs: temp/loop.");
    });
}

// ================================================================ browser
void browser(App& app) {
    ImGui::SetNextWindowSize(ImVec2(260, 500), ImGuiCond_FirstUseEver);
    if (!app.blinkBodies.empty() && app.blinkFrom == -1) { ImGui::SetNextWindowFocus(); app.blinkFrom = -2; }      // Find in browser: in front when it shares a tab bar
    if (!ImGui::Begin("BROWSER", &S().showBrowser)) { ImGui::End(); return; }
    if (app.blinkFrom >= 0 && ImGui::GetTime() - app.blinkFrom > 4) { app.blinkBodies.clear(); app.blinkFrom = -1; }
    Document& d = app.doc();
    const ModelState& st = app.displayState();
    float s = std::round(15 * S().uiScale);
    static std::vector<Sel> rows; static int anchor = -1;
    std::vector<Sel> curRows;
    static int renaming = -1, renamingBody = -1; static char renameBuf[128];

    auto eye = [&](const std::string& key, bool vis, bool def) {
        ImGui::PushID(key.c_str());
        ImVec2 p = ImGui::GetCursorScreenPos();
        bool click = ImGui::InvisibleButton("##eye", ImVec2(s + 4, s + 2));
        drawIcon(ImGui::GetWindowDrawList(), vis ? "eye" : "eyeoff", ImVec2(p.x + 2, p.y + 1), s, vis ? col("text") : col("textDim"), col("accent"));
        if (click) { d.setVisible(key, !vis); d.state(); app.requestRedraw(); }
        ImGui::PopID();
        ImGui::SameLine(0, 4);
        (void)def;
    };
    auto row = [&](const Sel& sel, const char* icon, const std::string& name, const std::string& visKey, bool vis, int featureId = -1) {
        int idx = (int)curRows.size(); curRows.push_back(sel); const ImVec2 rowAt = ImGui::GetCursorScreenPos();
        if (!visKey.empty()) eye(visKey, vis, true); else { ImGui::Dummy(ImVec2(s + 4, s + 2)); ImGui::SameLine(0, 4); }
        ImVec2 p = ImGui::GetCursorScreenPos();
        bool selected = app.sel().count(sel) > 0;
        ImGui::PushID(idx + 1000);
        if (renaming == featureId && featureId >= 0) {
            ImGui::SetNextItemWidth(-1);
            if (ImGui::IsWindowAppearing() || !ImGui::IsAnyItemActive()) ImGui::SetKeyboardFocusHere();
            if (ImGui::InputText("##rn", renameBuf, sizeof renameBuf, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) { d.renameFeature(featureId, renameBuf); renaming = -1; }
            if (ImGui::IsItemDeactivated()) renaming = -1;
            ImGui::PopID(); return;
        }
        if (sel.kind == PK::Body && renamingBody == sel.owner) {
            ImGui::SetNextItemWidth(-1);
            if (!ImGui::IsAnyItemActive()) ImGui::SetKeyboardFocusHere();
            if (ImGui::InputText("##rnb", renameBuf, sizeof renameBuf, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) {
                if (renameBuf[0]) { d.bodyProps[sel.owner].name = renameBuf; d.dirty = true; d.state(); }
                renamingBody = -1;
            }
            uiMark("browser:rename");
            if (ImGui::IsItemDeactivated()) renamingBody = -1;
            ImGui::PopID(); return;
        }
        bool clickedRow = ImGui::Selectable(("      " + name).c_str(), selected, ImGuiSelectableFlags_AllowDoubleClick);
        if (sel.kind == PK::Body) { auto it = d.bodyProps.find(sel.owner); if (it != d.bodyProps.end() && !it->second.material.empty()) { const std::string& mt = it->second.material; float w = ImGui::CalcTextSize(mt.c_str()).x, x1 = ImGui::GetItemRectMax().x - 4, x0 = p.x + ImGui::CalcTextSize(("      " + name).c_str()).x + 14; if (x1 - w > x0) ImGui::GetWindowDrawList()->AddText(ImVec2(x1 - w, p.y), col("textDim"), mt.c_str()); if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s\n%s", name.c_str(), mt.c_str()); } }
        uiMark("browser:" + name);
        if (sel.kind == PK::Body && std::find(app.blinkBodies.begin(), app.blinkBodies.end(), sel.owner) != app.blinkBodies.end()) {   // Find in browser: an amber frame around the eye and the name, on and off
            if (app.blinkFrom < 0 && app.revealBody < 0) app.blinkFrom = ImGui::GetTime();      // from the moment the row is in view
            if (app.blinkFrom >= 0) { const float w = std::max(2.f, std::round(2 * S().uiScale)); if (std::fmod(ImGui::GetTime() - app.blinkFrom, 0.7) < 0.42) ImGui::GetWindowDrawList()->AddRect(ImVec2(rowAt.x - 1, rowAt.y - 2), ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x, ImGui::GetItemRectMax().y + 1), IM_COL32(255, 176, 0, 255), 0, 0, w); }
            app.requestRedraw();
        }
        if (clickedRow) {
            ImGuiIO& io = ImGui::GetIO();
            if (io.KeyShift && anchor >= 0 && anchor < (int)rows.size()) {
                // range select between anchor and this row (previous frame order)
                int a = std::min(anchor, idx), b = std::max(anchor, idx);
                if (!io.KeyCtrl) app.sel().clear();
                for (int i = a; i <= b && i < (int)rows.size(); i++) if (rows[i].valid()) app.sel().insert(rows[i]);
                if (app.tool) app.tool->onSelection(app);
            } else if (io.KeyCtrl) { app.select(sel, false, true); anchor = idx; }
            else { app.select(sel, false, false); anchor = idx; }
            if (ImGui::IsMouseDoubleClicked(0) && featureId >= 0) app.editFeature(featureId);
        }
        if (ImGui::BeginPopupContextItem()) {
            if (featureId >= 0 && ImGui::MenuItem("Edit")) app.editFeature(featureId);
            if (sel.kind == PK::Body) { if (ImGui::MenuItem("Rename")) { renamingBody = sel.owner; snprintf(renameBuf, sizeof renameBuf, "%s", name.c_str()); } uiMark("ctx:Rename"); }
            else if (featureId >= 0 && ImGui::MenuItem("Rename")) { renaming = featureId; snprintf(renameBuf, sizeof renameBuf, "%s", name.c_str()); }
            if (sel.kind == PK::Body && vis) { if (ImGui::MenuItem("Hide", appKey("app.hide").c_str())) hideBodies(app, app.sel().count(sel) ? selectedBodyIds(app) : std::vector<int>{sel.owner}); }
            else if (!visKey.empty() && ImGui::MenuItem(vis ? "Hide" : "Show")) { d.setVisible(visKey, !vis); d.state(); }
            if (sel.kind == PK::Body && ImGui::MenuItem("Show only")) {
                // the selected bodies when this row is one of them, else this body
                std::vector<int> keep = app.sel().count(sel) ? selectedBodyIds(app) : std::vector<int>{sel.owner};
                if (keep.empty()) keep.push_back(sel.owner);
                showOnly(app, keep);
            }
            if (sel.kind == PK::Body && ImGui::MenuItem("Show all")) showAll(app);
            // every item except the origin can be removed (origin planes / axes / point are permanent)
            bool originItem = (sel.kind == PK::CPlane || sel.kind == PK::CAxis || sel.kind == PK::CPoint) && sel.owner < 0;
            if (ImGui::MenuItem("Delete", "Del", false, !originItem)) {
                if (!app.sel().count(sel)) app.select(sel, false, false);
                if (app.inSketch() && sel.kind != PK::SkEnt) app.finishSketch(true);
                deleteSelection(app);
            }
            if (sel.kind == PK::CPlane && ImGui::MenuItem("Insert canvas image...")) {
                if (app.inSketch()) app.finishSketch(true);
                app.select(sel, false, false); app.startTool("sk.canvas");
            }
            if (sel.kind == PK::Body && ImGui::BeginMenu("Material")) {   // for every selected part when this one is selected, else this part
                std::vector<int> ids; if (app.sel().count(sel)) for (auto& s2 : app.sel()) if (s2.kind == PK::Body) ids.push_back(s2.owner); if (ids.empty()) ids.push_back(sel.owner);
                for (auto& m : materials()) { ImVec2 p2 = ImGui::GetCursorScreenPos(); if (ImGui::MenuItem(("      " + m.name).c_str(), nullptr, d.bodyProps[sel.owner].material == m.name)) { for (int id : ids) { auto& bp = d.bodyProps[id]; bp.material = m.name; bp.color = Col{m.r, m.g, m.b, 1}; } d.dirty = true; app.requestRedraw(); } ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p2.x + 3, p2.y + 2), ImVec2(p2.x + s, p2.y + s - 1), ImGui::GetColorU32(ImVec4(m.r, m.g, m.b, 1))); }
                ImGui::Separator(); if (ImGui::MenuItem("Manage materials...")) app.showMaterials = true; ImGui::EndMenu(); }
            if (sel.kind == PK::Body) uiMark("ctx:Material");
            if (sel.kind == PK::Body) {      // bought parts are left out of the wall check
                bool on = false; if (d.asmDef.is_object() && d.asmDef.contains("bought")) for (auto& e : d.asmDef["bought"]) if (e == name) on = true;
                if (ImGui::MenuItem("Bought part", nullptr, on)) {
                    std::set<std::string> l; if (d.asmDef.is_object() && d.asmDef.contains("bought")) for (auto& e : d.asmDef["bought"]) l.insert(e.get<std::string>());
                    std::vector<int> ids{sel.owner}; if (app.sel().count(sel)) ids = selectedBodyIds(app);
                    for (int id : ids) if (const Body* b = st.body(id)) { if (on) l.erase(b->name); else l.insert(b->name); }
                    if (!d.asmDef.is_object()) d.asmDef = json::object(); d.asmDef["bought"] = l; d.dirty = true; app.requestRedraw();
                }
                uiMark("ctx:Bought");
            }
            if (sel.kind == PK::Body && ImGui::MenuItem("Appearance...")) { app.select(sel, false, false); app.startTool("so.appearance"); }
            if (sel.kind == PK::Body) uiMark("ctx:Appearance");
            if (sel.kind == PK::Body && ImGui::MenuItem("New component from selected", "Ctrl+G")) {
                std::vector<int> ids;
                if (app.sel().count(sel)) { for (auto& s2 : app.sel()) if (s2.kind == PK::Body) ids.push_back(s2.owner); }
                if (ids.empty()) ids.push_back(sel.owner);
                app.groupBodies(ids);
            }
            if (sel.kind == PK::Body) uiMark("ctx:Group selected");
            bool grpMenu = sel.kind == PK::Body && ImGui::BeginMenu("Put into component");
            if (sel.kind == PK::Body) uiMark("ctx:Group");
            if (grpMenu) {
                // applies to every selected body when this one is selected, else to this body
                std::vector<int> ids;
                if (app.sel().count(sel)) { for (auto& s2 : app.sel()) if (s2.kind == PK::Body) ids.push_back(s2.owner); }
                if (ids.empty()) ids.push_back(sel.owner);
                std::vector<std::string> gs; for (auto& kv : d.bodyProps) if (!kv.second.group.empty() && std::find(gs.begin(), gs.end(), kv.second.group) == gs.end()) gs.push_back(kv.second.group);
                for (auto& g : gs) { if (ImGui::MenuItem(g.c_str())) { for (int id : ids) d.bodyProps[id].group = g; d.dirty = true; } uiMark("ctx:group:" + g); }
                if (!gs.empty()) ImGui::Separator();
                static char ng[64] = "";
                ImGui::SetNextItemWidth(160 * S().uiScale);
                bool ngEnter = ImGui::InputTextWithHint("##newgroup", "new component, Enter", ng, sizeof ng, ImGuiInputTextFlags_EnterReturnsTrue);
                uiMark("ctx:newgroup");
                if (ngEnter && ng[0]) {
                    for (int id : ids) d.bodyProps[id].group = ng; d.dirty = true; ng[0] = 0; ImGui::CloseCurrentPopup();
                }
                if (ImGui::MenuItem("No component")) { for (int id : ids) d.bodyProps[id].group.clear(); d.dirty = true; }
                ImGui::EndMenu();
            }
            if (sel.kind == PK::Body && ImGui::BeginMenu("Transparency")) {
                // applies to every selected body when this one is selected, else to this body
                std::vector<int> ids;
                if (app.sel().count(sel)) { for (auto& s2 : app.sel()) if (s2.kind == PK::Body) ids.push_back(s2.owner); }
                if (ids.empty()) ids.push_back(sel.owner);
                float o = 100.f * (d.bodyProps.count(sel.owner) ? d.bodyProps[sel.owner].opacity : 1.f);
                auto setO = [&](float v) { for (int id : ids) d.bodyProps[id].opacity = std::max(0.05f, std::min(1.f, v / 100.f)); d.dirty = true; app.requestRedraw(); };
                for (int pr : {100, 75, 50, 25, 10}) if (ImGui::MenuItem((std::to_string(pr) + "% opaque").c_str(), nullptr, std::fabs(o - pr) < 0.5f)) setO((float)pr);
                ImGui::Separator();
                ImGui::SetNextItemWidth(150 * S().uiScale);
                if (ImGui::SliderFloat("##op", &o, 5, 100, "%.0f %% opaque")) setO(o);
                ImGui::EndMenu();
            }
            if (sel.kind == PK::Body && ImGui::MenuItem("Export as STEP...")) { app.select(sel, false, false); std::string pth = plat::saveDialog("STEP|*.step", name + ".step", "Export body"); if (!pth.empty()) app.exportFile(pth, true); }
            if (sel.kind == PK::Body) {
                const Body* b = st.body(sel.owner);
                if (b && b->meshOnly && ImGui::MenuItem("Convert mesh to B-rep")) app.addFeature("meshtobrep", d.uniqueName("MeshToBRep"), {{"bodies", {sel.owner}}});
                if (b && b->meshOnly && ImGui::MenuItem("Split mesh into loose parts")) app.addFeature("meshsplit", d.uniqueName("SplitMesh"), {{"bodies", {sel.owner}}});
            }
            ImGui::EndPopup();
        }
        drawIcon(ImGui::GetWindowDrawList(), icon, ImVec2(p.x + 2, p.y + 1), s, col("text"), col("accent"));
        ImGui::PopID();
    };

    ImGuiTreeNodeFlags fl = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen;
    if (ImGui::TreeNodeEx("doc", fl, "%s  %s", d.name.c_str(), d.dirty ? "*" : "")) {
        if (ImGui::TreeNodeEx("Document Settings", ImGuiTreeNodeFlags_SpanAvailWidth)) {
            ImGui::TextDisabled("Units"); ImGui::SameLine();
            ImGui::SetNextItemWidth(80);
            const char* units[] = {"mm", "cm", "m", "in", "ft"};
            int cur = 0; for (int i = 0; i < 5; i++) if (S().units == units[i]) cur = i;
            if (ImGui::Combo("##units", &cur, units, 5)) S().units = units[cur];
            ImGui::TreePop();
        }
        bool originOpen = ImGui::TreeNodeEx("Origin", ImGuiTreeNodeFlags_SpanAvailWidth);
        uiMark("browser:node:Origin");
        if (originOpen) {
            for (auto& c : st.constructs) if (c.id < 0)
                row(Sel{c.type == CType::Plane ? PK::CPlane : c.type == CType::Axis ? PK::CAxis : PK::CPoint, c.id, 0},
                    c.type == CType::Plane ? "plane" : c.type == CType::Axis ? "axis" : "pt", c.name, "c:" + std::to_string(c.id), c.visible);
            ImGui::TreePop();
        }
        int reveal = app.revealBody; bool revealed = false;
        if (reveal >= 0 && !st.bodies.empty()) ImGui::SetNextItemOpen(true);
        bool bodiesOpen = false;
        if (!st.bodies.empty()) {
            bodiesOpen = ImGui::TreeNodeEx("Bodies", fl, "Bodies  (%d)", (int)st.bodies.size()); uiMark("browser:node:Bodies");
            if (ImGui::BeginPopupContextItem("##bodiesmenu")) {
                bool off = false; for (auto& b : st.bodies) off |= !b.visible;
                if (ImGui::MenuItem("Show all", nullptr, false, off)) { App* a = &app; app.deferred.push_back([a] { showAll(*a, true); }); }   // not while the rows are drawn
                uiMark("ctx:Show all"); ImGui::EndPopup();
            }
        }
        if (bodiesOpen) {
            auto groupOf = [&](int id) { auto it = d.bodyProps.find(id); return it == d.bodyProps.end() ? std::string() : it->second.group; };
            auto bodyRow = [&](const Body& b) {
                row(Sel{PK::Body, b.id, 0}, b.surface ? "patch" : b.meshOnly ? "fsphere" : "body", b.name, "b:" + std::to_string(b.id), b.visible, -1);
                if (b.id == reveal) { ImGui::SetScrollHereY(0.4f); revealed = true; }   // double-clicked in the viewport
            };
            // the assembly tree: a group path is "Assembly/Component". A node with nodes in it is an assembly, a node with parts only a component
            struct Node { std::string name, path; std::vector<Node> sub; std::vector<const Body*> parts; int n = 0; bool reveal = false; };
            Node root; for (auto& b : st.bodies) { std::string g = groupOf(b.id); if (g.empty()) continue; Node* q = &root; q->n++; for (size_t i = 0; i <= g.size();) { size_t k = g.find('/', i); if (k == std::string::npos) k = g.size(); std::string h = g.substr(i, k - i), p = g.substr(0, k); auto it = std::find_if(q->sub.begin(), q->sub.end(), [&](const Node& w) { return w.name == h; }); if (it == q->sub.end()) { q->sub.push_back({}); it = q->sub.end() - 1; it->name = h; it->path = p; } q = &*it; q->n++; q->reveal |= b.id == reveal; i = k + 1; } q->parts.push_back(&b); }
            static std::string renamingGroup, newUnder; static char grpBuf[64] = ""; std::string into, intoTo, ungroup, dropTo; bool dropBodies = false, dropped = false; std::string dropGroup;
            auto selBodies = [&](int id) { std::vector<int> ids; if (app.sel().count(Sel{PK::Body, id, 0})) for (auto& q : app.sel()) if (q.kind == PK::Body) ids.push_back(q.owner); if (ids.empty()) ids.push_back(id); return ids; };
            static std::vector<int> dragIds; auto dragBody = [&](const Body& b) { if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) { dragIds = selBodies(b.id); int k = 1; ImGui::SetDragDropPayload("C4D_PART", &k, sizeof k); if (dragIds.size() > 1) ImGui::Text("%d parts", (int)dragIds.size()); else ImGui::TextUnformatted(b.name.c_str()); ImGui::EndDragDropSource(); } };
            auto dropOn = [&](const std::string& path) { if (!ImGui::BeginDragDropTarget()) return; if (ImGui::AcceptDragDropPayload("C4D_PART")) { dropBodies = dropped = true; dropTo = path; } if (auto* q = ImGui::AcceptDragDropPayload("C4D_GROUP")) { dropped = true; dropGroup = std::string((const char*)q->Data, q->DataSize); dropTo = path; } ImGui::EndDragDropTarget(); };
            auto materialMenu = [&](const std::string& path) { if (!ImGui::BeginMenu("Material")) return; std::string now; bool same = true, first = true; for (int id : app.groupMembers(path)) { std::string m = d.bodyProps[id].material; if (first) { now = m; first = false; } else same &= m == now; } for (auto& m : materials()) { ImVec2 p = ImGui::GetCursorScreenPos(); if (ImGui::MenuItem(("      " + m.name).c_str(), nullptr, same && now == m.name)) api::call(app, "group.material", {{"group", path}, {"material", m.name}}); ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x + 3, p.y + 2), ImVec2(p.x + s, p.y + s - 1), ImGui::GetColorU32(ImVec4(m.r, m.g, m.b, 1))); } ImGui::EndMenu(); };
            std::function<void(const Node&, bool)> node = [&](const Node& N, bool top) {
                const bool assembly = !N.sub.empty(); const std::string& g = N.path; std::vector<int> ids = app.groupMembers(g); if (N.reveal) ImGui::SetNextItemOpen(true);
                bool vis = false; for (int id : ids) if (const Body* b = st.body(id)) vis |= b->visible; ImGui::PushID(g.c_str()); ImVec2 ep = ImGui::GetCursorScreenPos(); if (ImGui::InvisibleButton("##geye", ImVec2(s + 4, s + 2))) { for (int id : ids) d.setVisible("b:" + std::to_string(id), !vis); d.state(); app.requestRedraw(); } uiMark("browser:eye:" + g); drawIcon(ImGui::GetWindowDrawList(), vis ? "eye" : "eyeoff", ImVec2(ep.x + 2, ep.y + 1), s, vis ? col("text") : col("textDim"), col("accent")); ImGui::PopID(); ImGui::SameLine(0, 0);
                ImVec2 gp = ImGui::GetCursorScreenPos(); bool allSel = !ids.empty(); for (int id : ids) if (!app.sel().count(Sel{PK::Body, id, 0})) { allSel = false; break; } bool openG;
                const ImGuiTreeNodeFlags base = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow | (assembly || top ? 0 : 0) | (root.n < 60 || assembly ? ImGuiTreeNodeFlags_DefaultOpen : 0);
                if (renamingGroup == g) { openG = ImGui::TreeNodeEx(("##grp_" + g).c_str(), base | ImGuiTreeNodeFlags_AllowOverlap, "      "); ImGui::SameLine(); ImGui::SetNextItemWidth(-1); if (!ImGui::IsAnyItemActive()) ImGui::SetKeyboardFocusHere();
                    if (ImGui::InputText("##grn", grpBuf, sizeof grpBuf, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) { std::string to = grpBuf; std::replace(to.begin(), to.end(), '/', '-'); if (!to.empty()) api::call(app, "group.rename", {{"group", g}, {"to", to}}); renamingGroup.clear(); } if (ImGui::IsItemDeactivated()) renamingGroup.clear(); }
                else openG = ImGui::TreeNodeEx(("##grp_" + g).c_str(), base | (allSel ? ImGuiTreeNodeFlags_Selected : 0), "      %s  (%d)%s", N.name.c_str(), N.n, g == app.activeGroup ? "   - building here" : "");
                uiMark("browser:group:" + g);
                auto selectGroup = [&] { app.sel().clear(); for (int id : ids) app.sel().insert(Sel{PK::Body, id, 0}); };
                // a click on the name selects everything in it (Ctrl adds), so Move / Rotate / Scale act on all of it
                if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen()) { if (!ImGui::GetIO().KeyCtrl) app.sel().clear(); for (int id : ids) app.sel().insert(Sel{PK::Body, id, 0}); if (app.tool) app.tool->onSelection(app); app.requestRedraw(); }
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) { renamingGroup = g; snprintf(grpBuf, sizeof grpBuf, "%s", N.name.c_str()); }
                if (ImGui::BeginDragDropSource()) { ImGui::SetDragDropPayload("C4D_GROUP", g.data(), g.size()); ImGui::TextUnformatted(N.name.c_str()); ImGui::EndDragDropSource(); } dropOn(g);
                drawIcon(ImGui::GetWindowDrawList(), assembly ? "assembly" : "component", ImVec2(gp.x + ImGui::GetTreeNodeToLabelSpacing() - 2, gp.y + 1), s, col("construction"), col("accent"));
                if (ImGui::BeginPopupContextItem()) {
                    ImGui::TextDisabled("%s, %d parts", assembly ? "Assembly" : "Component", N.n); ImGui::Separator();
                    if (ImGui::MenuItem("Select all")) selectGroup();
                    if (ImGui::MenuItem("Zoom to it")) { selectGroup(); app.fitView(true, true); }
                    if (ImGui::MenuItem(vis ? "Hide" : "Show")) { for (int id : ids) d.setVisible("b:" + std::to_string(id), !vis); d.state(); }
                    if (ImGui::MenuItem("Show only this")) { showOnly(app, ids); } uiMark("ctx:group only"); if (ImGui::MenuItem("Show all parts")) showAll(app);
                    ImGui::Separator(); materialMenu(g); uiMark("ctx:group material");
                    if (ImGui::BeginMenu("Put into assembly")) { std::function<void(const Node&)> pick = [&](const Node& q) { for (auto& w : q.sub) { if (w.path != g && !startsWith(w.path, g + "/") && w.path != groupParent(g) && (!w.sub.empty() || w.path.find('/') == std::string::npos)) if (ImGui::MenuItem((std::string(2 * std::count(w.path.begin(), w.path.end(), '/'), ' ') + w.name).c_str())) { into = g; intoTo = w.path; } pick(w); } }; pick(root); if (!groupParent(g).empty() && ImGui::MenuItem("Top level")) { into = g; intoTo = "\n"; } ImGui::Separator(); static char na[64] = ""; ImGui::SetNextItemWidth(170 * S().uiScale); if (ImGui::InputTextWithHint("##newasm", "new assembly, Enter", na, sizeof na, ImGuiInputTextFlags_EnterReturnsTrue) && na[0]) { into = g; intoTo = groupParent(g).empty() ? std::string(na) : groupParent(g) + "/" + na; na[0] = 0; ImGui::CloseCurrentPopup(); } uiMark("ctx:newassembly"); ImGui::EndMenu(); } uiMark("ctx:group into");
                    if (ImGui::MenuItem("Build into it", nullptr, app.activeGroup == g)) app.activeGroup = app.activeGroup == g ? std::string() : g; uiMark("ctx:group build");
                    if (ImGui::MenuItem("Rename")) { renamingGroup = g; snprintf(grpBuf, sizeof grpBuf, "%s", N.name.c_str()); }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Move / Rotate", "M")) { if (app.tool) app.endTool(false); selectGroup(); app.startTool("so.move"); } uiMark("ctx:group move");
                    if (ImGui::MenuItem("Scale")) { if (app.tool) app.endTool(false); selectGroup(); app.startTool("so.scale"); } uiMark("ctx:group scale");
                    if (ImGui::MenuItem("Dissolve (parts stay)")) ungroup = g;
                    ImGui::EndPopup();
                }
                if (openG) { for (auto& w : N.sub) node(w, false); for (auto* b : N.parts) { bodyRow(*b); dragBody(*b); } ImGui::TreePop(); }
            };
            for (auto& w : root.sub) node(w, true);
            // changes are made after the tree is drawn
            if (!into.empty()) app.groupInto(into, intoTo == "\n" ? std::string() : intoTo);
            if (!ungroup.empty()) api::call(app, "group.ungroup", {{"group", ungroup}});
            if (dropped) { if (dropBodies) { for (int id : dragIds) d.bodyProps[id].group = dropTo; d.dirty = true; } else if (!dropGroup.empty()) app.groupInto(dropGroup, dropTo); app.requestRedraw(); }
            for (auto& b : st.bodies) if (groupOf(b.id).empty()) { bodyRow(b); dragBody(b); }
            ImGui::TreePop();
        }
        if (reveal >= 0 && (revealed || st.bodies.empty())) app.revealBody = -1;
        if (!st.sketches.empty() && ImGui::TreeNodeEx("Sketches", fl, "Sketches  (%d)", (int)st.sketches.size())) {
            for (auto& sk : st.sketches) row(Sel{PK::Sketch, sk.fid, 0}, "skitem", sk.name, "s:" + std::to_string(sk.fid), sk.visible, sk.fid);
            ImGui::TreePop();
        }
        int nc = 0; for (auto& c : st.constructs) if (c.id >= 0) nc++;
        if (nc && ImGui::TreeNodeEx("Construction", fl)) {
            for (auto& c : st.constructs) if (c.id >= 0)
                row(Sel{c.type == CType::Plane ? PK::CPlane : c.type == CType::Axis ? PK::CAxis : PK::CPoint, c.id, 0},
                    c.type == CType::Plane ? "plane" : c.type == CType::Axis ? "axis" : "pt", c.name, "c:" + std::to_string(c.id), c.visible, c.fid);
            ImGui::TreePop();
        }
        if (!st.forms.empty() && ImGui::TreeNodeEx("Form Bodies", fl)) {
            for (auto& f : st.forms) row(Sel{PK::Body, f.id, 0}, "form", f.name, "f:" + std::to_string(f.id), f.visible, f.fid);
            ImGui::TreePop();
        }
        if (!st.canvases.empty() && ImGui::TreeNodeEx("Canvases", fl)) {
            for (auto& c : st.canvases) row(Sel{PK::Canvas, c.id, 0}, "canvas", c.name, "v:" + std::to_string(c.id), c.visible, c.fid);
            ImGui::TreePop();
        }
        if (app.tab().analysis || app.tab().clip || S().showFlow) {
            if (ImGui::TreeNodeEx("Analysis", fl)) {
                if (S().showFlow) { ImGui::Text("Flow lines"); ImGui::SameLine(); if (ImGui::SmallButton("off##fl")) { S().showFlow = false; app.requestRedraw(); } }
                const char* names[] = {"", "Zebra", "Curvature Map", "Draft", "Isocurve", "Metal studio"};
                if (app.tab().analysis) { ImGui::Text("%s", names[app.tab().analysis]); ImGui::SameLine(); if (ImGui::SmallButton("off##an")) { app.tab().analysis = 0; app.tab().analysisLines.clear(); } }
                if (app.tab().clip) { ImGui::Text("Section"); ImGui::SameLine(); if (ImGui::SmallButton("off##cl")) app.tab().clip = false; }
                if (!app.tab().analysisLines.empty() && !app.tab().analysis) { ImGui::Text("Overlay"); ImGui::SameLine(); if (ImGui::SmallButton("off##ov")) app.tab().analysisLines.clear(); }
                ImGui::TreePop();
            }
        }
        ImGui::TreePop();
    }
    rows = curRows;
    ImGui::End();
}

// ================================================================ timeline
void timeline(App& app) {
    ImGui::SetNextWindowSize(ImVec2(800, 120), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("HISTORY", &S().showTimeline, ImGuiWindowFlags_NoScrollbar)) { ImGui::End(); return; }
    Document& d = app.doc();
    float sc = S().uiScale;
    static int selFeature = -1;
    // branch bar
    ImGui::SetNextItemWidth(160 * sc);
    if (ImGui::BeginCombo("##branch", d.br().name.c_str())) {
        for (int i = 0; i < (int)d.branches.size(); i++) {
            auto& b = d.branches[i];
            std::string l = b.name + (b.parent >= 0 ? strf("   (from %s @%d)", d.branches[b.parent].name.c_str(), b.forkAt) : "");
            if (ImGui::Selectable(l.c_str(), i == d.cur)) { if (app.inSketch()) app.finishSketch(true); d.switchBranch(i); app.afterModelChange(); }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (iconButton("branch", "branch", 14 * sc, false, "Branch the design from the history marker")) { d.branchFromMarker(""); app.afterModelChange(); }
    ImGui::SameLine();
    if (d.branches.size() > 1) { if (ImGui::SmallButton("Delete branch")) { d.deleteBranch(d.cur); app.afterModelChange(); } ImGui::SameLine(); }
    ImGui::TextDisabled("|"); ImGui::SameLine();
    int n = (int)d.feats().size();
    if (ImGui::SmallButton("|<")) { d.setMarker(0); app.afterModelChange(); } ImGui::SameLine();
    if (ImGui::SmallButton("<")) { d.setMarker(d.marker() - 1); app.afterModelChange(); } ImGui::SameLine();
    if (ImGui::SmallButton(">")) { d.setMarker(d.marker() + 1); app.afterModelChange(); } ImGui::SameLine();
    if (ImGui::SmallButton(">|")) { d.setMarker(n); app.afterModelChange(); } ImGui::SameLine();
    ImGui::TextDisabled("step %d / %d", d.marker(), n);
    if (d.marker() < n) {
        // rolled back: anything edited or added here is replayed by every later step
        ImGui::SameLine(); ImGui::TextColored(colv("accent"), "  Rolled back: edits here carry through to the latest step.");
        ImGui::SameLine(); if (ImGui::SmallButton("Go to latest")) { if (app.inSketch()) app.finishSketch(true); d.setMarker(n); app.afterModelChange(); }
    }
    if (selFeature >= 0) { Feature* f = d.feature(selFeature); if (f) { ImGui::SameLine(); ImGui::TextDisabled("|  %s  %s", f->name.c_str(), f->error.empty() ? "" : ("ERROR: " + f->error).c_str()); } }

    // strip
    float cell = std::round(30 * sc), gap = 4 * sc;
    ImGui::BeginChild("##strip", ImVec2(0, 0), 0, ImGuiWindowFlags_HorizontalScrollbar);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetCursorScreenPos();
    float stripY = o.y + 4 * sc;
    auto xOf = [&](int i) { return o.x + 10 * sc + i * (cell + gap); };
    static bool dragging = false;
    for (int i = 0; i < n; i++) {
        Feature& f = d.feats()[i];
        ImVec2 a(xOf(i), stripY), b(a.x + cell, a.y + cell);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(f.id);
        bool clicked = ImGui::InvisibleButton("##f", ImVec2(cell, cell));
        bool hv = ImGui::IsItemHovered();
        bool rolled = i >= d.marker();
        bool sel = selFeature == f.id;
        if (sel) dl->AddRectFilled(a, b, col("accent", 0.25f)); else if (hv) dl->AddRectFilled(a, b, col("buttonHover"));
        if (!f.error.empty()) dl->AddRect(a, b, col("error"), 0, 0, 1.5f);
        ImU32 base = rolled || f.suppressed ? col("textDim", 0.6f) : col("text");
        drawIcon(dl, featureIcon(f.type), ImVec2(a.x + cell * 0.15f, a.y + cell * 0.15f), cell * 0.7f, base, rolled ? base : col("accent"));
        if (f.suppressed) dl->AddLine(ImVec2(a.x + 2, b.y - 2), ImVec2(b.x - 2, a.y + 2), col("error"), 1.2f);
        if (hv) ImGui::SetTooltip("%s  [%s]%s%s\nDouble-click to edit, right-click for options", f.name.c_str(), f.type.c_str(), f.suppressed ? "  (suppressed)" : "", f.error.empty() ? "" : ("\nERROR: " + f.error).c_str());
        if (clicked) selFeature = f.id;
        if (hv && ImGui::IsMouseDoubleClicked(0)) app.editFeature(f.id);
        if (ImGui::BeginPopupContextItem()) {
            selFeature = f.id;
            if (ImGui::MenuItem("Edit Feature")) app.editFeature(f.id);
            if (ImGui::MenuItem("Roll History Marker Here")) { d.setMarker(i + 1); app.afterModelChange(); }
            if (ImGui::MenuItem("Roll Before This")) { d.setMarker(i); app.afterModelChange(); }
            if (ImGui::MenuItem("Branch From Here")) { d.setMarker(i + 1); d.branchFromMarker(""); app.afterModelChange(); }
            if (ImGui::MenuItem(f.suppressed ? "Unsuppress" : "Suppress")) { d.suppressFeature(f.id, !f.suppressed); app.afterModelChange(); }
            static char nb[128];
            if (ImGui::BeginMenu("Rename")) { if (ImGui::IsWindowAppearing()) snprintf(nb, sizeof nb, "%s", f.name.c_str()); if (ImGui::InputText("##n", nb, sizeof nb, ImGuiInputTextFlags_EnterReturnsTrue)) { d.renameFeature(f.id, nb); ImGui::CloseCurrentPopup(); } ImGui::EndMenu(); }
            if (ImGui::MenuItem("Delete")) { int id = f.id; ImGui::EndPopup(); ImGui::PopID(); d.removeFeature(id); app.afterModelChange(); ImGui::EndChild(); ImGui::End(); return; }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    // marker
    float mx = xOf(d.marker()) - gap / 2;
    ImGui::SetCursorScreenPos(ImVec2(mx - 5 * sc, stripY - 2));
    ImGui::InvisibleButton("##marker", ImVec2(10 * sc, cell + 8 * sc));
    bool mh = ImGui::IsItemHovered() || ImGui::IsItemActive();
    if (ImGui::IsItemActivated()) dragging = true;
    if (dragging) {
        if (!ImGui::IsMouseDown(0)) dragging = false;
        else {
            float rel = ImGui::GetIO().MousePos.x - (o.x + 10 * sc) + (cell + gap) / 2;
            int m = std::max(0, std::min(n, (int)std::floor(rel / (cell + gap))));
            if (m != d.marker()) { if (app.inSketch()) app.finishSketch(true); d.setMarker(m); app.afterModelChange(); }
        }
    }
    dl->AddRectFilled(ImVec2(mx - (mh ? 2.5f : 1.5f) * sc, stripY - 2), ImVec2(mx + (mh ? 2.5f : 1.5f) * sc, stripY + cell + 4 * sc), col("accent"));
    dl->AddTriangleFilled(ImVec2(mx - 6 * sc, stripY - 4), ImVec2(mx + 6 * sc, stripY - 4), ImVec2(mx, stripY + 3 * sc), col("accent"));
    if (mh) ImGui::SetTooltip("History marker — drag to go back in time");
    ImGui::SetCursorScreenPos(ImVec2(xOf(n) + 20 * sc, stripY));
    ImGui::Dummy(ImVec2(1, cell));
    if (n == 0) { ImGui::SetCursorScreenPos(ImVec2(o.x + 30 * sc, stripY + 6 * sc)); ImGui::TextDisabled("History is empty — create a sketch (Create Sketch) or a primitive to start."); }
    ImGui::EndChild();
    ImGui::End();
}

// ================================================================ AGENT panel
// Chat: the conversation with Claude (pasted images, questions with options, the build plan, every step).
// Log: the status log and the command line.

static void thumb(const AgentImage& im, float h) {
    if (!im.tex || im.h <= 0) return;
    float w = h * im.w / (float)im.h;
    ImGui::Image((ImTextureID)(intptr_t)(im.thumb ? im.thumb : im.tex), ImVec2(w, h));
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        float s = std::min(1.0f, 380 * S().uiScale / (float)std::max(im.w, im.h));
        ImGui::Image((ImTextureID)(intptr_t)im.tex, ImVec2(im.w * s, im.h * s));
        ImGui::TextDisabled("%d x %d  %s", im.w, im.h, fileName(im.path).c_str());
        ImGui::EndTooltip();
    }
}

static void enableMcpButton(App& app) {
    ImGui::PushStyleColor(ImGuiCol_Button, colv("accent", 0.85f)); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colv("accent")); ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
    if (ImGui::SmallButton("Enable MCP")) app.showControl = true;
    ImGui::PopStyleColor(3);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Choose Claude or an open source model: the local server (127.0.0.1) starts");
}

// chat text that can be selected and copied (drag to select, Ctrl+C, Ctrl+A; right-click: Copy message / Copy chat)
static std::string chatTranscript() {
    std::string t;
    for (auto& m : agent().msgs) {
        const char* who = m.kind == AgentMsg::User ? "YOU" : m.kind == AgentMsg::Text ? (drive::on() ? "CLAUDE" : "AGENT") : m.kind == AgentMsg::Ask ? "QUESTION" : m.kind == AgentMsg::Step ? "  >" : "";
        t += (*who ? std::string(who) + ": " : std::string()) + m.text;
        for (auto& o : m.options) t += "\n  - " + o.label;
        t += "\n";
    }
    return t;
}
static void copyText(const char* id, const std::string& s, ImVec4 color) {
    if (s.empty()) return;
    float w = std::max(40.f, ImGui::GetContentRegionAvail().x);
    // The box must be as tall as the text it wraps. The text field keeps the width of a scroll bar free when it wraps, so a height
    // measured at the full width came out a line short: the last line was cropped behind a small scroll bar. No scroll bar here,
    // and the lines are counted with the same wrap function and width as the field uses.
    ImGuiContext& g = *ImGui::GetCurrentContext();
    int lines = 0;
    for (const char *p = s.c_str(), *e = p + s.size(); p < e; p = *p == '\n' ? p + 1 : p) {
        lines++;
        const char* q = ImFontCalcWordWrapPositionEx(g.Font, g.FontSize, p, e, w, ImDrawTextFlags_WrapKeepBlanks);
        if (q == p && *q != '\n') q++;      // never stand still
        p = q;
    }
    if (s.back() == '\n') lines++;
    float h = lines * ImGui::GetTextLineHeight() + ImGui::GetTextLineHeight() * 0.35f;
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0)); ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0)); ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::InputTextMultiline(id, (char*)s.c_str(), s.size() + 1, ImVec2(w, h), ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_WordWrap | ImGuiInputTextFlags_NoHorizontalScroll);
    ImGui::PopStyleVar(3); ImGui::PopStyleColor(2);
    if (ImGui::BeginPopupContextItem((std::string(id) + "ctx").c_str())) {
        if (ImGui::MenuItem("Copy message")) plat::setClipboard(s);
        if (ImGui::MenuItem("Copy chat")) plat::setClipboard(chatTranscript());
        ImGui::EndPopup();
    }
}

static void chatTab(App& app) {
    Agent& ag = agent();
    float sc = S().uiScale;
    const ImGuiStyle& st = ImGui::GetStyle();
    // Claude session: Claude watches this chat, then drives the cursor (records the screen)
    {
        bool on = drive::on();
        bool noMode = !on && !app.sessionStarted;   // no MCP / Offline choice yet
        bool blocked = !on && (app.offline || noMode);   // a Claude session needs MCP mode (the local API server)
        ImGui::PushStyleColor(ImGuiCol_Button, on ? colv("panel2") : colv("accent", 0.9f)); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, on ? colv("border") : colv("accent"));
        ImGui::PushStyleColor(ImGuiCol_Text, on ? colv("text") : ImVec4(1, 1, 1, 1));
        if (blocked) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.45f);   // dimmed, still clickable: a click says what to do
        bool clicked = ImGui::Button(on ? "End Claude session" : "Connect Claude", ImVec2(150 * sc, 0));
        if (blocked) ImGui::PopStyleVar();
        uiMark("drive:session");
        ImGui::PopStyleColor(3);
        if (clicked) { if (on) drive::end(app, "you ended it"); else drive::start(app); }   // start() asks for MCP when it is not on
        if (blocked && ImGui::IsItemHovered())
            ImGui::SetTooltip(noMode ? "Choose Claude in the start window first."
                                     : "4D CASE is in manual mode. Click Enable MCP and choose Claude, then Connect Claude.");
        else if (ImGui::IsItemHovered())
            ImGui::SetTooltip(on ? "End the session: Claude stops watching and the screen recording is saved (temp/video)."
                                 : "Start a session with Claude: the screen is recorded and your messages here (and pasted drawings) go to Claude.\n"
                                   "Claude then takes the cursor to build - an orange frame shows it (not in the video).\n"
                                   "While Claude drives: Esc stops it, P pauses, shaking the mouse hard pauses (a slight touch does not).\nBridge folder: %s", drive::folder().c_str());
        ImGui::SameLine();
        if (on) {
            bool rec = testrec::active();
            bool here = drive::watching();
            ImGui::TextColored(drive::control() ? colv("accent") : here ? colv("ok") : colv("textDim"), "%s",
                               drive::control() ? (drive::paused() ? "PAUSED" : "CLAUDE DRIVING") : here ? "CLAUDE CONNECTED" : "WAITING FOR CLAUDE");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(here ? "Claude is connected to this session and reads your messages." :
                                                                 "The session is open but Claude is not connected right now.\nMessages you send wait in the bridge folder until it is.");
            if (rec) {
                ImGui::SameLine(); ImGui::TextColored(testrec::paused() ? colv("textDim") : colv("error"), "%s", testrec::paused() ? "REC paused" : "REC");
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("The recording skips the time when nothing happens for 5 s (Claude thinking) and goes on by itself.");
            }
        } else if (noMode) ImGui::TextColored(colv("accent"), "choose who controls 4D CASE first");
        else if (blocked) { enableMcpButton(app); ImGui::SameLine(); ImGui::TextDisabled("needs MCP mode"); }
        else ImGui::TextDisabled("records the screen");
    }
    // actions
    if (!app.sessionStarted) ImGui::TextDisabled("Choose who controls 4D CASE in the start window");
    else if (app.offline) { if (!drive::on()) ImGui::TextDisabled("Manual mode: the agent and Claude sessions need MCP"); }
    else {
        if (ImGui::SmallButton("New chat")) ag.reset();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Start a new conversation (the design stays)");
        ImGui::SameLine();
        if (ImGui::SmallButton("Copy chat")) plat::setClipboard(chatTranscript());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Copy the whole conversation as text (or select text in a message and press Ctrl+C)");
        ImGui::SameLine();
        if (ImGui::SmallButton("Claude + MCP")) app.openClaudeConsole();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Open Claude Code in PowerShell with the 4D CASE MCP server attached.\nFirst time: sign in there with /login.");
    }
    std::string info = ag.steps ? strf("%d steps", ag.steps) : std::string();
    if (testrec::active() && !drive::on()) info += (info.empty() ? "" : "  ") + std::string("TEST REC");   // a session shows its own REC
    if (!info.empty()) { ImGui::SameLine(); ImGui::TextColored(testrec::active() ? colv("error") : colv("textDim"), "%s", info.c_str()); }
    // plan
    if (!ag.plan.empty()) {
        int done = 0; for (auto& t : ag.plan) done += t.status == "done";
        // folded by default to one line with the current task, so the conversation keeps the room (click to see all)
        std::string cur; for (auto& t : ag.plan) if (t.status == "active") { cur = t.title; break; }
        if (ImGui::CollapsingHeader(strf("PLAN   %d / %d%s###agentplan", done, (int)ag.plan.size(), cur.empty() ? "" : ("   -   " + cur).c_str()).c_str())) {
            for (size_t i = 0; i < ag.plan.size(); i++) {
                auto& t = ag.plan[i];
                ImU32 c = t.status == "done" ? col("ok") : t.status == "active" ? col("accent") : col("textDim");
                ImVec2 p = ImGui::GetCursorScreenPos(); float r = 4 * sc, cy = p.y + ImGui::GetTextLineHeight() / 2;
                ImDrawList* dl = ImGui::GetWindowDrawList();
                if (t.status == "done") dl->AddCircleFilled(ImVec2(p.x + r + 2, cy), r, c);
                else if (t.status == "active") { dl->AddCircle(ImVec2(p.x + r + 2, cy), r, c, 12, 2); dl->AddCircleFilled(ImVec2(p.x + r + 2, cy), r * 0.45f, c); }
                else dl->AddCircle(ImVec2(p.x + r + 2, cy), r, c, 12, 1.2f);
                ImGui::Dummy(ImVec2(2 * r + 6, 0)); ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Text, t.status == "pending" ? colv("textDim") : colv("text"));
                ImGui::TextWrapped("%d. %s", (int)i + 1, t.title.c_str());
                ImGui::PopStyleColor();
            }
        }
    }
    // conversation
    float thumbH = 48 * sc;
    float inputH = ImGui::GetFrameHeightWithSpacing() + (ag.pending.empty() ? 0 : thumbH + st.ItemSpacing.y) + 4;
    ImGui::BeginChild("##chat", ImVec2(-1, -inputH), ImGuiChildFlags_Borders);
    if (ag.msgs.empty()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextDisabled("Design with the agent. Paste a reference picture (Ctrl+V) or drop one here, then say what to build - "
                            "e.g. \"build a 1:1 motorbike from this image\". The agent asks what it needs to know, shows a plan, "
                            "then builds it step by step in the viewport and in HISTORY.");
        ImGui::PopTextWrapPos();
    }
    auto head = [&](const char* who, ImU32 c, double t) {
        ImGui::PushStyleColor(ImGuiCol_Text, c); ImGui::TextUnformatted(who); ImGui::PopStyleColor();
        ImGui::SameLine(); ImGui::TextDisabled("%d:%02d", (int)t / 60, (int)t % 60);
    };
    ImGui::PushTextWrapPos(0);
    int answerIdx = -1;
    for (size_t i = 0; i < ag.msgs.size(); i++) {
        AgentMsg& m = ag.msgs[i];
        ImGui::PushID((int)i);
        switch (m.kind) {
        case AgentMsg::User:
            ImGui::Spacing(); head("YOU", col("accent"), m.t);
            copyText("##t", m.text, colv("text"));
            for (size_t k = 0; k < m.images.size(); k++) { if (k) ImGui::SameLine(); thumb(m.images[k], 72 * sc); }
            break;
        case AgentMsg::Text:
            ImGui::Spacing(); head(drive::on() ? "CLAUDE" : "AGENT", col("text"), m.t);
            copyText("##t", m.text, colv("text"));
            for (size_t k = 0; k < m.images.size(); k++) { if (k) ImGui::SameLine(); thumb(m.images[k], 72 * sc); }
            break;
        case AgentMsg::Step:
            copyText("##t", "   > " + m.text, colv("textDim"));
            break;
        case AgentMsg::Ask: {
            ImGui::Spacing(); head("AGENT ASKS", col("accent"), m.t);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->ChannelsSplit(2); dl->ChannelsSetCurrent(1);
            ImGui::BeginGroup();
            ImGui::Indent(6 * sc);
            copyText("##q", m.text, colv("text"));
            bool locked = m.answered || ag.running();
            for (size_t k = 0; k < m.options.size(); k++) {
                ImGui::PushID((int)k);
                bool picked = std::find(m.picked.begin(), m.picked.end(), (int)k) != m.picked.end();
                if (m.multi) {
                    if (locked) ImGui::BeginDisabled();
                    if (ImGui::Checkbox(m.options[k].label.c_str(), &picked)) {
                        if (picked) m.picked.push_back((int)k); else m.picked.erase(std::remove(m.picked.begin(), m.picked.end(), (int)k), m.picked.end());
                    }
                    if (locked) ImGui::EndDisabled();
                } else {
                    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0, 0.5f));
                    if (picked) ImGui::PushStyleColor(ImGuiCol_Button, colv("accent", 0.6f));
                    if (locked) ImGui::BeginDisabled(!picked || !m.answered);
                    if (ImGui::Button(m.options[k].label.c_str(), ImVec2(-6 * sc, 0)) && !locked) { m.picked = {(int)k}; answerIdx = (int)i; }
                    uiMark(strf("ask:%d:%d", (int)i, (int)k));
                    if (locked) ImGui::EndDisabled();
                    if (picked) ImGui::PopStyleColor();
                    ImGui::PopStyleVar();
                }
                if (!m.options[k].desc.empty()) { ImGui::Indent(14 * sc); ImGui::TextDisabled("%s", m.options[k].desc.c_str()); ImGui::Unindent(14 * sc); }
                ImGui::PopID();
            }
            if (m.multi && !locked) { if (ImGui::Button("Send answer") && !m.picked.empty()) answerIdx = (int)i; }
            if (!m.answered) ImGui::TextDisabled(ag.running() ? "(the agent is finishing its turn ...)" : "Pick an option - or type another answer below.");
            ImGui::Unindent(6 * sc);
            ImGui::EndGroup();
            ImVec2 a0 = ImGui::GetItemRectMin(), a1 = ImGui::GetItemRectMax();
            dl->ChannelsSetCurrent(0);
            dl->AddRectFilled(ImVec2(a0.x - 2, a0.y - 3), ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x, a1.y + 3), col("panel2"));
            dl->AddRect(ImVec2(a0.x - 2, a0.y - 3), ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x, a1.y + 3), m.answered ? col("border") : col("accent", 0.8f));
            dl->ChannelsMerge();
            break;
        }
        case AgentMsg::Info:
            copyText("##t", m.text, colv("textDim"));
            break;
        case AgentMsg::Error:
            copyText("##t", m.text, colv("error"));
            break;
        }
        ImGui::PopID();
    }
    if (ag.running()) {
        ImGui::Spacing();
        ImVec2 p = ImGui::GetCursorScreenPos(); float r = 5 * sc; float t = (float)(nowSec() * 6);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->PathArcTo(ImVec2(p.x + r + 2, p.y + ImGui::GetTextLineHeight() / 2), r, t, t + 2.0f, 12); dl->PathStroke(col("accent"), ImDrawFlags_None, 2.0f);
        ImGui::Dummy(ImVec2(2 * r + 6, 0)); ImGui::SameLine();
        ImGui::TextDisabled("The agent is working ...");
        app.requestRedraw();
    } else if (drive::on()) {
        // what Claude is doing: a spinning ring of dots + the activity + how long it has been going (like Claude Desktop)
        drive::Activity act = drive::activity();
        ImGui::Spacing();
        ImVec2 p = ImGui::GetCursorScreenPos(); float r = 6 * sc, cy = p.y + ImGui::GetTextLineHeight() / 2, cx = p.x + r + 2;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (act.kind == 1) {
            double t = nowSec();
            for (int k = 0; k < 8; k++) {
                float ang = (float)(k * 2 * M_PI / 8), ph = (float)std::fmod(t * 1.6 - k / 8.0 + 8, 1.0);
                dl->AddCircleFilled(ImVec2(cx + std::cos(ang) * r, cy + std::sin(ang) * r), 1.7f * sc, col("accent", 0.25f + 0.75f * (1 - ph)));
            }
            app.requestRedraw();
        } else dl->AddCircleFilled(ImVec2(cx, cy), r * 0.5f, act.kind == 2 ? col("ok") : col("textDim"));
        if (act.kind == 3) app.requestRedraw();
        ImGui::Dummy(ImVec2(2 * r + 8 * sc, 0)); ImGui::SameLine();
        if (act.kind == 1) {
            int s = (int)act.seconds;
            ImGui::PushStyleColor(ImGuiCol_Text, colv("text")); ImGui::TextWrapped("%s   %s", act.text.c_str(), s >= 60 ? strf("%dm %02ds", s / 60, s % 60).c_str() : strf("%ds", s).c_str()); ImGui::PopStyleColor();
        } else ImGui::TextDisabled("%s", act.text.c_str());
    }
    ImGui::PopTextWrapPos();
    // always show the newest: stick to the bottom (new messages, the activity line, cards) unless the designer scrolled up
    static int lastRev = -1; static bool stick = true;
    if (ImGui::IsWindowHovered() && ImGui::GetIO().MouseWheel > 0) stick = false;
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 2) stick = true;
    if (ag.rev != lastRev) { stick = true; lastRev = ag.rev; }
    if (stick) ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();
    if (answerIdx >= 0) ag.answer(app, answerIdx);
    // images waiting to be sent
    for (size_t k = 0; k < ag.pending.size(); k++) {
        if (k) ImGui::SameLine();
        ImGui::PushID((int)k + 1000);
        ImVec2 p = ImGui::GetCursorScreenPos();
        thumb(ag.pending[k], thumbH);
        ImVec2 e = ImGui::GetItemRectMax();
        ImGui::SetCursorScreenPos(ImVec2(e.x - ImGui::GetFrameHeight() * 0.8f, p.y));
        if (ImGui::SmallButton("x")) { ag.removePending((int)k); ImGui::PopID(); break; }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Remove this image");
        ImGui::SetCursorScreenPos(ImVec2(e.x + st.ItemSpacing.x, p.y)); ImGui::Dummy(ImVec2(0, thumbH));
        ImGui::PopID();
    }
    // message line
    static char buf[2048] = "";
    float bw = ImGui::CalcTextSize("Send").x + st.FramePadding.x * 2 + 8 * sc;
    float uw = ImGui::CalcTextSize("Image").x + st.FramePadding.x * 2 + 4 * sc;
    if (ImGui::Button("Image", ImVec2(uw, 0))) {
        std::string f = plat::openDialog("Images|*.png;*.jpg;*.jpeg;*.bmp", "Reference image for the agent");
        if (!f.empty() && !ag.attachFile(f)) Log::warn("Cannot attach %s", f.c_str());
    }
    uiMark("agent:image");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Upload a reference image (technical drawing, sketch, photo) - or paste one with Ctrl+V, or drop it here");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-bw - st.ItemSpacing.x);
    if (app.focusCmd) { ImGui::SetKeyboardFocusHere(); app.focusCmd = false; }
    // the message line keeps its selection so the right-click menu can cut / copy / paste like any text box
    static int selA = 0, selB = 0, caret = 0; static bool selectAll = false;
    auto cb = [](ImGuiInputTextCallbackData* d) -> int {
        bool* all = (bool*)d->UserData;
        if (*all) { d->SelectAll(); *all = false; }
        selA = std::min(d->SelectionStart, d->SelectionEnd); selB = std::max(d->SelectionStart, d->SelectionEnd); caret = d->CursorPos;
        return 0;
    };
    bool go = ImGui::InputTextWithHint("##agentin", ag.running() ? "The agent is working ... (Stop to interrupt)" : "Message the agent  -  Ctrl+V pastes an image",
                                       buf, sizeof buf, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackAlways, cb, &selectAll);
    uiMark("agent:input");
    if (ImGui::BeginPopupContextItem("##inctx")) {
        std::string t = buf; int n = (int)t.size(); int a = std::min(selA, n), b = std::min(selB, n), c = std::min(caret, n);
        bool hasSel = b > a;
        if (ImGui::MenuItem("Cut", "Ctrl+X", false, hasSel)) { plat::setClipboard(t.substr(a, b - a)); t.erase(a, b - a); snprintf(buf, sizeof buf, "%s", t.c_str()); selA = selB = caret = a; }
        if (ImGui::MenuItem("Copy", "Ctrl+C", false, hasSel || n > 0)) plat::setClipboard(hasSel ? t.substr(a, b - a) : t);
        if (ImGui::MenuItem("Paste", "Ctrl+V")) {
            if (!agent().pasteClipboard()) {   // a picture goes to the attachments; text goes where the caret was
                std::string clip = plat::getClipboard();
                int at = hasSel ? a : c; if (hasSel) t.erase(a, b - a);
                t.insert((size_t)std::min(at, (int)t.size()), clip);
                snprintf(buf, sizeof buf, "%s", t.c_str()); selA = selB = caret = at + (int)clip.size();
            } else app.agentShowChat = true;
        }
        if (ImGui::MenuItem("Select all", "Ctrl+A", false, n > 0)) { selectAll = true; app.focusCmd = true; }
        if (ImGui::MenuItem("Clear", nullptr, false, n > 0)) { buf[0] = 0; selA = selB = caret = 0; }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    if (ag.running()) { if (ImGui::Button("Stop", ImVec2(bw, 0))) ag.stop(); }
    else if (ImGui::Button("Send", ImVec2(bw, 0))) go = true;
    uiMark("agent:send");
    if (go && !ag.running() && (buf[0] || !ag.pending.empty())) { ag.send(app, buf); buf[0] = 0; ImGui::SetKeyboardFocusHere(-1); }
}

static void logTab(App& app) {
    float sc = S().uiScale;
    // filters + actions
    static bool showDbg = false, onlyErr = false;
    static std::string cache; static size_t cachedCount = (size_t)-1; static bool lastErr = false, lastDbg = false;
    // items wrap to the next row when the panel is narrow, so every button stays reachable
    const ImGuiStyle& st = ImGui::GetStyle();
    float rowRight = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    auto flow = [&](float w) { if (ImGui::GetItemRectMax().x + st.ItemSpacing.x + w <= rowRight) ImGui::SameLine(); };
    auto btnW = [&](const char* t) { return ImGui::CalcTextSize(t).x + st.FramePadding.x * 2; };
    auto chkW = [&](const char* t) { return ImGui::GetFrameHeight() + st.ItemInnerSpacing.x + ImGui::CalcTextSize(t).x; };
    ImGui::Checkbox("errors only", &onlyErr);
    flow(chkW("debug")); ImGui::Checkbox("debug", &showDbg);
    flow(btnW("Copy all")); if (ImGui::SmallButton("Copy all")) plat::setClipboard(cache);
    flow(btnW("Clear")); if (ImGui::SmallButton("Clear")) { Log::clear(); cachedCount = (size_t)-1; }
    flow(btnW("temp/error")); if (ImGui::SmallButton("temp/error")) plat::openFolder(Paths::errors());
    if (app.offline) ImGui::BeginDisabled();
    flow(btnW("Loop...")); if (ImGui::SmallButton("Loop...")) loopDialog(app);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(app.offline ? "Manual mode: Enable MCP to use the loop" : "Loop engineering: Claude improves 4D CASE for N rounds (%s)", api::loopStatus().c_str());
    flow(btnW("Claude + MCP")); if (ImGui::SmallButton("Claude + MCP")) app.openClaudeConsole();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(app.offline ? "Manual mode: Enable MCP to use Claude" : "Open Claude Code in PowerShell with the 4D CASE MCP server attached.\nSign in there with /login (opens your browser).");
    if (app.offline) ImGui::EndDisabled();
    if (app.offline) { flow(btnW("Enable MCP")); enableMcpButton(app); }
    std::string apiTxt = std::string(app.offline ? "Manual" : !app.sessionStarted ? "Starting" : api::serverRunning() ? "MCP / API on" : "API off") + (Recorder::active() ? "  REC" : "");
    flow(ImGui::CalcTextSize(apiTxt.c_str()).x); ImGui::TextDisabled("%s", apiTxt.c_str());
    size_t cnt = Log::count();
    if (cnt != cachedCount || lastErr != onlyErr || lastDbg != showDbg) {
        auto ents = Log::snapshot(cnt > 1500 ? cnt - 1500 : 0);
        cache.clear();
        for (auto& e : ents) {
            if (onlyErr && e.lv != LogLevel::Error && e.lv != LogLevel::Warn) continue;
            if (!showDbg && e.lv == LogLevel::Debug) continue;
            const char* tag = e.lv == LogLevel::Error ? "ERR " : e.lv == LogLevel::Warn ? "WRN " : e.lv == LogLevel::Cmd ? ">   " : "    ";
            cache += e.stamp.substr(11) + "  " + tag + e.msg + "\n";
        }
        cachedCount = cnt; lastErr = onlyErr; lastDbg = showDbg;
    }
    float cmdH = ImGui::GetFrameHeightWithSpacing() + 4;
    ImFont* mono = ImGui::GetIO().Fonts->Fonts.Size > 1 ? ImGui::GetIO().Fonts->Fonts.back() : nullptr;
    if (mono) ImGui::PushFont(mono, 0.0f);
    static size_t lastLen = 0;
    ImGui::BeginChild("##logc", ImVec2(-1, -cmdH), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
    int lines = 1; for (char ch : cache) if (ch == '\n') lines++;
    float hgt = std::max(ImGui::GetContentRegionAvail().y, lines * ImGui::GetTextLineHeight() + 8);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
    ImGui::InputTextMultiline("##log", &cache[0], cache.size() + 1, ImVec2(std::max(ImGui::GetContentRegionAvail().x, 900.f * sc), hgt), ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_NoHorizontalScroll);
    ImGui::PopStyleColor();
    if (cache.size() != lastLen) { ImGui::SetScrollHereY(1.0f); lastLen = cache.size(); }
    ImGui::EndChild();
    if (mono) ImGui::PopFont();
    // command line
    static char cmd[1024] = "";
    static std::vector<std::string> hist; static int hpos = -1;
    ImGui::TextColored(colv("accent"), ">"); ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    if (app.focusCmd) { ImGui::SetKeyboardFocusHere(); app.focusCmd = false; }
    auto cb = [](ImGuiInputTextCallbackData* d) -> int {
        auto* h = (std::vector<std::string>*)d->UserData;
        if (d->EventFlag == ImGuiInputTextFlags_CallbackHistory && !h->empty()) {
            if (d->EventKey == ImGuiKey_UpArrow) hpos = hpos < 0 ? (int)h->size() - 1 : std::max(0, hpos - 1);
            else if (d->EventKey == ImGuiKey_DownArrow) hpos = hpos < 0 ? -1 : std::min((int)h->size(), hpos + 1);
            d->DeleteChars(0, d->BufTextLen);
            if (hpos >= 0 && hpos < (int)h->size()) d->InsertChars(0, (*h)[hpos].c_str());
        }
        if (d->EventFlag == ImGuiInputTextFlags_CallbackCompletion) {
            std::string pre(d->Buf, d->BufTextLen);
            for (auto& m : api::methods()) if (startsWith(m.name, pre)) { d->DeleteChars(0, d->BufTextLen); d->InsertChars(0, (m.name + " ").c_str()); break; }
        }
        return 0;
    };
    if (ImGui::InputTextWithHint("##cmd", "command (help) · ?message the agent · test start / stop · loop \"prompt\" N", cmd, sizeof cmd,
                                 ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory | ImGuiInputTextFlags_CallbackCompletion, cb, &hist)) {
        std::string c = cmd;
        if (!trim(c).empty()) { hist.push_back(c); hpos = -1; app.runCommandLine(c); }
        cmd[0] = 0;
        ImGui::SetKeyboardFocusHere(-1);
    }
}

void statusPanel(App& app) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    float sc = S().uiScale;
    // default: bottom right of the viewport, above HISTORY. Drag the title bar to move it anywhere.
    // defaults are re-applied for a moment after a layout reset, while the window settles to its final size (maximize)
    static double settleUntil = 0;
    if (app.resetPanelPos) settleUntil = nowSec() + 2.5;
    bool settling = nowSec() < settleUntil;
    ImGuiCond cond = settling ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
    if (settling) app.requestRedraw();
    ImVec2 sz(480 * sc, app.agentHeight > 0 ? app.agentHeight : std::min(640 * sc, (vp->Size.y - historyHeight()) * 0.72f));
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x - sz.x - 16 * sc, vp->Pos.y + vp->Size.y - historyHeight() - sz.y - 44 * sc - app.agentLift), cond);
    ImGui::SetNextWindowSize(sz, cond);
    app.resetPanelPos = false;
    ImGui::SetNextWindowBgAlpha(0.96f);
    // floating only (never docks), so dragging the title bar always moves it
    if (!ImGui::Begin("AGENT", &S().showStatus, ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoDocking)) {
        app.agentPanelHovered = app.agentPanelFocused = false; app.agentPanelX0 = app.agentPanelX1 = 0; ImGui::End(); return;
    }
    uiMarkRect("win:agent", ImGui::GetWindowPos(), ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowSize().x, ImGui::GetWindowPos().y + ImGui::GetWindowSize().y));
    app.agentPanelHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    app.agentPanelX0 = ImGui::GetWindowPos().x; app.agentPanelX1 = ImGui::GetWindowPos().x + ImGui::GetWindowSize().x;
    app.agentPanelFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    // Ctrl+V while the panel has the focus: a picture on the clipboard goes to the next message
    if (app.agentPanelFocused && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V, false) && agent().pasteClipboard()) app.agentShowChat = true;
    // activity line
    float pr; double since; std::string act = Log::activity(&pr, &since);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float r = 5 * sc;
    if (!act.empty()) {
        float t = (float)(nowSec() * 6);
        dl->AddCircle(ImVec2(p.x + r + 2, p.y + ImGui::GetFontSize() / 2), r, col("border"), 16, 2);
        dl->PathArcTo(ImVec2(p.x + r + 2, p.y + ImGui::GetFontSize() / 2), r, t, t + 2.0f, 12); dl->PathStroke(col("accent"), ImDrawFlags_None, 2.0f);
        app.requestRedraw();
    } else dl->AddCircleFilled(ImVec2(p.x + r + 2, p.y + ImGui::GetFontSize() / 2), r * 0.6f, col("ok"));
    ImGui::Dummy(ImVec2(2 * r + 6, ImGui::GetFontSize())); ImGui::SameLine();
    ImGui::PushTextWrapPos(0);
    if (!act.empty()) ImGui::Text("%s  (%.1fs)", act.c_str(), nowSec() - since);
    else {
        std::string idle = app.tool ? ("Tool: " + app.tool->title() + (app.tool->status().empty() ? "" : "  -  " + app.tool->status()))
                                    : app.inSketch() ? "Sketch mode" : app.inForm() ? "Form mode" : "4D CASE ready";
        ImGui::TextUnformatted(idle.c_str());
    }
    ImGui::PopTextWrapPos();
    if (pr >= 0) ImGui::ProgressBar(pr, ImVec2(-1, 3 * sc), "");
    if (ImGui::BeginTabBar("##agenttabs")) {
        bool chat = ImGui::BeginTabItem("Chat", nullptr, app.agentShowChat ? ImGuiTabItemFlags_SetSelected : 0); uiMark("agent:tab:chat");
        if (chat) { chatTab(app); ImGui::EndTabItem(); }
        bool lg = ImGui::BeginTabItem("Log"); uiMark("agent:tab:log");
        if (lg) { logTab(app); ImGui::EndTabItem(); }
        ImGui::EndTabBar();
    }
    app.agentShowChat = false;
    ImGui::End();
}

// ================================================================ TIPS
// A movable note where tutorials and agents explain what they are doing and why (tips.show / MCP tips).
void tipsPanel(App& app) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    float sc = S().uiScale;
    ImGui::SetNextWindowPos(ImVec2(app.vpX + 16 * sc, app.vpY + 110 * sc), ImGuiCond_FirstUseEver);
    // a Claude session: once per session TIPS goes to the lower left (over the browser where there is room), off the model
    static bool placed = false;
    if (!drive::on()) placed = false;
    else if (!placed && S().showTips) {
        float w = 400 * sc, x = std::max(8 * sc, app.vpX - w - 8 * sc);
        ImGui::SetNextWindowPos(ImVec2(x, app.vpY + app.vpH * 0.52f), ImGuiCond_Always);
        placed = true;
    }
    ImGui::SetNextWindowSize(ImVec2(400 * sc, 0), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(260 * sc, 0), ImVec2(vp->Size.x * 0.5f, vp->Size.y * 0.8f));
    ImGui::SetNextWindowBgAlpha(0.95f);
    ImGui::PushStyleColor(ImGuiCol_TitleBg, colv("accent", 0.85f)); ImGui::PushStyleColor(ImGuiCol_TitleBgActive, colv("accent"));
    ImGui::PushStyleColor(ImGuiCol_TitleBgCollapsed, colv("accent", 0.7f));
    bool open = ImGui::Begin("TIPS###tips", &S().showTips, ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleColor(3);
    uiMarkRect("win:tips", ImGui::GetWindowPos(), ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowSize().x, ImGui::GetWindowPos().y + ImGui::GetWindowSize().y));
    if (open) {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 380 * sc);
        if (!app.tipsStep.empty()) { ImGui::TextColored(colv("textDim"), "%s", app.tipsStep.c_str()); }
        if (!app.tipsTitle.empty()) { ImGui::PushStyleColor(ImGuiCol_Text, colv("accent")); ImGui::TextWrapped("%s", app.tipsTitle.c_str()); ImGui::PopStyleColor(); ImGui::Spacing(); }
        if (app.tipsText.empty() && app.tipsTitle.empty()) ImGui::TextDisabled("Tips appear here while a tutorial or the agent works.");
        // one paragraph per line; lines starting with "- " are bullets
        size_t a = 0; const std::string& t = app.tipsText;
        while (a <= t.size() && !t.empty()) {
            size_t b = t.find('\n', a); if (b == std::string::npos) b = t.size();
            std::string line = t.substr(a, b - a);
            if (startsWith(line, "- ")) { ImGui::Bullet(); ImGui::SameLine(); ImGui::TextWrapped("%s", line.substr(2).c_str()); }
            else if (!line.empty()) ImGui::TextWrapped("%s", line.c_str());
            else ImGui::Spacing();
            a = b + 1;
        }
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
}

// ================================================================ command dialog
void commandDialog(App& app) {
    if (!app.tool || !app.tool->hasPanel() || !S().showCommandDialog) return;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    float sc = S().uiScale;
    float defX = vp->Pos.x + vp->Size.x - 330 * sc - 40 * sc;
    if (S().showStatus && app.agentPanelX1 > app.agentPanelX0 && defX + 330 * sc > app.agentPanelX0) defX = app.agentPanelX0 - 330 * sc - 12 * sc;
    ImGui::SetNextWindowPos(ImVec2(defX, vp->Pos.y + app.titleH + app.toolbarH + 160 * sc), ImGuiCond_FirstUseEver);
    // a tool dialog that would open over the AGENT panel opens beside it instead
    static float lastX = -1, lastY = -1;
    if (S().showStatus && app.agentPanelX1 > app.agentPanelX0 && lastX >= 0 && lastX + 330 * sc > app.agentPanelX0 && lastX < app.agentPanelX1)
        ImGui::SetNextWindowPos(ImVec2(app.agentPanelX0 - 330 * sc - 12 * sc, lastY), ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(330 * sc, 0), ImGuiCond_Always);
    std::string title = upper(app.tool->title()) + "###cmddlg";
    bool open = true;
    if (ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing)) {
        lastX = ImGui::GetWindowPos().x; lastY = ImGui::GetWindowPos().y;
        uiMarkRect("win:cmddlg", ImGui::GetWindowPos(), ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowSize().x, ImGui::GetWindowPos().y + ImGui::GetWindowSize().y));
        ImGui::PushItemWidth(150 * sc);
        W::panelBegin();
        app.tool->panel(app);
        W::panelEnd();
        ImGui::PopItemWidth();
        ImGui::Separator();
        std::string st = app.tool->status();
        if (!st.empty()) { ImGui::PushTextWrapPos(300 * sc); ImGui::TextDisabled("%s", st.c_str()); ImGui::PopTextWrapPos(); }
        float bw = 80 * sc;
        ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 2 * bw - 20 * sc);
        ImGui::PushStyleColor(ImGuiCol_Button, colv("accent")); ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
        bool okp = ImGui::Button("OK", ImVec2(bw, 0)); uiMark("dlg:ok");
        if (okp && app.tool) { if (app.tool->ok(app)) app.endTool(true); }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(bw, 0))) open = false;
        uiMark("dlg:cancel");
    }
    ImGui::End();
    if (!open && app.tool) app.endTool(false);
}

} // namespace ui
} // namespace c4d
