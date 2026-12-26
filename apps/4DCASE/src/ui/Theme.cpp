#include <algorithm>
#include "ui/UI.h"
#include "core/Settings.h"

namespace c4d {
namespace ui {

ImVec4 colv(const char* key, float a) { Col c = S().pal().get(key); return ImVec4(c.r, c.g, c.b, c.a * a); }
ImU32 col(const char* key, float a) { return ImGui::GetColorU32(colv(key, a)); }

static ImVec4 mixv(ImVec4 a, ImVec4 b, float t) { return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t); }

void applyStyle() {
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle();
    // sharp edges everywhere
    st.WindowRounding = st.ChildRounding = st.FrameRounding = st.PopupRounding = st.ScrollbarRounding = 0;
    st.GrabRounding = st.TabRounding = 0;
    st.WindowBorderSize = 1; st.FrameBorderSize = 0; st.PopupBorderSize = 1; st.TabBorderSize = 0;
    st.WindowPadding = ImVec2(8, 7); st.FramePadding = ImVec2(6, 4); st.ItemSpacing = ImVec2(6, 5);
    st.ItemInnerSpacing = ImVec2(5, 4); st.ScrollbarSize = 11; st.GrabMinSize = 9; st.IndentSpacing = 14;
    st.WindowTitleAlign = ImVec2(0.0f, 0.5f);
    st.DockingSeparatorSize = 3;
    st.ScaleAllSizes(S().uiScale);
    st.FontSizeBase = S().fontSize;
    st.FontScaleMain = S().uiScale;

    ImVec4 bg = colv("bg"), panel = colv("panel"), p2 = colv("panel2"), border = colv("border"), text = colv("text"), dim = colv("textDim");
    ImVec4 btn = colv("button"), hov = colv("buttonHover"), inp = colv("input"), acc = colv("accent");
    // fields, check boxes and radio buttons get a thin outline so empty ones stay visible on the panel colour
    st.FrameBorderSize = 1.0f;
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
    c[ImGuiCol_PlotHistogram] = acc;
}

std::vector<Material>& materials() {
    static std::vector<Material> m = {
        {"Steel", 7.85, 0.66f, 0.68f, 0.71f}, {"Stainless Steel", 8.00, 0.75f, 0.76f, 0.78f}, {"Aluminum 6061", 2.70, 0.80f, 0.82f, 0.85f},
        {"Titanium", 4.43, 0.62f, 0.62f, 0.60f}, {"Copper", 8.96, 0.85f, 0.50f, 0.32f}, {"Brass", 8.50, 0.85f, 0.72f, 0.35f},
        {"ABS", 1.04, 0.92f, 0.92f, 0.90f}, {"PLA", 1.24, 0.95f, 0.95f, 0.95f}, {"Nylon PA12", 1.01, 0.88f, 0.88f, 0.84f},
        {"Polycarbonate", 1.20, 0.75f, 0.85f, 0.95f}, {"Carbon Fiber", 1.60, 0.18f, 0.18f, 0.20f}, {"Oak", 0.75, 0.72f, 0.55f, 0.36f},
        {"Glass", 2.50, 0.70f, 0.85f, 0.88f}, {"Rubber", 1.10, 0.15f, 0.15f, 0.15f}, {"Concrete", 2.40, 0.62f, 0.62f, 0.60f},
    };
    return m;
}
const Material* findMaterial(const std::string& n) { for (auto& m : materials()) if (m.name == n) return &m; return nullptr; }

// ---------------------------------------------------------------- typed sliders
// A double-click focuses the slider through the keyboard-focus API on the next frame, which ImGui
// turns into its text-input mode (same as Ctrl+click). Values typed outside lo..hi are clamped.
static ImGuiID s_typeInto = 0;
template <class F> static bool typedSlider(const char* label, F draw) {
    ImGuiID id = ImGui::GetID(label);
    if (s_typeInto == id) { ImGui::SetKeyboardFocusHere(); s_typeInto = 0; }
    bool ch = draw();
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) s_typeInto = id;
    return ch;
}
bool sliderFloat(const char* label, float* v, float lo, float hi, const char* fmt) {
    bool ch = typedSlider(label, [&] { return ImGui::SliderFloat(label, v, lo, hi, fmt, ImGuiSliderFlags_AlwaysClamp); });
    return ch;
}
bool sliderInt(const char* label, int* v, int lo, int hi, const char* fmt) {
    return typedSlider(label, [&] { return ImGui::SliderInt(label, v, lo, hi, fmt, ImGuiSliderFlags_AlwaysClamp); });
}

} // namespace ui
} // namespace c4d
