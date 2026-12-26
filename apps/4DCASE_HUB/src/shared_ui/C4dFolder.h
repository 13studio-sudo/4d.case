// C4dFolder - the work folder. With Claude or an open source model (MCP) a 4D CASE app writes designs, runs, pictures and
// films only into the folder the person chose, whoever asks for it. In manual mode the rule is off.
// No user interface in here, so every part of an app can use it.
// Master copy: design_system/shared_ui. Change it here, then run tools/build/sync_shared.py.
#pragma once
#include <string>

namespace c4dfolder {

void setApp(const std::string& id, const std::string& programFolder);   // "4DCASE_CFD": the app's own subfolder; nothing is ever written into the program folder
void own(const std::string& dir);          // a folder for the app's own settings and logs: mayStore allows it, mayWrite does not
void set(bool rule, const std::string& folder);
bool on();                                 // the rule holds
bool ready();                              // the rule holds and the folder is there
std::string root();                        // the chosen folder, "" when there is none
bool valid(const std::string& dir, std::string& why);      // can this folder be the work folder?
std::string place(const std::string& sub = "");            // <folder>\<app>\<sub>, made when it is missing
std::string place(const std::string& sub, const std::string& otherwise);   // the same when the rule holds and the folder is there, else the usual folder of the app
std::string in(const std::string& rel);    // <folder>\<rel>: what the apps share, such as the run queue

// Links, "..", short names, streams and devices are resolved first: the real place of the file counts.
bool mayWrite(const std::string& path);    // for everything a person or a model asks for. True when the rule is off
bool mayStore(const std::string& path);    // mayWrite, or the app's own settings folder
std::string refusal(const std::string& path);
void check(const std::string& path);       // throws std::runtime_error(refusal) when mayWrite says no
std::string target(const std::string& path);   // for a request: a relative path means the work folder; then check

struct Person { Person(); ~Person(); };    // for the few things only a person can click and that must always work, such as stopping a run

std::string pick(const std::string& title, const std::string& start);      // the folder dialog of Windows, "" when cancelled
std::string startName(const std::string& name);       // for a save dialog: it opens in the work folder when the rule holds
bool picked(const std::string& path);                 // after a save dialog: false with a message box when the place is not allowed
bool writable(const std::string& dir);                // tries it with a small file

}   // namespace c4dfolder
