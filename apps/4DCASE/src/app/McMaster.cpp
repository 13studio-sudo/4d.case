// 4D CASE — McMaster-Carr parts. McMaster-Carr has no open API (theirs needs an
// approved client certificate), so 4D CASE opens mcmaster.com in an Edge / Chrome
// app window with its own profile whose download folder is the library inbox.
// The user picks a part and a CAD format there (3-D STEP / 3-D IGES) and presses
// Download; 4D CASE sees the finished file, files it in the library and inserts it.
#ifdef _WIN32
#include <windows.h>
#endif
#include "app/McMaster.h"
#include "app/App.h"
#include "app/Platform.h"
#include "core/Json.h"
#include "core/Log.h"
#include "core/Paths.h"
#include "core/Util.h"
#include "core/Zip.h"
#include "imgui.h"
#include <filesystem>
#include <map>
#include <algorithm>

namespace c4d {
namespace mcm {

static const char* kUrl = "https://www.mcmaster.com/";

static std::string home() {
    if (c4dfolder::ready()) return c4dfolder::place("");
    std::string d = plat::documentsDir();
    return d.empty() ? Paths::root() : d + "/4D CASE";
}
std::string libraryDir() { return home() + "/library"; }
std::string partsDir() { return libraryDir() + "/McMaster-Carr"; }
std::string incomingDir() { return libraryDir() + "/_incoming"; }

bool insertable(const std::string& e) {
    return e == "step" || e == "stp" || e == "igs" || e == "iges" || e == "x_t" || e == "stl" || e == "obj" || e == "dxf" || e == "brep";
}
static bool partial(const std::string& e) { return e == "crdownload" || e == "tmp" || e == "partial" || e == "download" || e.empty(); }

#ifdef _WIN32
static std::string env(const wchar_t* n) { const wchar_t* v = _wgetenv(n); return v && *v ? U8(fs::path(v)) : std::string(); }
#else
static std::string env(const wchar_t*) { return {}; }
#endif

// Edge first (always on Windows 10/11), then Chrome
static std::string findBrowser() {
    std::vector<std::string> c;
    for (auto* root : {L"ProgramFiles(x86)", L"ProgramFiles", L"LOCALAPPDATA"}) {
        std::string r = env(root); if (r.empty()) continue;
        c.push_back(r + "/Microsoft/Edge/Application/msedge.exe");
    }
    for (auto* root : {L"ProgramFiles", L"ProgramFiles(x86)", L"LOCALAPPDATA"}) {
        std::string r = env(root); if (r.empty()) continue;
        c.push_back(r + "/Google/Chrome/Application/chrome.exe");
    }
    for (auto& p : c) { std::error_code ec; if (fs::exists(P(p), ec)) return p; }
    std::string p = plat::findOnPath("msedge"); if (!p.empty()) return p;
    return plat::findOnPath("chrome");
}

static std::string winPath(const std::string& p) { std::string s = p; for (auto& ch : s) if (ch == '/') ch = '\\'; return s; }

// the profile's download folder is the inbox, without asking where to save
static void writePrefs(const std::string& profile) {
    std::string f = profile + "/Default/Preferences";
    std::error_code ec; fs::create_directories(P(profile + "/Default"), ec);
    json j = json::object();
    std::string txt;
    if (readFile(f, txt)) { try { j = json::parse(txt); } catch (...) { j = json::object(); } }
    if (!j.is_object()) j = json::object();
    std::string dir = winPath(incomingDir());
    if (jget<std::string>(j["download"], "default_directory", "") == dir && !jget(j["download"], "prompt_for_download", true)) return;
    j["download"]["default_directory"] = dir;
    j["download"]["prompt_for_download"] = false;
    j["download"]["directory_upgrade"] = true;
    j["savefile"]["default_directory"] = dir;
    j["profile"]["exit_type"] = "Normal";
    j["profile"]["exited_cleanly"] = true;
    writeFile(f, j.dump());
}

static bool s_watch = false;
static double s_lastPoll = 0;
struct Seen { unsigned long long bytes = 0; int stable = 0; };
static std::map<std::string, Seen> s_seen;

static bool moveFile(const std::string& from, const std::string& to) {
    std::error_code ec;
    if (fs::exists(P(to), ec)) fs::remove(P(to), ec);
    fs::rename(P(from), P(to), ec);
    if (!ec) return true;
    ec.clear(); fs::copy_file(P(from), P(to), fs::copy_options::overwrite_existing, ec);
    if (ec) return false;
    fs::remove(P(from), ec);
    return true;
}

// a finished download: keep it in the library; insert it when asked
static std::vector<std::string> file(const std::string& path) {
    std::vector<std::string> out;
    std::error_code ec; fs::create_directories(P(partsDir()), ec);
    std::string ext = fileExt(path);
    if (ext == "zip") {
        std::vector<ZipEntry> z; std::string err;
        if (!zipRead(path, z, &err)) { Log::warn("McMaster-Carr: %s: %s", fileName(path).c_str(), err.c_str()); return out; }
        for (auto& e : z) {
            std::string n = fileName(e.name);
            if (n.empty() || !insertable(fileExt(n))) continue;
            std::string to = partsDir() + "/" + n;   // the same part again replaces the older copy
            if (writeFile(to, e.data)) out.push_back(to);
        }
        fs::remove(P(path), ec);
        return out;
    }
    std::string to = partsDir() + "/" + fileName(path);
    if (moveFile(path, to)) out.push_back(to);
    else Log::warn("McMaster-Carr: could not move %s into the library", fileName(path).c_str());
    return out;
}

static void startWatching() {
    if (s_watch) return;
    s_watch = true;
    std::error_code ec; fs::create_directories(P(incomingDir()), ec);
    // files left from an earlier session go to the library only (not into this design)
    int n = 0;
    for (auto& e : fs::directory_iterator(P(incomingDir()), ec)) {
        if (!e.is_regular_file(ec)) continue;
        std::string p = U8(e.path()), x = fileExt(p);
        if (partial(x)) continue;
        n += (int)file(p).size();
    }
    if (n) Log::info("McMaster-Carr: %d earlier download(s) filed in the library", n);
    items(true);
}

bool watching() { return s_watch; }

bool open(App& app) {
    std::string exe = findBrowser();
    startWatching();
    app.showLibrary = true;
    if (exe.empty()) {
        Log::warn("McMaster-Carr: Microsoft Edge or Google Chrome is needed. Opening the site in your browser - save STEP files into %s", winPath(incomingDir()).c_str());
        plat::openUrl(kUrl);
        return false;
    }
    std::string local = env(L"LOCALAPPDATA");
    std::string profile = (local.empty() ? plat::userDir() : local + "/13STUDIO/4DCASE") + "/mcmaster_browser";
    writePrefs(profile);
    // over the right part of the 4D CASE window
    ImGuiIO& io = ImGui::GetIO();
    float dpi = std::max(1.0f, plat::dpiScale());
    int sx = 0, sy = 0; plat::input::clientToScreen(0, 0, sx, sy);
    int w = (int)std::min(1400.0f, io.DisplaySize.x * 0.55f), h = (int)(io.DisplaySize.y * 0.9f);
    int x = sx + (int)io.DisplaySize.x - w - (int)(40 * dpi), y = sy + (int)(io.DisplaySize.y * 0.05f);
    std::string cmd = "\"" + winPath(exe) + "\" --app=" + kUrl + " --user-data-dir=\"" + winPath(profile) + "\"" +
                      " --no-first-run --no-default-browser-check" +
                      strf(" --window-position=%d,%d --window-size=%d,%d", (int)(x / dpi), (int)(y / dpi), (int)(w / dpi), (int)(h / dpi));
    void* hp = plat::startDetached(cmd, "");
    if (!hp) { Log::error("McMaster-Carr: could not start %s", fileName(exe).c_str()); plat::openUrl(kUrl); return false; }
    plat::closeHandle(hp);
    Log::info("McMaster-Carr: pick a part, choose 3-D STEP (or IGES) under CAD and press Download - it is inserted here and kept in the LIBRARY");
    return true;
}

void poll(App& app) {
    if (!s_watch) return;
    double t = nowSec();
    if (t - s_lastPoll < 0.5) return;
    s_lastPoll = t;
    std::error_code ec;
    std::map<std::string, Seen> now;
    for (auto& e : fs::directory_iterator(P(incomingDir()), ec)) {
        if (!e.is_regular_file(ec)) continue;
        std::string p = U8(e.path()), x = fileExt(p);
        if (partial(x)) continue;
        unsigned long long b = (unsigned long long)e.file_size(ec);
        if (ec || b == 0) continue;
        Seen s = s_seen.count(p) ? s_seen[p] : Seen{};
        s.stable = s.bytes == b ? s.stable + 1 : 0;
        s.bytes = b;
        now[p] = s;
    }
    s_seen = now;
    for (auto& [p, s] : now) {
        if (s.stable < 1) continue;   // the same size on two polls: the browser has finished writing
        std::string x = fileExt(p);
        if (!insertable(x) && x != "zip") {
            file(p);
            Log::warn("McMaster-Carr: %s kept in the library; 4D CASE inserts 3-D STEP or 3-D IGES - pick one of those under CAD", fileName(p).c_str());
            continue;
        }
        for (auto& f : file(p)) {
            App* a = &app; app.deferred.push_back([a, f] { if (a->importFile(f)) Log::info("McMaster-Carr: inserted %s", fileStem(f).c_str()); });
        }
        s_seen.erase(p);
        items(true);
        app.requestRedraw(4);
    }
}

const std::vector<Item>& items(bool refresh) {
    static std::vector<Item> v;
    static double last = -10;
    double t = nowSec();
    if (!refresh && t - last < 2.0) return v;
    last = t;
    v.clear();
    std::error_code ec;
    fs::path root = P(libraryDir());
    if (!fs::exists(root, ec)) return v;
    for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (it->is_directory(ec) && it->path().filename() == "_incoming") { it.disable_recursion_pending(); continue; }
        if (!it->is_regular_file(ec)) continue;
        Item i; i.path = U8(it->path()); i.name = fileStem(i.path); i.ext = fileExt(i.path);
        if (!insertable(i.ext) && i.ext != "case") continue;
        i.folder = U8(it->path().parent_path().lexically_relative(root));
        if (i.folder == ".") i.folder.clear();
        i.bytes = (unsigned long long)it->file_size(ec);
        v.push_back(i);
    }
    std::sort(v.begin(), v.end(), [](const Item& a, const Item& b) { return a.folder != b.folder ? a.folder < b.folder : lower(a.name) < lower(b.name); });
    return v;
}

} // namespace mcm
} // namespace c4d
