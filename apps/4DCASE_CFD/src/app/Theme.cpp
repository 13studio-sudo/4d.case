#include "Theme.h"
#include "Util.h"
#include "../ui3d/C4dUi.h"

namespace theme {
ImFont* fontRegular = nullptr;
ImFont* fontBold = nullptr;
ImFont* fontMono = nullptr;
ImFont* fontSmall = nullptr;
ImFont* fontBig = nullptr;
ImU32 kTitle, kPanel, kHeader, kSplit, kAccent, kIcon, kIconLight, kActiveBg, kText, kTextDim, kGood, kWarn, kBad, kInput, kHover;

ImU32 line(int a) { return (kText & ~IM_COL32_A_MASK) | ((ImU32)a << IM_COL32_A_SHIFT); }
ImU32 plate(int a) { return (kPanel & ~IM_COL32_A_MASK) | ((ImU32)a << IM_COL32_A_SHIFT); }

void apply() {
    c4dui::applyStyle();
    auto c = [](const char* k) { return ImGui::ColorConvertFloat4ToU32(c4dui::colv(k)); };
    kTitle = c("bg"); kPanel = c("panel"); kHeader = c("panel2"); kSplit = c("border");
    kAccent = kIcon = c("accent"); kIconLight = kText = c("text"); kTextDim = c("textDim");
    kGood = c("ok"); kBad = c("error"); kInput = c("input"); kHover = c("buttonHover");
    ImVec4 p = c4dui::colv("panel"), a = c4dui::colv("accent");
    kActiveBg = ImGui::ColorConvertFloat4ToU32(ImVec4(p.x + (a.x - p.x) * 0.22f, p.y + (a.y - p.y) * 0.22f, p.z + (a.z - p.z) * 0.22f, 1));
    kWarn = p.x + p.y + p.z > 1.5f ? IM_COL32(0xB0, 0x74, 0x00, 255) : IM_COL32(0xF2, 0xB2, 0x3A, 255);   // readable on a light panel too
    // PushFont(font) uses LegacySize: these fonts keep their size beside the text (15 px) when the font size changes
    const float f = c4dui::look().fontSize / 15.f;
    const std::pair<ImFont*, float> sizes[] = {{fontRegular, 15.f}, {fontBold, 15.f}, {fontMono, 14.f}, {fontSmall, 12.5f}, {fontBig, 22.f}};
    for (auto& s : sizes) if (s.first) s.first->LegacySize = s.second * f;
}

void loadFonts(const char* resDir) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    std::string fonts = util::join(resDir, "fonts");
    std::string reg = util::join(fonts, "Roboto-Regular.ttf"), bold = util::join(fonts, "Roboto-Bold.ttf"), mono = util::join(fonts, "Inconsolata-Medium.ttf");
    auto load = [&](const std::string& p, float px) -> ImFont* {
        if (util::fileExists(p)) return io.Fonts->AddFontFromFileTTF(p.c_str(), px);
        ImFontConfig d; d.SizePixels = px;
        return io.Fonts->AddFontDefault(&d);
    };
    fontRegular = load(reg, 15.f);
    fontBold = load(bold, 15.f);
    fontMono = load(mono, 14.f);
    fontSmall = load(reg, 12.5f);
    fontBig = load(bold, 22.f);
    io.FontDefault = fontRegular;
}
}  // namespace theme
