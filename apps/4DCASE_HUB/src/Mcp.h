// 4D CASE HUB - the suite's MCP server: "4D CASE HUB.exe --mcp" speaks MCP (JSON-RPC 2.0, one message per line)
// on stdin / stdout, for Claude Desktop or Claude Code. It reads what the HUB reads (runs, stages, queue, case
// library, tools) and passes commands through to 4D CASE (127.0.0.1:47400) and 4D CASE RENDERING (47410).
// It never stops or deletes anything. Every call is appended to mcp_calls.jsonl in the settings folder and
// the server writes mcp_clients.json (who is connected), which the HUB's MCP panel shows.
#pragma once
#include <string>
#include <vector>

int runMcpServer();

struct McpToolDoc { const char* name; const char* description; };
const std::vector<McpToolDoc>& mcpTools();
std::string mcpDataDir();
// a JSON-RPC call to a suite tool's local port (newline-delimited, like the tools' Python clients); "" + err on failure
std::string toolRpc(int port, const std::string& method, const std::string& paramsJson, std::string& err, int timeoutMs = 30000);
