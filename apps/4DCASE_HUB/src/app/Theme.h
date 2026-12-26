// 4D CASE HUB - the colors and fonts of the HUB. They follow the look of 4D CASE (shared_ui/C4dUi: theme, palette,
// UI scale, font size) and change while the HUB runs. (4D CASE CFD has its own app/Theme.h; this one comes first here.)
#pragma once
#include <imgui.h>

namespace theme {
extern ImU32 kTitle, kPanel, kHeader, kSplit, kAccent, kIcon, kIconLight, kActiveBg, kText, kTextDim, kGood, kWarn, kBad;
extern ImU32 kCard;      // key number cards, boxes, charts
extern ImU32 kView;      // behind the live views
extern ImU32 kStrong;    // values and names that stand out
extern ImU32 kButton, kHover, kRowAlt, kRowSel, kGrey, kOff, kQueued;
ImU32 line(int alpha);   // thin lines and tints on the panel: white in the dark theme, black in the light one
void loadFonts(const char* resourceDir);
void sync();             // after a change of the settings: style, colors and font sizes
extern ImFont *fontRegular, *fontBold, *fontMono, *fontSmall, *fontBig;
}  // namespace theme
