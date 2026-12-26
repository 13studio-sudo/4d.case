// 4D CASE — crash capture. Unhandled exceptions / terminate write a report to
// temp/error (module+offset stack; resolve with addr2line against the
// unstripped build) so the next session can fix them.
#pragma once
#include <string>
#include <functional>

namespace c4d {
namespace Crash {
void install(const std::string& errorDir);
// run fn; converts C++ exceptions and OCCT failures into an error string
// a hardware fault inside the geometry kernel during fn becomes an OCCT failure, so fn fails instead of the program
bool guard(const char* what, const std::function<void()>& fn, std::string* err = nullptr);
int kernelFaults();   // kernel faults recovered this session
}
}
