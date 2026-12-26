// 4D CASE — Claude session (AGENT panel > Connect Claude): Claude watches the AGENT chat, then takes over the real
// cursor and keyboard and builds the design the way a person does, explaining each step in the TIPS panel.
//  - session: the screen is recorded (4DCASE_testrec) and the designer's AGENT messages (text + pasted drawings)
//    go to Claude: through the bridge folder (<root>/bridge: inbox/*.json out, cmd/*.json in, out/*.json results,
//    state.json heartbeat; for a Claude session that reaches this PC's files) or the API / MCP (agent.inbox).
//  - control: while Claude plays action batches it has the cursor. A batch plays at a human pace: eased cursor
//    paths, real clicks and keys (injected input), typing, wheel zoom, Shift+middle orbit, plus API calls, AGENT
//    chat messages, TIPS and screenshots for Claude to look at. An orange frame marks the window meanwhile (excluded
//    from screen capture: never in the recording). Esc stops Claude, P pauses / resumes, shaking the mouse hard pauses (a slight touch does not).
#pragma once
#include <string>
#include "core/Json.h"

namespace c4d {
class App;
namespace drive {

bool on();                                     // a Claude session is open
bool control();                                // Claude has the cursor
bool paused();
bool busy();                                   // a batch is playing
bool watching();                               // Claude is connected to the session right now (bridge/claude.json is fresh)
void start(App& app, const json& opt = json::object());   // open the session {record (default: settings), tempo}
void end(App& app, const std::string& why);    // close the session (the recording is saved)
void release(App& app, const std::string& why);   // Claude gives the cursor back (queued batches are dropped)
void pause(bool on, const std::string& why);
json submit(App& app, const json& actions, double tempo = 1.0, const std::string& outFile = "");   // -> {id}
json status(App& app, int id);                 // id < 0: the session state
json state(App& app);
std::string folder();                          // bridge folder
// Settings: is this folder a working route to Claude? state 0 cannot write, 1 folder ok (no Claude yet), 2 Claude connected
struct Probe { int state = 0; std::string text; };
Probe probe(const std::string& dir);           // "" = the default folder
std::string pickFolder(const std::string& title);   // folder picker ("" = cancelled)
// AGENT chat line: what Claude is doing. kind: 0 none (no session), 1 working (spinner + timer), 2 watching (green dot),
// 3 absent / paused (grey dot); seconds: how long the current activity has been going on
struct Activity { int kind = 0; std::string text; double seconds = 0; };
Activity activity();
void tick(App& app);                           // per frame, before the UI
void afterRender(App& app);                    // per frame, after the UI is drawn (screenshots for Claude)

} // namespace drive
} // namespace c4d
