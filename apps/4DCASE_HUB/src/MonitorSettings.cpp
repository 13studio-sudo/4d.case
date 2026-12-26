// 4D CASE HUB - File and View menus and the SETTINGS window, the same as in 4D CASE (shared_ui/C4dUi: theme, colors, UI scale, font size).
#include "MonitorApp.h"
#include "C4dSuite.h"
#include "C4dZip.h"
#include "app/Theme.h"
#include "app/Util.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commdlg.h>

using nlohmann::json;
extern std::string _monFolderDialog(HWND__* hwnd);

static std::string settingsFile() { return util::join(hubDataDir(), "settings.json"); }

float MonitorApp::uiScale() const { return c4dui::look().scale(); }
float MonitorApp::iconSize() const { return c4dui::look().iconSize; }
float MonitorApp::toolbarHeight() const { return std::round(iconSize() * uiScale() * 1.36f + ImGui::GetFontSize() * 2.1f); }
bool MonitorApp::toolIcon(const char* id, Icon icon, float size, bool active, const char* tip, bool enabled) {
    return c4dui::iconButton(id, [icon, enabled](ImDrawList* dl, ImVec2 p, float s, ImU32, ImU32) { drawIcon(dl, icon, p, s, enabled ? theme::kIcon : theme::kOff, enabled ? theme::kIconLight : theme::kOff); }, size, active, tip, enabled);
}

// ---------------------------------------------------------------- kept in settings.json
json MonitorApp::settingsJson() const {
    json j = json::object();
    c4dui::look().toJson(j);
    j["app"] = "4D CASE HUB";
    j["version"] = MONITOR_VERSION;
    j["openToolsAtStart"] = openToolsAtStart_;
    j["onlyResults"] = onlyResults_;
    return j;
}
bool MonitorApp::readSettings(const json& j) {
    if (!j.is_object()) return false;
    try {
        c4dui::look().fromJson(j);
        openToolsAtStart_ = j.value("openToolsAtStart", false);
        onlyResults_ = j.value("onlyResults", true);
    } catch (const std::exception&) { return false; }
    return true;
}
// windowsScale: the display scale of Windows, the first size of the HUB until the person picks one
void MonitorApp::loadSettings(float windowsScale) {
    c4dfolder::setApp("4DCASE_HUB", util::exeDir());
    const std::string s = util::readText(settingsFile());
    c4dui::control().fromJson(json::parse(s, nullptr, false));
    if (s.empty() || !readSettings(json::parse(s, nullptr, false))) c4dui::look().uiScale = c4dui::snapScale(windowsScale);
    showControl_ = !headless && c4dui::control().wanted();
}
void MonitorApp::saveSettings() {
    json all = settingsJson();
    c4dui::control().toJson(all);      // who controls the app stays out of presets
    const std::string s = all.dump(1);
    if (s == savedSettings_) return;
    savedSettings_ = s;
    if (!headless || getenv("C4D_HUB_USER_DIR")) { util::makeDirs(hubDataDir()); util::writeText(settingsFile(), s); }
}
// before ImGui::NewFrame(): what may not change while a frame is drawn
void MonitorApp::beforeFrame() {
    if (!newLayout_.empty()) {
        for (auto& p : panels()) *p.show = true;
        collapsed_.clear(); built_.clear(); sizeBefore_.clear();
        allApps_ = false;
        ImGui::LoadIniSettingsFromMemory(newLayout_.c_str(), newLayout_.size());
        newLayout_.clear();
    }
    if (c4dui::applyPending()) theme::sync();
    if (ImGui::GetTime() - savedAt_ > 1) { savedAt_ = ImGui::GetTime(); saveSettings(); }
}

// ---------------------------------------------------------------- commands with a key
const std::vector<c4dui::Command>& MonitorApp::commands() {
    static std::vector<c4dui::Command> c;
    if (c.empty()) c = {{"app.refresh", "Refresh Now", "F5", [this] { collector.refreshNow(); }},
                        {"app.openall", "Open All Tools", "", [this] { tools.openAll(); }},
                        {"app.search", "Search the PC Again", "", [this] { library.rescan(); tools.refreshNow(); }},
                        {"app.settings", "Settings", "", [this] { showSettings_ = true; }},
                        {"app.resetlayout", "Reset Panel Layout", "", [this] { layoutReset_ = true; }}};
    return c;
}

// ---------------------------------------------------------------- presets: settings.json and layout.ini in a .zip, as in 4D CASE
void MonitorApp::exportPreset(const std::string& path) {
    size_t n = 0;
    const char* ini = ImGui::SaveIniSettingsToMemory(&n);
    std::string zip;
    bool ok = c4dui::zipWriteMem(zip, {{"manifest.json", json{{"app", "4D CASE HUB"}, {"version", MONITOR_VERSION}, {"studio", "13STUDIO"}}.dump(2)},
                                       {"settings.json", settingsJson().dump(2)}, {"layout.ini", std::string(ini, n)}});
    if (ok) { std::ofstream f(util::widen(path).c_str(), std::ios::binary); f.write(zip.data(), (std::streamsize)zip.size()); f.close(); ok = (bool)f; }
    settingsMsg_ = ok ? "Saved: " + path : "Could not write " + path;
}
void MonitorApp::importPreset(const std::string& path) {
    std::ifstream f(util::widen(path).c_str(), std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()), err;
    std::vector<c4dui::ZipEntry> z;
    const bool read = c4dui::zipReadMem(data, z, &err);
    const c4dui::ZipEntry *s = read ? c4dui::zipFind(z, "settings.json") : nullptr, *m = read ? c4dui::zipFind(z, "manifest.json") : nullptr, *l = read ? c4dui::zipFind(z, "layout.ini") : nullptr;
    const json j = s ? json::parse(s->data, nullptr, false) : json(), mj = m ? json::parse(m->data, nullptr, false) : json();
    if (!j.is_object()) { settingsMsg_ = "This is not a preset of 4D CASE: " + path; return; }
    const bool own = mj.is_object() && mj.value("app", json()) == "4D CASE HUB";
    if (own) readSettings(j); else c4dui::look().fromJson(c4dui::presetLook(j));
    if (own && l) newLayout_ = l->data;
    c4dui::touch();
    settingsMsg_ = "Loaded: " + path;
}

// ---------------------------------------------------------------- menus
void MonitorApp::fileMenu() {
    if (ImGui::MenuItem("Refresh Now", c4dui::keyOf("app.refresh", "F5").c_str())) collector.refreshNow();
    if (ImGui::MenuItem("Open All Tools")) tools.openAll();
    if (ImGui::MenuItem("Search the PC Again")) { library.rescan(); tools.refreshNow(); }
    ImGui::Separator();
    if (ImGui::MenuItem("Add Case Folder...")) { std::string d = _monFolderDialog(hwnd_); if (!d.empty()) library.addRoot(d); }
    if (ImGui::MenuItem("Add Planned Tasks to the Queue...")) showHelp_ = true;
    if (ImGui::BeginMenu("Folders")) {
        if (ImGui::MenuItem("Queue")) { util::makeDirs(Collector::queueDir()); openPath(Collector::queueDir()); }
        if (ImGui::MenuItem("User settings")) openPath(hubDataDir());
        if (ImGui::MenuItem("4D CASE HUB")) openPath(util::exeDir());
        ImGui::EndMenu();
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Settings...")) showSettings_ = true;
    if (ImGui::MenuItem("About 4D CASE HUB")) showAbout_ = true;
    ImGui::Separator();
    if (ImGui::MenuItem("Exit")) close_ = true;
}
void MonitorApp::viewMenu() { panelViewMenu(); }

// ---------------------------------------------------------------- SETTINGS
static std::string presetDialog(HWND__* owner, bool save) {
    wchar_t buf[MAX_PATH] = L"";
    if (save) wcsncpy(buf, util::widen(c4dfolder::startName("4DCASE_HUB_preset.zip")).c_str(), MAX_PATH - 1);
    OPENFILENAMEW of{};
    of.lStructSize = sizeof of;
    of.hwndOwner = (HWND)owner;
    of.lpstrTitle = save ? L"Export preset" : L"Import preset";
    of.lpstrFilter = L"4D CASE preset (*.zip)\0*.zip\0";
    of.lpstrDefExt = L"zip";
    of.lpstrFile = buf;
    of.nMaxFile = MAX_PATH;
    of.Flags = OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (!(save ? GetSaveFileNameW(&of) : GetOpenFileNameW(&of)) || (save && !c4dfolder::picked(util::narrow(buf)))) return {};
    return util::narrow(buf);
}

void MonitorApp::drawSettings() {
    if (!showSettings_) return;
    static c4dui::SettingsUi ui;
    if (ui.pages.empty()) {
        ui.rows = c4dui::RowIcon;
        ui.colorKeys = {"accent", "bg", "panel", "panel2", "border", "text", "textDim", "button", "buttonHover", "input", "error", "ok"};
        ui.pages = {{"General", [this] {
            c4dui::sectionTitle("START");
            ImGui::Checkbox("Open 4D CASE, CFD and RENDERING with the HUB", &openToolsAtStart_);
            c4dui::sectionTitle("TOOLS");
            int m = allApps_ ? 1 : 0;
            if (ImGui::RadioButton("Three boxes (1-1-1)", &m, 0) | ImGui::RadioButton("Every open app in one line", &m, 1)) { allApps_ = m == 1; ImGui::MarkIniSettingsDirty(); }
            c4dui::sectionTitle("CASE LIBRARY");
            ImGui::Checkbox("Only cases with results", &onlyResults_);
            if (ImGui::Button("Add a folder to search...")) { std::string d = _monFolderDialog(hwnd_); if (!d.empty()) library.addRoot(d); }
            ImGui::SameLine();
            if (ImGui::Button("Search the PC again")) library.rescan();
            c4dui::sectionTitle("QUEUE");
            ImGui::TextDisabled("%s", Collector::queueDir().c_str());
            if (ImGui::Button("Open the queue folder")) { util::makeDirs(Collector::queueDir()); openPath(Collector::queueDir()); }
        }}, {"Control", [this] { controlPage(); }}, {"Appearance", nullptr}, {"Colors", nullptr}, {"Panels", [this] {
            std::vector<c4dui::PanelRow> rows;
            for (auto& p : panels()) rows.push_back({p.label, p.show, p.level});
            if (c4dui::panelsPage(rows, [this] { layoutReset_ = true; })) ImGui::MarkIniSettingsDirty();
        }}, {"Keyboard", nullptr}, {"Presets", [this] {
            static c4dui::PresetUi p;
            if (!p.reset) {
                p.exportFile = [this] { const std::string f = presetDialog(hwnd_, true); if (!f.empty()) exportPreset(f); };
                p.importFile = [this] { const std::string f = presetDialog(hwnd_, false); if (!f.empty()) importPreset(f); };
                p.holds = "A preset holds settings, colors, shortcuts and the panel layout.";
                p.keeps = "The folders of the case library stay as they are.";
                p.reset = [this] {
                    c4dui::look().reset();
                    c4dui::look().uiScale = c4dui::snapScale(GetDpiForWindow((HWND)hwnd_) / 96.f);
                    openToolsAtStart_ = allApps_ = false;
                    onlyResults_ = layoutReset_ = true;
                    c4dui::touch();
                };
            }
            p.message = settingsMsg_;
            c4dui::presetsPage(p);
        }}};
        ui.commands = &commands();
        ui.page = "General";
    }
    if (!settingsPage_.empty()) { ui.page = settingsPage_; settingsPage_.clear(); }
    c4dui::settingsWindow(&showSettings_, ui);
}

// ---------------------------------------------------------------- pictures for the website: no PC name, no private folders or projects
void MonitorApp::makePublic() {
    auto hidden = [this](const std::string& s) {
        const std::string l = util::lower(s);
        for (auto& w : hideWords) if (!w.empty() && l.find(w) != std::string::npos) return true;
        return false;
    };
    auto path = [](std::string& p) {   // the folder of a project or of the runs, without what is above it
        const std::string l = util::lower(p);
        for (const char* k : {"\\projects\\", "\\runs\\"}) { const size_t i = l.find(k); if (i != std::string::npos) { p = "D:\\CFD" + p.substr(i); return; } }
        const size_t i = p.find_last_of('\\');
        if (i != std::string::npos) p = "D:\\CFD" + p.substr(i);
    };
    if (snap_) {
        auto s = std::make_shared<Snapshot>(*snap_);
        s->host = "THIS PC";
        s->jobs.erase(std::remove_if(s->jobs.begin(), s->jobs.end(), [&](const Job& j) { return hidden(j.name + " " + j.caseDir + " " + j.note + " " + j.logPath); }), s->jobs.end());
        for (auto& j : s->jobs) { path(j.caseDir); path(j.logPath); path(j.queueFile); path(j.runOutput); }
        snap_ = s;
    }
    if (lib_) {
        auto s = std::make_shared<LibrarySnapshot>(*lib_);
        s->cases.erase(std::remove_if(s->cases.begin(), s->cases.end(), [&](const CaseInfo& c) { return hidden(c.name + " " + c.path + " " + c.location); }), s->cases.end());
        for (auto& c : s->cases) { path(c.path); path(c.lastLog); if (!c.location.empty()) { c.location += "\\"; path(c.location); c.location.pop_back(); } }
        lib_ = s;
    }
    if (tools_) {
        auto s = std::make_shared<ToolsSnapshot>(*tools_);
        s->apps.erase(std::remove_if(s->apps.begin(), s->apps.end(), [&](const BackgroundApp& a) { return hidden(a.project + " " + a.document + " " + a.exe); }), s->apps.end());
        for (auto& a : s->apps) path(a.exe);
        tools_ = s;
    }
}
