#include <cstdio>
#include "core/Settings.h"
#include "core/Util.h"
#include "ui/suite/C4dSuite.h"
#include <cmath>

namespace c4d {

static Col hex(unsigned v, float a = 1.f) {
    return Col{((v >> 16) & 255) / 255.f, ((v >> 8) & 255) / 255.f, (v & 255) / 255.f, a};
}

std::vector<std::pair<std::string, std::string>> Palette::keys() {
    return {
        {"accent", "Accent / action"}, {"bg", "Window background"}, {"panel", "Panel background"},
        {"panel2", "Panel header"}, {"border", "Borders"}, {"text", "Text"}, {"textDim", "Text (dim)"},
        {"button", "Button"}, {"buttonHover", "Button hover"}, {"input", "Input field"},
        {"vpTop", "Viewport top"}, {"vpBottom", "Viewport bottom"}, {"grid", "Grid"}, {"gridMajor", "Grid major"},
        {"body", "Body"}, {"surface", "Surface body"}, {"form", "Form body"}, {"edge", "Edges"}, {"vertex", "Vertices"},
        {"hover", "Pre-selection"}, {"select", "Selection"}, {"sketch", "Sketch curves"},
        {"sketchFixed", "Sketch (fully defined)"}, {"construction", "Construction"}, {"profile", "Profiles"},
        {"dimension", "Dimensions"}, {"plane", "Construction planes"},
        {"axisX", "Axis X"}, {"axisY", "Axis Y"}, {"axisZ", "Axis Z"}, {"error", "Error"}, {"ok", "OK"},
    };
}

Palette Palette::darkDefault() {
    Palette p;
    auto& c = p.c;
    c["accent"] = hex(0xFF7A18);  c["bg"] = hex(0x1B1C1F);      c["panel"] = hex(0x232428);
    c["panel2"] = hex(0x2C2D32);  c["border"] = hex(0x3A3B41);  c["text"] = hex(0xE4E4E6);
    c["textDim"] = hex(0x8E8F96); c["button"] = hex(0x2F3036);  c["buttonHover"] = hex(0x3B3C43);
    c["input"] = hex(0x18191C);   c["vpTop"] = hex(0x3B3E44);   c["vpBottom"] = hex(0x17181B);
    c["grid"] = hex(0x5A5D66, 0.35f); c["gridMajor"] = hex(0x7A7E88, 0.55f);
    c["body"] = hex(0xA9ADB5);    c["surface"] = hex(0x7FA7C9); c["form"] = hex(0xB3B6BC);
    c["edge"] = hex(0x111214);    c["vertex"] = hex(0xE8E8E8);  c["hover"] = hex(0xFFB27A);
    c["select"] = hex(0xFF7A18);  c["sketch"] = hex(0x63B3FF);  c["sketchFixed"] = hex(0xE6E6E6);
    c["construction"] = hex(0xD9A441); c["profile"] = hex(0xFF7A18, 0.22f); c["dimension"] = hex(0xEDEDED);
    c["plane"] = hex(0xFF9A4D, 0.12f);
    c["axisX"] = hex(0xE5484D);   c["axisY"] = hex(0x46B15A);   c["axisZ"] = hex(0x3F7FE8);
    c["error"] = hex(0xFF5555);   c["ok"] = hex(0x5FD38D);
    return p;
}

Palette Palette::lightDefault() {
    Palette p = darkDefault();
    auto& c = p.c;
    c["bg"] = hex(0xEDEDEF);      c["panel"] = hex(0xF7F7F8);   c["panel2"] = hex(0xE3E3E6);
    c["border"] = hex(0xC9C9CE);  c["text"] = hex(0x1E1F22);    c["textDim"] = hex(0x6C6D74);
    c["button"] = hex(0xE6E6E9);  c["buttonHover"] = hex(0xD8D8DC); c["input"] = hex(0xFFFFFF);
    c["vpTop"] = hex(0xFFFFFF);   c["vpBottom"] = hex(0xD5D8DE);
    c["grid"] = hex(0x9A9DA6, 0.35f); c["gridMajor"] = hex(0x6F737D, 0.5f);
    c["edge"] = hex(0x202124);    c["vertex"] = hex(0x202124);  c["sketch"] = hex(0x1F6FD1);
    c["sketchFixed"] = hex(0x111111); c["dimension"] = hex(0x111111);
    return p;
}

static json colJ(const Col& c) { return json::array({c.r, c.g, c.b, c.a}); }
static Col jCol(const json& j, Col d) {
    if (!j.is_array() || j.size() < 3) return d;
    return Col{j[0].get<float>(), j[1].get<float>(), j[2].get<float>(), j.size() > 3 ? j[3].get<float>() : 1.f};
}
static json palJ(const Palette& p) { json j = json::object(); for (auto& kv : p.c) j[kv.first] = colJ(kv.second); return j; }
static void jPal(const json& j, Palette& p) {
    if (!j.is_object()) return;
    for (auto& kv : p.c) if (j.contains(kv.first)) kv.second = jCol(j[kv.first], kv.second);
}

void Settings::background(Col& top, Col& bottom) const {
    if (bgMode == 0) { top = pal().get("vpTop"); bottom = pal().get("vpBottom"); return; }
    top = bgTop;
    bottom = bgMode == 1 ? bgTop : bgBottom;
    top.a = bottom.a = 1;
}

json Settings::toJson() const {
    json j;
    j["version"] = C4D_VERSION;
    j["theme"] = theme; j["paletteDark"] = palJ(dark); j["paletteLight"] = palJ(light);
    j["uiScale"] = uiScale; j["fontSize"] = fontSize; j["iconSize"] = iconSize; j["vertexSize"] = vertexSize;
    j["edgeWidth"] = edgeWidth; j["sketchLineWidth"] = sketchLineWidth; j["gizmoSize"] = gizmoSize;
    j["gridOpacity"] = gridOpacity; j["showGrid"] = showGrid; j["showEdges"] = showEdges; j["cutStyle"] = cutStyle; j["showFlow"] = showFlow; j["flowSpacing"] = flowSpacing; j["perspective"] = perspective; j["upAxis"] = upAxis;
    j["orbitConstrained"] = orbitConstrained; j["invertZoom"] = invertZoom; j["layoutVersion"] = layoutVersion; j["wheelZoomSpeed"] = wheelZoomSpeed; j["moveStep"] = moveStep; j["rotateStep"] = rotateStep; j["agentTempo"] = agentTempo; j["agentFollow"] = agentFollow; j["presentMode"] = presentMode; j["driveRecord"] = driveRecord; j["drivePresent"] = drivePresent; j["driveFolder"] = driveFolder;
    j["units"] = units; j["undoLimit"] = undoLimit; j["displayPrecision"] = displayPrecision; j["meshQuality"] = meshQuality; j["meshSmooth"] = meshSmooth; j["meshAngle"] = meshAngle;
    j["shortcutsPerGroup"] = shortcutsPerGroup; j["pinned"] = pinned; j["hiddenTools"] = hiddenTools; j["keymap"] = keymap;
    j["showBrowser"] = showBrowser; j["showTimeline"] = showTimeline; j["showStatus"] = showStatus; j["showCommandDialog"] = showCommandDialog; j["showTips"] = showTips;
    j["serverEnabled"] = serverEnabled; j["serverPort"] = serverPort; j["pythonExe"] = pythonExe; j["claudeExe"] = claudeExe;
    j["cmdUnknownToClaude"] = cmdUnknownToClaude; j["recFps"] = recFps; j["recQuality"] = recQuality;
    j["importPrefs"] = importPrefs;
    j["bgMode"] = bgMode; j["bgTop"] = colJ(bgTop); j["bgBottom"] = colJ(bgBottom);
    return j;
}

void Settings::fromJson(const json& j) {
    Settings d;  // defaults
#define G(f) f = jget(j, #f, d.f)
    G(theme); G(uiScale); G(fontSize); G(iconSize); G(vertexSize); G(edgeWidth); G(sketchLineWidth); G(gizmoSize);
    G(gridOpacity); G(showGrid); G(showEdges); G(cutStyle); G(showFlow); G(flowSpacing); G(perspective); G(upAxis); G(orbitConstrained); G(invertZoom); G(layoutVersion); G(wheelZoomSpeed); G(moveStep); G(rotateStep); G(agentTempo); G(agentFollow); G(presentMode); G(driveRecord); G(drivePresent); G(driveFolder);
    G(units); G(undoLimit); G(displayPrecision); G(meshQuality); G(meshSmooth); G(meshAngle); G(shortcutsPerGroup);
    G(showBrowser); G(showTimeline); G(showStatus); G(showCommandDialog); G(showTips);
    G(serverEnabled); G(serverPort); G(pythonExe); G(claudeExe); G(cmdUnknownToClaude); G(recFps); G(recQuality);
    G(importPrefs);
    G(bgMode);
#undef G
    bgMode = std::max(0, std::min(2, bgMode)); cutStyle = std::max(0, std::min(2, cutStyle));
    if (j.contains("bgTop")) bgTop = jCol(j["bgTop"], d.bgTop);
    if (j.contains("bgBottom")) bgBottom = jCol(j["bgBottom"], d.bgBottom);
    // 0.0.3 made Z up the default orientation; settings written by older builds carried the old default
    int a = 0, b = 0, c = 0;
    std::sscanf(jget(j, "version", std::string("0.0.0")).c_str(), "%d.%d.%d", &a, &b, &c);
    if (a * 1000000 + b * 1000 + c < 3) upAxis = "Z";
    // 0.0.4 made the orthographic camera the default
    if (a * 1000000 + b * 1000 + c < 4) perspective = false;
    // 0.0.6 inverted the wheel zoom by default (wheel up zooms out)
    if (a * 1000000 + b * 1000 + c < 6) invertZoom = true;
    wheelZoomSpeed = std::max(0.1f, std::min(5.0f, wheelZoomSpeed));
    agentTempo = std::max(0.0f, std::min(5.0f, agentTempo));
    dark = d.dark; light = d.light;
    if (j.contains("paletteDark")) jPal(j["paletteDark"], dark);
    if (j.contains("paletteLight")) jPal(j["paletteLight"], light);
    // 0.0.8: form bodies are grey (they were purple)
    if (a * 1000000 + b * 1000 + c < 8) { dark.c["form"] = d.dark.c["form"]; light.c["form"] = d.light.c["form"]; }
    pinned = jget(j, "pinned", d.pinned);
    hiddenTools = jget(j, "hiddenTools", d.hiddenTools);
    keymap = jget(j, "keymap", d.keymap);
    {   // UI scale snaps to the offered steps (100 .. 300 %)
        static const float steps[] = {1.0f, 1.25f, 1.5f, 1.75f, 2.0f, 2.25f, 2.5f, 3.0f};
        float best = steps[0];
        for (float s : steps) if (std::fabs(uiScale - s) < std::fabs(uiScale - best)) best = s;
        uiScale = best;
    }
    undoLimit = std::max(1, std::min(10000, undoLimit));
    shortcutsPerGroup = std::max(0, std::min(16, shortcutsPerGroup));
}

void Settings::reset() { *this = Settings(); }

bool Settings::load(const std::string& path) {
    std::string s;
    if (!readFile(path, s)) return false;
    try { json j = json::parse(s); fromJson(j); c4dui::control().fromJson(j); c4dui::control().pythonExe = pythonExe; return true; } catch (...) { return false; }
}
bool Settings::save(const std::string& path) const { json j = toJson(); c4dui::control().toJson(j); return writeFile(path, j.dump(2)); }   // who controls the app stays out of presets

Settings& S() { static Settings s; return s; }

double unitToMM(const std::string& u) {
    std::string l = lower(u);
    if (l == "mm") return 1.0; if (l == "cm") return 10.0; if (l == "m") return 1000.0;
    if (l == "in" || l == "\"") return 25.4; if (l == "ft" || l == "'") return 304.8; if (l == "um") return 0.001;
    return 1.0;
}
double toDisplay(double mm) { return mm / unitToMM(S().units); }
std::string fmtLen(double mm, bool withUnit) {
    double v = toDisplay(mm);
    std::string s = strf("%.*f", S().displayPrecision, v);
    if (s.find('.') != std::string::npos) { while (!s.empty() && s.back() == '0') s.pop_back(); if (!s.empty() && s.back() == '.') s.pop_back(); }
    if (s == "-0") s = "0";
    return withUnit ? s + " " + S().units : s;
}

} // namespace c4d
