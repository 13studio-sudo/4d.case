// 4D CASE - INSPECT > Production Check: can every part be made, does every screw hold, does nothing collide, at rest and in motion
#include "ui/UI.h"
#include "app/App.h"
#include "api/AsmApi.h"
#include "kernel/Assembly.h"
#include "core/Log.h"
#include "core/Settings.h"
#include "core/Util.h"
#include "imgui.h"
#include <algorithm>
#include <cmath>

namespace c4d { namespace ui {
static void head(const char* t) { ImGui::Spacing(); ImGui::TextColored(colv("accent"), "%s", t); ImGui::Separator(); }

struct MakeRun {
    int doc = -1; bool walls = true, screws = true, clash = true, busy = false, done = false; int own = 0; float wall = 1.0f, ring = 0.6f, hold = 1.0f; int pose = 1, steps = 12;   // pose: 0 as shown, 1 all studies, 2.. one study
    json w, s, c; std::vector<std::pair<std::string, double>> todo; size_t at = 0; std::set<std::pair<int, int>> seen; int stage = 0, pairs = 0; double t0 = 0, took = 0; std::string study0; double time0 = 0;
};
static MakeRun R;

// camera on the place, the parts selected, a cross where it is
static void goTo(App& a, const V3& p, const std::vector<std::string>& parts, double size) {
    a.sel().clear(); for (auto& b : a.doc().state().bodies) for (auto& n : parts) if (b.name == n) a.sel().insert(Sel{PK::Body, b.id, 0});
    V3 h(size, size, size); a.tab().cam.fit(p - h, p + h); auto& L = a.tab().analysisLines; L.clear(); Col c = S().pal().get("error"); double r = size * 0.35;
    for (V3 d : {V3(1, 0, 0), V3(0, 1, 0), V3(0, 0, 1)}) { L.push_back({p - d * r, p - d * (r * 0.25), c, 3.f}); L.push_back({p + d * (r * 0.25), p + d * r, c, 3.f}); } a.requestRedraw();
}
static V3 v3(const json& j) { return V3(j[0], j[1], j[2]); }
static V3 place(App& a, const json& c) { if (c.contains("at")) return v3(c["at"]); if (c.contains("box")) { auto& b = c["box"]; return V3((b[0].get<double>() + b[3].get<double>()) / 2, (b[1].get<double>() + b[4].get<double>()) / 2, (b[2].get<double>() + b[5].get<double>()) / 2); } (void)a; return V3(); }

static void step(App& app) {                              // one short piece of work per frame, the window stays alive
    Document& d = app.doc(); if (R.stage == 0) { if (R.walls) { json p = json::object(); if (R.own) p["min"] = R.wall; R.w = api::wallCheck(app, p); } R.stage = 1; return; }
    if (R.stage == 1) { if (R.screws) R.s = api::screwCheck(app, {{"wall", R.ring}, {"hold", R.hold}}); R.stage = 2; R.at = 0; R.pairs = 0; R.c = json::array(); R.seen.clear(); return; }
    if (R.clash && R.at < R.todo.size()) { auto& q = R.todo[R.at++]; json p = {{"skip", json::array({"group:*screws"})}}; for (const char* k : {"may", "skip"}) if (d.asmDef.is_object() && d.asmDef.contains(k)) for (auto& e : d.asmDef[k]) p[k].push_back(e);
        json r = api::asmCheckStep(app, p, q.first, q.second, R.seen); R.pairs = std::max(R.pairs, r.value("pairs", 0)); for (auto& e : r["clashes"]) { e["study"] = q.first; R.c.push_back(e); } app.requestRedraw(); return; }
    R.busy = false; R.done = true; R.took = nowSec() - R.t0; if (!d.asmDef.is_null()) { AsmRun& r = asmRun(d); r.study = R.study0; if (r.study.empty()) r.home(); else r.solve(d, R.time0); }
    Log::info("Production check: %d thin places, %d screws to look at, %d clashes (%.0f s)", R.w.is_object() ? (int)R.w["thin"].size() : 0, R.s.is_object() ? (int)R.s["found"].size() : 0, (int)R.c.size(), R.took); app.requestRedraw();
}

void makeWindow(App& app) {
    float sc = S().uiScale; ImGui::SetNextWindowSize(ImVec2(520 * sc, 620 * sc), ImGuiCond_FirstUseEver); ImGui::SetNextWindowPos(ImVec2(app.vpX + 16 * sc, app.vpY + 16 * sc), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("PRODUCTION CHECK", &app.showMake, ImGuiWindowFlags_NoDocking)) { ImGui::End(); return; }
    Document& d = app.doc(); if (R.doc != d.uid) { R = MakeRun(); R.doc = d.uid; } float lw = 170 * sc; auto row = [&](const char* n) { ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(n); ImGui::SameLine(lw); ImGui::SetNextItemWidth(-1); };
    ImGui::BeginDisabled(R.busy);
    ImGui::Checkbox("Walls", &R.walls); uiMark("make.walls"); ImGui::SameLine(lw); ImGui::SetNextItemWidth(-1); { static const char* n[] = {"Least wall by material (metal 0.6, printed 1.0 mm)", "Least wall, own value"}; ImGui::Combo("##own", &R.own, n, 2); } if (R.own) { row("   Least wall"); sliderFloat("##wall", &R.wall, 0.2f, 5, "%.2f mm"); }
    ImGui::Checkbox("Screws", &R.screws); uiMark("make.screws"); ImGui::SameLine(lw); ImGui::SetNextItemWidth(-1); sliderFloat("##ring", &R.ring, 0.2f, 3, "%.2f mm of material around the thread"); row(""); sliderFloat("##hold", &R.hold, 0.5f, 2.5f, "thread holds on %.1f x diameter");
    std::vector<std::string> st; if (d.asmDef.is_object() && d.asmDef.contains("studies")) for (auto& kv : d.asmDef["studies"].items()) st.push_back(kv.key()); if (R.pose > (int)st.size() + 1 || st.empty()) R.pose = st.empty() ? 0 : 1;
    ImGui::Checkbox("Interference", &R.clash); uiMark("make.clash"); ImGui::SameLine(lw); ImGui::SetNextItemWidth(-1); std::string cur = R.pose == 0 ? "In the pose shown" : R.pose == 1 ? "At rest and through every motion study" : "Through the study " + st[R.pose - 2];
    if (ImGui::BeginCombo("##pose", cur.c_str())) { if (ImGui::Selectable("In the pose shown", R.pose == 0)) R.pose = 0; if (!st.empty()) { if (ImGui::Selectable("At rest and through every motion study", R.pose == 1)) R.pose = 1; for (size_t i = 0; i < st.size(); i++) if (ImGui::Selectable(("Through the study " + st[i]).c_str(), R.pose == (int)i + 2)) R.pose = (int)i + 2; } ImGui::EndCombo(); }
    if (R.pose) { row("   Poses per study"); ImGui::SliderInt("##steps", &R.steps, 4, 60); }
    ImGui::EndDisabled(); ImGui::Spacing();
    if (!R.busy) { ImGui::PushStyleColor(ImGuiCol_Button, col("accent")); ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32_WHITE); bool go = ImGui::Button("Check", ImVec2(-1, 0)); ImGui::PopStyleColor(2); uiMark("make.go"); if (go) { R.busy = true; R.done = false; R.stage = 0; R.t0 = nowSec(); R.w = R.s = json(); R.c = json::array(); R.todo.clear(); R.study0.clear(); if (!d.asmDef.is_null()) { AsmRun& r = asmRun(d); R.study0 = r.study; R.time0 = r.t; if (R.pose) { r.playing = false; r.manual.clear(); r.study.clear(); r.home(); } } R.todo.push_back({"", 0}); if (R.pose) for (size_t i = 0; i < st.size(); i++) if (R.pose == 1 || R.pose == (int)i + 2) for (int k = 0; k < R.steps; k++) R.todo.push_back({st[i], double(k) / R.steps}); } uiMark("make.run"); }
    else { char b[96]; snprintf(b, sizeof b, R.stage == 0 ? "walls" : R.stage == 1 ? "screws" : "pose %d of %d", (int)R.at + 1, (int)R.todo.size()); ImGui::ProgressBar(R.stage < 2 ? 0.03f * (R.stage + 1) : 0.06f + 0.94f * R.at / std::max<size_t>(1, R.todo.size()), ImVec2(-90 * sc, 0), b); ImGui::SameLine(); if (ImGui::Button("Stop", ImVec2(-1, 0))) R.at = R.todo.size(), R.stage = 2; }
    auto line = [&](int id, const std::string& a, const std::string& b, bool bad) { ImGui::PushID(id); ImGui::TableNextRow(); ImGui::TableNextColumn(); bool c = ImGui::Selectable(a.c_str(), false, ImGuiSelectableFlags_SpanAllColumns); ImGui::TableNextColumn(); ImGui::TextColored(bad ? colv("error") : colv("text"), "%s", b.c_str()); ImGui::PopID(); return c; };
    auto table = [&](const char* id, size_t n) { return ImGui::BeginTable(id, 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable, ImVec2(0, std::min<float>(11.f, n + 0.6f) * ImGui::GetTextLineHeightWithSpacing())); };
    int id = 0; ImGui::BeginChild("##found");
    if (R.w.is_object()) { auto& t = R.w["thin"]; head(strf("WALLS   %d parts, %d thin places", R.w.value("parts", 0), (int)t.size()).c_str()); if (t.empty()) ImGui::TextUnformatted("Every wall is thick enough."); else if (table("##w", t.size())) { for (auto& e : t) { double w = e["wall"], m = e["least"]; if (line(++id, e["part"].get<std::string>(), strf("%.2f mm, needs %.1f   (%.1f mm2)", w, m, e["area"].get<double>()), w < m * 0.6)) goTo(app, v3(e["at"]), {e["part"]}, 6); } ImGui::EndTable(); } }
    if (R.s.is_object()) { auto& t = R.s["found"]; head(strf("SCREWS   %d checked, %d to look at", R.s.value("screws", 0), (int)t.size()).c_str()); if (t.empty()) ImGui::TextUnformatted("Every thread is closed and holds."); else if (table("##s", t.size())) { for (auto& e : t) { std::string w = e["what"], q = e["part"]; if (line(++id, e["screw"].get<std::string>(), w == "open" ? "breaks out of " + q : w == "thin" ? "thin wall in " + q : strf("holds on %.1f mm only", e["length"].get<double>()), w != "thin")) goTo(app, v3(e["at"]), {e["screw"], q}, 6); } ImGui::EndTable(); } }
    if (R.clash && (R.c.is_array() && (R.busy ? !R.c.empty() : R.done))) { head(strf("INTERFERENCE   %d poses, %d clashes", (int)std::min(R.at, R.todo.size()), (int)R.c.size()).c_str()); if (R.c.empty()) ImGui::TextUnformatted("No part goes through another one."); else if (table("##c", R.c.size())) { for (auto& e : R.c) { std::string sn = e.value("study", std::string()), v = e.contains("depth") ? strf("%.2f mm deep", e["depth"].get<double>()) : e.value("vol", 0.0) < 0 ? "not decided" : strf("%.2f mm3", e.value("vol", 0.0));
            if (line(++id, e["a"].get<std::string>() + "  /  " + e["b"].get<std::string>(), v + (sn.empty() ? "   at rest" : strf("   %s %.0f %%", sn.c_str(), 100 * e.value("t", 0.0))), true)) { if (!R.busy && !d.asmDef.is_null()) { AsmRun& r = asmRun(d); r.playing = false; r.study = sn; if (sn.empty()) r.home(); else r.solve(d, e.value("t", 0.0)); } goTo(app, place(app, e), {e["a"], e["b"]}, 12); } } ImGui::EndTable(); } }
    if (R.done) { ImGui::Spacing(); ImGui::TextDisabled("%.0f s. A click shows the place.", R.took); }
    ImGui::EndChild(); ImGui::End(); if (R.busy) { step(app); app.requestRedraw(); }
}
}}
