// 4D CASE CFD - local JSON-RPC API on 127.0.0.1:47420 (one JSON-RPC 2.0 message per line, like RENDERING's on
// 47410) for 4D CASE HUB and the MCP server, and the stdio MCP server itself ("4DCASE_CFD.exe --mcp").
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

constexpr int kCfdApiPort = 47420;

// Requests arrive on a socket thread and are answered on the UI thread (App state is not thread-safe):
// the app calls pending() every frame and answer() for each.
class ApiServer {
public:
    struct Request {
        std::string method, params;   // params as JSON text
        std::string reply;            // JSON text: {"result":...} or {"error":...}
        bool done = false;
    };
    ~ApiServer() { stop(); }
    bool start(int port, std::string& err);
    void stop();
    bool listening() const { return listening_; }
    std::vector<std::shared_ptr<Request>> pending();
    void answer(const std::shared_ptr<Request>& r, const std::string& reply);
private:
    void acceptLoop();
    void serve(uintptr_t sock);
    std::thread thread_;
    std::atomic<bool> listening_{false}, stop_{false};
    uintptr_t listen_ = ~(uintptr_t)0;
    std::mutex mx_;
    std::condition_variable cv_;
    std::deque<std::shared_ptr<Request>> queue_;
};

// MCP (stdio) for Claude Desktop / Claude Code. Returns the process exit code.
int runCfdMcpServer();
struct CfdMcpTool { const char* name; const char* description; };
const std::vector<CfdMcpTool>& cfdMcpTools();
std::string cfdMcpDataDir();   // appDataDir() (mcp_calls.jsonl, mcp_clients.json)
void cfdLogCall(const std::string& client, const std::string& tool, const std::string& args, bool ok, int ms, const std::string& error);
// a JSON-RPC call to a suite app's local port; "" + err when nothing answers
std::string cfdRpc(int port, const std::string& method, const std::string& paramsJson, std::string& err, int timeoutMs = 30000);
bool portAnswers(int port, int timeoutMs = 300);
