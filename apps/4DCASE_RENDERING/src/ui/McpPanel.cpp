// MCP panel: the same layout in every 4D CASE app (HUB, 4D CASE, 4D CASE CFD, RENDERING):
// status, CONNECT, TOOLS, RECENT CALLS, OTHER APPS.
#include "App.h"
#include "ui/Theme.h"
#include "util/Utf8.h"
#include <imgui_internal.h>
#include <winsock2.h>
#include <windows.h>
#include <tlhelp32.h>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <future>
#include <sstream>

namespace fs = std::filesystem;
namespace cr {

namespace {
struct ToolDoc { std::string name, desc; };
struct OtherApp { const char* title; int port; const char* proc; bool up = false, running = false; };

// the MCP tools Claude sees, read from python\mcp\case4dr_mcp.py so the list always matches the server
std::vector<ToolDoc> readTools(const std::string& script) {
    std::vector<ToolDoc> r;
    std::ifstream f(u8path(script), std::ios::binary);
    if (!f) return r;
    std::stringstream ss;
    ss << f.rdbuf();
    std::string s = ss.str();
    size_t p = 0;
    while ((p = s.find("{\"name\": \"", p)) != std::string::npos) {
        p += 10;
        size_t e = s.find('"', p);
        if (e == std::string::npos) break;
        ToolDoc t;
        t.name = s.substr(p, e - p);
        size_t d = s.find("\"description\": \"", e);
        size_t next = s.find("{\"name\": \"", e);
        if (d != std::string::npos && (next == std::string::npos || d < next)) {
            d += 16;
            size_t de = d;
            while (de < s.size() && !(s[de] == '"' && s[de - 1] != '\\')) ++de;
            t.desc = s.substr(d, de - d);
            if (de + 1 < s.size() && s.find("\"", de + 1) < s.find("\"inputSchema\"", de)) t.desc += " ...";
        }
        if (!t.desc.empty()) r.push_back(t);   // property names inside schemas have no description
        p = e;
    }
    return r;
}
bool portOpen(int port) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return false;
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    connect(s, (sockaddr*)&a, sizeof a);
    fd_set wr;
    FD_ZERO(&wr);
    FD_SET(s, &wr);
    timeval tv{0, 150000};
    bool ok = select(0, nullptr, &wr, nullptr, &tv) > 0;
    closesocket(s);
    return ok;
}
std::vector<OtherApp> probeOthers() {   // background thread
    std::vector<OtherApp> v = {{"4D CASE HUB", 0, "4d case hub.exe"}, {"4D CASE", 47400, "4dcase.exe"}, {"4D CASE CFD", 47420, "4dcase_cfd.exe"}};
    HANDLE th = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (th != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{sizeof(pe)};
        for (BOOL ok = Process32FirstW(th, &pe); ok; ok = Process32NextW(th, &pe)) {
            std::wstring w = pe.szExeFile;
            std::string n;
            for (wchar_t c : w) n.push_back((char)tolower((int)(c < 128 ? c : '?')));
            for (auto& a : v) if (n == a.proc) a.running = true;
        }
        CloseHandle(th);
    }
    for (auto& a : v) if (a.port && a.running) a.up = portOpen(a.port);
    return v;
}
void section(const char* t) {
    ImGui::Spacing();
    theme::sectionLabel(t);
}
}  // namespace

void App::drawMcp() {
    // first time: a tab next to PROPERTIES
    if (ImGuiWindow* props = ImGui::FindWindowByName("PROPERTIES"))
        if (props->DockId) ImGui::SetNextWindowDockID(props->DockId, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("MCP", &showMcp)) { ImGui::End(); return; }
    float fs = ImGui::GetFontSize();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    static std::vector<ToolDoc> tools;
    static double toolsAt = -100;
    std::string script = u8str(u8path(rootDir) / "python" / "mcp" / "case4dr_mcp.py");
    if (ImGui::GetTime() - toolsAt > 30) { toolsAt = ImGui::GetTime(); tools = readTools(script); }
    static std::future<std::vector<OtherApp>> probe;
    static std::vector<OtherApp> others;
    static double probeAt = -100;
    if (probe.valid() && probe.wait_for(std::chrono::seconds(0)) == std::future_status::ready) others = probe.get();
    if (!probe.valid() && ImGui::GetTime() - probeAt > 3) { probeAt = ImGui::GetTime(); probe = std::async(std::launch::async, probeOthers); }

    // ---- status
    int clients = apiClients();
    ImGui::PushFont(fontBold, 0.f);
    ImGui::TextUnformatted("4D CASE RENDERING");
    ImGui::PopFont();
    {
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImU32 c = !ui.mcpEnabled ? theme::kTextDim : clients > 0 ? theme::kOk : theme::kOrange;
        dl->AddCircleFilled(ImVec2(p.x + fs * 0.4f, p.y + fs * 0.6f), fs * 0.28f, c);
        ImGui::Dummy(ImVec2(fs, fs));
        ImGui::SameLine();
        if (!ui.mcpEnabled) ImGui::TextDisabled("API / MCP is off");
        else if (clients > 0) ImGui::TextColored(theme::v4(theme::kOk), "Connected: %d client%s on 127.0.0.1:%d", clients, clients > 1 ? "s" : "", ui.mcpPort);
        else ImGui::TextDisabled("Listening on 127.0.0.1:%d, no client connected", ui.mcpPort);
    }
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
    ImGui::TextWrapped("Claude or an open source model reads the studio, places lights and boards, changes materials and stickers, looks at the viewport and renders. "
                       "Local only (127.0.0.1); every change is in LOG and can be undone.");
    ImGui::PopStyleColor();

    // ---- connect
    section("CONNECT");
    ImGui::TextWrapped("%s", c4dui::control().mode == "claude" ? "Claude controls the app." : c4dui::control().mode == "open" ? "An open source model controls the app." : "Manual control: the local server is off.");
    if (ImGui::Button("SETTINGS > Control...")) { settingsUi.page = "Control"; showSettings = true; }

    // ---- tools
    section(("TOOLS (" + std::to_string(tools.size()) + ")").c_str());
    if (tools.empty()) ImGui::TextDisabled("python\\mcp\\case4dr_mcp.py not found next to the app.");
    for (auto& t : tools) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kOrange);
        bool open = ImGui::TreeNodeEx(t.name.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth);
        ImGui::PopStyleColor();
        if (open) {
            ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
            ImGui::TextWrapped("%s", t.desc.c_str());
            ImGui::PopStyleColor();
            ImGui::TreePop();
        }
    }

    // ---- recent calls
    section("RECENT CALLS");
    if (apiCalls.empty()) ImGui::TextDisabled("None yet. Each command of a client appears here.");
    else if (ImGui::BeginTable("##calls", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
                               ImVec2(0, std::min((float)apiCalls.size() + 1.5f, 12.f) * ImGui::GetTextLineHeightWithSpacing()))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("TIME", ImGuiTableColumnFlags_WidthFixed, fs * 4.5f);
        ImGui::TableSetupColumn("COMMAND", ImGuiTableColumnFlags_WidthFixed, fs * 9);
        ImGui::TableSetupColumn("MS", ImGuiTableColumnFlags_WidthFixed, fs * 3.5f);
        ImGui::TableSetupColumn("ARGUMENTS", ImGuiTableColumnFlags_WidthFixed, fs * 30);
        ImGui::TableHeadersRow();
        for (auto& c : apiCalls) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", c.time.c_str());
            ImGui::TableNextColumn();
            ImGui::TextColored(c.ok ? theme::v4(theme::kText) : theme::v4(theme::kError), "%s", c.method.c_str());
            if (!c.ok && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", c.error.c_str());
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%d", c.ms);
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", c.args.c_str());
        }
        ImGui::EndTable();
    }
    if (ImGui::SmallButton("Clear")) apiCalls.clear();

    // ---- other apps
    section("OTHER APPS");
    for (auto& a : others) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImU32 c = a.up || (!a.port && a.running) ? theme::kOk : a.running ? theme::kOrange : theme::kTextDim;
        dl->AddCircleFilled(ImVec2(p.x + fs * 0.4f, p.y + fs * 0.6f), fs * 0.24f, c);
        ImGui::Dummy(ImVec2(fs, fs));
        ImGui::SameLine();
        ImGui::TextUnformatted(a.title);
        ImGui::SameLine();
        if (!a.port) ImGui::TextDisabled("%s", a.running ? "running (its MCP: 4D CASE HUB.exe --mcp)" : "not running");
        else ImGui::TextDisabled("port %d  -  %s", a.port, a.up ? "API answers" : a.running ? "running, API off" : "not running");
    }
    ImGui::End();
}

}  // namespace cr
