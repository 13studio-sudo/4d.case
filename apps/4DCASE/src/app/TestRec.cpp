#include "app/TestRec.h"
#include "app/App.h"
#include "app/Agent.h"
#include "app/Platform.h"
#include "core/Log.h"
#include "core/Paths.h"
#include "core/Util.h"
#include <filesystem>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

namespace c4d {
namespace testrec {

static void* s_proc = nullptr;
static void* s_event = nullptr;
static void* s_pauseEv = nullptr;
static void* s_chapEv = nullptr;
static std::string s_chapter;
static bool s_paused = false;
static double s_pauseT = 0, s_pausedTotal = 0;
static std::vector<std::pair<double, double>> s_pauses;   // paused spans on the AGENT clock (for the chat's video times)
static std::string s_base;
static double s_t0 = 0, s_agentT0 = 0;
static bool s_stopping = false;

bool active() { return s_proc && plat::processRunning(s_proc); }

json start(App& app, const json& p) {
    if (active()) return json{{"recording", true}, {"base", s_base}, {"note", "already recording"}};
    if (plat::background()) throw std::runtime_error("background mode: there is no window to record; use ui.film or view.film");
    std::string exe = Paths::exeDir() + "/4DCASE_testrec.exe";
    if (!std::filesystem::exists(P(exe))) throw std::runtime_error("4DCASE_testrec.exe is missing next to 4DCASE.exe");
    std::string dir = jget(p, "dir", Paths::videos());
    c4dfolder::check(dir);
    std::error_code ec; std::filesystem::create_directories(P(dir), ec);
    s_base = dir + "/" + jget(p, "name", std::string("test")) + "_" + timeStamp(true);
    c4dfolder::check(s_base);
    static int n = 0;
#ifdef _WIN32
    std::string ev = strf("Local\\4DCASE_testrec_%lu_%d", (unsigned long)GetCurrentProcessId(), ++n);
#else
    std::string ev = strf("4DCASE_testrec_%d", ++n);
#endif
    if (s_event) plat::closeHandle(s_event);
    s_event = plat::createEvent(ev);
    if (s_pauseEv) plat::closeHandle(s_pauseEv);
    s_pauseEv = plat::createEvent(ev + "_pause");
    if (s_chapEv) plat::closeHandle(s_chapEv);
    s_chapEv = plat::createEvent(ev + "_chap"); s_chapter.clear();
    s_paused = false; s_pausedTotal = 0; s_pauses.clear();
    int fps = std::max(5, std::min(30, (int)jget(p, "fps", 20)));
    double maxS = std::max(10.0, std::min(4 * 3600.0, (double)jget(p, "max", 3600)));
    std::string base = s_base; for (auto& c : base) if (c == '/') c = '\\';
    std::string cmd = "\"" + exe + "\" --out \"" + base + "\" --fps " + std::to_string(fps) + " --max " + std::to_string((int)maxS) + " --stop " + ev + " --pause " + ev + "_pause --chapter " + ev + "_chap --part 600";
    if (s_proc) plat::closeHandle(s_proc);
    s_proc = plat::startDetached(cmd, Paths::root());
    if (!s_proc) throw std::runtime_error("cannot start 4DCASE_testrec.exe");
    s_t0 = nowSec(); s_agentT0 = agent().clock(); s_stopping = false;
    Log::info("Test recording started: full screen -> %s.mp4 (test stop, or Ctrl+Shift+F12, ends it; limit %d min)", s_base.c_str(), (int)(maxS / 60));
    (void)app;
    return json{{"recording", true}, {"base", s_base}, {"fps", fps}, {"max", maxS}};
}

json stop() {
    if (!active()) return json{{"recording", false}};
    pause(false);
    plat::setEvent(s_event); s_stopping = true;
    Log::info("Test recording: stopping, finishing the video ...");
    return json{{"recording", false}, {"base", s_base}, {"seconds", nowSec() - s_t0}};
}

void pause(bool on) {
    if (!active() || on == s_paused) return;
    s_paused = on;
#ifdef _WIN32
    if (s_pauseEv) { if (on) SetEvent((HANDLE)s_pauseEv); else ResetEvent((HANDLE)s_pauseEv); }
#endif
    if (on) { s_pauseT = nowSec(); s_pauses.push_back({agent().clock(), -1}); }
    else { s_pausedTotal += nowSec() - s_pauseT; if (!s_pauses.empty()) s_pauses.back().second = agent().clock(); }
}
bool paused() { return s_paused; }
void chapter(const std::string& title) {
    if (!active() || title.empty() || title == s_chapter) return;
    s_chapter = title;
    writeFile(s_base + ".chapter", title);   // the recorder reads the title when the event comes
    plat::setEvent(s_chapEv);
}
double videoNow() { return active() ? nowSec() - s_t0 - s_pausedTotal - (s_paused ? nowSec() - s_pauseT : 0) : 0; }

json status() { return json{{"recording", active()}, {"base", s_base}, {"seconds", active() ? nowSec() - s_t0 : 0.0}}; }

void poll() {
    if (!s_proc || plat::processRunning(s_proc)) return;
    plat::closeHandle(s_proc); s_proc = nullptr;
    std::string file = std::filesystem::exists(P(s_base + ".mp4")) ? s_base + ".mp4" : std::filesystem::exists(P(s_base + ".avi")) ? s_base + ".avi" : s_base + "_chapters";
    { std::error_code ec; std::filesystem::remove(P(s_base + ".chapter"), ec); }
    int chapters = 0; { std::string cj; if (readFile(s_base + ".chapters.json", cj)) { json j = json::parse(cj, nullptr, false); if (j.is_object() && j.contains("chapters")) chapters = (int)j["chapters"].size(); } }
    // the AGENT conversation, with times on the video's clock
    json chat = agent().transcript();
    for (auto& m : chat) {
        double t = m["t"], cut = 0;
        for (auto& pz : s_pauses) { double b = pz.second < 0 ? t : std::min(t, pz.second); if (b > pz.first) cut += b - pz.first; }
        m["video_t"] = std::round((t - s_agentT0 - cut) * 10) / 10;
    }
    writeFile(s_base + ".chat.json", chat.dump(1));
    // the recorder's last log line says how it went ("saved ... N frames, S s of video")
    std::string lg, last; if (readFile(s_base + ".log", lg)) { for (auto& l : split(lg, '\n')) if (!trim(l).empty()) last = trim(l); }
    double secs = 0; { auto at = last.find("frames, "); if (at != std::string::npos) secs = atof(last.c_str() + at + 8); }
    if (std::filesystem::exists(P(file))) {
        Log::info("Video saved: %s  (+ .chat.json, .chapters.txt, .log)", file.c_str());
        std::string ch = chapters > 1 ? strf(", %d chapters - one file each in %s_chapters", chapters, fileName(s_base).c_str()) : "";
        agent().info(strf("Video saved: %s  (%d:%02d%s%s)", file.c_str(), (int)secs / 60, (int)secs % 60, ch.c_str(), last.find("errors") != std::string::npos ? ", with recorder errors - see the .log" : ""));
    } else { Log::error("Test recording ended without a video (%s)", s_base.c_str()); agent().info("The recording ended without a video - see " + s_base + ".log"); }
}

void shutdown() { if (active()) plat::setEvent(s_event); }

} // namespace testrec
} // namespace c4d
