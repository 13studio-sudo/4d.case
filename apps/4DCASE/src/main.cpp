// 4D CASE — entry point
#ifdef _WIN32
#include "OcctFix.h"
#include <windows.h>
#endif
#include "app/App.h"

#ifdef _WIN32
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    // no "Not Responding" ghost window: during a long modelling step Windows would swap the window for a copy with a
    // standard title bar, which jumps the UI and spoils screen films (v3). The window simply waits for the step.
    DisableProcessWindowsGhosting();
    occtfix::install();
    // --mcp / --offline skip the start window (smoke tests, loop, shortcuts)
    for (int i = 1; i < __argc; i++) c4d::App::get().args.push_back(__argv[i]);
    return c4d::App::get().run();
}
#else
int main(int argc, char** argv) { for (int i = 1; i < argc; i++) c4d::App::get().args.push_back(argv[i]); return c4d::App::get().run(); }
#endif
