// 4D CASE CFD - the app side of the local API (127.0.0.1:47420, answered on the UI thread) and the MCP panel
// (status, how to connect Claude, tools, recent calls, the other suite apps): the same panel as in every 4D CASE app.
#include "App.h"
#include "Api.h"
#include "Theme.h"
#include "Util.h"
#include <imgui_internal.h>
#include <nlohmann/json.hpp>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <chrono>

using nlohmann::json;
using util::fmt;

static const char* kApiHelp =
    "help                       this list\n"
    "snap {path,quality}        --offscreen copies only: the next drawn frame to a .jpg / .png (films)\n"
    "status                     app, case, run (steps, progress, time left) and key results\n"
    "case.get                   the case settings (4D CASE CFD JSON)\n"
    "results.get                coefficients (mean Cd, Cl, Cm, downforce, L/D), benchmark reference, time steps\n"
    "results.open {folder}      open the results of a run folder\n"
    "log.tail {lines}           the last lines of the STATUS & COMMAND log\n"
    "command {line}             a line of the command box, e.g. 'bench 1', 'u 60', 'cut y 0.2', 'stream', 'run' (queues when the PC is busy).\n"
    "                           'stop' and 'quit' are refused: stopping a run is left to the person.";

void App::startApi() {
    std::string err;
    if (!c4dui::control().mcp()) { log("Local API off: it needs Claude or an open source model and a work folder (SETTINGS > Control).", 1); return; }
    if (api_.start(apiPort, err)) log(fmt("Local API on 127.0.0.1:%d (4D CASE HUB, MCP).", apiPort));
    else log("Local API off: " + err, 1);
}

json App::apiStatus() {
    json j = {{"app", "4D CASE CFD"}, {"version", util::trim(util::readText(util::join(util::parent(util::exeDir()), "VERSION")))},
              {"case", model_.name}, {"benchmark", model_.bench.active ? model_.bench.label : ""},
              {"workspace", ws_ == Workspace::Setup ? "setup" : ws_ == Workspace::Mesh ? "mesh" : ws_ == Workspace::Solve ? "solve" : "results"},
              {"inlet_speed_m_s", model_.flow.U}, {"run_folder", runDir_}, {"queued", queuedRun_ >= 0}};
    if (pipeline_) {
        auto steps = pipeline_->steps();
        json st = json::array();
        for (auto& s : steps)
            st.push_back({{"id", s.id}, {"title", s.title},
                          {"state", s.state == StepState::Done ? "done" : s.state == StepState::Running ? "running" : s.state == StepState::Failed ? "failed"
                                    : s.state == StepState::Skipped ? "skipped" : "to come"}});
        int cur = pipeline_->currentStep();
        j["run"] = {{"running", pipeline_->running()}, {"finished", pipeline_->finished()}, {"elapsed", util::fmtDuration(pipeline_->elapsed())}, {"steps", st}};
        if (cur >= 0 && cur < (int)steps.size()) {
            double end = pipeline_->planEnd(steps[cur].id), t = pipeline_->residuals().simTime;
            j["run"]["step"] = steps[cur].title;
            if (end > 0) j["run"]["progress_percent"] = std::round(std::min(1.0, t / end) * 1000) / 10;
        }
    }
    {
        std::string ft = streamFollow_ ? nearestFieldTime(results_.surfaceTime) : streamTime_;
        j["stream"] = {{"busy", streaming_}, {"shown", streamShown_}, {"wanted", streamAppliedFunc_.empty() ? std::string() : streamAppliedFunc_ + "@" + ft},
                       {"ready", !streaming_ && !streamAppliedFunc_.empty() && streamShown_ == streamAppliedFunc_ + "@" + ft}};
        j["display"] = {{"geometry", geoDisplayName(geoDisplay_)}, {"mesh_available", meshSurfGpu_.vao != 0},
                        {"mesh_points", meshSurf_.pts.size()}, {"mesh_edges", meshSurf_.edges.size() / 2},
                        {"domain_available", domainAvailable()}, {"domain_ground", meshFloorGpu_.vao != 0}, {"domain_cutting", domainJobOn_},
                        {"background", {{"mode", c4dui::look().bgMode == 0 ? "default" : c4dui::look().bgMode == 1 ? "solid" : "gradient"},
                                        {"top", {renderer_.bgTop.x, renderer_.bgTop.y, renderer_.bgTop.z}},
                                        {"bottom", {renderer_.bgBottom.x, renderer_.bgBottom.y, renderer_.bgBottom.z}}}}};
        // where things are on screen (px, UI scale included): films composite the viewport into earlier footage
        j["viewport_rect"] = {vpOrigin_.x, vpOrigin_.y, vpSize_.x, vpSize_.y};
        if (ImGuiWindow* sw = ImGui::FindWindowByName("STATUS & COMMAND"); sw && showStatus_ && (sw->Active || sw->WasActive))
            j["status_rect"] = {sw->Pos.x, sw->Pos.y, sw->Size.x, sw->Size.y};
        j["camera"] = {{"yaw", cam_.yaw}, {"pitch", cam_.pitch}, {"distance", cam_.distance}, {"target", {cam_.target.x, cam_.target.y, cam_.target.z}}, {"ortho", cam_.ortho}};
    }
    if (summary_.valid)
        j["key_results"] = {{"Cl", summary_.Cl}, {"Cd", summary_.Cd}, {"Cm", summary_.Cm}, {"downforce_N", summary_.downforce}, {"L_over_D", summary_.ClCd()},
                            {"averaged", summary_.les ? "LES time mean" : "RANS, last 20 % of iterations"}};
    return j;
}

// every frame: answer the API requests that arrived
void App::snapDone(bool ok) {
    if (!snapReq_) return;
    json reply = ok ? json{{"result", {{"saved", snapPath_}}}} : json{{"error", {{"code", -32000}, {"message", "could not write " + snapPath_}}}};
    api_.answer(snapReq_, reply.dump(-1, ' ', false, json::error_handler_t::replace));
    snapReq_.reset();
    snapPath_.clear();
}

void App::apiPump() {
    for (auto& r : api_.pending()) {
        auto t0 = std::chrono::steady_clock::now();
        json p = json::parse(r->params, nullptr, false);
        if (!p.is_object()) p = json::object();
        json reply;
        std::string m = r->method;
        try {
            if (m == "snap") {   // offscreen films: the next drawn frame to {path} (.jpg or .png), answered once written
                if (!offscreen) throw std::runtime_error("snap works in an --offscreen copy only");
                if (snapReq_) throw std::runtime_error("a snap is already waiting");
                snapPath_ = p.value("path", "");
                if (snapPath_.empty()) throw std::runtime_error("path is required");
                try { snapPath_ = c4dfolder::target(snapPath_); } catch (...) { snapPath_.clear(); throw; }
                snapQuality_ = std::max(50, std::min(100, p.value("quality", 95)));
                snapWait_ = 0;
                snapReq_ = r;
                continue;
            }
            if (m == "help") reply["result"] = kApiHelp;
            else if (m == "status") reply["result"] = apiStatus();
            else if (m == "case.get") reply["result"] = json::parse(model_.toJson(), nullptr, false);
            else if (m == "results.get") {
                json j = apiStatus().value("key_results", json::object());
                j["run_folder"] = runDir_;
                j["time_step_shown"] = results_.surfaceTime;
                j["time_steps"] = results_.surfaceTimes();
                if (model_.bench.active) j["benchmark"] = {{"label", model_.bench.label}, {"source", model_.bench.source}, {"Cd", model_.bench.Cd}, {"Cl", model_.bench.Cl}};
                reply["result"] = j;
            } else if (m == "results.open") {
                std::string f = p.value("folder", "");
                if (!util::dirExists(f)) throw std::runtime_error("no such folder: " + f);
                openResultsDir(f);
                reply["result"] = "opened " + f;
            } else if (m == "log.tail") {
                int n = std::max(1, std::min(500, p.value("lines", 40)));
                json lines = json::array();
                for (size_t i = log_.size() > (size_t)n ? log_.size() - n : 0; i < log_.size(); ++i) lines.push_back(log_[i].time + "  " + log_[i].text);
                reply["result"] = lines;
            } else if (m == "command") {
                std::string line = util::trim(p.value("line", ""));
                std::string w0 = util::lower(line.substr(0, line.find(' ')));
                if (line.empty()) throw std::runtime_error("line is required");
                if (w0 == "stop" || w0 == "quit" || w0 == "exit") throw std::runtime_error("refused: stopping or closing is left to the person");
                if (w0 == "lesrun" || w0 == "casedir") if (line.size() > w0.size()) line = w0 + " " + c4dfolder::target(util::trim(line.substr(w0.size())));
                size_t before = log_.size();
                preflightInteractive_ = false;   // a remote "run" queues instead of opening a dialog
                execCommand(line);
                preflightInteractive_ = true;
                json lines = json::array();
                for (size_t i = std::min(before, log_.size()); i < log_.size(); ++i) lines.push_back(log_[i].text);
                reply["result"] = {{"done", line}, {"log", lines}, {"ok", commandFault_.empty()}};
                if (!commandFault_.empty()) { reply["result"].erase("done"); reply["result"]["error"] = commandFault_; }
            } else throw std::runtime_error("unknown method '" + m + "' (try help)");
        } catch (std::exception& e) {
            reply = {{"error", {{"code", -32000}, {"message", e.what()}}}};
        }
        int ms = (int)std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        bool ok = !reply.contains("error");
        // an offscreen film copy sends thousands of calls: they stay out of the person's MCP call log
        if (!offscreen) cfdLogCall("API 127.0.0.1:47420", m, p.dump(), ok, ms, ok ? "" : reply["error"].value("message", ""));
        api_.answer(r, reply.dump(-1, ' ', false, json::error_handler_t::replace));
        mcpReadAt_ = -100;   // show the call right away
    }
}

namespace {
void section(const char* t) {
    ImGui::Spacing();
    ImGui::PushFont(theme::fontBold);
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
    ImGui::TextUnformatted(t);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}
bool processRunning(const char* exeLower) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe{sizeof(pe)};
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &pe); ok && !found; ok = Process32NextW(snap, &pe)) found = util::lower(util::narrow(pe.szExeFile)) == exeLower;
    CloseHandle(snap);
    return found;
}
}  // namespace

// the other suite apps, probed off the UI thread every 3 s
void App::probeOtherApps() {
    if (appsProbe_.valid() && appsProbe_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    if (appsProbe_.valid()) otherApps_ = appsProbe_.get();
    if (ImGui::GetTime() - appsProbedAt_ < 3) return;
    appsProbedAt_ = ImGui::GetTime();
    appsProbe_ = std::async(std::launch::async, [] {
        std::vector<OtherApp> v = {{"4D CASE HUB", "4d case hub.exe", 0}, {"4D CASE", "4dcase.exe", 47400}, {"4D CASE RENDERING", "4dcase_rendering.exe", 47410}};
        for (auto& a : v) {
            a.running = processRunning(a.exe.c_str());
            a.apiUp = a.port > 0 && a.running && portAnswers(a.port, 250);
        }
        return v;
    });
}

void App::drawMcpPanel() {
    if (!showMcp_) return;
    if (ImGuiWindow* r = ImGui::FindWindowByName("OPENFOAM LOG")) if (r->DockId) ImGui::SetNextWindowDockID(r->DockId, ImGuiCond_FirstUseEver);
    if (mcpFocus_ && frameNo_ > 3) { ImGui::SetNextWindowFocus(); mcpFocus_ = false; }
    if (!ImGui::Begin("MCP", &showMcp_)) { ImGui::End(); return; }
    float fs = ImGui::GetFontSize();
    if (ImGui::GetTime() - mcpReadAt_ > 2) {   // what the MCP server processes and the API wrote
        mcpReadAt_ = ImGui::GetTime();
        mcpClients_ = util::readText(util::join(cfdMcpDataDir(), "mcp_clients.json"));
        mcpCalls_.clear();
        auto lines = util::split(util::readText(util::join(cfdMcpDataDir(), "mcp_calls.jsonl")), '\n');
        for (size_t i = lines.size() > 60 ? lines.size() - 60 : 0; i < lines.size(); ++i)
            if (!util::trim(lines[i]).empty()) mcpCalls_.insert(mcpCalls_.begin(), lines[i]);
    }
    probeOtherApps();
    // ---- status
    json clients = json::parse(mcpClients_, nullptr, false);
    int connected = 0;
    std::string who;
    if (clients.is_object())
        for (auto& [k, c] : clients.items()) {
            if (!c.value("connected", false)) continue;
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)c.value("pid", 0));
            if (!h) continue;
            CloseHandle(h);
            ++connected;
            std::string since = c.value("since", std::string(""));
            who += (who.empty() ? "" : ", ") + c.value("client", std::string("client")) + " (since " + (since.size() >= 16 ? since.substr(11, 5) : since) + ")";
        }
    ImGui::PushFont(theme::fontBig);
    ImGui::TextUnformatted("4D CASE CFD");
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
    ImGui::TextWrapped("MCP server built into this exe (stdio). It reads saved runs and their results, and drives the open app through its local API "
                       "(127.0.0.1:%d, %s): case, results, command box. It never stops a run or deletes files.",
                       kCfdApiPort, api_.listening() ? "listening" : "off");
    ImGui::PopStyleColor();
    // ---- connect
    section("CONNECT");
    ImGui::TextWrapped("%s", c4dui::control().mode == "open" ? "An open source model on this computer controls the app." : c4dui::control().mode == "claude" ? "Claude controls the app." : "Manual control: the local server is off.");
    if (ImGui::Button("SETTINGS > Control...")) { settingsUi_.page = "Control"; showSettings_ = true; }
    // ---- tools
    section(fmt("TOOLS (%d)", (int)cfdMcpTools().size()).c_str());
    for (auto& t : cfdMcpTools()) {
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
    if (mcpCalls_.empty()) ImGui::TextDisabled("None yet. Each call of Claude, an open source model or the HUB appears here.");
    else if (ImGui::BeginTable("##calls", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable,
                               ImVec2(0, std::min((float)mcpCalls_.size() + 1.5f, 12.f) * ImGui::GetTextLineHeightWithSpacing()))) {
        ImGui::TableSetupColumn("TIME", ImGuiTableColumnFlags_WidthFixed, fs * 4);
        ImGui::TableSetupColumn("TOOL", ImGuiTableColumnFlags_WidthFixed, fs * 8);
        ImGui::TableSetupColumn("MS", ImGuiTableColumnFlags_WidthFixed, fs * 3.5f);
        ImGui::TableSetupColumn("ARGUMENTS", ImGuiTableColumnFlags_WidthFixed, fs * 30);
        ImGui::PushFont(theme::fontSmall);
        ImGui::TableHeadersRow();
        ImGui::PopFont();
        for (auto& line : mcpCalls_) {
            json c = json::parse(line, nullptr, false);
            if (!c.is_object()) continue;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            std::string t = c.value("time", std::string(""));
            ImGui::TextDisabled("%s", t.size() >= 16 ? t.substr(11, 5).c_str() : t.c_str());
            ImGui::TableNextColumn();
            bool ok = c.value("ok", true);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ok ? theme::kText : theme::kBad), "%s", c.value("tool", std::string("")).c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s%s", c.value("client", std::string("")).c_str(), ok ? "" : ("\n" + c.value("error", std::string(""))).c_str());
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%d", c.value("ms", 0));
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", c.value("args", std::string("")).c_str());
        }
        ImGui::EndTable();
    }
    if (ImGui::SmallButton("Open the call log")) {
        std::string f = util::join(cfdMcpDataDir(), "mcp_calls.jsonl");
        if (!util::fileExists(f)) util::writeText(f, "");
        ShellExecuteW(nullptr, L"open", util::widen(f).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    // ---- the other apps
    section("OTHER APPS");
    for (auto& a : otherApps_) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        dl->AddCircleFilled(ImVec2(p.x + fs * 0.4f, p.y + fs * 0.6f), fs * 0.24f, a.apiUp ? theme::kGood : a.running ? theme::kWarn : theme::kTextDim);
        ImGui::Dummy(ImVec2(fs, fs));
        ImGui::SameLine();
        ImGui::Text("%s", a.title.c_str());
        ImGui::SameLine();
        if (a.port == 0) ImGui::TextDisabled("%s", a.running ? "running (MCP: its own --mcp server)" : "not running");
        else ImGui::TextDisabled("port %d  -  %s", a.port, a.apiUp ? "API answers" : a.running ? "running, API off" : "not running");
    }
    if (otherApps_.empty()) ImGui::TextDisabled("checking...");
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
    ImGui::TextWrapped("The HUB reaches this app through its API on port %d (tool_call). Each app has its own MCP panel and server.", kCfdApiPort);
    ImGui::PopStyleColor();
    ImGui::End();
}
