// 4D CASE HUB - MCP panel: the HUB's own MCP server (status, how to connect Claude, its tools, recent calls),
// and the MCP / API state of the other suite apps. The same panel layout is used in every 4D CASE app.
#include "MonitorApp.h"
#include "Mcp.h"
#include "C4dSuite.h"
#include "app/Theme.h"
#include "app/Util.h"
#include <imgui.h>
#include <nlohmann/json.hpp>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <deque>

using nlohmann::json;
using util::fmt;

namespace {
struct McpState {
    double readAt = -100;
    json clients;
    std::deque<json> calls;
};
McpState g_mcp;

void section(const char* t) {
    ImGui::Spacing();
    ImGui::PushFont(theme::fontBold);
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
    ImGui::TextUnformatted(t);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}
}  // namespace

void MonitorApp::drawMcp() {
    if (!showMcp_) return;
    if (!beginPanel("MCP", &showMcp_)) { ImGui::End(); return; }
    float fs = ImGui::GetFontSize();
    if (ImGui::GetTime() - g_mcp.readAt > 2) {   // what the server processes wrote
        g_mcp.readAt = ImGui::GetTime();
        g_mcp.clients = json::parse(util::readText(util::join(mcpDataDir(), "mcp_clients.json")), nullptr, false);
        g_mcp.calls.clear();
        std::string t = util::readText(util::join(mcpDataDir(), "mcp_calls.jsonl"));
        auto lines = util::split(t, '\n');
        for (size_t i = lines.size() > 60 ? lines.size() - 60 : 0; i < lines.size(); ++i) {
            json j = json::parse(lines[i], nullptr, false);
            if (j.is_object()) g_mcp.calls.push_front(j);
        }
    }
    // ---- status
    int connected = 0;
    std::string who;
    if (g_mcp.clients.is_object())
        for (auto& [k, c] : g_mcp.clients.items()) {
            if (!c.value("connected", false)) continue;
            DWORD pid = (DWORD)c.value("pid", 0);
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!h) continue;
            CloseHandle(h);
            ++connected;
            who += (who.empty() ? "" : ", ") + c.value("client", std::string("client")) + " (since " + c.value("since", std::string("")).substr(11, 5) + ")";
        }
    ImGui::PushFont(theme::fontBig);
    ImGui::TextUnformatted("4D CASE HUB");
    ImGui::PopFont();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    {
        ImVec2 p = ImGui::GetCursorScreenPos();
        dl->AddCircleFilled(ImVec2(p.x + fs * 0.4f, p.y + fs * 0.6f), fs * 0.28f, connected ? theme::kGood : theme::kTextDim);
        ImGui::Dummy(ImVec2(fs, fs));
        ImGui::SameLine();
        if (connected) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme::kGood), "Connected: %s", who.c_str());
        else { ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim); ImGui::TextWrapped("No client connected. SETTINGS > Control shows how to connect Claude or an open source model."); ImGui::PopStyleColor(); }
    }
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
    ImGui::TextWrapped("MCP server built into this exe (stdio). It reads runs, the case library and the tools, and passes commands to 4D CASE, 4D CASE CFD and RENDERING. It never stops a run or deletes files.");
    ImGui::PopStyleColor();
    // ---- connect
    section("CONNECT");
    ImGui::TextWrapped("%s", c4dui::control().mode == "claude" ? "Claude controls the HUB." : c4dui::control().mode == "open" ? "An open source model controls the HUB." : "Manual control: the MCP server refuses commands.");
    if (ImGui::Button("SETTINGS > Control...")) openSettings("Control");
    // ---- tools
    section(fmt("TOOLS (%d)", (int)mcpTools().size()).c_str());
    for (auto& t : mcpTools()) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kIcon);
        bool open = ImGui::TreeNodeEx(t.name, ImGuiTreeNodeFlags_SpanAvailWidth);
        ImGui::PopStyleColor();
        if (open) {
            ImGui::PushTextWrapPos(0);
            ImGui::TextDisabled("%s", t.description);
            ImGui::PopTextWrapPos();
            ImGui::TreePop();
        }
    }
    // ---- recent calls
    section("RECENT CALLS");
    if (g_mcp.calls.empty()) ImGui::TextDisabled("None yet. Each call of a client appears here.");
    else if (ImGui::BeginTable("##calls", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable | ImGuiTableFlags_Reorderable | ImGuiTableFlags_Hideable,
                               ImVec2(0, std::min((float)g_mcp.calls.size() + 1.5f, 12.f) * ImGui::GetTextLineHeightWithSpacing()))) {
        ImGui::TableSetupColumn("TIME", ImGuiTableColumnFlags_WidthFixed, fs * 4);
        ImGui::TableSetupColumn("TOOL", ImGuiTableColumnFlags_WidthFixed, fs * 8);
        ImGui::TableSetupColumn("MS", ImGuiTableColumnFlags_WidthFixed, fs * 3.5f);
        ImGui::TableSetupColumn("ARGUMENTS", ImGuiTableColumnFlags_WidthFixed, fs * 30);
        ImGui::PushFont(theme::fontSmall);
        ImGui::TableHeadersRow();
        ImGui::PopFont();
        for (auto& c : g_mcp.calls) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", c.value("time", std::string("")).substr(11, 5).c_str());
            ImGui::TableNextColumn();
            bool ok = c.value("ok", true);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ok ? theme::kText : theme::kBad), "%s", c.value("tool", std::string("")).c_str());
            if (!ok && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", c.value("error", std::string("")).c_str());
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%d", c.value("ms", 0));
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", c.value("args", std::string("")).c_str());
        }
        ImGui::EndTable();
    }
    if (ImGui::SmallButton("Open the call log")) openPath(util::join(mcpDataDir(), "mcp_calls.jsonl"), true);
    // ---- the other apps
    section("OTHER APPS");
    auto ts = tools.snapshot();
    if (ts)
        for (auto& t : ts->tools) {
            ImVec2 p = ImGui::GetCursorScreenPos();
            ImU32 c = t.apiUp ? theme::kGood : t.running ? theme::kWarn : theme::kTextDim;
            dl->AddCircleFilled(ImVec2(p.x + fs * 0.4f, p.y + fs * 0.6f), fs * 0.24f, c);
            ImGui::Dummy(ImVec2(fs, fs));
            ImGui::SameLine();
            ImGui::Text("%s", t.title.c_str());
            ImGui::SameLine();
            const char* st = t.apiUp ? "API answers" : !t.running ? "not running" : "running, API off (start it with MCP on)";
            ImGui::TextDisabled("port %d  -  %s", t.port, st);
        }
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
    ImGui::TextWrapped("Through the HUB, a client reaches 4D CASE, 4D CASE CFD and RENDERING with tool_call. Each app also has its own MCP panel / settings.");
    ImGui::PopStyleColor();
    ImGui::End();
}
