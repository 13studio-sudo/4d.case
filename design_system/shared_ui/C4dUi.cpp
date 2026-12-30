// C4dUi - see C4dUi.h
#include "C4dUi.h"
#include <imgui_internal.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

using nlohmann::json;

namespace c4dui {

// ================================================================ values
static Col hex(unsigned v, float a = 1.f) { return Col{((v >> 16) & 255) / 255.f, ((v >> 8) & 255) / 255.f, (v & 255) / 255.f, a}; }

const std::vector<std::pair<std::string, std::string>>& Palette::keys() {
    static const std::vector<std::pair<std::string, std::string>> k = {
        {"accent", "Accent / action"}, {"bg", "Window background"}, {"panel", "Panel background"},
        {"panel2", "Panel header"}, {"border", "Borders"}, {"text", "Text"}, {"textDim", "Text (dim)"},
        {"button", "Button"}, {"buttonHover", "Button hover"}, {"input", "Input field"},
        {"vpTop", "Viewport top"}, {"vpBottom", "Viewport bottom"}, {"grid", "Grid"}, {"gridMajor", "Grid major"},
        {"body", "Body"}, {"surface", "Surface body"}, {"form", "Form body"}, {"edge", "Edges"}, {"vertex", "Vertices"},
        {"hover", "Pre-selection"}, {"select", "Selection"}, {"sketch", "Sketch curves"},
        {"sketchFixed", "Sketch (fully defined)"}, {"construction", "Construction"}, {"profile", "Profiles"},
        {"dimension", "Dimensions"}, {"plane", "Construction planes"},
        {"axisX", "Axis X"}, {"axisY", "Axis Y"}, {"axisZ", "Axis Z"}, {"error", "Error"}, {"ok", "OK"}};
    return k;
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

static const float kSteps[] = {1.0f, 1.25f, 1.5f, 1.75f, 2.0f, 2.25f, 2.5f, 3.0f};
static const char* kStepNames[] = {"100%", "125%", "150%", "175%", "200%", "225%", "250%", "300%"};
static int stepIndex(float s) {
    int b = 0;
    for (int i = 0; i < 8; i++) if (std::fabs(s - kSteps[i]) < std::fabs(s - kSteps[b])) b = i;
    return b;
}
float snapScale(float s) { return kSteps[stepIndex(s)]; }

static json colJ(const Col& c) { return json::array({c.r, c.g, c.b, c.a}); }
static Col jCol(const json& j, Col d) {
    if (!j.is_array() || j.size() < 3) return d;
    for (auto& v : j) if (!v.is_number()) return d;
    return Col{j[0].get<float>(), j[1].get<float>(), j[2].get<float>(), j.size() > 3 ? j[3].get<float>() : 1.f};
}
static json palJ(const Palette& p) { json j = json::object(); for (auto& kv : p.c) j[kv.first] = colJ(kv.second); return j; }
static void jPal(const json& j, const char* key, Palette& p) {
    if (!j.contains(key) || !j[key].is_object()) return;
    for (auto& kv : p.c) if (j[key].contains(kv.first)) kv.second = jCol(j[key][kv.first], kv.second);
}
template <class T> static T jget(const json& j, const char* key, const T& def) {
    auto it = j.find(key);
    if (it == j.end()) return def;
    try { return it->get<T>(); } catch (...) { return def; }
}

void Look::background(Col& top, Col& bottom) const {
    if (bgMode == 0) { top = pal().get("vpTop"); bottom = pal().get("vpBottom"); return; }
    top = bgTop;
    bottom = bgMode == 1 ? bgTop : bgBottom;
    top.a = bottom.a = 1;
}

void Look::toJson(json& j) const {
    j["theme"] = theme; j["paletteDark"] = palJ(dark); j["paletteLight"] = palJ(light);
    j["uiScale"] = uiScale; j["fontSize"] = fontSize; j["iconSize"] = iconSize; j["vertexSize"] = vertexSize;
    j["edgeWidth"] = edgeWidth; j["sketchLineWidth"] = sketchLineWidth; j["gizmoSize"] = gizmoSize;
    j["gridOpacity"] = gridOpacity; j["showGrid"] = showGrid;
    j["bgMode"] = bgMode; j["bgTop"] = colJ(bgTop); j["bgBottom"] = colJ(bgBottom);
    j["shortcutsPerGroup"] = shortcutsPerGroup; j["pinned"] = pinned; j["hiddenTools"] = hiddenTools; j["keymap"] = keymap;
}

void Look::fromJson(const json& j) {
    Look d;
    if (!j.is_object()) return;
    auto num = [&](const char* k, float def, float lo, float hi) { float v = jget(j, k, def); return std::isfinite(v) ? std::max(lo, std::min(hi, v)) : def; };
    theme = jget(j, "theme", d.theme) == "light" ? "light" : "dark";
    uiScale = snapScale(num("uiScale", d.uiScale, 1, 3));
    fontSize = num("fontSize", d.fontSize, 10, 26); iconSize = num("iconSize", d.iconSize, 16, 48); vertexSize = num("vertexSize", d.vertexSize, 2, 16);
    edgeWidth = num("edgeWidth", d.edgeWidth, 0.5f, 5); sketchLineWidth = num("sketchLineWidth", d.sketchLineWidth, 0.5f, 6);
    gizmoSize = num("gizmoSize", d.gizmoSize, 60, 220); gridOpacity = num("gridOpacity", d.gridOpacity, 0, 1);
    showGrid = jget(j, "showGrid", d.showGrid);
    bgMode = std::max(0, std::min(2, jget(j, "bgMode", d.bgMode)));
    bgTop = j.contains("bgTop") ? jCol(j["bgTop"], d.bgTop) : d.bgTop;
    bgBottom = j.contains("bgBottom") ? jCol(j["bgBottom"], d.bgBottom) : d.bgBottom;
    dark = d.dark; light = d.light;
    jPal(j, "paletteDark", dark); jPal(j, "paletteLight", light);
    shortcutsPerGroup = std::max(0, std::min(16, jget(j, "shortcutsPerGroup", d.shortcutsPerGroup)));
    pinned = jget(j, "pinned", d.pinned); hiddenTools = jget(j, "hiddenTools", d.hiddenTools); keymap = jget(j, "keymap", d.keymap);
}

Look& look() { static Look l; return l; }
static int s_changes = 0;
static bool s_pending = true;
int changes() { return s_changes; }
void touch() { ++s_changes; s_pending = true; }
bool applyPending() { return s_pending; }
static void changed() { ++s_changes; }   // nothing that the style depends on

// ================================================================ style
ImVec4 colv(const char* key, float a) { Col c = look().pal().get(key); return ImVec4(c.r, c.g, c.b, c.a * a); }
ImU32 col(const char* key, float a) { return ImGui::GetColorU32(colv(key, a)); }
static ImVec4 mixv(ImVec4 a, ImVec4 b, float t) { return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t); }

void applyStyle() {
    s_pending = false;
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle();
    // sharp edges everywhere
    st.WindowRounding = st.ChildRounding = st.FrameRounding = st.PopupRounding = st.ScrollbarRounding = 0;
    st.GrabRounding = st.TabRounding = 0;
    st.WindowBorderSize = 1; st.PopupBorderSize = 1; st.TabBorderSize = 0;
    st.WindowPadding = ImVec2(8, 7); st.FramePadding = ImVec2(6, 4); st.ItemSpacing = ImVec2(6, 5);
    st.ItemInnerSpacing = ImVec2(5, 4); st.ScrollbarSize = 11; st.GrabMinSize = 9; st.IndentSpacing = 14;
    st.WindowTitleAlign = ImVec2(0.0f, 0.5f);
    st.DockingSeparatorSize = 3;
#if IMGUI_VERSION_NUM >= 19310      // filled arrows, as older versions of Dear ImGui draw them
    st.SymbolArrowSizeFactor = ImVec2(0.60f, 0.70f); st.SymbolArrowThicknessFactor = 0;
#endif
    st.ScaleAllSizes(look().scale());
    st.FontSizeBase = look().fontSize;
    st.FontScaleMain = look().scale();
    // fields, check boxes and radio buttons get a thin outline so empty ones stay visible on the panel colour
    st.FrameBorderSize = 1.0f;

    ImVec4 bg = colv("bg"), panel = colv("panel"), p2 = colv("panel2"), border = colv("border"), text = colv("text"), dim = colv("textDim");
    ImVec4 btn = colv("button"), hov = colv("buttonHover"), inp = colv("input"), acc = colv("accent");
    ImVec4* c = st.Colors;
    c[ImGuiCol_Text] = text; c[ImGuiCol_TextDisabled] = dim;
    c[ImGuiCol_WindowBg] = panel; c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0); c[ImGuiCol_PopupBg] = mixv(panel, bg, 0.3f);
    c[ImGuiCol_Border] = border; c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg] = inp; c[ImGuiCol_FrameBgHovered] = mixv(inp, hov, 0.6f); c[ImGuiCol_FrameBgActive] = mixv(inp, acc, 0.15f);
    c[ImGuiCol_TitleBg] = p2; c[ImGuiCol_TitleBgActive] = p2; c[ImGuiCol_TitleBgCollapsed] = p2;
    c[ImGuiCol_MenuBarBg] = p2;
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0); c[ImGuiCol_ScrollbarGrab] = border; c[ImGuiCol_ScrollbarGrabHovered] = dim; c[ImGuiCol_ScrollbarGrabActive] = acc;
    c[ImGuiCol_CheckMark] = acc; c[ImGuiCol_SliderGrab] = acc; c[ImGuiCol_SliderGrabActive] = acc;
    c[ImGuiCol_Button] = btn; c[ImGuiCol_ButtonHovered] = hov; c[ImGuiCol_ButtonActive] = mixv(hov, acc, 0.35f);
    c[ImGuiCol_Header] = mixv(panel, acc, 0.22f); c[ImGuiCol_HeaderHovered] = hov; c[ImGuiCol_HeaderActive] = mixv(panel, acc, 0.35f);
    c[ImGuiCol_Separator] = border; c[ImGuiCol_SeparatorHovered] = acc; c[ImGuiCol_SeparatorActive] = acc;
    c[ImGuiCol_ResizeGrip] = ImVec4(0, 0, 0, 0); c[ImGuiCol_ResizeGripHovered] = acc; c[ImGuiCol_ResizeGripActive] = acc;
    c[ImGuiCol_Tab] = p2; c[ImGuiCol_TabHovered] = hov; c[ImGuiCol_TabSelected] = panel; c[ImGuiCol_TabSelectedOverline] = acc;
    c[ImGuiCol_TabDimmed] = p2; c[ImGuiCol_TabDimmedSelected] = panel; c[ImGuiCol_TabDimmedSelectedOverline] = border;
    c[ImGuiCol_DockingPreview] = ImVec4(acc.x, acc.y, acc.z, 0.4f); c[ImGuiCol_DockingEmptyBg] = bg;
    c[ImGuiCol_TextSelectedBg] = ImVec4(acc.x, acc.y, acc.z, 0.35f);
    c[ImGuiCol_DragDropTarget] = acc; c[ImGuiCol_NavCursor] = acc;
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.45f);
    c[ImGuiCol_TableHeaderBg] = p2; c[ImGuiCol_TableBorderStrong] = border; c[ImGuiCol_TableBorderLight] = mixv(border, panel, 0.5f);
    c[ImGuiCol_PlotLines] = acc; c[ImGuiCol_PlotHistogram] = acc;
    ImVec4 alt = mixv(panel, p2, 0.45f); c[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0); c[ImGuiCol_TableRowBgAlt] = alt;
}

// ================================================================ widgets
void sectionTitle(const char* t) { ImGui::Spacing(); ImGui::TextColored(colv("accent"), "%s", t); ImGui::Separator(); }
void note(const char* t) {
    ImGui::PushStyleColor(ImGuiCol_Text, colv("textDim"));
    ImGui::PushTextWrapPos(0); ImGui::TextUnformatted(t); ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

// A double-click focuses the slider through the keyboard-focus API on the next frame, which ImGui turns into its
// text-input mode (same as Ctrl+click). Values typed outside lo..hi are clamped.
static ImGuiID s_typeInto = 0;
template <class F> static bool typedSlider(const char* label, F draw) {
    ImGuiID id = ImGui::GetID(label);
    if (s_typeInto == id) { ImGui::SetKeyboardFocusHere(); s_typeInto = 0; }
    bool ch = draw();
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) s_typeInto = id;
    return ch;
}
bool sliderFloat(const char* label, float* v, float lo, float hi, const char* fmt) {
    return typedSlider(label, [&] { return ImGui::SliderFloat(label, v, lo, hi, fmt, ImGuiSliderFlags_AlwaysClamp); });
}
bool sliderInt(const char* label, int* v, int lo, int hi, const char* fmt) {
    return typedSlider(label, [&] { return ImGui::SliderInt(label, v, lo, hi, fmt, ImGuiSliderFlags_AlwaysClamp); });
}

bool backgroundEditor() {
    Look& s = look();
    const float u = s.scale();
    bool ch = false;
    if (ImGui::RadioButton("Theme", s.bgMode == 0)) { s.bgMode = 0; ch = true; }
    ImGui::SameLine();
    if (ImGui::RadioButton("Solid", s.bgMode == 1)) { s.bgMode = 1; ch = true; }
    ImGui::SameLine();
    if (ImGui::RadioButton("Gradient", s.bgMode == 2)) { s.bgMode = 2; ch = true; }
    ImGuiColorEditFlags fl = ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_DisplayRGB;
    auto edit = [&](const char* label, Col& c) {
        float v[3] = {c.r, c.g, c.b};
        ImGui::SetNextItemWidth(220 * u);
        if (ImGui::ColorEdit3(label, v, fl)) { c = Col{v[0], v[1], v[2], 1}; ch = true; }
    };
    if (s.bgMode == 0) ImGui::TextDisabled("The theme's own gradient (Settings > Colors: Viewport top / bottom)");
    else if (s.bgMode == 1) edit("Color##bg", s.bgTop);
    else { edit("Top##bg", s.bgTop); edit("Bottom##bg", s.bgBottom); }
    struct P { const char* name; int mode; unsigned top, bot; };
    static const P presets[] = {{"Black", 1, 0x000000, 0x000000}, {"White", 1, 0xFFFFFF, 0xFFFFFF}, {"Studio", 2, 0x3B3E44, 0x17181B},
                                {"Paper", 2, 0xF7F7F5, 0xCCCED4}, {"Midnight", 2, 0x1A2138, 0x03050D}, {"Sky", 2, 0x8CADD9, 0xEDF2F7}};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int i = 0; i < 6; i++) {
        const P& p = presets[i];
        if (i) ImGui::SameLine();
        ImGui::PushID(i);
        ImVec2 a = ImGui::GetCursorScreenPos();
        float w = 46 * u, h = 30 * u;
        if (ImGui::InvisibleButton("##bgp", ImVec2(w, h))) { s.bgMode = p.mode; s.bgTop = hex(p.top); s.bgBottom = hex(p.bot); ch = true; }
        bool hv = ImGui::IsItemHovered();
        if (hv) ImGui::SetTooltip("%s", p.name);
        auto c32 = [](unsigned v) { return IM_COL32((v >> 16) & 255, (v >> 8) & 255, v & 255, 255); };
        dl->AddRectFilledMultiColor(a, ImVec2(a.x + w, a.y + h), c32(p.top), c32(p.top), c32(p.bot), c32(p.bot));
        dl->AddRect(a, ImVec2(a.x + w, a.y + h), hv ? col("accent") : col("border"), 0, 0, hv ? 2.f : 1.f);
        ImGui::PopID();
    }
    if (ch) changed();
    return ch;
}

// ================================================================ keys
static std::string lower(std::string s) { for (auto& c : s) c = (char)std::tolower((unsigned char)c); return s; }

static const std::vector<std::pair<std::string, int>>& keyNames() {
    static std::vector<std::pair<std::string, int>> t;
    if (t.empty()) {
        for (int i = 0; i < 26; i++) t.push_back({std::string(1, (char)('A' + i)), ImGuiKey_A + i});
        for (int i = 0; i < 10; i++) t.push_back({std::string(1, (char)('0' + i)), ImGuiKey_0 + i});
        for (int i = 0; i < 12; i++) t.push_back({"F" + std::to_string(i + 1), ImGuiKey_F1 + i});
        const std::pair<const char*, int> more[] = {
            {"`", ImGuiKey_GraveAccent}, {"/", ImGuiKey_Slash}, {"-", ImGuiKey_Minus}, {"=", ImGuiKey_Equal}, {"[", ImGuiKey_LeftBracket},
            {"]", ImGuiKey_RightBracket}, {";", ImGuiKey_Semicolon}, {"'", ImGuiKey_Apostrophe}, {",", ImGuiKey_Comma}, {".", ImGuiKey_Period},
            {"\\", ImGuiKey_Backslash}, {"Space", ImGuiKey_Space}, {"Del", ImGuiKey_Delete}, {"Insert", ImGuiKey_Insert}, {"Home", ImGuiKey_Home},
            {"End", ImGuiKey_End}, {"PageUp", ImGuiKey_PageUp}, {"PageDown", ImGuiKey_PageDown}, {"Backspace", ImGuiKey_Backspace},
            {"Left", ImGuiKey_LeftArrow}, {"Right", ImGuiKey_RightArrow}, {"Up", ImGuiKey_UpArrow}, {"Down", ImGuiKey_DownArrow},
            {"Esc", ImGuiKey_Escape}, {"Enter", ImGuiKey_Enter}, {"Tab", ImGuiKey_Tab}};
        for (auto& m : more) t.push_back({m.first, m.second});
    }
    return t;
}

bool keyPressed(const std::string& key) {
    if (key.empty()) return false;
    ImGuiIO& io = ImGui::GetIO();
    bool ctrl = false, shift = false, alt = false;
    std::string k = key;
    for (;;) {
        if (k.rfind("Ctrl+", 0) == 0) { ctrl = true; k = k.substr(5); }
        else if (k.rfind("Shift+", 0) == 0) { shift = true; k = k.substr(6); }
        else if (k.rfind("Alt+", 0) == 0) { alt = true; k = k.substr(4); }
        else break;
    }
    if (io.KeyCtrl != ctrl || io.KeyShift != shift || io.KeyAlt != alt) return false;
    if (k == "Delete") k = "Del";
    if (k.size() == 1) k = std::string(1, (char)std::toupper((unsigned char)k[0]));
    for (auto& n : keyNames()) if (n.first == k) return ImGui::IsKeyPressed((ImGuiKey)n.second, false);
    return false;
}

std::string keyOf(const std::string& id, const std::string& def) {
    auto it = look().keymap.find(id);
    return it != look().keymap.end() ? it->second : def;
}

static std::string g_capture;   // the id waiting for a key
static int s_captureFrame = -10;   // the frame a capture ended: its key press must not run a command too
bool capturing() { return !g_capture.empty() || (ImGui::GetCurrentContext() && ImGui::GetFrameCount() - s_captureFrame <= 1); }

void runShortcuts(const std::vector<Command>& cmds, const std::vector<Tool>& tools, const std::string& ws) {
    if (capturing() || ImGui::GetIO().WantTextInput || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) return;
    for (auto& c : cmds) if (c.act && keyPressed(keyOf(c.id, c.key))) { c.act(); return; }
    // the open workspace first, then the others, as in 4D CASE
    for (int pass = 0; pass < 2; pass++)
        for (auto& t : tools) {
            if ((t.ws == ws) != (pass == 0) || look().hiddenTools.count(t.id)) continue;
            if (!keyPressed(keyOf(t.id, t.key))) continue;
            if (t.enabled && t.act) t.act();
            return;
        }
}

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

// ================================================================ title bar parts
float titleHeight() { return std::round(36 * look().scale()); }

void logo(ImDrawList* dl, ImVec2 c, float size) {
    float r = size * 0.55f, w = std::max(1.6f, size * 0.09f);
    ImVec2 h[6];
    for (int i = 0; i < 6; i++) { float a = (-90 + 60 * i) * 3.14159265f / 180; h[i] = ImVec2(c.x + r * cosf(a), c.y + r * sinf(a)); }
    dl->AddPolyline(h, 6, col("accent"), ImDrawFlags_Closed, w);
    ImVec2 v[3] = {h[5], c, h[1]};   // one joined path, then the third edge
    dl->AddPolyline(v, 3, col("accent"), 0, w);
    dl->AddLine(c, h[3], col("accent"), w);
}

float titleBrand(ImDrawList* dl, ImVec2 p, const char* app) {
    const float sc = look().scale(), h = titleHeight(), isz = h * 0.5f, x = p.x + 8 * sc;
    logo(dl, ImVec2(x + isz / 2, p.y + h / 2), isz);
    const ImVec2 at(x + isz + 6 * sc, p.y + (h - ImGui::GetFontSize()) / 2);
    dl->AddText(at, col("text"), app);
    return at.x + ImGui::CalcTextSize(app).x + 14 * sc;
}

void stateDot(ImDrawList* dl, ImVec2 c, ImU32 color, const char* tip) {
    const float sc = look().scale(), r = 8 * sc, h = titleHeight() / 2;
    dl->AddCircleFilled(c, 4 * sc, color);
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect(ImVec2(c.x - r, c.y - h), ImVec2(c.x + r, c.y + h))) ImGui::SetTooltip("%s", tip);
}

int windowButtons(ImDrawList* dl, ImVec2 tr, float h, bool maximized) {
    const float bw = h * 1.3f;
    int pressed = 0;
    for (int i = 0; i < 3; i++) {
        ImVec2 a(tr.x - (3 - i) * bw, tr.y), b(a.x + bw, a.y + h);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(100 + i);
        if (ImGui::InvisibleButton("##wb", ImVec2(bw, h))) pressed = i + 1;
        bool hv = ImGui::IsItemHovered();
        if (hv) dl->AddRectFilled(a, b, i == 2 ? IM_COL32(232, 17, 35, 255) : col("buttonHover"));
        if (hv) ImGui::SetTooltip("%s", i == 0 ? "Minimise" : i == 2 ? "Close" : maximized ? "Restore Down" : "Maximise");
        const float s = h * 0.36f, t = std::max(1.f, std::round(look().scale()));
        const ImU32 cc = hv && i == 2 ? IM_COL32_WHITE : col("text");
        const float ox = std::floor(a.x + (bw - s) / 2) + 0.5f, oy = std::floor(a.y + (h - s) / 2) + 0.5f;
        auto P = [&](float x, float y) { return ImVec2(ox + std::round(x / 16 * s), oy + std::round(y / 16 * s)); };
        if (i == 0) dl->AddLine(P(2, 8), P(14, 8), cc, t);
        else if (i == 1 && !maximized) dl->AddRect(P(2, 2), P(14, 14), cc, 0, 0, t);
        else if (i == 1) {
            dl->AddRect(P(1, 5), P(11, 15), cc, 0, 0, t);
            ImVec2 q[5] = {P(5, 5), P(5, 1), P(15, 1), P(15, 11), P(11, 11)};
            dl->AddPolyline(q, 5, cc, 0, t);
        } else { dl->AddLine(P(2, 2), P(14, 14), cc, t); dl->AddLine(P(14, 2), P(2, 14), cc, t); }
        ImGui::PopID();
    }
    return pressed;
}

bool menuButton(const char* label, const char* popup) {
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0);
    bool r = ImGui::Button(label);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    if (r) ImGui::OpenPopup(popup);
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + 2));
    return r;
}
bool beginMenuPopup(const char* popup) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8 * look().scale(), 8 * look().scale()));
    bool open = ImGui::BeginPopup(popup);
    ImGui::PopStyleVar();
    return open;
}
void endMenuPopup() { ImGui::EndPopup(); }

bool iconButton(const char* id, const IconFn& icon, float size, bool active, const char* tip, bool enabled) {
    ImGui::PushID(id);
    ImVec2 p = ImGui::GetCursorScreenPos();
    float pad = std::max(3.f, std::round(size * 0.16f));
    ImVec2 sz(size + pad * 2, size + pad * 2);
    bool pressed = ImGui::InvisibleButton("##ib", sz) && enabled;
    bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (active) dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), col("accent", 0.22f));
    else if (hov && enabled) dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), col("buttonHover"));
    ImU32 base = enabled ? col("text") : col("textDim", 0.6f);
    if (icon) icon(dl, ImVec2(p.x + pad, p.y + pad), size, base, enabled ? col("accent") : base);
    if (tip && hov) ImGui::SetTooltip("%s", tip);
    ImGui::PopID();
    return pressed;
}

// ================================================================ ribbon
static float ribbonIcon() { return std::round(look().iconSize * look().scale()); }
static float cellPad(float icon) { return std::max(3.f, std::round(icon * 0.16f)); }
static float tabHeight() { return std::max(std::round(24 * look().scale()), std::round(ImGui::GetFontSize() * 1.6f)); }
float ribbonHeight() {
    float icon = ribbonIcon();
    return tabHeight() + icon + 2 * cellPad(icon) + ImGui::GetFontSize() + std::round(12 * look().scale());
}

static const Tool* findTool(const std::vector<Tool>& tools, const std::string& id) { for (auto& t : tools) if (t.id == id) return &t; return nullptr; }
static std::vector<std::string> groupsOf(const std::vector<Tool>& tools, const std::string& ws) {
    std::vector<std::string> g;
    for (auto& t : tools) if (t.ws == ws && std::find(g.begin(), g.end(), t.group) == g.end()) g.push_back(t.group);
    return g;
}
static std::vector<std::string> defaultPins(const std::vector<Tool>& tools, const std::string& ws, const std::string& group) {
    std::vector<std::string> v;
    for (auto& t : tools) if (t.ws == ws && t.group == group && t.pin && (int)v.size() < look().shortcutsPerGroup) v.push_back(t.id);
    return v;
}
// only a row the person changed is kept in the settings; the others follow the defaults of the app version
static std::vector<std::string> pinsOf(const std::vector<Tool>& tools, const std::string& ws, const std::string& group) {
    auto it = look().pinned.find(ws + "/" + group);
    return it != look().pinned.end() ? it->second : defaultPins(tools, ws, group);
}
static void setPins(const std::string& key, const std::vector<std::string>& p) { look().pinned[key] = p; changed(); }

static std::string tipOf(const Tool& t) {
    std::string k = keyOf(t.id, t.key), s = t.label + (k.empty() ? "" : "  (" + k + ")");
    if (!t.tip.empty() && t.tip != t.label) s += "\n" + t.tip;
    return s;
}

static void toolMenuItem(const Tool& t) {
    if (look().hiddenTools.count(t.id)) return;
    const float s = std::round(16 * look().scale());
    ImVec2 p = ImGui::GetCursorScreenPos();
    const float rowH = std::max(s, ImGui::GetTextLineHeight()) + 4, w = ImGui::GetContentRegionAvail().x;
    const std::string key = keyOf(t.id, t.key);
    const float lx = s + 10 * look().scale(), kw = key.empty() ? 0 : ImGui::CalcTextSize(key.c_str()).x + 24 * look().scale();
    const float need = lx + ImGui::CalcTextSize(t.label.c_str()).x + kw;   // the drop-down is as wide as its widest row
    ImGui::PushID(t.id.c_str());
    if (ImGui::Selectable("##t", t.active, t.enabled ? 0 : ImGuiSelectableFlags_Disabled, ImVec2(std::max(w, need), rowH)) && t.act) t.act();
    if (ImGui::BeginDragDropSource()) {
        ImGui::SetDragDropPayload("C4DUI_TOOL", t.id.c_str(), t.id.size() + 1);
        ImGui::Text("Pin %s to the shortcut area", t.label.c_str());
        ImGui::EndDragDropSource();
    }
    if (!t.tip.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", t.tip.c_str());
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 base = t.enabled ? col("text") : col("textDim", 0.6f);
    if (t.icon) t.icon(dl, ImVec2(std::round(p.x + 2), std::round(p.y + (rowH - s) / 2)), s, base, t.enabled ? col("accent") : base);
    const float ty = p.y + (rowH - ImGui::GetTextLineHeight()) / 2;
    dl->AddText(ImVec2(p.x + lx, ty), base, t.label.c_str());
    if (!key.empty()) dl->AddText(ImVec2(p.x + std::max(w, need) - ImGui::CalcTextSize(key.c_str()).x, ty), col("textDim"), key.c_str());
}

static std::string s_dragPin, s_dragKey;
static std::vector<std::string> s_dragPins;
static bool s_delivered = false;

void ribbon(const std::vector<std::string>& tabs, std::string& ws, const std::vector<Tool>& tools) {
    const float sc = look().scale(), icon = ribbonIcon(), tabH = tabHeight(), h = ribbonHeight(), W = ImGui::GetWindowWidth();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p(ImGui::GetWindowPos().x, ImGui::GetCursorScreenPos().y);
    dl->AddRectFilled(p, ImVec2(p.x + W, p.y + tabH), col("bg"));
    dl->AddRectFilled(ImVec2(p.x, p.y + tabH), ImVec2(p.x + W, p.y + h), col("panel"));
    dl->AddLine(ImVec2(p.x, p.y + h - 1), ImVec2(p.x + W, p.y + h - 1), col("border"));
    // ---- workspace tabs
    float tx = p.x + 10 * sc;
    for (auto& t : tabs) {
        ImVec2 ts = ImGui::CalcTextSize(t.c_str());
        ImVec2 a(tx, p.y), b(tx + ts.x + 24 * sc, p.y + tabH);
        ImGui::SetCursorScreenPos(a);
        if (ImGui::InvisibleButton(("##ws" + t).c_str(), ImVec2(b.x - a.x, b.y - a.y))) ws = t;
        bool act = t == ws, hv = ImGui::IsItemHovered();
        if (act) { dl->AddRectFilled(a, b, col("panel")); dl->AddLine(ImVec2(a.x, b.y - 2), ImVec2(b.x, b.y - 2), col("accent"), 2); }
        else if (hv) dl->AddRectFilled(a, b, col("buttonHover"));
        dl->AddText(ImVec2(a.x + 12 * sc, a.y + (tabH - ts.y) / 2), act ? col("text") : col("textDim"), t.c_str());
        tx = b.x + 2;
    }
    // ---- groups
    const std::string cur = ws;
    float gx = p.x + 10 * sc;
    const float gy = p.y + tabH + 4 * sc, cell = icon + 2 * cellPad(icon);
    for (auto& g : groupsOf(tools, cur)) {
        const std::string key = cur + "/" + g;
        std::vector<std::string> pins = pinsOf(tools, cur, g);
        ImGui::PushID(key.c_str());
        float x = gx;
        int visible = 0;
        for (auto& id : pins) {
            const Tool* t = findTool(tools, id);
            if (!t || look().hiddenTools.count(id)) continue;
            ImGui::SetCursorScreenPos(ImVec2(x, gy));
            if (iconButton(id.c_str(), t->icon, icon, t->active, (tipOf(*t) + "\nDrag out of the toolbar to unpin").c_str(), t->enabled) && t->act) t->act();
            if (ImGui::BeginDragDropSource()) {
                s_dragPin = id; s_dragKey = key; s_dragPins = pins; s_delivered = false;
                ImGui::SetDragDropPayload("C4DUI_PIN", id.c_str(), id.size() + 1);
                ImGui::Text("Move / drop outside to unpin: %s", t->label.c_str());
                ImGui::EndDragDropSource();
            }
            x += cell; visible++;
        }
        ImVec2 ls = ImGui::CalcTextSize(g.c_str());
        const float areaW = std::max(cell * std::max(1, visible), ls.x + ls.y * 0.7f + 16 * sc);
        // drop target over the icon row
        const ImRect row(ImVec2(gx, gy), ImVec2(gx + areaW + 6 * sc, gy + cell));
        if (ImGui::BeginDragDropTargetCustom(row, ImGui::GetID("##row"))) {
            int at = std::max(0, std::min((int)pins.size(), (int)((ImGui::GetIO().MousePos.x - gx) / cell + 0.5f)));
            auto put = [&](const std::string& id) {
                auto it = std::find(pins.begin(), pins.end(), id);
                if (it != pins.end()) { int from = (int)(it - pins.begin()); pins.erase(it); if (at > from) at--; }
                pins.insert(pins.begin() + std::min(at, (int)pins.size()), id);
                setPins(key, pins);
            };
            if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload("C4DUI_TOOL")) put((const char*)pl->Data);
            if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload("C4DUI_PIN")) { s_delivered = true; put((const char*)pl->Data); }
            ImGui::EndDragDropTarget();
        }
        // the name with its drop-down
        const float ly = gy + cell + 2 * sc;
        ImGui::SetCursorScreenPos(ImVec2(gx, ly));
        if (ImGui::InvisibleButton("##grp", ImVec2(areaW, ls.y + 4 * sc))) ImGui::OpenPopup("##gm");
        const bool hv = ImGui::IsItemHovered();
        const ImVec2 la = ImGui::GetItemRectMin();
        if (hv) dl->AddRectFilled(la, ImGui::GetItemRectMax(), col("buttonHover"));
        const ImU32 lc = hv ? col("accent") : col("textDim");
        dl->AddText(ImVec2(la.x + 4 * sc, la.y + 2 * sc), lc, g.c_str());
        {
            const float cs = ls.y * 0.7f, cx = la.x + 8 * sc + ls.x, cy = la.y + 2 * sc + ls.y * 0.15f;
            ImVec2 v[3] = {{cx + cs * 0.25f, cy + cs * 0.375f}, {cx + cs * 0.5f, cy + cs * 0.625f}, {cx + cs * 0.75f, cy + cs * 0.375f}};
            dl->AddPolyline(v, 3, lc, 0, std::max(1.f, std::round(sc)));
        }
        ImGui::SetNextWindowPos(ImVec2(la.x, la.y + ls.y + 6 * sc));
        ImGui::SetNextWindowSizeConstraints(ImVec2(240 * sc, 0), ImVec2(4000, 4000));
        if (beginMenuPopup("##gm")) {
            for (auto& t : tools) if (t.ws == cur && t.group == g) toolMenuItem(t);
            endMenuPopup();
        }
        ImGui::PopID();
        gx += areaW + 12 * sc;
        dl->AddLine(ImVec2(gx - 6 * sc, gy + 2), ImVec2(gx - 6 * sc, ly + ls.y), col("border"));
    }
    // an icon dropped outside every row is unpinned
    if (!s_dragPin.empty() && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        if (!s_delivered && ImGui::GetDragDropPayload()) {
            auto v = s_dragPins;
            v.erase(std::remove(v.begin(), v.end(), s_dragPin), v.end());
            setPins(s_dragKey, v);
        }
        s_dragPin.clear();
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h));
    ImGui::Dummy(ImVec2(1, 0));
}

void searchPopup(bool* open, const std::vector<Tool>& tools) {
    static char buf[128] = "";
    static int sel = 0;
    if (!*open) return;
    const float sc = look().scale();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x / 2, vp->Pos.y + vp->Size.y * 0.22f), ImGuiCond_Always, ImVec2(0.5f, 0));
    ImGui::SetNextWindowSize(ImVec2(420 * sc, 0));
    static bool shown = false;
    if (!shown) { ImGui::OpenPopup("##c4dsearch"); buf[0] = 0; sel = 0; shown = true; }
    if (!ImGui::BeginPopup("##c4dsearch")) { *open = shown = false; return; }
    ImGui::TextDisabled("TOOLBOX  (Enter to run, Esc to close)");
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##q", "search tools...", buf, sizeof buf);
    std::string q = lower(buf);
    std::vector<const Tool*> hits;
    for (auto& t : tools) {
        if (look().hiddenTools.count(t.id)) continue;
        if (q.empty() || lower(t.label).find(q) != std::string::npos || lower(t.tip).find(q) != std::string::npos) hits.push_back(&t);
        if (hits.size() >= 14) break;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) sel++;
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) sel--;
    sel = std::max(0, std::min(sel, (int)hits.size() - 1));
    const bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter);
    const Tool* run = nullptr;
    for (int i = 0; i < (int)hits.size(); i++) {
        const Tool& t = *hits[i];
        const float s = std::round(16 * sc);
        ImVec2 pp = ImGui::GetCursorScreenPos();
        ImGui::PushID(t.id.c_str());
        if (ImGui::Selectable("##s", i == sel, t.enabled ? 0 : ImGuiSelectableFlags_Disabled, ImVec2(0, std::max(s, ImGui::GetTextLineHeight()))) || (enter && i == sel && t.enabled)) run = &t;
        ImGui::PopID();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (t.icon) t.icon(dl, ImVec2(std::round(pp.x + 2), std::round(pp.y)), s, col("text"), col("accent"));
        dl->AddText(ImVec2(pp.x + s + 10 * sc, pp.y), t.enabled ? col("text") : col("textDim"), t.label.c_str());
        std::string where = t.ws + " / " + t.group;
        dl->AddText(ImVec2(pp.x + ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(where.c_str()).x, pp.y), col("textDim"), where.c_str());
    }
    if (run || ImGui::IsKeyPressed(ImGuiKey_Escape)) { ImGui::CloseCurrentPopup(); *open = shown = false; }
    ImGui::EndPopup();
    if (run && run->act) run->act();
}

// ================================================================ SETTINGS
static void appearancePage(SettingsUi& ui) {
    Look& L = look();
    sectionTitle("THEME");
    if (ImGui::RadioButton("Dark", L.theme != "light")) { L.theme = "dark"; touch(); }
    ImGui::SameLine();
    if (ImGui::RadioButton("Light", L.theme == "light")) { L.theme = "light"; touch(); }
    sectionTitle("SIZES");
    int cur = stepIndex(L.uiScale);
    if (ImGui::Combo("UI scale", &cur, kStepNames, 8)) { L.uiScale = kSteps[cur]; touch(); }
    if (sliderFloat("Font size", &L.fontSize, 10, 26, "%.0f px")) { L.fontSize = std::round(L.fontSize); touch(); }
    bool ch = false;
    if (ui.rows & RowIcon) ch |= sliderFloat("Toolbar icon size", &L.iconSize, 16, 48, "%.0f px");
    if (ui.rows & RowVertex) ch |= sliderFloat("Vertex size", &L.vertexSize, 2, 16, "%.1f px");
    if (ui.rows & RowEdge) ch |= sliderFloat("Edge width", &L.edgeWidth, 0.5f, 5, "%.1f px");
    if (ui.rows & RowSketch) ch |= sliderFloat("Sketch line width", &L.sketchLineWidth, 0.5f, 6, "%.1f px");
    if (ui.rows & RowCube) ch |= sliderFloat("View cube size", &L.gizmoSize, 60, 220, "%.0f px");
    if (ui.rows & RowGridOpacity) ch |= sliderFloat("Grid opacity", &L.gridOpacity, 0, 1);
    if (ui.rows & RowGrid) ch |= ImGui::Checkbox("Show grid", &L.showGrid);
    if (ch) changed();
    if (ui.extraSizes) ui.extraSizes();
    if (ui.extraAppearance) ui.extraAppearance();
    if (ui.rows & RowBackground) { sectionTitle("VIEWPORT BACKGROUND"); backgroundEditor(); }
}

static void colorsPage(SettingsUi& ui) {
    Look& L = look();
    const bool li = L.theme == "light";
    sectionTitle(li ? "LIGHT PALETTE" : "DARK PALETTE");
    for (auto& k : Palette::keys()) {
        if (!ui.colorKeys.empty() && std::find(ui.colorKeys.begin(), ui.colorKeys.end(), k.first) == ui.colorKeys.end()) continue;
        Col& c = L.pal().c[k.first];
        float v[4] = {c.r, c.g, c.b, c.a};
        if (ImGui::ColorEdit4(k.second.c_str(), v, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar)) { c = Col{v[0], v[1], v[2], v[3]}; touch(); }
    }
    if (ImGui::Button("Reset palette")) { if (li) L.light = Palette::lightDefault(); else L.dark = Palette::darkDefault(); touch(); }
}

static void toolboxPage(SettingsUi& ui) {
    Look& L = look();
    sectionTitle("SHORTCUT AREA");
    if (sliderInt("Default shortcuts per group", &L.shortcutsPerGroup, 0, 12)) changed();
    note("Drag tools from a group's dropdown onto the icon row to pin them; drag an icon out of the toolbar to unpin. Unchecked tools are hidden everywhere.");
    if (ImGui::Button("Reset toolbox")) { L.pinned.clear(); L.hiddenTools.clear(); L.shortcutsPerGroup = Look().shortcutsPerGroup; changed(); }
    if (!ui.tools) return;
    std::vector<std::string> spaces;
    for (auto& t : *ui.tools) if (std::find(spaces.begin(), spaces.end(), t.ws) == spaces.end()) spaces.push_back(t.ws);
    for (auto& ws : spaces) {
        if (!ImGui::TreeNode(ws.c_str())) continue;
        for (auto& g : groupsOf(*ui.tools, ws)) {
            const std::string key = ws + "/" + g;
            if (!ImGui::TreeNode(key.c_str(), "%s", g.c_str())) continue;
            auto pins = pinsOf(*ui.tools, ws, g);
            for (auto& t : *ui.tools) {
                if (t.ws != ws || t.group != g) continue;
                bool vis = !L.hiddenTools.count(t.id);
                ImGui::PushID(t.id.c_str());
                if (ImGui::Checkbox("##v", &vis)) { if (vis) L.hiddenTools.erase(t.id); else L.hiddenTools.insert(t.id); changed(); }
                ImGui::SameLine();
                auto it = std::find(pins.begin(), pins.end(), t.id);
                bool pin = it != pins.end();
                if (ImGui::Checkbox("pin", &pin)) { if (pin) pins.push_back(t.id); else pins.erase(it); setPins(key, pins); }
                ImGui::SameLine();
                ImGui::TextUnformatted(t.label.c_str());
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
        ImGui::TreePop();
    }
}

// Click a shortcut, press the new key (with Ctrl / Shift / Alt if wanted). Esc cancels, x clears, < restores the default.
// Keys used twice in the same context are flagged.
static void keyboardPage(SettingsUi& ui) {
    const float sc = look().scale();
    auto& km = look().keymap;
    struct R { std::string id, label, ctx, def, cur; };
    std::vector<R> rows;
    if (ui.commands) for (auto& c : *ui.commands) rows.push_back({c.id, c.label, "Application", c.key, keyOf(c.id, c.key)});
    if (ui.tools) for (auto& t : *ui.tools) rows.push_back({t.id, t.label, t.ws, t.key, keyOf(t.id, t.key)});
    auto clash = [&](const R& r) {
        std::string who;
        if (r.cur.empty()) return who;
        for (auto& o : rows) {
            if (&o == &r || o.cur.empty() || lower(o.cur) != lower(r.cur)) continue;
            if (r.ctx == "Application" || o.ctx == "Application" || r.ctx == o.ctx) { if (!who.empty()) who += ", "; who += o.label; }
        }
        return who;
    };
    sectionTitle("KEYBOARD SHORTCUTS");
    note("Click a shortcut and press the new key (Ctrl / Shift / Alt allowed). Esc cancels.");
    static char filter[64] = "";
    ImGui::SetNextItemWidth(220 * sc);
    ImGui::InputTextWithHint("##f", "filter commands or keys", filter, sizeof filter);
    ImGui::SameLine();
    if (ImGui::Button("Reset all shortcuts")) ImGui::OpenPopup("RESET SHORTCUTS");
    if (ImGui::BeginPopupModal("RESET SHORTCUTS", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Restore every shortcut to its default?");
        if (ImGui::Button("Reset")) { km.clear(); changed(); ImGui::CloseCurrentPopup(); }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    note(ui.fixedKeys);

    if (!g_capture.empty()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) { g_capture.clear(); s_captureFrame = ImGui::GetFrameCount(); }
        else {
            std::string k = captureKey();
            if (!k.empty()) {
                std::string def;
                for (auto& r : rows) if (r.id == g_capture) def = r.def;
                if (k == def) km.erase(g_capture); else km[g_capture] = k;
                changed();
                g_capture.clear();
                s_captureFrame = ImGui::GetFrameCount();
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
            if (!f.empty() && lower(r.label).find(f) == std::string::npos && lower(r.cur).find(f) == std::string::npos && lower(r.ctx).find(f) == std::string::npos) continue;
            if (r.ctx != lastCtx) {
                lastCtx = r.ctx;
                ImGui::TableNextRow(); ImGui::TableSetColumnIndex(0);
                ImGui::TextColored(colv("accent"), "%s", r.ctx.c_str());
            }
            ImGui::TableNextRow();
            ImGui::PushID(r.id.c_str());
            ImGui::TableSetColumnIndex(0); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(r.label.c_str());
            ImGui::TableSetColumnIndex(1);
            const bool cap = g_capture == r.id;
            if (cap) { ImGui::PushStyleColor(ImGuiCol_Button, colv("accent", 0.85f)); ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1)); }
            std::string lbl = cap ? std::string("press a key...") : r.cur.empty() ? std::string("-") : r.cur;
            if (ImGui::Button((lbl + "##k").c_str(), ImVec2(-1, 0))) g_capture = cap ? std::string() : r.id;
            if (cap) ImGui::PopStyleColor(2);
            ImGui::TableSetColumnIndex(2);
            const bool own = km.count(r.id) > 0;
            if (!r.cur.empty()) {
                if (ImGui::SmallButton("x")) { km[r.id] = ""; changed(); if (cap) g_capture.clear(); }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("No shortcut");
            }
            if (own) {
                if (!r.cur.empty()) ImGui::SameLine();
                if (ImGui::SmallButton("<")) { km.erase(r.id); changed(); }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Default: %s", r.def.empty() ? "none" : r.def.c_str());
            }
            ImGui::TableSetColumnIndex(3);
            std::string c = clash(r);
            if (!c.empty()) { ImGui::AlignTextToFramePadding(); ImGui::TextColored(colv("error"), "also: %s", c.c_str()); }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
}

void settingsWindow(bool* open, SettingsUi& ui) {
    if (!*open) { g_capture.clear(); return; }
    const float sc = look().scale();
    const ImVec2 room = ImGui::GetMainViewport()->Size;
    // the window keeps its proportions when the size of the UI changes
    static float s_text = 0;
    static ImVec2 s_size;
    const float text = ImGui::GetFontSize();
    if (s_text > 0 && s_text != text && s_size.x > 0) ImGui::SetNextWindowSize(ImVec2(std::min(s_size.x * text / s_text, room.x * 0.94f), std::min(s_size.y * text / s_text, room.y * 0.9f)));
    else ImGui::SetNextWindowSize(ImVec2(std::min(760 * sc, room.x * 0.94f), std::min(560 * sc, room.y * 0.9f)), ImGuiCond_FirstUseEver);
    s_text = text;
    ImGui::SetNextWindowSizeConstraints(ImVec2(std::min(480 * sc, room.x * 0.94f), std::min(270 * sc, room.y * 0.9f)), ImVec2(FLT_MAX, FLT_MAX));
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("SETTINGS", open, ImGuiWindowFlags_NoDocking)) { g_capture.clear(); ImGui::End(); return; }
    s_size = ImGui::GetWindowSize();
    ImGui::BeginChild("##pages", ImVec2(150 * sc, 0), ImGuiChildFlags_Borders);
    for (auto& p : ui.pages) if (ImGui::Selectable(p.name.c_str(), ui.page == p.name)) ui.page = p.name;
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##page", ImVec2(0, 0));
    ImGui::PushItemWidth(220 * sc);
    if (ui.page != "Keyboard") g_capture.clear();
    for (auto& p : ui.pages) {
        if (p.name != ui.page) continue;
        ImGui::PushID(p.name.c_str());
        if (p.draw) p.draw();
        else if (p.name == "Appearance") appearancePage(ui);
        else if (p.name == "Colors") colorsPage(ui);
        else if (p.name == "Toolbox") toolboxPage(ui);
        else if (p.name == "Keyboard") keyboardPage(ui);
        ImGui::PopID();
        break;
    }
    ImGui::PopItemWidth();
    ImGui::EndChild();
    ImGui::End();
}

bool panelsPage(const std::vector<PanelRow>& rows, const std::function<void()>& resetLayout) {
    bool ch = false;
    sectionTitle("VISIBLE PANELS");
    for (auto& r : rows) {
        if (r.level) ImGui::Indent();
        ch |= ImGui::Checkbox(r.label, r.show);
        if (r.level) ImGui::Unindent();
    }
    note("Drag a panel by its title to move it. Drop it on a marker to snap it beside another panel, or on a title to combine them. Drag the line between two panels to resize them. The arrow in the title collapses a panel.");
    if (ImGui::Button("Reset panel layout") && resetLayout) resetLayout();
    return ch;
}

json presetLook(const json& s) {
    json all, out = json::object();
    Look().toJson(all);
    const json& from = s.is_object() && s.contains("look") ? s["look"] : s;
    if (from.is_object()) for (auto& kv : all.items()) if (from.contains(kv.key())) out[kv.key()] = from[kv.key()];
    return out;
}

void presetsPage(PresetUi& p) {
    sectionTitle("PRESETS (.zip)");
    if (ImGui::Button("Export preset...") && p.exportFile) p.exportFile();
    ImGui::SameLine();
    if (ImGui::Button("Import preset...") && p.importFile) p.importFile();
    note(p.holds);
    note("The colors and sizes of a preset work in all four apps. The panel layout goes back only into the app it came from.");
    if (!p.message.empty()) ImGui::TextWrapped("%s", p.message.c_str());
    if (p.extra) p.extra();
    sectionTitle("RESET");
    ImGui::PushStyleColor(ImGuiCol_Button, colv("error", 0.6f));
    if (ImGui::Button("Reset everything to defaults")) ImGui::OpenPopup("RESET");
    ImGui::PopStyleColor();
    if (ImGui::BeginPopupModal("RESET", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Reset all settings, colors, shortcuts and the panel layout?");
        if (*p.keeps) ImGui::TextUnformatted(p.keeps);
        if (ImGui::Button("Reset")) { if (p.reset) p.reset(); ImGui::CloseCurrentPopup(); }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

}   // namespace c4dui
