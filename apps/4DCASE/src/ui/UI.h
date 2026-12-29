// 4D CASE — UI panels. All windows are ImGui docking windows: drag to move,
// resize, snap/stitch into dock nodes, collapse; visibility lives in Settings.
#pragma once
#include <string>
#include "imgui.h"
#include <map>
#include <array>
#include <string>
#include "core/Settings.h"

namespace c4d {
class App;
namespace ui {

ImU32 col(const char* key, float alphaMul = 1.f);
ImVec4 colv(const char* key, float alphaMul = 1.f);
void applyStyle();
void syncLook();                  // the shared windows (ui/suite) take the colors and sizes of S()

// minimalist procedural icons (16x16 design grid, two-tone)
void drawIcon(ImDrawList* dl, const std::string& key, ImVec2 pos, float size, ImU32 base, ImU32 accent);
bool iconButton(const char* id, const std::string& icon, float size, bool active = false, const char* tip = nullptr, bool enabled = true);
// sliders that also take a typed value: double-click (or Ctrl+click) to enter a number
bool sliderFloat(const char* label, float* v, float lo, float hi, const char* fmt = "%.3f");
bool sliderInt(const char* label, int* v, int lo, int hi, const char* fmt = "%d");

void titleBar(App& app);
void backgroundEditor();   // viewport background: Theme / Solid / Gradient, colour pickers, presets (View menu, Preferences)
void toolbar(App& app);
void browser(App& app);
void timeline(App& app);
void statusPanel(App& app);
void tipsPanel(App& app);
void presentOverlay(App& app);   // View > Show clicks and keys
// screen rectangles of named widgets from the last frame (ui.rects API: scripted tutorials, UI tests)
void uiMark(const std::string& name);                       // the last item
void uiMarkRect(const std::string& name, ImVec2 a, ImVec2 b);
void uiRectsNewFrame();
const std::map<std::string, std::array<float, 4>>& uiRects();
void viewport(App& app);
void commandDialog(App& app);
void settingsWindow(App& app);
void aboutWindow(App& app);
void controlWindow(App& app);         // the start choice: manual, Claude, open source model (ui/Suite.cpp)
void controlPage(App& app);           // SETTINGS > Control
bool chooseMode(App& app, const char* mode);   // false: the start window is open, a work folder is needed first   // "manual", "claude", "open": starts or stops the local server and saves
void addinsWindow(App& app);
void searchPopup(App& app);
void bomWindow(App& app);
void libraryWindow(App& app);   // McMaster-Carr downloads and other parts kept in Documents\4D CASE\library
void motionWindow(App& app);   // SOLID > ASSEMBLE > Motion
void paramsWindow(App& app);   // MODIFY > Change Parameters: user parameters that feature values can use ("WB/2", "rim_d + 2*84")
void materialsWindow(App& app);
bool cutStyleCombo();                          // cut faces of section views: plain or hatched (preferences, section tool)
void makeWindow(App& app);                     // INSPECT > Production Check: thin walls, screws, interference at rest and in motion
void drawingDialog(App& app);
void modals(App& app);
void busyWindow(App& app);   // progress of long work beside the window
void welcome(App& app);
float historyHeight();               // default (slim) HISTORY panel height              // tutorial pages
void dockLayout(App& app, unsigned dockId, bool reset);

struct Material { std::string name; double density; float r, g, b; };
std::vector<Material>& materials();
const Material* findMaterial(const std::string& name);

} // namespace ui
} // namespace c4d
