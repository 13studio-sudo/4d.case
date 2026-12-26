// 4D CASE — loop engineering: runs tools/loop/loop_engine.py, which drives
// Claude Code headlessly over the repo (read HANDOFF + temp/error + videos,
// make one focused improvement, build, test, commit) until N iterations or STOP.
#include "api/Api.h"
#include "app/App.h"
#include "core/Log.h"
#include "core/Paths.h"
#include "core/Util.h"

namespace c4d {
namespace api {

static std::string s_status = "idle";

bool loopStart(App& app, const std::string& prompt, int iterations) {
    if (!app.allowNet("Loop engineering")) return false;
    if (!c4dfolder::mayWrite(Paths::root())) { Log::error("The loop changes the program folder, and with MCP the app writes only into the work folder. Run tools/loop/loop_engine.py by hand instead."); return false; }
    std::string script = Paths::root() + "/tools/loop/loop_engine.py";
    if (!fs::exists(P(script))) { Log::error("loop engine missing: %s", script.c_str()); return false; }
    std::error_code ec; fs::remove(P(Paths::temp() + "/loop/STOP"), ec);
    if (!app.spawnPython(script, "loop", {"--prompt", prompt, "--iterations", std::to_string(std::max(0, iterations)), "--repo", Paths::root()})) {
        s_status = "idle (could not start Python)";
        return false;
    }
    s_status = strf("running: \"%s\" x%d", prompt.c_str(), iterations);
    return true;
}

void loopStop() {
    writeFile(Paths::temp() + "/loop/STOP", timeStamp());
    s_status = "stop requested (finishes current iteration)";
    Log::info("Loop stop requested");
}

std::string loopStatus() {
    std::string st;
    if (readFile(Paths::temp() + "/loop/status.txt", st)) return trim(st);
    return s_status;
}

} // namespace api
} // namespace c4d
