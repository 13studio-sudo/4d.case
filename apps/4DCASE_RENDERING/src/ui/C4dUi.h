// C4dUi - the look, the SETTINGS window and the ribbon of 4D CASE, shared by 4D CASE CFD, 4D CASE HUB and 4D CASE RENDERING.
// A port of 4D CASE 0.1.1 (core/Settings, ui/Theme.cpp, ui/Dialogs.cpp, ui/Chrome.cpp). Master copy: design_system/shared_ui; the apps
// build from a copy in their own source tree, so change it here first and copy it again.
// Needs Dear ImGui 1.92+ (docking) and nlohmann json. No window system, no OpenGL, no file access.
#pragma once
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <imgui.h>
#include <nlohmann/json.hpp>

namespace c4dui {

struct Col { float r = 1, g = 1, b = 1, a = 1; };

struct Palette {
    std::map<std::string, Col> c;
    Col get(const std::string& k) const { auto it = c.find(k); return it == c.end() ? Col{1, 0, 1, 1} : it->second; }
    static Palette darkDefault();
    static Palette lightDefault();
    static const std::vector<std::pair<std::string, std::string>>& keys();   // key, label
};

// every value has the name and the default it has in 4D CASE's settings.json
struct Look {
    std::string theme = "dark";   // dark | light
    Palette dark = Palette::darkDefault(), light = Palette::lightDefault();
    float uiScale = 1.0f;         // 1, 1.25, 1.5, 1.75, 2, 2.25, 2.5, 3
    float fontSize = 15.0f, iconSize = 26.0f, vertexSize = 6.0f, edgeWidth = 1.6f, sketchLineWidth = 2.0f, gizmoSize = 110.0f, gridOpacity = 0.6f;
    bool showGrid = true;
    int bgMode = 0;               // viewport background: 0 the theme's gradient, 1 one colour (bgTop), 2 gradient bgTop -> bgBottom
    Col bgTop{0x3B / 255.f, 0x3E / 255.f, 0x44 / 255.f, 1}, bgBottom{0x17 / 255.f, 0x18 / 255.f, 0x1B / 255.f, 1};
    int shortcutsPerGroup = 5;
    std::map<std::string, std::vector<std::string>> pinned;   // "WORKSPACE/GROUP" -> tool ids in the icon row
    std::set<std::string> hiddenTools;
    std::map<std::string, std::string> keymap;                // command or tool id -> key (override)

    float dpi = 1.0f;             // not saved: an app that follows the Windows display scale sets it; scale() = uiScale * dpi
    float scale() const { return uiScale * dpi; }
    const Palette& pal() const { return theme == "light" ? light : dark; }
    Palette& pal() { return theme == "light" ? light : dark; }
    void background(Col& top, Col& bottom) const;
    void toJson(nlohmann::json& j) const;     // adds its keys to an object
    void fromJson(const nlohmann::json& j);   // keys that are missing get their default
    void reset() { float d = dpi; *this = Look(); dpi = d; }
};
Look& look();
float snapScale(float s);         // the nearest offered UI scale
// Goes up with every change made through this file (SETTINGS, ribbon pins, keys): save when it differs from the last value.
int changes();
void touch();                     // an app changed look() itself (menu, command): style and counter are brought up to date

// Call once after the fonts are loaded and before NewFrame() whenever applyPending() is true. Sizes go through
// style.FontSizeBase / FontScaleMain as in 4D CASE, so load every font once at its unscaled size.
void applyStyle();
bool applyPending();              // a change of theme, colours or sizes waits for applyStyle()

ImVec4 colv(const char* key, float alphaMul = 1.f);
ImU32 col(const char* key, float alphaMul = 1.f);
void sectionTitle(const char* t);
void note(const char* t);         // a dim, wrapped explanation below a control
bool sliderFloat(const char* label, float* v, float lo, float hi, const char* fmt = "%.3f");   // double-click to type a value
bool sliderInt(const char* label, int* v, int lo, int hi, const char* fmt = "%d");
bool backgroundEditor();          // Theme / Solid / Gradient with presets (View > Background, SETTINGS > Appearance)

// ---------------------------------------------------------------- commands, keys, ribbon
using IconFn = std::function<void(ImDrawList*, ImVec2 pos, float size, ImU32 base, ImU32 accent)>;
struct Tool {
    std::string id, ws, group, label, tip, key;   // key: the default shortcut, "Ctrl+Shift+S"; empty = none
    IconFn icon;
    std::function<void()> act;
    bool active = false, enabled = true;
    bool pin = true;              // in the icon row by default
};
struct Command { std::string id, label, key; std::function<void()> act; };   // application shortcuts (File, View ...)

std::string keyOf(const std::string& id, const std::string& def);   // the person's key, else the default
bool keyPressed(const std::string& key);
bool capturing();                 // SETTINGS > Keyboard waits for a key: run no shortcuts
void runShortcuts(const std::vector<Command>& cmds, const std::vector<Tool>& tools, const std::string& ws);

bool iconButton(const char* id, const IconFn& icon, float size, bool active = false, const char* tip = nullptr, bool enabled = true);
bool menuButton(const char* label, const char* popup);              // "File", "View": opens popup right below itself
bool beginMenuPopup(const char* popup);                             // true: draw the items, then endMenuPopup()
void endMenuPopup();
float titleHeight();              // 36 * scale
float ribbonHeight();
void logo(ImDrawList* dl, ImVec2 center, float size);               // the orange cube of the title bar
float titleBrand(ImDrawList* dl, ImVec2 windowPos, const char* app);   // cube and name at the left of the title row; returns the x where File begins
void stateDot(ImDrawList* dl, ImVec2 center, ImU32 color, const char* tip);     // left of the settings button: green ready, orange working, amber look here, red broken
int windowButtons(ImDrawList* dl, ImVec2 topRight, float h, bool maximized);   // 1 minimise, 2 maximise / restore, 3 close, 0 none
// the tabs and the groups below them, drawn at the cursor of the current window over its whole width. ws may change.
void ribbon(const std::vector<std::string>& tabs, std::string& ws, const std::vector<Tool>& tools);
void searchPopup(bool* open, const std::vector<Tool>& tools);       // the toolbox (S)

// ---------------------------------------------------------------- SETTINGS
enum Row : unsigned { RowIcon = 1, RowVertex = 2, RowEdge = 4, RowSketch = 8, RowCube = 16, RowGridOpacity = 32, RowGrid = 64, RowBackground = 128, RowsAll = 255 };
struct Page { std::string name; std::function<void()> draw; };
struct SettingsUi {
    // the pages in their order; the names "Appearance", "Colors", "Toolbox" and "Keyboard" may have no draw function: they are built in
    std::vector<Page> pages;
    std::string page = "General";                  // the open page; may be set from outside
    unsigned rows = RowsAll;                       // the rows of Appearance this app has (theme, UI scale and font size are always there)
    std::function<void()> extraSizes;              // more rows at the end of SIZES
    std::function<void()> extraAppearance;         // more sections before VIEWPORT BACKGROUND
    std::vector<std::string> colorKeys;            // the rows of Colors; empty = all
    const std::vector<Tool>* tools = nullptr;      // for Toolbox and Keyboard
    const std::vector<Command>* commands = nullptr;
    const char* fixedKeys = "Fixed: Esc cancel";
};
void settingsWindow(bool* open, SettingsUi& ui);

// the page Panels: one row per panel (level 1 = inside the panel above), the same explanation and the reset button in every app
struct PanelRow { const char* label; bool* show; int level = 0; };
bool panelsPage(const std::vector<PanelRow>& rows, const std::function<void()>& resetLayout);   // true when a box changed

// the page Presets: a .zip with manifest.json, settings.json and layout.ini
struct PresetUi {
    std::function<void()> exportFile, importFile;   // ask for the file and do it
    std::function<void()> reset;                    // after the person said yes
    const char* holds = "A preset holds settings, colors, toolbox, shortcuts and the panel layout.";
    const char* keeps = "";                         // what a reset leaves alone
    std::function<void()> extra;                    // more sections between PRESETS and RESET
    std::string message;                            // the last result
};
void presetsPage(PresetUi& p);
nlohmann::json presetLook(const nlohmann::json& settings);   // the colors, sizes, toolbox and keys in the settings.json of a preset of any of the four apps

}   // namespace c4dui
