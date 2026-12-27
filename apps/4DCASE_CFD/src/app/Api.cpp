// 4D CASE CFD - local JSON-RPC API (127.0.0.1:47420) and the stdio MCP server.
#include "Api.h"
#include "Util.h"
#include "../case/CaseModel.h"
#include "../post/Results.h"
#include "Settings.h"
#include "../ui3d/C4dSuite.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <nlohmann/json.hpp>
#include <chrono>
#include <ctime>

using nlohmann::json;
using util::fmt;

static void wsaInit() {
    static bool done = false;
    if (!done) { WSADATA w; WSAStartup(MAKEWORD(2, 2), &w); done = true; }
}

static std::string nowText() {
    time_t t = time(nullptr);
    tm lt{};
    localtime_s(&lt, &t);
    char b[32];
    strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", &lt);
    return b;
}

// ================================================================ API server
bool ApiServer::start(int port, std::string& err) {
    wsaInit();
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) { err = "no socket"; return false; }
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // local connections only
    BOOL excl = TRUE;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&excl, sizeof excl);
    if (bind(s, (sockaddr*)&a, sizeof a) != 0 || listen(s, SOMAXCONN) != 0) {
        closesocket(s);
        err = fmt("port %d is in use (another 4D CASE CFD is running?)", port);
        return false;
    }
    listen_ = (uintptr_t)s;
    listening_ = true;
    thread_ = std::thread([this] { acceptLoop(); });
    return true;
}

void ApiServer::stop() {
    stop_ = true;
    if (listening_) { closesocket((SOCKET)listen_); listening_ = false; }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void ApiServer::acceptLoop() {
    while (!stop_) {
        SOCKET c = accept((SOCKET)listen_, nullptr, nullptr);
        if (c == INVALID_SOCKET) { if (stop_) break; std::this_thread::sleep_for(std::chrono::milliseconds(50)); continue; }      // one caller that gave up may not end the server
        std::thread([this, c] { serve((uintptr_t)c); }).detach();
    }
}

// one connection: requests line by line until the client closes it
void ApiServer::serve(uintptr_t sock) {
    SOCKET s = (SOCKET)sock;
    std::string buf;
    char b[65536];
    while (!stop_) {
        size_t nl;
        while ((nl = buf.find('\n')) == std::string::npos) {
            int n = recv(s, b, sizeof b, 0);
            if (n <= 0 || stop_) { closesocket(s); return; }
            buf.append(b, n);
            if (buf.size() > (16u << 20)) { closesocket(s); return; }
        }
        std::string line = buf.substr(0, nl);
        buf.erase(0, nl + 1);
        json m = json::parse(line, nullptr, false);
        json id = m.is_object() && m.contains("id") ? m["id"] : json();
        json out = {{"jsonrpc", "2.0"}, {"id", id}};
        if (!m.is_object() || !m.contains("method") || !m["method"].is_string()) out["error"] = {{"code", -32700}, {"message", "parse error"}};
        else {
            auto r = std::make_shared<Request>();
            r->method = m.value("method", "");
            r->params = m.value("params", json::object()).dump();
            {
                std::unique_lock<std::mutex> l(mx_);
                queue_.push_back(r);
                // the UI thread answers within a frame; a modal dialog or a busy frame may take longer
                cv_.wait_for(l, std::chrono::seconds(60), [&] { return r->done || stop_.load(); });
            }
            json rep = json::parse(r->done ? r->reply : std::string(), nullptr, false);
            if (!r->done) out["error"] = {{"code", -32000}, {"message", "the app did not answer in 60 s"}};
            else if (rep.is_object() && rep.contains("error")) out["error"] = rep["error"];
            else out["result"] = rep.is_object() && rep.contains("result") ? rep["result"] : rep;
        }
        std::string s2 = out.dump(-1, ' ', false, json::error_handler_t::replace) + "\n";
        send(s, s2.data(), (int)s2.size(), 0);
    }
    closesocket(s);
}

std::vector<std::shared_ptr<ApiServer::Request>> ApiServer::pending() {
    std::lock_guard<std::mutex> l(mx_);
    std::vector<std::shared_ptr<Request>> r;
    for (auto& q : queue_) if (!q->done) r.push_back(q);
    queue_.clear();
    return r;
}

void ApiServer::answer(const std::shared_ptr<Request>& r, const std::string& reply) {
    {
        std::lock_guard<std::mutex> l(mx_);
        r->reply = reply;
        r->done = true;
    }
    cv_.notify_all();
}

// ================================================================ client side
std::string cfdRpc(int port, const std::string& method, const std::string& paramsJson, std::string& err, int timeoutMs) {
    wsaInit();
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) { err = "no socket"; return ""; }
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    DWORD to = (DWORD)timeoutMs;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof to);
    if (connect(s, (sockaddr*)&a, sizeof a) != 0) { closesocket(s); err = fmt("nothing answers on 127.0.0.1:%d (is the app running?)", port); return ""; }
    std::string msg = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":" + json(method).dump() + ",\"params\":" + (paramsJson.empty() ? "{}" : paramsJson) + "}\n";
    send(s, msg.data(), (int)msg.size(), 0);
    std::string buf;
    char b[65536];
    while (buf.find('\n') == std::string::npos) {
        int n = recv(s, b, sizeof b, 0);
        if (n <= 0) break;
        buf.append(b, n);
    }
    closesocket(s);
    size_t nl = buf.find('\n');
    if (nl == std::string::npos) { err = "no answer (timeout)"; return ""; }
    return buf.substr(0, nl);
}

bool portAnswers(int port, int timeoutMs) {
    wsaInit();
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return false;
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    connect(s, (sockaddr*)&a, sizeof a);
    fd_set w;
    FD_ZERO(&w);
    FD_SET(s, &w);
    timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
    bool ok = select(0, nullptr, &w, nullptr, &tv) == 1;
    closesocket(s);
    return ok;
}

// ================================================================ MCP (stdio)
std::string cfdMcpDataDir() { return util::appDataDir(); }

void cfdLogCall(const std::string& client, const std::string& tool, const std::string& args, bool ok, int ms, const std::string& error) {
    std::string a = args.size() > 300 ? args.substr(0, 300) + "..." : args;
    json rec = {{"time", nowText()}, {"client", client}, {"tool", tool}, {"args", a}, {"ok", ok}, {"ms", ms}};
    if (!ok) rec["error"] = error.substr(0, 300);
    FILE* f = _wfopen(util::widen(util::join(cfdMcpDataDir(), "mcp_calls.jsonl")).c_str(), L"ab");
    if (f) { std::string s = rec.dump(-1, ' ', false, json::error_handler_t::replace) + "\n"; fwrite(s.data(), 1, s.size(), f); fclose(f); }
}

const std::vector<CfdMcpTool>& cfdMcpTools() {
    static const std::vector<CfdMcpTool> t = {
        {"cfd_status", "State of 4D CASE CFD: whether the app is open, the case loaded, the run (step, progress, time left) and the key results (Cl, Cd, Cm, downforce, L/D)."},
        {"list_runs", "The runs saved on this computer (the work folder's 4DCASE_CFD\\runs and Documents\\4DCASE_CFD\\runs): case, folder, date, and Cd / Cl / Cm when results exist."},
        {"run_results", "Results of one run folder: mean Cd, Cl, Cm (RANS: last 20 % of iterations; LES: after the averaging start), drag, downforce, iterations, residual state."},
        {"cfd_call", "Call the open app's local API (127.0.0.1:47420): method 'help' lists them (status, case.get, results.get, results.open, log.tail, command). 'command' runs a line of the app's command box, e.g. 'bench 1', 'u 60', 'cut y 0.2', 'stream'. Stopping a run is left to the person."},
    };
    return t;
}

namespace {
json schemaFor(const std::string& n) {
    if (n == "run_results") return {{"type", "object"}, {"properties", {{"folder", {{"type", "string"}, {"description", "run folder (from list_runs)"}}}}}, {"required", {"folder"}}};
    if (n == "cfd_call")
        return {{"type", "object"},
                {"properties", {{"method", {{"type", "string"}, {"description", "API method, e.g. help, status, results.get, command"}}},
                                {"params", {{"type", "object"}, {"description", "method parameters, e.g. {\"line\": \"bench 1\"} for command"}}}}},
                {"required", {"method"}}};
    return {{"type", "object"}, {"properties", json::object()}};
}

std::vector<std::string> runRoots() {
    std::vector<std::string> r;
    Settings s;
    s.load();
    r.push_back(s.effectiveRunsDir());
    std::string docs = util::join(util::documentsDir(), "runs");
    if (util::lower(docs) != util::lower(r[0])) r.push_back(docs);
    return r;
}

json summaryOf(const std::string& dir) {
    CaseResults cr;
    cr.caseDir = dir;
    cr.refresh(false);
    double rho = 1.225, U = 20, Aref = 0.75, avgStart = 0.1;
    std::string js = util::readText(util::join(dir, "4dcase_cfd.json"));
    if (js.empty()) js = util::readText(util::join(dir, "3dcase_cfd.json"));   // runs of earlier versions
    if (!js.empty()) {
        CaseModel m;
        std::string e;
        if (m.fromJson(js, e)) { rho = m.flow.rho; U = m.flow.U; Aref = m.ref.Aref; avgStart = m.solver.avgStart; }
    }
    CoeffSummary s = summarize(cr, rho, U, Aref, avgStart);
    json j = {{"folder", dir}, {"has_results", s.valid}};
    if (s.valid) {
        j["Cd"] = s.Cd; j["Cl"] = s.Cl; j["Cm"] = s.Cm; j["L_over_D"] = s.ClCd();
        j["drag_N"] = s.drag; j["downforce_N"] = s.downforce; j["averaged"] = s.les ? "LES time mean" : "RANS, last 20 % of iterations";
        j["samples"] = s.iterations; j["inlet_speed_m_s"] = U; j["Aref_m2"] = Aref;
    }
    return j;
}

json callTool(const std::string& name, const json& a) {
    std::string err;
    if (name == "cfd_status") {
        std::string r = cfdRpc(kCfdApiPort, "status", "{}", err, 15000);
        if (r.empty()) return json{{"app", "not open"}, {"note", err + ". list_runs and run_results still work."}};
        json j = json::parse(r, nullptr, false);
        return j.is_object() && j.contains("result") ? j["result"] : j;
    }
    if (name == "list_runs") {
        json out = json::array();
        for (auto& root : runRoots())
            for (const std::string& c : util::listDir(root, true, false)) {
                std::string cd = util::join(root, c);
                std::vector<std::string> runs;
                if (util::dirExists(util::join(cd, "postProcessing")) || util::dirExists(util::join(cd, "system"))) runs.push_back(cd);   // older flat layout
                else for (const std::string& r : util::listDir(cd, true, false)) runs.push_back(util::join(cd, r));
                for (auto& r : runs) {
                    json j = {{"case", c}, {"folder", r}, {"name", util::filename(r)}};
                    CaseResults cr;
                    cr.caseDir = r;
                    cr.refresh(false);
                    const Series& s = !cr.coeffsLes.empty() ? cr.coeffsLes : cr.coeffs;
                    int iCd = s.col("Cd"), iCl = s.col("Cl"), iCm = s.col("CmPitch");
                    if (!s.rows.empty() && iCd >= 0) {
                        auto& last = s.rows.back();
                        j["last_Cd"] = last[iCd];
                        if (iCl >= 0) j["last_Cl"] = last[iCl];
                        if (iCm >= 0) j["last_Cm"] = last[iCm];
                        j["rows"] = s.rows.size();
                    }
                    out.push_back(j);
                }
            }
        return out;
    }
    if (name == "run_results") {
        std::string f = a.value("folder", "");
        if (f.empty() || !util::dirExists(f)) throw std::runtime_error("no such folder: " + f);
        return summaryOf(f);
    }
    if (name == "cfd_call") {
        std::string m = a.value("method", "");
        if (m.empty()) throw std::runtime_error("method is required (try 'help')");
        std::string r = cfdRpc(kCfdApiPort, m, a.value("params", json::object()).dump(), err);
        if (r.empty()) throw std::runtime_error(err);
        json j = json::parse(r, nullptr, false);
        if (j.is_object() && j.contains("error")) throw std::runtime_error(j["error"].value("message", j["error"].dump()));
        return j.is_object() && j.contains("result") ? j["result"] : j;
    }
    throw std::runtime_error("unknown tool: " + name);
}

void writeLine(HANDLE out, const json& j) {
    std::string s = j.dump(-1, ' ', false, json::error_handler_t::replace) + "\n";
    DWORD w = 0;
    WriteFile(out, s.data(), (DWORD)s.size(), &w, nullptr);
    FlushFileBuffers(out);
}
}  // namespace

int runCfdMcpServer() {
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    c4dfolder::setApp("4DCASE_CFD", util::lower(util::filename(util::exeDir())) == "bin" ? util::parent(util::exeDir()) : util::exeDir());
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!in || in == INVALID_HANDLE_VALUE || !out || out == INVALID_HANDLE_VALUE) return 2;
    std::string clientsFile = util::join(cfdMcpDataDir(), "mcp_clients.json");
    std::string client = "unknown client", started = nowText();
    DWORD pid = GetCurrentProcessId();
    auto heartbeat = [&](bool connected, int calls) {
        json all = json::parse(util::readText(clientsFile), nullptr, false);
        if (!all.is_object()) all = json::object();
        all[std::to_string(pid)] = {{"client", client}, {"pid", pid}, {"since", started}, {"last", nowText()}, {"connected", connected}, {"calls", calls}};
        for (auto it = all.begin(); it != all.end();) {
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
                    {"capabilities", {{"tools", json::object()}}}, {"serverInfo", {{"name", "4dcase-cfd"}, {"version", util::trim(util::readText(util::join(util::parent(util::exeDir()), "VERSION")))}}},
                    {"instructions", "4D CASE CFD: wind tunnel CFD with OpenFOAM (Cd, Cl, Cm, downforce, flow fields). Start with cfd_status. "
                                     "Saved runs: list_runs, run_results. The open app: cfd_call with method 'help'. Stopping a run is left to the person."}}}});
            } else if (method == "tools/list") {
                json tl = json::array();
                for (auto& t : cfdMcpTools()) tl.push_back({{"name", t.name}, {"description", t.description}, {"inputSchema", schemaFor(t.name)}});
                writeLine(out, {{"jsonrpc", "2.0"}, {"id", id}, {"result", {{"tools", tl}}}});
            } else if (method == "tools/call") {
                std::string tn = p.contains("name") && p["name"].is_string() ? p["name"].get<std::string>() : std::string();
                json args = p.value("arguments", json::object());
                if (!args.is_object()) args = json::object();      // some models send null for "no arguments"
                auto t0 = std::chrono::steady_clock::now();
                bool ok = true;
                std::string text;
                try {
                    const json set = json::parse(util::readText(util::join(util::appDataDir(), "settings.json")), nullptr, false);   // read each time: the person may change it
                    c4dui::control().fromJson(set);
                    if (c4dui::control().mode == "manual") throw std::runtime_error("4D CASE CFD is set to manual control. The person can change it in SETTINGS > Control.");
                    if (!c4dui::control().mcp()) throw std::runtime_error("4D CASE CFD needs a work folder first. The person chooses Claude or an open source model and a folder in SETTINGS > Control.");
                    json r = callTool(tn, args);
                    text = r.is_string() ? r.get<std::string>() : r.dump(2, ' ', false, json::error_handler_t::replace);
                } catch (std::exception& e) {
                    ok = false;
                    text = e.what();
                }
                int ms = (int)std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                writeLine(out, {{"jsonrpc", "2.0"}, {"id", id}, {"result", {{"content", {{{"type", "text"}, {"text", text}}}}, {"isError", !ok}}}});
                ++calls;
                cfdLogCall(client, tn, args.dump(-1, ' ', false, json::error_handler_t::replace), ok, ms, ok ? "" : text);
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
