#include "Theme.h"
#include "C4dUi.h"
#include "app/Util.h"

namespace theme {
ImU32 kTitle, kPanel, kHeader, kSplit, kAccent, kIcon, kIconLight, kActiveBg, kText, kTextDim, kGood, kWarn, kBad;
ImU32 kCard, kView, kStrong, kButton, kHover, kRowAlt, kRowSel, kGrey, kOff, kQueued;
ImFont *fontRegular = nullptr, *fontBold = nullptr, *fontMono = nullptr, *fontSmall = nullptr, *fontBig = nullptr;
static bool g_light = false;

static ImU32 mix(ImVec4 a, ImVec4 b, float t) { return ImGui::ColorConvertFloat4ToU32(ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, 1)); }
ImU32 line(int alpha) { return g_light ? IM_COL32(0, 0, 0, alpha) : IM_COL32(255, 255, 255, alpha); }

// the fonts are kept at their size for 15 px; the settings scale them (style.FontSizeBase, style.FontScaleMain)
static const float kSmall = 12.5f / 15, kMono = 14.f / 15, kBig = 22.f / 15;

void loadFonts(const char* resDir) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    const std::string fonts = util::join(resDir, "fonts");
    ImFontConfig cfg;
    cfg.OversampleH = 2;
    auto load = [&](const char* name, float px) {
        const std::string p = util::join(fonts, name);
        ImFont* f = util::fileExists(p) ? io.Fonts->AddFontFromFileTTF(p.c_str(), px, &cfg) : io.Fonts->AddFontDefault();
        return f;
    };
    fontRegular = load("Roboto-Regular.ttf", 15);
    fontBold = load("Roboto-Bold.ttf", 15);
    fontMono = load("Inconsolata-Medium.ttf", 15 * kMono);
    fontSmall = load("Roboto-Regular.ttf", 15 * kSmall);
    fontBig = load("Roboto-Bold.ttf", 15 * kBig);
    io.FontDefault = fontRegular;
}

void sync() {
    c4dui::applyStyle();
    using c4dui::colv;
    auto u = [](const char* k) { ImVec4 c = colv(k); return ImGui::ColorConvertFloat4ToU32(c); };
    const ImVec4 panel = colv("panel"), acc = colv("accent"), bg = colv("bg"), text = colv("text"), in = colv("input"), p2 = colv("panel2");
    g_light = (panel.x + panel.y + panel.z) > 1.5f;
    const ImVec4 white(1, 1, 1, 1), black(0, 0, 0, 1);
    kTitle = u("bg"); kPanel = u("panel"); kHeader = u("panel2"); kSplit = u("border"); kAccent = u("accent");
    kText = u("text"); kTextDim = u("textDim"); kBad = u("error"); kButton = u("button"); kHover = u("buttonHover");
    kIcon = g_light ? mix(acc, black, 0.12f) : mix(acc, white, 0.2f);
    kIconLight = u("text");
    kActiveBg = mix(panel, acc, 0.25f);
    kGood = g_light ? mix(colv("ok"), black, 0.35f) : u("ok");
    kWarn = g_light ? IM_COL32(0xB0, 0x74, 0x00, 255) : IM_COL32(0xF2, 0xB2, 0x3A, 255);
    kQueued = g_light ? IM_COL32(0x2F, 0x62, 0xB8, 255) : IM_COL32(0x6E, 0x9C, 0xE6, 255);
    kCard = g_light ? u("input") : mix(in, panel, 0.2f);
    kView = g_light ? mix(bg, black, 0.06f) : mix(in, black, 0.25f);
    kStrong = mix(text, g_light ? black : white, 0.85f);
    kRowAlt = mix(panel, p2, 0.45f);
    kRowSel = mix(panel, acc, 0.12f);
    kGrey = mix(colv("border"), colv("textDim"), 0.15f);
    kOff = mix(colv("textDim"), panel, 0.4f);
    const float px = ImGui::GetStyle().FontSizeBase;
    fontRegular->LegacySize = fontBold->LegacySize = px;
    fontMono->LegacySize = px * kMono; fontSmall->LegacySize = px * kSmall; fontBig->LegacySize = px * kBig;
}
}  // namespace theme
