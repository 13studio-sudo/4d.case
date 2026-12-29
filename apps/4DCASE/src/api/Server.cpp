// 4D CASE — local JSON-RPC server (127.0.0.1 only). One JSON object per line:
//   {"jsonrpc":"2.0","id":1,"method":"box","params":{"w":40}}
// Requests are executed on the UI thread; the socket thread waits for the reply.
#ifdef _WIN32
#include <string>
#include <set>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#endif
#include "api/Api.h"
#include "app/App.h"
#include "core/Log.h"
#include "core/Util.h"
#include "core/Work.h"
#include <thread>
#include <atomic>
#include <future>
#include <vector>
#include <mutex>

namespace c4d {
namespace api {

static std::atomic<bool> s_run{false};
static std::atomic<int> s_inflight{0};
static std::thread s_accept;
#ifdef _WIN32
static SOCKET s_listen = INVALID_SOCKET;

static void client(SOCKET c) {
    std::string buf;
    char tmp[8192];
    for (;;) {
        int n = recv(c, tmp, sizeof tmp, 0);
        if (n <= 0) break;
        buf.append(tmp, n);
        size_t nl;
        while ((nl = buf.find('\n')) != std::string::npos) {
            std::string line = trim(buf.substr(0, nl)); buf.erase(0, nl + 1);
            if (line.empty()) continue;
            json req, resp = {{"jsonrpc", "2.0"}};
            try { req = json::parse(line); }
            catch (...) { resp["id"] = nullptr; resp["error"] = {{"code", -32700}, {"message", "parse error"}}; std::string s = resp.dump() + "\n"; send(c, s.data(), (int)s.size(), 0); continue; }
            if (!req.is_object() || !req.contains("method") || !req["method"].is_string()) {      // a wrong line gets an answer; an exception in this thread would end the program
                resp["id"] = nullptr; resp["error"] = {{"code", -32600}, {"message", "no request: an object with a text \"method\" is needed"}};
                std::string s = resp.dump() + "\n"; send(c, s.data(), (int)s.size(), 0); continue;
            }
            resp["id"] = req.value("id", json());
            std::string method = req["method"];
            json params = req.value("params", json::object());
            if (method == "work.log") {
                json v = json::array(); work::look([&](const std::vector<work::Line>& L, double, int) { static const char* n[] = {"at work", "OK", "failed", "canceled"}; for (auto& l : L) v.push_back({{"text", l.text}, {"state", n[l.state]}, {"note", l.note}, {"seconds", l.from > 0 && l.to > 0 ? l.to - l.from : 0.0}}); });
                resp["result"] = v; std::string s = resp.dump(-1, ' ', false, json::error_handler_t::replace) + "\n"; send(c, s.data(), (int)s.size(), 0); continue;
            }
            if (method == "work.state" || method == "work.cancel") {      // answered here: the window thread takes no requests while a large file is opened
                if (method == "work.cancel") work::stop();
                const work::State w = work::state(); resp["result"] = {{"on", w.on}, {"title", w.title}, {"stage", w.stage}, {"part", w.part < 0 ? 0.f : w.part}, {"seconds", w.on ? nowSec() - w.since : 0.0}, {"stopping", w.on && w.stopping}};
                std::string s = resp.dump(-1, ' ', false, json::error_handler_t::replace) + "\n"; send(c, s.data(), (int)s.size(), 0); continue;
            }
            auto prom = std::make_shared<std::promise<json>>();
            auto fut = prom->get_future();
            static const std::set<std::string> slow{"drawing", "import", "export", "doc.open", "doc.save", "feature.add", "mesh.split", "combine", "body.list", "export.parts", "part", "asm.check", "asm.sweep", "asm.bake", "view.film", "ui.film"};   // big models: minutes, not a hang
            s_inflight++;
            App::get().postRequest({method, params, [prom](const json& r) { prom->set_value(r); }});
            json r;
            if (fut.wait_for(std::chrono::seconds(slow.count(method) ? 1800 : 120)) == std::future_status::ready) r = fut.get();
            else r = json{{"ok", false}, {"error", "timeout (UI busy)"}};
            s_inflight--;
            if (r.value("ok", false)) resp["result"] = r["result"];
            else resp["error"] = {{"code", -32000}, {"message", r.value("error", std::string("error"))}};
            std::string s = resp.dump(-1, ' ', false, json::error_handler_t::replace) + "\n";      // text that is not UTF-8 may not end the program
            send(c, s.data(), (int)s.size(), 0);
        }
    }
    closesocket(c);
}
#endif

bool startServer(int port) {
#ifdef _WIN32
    if (s_run) return true;
    WSADATA wd; if (WSAStartup(MAKEWORD(2, 2), &wd)) return false;
    s_listen = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s_listen == INVALID_SOCKET) return false;
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons((u_short)port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    BOOL excl = TRUE; setsockopt(s_listen, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&excl, sizeof excl);
    if (bind(s_listen, (sockaddr*)&a, sizeof a) || listen(s_listen, SOMAXCONN)) {
        Log::warn("API server: port %d busy (another 4D CASE running?) — add-ins/MCP disabled for this instance", port);
        closesocket(s_listen); s_listen = INVALID_SOCKET; return false;
    }
    s_run = true;
    s_accept = std::thread([] {
        while (s_run) {
            SOCKET c = accept(s_listen, nullptr, nullptr);
            if (c == INVALID_SOCKET) { if (!s_run) break; std::this_thread::sleep_for(std::chrono::milliseconds(50)); continue; }      // one caller that gave up may not end the server
            std::thread(client, c).detach();
        }
    });
    Log::info("API server listening on 127.0.0.1:%d (Python add-ins, MCP)", port);
    return true;
#else
    return false;
#endif
}

void stopServer() {
#ifdef _WIN32
    if (!s_run) return;
    s_run = false;
    closesocket(s_listen); s_listen = INVALID_SOCKET;
    if (s_accept.joinable()) s_accept.join();
    WSACleanup();
#endif
}

bool pending() { return s_inflight > 0; }
bool serverRunning() { return s_run; }

} // namespace api
} // namespace c4d
