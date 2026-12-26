// 4D CASE — command bus. One set of methods serves the status-panel cmd line,
// Python add-ins and the MCP bridge (newline-delimited JSON-RPC 2.0 over
// 127.0.0.1:<port>).
#pragma once
#include <string>
#include <vector>
#include "core/Json.h"

namespace c4d {
class App;
namespace api {

json call(App& app, const std::string& method, const json& params);
struct Remote { Remote(); ~Remote(); };     // around a call that comes from a client, an add-in or the session bridge, not from a click
std::string runCommandLine(App& app, const std::string& line);
struct MethodInfo { std::string name, help; std::vector<std::string> positional; };
const std::vector<MethodInfo>& methods();

bool startServer(int port);
void stopServer();
bool pending();
bool serverRunning();

// loop engine (continuous improvement runs driven by Claude Code)
bool loopStart(App& app, const std::string& prompt, int iterations);
void loopStop();
std::string loopStatus();

} // namespace api
} // namespace c4d
