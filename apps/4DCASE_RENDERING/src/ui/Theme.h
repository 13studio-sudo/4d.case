// The look of 4D CASE. Colours, sizes and the SETTINGS window come from C4dUi (shared by the 4D CASE apps); this file only
// gives the names the panels of RENDERING use. sync() copies the palette after every change of theme or colours.
#pragma once
#include <imgui.h>
#include <string>

namespace cr::theme {
inline ImU32 kOrange = IM_COL32(255, 122, 24, 255);     // accent
inline ImU32 kOrangeDim = IM_COL32(255, 122, 24, 110);
inline ImU32 kOnAccent = IM_COL32(20, 20, 20, 255);     // text on an accent button
inline ImU32 kPanelBg = IM_COL32(35, 36, 40, 255);
inline ImU32 kOverlay = IM_COL32(35, 36, 40, 240);      // boxes over the picture
inline ImU32 kInput = IM_COL32(24, 25, 28, 255);
inline ImU32 kText = IM_COL32(228, 228, 230, 255);
inline ImU32 kTextDim = IM_COL32(142, 143, 150, 255);
inline ImU32 kLine = IM_COL32(58, 59, 65, 255);
inline ImU32 kOk = IM_COL32(95, 211, 141, 255);
inline ImU32 kError = IM_COL32(255, 85, 85, 255);
inline ImU32 kViewportBg = IM_COL32(23, 24, 27, 255);
inline ImVec4 v4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }
void sync();                      // after c4dui::applyStyle()
float px(float v);                // a length at 100 %, times the UI scale
ImFont* loadFonts(const std::string& fontDir, ImFont** bold, ImFont** mono);
void sectionLabel(const char* text);                                // orange title with a line, as in 4D CASE
bool accentButton(const char* label, ImVec2 size = ImVec2(0, 0));   // the one main action of a window
}
