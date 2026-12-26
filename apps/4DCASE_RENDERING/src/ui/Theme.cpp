#include "ui/Theme.h"
#include "ui/C4dUi.h"
#include "util/Utf8.h"
#include <cmath>
#include <filesystem>

namespace cr::theme {

void sync() {
    auto c = [](const char* k, float a = 1.f) { ImVec4 v = c4dui::colv(k, a); return ImGui::ColorConvertFloat4ToU32(v); };
    kOrange = c("accent"); kOrangeDim = c("accent", 0.43f);
    kPanelBg = c("panel"); kOverlay = c("panel", 0.94f); kInput = c("input");
    kText = c("text"); kTextDim = c("textDim"); kLine = c("border"); kOk = c("ok"); kError = c("error"); kViewportBg = c("vpBottom");
    ImVec4 a = c4dui::colv("accent");
    kOnAccent = 0.3f * a.x + 0.59f * a.y + 0.11f * a.z > 0.4f ? IM_COL32(20, 20, 20, 255) : IM_COL32(255, 255, 255, 255);
}

float px(float v) { return std::round(v * c4dui::look().scale()); }

ImFont* loadFonts(const std::string& dir, ImFont** bold, ImFont** mono) {
    ImGuiIO& io = ImGui::GetIO();
    ImFontConfig cfg; cfg.OversampleH = 2; cfg.OversampleV = 2;
    auto load = [&](const char* f) -> ImFont* {
        std::string p = u8str(u8path(dir) / f);
        return std::filesystem::exists(u8path(p)) ? io.Fonts->AddFontFromFileTTF(p.c_str(), 15.f, &cfg) : nullptr;
    };
    ImFont* ui = load("Roboto-Regular.ttf");
    if (!ui) ui = io.Fonts->AddFontDefault();
    *bold = load("Roboto-Bold.ttf"); if (!*bold) *bold = ui;
    *mono = load("Inconsolata-Medium.ttf"); if (!*mono) *mono = ui;
    io.FontDefault = ui;
    return ui;
}

void sectionLabel(const char* text) { c4dui::sectionTitle(text); }

bool accentButton(const char* label, ImVec2 size) {
    ImGui::PushStyleColor(ImGuiCol_Button, c4dui::colv("accent", 0.92f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, c4dui::colv("accent"));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, c4dui::colv("accent", 0.8f));
    ImGui::PushStyleColor(ImGuiCol_Text, v4(kOnAccent));
    bool r = ImGui::Button(label, size);
    ImGui::PopStyleColor(4);
    return r;
}

}
