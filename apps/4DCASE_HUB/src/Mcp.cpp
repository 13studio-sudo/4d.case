#include "Mcp.h"
#include "C4dSuite.h"
#include "Collector.h"
#include "Library.h"
#include "Tools.h"
#include "app/Util.h"
#include <nlohmann/json.hpp>
#include <winsock2.h>
#include <ws2tcpip.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>

namespace fs = std::filesystem;
using nlohmann::json;
using util::fmt;

std::string mcpDataDir() {
    return hubDataDir();
}

const std::vector<McpToolDoc>& mcpTools() {
    static const std::vector<McpToolDoc> t = {
        {"hub_status", "Overview of the 4D CASE suite on this computer: which tools are installed / running / answering on their API port, CPU, memory, solver cores in use, how many runs are running or queued."},
        {"list_runs", "Every OpenFOAM / 4D CASE CFD run: running, queued (planned) and finished, with case folder, solver, current stage, progress, cores, time left and finish time."},
        {"run_details", "One run in detail: its stages (block mesh, decompose, snappyHexMesh, ..., solver) with state and duration, progress, Courant number, residuals and the latest log lines. 'case' = case folder or part of the run name."},
        {"list_cases", "The case library: every CFD case folder found on this computer (also finished and old ones), newest first, with size, solver, time steps and state. Optional 'search' text and 'limit'."},
        {"case_info", "Summary of one case folder (solver, end time, time steps, processors, cells, results in postProcessing, logs, size) and its top-level files and folders."},
        {"storage", "Disk space used by every CFD case and in total, per drive, largest first."},
        {"add_planned_task", "Put a planned computing task in the run queue so it shows in the HUB before it starts (id, name, case folder, solver, cores, order, est_hours, note). It does not start anything."},
        {"launch_tool", "Start one of the suite's apps: '4dcase' (modeler), 'cfd' (4D CASE CFD) or 'render' (4D CASE RENDERING)."},
        {"tool_call", "Run a command in another suite app through its local API: tool '4dcase' (port 47400), 'cfd' (4D CASE CFD, port 47420) or 'render' (port 47410), a method (e.g. 'help', 'status', 'scene.get') and params. Use method 'help' first to list the app's commands."},
    };
    return t;
}

static json schemaFor(const std::string& n) {
    auto obj = [](json props, std::vector<std::string> req = {}) {
        json s = {{"type", "object"}, {"properties", props}};
        if (!req.empty()) s["required"] = req;
        return s;
    };
    json str = {{"type", "string"}}, num = {{"type", "number"}};
    if (n == "list_runs") return obj({{"state", {{"type", "string"}, {"enum", {"all", "running", "queued", "finished"}}}}});
    if (n == "run_details") return obj({{"case", str}}, {"case"});
    if (n == "list_cases") return obj({{"search", str}, {"limit", num}});
    if (n == "case_info") return obj({{"path", str}}, {"path"});
    if (n == "add_planned_task")
        return obj({{"id", str}, {"name", str}, {"case", str}, {"solver", str}, {"cores", num}, {"order", num}, {"est_hours", num}, {"note", str}}, {"id", "name", "case"});
    if (n == "launch_tool") return obj({{"tool", {{"type", "string"}, {"enum", {"4dcase", "cfd", "render"}}}}}, {"tool"});
    if (n == "tool_call") return obj({{"tool", {{"type", "string"}, {"enum", {"4dcase", "cfd", "render"}}}}, {"method", str}, {"params", {{"type", "object"}}}}, {"tool", "method"});
    return obj(json::object());
}

// ---------------------------------------------------------------- the suite tools' local JSON-RPC (one line per message)
std::string toolRpc(int port, const std::string& method, const std::string& paramsJson, std::string& err, int timeoutMs) {
    static bool wsa = false;
    if (!wsa) { WSADATA w; WSAStartup(MAKEWORD(2, 2), &w); wsa = true; }
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) { err = "no socket"; return ""; }
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    DWORD to = (DWORD)timeoutMs;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof to);
    if (connect(s, (sockaddr*)&a, sizeof a) != 0) { closesocket(s); err = fmt("nothing answers on 127.0.0.1:%d (is the app running, with its API / MCP on?)", port); return ""; }
    std::string msg = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":" + json(method).dump() + ",\"params\":" + (paramsJson.empty() ? "{}" : paramsJson) + "}\n";
    send(s, msg.data(), (int)msg.size(), 0);
    std::string buf;
    char b[65536];
    while (buf.find('\n') == std::string::npos) {
        int n = recv(s, b, sizeof b, 0);
        if (n <= 0) break;
        buf.append(b, n);
        if (buf.size() > (64u << 20)) break;
    }
    closesocket(s);
    size_t nl = buf.find('\n');
    if (nl == std::string::npos) { err = "no answer (timeout)"; return ""; }
    return buf.substr(0, nl);
}

// ---------------------------------------------------------------- tools
namespace {
std::string jstate(JobState s) { std::string r = stateName(s); for (auto& c : r) c = (char)tolower((unsigned char)c); return r; }

json jobJson(const Job& j, bool full) {
    json r = {{"name", j.name}, {"state", jstate(j.state)}, {"case", j.caseDir}, {"solver", j.solver}, {"stage", j.step}, {"cores", j.cores},
              {"started_by", j.source}, {"queue_id", j.id}};
    if (j.t >= 0) r["time"] = j.t;
    if (j.tEnd > 0) r["end_time"] = j.tEnd;
    if (j.progress() >= 0) r["progress_percent"] = std::round(j.progress() * 1000) / 10;
    if (j.eta >= 0) r["time_left"] = util::fmtDuration(j.eta) + (j.stepOnlyEta ? " (this stage)" : "");
    if (j.planEnd > 0) r["finishes"] = fmtClock((int64_t)j.planEnd);
    if (j.elapsed >= 0) r["elapsed"] = util::fmtDuration(j.elapsed);
    if (j.secPerStep > 0) r["seconds_per_step"] = std::round(j.secPerStep * 10) / 10;
    if (full) {
        json st = json::array();
        for (auto& s : j.stages)
            st.push_back({{"title", s.title}, {"state", s.state == StageState::Done ? "done" : s.state == StageState::Running ? "running" : s.state == StageState::Failed ? "failed" : "to come"},
                          {"seconds", s.t0 && s.t1 ? (long long)(s.t1 - s.t0) : 0}, {"log", s.log}});
        r["stages"] = st;
        if (j.courantMax >= 0) r["courant_max"] = j.courantMax;
        json res = json::object();
        for (auto& p : j.resid) res[p.first] = p.second;
        r["residuals"] = res;
        r["log"] = j.logPath;
        size_t n = j.tail.size(), b = n > 40 ? n - 40 : 0;
        r["log_tail"] = std::vector<std::string>(j.tail.begin() + b, j.tail.end());
        if (!j.note.empty()) r["note"] = j.note;
        if (!j.fatalMsg.empty()) r["error"] = j.fatalMsg;
    }
    return r;
}

json readSummaries() {   // written by the HUB's case library after each scan
    json j = json::parse(util::readText(util::join(mcpDataDir(), "cases_summary.json")), nullptr, false);
    return j.is_array() ? j : json::array();
}

json callTool(const std::string& name, const json& a) {
    if (name == "hub_status" || name == "list_runs" || name == "run_details") {
        Collector c;
        c.collectOnce();
        auto s = c.snapshot();
        if (name == "hub_status") {
            Tools t;
            t.collectOnce();
            json tools = json::array();
            if (auto ts = t.snapshot())
                for (auto& x : ts->tools)
                    tools.push_back({{"id", x.id}, {"title", x.title}, {"installed", !x.launcher.empty()}, {"version", x.version}, {"running", x.running},
                                     {"api_port", x.port}, {"api_answers", x.apiUp}, {"exe", x.launcher}});
            json bg = json::array(), open = json::array();
            if (auto ts = t.snapshot())
                for (auto& x : ts->apps)
                    (x.window ? open : bg).push_back({{"tool", x.id}, {"title", x.title}, {"version", x.version}, {"project", x.project}, {"document", x.document}, {"pid", x.pid}, {"ports", x.ports},
                                  {"memory_gb", std::round(x.memGB * 10) / 10}, {"cpu_percent", std::round(x.cpuPct)}, {"started", fmtClock(x.started)}, {"picture", x.picture}, {"exe", x.exe}});
            int run = 0, q = 0, cores = 0;
            for (auto& j : s->jobs) { run += j.state == JobState::Running; q += j.state == JobState::Queued; if (j.live) cores += j.cores; }
            return {{"pc", s->host}, {"cpu_percent", std::round(s->cpuPct)}, {"memory_free_gb", std::round(s->ramFreeGB * 10) / 10},
                    {"memory_total_gb", std::round(s->ramTotalGB)}, {"cores", s->physicalCores}, {"solver_cores_in_use", cores},
                    {"runs_running", run}, {"runs_queued", q}, {"tools", tools}, {"open_apps", open}, {"background_apps", bg}, {"queue_folder", s->queueDir}};
        }
        if (name == "list_runs") {
            std::string f = a.value("state", "all");
            json r = json::array();
            for (auto& j : s->jobs) {
                bool fin = j.state == JobState::Done || j.state == JobState::Failed || j.state == JobState::Cancelled;
                if ((f == "running" && j.state != JobState::Running) || (f == "queued" && j.state != JobState::Queued) || (f == "finished" && !fin)) continue;
                r.push_back(jobJson(j, false));
            }
            return r;
        }
        std::string k = util::lower(a.value("case", ""));
        for (auto& j : s->jobs)
            if (!k.empty() && (util::lower(j.caseDir) == k || util::lower(j.name).find(k) != std::string::npos || util::lower(j.caseDir).find(k) != std::string::npos))
                return jobJson(j, true);
        throw std::runtime_error("no run matches '" + a.value("case", "") + "' (list_runs shows them)");
    }
    if (name == "list_cases") {
        std::string q = util::lower(a.value("search", ""));
        int lim = (int)a.value("limit", 50.0);
        json r = json::array();
        for (auto& c : readSummaries()) {
            std::string hay = util::lower(c.value("path", "") + " " + c.value("app", "") + " " + c.value("kind", ""));
            if (!q.empty() && hay.find(q) == std::string::npos) continue;
            r.push_back(c);
            if ((int)r.size() >= lim) break;
        }
        return r;
    }
    if (name == "case_info") {
        std::string p = a.value("path", "");
        CaseInfo c = summarizeCase(p);
        if (!c.exists) throw std::runtime_error("not an OpenFOAM case folder (no system\\ inside): " + p);
        json items = json::array();
        std::error_code ec;
        for (fs::directory_iterator it(fs::path(util::widen(p)), ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code e2;
            items.push_back(util::narrow(it->path().filename().wstring()) + (it->is_directory(e2) ? "\\" : ""));
            if (items.size() > 300) break;
        }
        return {{"path", c.path}, {"kind", c.kind}, {"application", c.app}, {"end_time", c.endTime}, {"time_steps", c.nTimes}, {"latest_time", c.latestTime},
                {"processors", c.nProcs}, {"cells", c.cells}, {"post_processing", c.post}, {"logs", c.nLogs}, {"last_log", c.lastLog},
                {"finished", c.ended}, {"failed", c.failed}, {"modified", fmtClock(c.modified)}, {"contents", items}};
    }
    if (name == "storage") {
        json all = readSummaries();
        std::vector<json> v(all.begin(), all.end());
        std::sort(v.begin(), v.end(), [](const json& x, const json& y) { return x.value("bytes", 0.0) > y.value("bytes", 0.0); });
        double total = 0;
        json per = json::object(), list = json::array();
        for (auto& c : v) {
            double b = c.value("bytes", 0.0);
            total += b;
            std::string d = c.value("path", "?").substr(0, 1);
            per[d] = per.value(d, 0.0) + b / 1073741824.0;
            list.push_back({{"case", c.value("path", "")}, {"gb", std::round(b / 1073741824.0 * 100) / 100}});
        }
        return {{"total_gb", std::round(total / 1073741824.0 * 10) / 10}, {"cases", list.size()}, {"per_drive_gb", per}, {"largest_first", list}};
    }
    if (name == "add_planned_task") {
        std::string id = a.value("id", "");
        for (char c : id) if (!(isalnum((unsigned char)c) || c == '_' || c == '-')) throw std::runtime_error("id: letters, digits, _ and - only");
        std::string dir = Collector::queueDir();
        util::makeDirs(dir);
        time_t t = time(nullptr);
        tm lt{};
        localtime_s(&lt, &t);
        char b[32];
        strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", &lt);
        json q = {{"id", id}, {"name", a.value("name", id)}, {"case", a.value("case", "")}, {"state", "queued"}, {"submitted", b}, {"plan", "claude"}};
        for (const char* k : {"solver", "note"}) if (a.contains(k)) q[k] = a[k];
        for (const char* k : {"cores", "order", "est_hours"}) if (a.contains(k)) q[k] = a[k];
        if (!util::writeText(util::join(dir, id + ".json"), q.dump(4))) throw std::runtime_error("cannot write the queue folder " + dir);
        return {{"queued", id}, {"file", util::join(dir, id + ".json")}};
    }
    if (name == "launch_tool") {
        Tools t;
        t.collectOnce();
        std::string id = a.value("tool", "");
        if (auto ts = t.snapshot())
            for (auto& x : ts->tools)
                if (x.id == id) {
                    if (x.running) return {{"already_running", x.title}};
                    std::string msg;
                    bool ok = t.launch(x, msg);
                    if (!ok) throw std::runtime_error(msg);
                    return {{"started", x.title}, {"exe", x.launcher}};
                }
        throw std::runtime_error("unknown tool: " + id);
    }
    if (name == "tool_call") {
        std::string tool = a.value("tool", "");
        int port = tool == "4dcase" ? 47400 : tool == "render" ? 47410 : tool == "cfd" ? 47420 : 0;
        if (!port) throw std::runtime_error("tool must be '4dcase', 'cfd' or 'render'");
        std::string err;
        std::string resp = toolRpc(port, a.value("method", "help"), a.contains("params") ? a["params"].dump() : "{}", err);
        if (resp.empty()) throw std::runtime_error(err);
        json r = json::parse(resp, nullptr, false);
        if (r.is_discarded()) return resp;
        if (r.contains("error")) throw std::runtime_error(r["error"].value("message", r["error"].dump()));
        return r.value("result", json());
    }
    throw std::runtime_error("unknown tool: " + name);
}

void writeLine(HANDLE out, const json& j) {
    std::string s = j.dump(-1, ' ', false, json::error_handler_t::replace) + "\n";
    DWORD w = 0;
    WriteFile(out, s.data(), (DWORD)s.size(), &w, nullptr);
    FlushFileBuffers(out);
}
std::string now() {
    time_t t = time(nullptr);
    tm lt{};
    localtime_s(&lt, &t);
    char b[32];
    strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", &lt);
    return b;
}
}  // namespace

int runMcpServer() {
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    c4dfolder::setApp("4DCASE_HUB", util::exeDir());
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!in || in == INVALID_HANDLE_VALUE || !out || out == INVALID_HANDLE_VALUE) return 2;
    std::string dir = mcpDataDir();
    std::string clientsFile = util::join(dir, "mcp_clients.json"), callsFile = util::join(dir, "mcp_calls.jsonl");
    std::string client = "unknown client", started = now();
    DWORD pid = GetCurrentProcessId();
    auto heartbeat = [&](bool connected, int calls) {   // one entry per server process
        json all = json::parse(util::readText(clientsFile), nullptr, false);
        if (!all.is_object()) all = json::object();
        all[std::to_string(pid)] = {{"client", client}, {"pid", pid}, {"since", started}, {"last", now()}, {"connected", connected}, {"calls", calls}};
        for (auto it = all.begin(); it != all.end();) {   // forget servers that are gone
            DWORD p = (DWORD)std::stoul(it.key());
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p);
            bool alive = h != nullptr;
            if (h) CloseHandle(h);
            if (!alive && p != pid) it = all.erase(it); else ++it;
        }
        util::writeText(clientsFile, all.dump(2));
    };
    int calls = 0;
    heartbeat(true, 0);
    std::string buf;
    char b[65536];
    DWORD got = 0;
    while (ReadFile(in, b, sizeof b, &got, nullptr) && got > 0) {
        buf.append(b, got);
        size_t nl;
        while ((nl = buf.find('\n')) != std::string::npos) {
            std::string line = buf.substr(0, nl);
            buf.erase(0, nl + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.find_first_not_of(" \t") == std::string::npos) continue;
            json m = json::parse(line, nullptr, false);
            if (m.is_discarded() || !m.is_object()) { writeLine(out, {{"jsonrpc", "2.0"}, {"id", nullptr}, {"error", {{"code", -32700}, {"message", "parse error"}}}}); continue; }
            std::string method = m.contains("method") && m["method"].is_string() ? m["method"].get<std::string>() : std::string();
            bool hasId = m.contains("id");
            json id = hasId ? m["id"] : json();
            json p = m.value("params", json::object());
            if (!p.is_object()) p = json::object();
            if (method == "initialize") {
                if (p.contains("clientInfo") && p["clientInfo"].is_object()) client = p["clientInfo"].value("name", client) + " " + p["clientInfo"].value("version", "");
                heartbeat(true, calls);
                writeLine(out, {{"jsonrpc", "2.0"}, {"id", id}, {"result", {{"protocolVersion", p.value("protocolVersion", "2024-11-05")},
                    {"capabilities", {{"tools", json::object()}}}, {"serverInfo", {{"name", "4dcase-hub"}, {"version", MONITOR_VERSION}}},
                    {"instructions", "4D CASE HUB: the dashboard of the 4D CASE suite (4D CASE modeler, 4D CASE CFD, 4D CASE RENDERING). "
                                     "Start with hub_status. Runs: list_runs / run_details. Cases on this computer: list_cases / case_info / storage. "
                                     "Other apps: launch_tool, then tool_call with method 'help'. Nothing here stops a run or deletes files; "
                                     "stopping is done by the person in the HUB."}}}});
            } else if (method == "tools/list") {
                json tl = json::array();
                for (auto& t : mcpTools()) tl.push_back({{"name", t.name}, {"description", t.description}, {"inputSchema", schemaFor(t.name)}});
                writeLine(out, {{"jsonrpc", "2.0"}, {"id", id}, {"result", {{"tools", tl}}}});
            } else if (method == "tools/call") {
                std::string tn = p.contains("name") && p["name"].is_string() ? p["name"].get<std::string>() : std::string();
                json args = p.value("arguments", json::object());
                if (!args.is_object()) args = json::object();      // some models send null for "no arguments"
                auto t0 = std::chrono::steady_clock::now();
                json result;
                bool ok = true;
                std::string text;
                try {
                    const json set = json::parse(util::readText(util::join(hubDataDir(), "settings.json")), nullptr, false);   // read each time: the person may change it
                    c4dui::control().fromJson(set);
                    if (c4dui::control().mode == "manual") throw std::runtime_error("4D CASE HUB is set to manual control. The person can change it in SETTINGS > Control.");
                    if (!c4dui::control().mcp()) throw std::runtime_error("4D CASE HUB needs a work folder first. The person chooses Claude or an open source model and a folder in SETTINGS > Control.");
                    json r = callTool(tn, args);
                    text = r.is_string() ? r.get<std::string>() : r.dump(2, ' ', false, json::error_handler_t::replace);
                } catch (std::exception& e) {
                    ok = false;
                    text = e.what();
                }
                double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                writeLine(out, {{"jsonrpc", "2.0"}, {"id", id}, {"result", {{"content", {{{"type", "text"}, {"text", text}}}}, {"isError", !ok}}}});
                ++calls;
                std::string argsS = args.dump(-1, ' ', false, json::error_handler_t::replace);
                if (argsS.size() > 300) argsS = argsS.substr(0, 300) + "...";
                json rec = {{"time", now()}, {"client", client}, {"tool", tn}, {"args", argsS}, {"ok", ok}, {"ms", (int)ms}};
                if (!ok) rec["error"] = text.substr(0, 300);
                FILE* f = _wfopen(util::widen(callsFile).c_str(), L"ab");
                if (f) { std::string s = rec.dump(-1, ' ', false, json::error_handler_t::replace) + "\n"; fwrite(s.data(), 1, s.size(), f); fclose(f); }
                heartbeat(true, calls);
            } else if (method == "ping") {
                writeLine(out, {{"jsonrpc", "2.0"}, {"id", id}, {"result", json::object()}});
            } else if (hasId) {
                writeLine(out, {{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", -32601}, {"message", "method not found: " + method}}}});
            }
        }
    }
    heartbeat(false, calls);
    return 0;
}
