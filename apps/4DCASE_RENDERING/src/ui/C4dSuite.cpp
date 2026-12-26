// C4dSuite - see C4dSuite.h
#include "C4dSuite.h"
#include <algorithm>
#include <cmath>
#include <cstring>

using nlohmann::json;

namespace c4dui {

// ================================================================ control: values
void Control::toJson(json& j) const {
    j["control"] = {{"mode", mode}, {"askAtStart", askAtStart}, {"openUrl", openUrl}, {"openModel", openModel}, {"openAsk", openAsk}, {"pythonExe", pythonExe}, {"folder", folder}};
}
void Control::fromJson(const json& j) {
    *this = Control();
    struct Apply { const Control& c; ~Apply() { c.apply(); } } applyAtEnd{*this};
    if (!j.is_object() || !j.contains("control") || !j["control"].is_object()) return;
    const json& c = j["control"];
    auto str = [&](const char* k, std::string& v) { if (c.contains(k) && c[k].is_string()) v = c[k].get<std::string>(); };
    auto flag = [&](const char* k, bool& v) { if (c.contains(k) && c[k].is_boolean()) v = c[k].get<bool>(); };
    str("mode", mode); str("openUrl", openUrl); str("openModel", openModel); str("pythonExe", pythonExe); str("folder", folder);
    flag("askAtStart", askAtStart); flag("openAsk", openAsk);
    if (mode != "manual" && mode != "claude" && mode != "open") mode.clear();
}
Control& control() { static Control c; return c; }

static std::string quoted(const std::string& s) { return "\"" + s + "\""; }

std::string claudeCommand(const ControlUi& u) {
    std::string s = "claude mcp add " + u.id;
    for (auto& e : u.env) s += " -e " + e.first + "=" + e.second;
    s += " -- " + quoted(u.command);
    for (auto& a : u.args) s += " " + (a.find_first_of(" \\/:") == std::string::npos ? a : quoted(a));
    return s;
}
std::string mcpJson(const ControlUi& u) {
    json s = {{"command", u.command}, {"args", u.args}};
    if (!u.env.empty()) s["env"] = u.env;
    return json{{"mcpServers", {{u.id, s}}}}.dump(2);
}
std::string openChatCommand(const ControlUi& u) {
    const Control& c = control();
    std::string s = quoted(c.pythonExe.empty() ? "python" : c.pythonExe) + " " + quoted(u.chatScript) + " --url " + quoted(c.openUrl);
    if (!c.openModel.empty()) s += " --model " + quoted(c.openModel);
    if (!c.openAsk) s += " --yes";
    for (auto& e : u.env) s += " --env " + e.first + "=" + e.second;
    s += " -- " + quoted(u.command);
    for (auto& a : u.args) s += " " + quoted(a);
    return s;
}
static std::string s_folderNote;
const std::string& folderNote() { return s_folderNote; }
static bool folderFits(const ControlUi& u, const std::string& dir, std::string& why) {
    if (!c4dfolder::valid(dir, why)) return false;
    if (!c4dfolder::writable(dir)) { why = "This folder cannot be written."; return false; }
    if (u.checkFolder) why = u.checkFolder(dir);
    return why.empty();
}
static void useControl(ControlUi& u) {
    control().apply();
    if (u.server) u.server(control().mcp());
    if (u.save) u.save();
}
bool setFolder(ControlUi& u, const std::string& dir) {
    if (!folderFits(u, dir, s_folderNote)) return false;
    control().folder = dir;
    useControl(u);
    return true;
}
bool setMode(ControlUi& u, const std::string& mode) {
    if (mode != "manual" && !folderFits(u, control().folder, s_folderNote)) return false;
    s_folderNote.clear();
    control().mode = mode;
    useControl(u);
    return true;
}
// Claude or an open source model was clicked: without a folder the folder dialog comes first
static bool askMode(ControlUi& u, const std::string& mode) {
    if (setMode(u, mode)) return true;
    const std::string d = c4dfolder::pick("The work folder of " + u.app, control().folder);
    if (d.empty()) { s_folderNote = "Choose a work folder to continue, or use manual."; return false; }
    if (!folderFits(u, d, s_folderNote)) return false;
    control().folder = d;
    return setMode(u, mode);
}

// ================================================================ control: drawing
struct ModeText { const char* id; const char* title; const char* text; const char* button; };
static const ModeText kModes[3] = {
    {"manual", "MANUAL", "You do everything by hand. No server, no AI, nothing on the network.", "Use manual"},
    {"claude", "CLAUDE (MCP)", "Claude reads and drives this app through its MCP server, while you watch and can take over. Needs Claude Code or Claude Desktop.", "Use Claude"},
    {"open", "OPEN SOURCE MODEL (MCP)", "A model on your own computer drives this app through the same MCP server. Needs Ollama, LM Studio or another OpenAI-compatible server.", "Use an open model"}};

static bool accentButton(const char* label, ImVec2 size, bool on) {
    if (on) { ImGui::PushStyleColor(ImGuiCol_Button, colv("accent", 0.85f)); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colv("accent")); ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1)); }
    bool r = ImGui::Button(label, size);
    if (on) ImGui::PopStyleColor(3);
    return r;
}
static void dimText(const std::string& t) {
    ImGui::PushStyleColor(ImGuiCol_Text, colv("textDim"));
    ImGui::PushTextWrapPos(0); ImGui::TextUnformatted(t.c_str()); ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

// the folder row: the same in the start choice and in SETTINGS > Control
static void folderRow(ControlUi& u) {
    const float sc = look().scale(), bw = 110 * sc;
    if (u.first && *u.first) {
        char none[2] = "";
        ImGui::SetNextItemWidth(std::max(80.f, ImGui::GetContentRegionAvail().x - bw - ImGui::GetStyle().ItemSpacing.x));
        ImGui::InputTextWithHint("##nofolder", "no folder chosen", none, 1, ImGuiInputTextFlags_ReadOnly);
        ImGui::SameLine();
        if (ImGui::Button("Browse...", ImVec2(bw, 0))) *u.first = false;
        return;
    }
    static std::string typed; static bool typing = false;
    if (!typing) typed = control().folder;
    char b[1024]; std::snprintf(b, sizeof b, "%s", typed.c_str());
    ImGui::SetNextItemWidth(std::max(80.f, ImGui::GetContentRegionAvail().x - bw - ImGui::GetStyle().ItemSpacing.x));
    if (ImGui::InputTextWithHint("##workfolder", "no folder chosen", b, sizeof b)) typed = b;
    typing = ImGui::IsItemActive();
    if (ImGui::IsItemDeactivatedAfterEdit() && typed != control().folder) setFolder(u, typed);
    ImGui::SameLine();
    if (ImGui::Button("Browse...", ImVec2(bw, 0))) { const std::string d = c4dfolder::pick("The work folder of " + u.app, control().folder); if (!d.empty()) setFolder(u, d); }
    if (!s_folderNote.empty()) { ImGui::PushStyleColor(ImGuiCol_Text, colv("error")); ImGui::PushTextWrapPos(0); ImGui::TextUnformatted(s_folderNote.c_str()); ImGui::PopTextWrapPos(); ImGui::PopStyleColor(); }
}

void modeCards(ControlUi& u, float w, std::string* chosen) {
    const float sc = look().scale(), gap = 12 * sc, pad = 12 * sc, cw = std::floor((w - 2 * gap) / 3), bh = ImGui::GetFrameHeight();
    float th = 0, hh = 0;     // all three cards are as high as the longest text needs
    for (auto& m : kModes) {
        th = std::max(th, ImGui::CalcTextSize(m.text, nullptr, false, cw - 2 * pad).y);
        hh = std::max(hh, ImGui::CalcTextSize(m.title, nullptr, false, cw - 2 * pad).y);
    }
    const float ch = pad + hh + 8 * sc + th + 12 * sc + bh + pad;
    for (int i = 0; i < 3; i++) {
        const ModeText& m = kModes[i];
        const bool now = control().mode == m.id && !(u.first && *u.first);
        if (i) ImGui::SameLine(0, gap);
        ImGui::PushID(i);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, colv("panel2"));
        ImGui::PushStyleColor(ImGuiCol_Border, colv(now ? "accent" : "border"));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
        ImGui::BeginChild("##card", ImVec2(cw, ch), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar);
        const ImVec2 at = ImGui::GetCursorPos();
        ImGui::PushTextWrapPos(cw - pad);
        ImGui::TextColored(colv(now ? "accent" : "text"), "%s", m.title);
        ImGui::SetCursorPos(ImVec2(at.x, at.y + hh + 8 * sc));
        ImGui::PushStyleColor(ImGuiCol_Text, colv("textDim")); ImGui::TextUnformatted(m.text); ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        ImGui::SetCursorPos(ImVec2(at.x, at.y + hh + 8 * sc + th + 12 * sc));
        if (accentButton(m.button, ImVec2(cw - 2 * pad, 0), now) && chosen) *chosen = m.id;
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
        ImGui::PopID();
    }
}

void controlWindow(bool* open, ControlUi& u) {
    if (!*open) return;
    const float sc = look().scale();
    const ImVec2 room = ImGui::GetMainViewport()->Size;
    const float w = std::min(780 * sc, room.x * 0.94f);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(w, 0), ImVec2(w, room.y * 0.94f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20 * sc, 18 * sc));
    bool stay = true;
    std::string chosen;
    if (ImGui::Begin("HOW DO YOU WANT TO WORK?###c4dcontrol", &stay, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.35f);
        ImGui::TextUnformatted(u.app.c_str());
        ImGui::PopFont();
        dimText("Choose who controls the app. You can change it any time in SETTINGS > Control.");
        ImGui::Dummy(ImVec2(0, 6 * sc));
        const bool locked = u.locked && u.locked();
        ImGui::BeginDisabled(locked);
        modeCards(u, ImGui::GetContentRegionAvail().x, &chosen);
        ImGui::Dummy(ImVec2(0, 6 * sc));
        ImGui::TextUnformatted("WORK FOLDER");
        dimText("Needed for Claude and for an open source model: the app then writes designs, runs, pictures and films only into this folder. Manual control needs none.");
        folderRow(u);
        ImGui::EndDisabled();
        ImGui::Dummy(ImVec2(0, 6 * sc));
        bool no = false;
        ImGui::Checkbox("Ask again at every start", u.first && *u.first ? &no : &control().askAtStart);
    }
    ImGui::End();
    ImGui::PopStyleVar();
    if (u.first && *u.first) { if (!stay) *open = false; if (!stay || !chosen.empty()) *u.first = false; return; }
    if (!stay && chosen.empty()) { s_folderNote.clear(); if (control().mode.empty() || (control().chosen() && !control().mcp())) setMode(u, "manual"); *open = false; return; }
    if (!chosen.empty() && askMode(u, chosen)) *open = false;
}

static void copyBox(const char* id, const std::string& text, int lines) {
    ImGui::PushID(id);
    std::string t = text;
    if (lines > 1) ImGui::InputTextMultiline("##t", &t[0], t.size() + 1, ImVec2(-1, ImGui::GetTextLineHeight() * lines + 2 * ImGui::GetStyle().FramePadding.y), ImGuiInputTextFlags_ReadOnly);
    else { ImGui::SetNextItemWidth(-1); ImGui::InputText("##t", &t[0], t.size() + 1, ImGuiInputTextFlags_ReadOnly); }
    if (ImGui::SmallButton("Copy")) ImGui::SetClipboardText(text.c_str());
    ImGui::PopID();
}
static bool textField(const char* label, const char* hint, std::string& v) {
    char b[512];
    std::snprintf(b, sizeof b, "%s", v.c_str());
    if (!ImGui::InputTextWithHint(label, hint, b, sizeof b)) return false;
    v = b;
    return true;
}

void controlPage(ControlUi& u) {
    Control& c = control();
    bool changed = false;
    const bool locked = u.locked && u.locked();
    if (locked) dimText("A model moves the cursor now. Only a person changes these settings.");
    ImGui::BeginDisabled(locked);
    struct End { ~End() { ImGui::EndDisabled(); } } endDisabled;
    sectionTitle("WHO CONTROLS THE APP");
    int m = c.mode == "claude" ? 1 : c.mode == "open" ? 2 : 0;
    const char* names[] = {"Manual", "Claude (MCP)", "Open source model (MCP)"};
    const char* ids[] = {"manual", "claude", "open"};
    for (int i = 0; i < 3; i++) if (ImGui::RadioButton(names[i], m == i) && m != i) askMode(u, ids[i]);
    changed |= ImGui::Checkbox("Ask at every start", &c.askAtStart);
    if (u.status) dimText("MCP server: " + u.status());
    sectionTitle("WORK FOLDER");
    folderRow(u);
    dimText(c.chosen() ? "The app writes designs, runs, pictures and films only into this folder. It still opens files from other places. Its own settings and logs stay in your user folder."
                       : "Used with Claude and with an open source model. In manual mode you save where you want.");
    if (c.mode == "claude") {
        sectionTitle("CONNECT CLAUDE");
        dimText("Claude Code: run this once in a terminal, then start Claude Code in the work folder. It has file tools of its own, and the rule of this app does not reach them.");
        copyBox("code", claudeCommand(u), 1);
        dimText("Claude Desktop: Settings > Developer > Edit config, then restart Claude.");
        copyBox("desk", mcpJson(u), 9);
    } else if (c.mode == "open") {
        sectionTitle("CONNECT AN OPEN SOURCE MODEL");
        dimText("The model needs tool calling. Ollama listens on port 11434, LM Studio on port 1234.");
        changed |= textField("Model server", "http://127.0.0.1:11434/v1", c.openUrl);
        changed |= textField("Model", "empty: choose in the chat", c.openModel);
        changed |= textField("Python", "python", c.pythonExe);
        changed |= ImGui::Checkbox("Ask before each command", &c.openAsk);
        if (u.console && ImGui::Button("Open the chat")) u.console(openChatCommand(u));
        ImGui::SameLine();
        if (ImGui::Button("Copy the command")) ImGui::SetClipboardText(openChatCommand(u).c_str());
        ImGui::Spacing();
        dimText("Or add the app to an MCP client of your choice, such as LM Studio (mcp.json):");
        copyBox("desk", mcpJson(u), 9);
    } else dimText("The local server is off. Choose Claude or an open source model to turn it on.");
    if (u.port) {
        sectionTitle("LOCAL SERVER");
        if (u.setPort) {
            static int typed = 0; static bool typing = false;                   // the port moves when the number is complete
            if (!typing) typed = u.port();
            ImGui::InputInt("Port", &typed);
            typing = ImGui::IsItemActive();
            if (ImGui::IsItemDeactivatedAfterEdit() && typed > 1024 && typed < 65535 && typed != u.port()) { u.setPort(typed); changed = true; }
            if (*u.portNote) dimText(u.portNote);
        } else dimText("Port " + std::to_string(u.port()) + ", only on this computer (127.0.0.1).");
        if (u.python) {
            if (c.mode != "open") changed |= textField("Python", "python", c.pythonExe);
            dimText("The MCP server needs Python 3, standard library only.");
        }
    }
    if (u.extra) u.extra();
    if (changed && u.save) u.save();
}

// ================================================================ about
// a read-only field without a frame: the text can be selected and copied
static void selText(const char* t, bool dim = false) {
    float w = std::max(20.f, ImGui::GetContentRegionAvail().x);
    float h = ImGui::CalcTextSize(t, nullptr, false, w).y + 2;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, colv(dim ? "textDim" : "text"));
    ImGui::PushID(t);
    ImGui::InputTextMultiline("##t", const_cast<char*>(t), std::strlen(t) + 1, ImVec2(w, h), ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_WordWrap | ImGuiInputTextFlags_NoUndoRedo);
    ImGui::PopID();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
}
static void link(const About& a, const char* url) {
    if (!url || !*url) return;
    const char* shown = std::strncmp(url, "https://", 8) == 0 ? url + 8 : url;
    ImGui::PushTextWrapPos(0); ImGui::TextColored(colv("accent"), "%s", shown); ImGui::PopTextWrapPos();
    if (ImGui::IsItemHovered()) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); ImGui::SetTooltip("%s\nClick: open in the browser. Right-click: copy.", url); }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && a.openUrl) a.openUrl(url);
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) ImGui::SetClipboardText(url);
}

void aboutWindow(bool* open, const About& a) {
    if (!*open) return;
    const float sc = look().scale();
    const ImVec2 room = ImGui::GetMainViewport()->Size;
    ImGui::SetNextWindowSize(ImVec2(std::min(680 * sc, room.x * 0.94f), std::min(660 * sc, room.y * 0.9f)), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("ABOUT", open, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float s = 48 * sc;
    logo(ImGui::GetWindowDrawList(), ImVec2(p.x + s / 2, p.y + s / 2), s * 0.86f);
    ImGui::SetCursorScreenPos(ImVec2(p.x + s + 12 * sc, p.y));
    ImGui::BeginGroup();
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.35f);
    ImGui::TextUnformatted(a.app.c_str());
    ImGui::PopFont();
    ImGui::TextDisabled("Version %s  \xC2\xB7  4D CASE HYBRID X  \xC2\xB7  by", a.version.c_str());
    ImGui::SameLine();
    ImGui::TextColored(colv("accent"), "13STUDIO");
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemClicked() && a.openUrl) a.openUrl("https://13studio.co");
    ImGui::EndGroup();
    ImGui::Dummy(ImVec2(0, 4 * sc));
    ImGui::Separator();
    const float foot = ImGui::GetFrameHeightWithSpacing() + 10 * sc;
    ImGui::BeginChild("##about", ImVec2(0, -foot));
    selText(a.tagline.c_str(), true);
    sectionTitle("WHAT IT DOES");
    selText(a.what.c_str());
    sectionTitle("CONTROL");
    selText("Work by hand, let Claude work through MCP, or let an open source model on your own computer work through the same MCP server. "
            "With Claude or a model the app writes only into the work folder you choose. The choice is asked once and can be changed in SETTINGS > Control.");
    sectionTitle("PRIVACY");
    selText("The app runs on this computer: no account, no upload, no telemetry. The local server is off in manual mode and listens on "
            "127.0.0.1 only in the other two. With Claude, what Claude reads from the app goes to Anthropic under your own Claude account; "
            "with a model on your own computer it stays there.");
    sectionTitle("SCOPE");
    selText(a.scope.c_str());
    sectionTitle("BUILT WITH");
    selText(a.builtWith.c_str());
    if (!a.references.empty()) {
        sectionTitle("REFERENCES");
        for (auto& r : a.references) {
            ImGui::PushID(r.text);
            selText(r.text); selText(r.use, true); link(a, r.url);
            ImGui::Dummy(ImVec2(0, 4 * sc));
            ImGui::PopID();
        }
    }
    sectionTitle("OPEN SOURCE COMPONENTS");
    if (ImGui::BeginTable("##parts", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn("Component", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn("License", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthStretch, 1.35f);
        ImGui::TableHeadersRow();
        static const std::vector<AboutRow> common = {      // the same in every app
            {"Model Context Protocol", "how Claude and other clients talk to the app", "MIT", "https://github.com/modelcontextprotocol/modelcontextprotocol"},
            {"Claude Code", "optional, not bundled", "Anthropic terms", "https://github.com/anthropics/claude-code"},
            {"Ollama", "optional server for open source models, not bundled", "MIT", "https://github.com/ollama/ollama"}};
        std::vector<AboutRow> rows = a.components;
        rows.insert(rows.end(), common.begin(), common.end());
        for (auto& c : rows) {
            ImGui::PushID(c.name);
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); selText(c.name); selText(c.use, true);
            ImGui::TableNextColumn(); selText(c.license, true);
            ImGui::TableNextColumn(); link(a, c.url);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (!a.trademarks.empty()) { sectionTitle("TRADEMARKS"); selText(a.trademarks.c_str(), true); }
    ImGui::EndChild();
    ImGui::Separator();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("\xC2\xA9 2026 13STUDIO  \xC2\xB7  MIT License");
    const float bw = 130 * sc, sp = ImGui::GetStyle().ItemSpacing.x;
    ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 2 * bw - sp);
    if (ImGui::Button("Licenses", ImVec2(bw, 0)) && a.openLicenses) a.openLicenses();
    ImGui::SameLine();
    if (ImGui::Button("Close", ImVec2(bw, 0))) *open = false;
    ImGui::End();
}

}   // namespace c4dui
