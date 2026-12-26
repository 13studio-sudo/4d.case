// 4D CASE — presentation mode (View > Show clicks and keys): a soft halo follows the cursor, every click leaves
// a ripple, and the keys / mouse gestures in use are shown at the bottom of the viewport. For screen recordings
// and tutorials.
#include "ui/UI.h"
#include "app/App.h"
#include "core/Settings.h"
#include "core/Util.h"
#include "imgui.h"
#include <deque>
#include <string>
#include <cmath>

namespace c4d { namespace ui {

struct Ripple { ImVec2 p; double t; int button; };

void presentOverlay(App& app) {
    if (!S().presentMode) return;
    static std::deque<Ripple> ripples;
    static std::string keys; static double keysT = -10; static bool keysText = false;
    ImGuiIO& io = ImGui::GetIO();
    double now = nowSec();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    float sc = S().uiScale;
    for (int b = 0; b < 3; b++) if (ImGui::IsMouseClicked(b)) ripples.push_back({io.MousePos, now, b});
    while (!ripples.empty() && now - ripples.front().t > 0.6) ripples.pop_front();
    auto show = [&](const std::string& s, bool text) {
        if (text && keysText && now - keysT < 1.2) keys += s; else keys = s;
        keysText = text; keysT = now;
    };
    // keys: chords as "Ctrl + Z", typed characters run together ("250")
    std::string mods = std::string(io.KeyCtrl ? "Ctrl + " : "") + (io.KeyShift ? "Shift + " : "") + (io.KeyAlt ? "Alt + " : "");
    for (ImGuiKey k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; k = (ImGuiKey)(k + 1)) {
        if (k >= ImGuiKey_ReservedForModCtrl || (k >= ImGuiKey_LeftCtrl && k <= ImGuiKey_RightSuper) || (k >= ImGuiKey_MouseLeft && k <= ImGuiKey_MouseWheelY)) continue;
        if (!ImGui::IsKeyPressed(k, false)) continue;
        std::string n = ImGui::GetKeyName(k);
        bool plain = !io.KeyCtrl && !io.KeyAlt && n.size() == 1;
        if (plain) show(io.KeyShift && std::isalpha((unsigned char)n[0]) ? n : (std::isalpha((unsigned char)n[0]) ? std::string(1, (char)std::tolower(n[0])) : n), true);
        else show(mods + (n == "Escape" ? "Esc" : n), false);
    }
    // mouse gestures
    static std::string gesture; static double gestureT = -10;
    if (ImGui::IsMouseDown(2) && ImGui::IsMouseDragging(2, 2)) { gesture = io.KeyShift ? "Shift + Middle drag   orbit" : "Middle drag   pan"; gestureT = now; }
    if (io.MouseWheel != 0 && !ImGui::IsAnyItemHovered()) { gesture = "Wheel   zoom"; gestureT = now; }
    // ripples (left accent, right blue, middle grey)
    for (auto& r : ripples) {
        float a = (float)((now - r.t) / 0.6), rad = (10 + 26 * a) * sc;
        ImU32 c = r.button == 0 ? col("accent", 1 - a) : r.button == 1 ? IM_COL32(90, 160, 255, (int)(255 * (1 - a))) : col("textDim", 1 - a);
        dl->AddCircle(r.p, rad, c, 32, 3 * sc);
    }
    // halo
    if (ImGui::IsMousePosValid()) {
        dl->AddCircleFilled(io.MousePos, 20 * sc, col("accent", 0.16f), 32);
        dl->AddCircle(io.MousePos, 20 * sc, col("accent", 0.55f), 32, 1.5f * sc);
    }
    // key pill, bottom centre of the viewport
    std::string label; double t0 = -10;
    if (now - keysT < 1.8) { label = keys; t0 = keysT; }
    if (now - gestureT < 1.2 && gestureT > t0) { label = gesture; t0 = gestureT; }
    if (!label.empty()) {
        float alpha = (float)std::min(1.0, (1.8 - (now - t0)) / 0.4);
        ImFont* f = ImGui::GetFont(); float fs = ImGui::GetFontSize() * 1.35f;
        ImVec2 ts = f->CalcTextSizeA(fs, 1e9f, 0, label.c_str());
        ImVec2 c(app.vpX + app.vpW / 2, app.vpY + app.vpH - 64 * sc);
        ImVec2 a(c.x - ts.x / 2 - 16 * sc, c.y - ts.y / 2 - 8 * sc), b(c.x + ts.x / 2 + 16 * sc, c.y + ts.y / 2 + 8 * sc);
        dl->AddRectFilled(a, b, col("panel", 0.92f * alpha));
        dl->AddRect(a, b, col("accent", alpha), 0, 0, 1.5f * sc);
        dl->AddText(f, fs, ImVec2(c.x - ts.x / 2, c.y - ts.y / 2), col("text", alpha), label.c_str());
        app.requestRedraw();
    }
    if (!ripples.empty()) app.requestRedraw();
}

} }
