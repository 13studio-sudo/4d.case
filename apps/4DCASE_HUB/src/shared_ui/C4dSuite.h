// C4dSuite - what every 4D CASE app shares above the look (C4dUi): who controls the app (a person alone, Claude through MCP,
// or an open source model through MCP), the start choice, SETTINGS > Control, and the ABOUT window.
// Master copy: design_system/shared_ui. Change it here, then run tools/build/sync_shared.py; the apps build from their own copy.
#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>
#include "C4dUi.h"
#include "C4dFolder.h"

namespace c4dui {

// ---------------------------------------------------------------- control
struct Control {
    std::string mode;                 // "" = not chosen yet, "manual", "claude", "open"
    bool askAtStart = false;          // show the start choice at every start; the first start always asks
    std::string openUrl = "http://127.0.0.1:11434/v1";   // an OpenAI-compatible server on this computer (Ollama; LM Studio uses port 1234)
    std::string openModel;            // empty = the chat asks, with a list of the installed models
    bool openAsk = true;              // the open model's chat asks before each command
    std::string pythonExe;            // empty = python
    std::string folder;               // the work folder: with MCP the app writes only in here (C4dFolder). No folder, no MCP
    bool chosen() const { return mode == "claude" || mode == "open"; }
    bool mcp() const { return chosen() && c4dfolder::ready(); }       // the server may run
    bool wanted() const { return mode.empty() || askAtStart || (chosen() && !mcp()); }
    void apply() const { c4dfolder::set(chosen(), folder); }
    void toJson(nlohmann::json& j) const;     // adds the object "control"
    void fromJson(const nlohmann::json& j);
};
Control& control();

struct ControlUi {
    std::string app;                          // "4D CASE CFD"
    std::string id;                           // the name of the MCP server: "4dcase-cfd"
    std::string command;                      // the program that is the MCP server
    std::vector<std::string> args;
    std::map<std::string, std::string> env;
    std::string chatScript;                   // python/open_model/open_model_chat.py of this app
    std::function<std::string()> status;      // one line: "running on 127.0.0.1:47420"
    std::function<void(bool on)> server;      // starts or stops the local server when the mode changes
    std::function<void(const std::string& commandLine)> console;   // opens a terminal window with this command
    std::function<void()> save;               // writes the settings
    std::function<int()> port;                // the port of the local server; empty: the app has no local server
    std::function<void(int)> setPort;         // a new port was typed; empty: the port is fixed
    const char* portNote = "";                // when a new port counts
    bool python = false;                      // the MCP server is a Python script
    std::function<std::string(const std::string&)> checkFolder;    // "" = the folder is fine, else the reason. Empty: no rule of its own
    std::function<bool()> locked;             // true while a model moves the cursor: it must not change who controls the app
    bool* first = nullptr;                    // true: the start choice is drawn as at the very first start, for pictures. Nothing changes; a click ends it
    std::function<void()> extra;              // more sections at the end of the page, only for what no other app has
};
std::string claudeCommand(const ControlUi& u);    // claude mcp add ...
std::string mcpJson(const ControlUi& u);          // {"mcpServers": ...}: Claude Desktop, LM Studio and other MCP clients
std::string openChatCommand(const ControlUi& u);  // the bundled chat for open models
bool setMode(ControlUi& u, const std::string& mode);       // false: this mode needs a work folder first
bool setFolder(ControlUi& u, const std::string& dir);      // false: this folder cannot be used, folderNote() says why
const std::string& folderNote();
void controlWindow(bool* open, ControlUi& u);     // the start choice; closing it means manual
void controlPage(ControlUi& u);                   // SETTINGS > Control
void modeCards(ControlUi& u, float width, std::string* chosen);   // the three cards alone (4D CASE shows them on its start page)

// ---------------------------------------------------------------- about
struct AboutRow { const char* name; const char* use; const char* license; const char* url; };
struct AboutRef { const char* text; const char* use; const char* url; };
struct About {
    std::string app, version, tagline, what, scope, builtWith, trademarks;
    std::vector<AboutRef> references;
    std::vector<AboutRow> components;
    std::function<void(const char* url)> openUrl;
    std::function<void()> openLicenses;
};
void aboutWindow(bool* open, const About& a);

}   // namespace c4dui
