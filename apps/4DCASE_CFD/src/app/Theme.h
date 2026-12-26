// 4D CASE CFD - colours and fonts. The look itself (palettes, sizes, style) is 4D CASE's own: ui3d/C4dUi.
// The names below are set from the palette by apply(), so everything the app draws itself follows the theme.
#pragma once
#include <imgui.h>

namespace theme {
extern ImU32 kTitle, kPanel, kHeader, kSplit, kAccent, kIcon, kIconLight, kActiveBg, kText, kTextDim, kGood, kWarn, kBad, kInput, kHover;
ImU32 line(int alpha);   // thin lines and frames over a panel or a plot: the text colour, see-through (alpha 0..255)
ImU32 plate(int alpha);  // the panel colour behind text in the viewport

void apply();                             // between frames: after loadFonts and whenever c4dui::applyPending()
void loadFonts(const char* resourceDir);  // once, at the unscaled size
extern ImFont* fontRegular;
extern ImFont* fontBold;
extern ImFont* fontMono;
extern ImFont* fontSmall;
extern ImFont* fontBig;
}  // namespace theme
