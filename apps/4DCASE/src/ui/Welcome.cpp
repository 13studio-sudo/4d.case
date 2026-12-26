// 4D CASE — the short illustrated tutorial (File > Tutorial). The start choice is in ui/Suite.cpp.
// Pages live in resources/tutorial/tutorial.json (+ PNG screenshots), so they can be updated without a rebuild.
#include "ui/UI.h"
#include "app/App.h"
#include "core/Log.h"
#include "core/Paths.h"
#include "core/Settings.h"
#include "core/Util.h"
#include "core/Json.h"
#include <glad/glad.h>
#include "stb_image.h"
#include <map>

namespace c4d {
namespace ui {

namespace {
struct Page { std::string title, image, text; std::vector<std::string> tips; };
struct Tex { unsigned id = 0; int w = 0, h = 0; };

std::vector<Page>& pages() {
    static std::vector<Page> p; static bool loaded = false;
    if (loaded) return p;
    loaded = true;
    std::string txt;
    if (readFile(Paths::resources() + "/tutorial/tutorial.json", txt)) {
        try {
            json j = json::parse(txt);
            for (auto& e : j.value("pages", json::array())) {
                Page g; g.title = e.value("title", std::string()); g.image = e.value("image", std::string()); g.text = e.value("text", std::string());
                for (auto& t : e.value("tips", json::array())) g.tips.push_back(t.get<std::string>());
                p.push_back(g);
            }
        } catch (std::exception& ex) { Log::warn("tutorial.json: %s", ex.what()); }
    }
    if (p.empty()) p.push_back({"Welcome to 4D CASE", "", "Sketch on a plane, turn profiles into solids, and change any step later in the history.", {}});
    return p;
}

Tex texture(const std::string& file) {
    static std::map<std::string, Tex> cache;
    auto it = cache.find(file); if (it != cache.end()) return it->second;
    Tex t;
    std::string data;
    if (!file.empty() && readFile(Paths::resources() + "/tutorial/" + file, data)) {
        int n = 0;
        unsigned char* px = stbi_load_from_memory((const unsigned char*)data.data(), (int)data.size(), &t.w, &t.h, &n, 4);
        if (px) {
            glGenTextures(1, &t.id); glBindTexture(GL_TEXTURE_2D, t.id);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, t.w, t.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
            glGenerateMipmap(GL_TEXTURE_2D);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            stbi_image_free(px);
        }
    }
    cache[file] = t;
    return t;
}

bool accentButton(const char* label, ImVec2 size, bool accent) {
    if (accent) { ImGui::PushStyleColor(ImGuiCol_Button, colv("accent", 0.85f)); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colv("accent")); ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1)); }
    bool r = ImGui::Button(label, size);
    if (accent) ImGui::PopStyleColor(3);
    return r;
}

} // namespace

void welcome(App& app) {
    if (!app.showWelcome) return;
    auto& pg = pages();
    int n = (int)pg.size();
    app.welcomePage = std::max(0, std::min(app.welcomePage, n - 1));
    const Page& p = pg[app.welcomePage];
    float sc = S().uiScale;

    // a normal window: drag it by the title bar; collapse and close sit at the top right
    const char* id = "4D CASE###c3dwelcome";
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImVec2 size(std::min(960 * sc, vp->Size.x * 0.94f), std::min(760 * sc, vp->Size.y * 0.94f));
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    static bool focusedOnce = false;
    if (!focusedOnce) { ImGui::SetNextWindowFocus(); focusedOnce = true; }
    bool open = true;
    bool close = false;
    ImGuiStyle& st = ImGui::GetStyle();
    ImGuiDir menuPos = st.WindowMenuButtonPosition;
    st.WindowMenuButtonPosition = ImGuiDir_Right;
    bool vis = ImGui::Begin(id, &open, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoScrollbar);
    st.WindowMenuButtonPosition = menuPos;
    app.welcomeFocused = vis && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    if (vis) {
        float footer = ImGui::GetFrameHeightWithSpacing() + 14 * sc;
        ImGui::BeginChild("##page", ImVec2(0, -footer));
        // header: title + page counter
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.35f);
        ImGui::TextUnformatted(p.title.c_str());
        ImGui::PopFont();
        ImGui::SameLine(); ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - ImGui::CalcTextSize("00 / 00").x);
        ImGui::TextDisabled("%d / %d", app.welcomePage + 1, n);
        if (!p.text.empty()) { ImGui::PushTextWrapPos(0); ImGui::TextUnformatted(p.text.c_str()); ImGui::PopTextWrapPos(); }
        ImGui::Spacing();
        float w = ImGui::GetContentRegionAvail().x;
        // screenshot, scaled to the room left for it
        Tex t = texture(p.image);
        if (t.id && t.w > 0) {
            float tipsH = (float)p.tips.size() * ImGui::GetTextLineHeightWithSpacing() * 1.25f + 8 * sc;
            float maxH = std::max(120.f * sc, ImGui::GetContentRegionAvail().y - tipsH);
            float iw = w, ih = iw * t.h / t.w;
            if (ih > maxH) { ih = maxH; iw = ih * t.w / t.h; }
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (w - iw) / 2);
            ImVec2 a = ImGui::GetCursorScreenPos();
            ImGui::Image((ImTextureID)(intptr_t)t.id, ImVec2(iw, ih));
            ImGui::GetWindowDrawList()->AddRect(a, ImVec2(a.x + iw, a.y + ih), col("border"));
        }
        ImGui::Spacing();
        for (auto& tip : p.tips) {
            ImGui::TextColored(colv("accent"), "-"); ImGui::SameLine();
            ImGui::PushTextWrapPos(0); ImGui::TextUnformatted(tip.c_str()); ImGui::PopTextWrapPos();
        }
        ImGui::EndChild();

        // footer: back / next on the left, the start buttons (or Close) on the right
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 4 * sc));
        float bw = 92 * sc;
        ImGui::BeginDisabled(app.welcomePage == 0);
        if (ImGui::Button("< Back", ImVec2(bw, 0))) app.welcomePage--;
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(app.welcomePage >= n - 1);
        if (ImGui::Button("Next >", ImVec2(bw, 0))) app.welcomePage++;
        ImGui::EndDisabled();
        // page dots
        ImGui::SameLine(0, 14 * sc);
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImVec2 c = ImGui::GetCursorScreenPos(); float r = 3.5f * sc, step = 14 * sc, cy = c.y + ImGui::GetFrameHeight() / 2;
            for (int i = 0; i < n; i++) {
                ImVec2 pc(c.x + r + i * step, cy);
                ImGui::SetCursorScreenPos(ImVec2(pc.x - step / 2, c.y));
                ImGui::PushID(i); if (ImGui::InvisibleButton("##dot", ImVec2(step, ImGui::GetFrameHeight()))) app.welcomePage = i; ImGui::PopID();
                ImGui::SameLine(0, 0);
                if (i == app.welcomePage) dl->AddCircleFilled(pc, r, col("accent")); else dl->AddCircle(pc, r, col("textDim"), 12, 1.2f * sc);
            }
        }
        ImGui::SameLine(); ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - bw);
        if (accentButton("Close", ImVec2(bw, 0), true)) close = true;
        // keys: arrows page, Esc closes the tutorial
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsAnyItemActive()) {
            if (ImGui::IsKeyPressed(ImGuiKey_RightArrow) && app.welcomePage < n - 1) app.welcomePage++;
            if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow) && app.welcomePage > 0) app.welcomePage--;
            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) close = true;
        }
    }
    ImGui::End();
    if (!open || close) { app.showWelcome = false; focusedOnce = false; app.requestRedraw(); }
}

} // namespace ui
} // namespace c4d
