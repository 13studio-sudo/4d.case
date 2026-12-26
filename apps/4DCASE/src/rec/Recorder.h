// 4D CASE — built-in full-screen recorder. Captures the whole screen (with
// cursor) to an MJPEG .avi in temp/video plus a .events.jsonl timeline of
// commands/errors, so sessions can be reviewed later for bugs and UX.
#pragma once
#include <string>

namespace c4d {
namespace Recorder {
bool start(const std::string& dir);
void stop();
bool active();
double elapsed();
std::string currentFile();
void frameTick();
}
}
