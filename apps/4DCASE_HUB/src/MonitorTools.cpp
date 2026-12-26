// 4D CASE HUB - TOOLS: every tool of the suite as a live view (Windows DWM thumbnail, about 20 % of its window,
// composited by the GPU at no cost to the hub), click to switch to it; launch, install or locate it when it is not running.
#include "gl/glload.h"
#include "MonitorApp.h"
#include "app/Icons.h"
#include "app/Theme.h"
#include "app/Util.h"
#include <imgui.h>
#include <imgui_internal.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dwmapi.h>
#include <commdlg.h>
#include <algorithm>
#include <cctype>
#include <ctime>
#include <map>
#include <stb_image.h>

using util::fmt;

namespace {
struct Thumb { HTHUMBNAIL h = nullptr; bool used = false; };
std::map<std::pair<void*, unsigned>, Thumb> g_thumbs;   // app window and the panel it is shown in (the same app can be in two)

// pictures of the copies in the background (small JPG files the apps write themselves)
struct Pic { GLuint tex = 0; int w = 0, h = 0; int64_t time = -1; bool used = false; };
std::map<uint32_t, Pic> g_pics;
Pic* picture(const BackgroundApp& a) {
    if (a.picture.empty()) return nullptr;
    Pic& p = g_pics[a.pid];
    p.used = true;
    if (p.time != a.pictureTime) {
        std::string d = util::readText(a.picture);
        int w = 0, h = 0, c = 0;
        unsigned char* px = d.empty() ? nullptr : stbi_load_from_memory((const unsigned char*)d.data(), (int)d.size(), &w, &h, &c, 4);
        if (px) {
            if (!p.tex) glGenTextures(1, &p.tex);
            glBindTexture(GL_TEXTURE_2D, p.tex);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
            stbi_image_free(px);
            p.w = w; p.h = h; p.time = a.pictureTime;
        }
    }
    return p.tex ? &p : nullptr;
}
bool g_bgTip = false;   // the large picture of a background copy is open: the live views of TOOLS would cover it
std::string upText(int64_t s) {
    if (s < 60) return "just started";
    if (s < 3600) return fmt("%d min", (int)(s / 60));
    return fmt("%d h %02d min", (int)(s / 3600), (int)(s % 3600 / 60));
}

std::string pickExe(HWND owner, const std::string& title) {
    wchar_t buf[MAX_PATH] = {0};
    OPENFILENAMEW of{};
    of.lStructSize = sizeof(of);
    of.hwndOwner = owner;
    std::wstring t = util::widen("Where is " + title + "? (its .exe)");
    of.lpstrTitle = t.c_str();
    of.lpstrFilter = L"Programs (*.exe)\0*.exe\0";
    of.lpstrFile = buf;
    of.nMaxFile = MAX_PATH;
    of.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&of) ? util::narrow(buf) : std::string();
}
}  // namespace

void MonitorApp::hideThumbnails() {
    for (auto& [w, t] : g_thumbs) {
        if (!t.h) continue;
        DWM_THUMBNAIL_PROPERTIES p{};
        p.dwFlags = DWM_TNP_VISIBLE;
        p.fVisible = FALSE;
        DwmUpdateThumbnailProperties(t.h, &p);
    }
}

void MonitorApp::drawTools() {
    for (auto& [w, t] : g_thumbs) t.used = false;
    auto finish = [&]() {   // thumbnails not drawn this frame are hidden; those of closed windows released
        for (auto it = g_thumbs.begin(); it != g_thumbs.end();) {
            if (!it->second.used && it->second.h) {
                DWM_THUMBNAIL_PROPERTIES p{};
                p.dwFlags = DWM_TNP_VISIBLE;
                p.fVisible = FALSE;
                DwmUpdateThumbnailProperties(it->second.h, &p);
            }
            if (!IsWindow((HWND)it->first.first)) { if (it->second.h) DwmUnregisterThumbnail(it->second.h); it = g_thumbs.erase(it); }
            else ++it;
        }
    };
    const float fs = ImGui::GetFontSize();
    auto ts = tools_;
    // DWM thumbnails are drawn above everything in the window: hide them while a menu, popup or dialog is open
    toolsOverlay_ = g_bgTip || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    g_bgTip = false;
    { std::string tm = tools.lastMessage(); static std::string seen; if (tm != seen) { seen = tm; if (!tm.empty()) toolMsg_ = tm; } }
    if (toolMsg_ != lastToolMsg_) { lastToolMsg_ = toolMsg_; toolMsgAt_ = ImGui::GetTime(); }
    if (!toolMsg_.empty() && ImGui::GetTime() - toolMsgAt_ > 12) toolMsg_.clear();
    static const char* const kTile[3] = {"4D CASE###tool_4dcase", "4D CASE CFD###tool_cfd", "4D CASE RENDERING###tool_render"};
    // TOOLS holds one panel for each app, side by side at first
    bool open = false;
    if (showTools_) {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        open = beginPanel("TOOLS", &showTools_);
        ImGui::PopStyleVar();
        const ImVec2 all = ImGui::GetContentRegionAvail();
        // a message ("Starting 4D CASE RENDERING ...") gets its own line under the apps
        const float msgH = toolMsg_.empty() ? 0.f : ImGui::GetTextLineHeightWithSpacing() + fs * 0.3f;
        toolsModeButton();
        const bool inlineAll = open && allApps_;
        if (inlineAll) drawAllApps(ts.get(), all.x, all.y - msgH);
        beginHost("ToolsDock", open && !allApps_, all.x, all.y - msgH, [&](unsigned id) {
            ImGuiID a = 0, b = 0, c = 0, rest = 0;
            ImGui::DockBuilderSplitNode(id, ImGuiDir_Left, 1.f / 3.f, &a, &rest);
            ImGui::DockBuilderSplitNode(rest, ImGuiDir_Left, 0.5f, &b, &c);
            const ImGuiID n[3] = {a, b, c};
            for (int i = 0; i < 3; ++i) ImGui::DockBuilderDockWindow(kTile[i], n[i]);
        });
        if (open && msgH > 0) {
            ImGui::SetCursorPosX(fs * 0.6f);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kIcon), "%s", toolMsg_.c_str());
        }
        ImGui::End();
    } else ImGui::DockSpace(hostDock("ToolsDock"), ImVec2(0, 0), ImGuiDockNodeFlags_KeepAliveOnly);
    for (size_t i = 0; i < 3; ++i) {
        if (!showTile_[i] || restsWith(kTile[i], "ToolsDock", open && !allApps_)) continue;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(fs * 0.3f, fs * 0.3f));
        const bool draw = beginPanel(kTile[i], &showTile_[i], ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleVar();
        if (!draw || !ts || i >= ts->tools.size()) {
            if (draw) ImGui::TextDisabled("Looking for the 4D CASE tools...");
            ImGui::End();
            continue;
        }
        drawAppBox(&ts->tools[i], boxApp(*ts, i), false);
        ImGui::End();
    }
    finish();
}

// the app a box shows: the one picked in its list, else the one on the screen, else one in the background
const BackgroundApp* MonitorApp::boxApp(const ToolsSnapshot& ts, size_t i) const {
    const BackgroundApp *on = nullptr, *back = nullptr;
    for (auto& a : ts.apps) {
        if (a.id != ts.tools[i].id) continue;
        if (a.pid == pick_[i]) return &a;
        if (a.window && (!on || a.pid == ts.tools[i].pid)) on = &a;
        if (!a.window && !back) back = &a;
    }
    return on ? on : back;
}

// "1-1-1" and "ALL n" at the right end of the header of TOOLS
void MonitorApp::toolsModeButton() {
    modeRect_[0] = modeRect_[2] = 0;
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    ImGuiDockNode* node = w->DockIsActive ? w->DockNode : nullptr;
    if (!node || !node->TabBar || node->VisibleWindow != w || collapsed_.count(node->ID) || !ImGui::DockNodeBeginAmendTabBar(node)) return;   // else: View menu
    const float fs = ImGui::GetFontSize();
    auto ts = tools_;
    const std::string label[2] = {"1-1-1", fmt("ALL %d", ts ? (int)ts->apps.size() : 0)};
    const char* tip[2] = {"Three boxes: 4D CASE, 4D CASE CFD, 4D CASE RENDERING", "Every open app in one line"};
    const ImRect bar = node->TabBar->BarRect;
    ImGuiWindow* host = ImGui::GetCurrentWindow();
    ImDrawList* dl = host->DrawList;
    dl->PushClipRect(bar.Min, bar.Max);
    ImGui::PushFont(theme::fontSmall);
    float x = bar.Max.x - fs * 0.4f;
    modeRect_[1] = bar.Min.y; modeRect_[2] = x; modeRect_[3] = bar.Max.y;
    for (int i = 1; i >= 0; --i) {
        const ImVec2 s = ImGui::CalcTextSize(label[i].c_str());
        const ImRect r(x - s.x - fs * 0.9f, bar.Min.y + 2, x, bar.Max.y - 2);
        x = r.Min.x;
        const ImGuiID id = host->GetID(i ? "##allapps" : "##threeboxes");
        ImGui::KeepAliveID(id);
        bool hov = false, held = false;
        const bool on = allApps_ == (i == 1);
        if (ImGui::ItemAdd(r, id, nullptr, ImGuiItemFlags_NoNav) && ImGui::ButtonBehavior(r, id, &hov, &held)) { allApps_ = i == 1; ImGui::MarkIniSettingsDirty(); }
        dl->AddRectFilled(r.Min, r.Max, on ? theme::kActiveBg : hov ? theme::kHover : theme::kCard);
        dl->AddText(ImVec2(r.Min.x + fs * 0.45f, (r.Min.y + r.Max.y - s.y) * 0.5f), on ? theme::kIcon : theme::kText, label[i].c_str());
        if (hov) ImGui::SetTooltip("%s", tip[i]);
    }
    modeRect_[0] = x;
    ImGui::PopFont();
    dl->PopClipRect();
    ImGui::DockNodeEndAmendTabBar();
}

// every open app side by side; a tool that is not open keeps a box with Launch
void MonitorApp::drawAllApps(const ToolsSnapshot* ts, float w, float h) {
    if (!ts) { ImGui::TextDisabled("Looking for the 4D CASE tools..."); return; }
    std::vector<std::pair<const ToolInfo*, const BackgroundApp*>> v;
    for (auto& t : ts->tools) {
        const size_t n = v.size();
        for (int on = 1; on >= 0; --on) for (auto& a : ts->apps) if (a.id == t.id && a.window == (on == 1)) v.push_back({&t, &a});
        if (v.size() == n) v.push_back({&t, nullptr});
    }
    for (auto& a : ts->apps) if (a.id.empty()) v.push_back({nullptr, &a});
    const float fs = ImGui::GetFontSize(), gap = fs * 0.25f, minW = fs * 17;
    const bool scroll = (w - gap * (v.size() + 1)) / v.size() < minW;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild("##allapps", ImVec2(w, h), 0, scroll ? ImGuiWindowFlags_HorizontalScrollbar : ImGuiWindowFlags_NoScrollbar);
    const float bw = std::max(minW, std::floor((w - gap * (v.size() + 1)) / v.size())), bh = ImGui::GetContentRegionAvail().y - gap * 2;
    const ImVec2 o = ImGui::GetCursorPos();
    for (size_t i = 0; i < v.size(); ++i) {
        ImGui::SetCursorPos(ImVec2(o.x + gap + i * (bw + gap), o.y + gap));
        ImGui::PushID(v[i].second ? (int)v[i].second->pid : -(int)i - 1);
        ImGui::BeginChild("##box", ImVec2(bw, bh), 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        drawAppBox(v[i].first, v[i].second, true);
        ImGui::EndChild();
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + h));
}

// one box: t = the tool (null: an app the HUB does not know), a = the open app it shows (null: none is open)
void MonitorApp::drawAppBox(const ToolInfo* tp, const BackgroundApp* app, bool named) {
    static const ToolInfo unknown;
    const float fs = ImGui::GetFontSize();
    const ImVec2 mp = ImGui::GetIO().MousePos;
    const bool overlay = toolsOverlay_;
    // client -> window offset for DWM coordinates (destination rectangles are relative to the window, not the client area)
    POINT co{0, 0};
    ClientToScreen((HWND)hwnd_, &co);
    RECT wr;
    GetWindowRect((HWND)hwnd_, &wr);
    const int offX = co.x - wr.left, offY = co.y - wr.top;
    ToolInfo t = tp ? *tp : unknown;
    const bool toolOpen = t.running;   // a copy the person can switch to
    if (app) {
        t.title = app->title; t.version = app->version; t.hwnd = app->hwnd; t.running = true;
        if (!app->ports.empty()) t.port = app->ports[0];
        t.apiUp = !app->ports.empty();
    } else t.running = false;
    const bool back = app && !app->window;
    ImGui::PushID(t.id.c_str());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos(), clipMin = dl->GetClipRectMin(), clipMax = dl->GetClipRectMax();
    const float tileW = std::max(fs * 4, ImGui::GetContentRegionAvail().x), H = ImGui::GetContentRegionAvail().y;
    const float headH = fs * 1.7f, footH = fs * 2.3f, thumbH = std::max(fs * 3, H - headH - footH);
    float x0 = o.x, y0 = o.y;
    ImVec2 a(x0, y0), b(x0 + tileW, y0 + headH + thumbH + footH);
    bool hov = ImRect(a, b).Contains(mp) && ImGui::IsWindowHovered();
    dl->AddRectFilled(a, b, theme::kCard);
    if (hov) dl->AddRect(a, b, theme::kAccent, 0, 0, 1.5f);
    // header: status dot, name, version, API port
    ImU32 dot = t.running ? theme::kGood : t.launcher.empty() ? theme::kBad : theme::kTextDim;
    dl->AddCircleFilled(ImVec2(x0 + fs * 0.7f, y0 + headH * 0.5f), fs * 0.26f, dot);
    float tx = x0 + fs * 1.3f;   // the name is on the tab
    ImGui::PushFont(theme::fontSmall);
    std::string api = t.port ? fmt("API %d", t.port) : "";
    const float apiW = api.empty() ? 0.f : ImGui::CalcTextSize(api.c_str()).x + fs * 1.6f, headY = y0 + (headH - fs * 0.85f) * 0.5f;
    auto what = [](const BackgroundApp& x) { return x.version + "  " + x.project + (x.document.empty() ? "" : "  ·  " + x.document); };
    dl->PushClipRect(ImVec2(x0, y0), ImVec2(x0 + tileW - apiW - fs * 0.4f, y0 + headH), true);
    if (named) {   // the name is not on a tab
        ImGui::PopFont();
        ImGui::PushFont(theme::fontBold);
        dl->AddText(ImVec2(tx, y0 + (headH - ImGui::GetFontSize()) * 0.5f), theme::kStrong, t.title.c_str());
        tx += ImGui::CalcTextSize(t.title.c_str()).x + fs * 0.6f;
        ImGui::PopFont();
        ImGui::PushFont(theme::fontSmall);
    }
    if (named || !app) dl->AddText(ImVec2(tx, headY), theme::kTextDim, t.version.c_str());
    dl->PopClipRect();
    if (!named && app && tp && tools_) {   // the open copies of this tool: pick the one to show
        int n = 0;
        for (auto& x : tools_->apps) n += x.id == t.id;
        const size_t slot = t.id == "4dcase" ? 0 : t.id == "cfd" ? 1 : 2;
        ImGui::SetCursorScreenPos(ImVec2(tx, y0 + fs * 0.12f));
        ImGui::SetNextItemWidth(std::max(fs * 3, std::min(fs * 26, tileW - (tx - x0) - apiW - fs * 0.6f)));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(fs * 0.4f, fs * 0.2f));
        if (ImGui::BeginCombo("##which", (n > 1 ? fmt("(%d)  ", n) + what(*app) : what(*app)).c_str(), ImGuiComboFlags_HeightLarge)) {
            for (int on = 1; on >= 0; --on)
                for (auto& x : tools_->apps) {
                    if (x.id != t.id || x.window != (on == 1)) continue;
                    if (ImGui::Selectable((what(x) + (x.window ? "" : "   (in the background)") + "##" + std::to_string(x.pid)).c_str(), x.pid == app->pid)) pick_[slot] = x.pid;
                }
            ImGui::EndCombo();
        }
        ImGui::PopStyleVar();
    }
    if (!api.empty()) {
        ImVec2 as = ImGui::CalcTextSize(api.c_str());
        float ax = x0 + tileW - as.x - fs * 1.4f;
        dl->AddText(ImVec2(ax, y0 + (headH - as.y) * 0.5f), t.apiUp ? theme::kGood : theme::kTextDim, api.c_str());
        dl->AddCircleFilled(ImVec2(x0 + tileW - fs * 0.8f, y0 + headH * 0.5f), fs * 0.2f, t.apiUp ? theme::kGood : theme::kGrey);
    }
    ImGui::PopFont();
    // the live view
    ImVec2 ta(x0 + fs * 0.4f, y0 + headH), tb(x0 + tileW - fs * 0.4f, y0 + headH + thumbH);
    dl->AddRectFilled(ta, tb, theme::kView);
    bool live = app && !back && t.hwnd && !IsIconic((HWND)t.hwnd) && !overlay && !headless;
    if (live && coveredByPanel(ta.x, ta.y, tb.x, tb.y)) live = false;
    if (loading_ && ImRect(ta, tb).Overlaps(ImRect(loadRect_[0], loadRect_[1], loadRect_[2], loadRect_[3]))) live = false;   // never over the loading window
    if (live) {
        Thumb& th = g_thumbs[{t.hwnd, ImGui::GetCurrentWindow()->ID}];
        if (!th.h && FAILED(DwmRegisterThumbnail((HWND)hwnd_, (HWND)t.hwnd, &th.h))) th.h = nullptr;
        if (th.h) {
            SIZE src{16, 9};
            DwmQueryThumbnailSourceSize(th.h, &src);
            float aw = tb.x - ta.x, ah = tb.y - ta.y;
            float s = std::min(aw / std::max(1L, src.cx), ah / std::max(1L, src.cy));
            float w = src.cx * s, h = src.cy * s;
            float rx = ta.x + (aw - w) * 0.5f, ry = ta.y + (ah - h) * 0.5f;
            // clip to the panel
            float cx0 = std::max(rx, clipMin.x), cy0 = std::max(ry, clipMin.y), cx1 = std::min(rx + w, clipMax.x), cy1 = std::min(ry + h, clipMax.y);
            DWM_THUMBNAIL_PROPERTIES p{};
            p.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY | DWM_TNP_SOURCECLIENTAREAONLY;
            p.fSourceClientAreaOnly = FALSE;
            p.opacity = 255;
            p.fVisible = cx1 > cx0 + 4 && cy1 > cy0 + 4;
            p.rcDestination = {(LONG)cx0 + offX, (LONG)cy0 + offY, (LONG)cx1 + offX, (LONG)cy1 + offY};
            if (p.fVisible && (cx0 != rx || cy0 != ry || cx1 != rx + w || cy1 != ry + h)) {   // partly hidden: show the matching part of the source
                p.dwFlags |= DWM_TNP_RECTSOURCE;
                p.rcSource = {(LONG)((cx0 - rx) / s), (LONG)((cy0 - ry) / s), (LONG)((cx1 - rx) / s), (LONG)((cy1 - ry) / s)};
            }
            DwmUpdateThumbnailProperties(th.h, &p);
            th.used = true;
            float pct = 100.f * s;
            ImGui::PushFont(theme::fontSmall);
            std::string sc = fmt("%.0f %%", pct);
            dl->AddText(ImVec2(tb.x - ImGui::CalcTextSize(sc.c_str()).x - fs * 0.2f, tb.y + fs * 0.1f), theme::kTextDim, sc.c_str());
            ImGui::PopFont();
        }
    } else if (Pic* pic = back ? picture(*app) : nullptr) {   // the picture an app in the background saves by itself
        const float s = std::min((tb.x - ta.x) / pic->w, (tb.y - ta.y) / pic->h), w = pic->w * s, h = pic->h * s;
        const ImVec2 p((ta.x + tb.x - w) * 0.5f, (ta.y + tb.y - h) * 0.5f);
        dl->AddImage((ImTextureID)(intptr_t)pic->tex, p, ImVec2(p.x + w, p.y + h));
    } else {
        Icon ic = t.id == "cfd" ? Icon::Wind : t.id == "render" || t.id == "rendering" ? Icon::Camera : Icon::Cube;
        float isz = std::min(thumbH * 0.4f, fs * 4.f);
        drawIcon(dl, ic, ImVec2((ta.x + tb.x - isz) * 0.5f, ta.y + (thumbH - isz) * 0.4f), isz, t.running ? theme::kIcon : theme::kOff, theme::kTextDim);
        const char* why = back ? "in the background" : overlay && t.running ? "" : t.running ? (t.hwnd && IsIconic((HWND)t.hwnd) ? "minimized: click to restore" : "running")
                        : t.launcher.empty() ? (t.zip.empty() ? "not found" : "not installed (zip found)") : "not running";
        ImVec2 ws = ImGui::CalcTextSize(why);
        dl->AddText(ImVec2((ta.x + tb.x - ws.x) * 0.5f, ta.y + (thumbH - isz) * 0.4f + isz + fs * 0.4f), theme::kTextDim, why);
    }
    // click the view: switch to the tool (or start it)
    ImGui::SetCursorScreenPos(ta);
    if (ImGui::InvisibleButton("##view", ImVec2(std::max(1.f, tb.x - ta.x), std::max(1.f, tb.y - ta.y)))) {
        if (back) { selectedApp_ = app->pid; showDetails_ = true; }   // no window to switch to: its facts in DETAILS
        else if (t.running && t.hwnd) Tools::activate(t.hwnd);
        else if (!t.launcher.empty()) tools.launch(t, toolMsg_);
    }
    // footer: role and buttons
    ImGui::SetCursorScreenPos(ImVec2(x0 + fs * 0.4f, y0 + headH + thumbH + fs * 0.35f));
    if (back && (toolOpen || t.launcher.empty())) {
        ImGui::BeginDisabled();
        ImGui::Button("Switch to", ImVec2(fs * 5.5f, 0));
        ImGui::EndDisabled();
    } else if (t.running && !back) { if (ImGui::Button("Switch to", ImVec2(fs * 5.5f, 0)) && t.hwnd) Tools::activate(t.hwnd); }
    else if (!t.launcher.empty()) { if (ImGui::Button("Launch", ImVec2(fs * 5.5f, 0))) tools.launch(t, toolMsg_); }
    else if (!t.zip.empty()) { if (ImGui::Button("Install", ImVec2(fs * 5.5f, 0))) tools.install(t, toolMsg_); }
    else ImGui::Dummy(ImVec2(fs * 5.5f, ImGui::GetFrameHeight()));
    ImGui::SameLine();
    if (ImGui::Button("...", ImVec2(fs * 1.8f, 0))) ImGui::OpenPopup("toolmenu");
    if (ImGui::BeginPopup("toolmenu")) {
        if (app) { appMenu(*app); if (tp) ImGui::Separator(); }
        if (tp) {
        ImGui::TextDisabled("%s", t.launcher.empty() ? "not found" : t.launcher.c_str());
        if (ImGui::MenuItem("Locate the exe...")) { std::string e = pickExe((HWND)hwnd_, t.title); if (!e.empty()) tools.setLauncher(t.id, e); }
        if (!app && ImGui::MenuItem("Open its folder", nullptr, false, !t.launcher.empty())) openPath(util::parent(t.launcher));
        if (!t.zip.empty() && ImGui::MenuItem("Install from the zip")) tools.install(t, toolMsg_);
        if (ImGui::MenuItem("Search the PC again")) tools.refreshNow();
        }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    ImGui::PushFont(theme::fontSmall);
    float rw = x0 + tileW - fs * 0.4f - ImGui::GetCursorScreenPos().x;
    ImVec2 rp = ImGui::GetCursorScreenPos();
    dl->PushClipRect(rp, ImVec2(rp.x + std::max(0.f, rw), rp.y + fs * 2), true);
    dl->AddText(ImVec2(rp.x, rp.y + fs * 0.2f), theme::kTextDim, (named && app ? app->project + (app->document.empty() ? "" : "  ·  " + app->document) : back ? std::string("works in the background, no window") : t.role).c_str());
    dl->PopClipRect();
    ImGui::PopFont();
    ImGui::PopID();
}

// ---------------------------------------------------------------- the apps in the list of RUNS
const BackgroundApp* MonitorApp::selectedAppInfo() const {
    if (selectedApp_ && tools_) for (auto& a : tools_->apps) if (a.pid == selectedApp_) return &a;
    return nullptr;
}
static std::string appFacts(const BackgroundApp& a) {
    std::string s = fmt("%.1f GB,  CPU %.0f %%,  %s", a.memGB, a.cpuPct, upText((int64_t)time(nullptr) - a.started).c_str());
    for (size_t i = 0; i < a.ports.size(); ++i) s += (i ? ", " : ",  API port ") + std::to_string(a.ports[i]);
    return s + fmt(",  process %u", a.pid);
}
void MonitorApp::appTip(const BackgroundApp& a) {
    if (!ImGui::BeginTooltip()) return;
    g_bgTip = true;
    const float fs = ImGui::GetFontSize();
    Pic* pic = picture(a);
    if (pic) ImGui::Image((ImTextureID)(intptr_t)pic->tex, ImVec2(fs * 38, fs * 38 * pic->h / pic->w));
    ImGui::TextUnformatted((a.title + " " + a.version + ":  " + a.project + (a.document.empty() ? "" : ", " + a.document)).c_str());
    ImGui::TextDisabled("%s", appFacts(a).c_str());
    ImGui::TextDisabled("%s", a.exe.c_str());
    ImGui::EndTooltip();
}
void MonitorApp::appMenu(const BackgroundApp& a) {
    if (ImGui::MenuItem("Switch to", "double-click", false, a.window)) Tools::activate(a.hwnd);
    if (ImGui::MenuItem("Open its folder")) openPath(util::parent(a.exe));
    ImGui::Separator();
    if (ImGui::MenuItem("Close ...")) { closeApp_ = a.pid; closeAsk_ = true; }
}
void MonitorApp::drawAppDetails(const BackgroundApp& a) {
    const float fs = ImGui::GetFontSize();
    ImGui::PushFont(theme::fontBig);
    ImGui::TextWrapped("%s", a.project.c_str());
    ImGui::PopFont();
    ImGui::TextDisabled("%s %s,  %s", a.title.c_str(), a.version.c_str(), a.window ? "on the screen" : "in the background");
    ImGui::Spacing();
    ImGui::BeginDisabled(!a.window);
    if (ImGui::Button("Switch to", ImVec2(fs * 6, 0))) Tools::activate(a.hwnd);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Open folder", ImVec2(fs * 7, 0))) openPath(util::parent(a.exe));
    ImGui::SameLine();
    if (ImGui::Button("Close ...", ImVec2(fs * 5, 0))) { closeApp_ = a.pid; closeAsk_ = true; }
    ImGui::Spacing();
    if (Pic* pic = picture(a)) {
        const float w = ImGui::GetContentRegionAvail().x;
        ImGui::Image((ImTextureID)(intptr_t)pic->tex, ImVec2(w, w * pic->h / pic->w));
        const int64_t old = (int64_t)time(nullptr) - a.pictureTime;
        ImGui::TextDisabled("Picture from %s", old < 60 ? "just now" : (upText(old) + " ago").c_str());
    }
    if (!a.document.empty()) ImGui::TextWrapped("Open: %s", a.document.c_str());
    ImGui::TextWrapped("%s", appFacts(a).c_str());
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
    ImGui::TextWrapped("%s", a.exe.c_str());
    ImGui::PopStyleColor();
}
void MonitorApp::drawCloseConfirm() {
    if (closeAsk_) { ImGui::OpenPopup("Close this app?"); closeAsk_ = false; }
    const float fs = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("Close this app?", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) return;
    const BackgroundApp* a = nullptr;
    if (tools_) for (auto& x : tools_->apps) if (x.pid == closeApp_) a = &x;
    if (!a) {
        ImGui::TextDisabled("This app is closed.");
        if (ImGui::Button("OK", ImVec2(fs * 5, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    ImGui::PushTextWrapPos(fs * 32);
    ImGui::PushFont(theme::fontBold);
    ImGui::Text("%s %s:  %s", a->title.c_str(), a->version.c_str(), a->project.c_str());
    ImGui::PopFont();
    if (!a->document.empty()) ImGui::TextDisabled("%s", a->document.c_str());
    ImGui::TextWrapped("Close asks the app to close, like the X of its window. End now stops it at once.");
    if (!a->document.empty() && a->document.back() == '*') ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kWarn), "It has changes that are not saved. They can be lost.");
    if (!a->window) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kWarn), "It works in the background, probably for a Claude thread. That work stops.");
    ImGui::PopTextWrapPos();
    ImGui::Separator();
    int act = 0;
    if (ImGui::Button("Close", ImVec2(fs * 6, 0))) act = 1;
    ImGui::SameLine();
    if (ImGui::Button("End now", ImVec2(fs * 6, 0))) act = 2;
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(fs * 6, 0))) ImGui::CloseCurrentPopup();
    if (act) {
        const char* only = getenv("C4D_HUB_TEST_CLOSE");   // off-screen tests may close only this one process
        if (!headless || (only && atoi(only) == (int)a->pid)) Tools::closeApp(*a, act == 2, toolMsg_);
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}
void MonitorApp::freePictures() {
    for (auto it = g_pics.begin(); it != g_pics.end();) { if (!it->second.used) { if (it->second.tex) glDeleteTextures(1, &it->second.tex); it = g_pics.erase(it); } else { it->second.used = false; ++it; } }
}
