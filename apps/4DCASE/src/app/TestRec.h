// 4D CASE — control of the independent test recorder (bin/4DCASE_testrec.exe): full-screen video of a
// design session plus the AGENT conversation as <video>.chat.json. Started from MCP (test_start), the
// AGENT command line (test start) or the API; stopped with test stop, Ctrl+Shift+F12, or its time limit.
#pragma once
#include <string>
#include "core/Json.h"

namespace c4d {
class App;
namespace testrec {
json start(App& app, const json& p);   // {fps, max (s)}
json stop();
json status();
void poll();                           // per frame: notices when the recorder has finished the file
void shutdown();                       // app exit: let the recorder finish its file
bool active();
void pause(bool on);                   // skip the time in the video while on (nothing happens on screen)
bool paused();
double videoNow();                     // seconds of video recorded so far (paused time cut out)
void chapter(const std::string& title); // the video goes on in a new chapter file (joined into the full video at the end)
}
}
