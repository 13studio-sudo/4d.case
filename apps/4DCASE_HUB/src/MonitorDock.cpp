// 4D CASE HUB - the panels: every one can be dragged to move, resized, snapped beside another panel, combined as tabs,
// floated, collapsed to its header (or to a narrow strip), hidden and shown again. TOOLS and RUNS hold panels of their own,
// so their columns behave in the same way. All of it is kept in the layout file.
#include "MonitorApp.h"
#include "app/Theme.h"
#include "app/Util.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>

static MonitorApp* g_dockApp = nullptr;

std::vector<MonitorApp::Panel>& MonitorApp::panels() {
    if (panels_.empty())
        panels_ = {{"TOOLS", "TOOLS", &showTools_, 0},
                   {"4D CASE", "4D CASE###tool_4dcase", &showTile_[0], 1},
                   {"4D CASE CFD", "4D CASE CFD###tool_cfd", &showTile_[1], 1},
                   {"4D CASE RENDERING", "4D CASE RENDERING###tool_render", &showTile_[2], 1},
                   {"RUNS", "RUNS", &showRuns_, 0},
                   {"CASE LIBRARY", "CASE LIBRARY", &showLibrary_, 0},
                   {"RUN PROCESS", "RUN PROCESS", &showRunProc_, 0},
                   {"STORAGE", "STORAGE", &showStorage_, 0},
                   {"PLANNED QUEUE", "PLANNED QUEUE", &showPlan_, 0},
                   {"PROGRESS", "PROGRESS", &showProgress_, 0},
                   {"SOLVER LOG", "SOLVER LOG", &showLog_, 0},
                   {"DETAILS", "DETAILS", &showDetails_, 0},
                   {"MCP", "MCP", &showMcp_, 0}};
    return panels_;
}

// ---------------------------------------------------------------- what is kept in the layout file
static void* readOpen(ImGuiContext*, ImGuiSettingsHandler*, const char*) { return g_dockApp; }
static void readLine(ImGuiContext*, ImGuiSettingsHandler*, void*, const char* line) { if (g_dockApp) g_dockApp->readPanelLine(line); }
static void writeAll(ImGuiContext*, ImGuiSettingsHandler* h, ImGuiTextBuffer* b) { if (g_dockApp) g_dockApp->writePanels(h->TypeName, b); }

void MonitorApp::readPanelLine(const char* line) {
    unsigned id = 0;
    float v = 0;
    char name[80];
    if (sscanf(line, "Hidden=%79[^\r\n]", name) == 1) { for (auto& p : panels()) if (std::string(p.label) == name) *p.show = false; }
    else if (sscanf(line, "Collapsed=0x%X", &id) == 1) collapsed_.insert(id);
    else if (sscanf(line, "Built=0x%X", &id) == 1) built_.insert(id);
    else if (sscanf(line, "Size=0x%X,%f", &id, &v) == 2) sizeBefore_[id] = v;
    else if (sscanf(line, "CaseSummary=%f", &v) == 1) summaryLines_ = v;
    else if (sscanf(line, "AllApps=%u", &id) == 1) allApps_ = id != 0;
}
void MonitorApp::writePanels(const char* type, ImGuiTextBuffer* b) {
    b->appendf("[%s][Panels]\n", type);
    for (auto& p : panels()) if (!*p.show) b->appendf("Hidden=%s\n", p.label);
    for (unsigned id : collapsed_) b->appendf("Collapsed=0x%08X\n", id);
    for (unsigned id : built_) b->appendf("Built=0x%08X\n", id);
    for (auto& [id, v] : sizeBefore_) b->appendf("Size=0x%08X,%.0f\n", id, v);
    if (allApps_) b->appendf("AllApps=1\n");
    b->appendf("CaseSummary=%.1f\n\n", summaryLines_);
}

// ---------------------------------------------------------------- the menu behind the arrow on the left of every panel
static void panelMenu(ImGuiContext* ctx, ImGuiDockNode* node, ImGuiTabBar* bar) {
    for (int n = 0; n < bar->Tabs.Size; ++n) {   // the panels combined here
        ImGuiTabItem* tab = &bar->Tabs[n];
        if (tab->Flags & ImGuiTabItemFlags_Button) continue;
        if (ImGui::MenuItem(ImGui::TabBarGetTabName(bar, tab), nullptr, tab->ID == bar->SelectedTabId)) ImGui::TabBarQueueFocus(bar, tab);
    }
    ImGui::Separator();
    if (g_dockApp) g_dockApp->panelMenuItems(ctx, node);
}
void MonitorApp::panelMenuItems(ImGuiContext* ctx, ImGuiDockNode* node) {
    const bool col = collapsed_.count(node->ID) > 0;
    if (ImGui::MenuItem(col ? "Expand" : "Collapse", "double-click", false, col || canCollapse(node))) toggleCollapse(node);
    ImGuiWindow* w = node->VisibleWindow;
    if (ImGui::MenuItem("Float", nullptr, false, w != nullptr)) { collapsed_.erase(node->ID); ImGui::DockContextQueueUndockWindow(ctx, w); }
    if (ImGui::MenuItem("Hide", nullptr, false, w != nullptr))
        for (auto& p : panels()) if (ImHashStr(p.window) == w->ID) *p.show = false;
}

void MonitorApp::initPanels() {
    g_dockApp = this;
    ImGuiSettingsHandler h;
    h.TypeName = "HubPanels";
    h.TypeHash = ImHashStr("HubPanels");
    h.ReadOpenFn = readOpen;
    h.ReadLineFn = readLine;
    h.WriteAllFn = writeAll;
    ImGui::AddSettingsHandler(&h);
    ImGui::GetCurrentContext()->DockNodeWindowMenuHandler = panelMenu;
}

// ---------------------------------------------------------------- collapse
bool MonitorApp::canCollapse(ImGuiDockNode* node) const {   // there must be a neighbour that takes the space
    for (; node && node->ParentNode; node = node->ParentNode) {
        ImGuiDockNode* p = node->ParentNode;
        ImGuiDockNode* other = p->ChildNodes[0] == node ? p->ChildNodes[1] : p->ChildNodes[0];
        if (other && other->IsVisible) return true;
    }
    return false;
}
void MonitorApp::toggleCollapse(ImGuiDockNode* node) {
    if (collapsed_.count(node->ID)) collapsed_.erase(node->ID);
    else if (canCollapse(node)) collapsed_.insert(node->ID);
    ImGui::MarkIniSettingsDirty();
}
// the size a part of the layout has along the axis when everything in it is collapsed, otherwise 0
float MonitorApp::collapsedSize(ImGuiDockNode* n, int axis) const {
    if (!n) return 0;
    if (n->IsLeafNode()) return collapsed_.count(n->ID) ? (axis == ImGuiAxis_Y ? ImGui::GetFrameHeight() : std::round(ImGui::GetFontSize() * 2.2f)) : 0;
    ImGuiDockNode *a = n->ChildNodes[0], *b = n->ChildNodes[1];
    if (!a->IsVisible) return collapsedSize(b, axis);
    if (!b->IsVisible) return collapsedSize(a, axis);
    if (n->SplitAxis != axis) return 0;
    const float x = collapsedSize(a, axis), y = collapsedSize(b, axis);
    return x > 0 && y > 0 ? x + y + ImGui::GetStyle().DockingSeparatorSize : 0;
}
void MonitorApp::applyCollapse(ImGuiDockNode* n) {
    if (!n) return;
    if (n->IsLeafNode()) {   // a place whose last panel was moved away or hidden gives its space to the neighbours, also the "central" one
        if (n->ParentNode && n->IsCentralNode()) n->SetLocalFlags(n->LocalFlags & ~ImGuiDockNodeFlags_CentralNode);
        return;
    }
    ImGuiDockNode* c[2] = {n->ChildNodes[0], n->ChildNodes[1]};
    if (c[0]->IsVisible && c[1]->IsVisible) {
        const int ax = n->SplitAxis;
        const float want[2] = {collapsedSize(c[0], ax), collapsedSize(c[1], ax)};
        bool locked = false;
        for (int i = 0; i < 2; ++i) {
            const unsigned id = c[i]->ID;
            auto it = sizeBefore_.find(id);
            float to = 0;
            if (want[i] > 0) {
                if (it == sizeBefore_.end()) { sizeBefore_[id] = c[i]->Size[ax]; ImGui::MarkIniSettingsDirty(); }
                to = want[i];
            } else if (it != sizeBefore_.end()) {   // expanded again: the size it had
                to = it->second;
                sizeBefore_.erase(it);
                ImGui::MarkIniSettingsDirty();
            }
            if (to > 0 && !locked) { c[i]->Size[ax] = c[i]->SizeRef[ax] = to; c[i]->WantLockSizeOnce = true; c[1 - i]->WantLockSizeOnce = false; locked = true; }
        }
    }
    applyCollapse(c[0]);
    applyCollapse(c[1]);
}
void MonitorApp::expandAll() { collapsed_.clear(); ImGui::MarkIniSettingsDirty(); }

// ---------------------------------------------------------------- one panel
static void chevron(ImDrawList* dl, ImVec2 c, float r, ImGuiDir d, ImU32 col) {
    ImVec2 p[3];
    if (d == ImGuiDir_Up) { p[0] = {c.x - r, c.y + r * 0.5f}; p[1] = {c.x, c.y - r * 0.5f}; p[2] = {c.x + r, c.y + r * 0.5f}; }
    else if (d == ImGuiDir_Down) { p[0] = {c.x - r, c.y - r * 0.5f}; p[1] = {c.x, c.y + r * 0.5f}; p[2] = {c.x + r, c.y - r * 0.5f}; }
    else { p[0] = {c.x - r * 0.5f, c.y - r}; p[1] = {c.x + r * 0.5f, c.y}; p[2] = {c.x - r * 0.5f, c.y + r}; }
    dl->AddPolyline(p, 3, col, 0, std::max(1.5f, r * 0.3f));
}

// false: nothing to draw (behind another tab, or collapsed); ImGui::End() is needed in any case
bool MonitorApp::beginPanel(const char* name, bool* show, int flags) {
    const bool open = ImGui::Begin(name, show, flags);
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    ImGuiDockNode* node = w->DockIsActive ? w->DockNode : nullptr;
    if (!node) {   // floating: never under the title bar and the toolbar, where it could not be grabbed any more
        if (ImGui::GetCurrentContext()->MovingWindow == nullptr && w->Pos.y < panelTop_) ImGui::SetWindowPos(ImVec2(w->Pos.x, panelTop_));
        return open;
    }
    if (node->VisibleWindow != w) return false;
    const bool col = collapsed_.count(node->ID) > 0;
    ImGuiDockNode* split = node->ParentNode;
    while (split && !(split->ChildNodes[0]->IsVisible && split->ChildNodes[1]->IsVisible)) split = split->ParentNode;
    const bool sideways = split && split->SplitAxis == ImGuiAxis_X;
    const float fs = ImGui::GetFontSize();
    // the arrow at the right end of the header; a double-click on the header does the same
    if (node->TabBar && node->HostWindow && (col || canCollapse(node))) {
        const ImRect bar = node->TabBar->BarRect;
        if (!(col && sideways) && ImGui::DockNodeBeginAmendTabBar(node)) {
            if (ImGui::TabItemButton("   ##collapse", ImGuiTabItemFlags_Trailing | ImGuiTabItemFlags_NoTooltip)) toggleCollapse(node);
            const ImRect r(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            chevron(ImGui::GetWindowDrawList(), r.GetCenter(), fs * 0.26f, col ? ImGuiDir_Down : sideways ? ImGuiDir_Right : ImGuiDir_Up, ImGui::IsItemHovered() ? theme::kIcon : theme::kTextDim);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", col ? "Expand" : "Collapse");
            ImGui::DockNodeEndAmendTabBar();
        }
        ImGuiContext& g = *ImGui::GetCurrentContext();
        if (ImGui::IsMouseDoubleClicked(0) && bar.Contains(g.IO.MousePos) && !ImRect(modeRect_[0], modeRect_[1], modeRect_[2], modeRect_[3]).Contains(g.IO.MousePos) && g.HoveredWindow && g.HoveredWindow->RootWindow == node->HostWindow->RootWindow && g.OpenPopupStack.Size == 0)
            toggleCollapse(node);
    }
    if (!col) return open;
    if (sideways && open) {   // a narrow strip with the name from top to bottom; a click opens it
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImRect r = w->InnerRect;
        const bool hov = ImGui::IsWindowHovered() && r.Contains(ImGui::GetIO().MousePos);
        dl->PushClipRect(r.Min, r.Max);
        dl->AddRectFilled(r.Min, r.Max, hov ? theme::kHover : theme::kCard);
        const float cx = r.GetCenter().x;
        chevron(dl, ImVec2(cx, r.Min.y + fs * 0.9f), fs * 0.26f, ImGuiDir_Right, hov ? theme::kIcon : theme::kTextDim);
        const char* end = ImGui::FindRenderedTextEnd(name);
        const ImVec2 ts = ImGui::CalcTextSize(name, end);
        const int v0 = dl->VtxBuffer.Size;
        const ImVec2 at(cx, r.Min.y + fs * 1.8f);
        dl->PushClipRectFullScreen();
        dl->AddText(at, hov ? theme::kStrong : theme::kText, name, end);
        dl->PopClipRect();
        for (int i = v0; i < dl->VtxBuffer.Size; ++i) {   // turned by a quarter
            ImVec2& p = dl->VtxBuffer[i].pos;
            p = ImVec2(std::round(at.x + ts.y * 0.5f) - (p.y - at.y), at.y + (p.x - at.x));
        }
        dl->PopClipRect();
        if (hov) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); if (ImGui::IsMouseReleased(0)) toggleCollapse(node); }
    }
    return false;
}

// a panel that holds panels (TOOLS, RUNS): its own place to dock
unsigned MonitorApp::hostDock(const char* name) const { return ImHashStr(name); }
void MonitorApp::beginHost(const char* dockName, bool open, float w, float h, const std::function<void(unsigned)>& build) {
    const ImGuiID id = hostDock(dockName);
    if (!open) { ImGui::DockSpace(id, ImVec2(0, 0), ImGuiDockNodeFlags_KeepAliveOnly); return; }
    const ImVec2 size(std::max(8.f, w), std::max(8.f, h));
    if (!built_.count(id) || rebuild_) {
        built_.insert(id);
        ImGui::MarkIniSettingsDirty();
        ImGui::DockBuilderRemoveNode(id);
        ImGui::DockBuilderAddNode(id, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodePos(id, ImGui::GetCursorScreenPos());
        ImGui::DockBuilderSetNodeSize(id, size);
        build(id);
        ImGui::DockBuilderFinish(id);
    }
    applyCollapse(ImGui::DockBuilderGetNode(id));
    ImGui::DockSpace(id, size);
}
// panels inside a hidden or collapsed host rest with it; the ones dragged out of it stay on the screen
bool MonitorApp::restsWith(const char* window, const char* dockName, bool hostOpen) const {
    if (hostOpen) return false;
    ImGuiWindow* w = ImGui::FindWindowByName(window);
    ImGuiID dock = w ? w->DockId : 0;
    if (!w) if (ImGuiWindowSettings* s = ImGui::FindWindowSettingsByID(ImHashStr(window))) dock = s->DockId;
    ImGuiDockNode* n = dock ? ImGui::DockBuilderGetNode(dock) : nullptr;
    return n && ImGui::DockNodeGetRootNode(n)->ID == hostDock(dockName);
}

// live views are drawn by Windows above everything: not while a panel is being dragged, and not under a floating one
bool MonitorApp::coveredByPanel(float x0, float y0, float x1, float y1) const {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    if (g.DragDropActive) return true;
    ImGuiWindow* mine = g.CurrentWindow->RootWindowDockTree;
    const ImRect r(x0, y0, x1, y1);
    bool above = false;
    for (ImGuiWindow* w : g.Windows) {
        if (w == mine) { above = true; continue; }
        if (above && w->WasActive && !w->Hidden && w->RootWindowDockTree == w && w->Rect().Overlaps(r)) return true;
    }
    return false;
}

void MonitorApp::panelViewMenu() {
    for (auto& p : panels()) {
        if (p.level) ImGui::Indent();
        ImGui::MenuItem(p.label, nullptr, p.show);
        if (p.level) ImGui::Unindent();
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Every open app in TOOLS", nullptr, &allApps_)) ImGui::MarkIniSettingsDirty();
    ImGui::Separator();
    if (ImGui::MenuItem("Show all panels")) for (auto& p : panels()) *p.show = true;
    if (ImGui::MenuItem("Expand all panels", nullptr, false, !collapsed_.empty())) expandAll();
    if (ImGui::MenuItem("Reset panel layout")) layoutReset_ = true;
}
void MonitorApp::trackPanels() {   // a panel shown or hidden is written to the layout file
    std::string s;
    for (auto& p : panels()) s += *p.show ? '1' : '0';
    if (!shownBefore_.empty() && s != shownBefore_) ImGui::MarkIniSettingsDirty();
    shownBefore_ = s;
}
