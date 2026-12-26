// 4D CASE — user settings (persisted as JSON in the user folder, exportable as a
// preset .zip). Every field has a default; reset() restores all of them.
#pragma once
#include <string>
#include <vector>
#include <map>
#include <set>
#include "core/Json.h"

namespace c4d {

struct Col { float r = 1, g = 1, b = 1, a = 1; };

// Named palette entries, editable in Settings > Colors.
struct Palette {
    std::map<std::string, Col> c;
    Col get(const std::string& k) const { auto it = c.find(k); return it == c.end() ? Col{1, 0, 1, 1} : it->second; }
    static Palette darkDefault();
    static Palette lightDefault();
    static std::vector<std::pair<std::string, std::string>> keys(); // key, label
};

struct Settings {
    // appearance
    std::string theme = "dark";              // dark | light
    Palette dark = Palette::darkDefault();
    Palette light = Palette::lightDefault();
    float uiScale = 1.0f;                    // global UI scale
    float fontSize = 15.0f;                  // base font px
    float iconSize = 26.0f;                  // toolbox shortcut icons
    float vertexSize = 6.0f;                 // px
    float edgeWidth = 1.6f;                  // px
    float sketchLineWidth = 2.0f;            // px
    float gizmoSize = 110.0f;                // view cube px
    float gridOpacity = 0.6f;
    bool showGrid = true;
    bool showEdges = true;                 // body edge lines (off: clean renders and turntables)
    int cutStyle = 1;                      // cut faces in section views: 0 plain in the colour of the part, 1 hatched in the 4D CASE colours (render/SectionColours.h), 2 hatched in the colour of the part
    bool showFlow = false;                 // flow lines: trimmed U/V isoparms drawn on the bodies (surface flow review)
    float flowSpacing = 0.0f;              // 0: flow lines at the surface's knots (its span lines); > 0: mm apart
    bool perspective = false;   // orthographic by default
    // viewport background (0.0.25): 0 = the theme's gradient (Viewport top / bottom), 1 = one solid colour
    // (bgTop), 2 = a gradient of bgTop -> bgBottom; View > Background, SETTINGS > Appearance, API view.background
    int bgMode = 0;
    Col bgTop{0x3B / 255.f, 0x3E / 255.f, 0x44 / 255.f, 1}, bgBottom{0x17 / 255.f, 0x18 / 255.f, 0x1B / 255.f, 1};
    void background(Col& top, Col& bottom) const;
    std::string upAxis = "Z";                // default modeling orientation for new designs: X | Y | Z
    bool orbitConstrained = true;
    int layoutVersion = 0;                 // bumped when the default panel layout changes (applied once)
    bool invertZoom = true;      // wheel up zooms out (0.0.6 default); false = wheel up zooms in
    float wheelZoomSpeed = 1.0f; // wheel zoom sensitivity (step multiplier)
    float moveStep = 1.0f;       // gizmo: Shift moves in steps of this many mm
    float rotateStep = 15.0f;    // gizmo: Shift rotates in steps of this many degrees
    float agentTempo = 1.0f;     // AGENT: seconds between the design steps the agent runs (0 = full speed)
    bool agentFollow = true;
    bool presentMode = false;    // show clicks and keys (cursor halo, click ripples, key pill) for recordings
    bool driveRecord = true;     // Claude session: record the screen (4DCASE_testrec)
    bool drivePresent = true;    // Claude session: show clicks and keys while Claude has the cursor
    std::string driveFolder;     // Claude session bridge folder ("" = <4D CASE folder>/bridge)

    // modeling
    std::string units = "mm";                // mm cm m in ft
    int undoLimit = 100;
    int displayPrecision = 2;
    bool meshSmooth = true;                 // imported meshes (OBJ, STL, FBX): round display of curved parts
    double meshAngle = 31;                  // degrees: edges sharper than this stay sharp
    double meshQuality = 0.5;                // 0..1 (higher = finer)

    // toolbox
    int shortcutsPerGroup = 5;
    std::map<std::string, std::vector<std::string>> pinned;   // groupKey -> tool ids
    std::set<std::string> hiddenTools;
    std::map<std::string, std::string> keymap;                // tool id -> key (override)

    // panels
    bool showBrowser = true, showTimeline = true, showStatus = true, showCommandDialog = true, showTips = false;

    // integrations
    bool serverEnabled = true;
    int serverPort = 47400;
    std::string pythonExe;                    // empty = auto (py -3 / python)
    std::string claudeExe;                    // empty = auto ("claude")
    bool cmdUnknownToClaude = false;

    // recorder
    int recFps = 10;
    int recQuality = 70;
    std::map<std::string, std::string> importPrefs;   // last choices per extension: "<ext>.up" = Z|Y, "<ext>.units" = mm|cm|m|in

    const Palette& pal() const { return theme == "light" ? light : dark; }
    Palette& pal() { return theme == "light" ? light : dark; }

    json toJson() const;
    void fromJson(const json& j);
    void reset();
    bool load(const std::string& path);
    bool save(const std::string& path) const;
};

Settings& S();   // global settings instance

// unit helpers
double unitToMM(const std::string& u);
double toDisplay(double mm);      // mm -> current unit
std::string fmtLen(double mm, bool withUnit = true);

} // namespace c4d
