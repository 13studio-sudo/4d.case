// 4D CASE — AGENT: a conversation with Claude (Claude Code CLI + the 4dcase MCP server) inside the AGENT
// panel. The designer types and pastes reference images; Claude asks questions with clickable options,
// posts a build plan and then builds the design step by step (paced, so every step can be watched).
// Each message runs `claude -p ... --resume <session>` and streams its progress (stream-json) back here.
#pragma once
#include <string>
#include <vector>
#include <memory>
#include "core/Json.h"

namespace c4d {

class App;
namespace plat { class Process; }

struct AgentImage { std::string path; unsigned tex = 0, thumb = 0; int w = 0, h = 0; };   // tex: preview (<= 480 px), thumb: <= 200 px
struct AgentOption { std::string label, desc; };

struct AgentMsg {
    enum Kind { User, Text, Step, Ask, Info, Error } kind = Info;
    double t = 0;                          // seconds since the conversation started
    std::string text;                      // message, step, question
    std::vector<AgentImage> images;        // User: attached reference images
    std::vector<AgentOption> options;      // Ask
    bool multi = false, answered = false;
    std::vector<int> picked;               // Ask: chosen option indices
};

struct AgentTask { std::string title, status; };   // status: pending | active | done

class Agent {
public:
    std::vector<AgentMsg> msgs;
    std::vector<AgentTask> plan;
    std::vector<AgentImage> pending;       // pasted, not sent yet
    std::string sessionId;
    int rev = 0;                           // bumps on every change (the panel scrolls to the end)
    int steps = 0;                         // modeling commands run by the agent in this conversation

    bool external = false;                 // an agent talks through MCP (say / ask_user / plan) instead of the built-in Claude run
    bool running() const;
    bool active() const { return running() || external; }   // someone is building: pace, follow, caption
    int inboxRead = 0;                     // designer messages already handed to an external agent (agent.inbox)
    void say(const std::string& text, const std::vector<std::string>& images = {});   // agent.say (+ pictures: e.g. the views cut from a drawing)
    void step(const std::string& text);    // a design command an external agent ran
    void info(const std::string& text);    // a grey note in the chat
    json inbox();                          // new designer messages for an external agent
    std::string pick(App& app, int msgIndex, const json& options);   // agent.pick: answer an Ask card (scripts / tests)
    double clock() const;                  // seconds since the conversation started
    void send(App& app, const std::string& text, int answering = -1);   // the designer's message, with the pending images (answering: the Ask card it answers)
    void answer(App& app, int msgIndex);            // an Ask card was answered (picked options)
    void stop();
    void reset();                          // new conversation
    void poll(App& app);

    bool pasteClipboard();                 // Ctrl+V: picture or image files on the clipboard -> pending
    bool attachFile(const std::string& path);
    void removePending(int i);

    std::string ask(const json& p);        // agent.ask (MCP ask_user)
    std::string setPlan(const json& p);    // agent.plan (MCP plan)
    json transcript() const;

private:
    std::unique_ptr<plat::Process> proc;
    double t0 = 0, runStart = 0;
    void add(AgentMsg m);
    void handleLine(App& app, const std::string& line);
    bool attachPixels(const std::vector<unsigned char>& rgba, int w, int h, const std::string& path);
};

Agent& agent();
bool isAgentReadOnly(const std::string& method);   // API methods that never change the design (not paced)
std::string agentStepText(const std::string& method, const json& params);

} // namespace c4d
