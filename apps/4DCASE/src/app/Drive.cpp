// 4D CASE — Claude session and remote driving (AGENT > Connect Claude): see Drive.h.
#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#endif
#include "app/Drive.h"
#include "app/App.h"
#include "app/Agent.h"
#include "app/Platform.h"
#include "app/TestRec.h"
#include "api/Api.h"
#include "core/Log.h"
#include "core/Paths.h"
#include "core/Settings.h"
#include "core/Util.h"
#include "ui/UI.h"
#include "imgui.h"
#include "stb_image_write.h"
#include <glad/glad.h>
#include "kernel/Measure.h"
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <filesystem>
#include <deque>
#include <ctime>
#include <map>
#include <array>
#include <random>
#include <cmath>
#include <ctime>
#include <chrono>
#include <algorithm>
#include <functional>

namespace c4d {
namespace drive {
namespace fs = std::filesystem;
namespace in = plat::input;

// micro steps of one action, on the action's own clock
enum OpKind { OMove, OBtn, OKey, OChar, OWheel };
struct Op { double t; int kind; int a = 0, b = 0; };

struct Batch {
    int id = 0;
    json acts = json::array(), results = json::array();
    std::string out;                       // bridge result file ("" for API batches)
    std::string state = "queued";          // queued | running | done | error | interrupted | stopped
    std::string err;
    size_t i = 0;
    double t0 = 0, t1 = 0, tempo = 1, v0 = -1;   // v0: video time when it started
};

static bool s_on = false, s_control = false, s_paused = false, s_pauseReq = false;
static std::string s_why;
static std::deque<Batch> s_q;
static std::map<int, json> s_done;
static int s_next = 1;
static long long s_session = 0;   // wall-clock start of the session: a bridge client re-sends a batch a session restart cleared
static double s_t0 = 0, s_lastPoll = 0, s_lastState = 0, s_lastEnd = 0, s_recT0 = 0, s_lastMsg = 0;
static int s_msgN = 0;
static double s_beat = -1e9;               // when Claude's watcher last touched bridge/claude.json
static std::string s_beatText;
// bridge/claude.json, written by Claude: {status: "Reading your drawing", expires: <unix time>} - Claude is watching while
// the file keeps changing or until it expires; status is what Claude is doing (shown with a timer in the AGENT chat)
static std::string s_cStatus;
static double s_cExpires = 0, s_cStatusT0 = 0;
static double unixNow() { return (double)std::time(nullptr); }
static bool claudeWatching() { return nowSec() - s_beat < 12 || unixNow() < s_cExpires; }
static void readClaude(const std::string& t) {
    s_beatText = t; s_beat = nowSec();
    json j; try { j = json::parse(t); } catch (...) { return; }
    s_cExpires = jget(j, "expires", 0.0);
    std::string st = jget(j, "status", std::string());
    if (st != s_cStatus) { s_cStatus = st; s_cStatusT0 = nowSec(); }
}
static bool s_rec = false, s_prevPresent = false, s_prevExternal = false;
static std::string s_recBase;
static json s_timeline = json::array();
static double s_tempo = 1;
static std::mt19937 s_rng(13);

// the action being played
static bool s_started = false, s_pressed = false;
static double s_actT0 = 0, s_actEnd = 0, s_resolveT0 = 0;
static std::vector<Op> s_ops;
static size_t s_opi = 0;
static int s_heldBtn = 0;                  // bits: mouse buttons we hold
static long s_frame = 0, s_moveFrame = -100, s_opFrame = -100;   // frames drawn; when the cursor last moved / input last went in
static std::vector<int> s_heldKeys;        // keys we hold
static json s_actRes;
struct Shot { std::string path; int w; };
static std::vector<Shot> s_shots;          // written after this frame's UI is drawn
static int s_shotFrames = 0;

bool on() { return s_on; }
bool control() { return s_on && s_control; }
bool paused() { return s_paused; }
bool busy() { return s_on && !s_q.empty() && !s_paused; }
static double thinking() { double t = std::max(s_lastEnd, s_lastMsg); return s_on && s_q.empty() && t > 0 ? nowSec() - t : 0; }

// Documents\4D CASE: the same place wherever 4D CASE runs from (a zip opened in Explorer runs from a temp folder)
static std::string home() {
    if (c4dfolder::ready()) return c4dfolder::place("");      // with MCP everything goes into the work folder
    if (plat::background()) return Paths::user();   // a hidden copy never touches the designer's own session folder
    std::string d = plat::documentsDir();
    return d.empty() ? Paths::root() : d + "/4D CASE";
}
static std::string cleanDir(std::string f) {
    f = trim(f);
    if (f.size() >= 2 && f.front() == '"' && f.back() == '"') f = f.substr(1, f.size() - 2);   // pasted "C:\path"
    for (auto& c : f) if (c == '\\') c = '/';
    while (f.size() > 3 && f.back() == '/') f.pop_back();
    return f;
}
static std::string bridge(const std::string& dir) { const std::string d = cleanDir(dir); return dir.empty() || !c4dfolder::mayWrite(d) ? home() + "/bridge" : d; }
std::string folder() { return bridge(S().driveFolder); }

Probe probe(const std::string& dir0) {
    Probe r;
    std::string dir = bridge(dir0);
    if (!c4dfolder::mayStore(dir)) { r.state = 0; r.text = "Choose a work folder first (SETTINGS > Control)"; return r; }
    std::error_code ec;
    fs::create_directories(P(dir), ec);
    std::string t = dir + "/.route_check";
    if (!writeFile(t, "4D CASE")) { r.state = 0; r.text = "Cannot write to this folder"; return r; }
    fs::remove(P(t), ec);
    r.state = 1; r.text = "Folder OK - waiting for Claude to connect";
    std::string cj;
    if (readFile(dir + "/claude.json", cj)) {
        json j; try { j = json::parse(cj); } catch (...) {}
        double exp = j.is_object() ? jget(j, "expires", 0.0) : 0.0;
        auto mt = fs::last_write_time(P(dir + "/claude.json"), ec);
        double age = ec ? 1e9 : std::chrono::duration<double>(fs::file_time_type::clock::now() - mt).count();
        if (exp > (double)std::time(nullptr) || age < 15) { r.state = 2; r.text = "Claude is connected through this folder"; }
    }
    return r;
}

std::string pickFolder(const std::string& title) {
    if (plat::background()) return "";
#ifdef _WIN32
    std::wstring wt(title.begin(), title.end());
    BROWSEINFOW bi{}; bi.hwndOwner = (HWND)plat::nativeWindow(); bi.lpszTitle = wt.c_str(); bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_EDITBOX;
    PIDLIST_ABSOLUTE id = SHBrowseForFolderW(&bi);
    if (!id) return "";
    wchar_t buf[MAX_PATH * 2] = {0}; std::string r;
    if (SHGetPathFromIDListW(id, buf)) { int n = WideCharToMultiByte(CP_UTF8, 0, buf, -1, nullptr, 0, nullptr, nullptr); r.resize(n > 0 ? n - 1 : 0); WideCharToMultiByte(CP_UTF8, 0, buf, -1, &r[0], n, nullptr, nullptr); }
    CoTaskMemFree(id);
    return r;
#else
    (void)title; return "";
#endif
}

// paths in actions may be relative to the bridge folder (assets Claude placed there)
static std::string inBridge(const std::string& p) {
    bool abs = !p.empty() && (p[0] == '/' || p[0] == '\\' || (p.size() > 1 && p[1] == ':'));
    return abs ? p : folder() + "/" + p;
}
// a point the cursor would click in the 3D view must not be under a floating panel (AGENT, TIPS, a tool dialog, the view cube)
static bool covered(ImVec2 pt, std::string& by) {
    for (auto& kv : ui::uiRects()) {
        if (kv.first.compare(0, 4, "win:") != 0) continue;
        auto& r = kv.second;
        if (pt.x >= r[0] && pt.x <= r[2] && pt.y >= r[1] && pt.y <= r[3]) { by = kv.first.substr(4); return true; }
    }
    return false;
}
static double rnd(double a, double b) { return std::uniform_real_distribution<double>(a, b)(s_rng); }
static double since0() { return std::round((nowSec() - s_t0) * 100) / 100; }
static double videoT() { return s_rec ? std::round(testrec::videoNow() * 100) / 100 : -1; }

static void writeAtomic(const std::string& path, const std::string& text) {
    std::string tmp = path + ".tmp";
    if (!writeFile(tmp, text)) return;
    std::error_code ec; fs::rename(P(tmp), P(path), ec);
    if (ec) { fs::remove(P(path), ec); fs::rename(P(tmp), P(path), ec); }
}

// ---------------------------------------------------------------- releasing what we hold
static void releaseAll() {
    for (int b = 0; b < 3; b++) if (s_heldBtn & (1 << b)) in::button(b, false);
    for (auto it = s_heldKeys.rbegin(); it != s_heldKeys.rend(); ++it) in::key(*it, false);
    s_heldBtn = 0; s_heldKeys.clear();
}

// ---------------------------------------------------------------- targets
// [x, y] (window px) | "ui-name" | {ui, fx, fy, dx, dy} | {world: [x, y, z]} | {vp: [fx, fy]}
// returns 0 ok, 1 not there yet (a dialog still opening), 2 error
static int resolve(App& app, const json& t, ImVec2& out, std::string& err) {
    auto fromUi = [&](const std::string& name, float fx, float fy, float dx, float dy) {
        auto& r = ui::uiRects(); auto it = r.find(name);
        if (it == r.end()) { err = "no '" + name + "' on screen"; return 1; }
        auto& a = it->second;
        // use a widget only once it has stayed put for two frames: a popup that just opened is first laid out at the
        // cursor and moves to its place one frame later, a window that just appeared may still be settling
        static std::map<std::string, std::pair<long, std::array<float, 4>>> seen;
        auto sk = seen.find(name);
        if (sk == seen.end() || sk->second.second != a) { seen[name] = {s_frame, a}; err = "'" + name + "' still moving"; return 1; }
        if (s_frame - sk->second.first < 1) { err = "'" + name + "' still moving"; return 1; }
        out = ImVec2(a[0] + (a[2] - a[0]) * fx + dx, a[1] + (a[3] - a[1]) * fy + dy);
        // a wide widget (a browser row) partly under a floating panel (AGENT): click a part of it that is not covered
        std::string by;
        if (name.compare(0, 4, "win:") != 0 && covered(out, by)) {
            auto& w = r.at("win:" + by);
            bool chrome = !name.compare(0, 4, "btn:") || !name.compare(0, 8, "browser:") || !name.compare(0, 4, "grp:");
            bool inside = !chrome && a[0] >= w[0] && a[2] <= w[2] && a[1] >= w[1] && a[3] <= w[3];   // the widget is on that panel
            if (!inside) {
                for (int k = 0; k <= 18; ++k) {
                    float f = 0.05f + 0.05f * k;
                    ImVec2 q(a[0] + (a[2] - a[0]) * f, out.y);
                    std::string by2;
                    if (!covered(q, by2)) { out = q; return 0; }
                }
                err = "'" + name + "' is under the " + by + " panel"; return 2;
            }
        }
        return 0;
    };
    if (t.is_array() && t.size() >= 2 && t[0].is_number()) { out = ImVec2(t[0].get<float>(), t[1].get<float>()); return 0; }
    if (t.is_string()) return fromUi(t.get<std::string>(), 0.5f, 0.5f, 0, 0);
    if (t.is_object()) {
        float dx = jget(t, "dx", 0.0f), dy = jget(t, "dy", 0.0f);
        if (t.contains("ui")) return fromUi(t["ui"].get<std::string>(), jget(t, "fx", 0.5f), jget(t, "fy", 0.5f), dx, dy);
        if (t.contains("world")) {
            auto w = t["world"];
            if (!app.toScreen(V3(w[0].get<double>(), w[1].get<double>(), w.size() > 2 ? w[2].get<double>() : 0.0), out)) { err = "point is behind the camera"; return 2; }
            out.x += dx; out.y += dy;
            if (out.x < app.vpX || out.y < app.vpY || out.x > app.vpX + app.vpW || out.y > app.vpY + app.vpH) { err = strf("point is outside the viewport (%.0f, %.0f) - frame the view first", out.x, out.y); return 2; }
            std::string by; if (!jget(t, "anywhere", false) && covered(out, by)) { err = strf("point (%.0f, %.0f) is under the %s panel - frame the view or move the panel", out.x, out.y, by.c_str()); return 2; }
            return 0;
        }
        if (t.contains("vp")) {
            auto v = t["vp"]; out = ImVec2(app.vpX + app.vpW * v[0].get<float>() + dx, app.vpY + app.vpH * v[1].get<float>() + dy);
            std::string by; if (!jget(t, "anywhere", false) && covered(out, by)) { err = strf("point (%.0f, %.0f) is under the %s panel", out.x, out.y, by.c_str()); return 2; }
            return 0;
        }
    }
    err = "bad target " + t.dump(); return 2;
}

// ---------------------------------------------------------------- references in API parameters
// "last-sketch" -> the newest sketch feature id, "last-body" / "body-2" -> the newest / second newest body id;
// select {kind: profile, owner: last-sketch, sub: largest | smallest | <i>} picks a profile by size
static json resolveRefs(App& app, json p) {
    auto lastSketch = [&]() { auto& f = app.doc().feats(); for (int i = app.doc().marker() - 1; i >= 0; i--) if (f[i].type == "sketch" && !f[i].suppressed) return f[i].id; return -1; };
    auto bodyBack = [&](int k) { auto& b = app.doc().state().bodies; return k >= 1 && k <= (int)b.size() ? b[b.size() - k].id : -1; };
    std::function<void(json&)> walk = [&](json& v) {
        if (v.is_string()) {
            std::string t = v;
            if (t == "last-sketch") v = lastSketch();
            else if (t == "last-plane") { auto& f = app.doc().feats(); for (int i = app.doc().marker() - 1; i >= 0; i--) if (f[i].type == "cplane" && !f[i].suppressed) { v = f[i].id * 100; break; } }
            else if (t == "last-body") v = bodyBack(1);
            else if (t.size() > 5 && t.compare(0, 5, "body-") == 0 && isdigit((unsigned char)t[5])) v = bodyBack(atoi(t.c_str() + 5));
            else if (t.size() > 5 && t.compare(0, 5, "name:") == 0) { for (auto& b : app.doc().state().bodies) if (b.name == t.substr(5)) { v = b.id; break; } }   // a body by its name
        } else if (v.is_array() || v.is_object()) for (auto& e : v) walk(e);
    };
    walk(p);
    if (p.is_object() && jget(p, "kind", std::string()) == "profile" && p.contains("sub") && p["sub"].is_string() && p.contains("owner")) {
        std::string how = p["sub"]; int best = 0; double ba = how == "smallest" ? 1e300 : -1;
        if (const SketchObj* so = app.doc().state().sketch(p["owner"].get<int>()))
            for (size_t i = 0; i < so->profiles.size(); i++) {
                GProp_GProps g; measure::placeSurface(so->profiles[i], g); double a = g.Mass();
                if (how == "smallest" ? a < ba : a > ba) { ba = a; best = (int)i; }
            }
        p["sub"] = best;
    }
    return p;
}

// ---------------------------------------------------------------- plans of micro steps
static void pathOps(double& t, int x0, int y0, int x1, int y1, double dur) {
    double dx = x1 - x0, dy = y1 - y0, dist = std::hypot(dx, dy);
    if (dist < 2) { s_ops.push_back({t, OMove, x1, y1}); return; }
    // a person's hand: minimum-jerk speed profile on a gently bent path
    double px = -dy / dist, py = dx / dist, bend = rnd(-0.1, 0.1) * std::min(dist, 600.0);
    double cx = x0 + dx / 2 + px * bend, cy = y0 + dy / 2 + py * bend;
    int n = std::max(8, (int)(dur * 120));
    for (int i = 1; i <= n; i++) {
        double u = (double)i / n, e = u * u * u * (10 - 15 * u + 6 * u * u);
        double bx = (1 - e) * (1 - e) * x0 + 2 * (1 - e) * e * cx + e * e * x1, by = (1 - e) * (1 - e) * y0 + 2 * (1 - e) * e * cy + e * e * y1;
        s_ops.push_back({t + dur * u, OMove, (int)std::lround(bx), (int)std::lround(by)});
    }
    t += dur;
}
static double moveDur(double dist, double tempo, const json& a) {
    if (a.contains("dur")) return std::max(0.02, a["dur"].get<double>());
    return std::min(1.1, 0.28 + dist / 1500) * tempo;
}
static bool screenOf(ImVec2 c, int& sx, int& sy) { return in::clientToScreen(c.x, c.y, sx, sy); }
static int btnOf(const json& a) { std::string b = jget(a, "button", std::string("left")); return b == "right" ? 1 : b == "middle" ? 2 : 0; }
static std::vector<int> modsOf(const json& a) {
    std::vector<int> v; if (a.contains("mods")) for (auto& m : a["mods"]) { int k = in::vkOf(m.get<std::string>()); if (k) v.push_back(k); } return v;
}
static bool chord(const std::string& s, std::vector<int>& mods, int& vk) {
    auto parts = split(s, '+'); mods.clear(); vk = 0;
    if (s == "+") { vk = in::vkOf("+"); return vk != 0; }
    for (size_t i = 0; i < parts.size(); i++) {
        int k = in::vkOf(trim(parts[i]));
        if (!k) return false;
        if (i + 1 < parts.size()) mods.push_back(k); else vk = k;
    }
    return vk != 0;
}

// plan an action: 0 ok (ops ready), 1 wait (target not there yet), 2 error
static int plan(App& app, Batch& b, const json& a, std::string& err) {
    std::string d = jget(a, "do", std::string());
    double tempo = b.tempo * s_tempo, t = 0;
    s_ops.clear(); s_opi = 0; s_pressed = false;
    int cx = 0, cy = 0; in::cursorPos(cx, cy);
    auto target = [&](const char* key, int& sx, int& sy) -> int {
        ImVec2 c; int r = resolve(app, a[key], c, err); if (r) return r;
        if (!screenOf(c, sx, sy)) { err = "window not available"; return 2; }
        s_actRes["at"] = {std::lround(c.x), std::lround(c.y)};
        return 0;
    };
    if (d == "move" || d == "click" || d == "dclick" || d == "rclick") {
        int sx = cx, sy = cy;
        if (a.contains("to")) { int r = target("to", sx, sy); if (r) return r; pathOps(t, cx, cy, sx, sy, moveDur(std::hypot(sx - cx, sy - cy), tempo, a)); }
        if (d == "move") { t += jget(a, "pause", 0.1) * tempo; s_actEnd = t; return 0; }
        int bt = d == "rclick" ? 1 : btnOf(a), count = d == "dclick" ? 2 : jget(a, "count", 1);
        auto mods = modsOf(a);
        t += jget(a, "hover", 0.16) * tempo;
        for (int k : mods) { s_ops.push_back({t, OKey, k, 1}); t += 0.05; }
        for (int c = 0; c < count; c++) { s_ops.push_back({t, OBtn, bt, 1}); t += 0.06; s_ops.push_back({t, OBtn, bt, 0}); t += 0.09; }
        for (auto it = mods.rbegin(); it != mods.rend(); ++it) { s_ops.push_back({t, OKey, *it, 0}); t += 0.04; }
        s_actEnd = t + jget(a, "after", 0.22) * tempo;
        return 0;
    }
    if (d == "down" || d == "up") {
        if (a.contains("to")) { int sx, sy; int r = target("to", sx, sy); if (r) return r; pathOps(t, cx, cy, sx, sy, moveDur(std::hypot(sx - cx, sy - cy), tempo, a)); }
        s_ops.push_back({t, OBtn, btnOf(a), d == "down" ? 1 : 0}); s_actEnd = t + 0.05; return 0;
    }
    if (d == "drag" || d == "orbit" || d == "pan") {
        int sx = cx, sy = cy;
        int bt = d == "drag" ? btnOf(a) : 2;
        auto mods = modsOf(a); if (d == "orbit") mods = {in::vkOf("shift")};
        std::vector<std::pair<int, int>> pts;
        if (d == "drag") {
            if (a.contains("from")) { int r = target("from", sx, sy); if (r) return r; }
            json tos = a.value("to", json());
            if (tos.is_array() && tos.size() && (tos[0].is_array() || tos[0].is_object() || tos[0].is_string())) {
                for (auto& tt : tos) { ImVec2 c; int r = resolve(app, tt, c, err); if (r) return r; int px, py; screenOf(c, px, py); pts.push_back({px, py}); }
            } else { int px, py; int r = target("to", px, py); if (r) return r; pts.push_back({px, py}); }
        } else {
            // orbit {yaw, pitch} (degrees, Shift + middle drag) / pan {dx, dy} (px, middle drag), from {at} or the viewport centre
            ImVec2 c(app.vpX + app.vpW * 0.5f, app.vpY + app.vpH * 0.5f);
            if (a.contains("at")) { int r = resolve(app, a["at"], c, err); if (r) return r; }
            screenOf(c, sx, sy);
            double ex, ey;
            if (d == "orbit") { ex = -jget(a, "yaw", 0.0) * M_PI / 180 / 0.008; ey = -jget(a, "pitch", 0.0) * M_PI / 180 / 0.008; }
            else { ex = jget(a, "dx", 0.0); ey = jget(a, "dy", 0.0); }
            // start off-centre so the drag stays on the canvas
            sx -= (int)(ex / 2); sy -= (int)(ey / 2);
            pts.push_back({sx + (int)ex, sy + (int)ey});
        }
        pathOps(t, cx, cy, sx, sy, moveDur(std::hypot(sx - cx, sy - cy), tempo, json::object()));
        t += 0.12 * tempo;
        for (int k : mods) { s_ops.push_back({t, OKey, k, 1}); t += 0.06; }
        s_ops.push_back({t, OBtn, bt, 1}); t += 0.08;
        int px = sx, py = sy;
        double total = 0; for (auto& p : pts) { total += std::hypot(p.first - px, p.second - py); px = p.first; py = p.second; }
        double dur = a.contains("dur") ? a["dur"].get<double>() : std::min(2.5, 0.35 + total / 700) * tempo;
        px = sx; py = sy;
        for (auto& p : pts) { double seg = total > 0 ? dur * std::hypot(p.first - px, p.second - py) / total : dur; pathOps(t, px, py, p.first, p.second, std::max(0.05, seg)); px = p.first; py = p.second; }
        t += 0.06;
        s_ops.push_back({t, OBtn, bt, 0}); t += 0.05;
        for (auto it = mods.rbegin(); it != mods.rend(); ++it) { s_ops.push_back({t, OKey, *it, 0}); t += 0.04; }
        s_actEnd = t + jget(a, "after", 0.25) * tempo;
        return 0;
    }
    if (d == "wheel" || d == "zoom") {
        if (a.contains("to")) { int sx, sy; int r = target("to", sx, sy); if (r) return r; pathOps(t, cx, cy, sx, sy, moveDur(std::hypot(sx - cx, sy - cy), tempo, a)); t += 0.12 * tempo; }
        int n = jget(a, "clicks", -1), step = n < 0 ? -1 : 1;
        for (int k = 0; k != n; k += step) { s_ops.push_back({t, OWheel, step}); t += jget(a, "every", 0.09); }
        s_actEnd = t + 0.2 * tempo;
        return 0;
    }
    if (d == "key") {
        std::vector<int> mods; int vk;
        if (!chord(jget(a, "key", std::string()), mods, vk)) { err = "unknown key '" + jget(a, "key", std::string()) + "'"; return 2; }
        int times = std::max(1, jget(a, "times", 1));
        for (int r = 0; r < times; r++) {
            for (int k : mods) { s_ops.push_back({t, OKey, k, 1}); t += 0.05; }
            s_ops.push_back({t, OKey, vk, 1}); t += 0.06; s_ops.push_back({t, OKey, vk, 0}); t += 0.04;
            for (auto it = mods.rbegin(); it != mods.rend(); ++it) { s_ops.push_back({t, OKey, *it, 0}); t += 0.03; }
            t += 0.12 * tempo;
        }
        s_actEnd = t + jget(a, "after", 0.2) * tempo;
        return 0;
    }
    if (d == "type") {
        std::string s = jget(a, "text", std::string());
        double cps = jget(a, "cps", 11.0) / std::max(0.1, tempo);
        // utf-8 -> code points
        for (size_t i = 0; i < s.size();) {
            unsigned c = (unsigned char)s[i]; int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
            unsigned cp = n == 1 ? c : n == 2 ? c & 0x1F : n == 3 ? c & 0x0F : c & 0x07;
            for (int k = 1; k < n && i + k < s.size(); k++) cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3F);
            i += n;
            s_ops.push_back({t, OChar, (int)cp}); t += (1.0 / cps) * rnd(0.7, 1.35);
        }
        s_actEnd = t + jget(a, "after", 0.25) * tempo;
        return 0;
    }
    if (d == "wait") { s_actEnd = jget(a, "s", 1.0) * (jget(a, "scaled", true) ? tempo : 1.0); return 0; }
    if (d == "until") { s_actEnd = jget(a, "timeout", 6.0); return 0; }
    if (d == "focus") { in::bringToFront(); s_actEnd = 0.15; return 0; }
    // instant actions
    if (d == "api") {
        std::string m = jget(a, "method", std::string());
        json prm = resolveRefs(app, a.value("params", json::object()));
        if (prm.is_object() && prm.contains("path") && prm["path"].is_string()) prm["path"] = inBridge(prm["path"].get<std::string>());
        if (prm.is_object() && prm.contains("images") && prm["images"].is_array()) for (auto& im : prm["images"]) if (im.is_string()) im = inBridge(im.get<std::string>());
        api::Remote remote;
        json r = api::call(app, m, prm);
        s_actRes["result"] = r.value("result", json());
        if (!r.value("ok", false)) { err = r.value("error", std::string("failed")); return 2; }
        if (!isAgentReadOnly(m) && jget(a, "echo", true)) {
            agent().step(agentStepText(m, a.value("params", json::object())));
            if (S().agentFollow && jget(a, "follow", true) && !app.inSketch()) app.fitView(true);
        }
        s_actEnd = jget(a, "after", 0.0) * tempo;
        return 0;
    }
    if (d == "say") {
        std::vector<std::string> im; for (auto& i : a.value("images", json::array())) im.push_back(inBridge(i.get<std::string>()));
        agent().say(jget(a, "text", std::string()), im); s_actEnd = jget(a, "after", 0.0); return 0;
    }
    if (d == "ask") {   // an Ask card in the AGENT chat: {text, options: [{label, desc}], multi}; the answer comes back in inbox/
        json r = api::call(app, "agent.ask", a);
        if (!r.value("ok", false)) { err = r.value("error", std::string("ask failed")); return 2; }
        s_actEnd = 0; return 0;
    }
    if (d == "tips") {
        json r = jget(a, "hide", false) ? api::call(app, "tips.hide", json::object()) : api::call(app, "tips.show", a);
        if (!r.value("ok", false)) { err = r.value("error", std::string("tips failed")); return 2; }
        s_actEnd = jget(a, "after", 0.0); return 0;
    }
    if (d == "shot") {
        std::string name = jget(a, "name", strf("shot_%d_%d", b.id, (int)b.i));
        std::string path = folder() + "/out/" + name + ".png";
        if (!c4dfolder::mayStore(path)) { err = c4dfolder::refusal(path); return 2; }
        s_shots.push_back({path, jget(a, "w", 1600)}); s_shotFrames = 2;
        s_actRes["file"] = path; s_actRes["name"] = name + ".png";
        s_actEnd = 0.05; return 0;
    }
    err = "unknown action '" + d + "'"; return 2;
}

// ---------------------------------------------------------------- conditions for "until"
static bool condition(App& app, const json& a, std::string& what) {
    if (a.contains("ui")) {
        bool there = ui::uiRects().count(a["ui"].get<std::string>()) > 0, gone = jget(a, "gone", false);
        what = (gone ? "'" + a["ui"].get<std::string>() + "' to close" : "'" + a["ui"].get<std::string>() + "'");
        return gone ? !there : there;
    }
    if (a.contains("tool")) { std::string t = a["tool"]; what = "tool " + t; return app.tool && lower(app.tool->title()) == lower(t); }
    if (jget(a, "notool", false)) { what = "no active tool"; return !app.tool; }
    if (a.contains("sketch")) { bool s = a["sketch"]; what = s ? "sketch mode" : "sketch mode to end"; return app.inSketch() == s; }
    if (jget(a, "idle", false)) { what = "camera to settle"; return app.tabs.empty() || !app.tab().cam.animating; }
    what = "nothing"; return true;
}

// ---------------------------------------------------------------- batches
static json summary(App& app, const Batch& b) {
    json st = app.call("app.status", json::object()).value("result", json::object());
    json o = {{"id", b.id}, {"state", b.state}, {"results", b.results}, {"t0", b.t0}, {"t1", b.t1},
              {"status", {{"tool", st.value("tool", std::string())}, {"sketchMode", st.value("sketchMode", false)}, {"bodies", st.value("bodies", 0)},
                          {"features", st.value("features", 0)}, {"selection", st.value("selection", 0)}}}};
    if (!b.err.empty()) o["error"] = b.err;
    return o;
}
static void finish(App& app, Batch& b, const std::string& state, const std::string& err = "") {
    releaseAll();
    b.state = state; b.err = err; b.t1 = since0();
    json o = summary(app, b);
    s_done[b.id] = o;
    s_timeline.push_back({{"batch", b.id}, {"state", state}, {"t0", b.t0}, {"t1", b.t1}, {"video_t0", b.v0}, {"video_t1", videoT()}, {"actions", (int)b.acts.size()}});
    if (!b.out.empty()) writeAtomic(b.out, o.dump(1));
    if (state != "done") Log::warn("Claude drive: batch %d %s%s%s", b.id, state.c_str(), err.empty() ? "" : " - ", err.c_str());
    s_started = false; s_lastEnd = nowSec();
}

json submit(App& app, const json& acts, double tempo, const std::string& out) {
    Batch b; b.id = s_next++; b.acts = acts.is_array() ? acts : json::array(); b.out = out; b.tempo = std::max(0.05, tempo);
    if (!s_on) { b.state = "rejected"; b.err = "no Claude session (AGENT > Connect Claude)"; json o = summary(app, b); if (!out.empty()) writeAtomic(out, o.dump(1)); s_done[b.id] = o; return json{{"id", b.id}, {"state", "rejected"}, {"error", b.err}}; }
    s_q.push_back(b);
    app.requestRedraw(2);
    return json{{"id", b.id}, {"state", "queued"}, {"queued", (int)s_q.size()}};
}

json status(App& app, int id) {
    if (id < 0) return state(app);
    for (auto& b : s_q) if (b.id == id) return json{{"id", id}, {"state", b.state}, {"done", (int)b.i}, {"of", (int)b.acts.size()}, {"paused", s_paused}};
    auto it = s_done.find(id); if (it != s_done.end()) return it->second;
    throw std::runtime_error("no such batch");
}

json state(App& app) {
    json st = app.call("app.status", json::object()).value("result", json::object());
    int wx = 0, wy = 0; in::clientToScreen(0, 0, wx, wy);
    ImGuiIO& io = ImGui::GetIO();
    json o = {{"on", s_on}, {"session", s_session}, {"control", s_control}, {"paused", s_paused}, {"messages", s_msgN}, {"claude_watching", claudeWatching()}, {"why", s_why}, {"busy", busy()}, {"queued", (int)s_q.size()}, {"batch", s_q.empty() ? -1 : s_q.front().id},
              {"next_id", s_next}, {"thinking_s", std::round(thinking() * 10) / 10}, {"t", since0()}, {"recording", s_rec}, {"rec_paused", testrec::paused()}, {"video", s_recBase},
              {"video_t", videoT()}, {"foreground", in::foreground()}, {"window", {wx, wy, (int)io.DisplaySize.x, (int)io.DisplaySize.y}},
              {"viewport", {app.vpX, app.vpY, app.vpW, app.vpH}}, {"version", st.value("version", std::string())}, {"tool", st.value("tool", std::string())},
              {"sketchMode", st.value("sketchMode", false)}, {"bodies", st.value("bodies", 0)}, {"features", st.value("features", 0)},
              {"selection", st.value("selection", 0)}, {"frameHidden", plat::driveOverlayHidden()}, {"folder", folder()}};
    return o;
}

static void writeState(App& app) { std::error_code ec; fs::create_directories(P(folder()), ec); writeAtomic(folder() + "/state.json", state(app).dump(1)); }

// ---------------------------------------------------------------- session / control / pause
void start(App& app, const json& opt) {
    if (s_on) return;
    if (!app.needMcp("A Claude session", [&app, opt] { start(app, opt); })) return;   // pick / turn on MCP first, then connect
    s_on = true; s_session = (long long)std::time(nullptr); s_control = false; s_paused = s_pauseReq = false; s_why.clear(); s_t0 = nowSec(); s_lastEnd = s_lastMsg = 0; s_timeline = json::array();
    s_beat = -1e9; s_beatText.clear(); s_cStatus.clear(); s_cExpires = 0;
    { std::error_code e2; fs::remove(P(folder() + "/claude.json"), e2); }   // a stale one would say Claude is connected; a live watcher rewrites it at once
    s_tempo = jget(opt, "tempo", 1.0);
    std::error_code ec;
    for (const char* sub : {"/cmd", "/out", "/inbox"}) {
        fs::create_directories(P(folder() + sub), ec);
        for (auto& e : fs::directory_iterator(P(folder() + sub), ec)) fs::remove(e.path(), ec);   // last session's files
    }
    in::startWatch();
    s_prevExternal = agent().external; agent().external = true;
    agent().inbox();                       // older messages were for someone else
    s_msgN = 0;
    S().showStatus = true;
    s_rec = false; s_recBase.clear();
    if (!plat::background() && jget(opt, "record", S().driveRecord)) {
        try {
            // videos beside the bridge folder when one is set, else Documents\4D CASE\videos
            std::string vdir = S().driveFolder.empty() || c4dfolder::ready() ? home() + "/videos" : U8(fs::path(P(folder())).parent_path()) + "/videos";
            json r = testrec::start(app, {{"fps", 30}, {"max", 4 * 3600}, {"name", "claude"}, {"dir", vdir}});
            s_rec = r.value("recording", false); s_recBase = r.value("base", std::string()); s_recT0 = nowSec();
        } catch (const std::exception& e) { Log::warn("Claude session: recording did not start (%s)", e.what()); }
    }
    agent().info(std::string("Claude session started") + (s_rec ? " (recording the screen)" : "") +
                 ". Paste a drawing, tell Claude what to build and Send. While Claude drives: Esc stops it, P pauses (or shake the mouse hard).");
    Log::info("Claude session: on (bridge %s)%s", folder().c_str(), s_rec ? ", recording" : "");
    writeState(app);
    app.requestRedraw(3);
}

static void modalTick(App& app);
static void takeControl(App& app) {
    if (s_control) return;
    s_control = true;
    App* ap = &app; plat::setModalPump([ap] { modalTick(*ap); });
    s_prevPresent = S().presentMode; if (S().drivePresent) S().presentMode = true;
    in::setArmed(true);
    in::takeUserEvents();
    Log::info("Claude drive: Claude has the cursor (Esc stops, P pauses)");
    app.requestRedraw(3);
}

void release(App& app, const std::string& why) {
    if (!s_on) return;
    releaseAll();
    while (!s_q.empty()) { finish(app, s_q.front(), "stopped", why); s_q.pop_front(); }
    if (s_control) {
        s_control = false; s_paused = s_pauseReq = false; s_why.clear();
        plat::setModalPump(nullptr);
        in::setArmed(false);
        plat::driveOverlay(false, 0, "");
        S().presentMode = s_prevPresent;
        if (why != "done") agent().info("Claude gave the cursor back (" + why + ").");
        Log::info("Claude drive: cursor back to the designer (%s)", why.c_str());
    }
    writeState(app);
    app.requestRedraw(3);
}

void end(App& app, const std::string& why) {
    if (!s_on) return;
    release(app, why);
    s_on = false;
    in::stopWatch();
    agent().external = s_prevExternal;
    json tl = {{"started", timeStamp()}, {"video", s_recBase}, {"video_offset", s_rec ? s_recT0 - s_t0 : 0.0}, {"batches", s_timeline}, {"why", why}};
    writeAtomic(folder() + "/out/timeline.json", tl.dump(1));
    if (s_rec) { if (!s_recBase.empty()) writeFile(s_recBase + ".drive.json", tl.dump(1)); testrec::stop(); s_rec = false; }
    agent().info("Claude session ended (" + why + ")" + (s_recBase.empty() ? "." : ". Saving the video ..."));
    Log::info("Claude session: off (%s)", why.c_str());
    writeState(app);
    app.requestRedraw(3);
}

void pause(bool p, const std::string& why) {
    if (!s_on || !s_control) return;
    if (p) {
        if (s_paused) return;
        s_why = why;
        if (s_q.empty() || !s_started || (!s_heldBtn && s_heldKeys.empty() && !s_pressed)) {
            s_paused = true; if (s_started && !s_pressed) s_started = false;   // replan the move from wherever the designer leaves the cursor
            releaseAll();
        } else s_pauseReq = true;          // finish the click / key first
        Log::info("Claude drive: paused (%s)", why.c_str());
    } else {
        if (!s_paused && !s_pauseReq) return;
        s_paused = s_pauseReq = false; s_why.clear(); in::takeUserEvents();
        Log::info("Claude drive: resumed");
    }
}

bool watching() { return s_on && claudeWatching(); }

Activity activity() {
    Activity a;
    if (!s_on) return a;
    double now = nowSec();
    bool here = claudeWatching(), statusOn = here && !s_cStatus.empty();
    if (s_paused) { a.kind = 3; a.text = "Paused - you have the cursor. P (or Resume on the bar) lets Claude go on, Esc stops it."; return a; }
    if (!s_q.empty()) {
        a.kind = 1; a.text = "Claude is driving" + (statusOn ? " - " + s_cStatus : std::string());
        a.seconds = s_q.front().t0 > 0 ? since0() - s_q.front().t0 : 0; return a;
    }
    if (statusOn) { a.kind = 1; a.text = s_cStatus; a.seconds = now - s_cStatusT0; return a; }
    if (s_lastMsg > s_lastEnd) {
        if (here) { a.kind = 1; a.text = "Claude received your message"; a.seconds = now - s_lastMsg; }
        else { a.kind = 3; a.text = "Claude is not connected right now - your message waits for it."; }
        return a;
    }
    if (s_control) { a.kind = 1; a.text = "Claude is thinking about the next step"; a.seconds = now - s_lastEnd; return a; }
    a.kind = here ? 2 : 3;
    a.text = here ? "Claude is connected - paste a drawing, say what to build, Send." : "Waiting for Claude to connect - you can already send your message.";
    return a;
}

// ---------------------------------------------------------------- bridge folder
// designer messages (text, pasted drawings, answers to Ask cards) -> inbox/msg_<n>.json (+ the images beside it)
static void writeInbox(App& app) {
    json msgs = agent().inbox();
    if (msgs.empty()) return;
    std::error_code ec;
    for (auto& m : msgs) {
        int n = ++s_msgN;
        json imgs = json::array(); int k = 0;
        for (auto& im : m.value("images", json::array())) {
            std::string src = im.get<std::string>(); for (auto& c : src) if (c == '\\') c = '/';
            std::string ext = fileExt(src); std::string dst = folder() + strf("/inbox/msg_%03d_img%d", n, ++k) + (ext.empty() ? ".png" : (ext[0] == '.' ? ext : "." + ext));
            fs::copy_file(P(src), P(dst), fs::copy_options::overwrite_existing, ec);
            imgs.push_back(fileName(dst));
        }
        json o = {{"n", n}, {"text", m.value("text", std::string())}, {"images", imgs}, {"t", since0()}};
        writeAtomic(folder() + strf("/inbox/msg_%03d.json", n), o.dump(1));
    }
    s_lastMsg = nowSec();
    (void)app;
}

static void pollBridge(App& app) {
    static std::string lastDir;
    if (folder() != lastDir) {   // a new bridge folder (Settings) takes effect at once
        lastDir = folder(); std::error_code e2;
        for (const char* sub : {"/cmd", "/out", "/inbox"}) fs::create_directories(P(lastDir + sub), e2);
        s_beat = -1e9; s_beatText.clear(); s_cExpires = 0;
        Log::info("Claude session: bridge folder %s", lastDir.c_str());
    }
    writeInbox(app);
    { std::string t; if (readFile(folder() + "/claude.json", t) && t != s_beatText) readClaude(t); }
    std::error_code ec;
    std::vector<fs::path> files;
    for (auto& e : fs::directory_iterator(P(folder() + "/cmd"), ec)) if (e.path().extension() == ".json") files.push_back(e.path());
    std::sort(files.begin(), files.end());
    for (auto& f : files) {
        std::string text; if (!readFile(U8(f), text)) continue;
        fs::path taken = f; taken.replace_extension(".taken");
        fs::rename(f, taken, ec); if (ec) fs::remove(f, ec);
        std::string out = folder() + "/out/" + U8(f.stem()) + ".json";
        json j;
        try { j = json::parse(text); } catch (const std::exception& e) {
            writeAtomic(out, json{{"state", "error"}, {"error", std::string("bad json: ") + e.what()}}.dump(1)); continue;
        }
        if (j.is_object() && j.contains("control")) {   // {control: release | end | pause | resume}
            std::string c = j["control"];
            if (c == "release") release(app, "done"); else if (c == "end") end(app, "Claude ended the session");
            else if (c == "pause") pause(true, "Claude paused"); else if (c == "resume") pause(false, "");
            writeAtomic(out, json{{"state", "done"}, {"control", c}}.dump(1));
            if (!s_on) return;
            continue;
        }
        json acts = j.is_array() ? j : j.value("actions", json::array());
        submit(app, acts, j.is_object() ? jget(j, "tempo", 1.0) : 1.0, out);
    }
}

// ---------------------------------------------------------------- per frame
static void runOps(App& app, Batch& b, std::string& err) {
    double t = nowSec() - s_actT0;
    int mx = INT32_MIN, my = 0;
    auto flushMove = [&] { if (mx != INT32_MIN) { in::moveTo(mx, my); mx = INT32_MIN; s_moveFrame = s_frame; } };
    while (s_opi < s_ops.size() && s_ops[s_opi].t <= t) {
        const Op& o = s_ops[s_opi];
        if (o.kind == OMove) { mx = o.a; my = o.b; s_opi++; continue; }
        flushMove();
        // frame-synchronised input: a press waits until 4D CASE has drawn twice at the new cursor position (hover states,
        // popups), so slow frames (a heavy model, a busy PC) never turn a click into a miss
        if (o.kind == OBtn && o.b && s_frame - s_moveFrame < 2) break;
        if (o.kind == OBtn) {
            if (o.b) {
                int sx, sy; in::cursorPos(sx, sy);
                if (!in::ownsPoint(sx, sy)) { in::bringToFront(); if (!in::ownsPoint(sx, sy)) { err = strf("another window covers 4D CASE at (%d, %d)", sx, sy); return; } }
                s_heldBtn |= 1 << o.a;
            } else s_heldBtn &= ~(1 << o.a);
            in::button(o.a, o.b != 0);
        } else if (o.kind == OKey || o.kind == OChar) {
            if (!in::foreground() && !in::bringToFront()) { err = "4D CASE is not the active window (keys would go elsewhere)"; return; }
            if (o.kind == OKey) {
                in::key(o.a, o.b != 0);
                if (o.b) s_heldKeys.push_back(o.a); else s_heldKeys.erase(std::remove(s_heldKeys.begin(), s_heldKeys.end(), o.a), s_heldKeys.end());
            } else {
                // no text field has the keyboard: a number goes in as key presses, which the size fields of a sketch wait for
                int vk = ImGui::GetIO().WantTextInput ? 0 : o.a >= '0' && o.a <= '9' ? o.a : o.a == '.' ? 0xBE : o.a == '-' ? 0xBD : 0;   // VK_OEM_PERIOD, VK_OEM_MINUS
                if (vk) { in::key(vk, true); in::key(vk, false); } else in::unicode((unsigned)o.a);
            }
        } else if (o.kind == OWheel) in::wheel(o.a);
        s_pressed = true; s_opFrame = s_frame;
        s_opi++;
    }
    flushMove();
    (void)app; (void)b;
}

static void step(App& app) {
    Batch& b = s_q.front();
    if (b.state == "queued") {
        b.state = "running"; b.t0 = since0(); s_started = false;
        if (s_rec) { testrec::pause(false); b.v0 = videoT(); }
        in::takeUserEvents();
        in::bringToFront();
    }
    for (int guard = 0; guard < 64 && b.i < b.acts.size(); guard++) {
        const json& a = b.acts[b.i];
        std::string err;
        if (!s_started) {
            if (s_frame - s_opFrame < 3) return;   // let the UI react to the last click / key before looking at it again (a new popup is measured hidden for one frame)
            s_actRes = json{{"i", (int)b.i}, {"do", jget(a, "do", std::string())}};
            // {if: "ui-name"} runs only when that widget is on screen, {unless: "ui-name"} only when it is not
            // (e.g. click the Origin node unless its planes are already listed)
            auto& rects = ui::uiRects();
            if ((a.contains("if") && !rects.count(a["if"].get<std::string>())) || (a.contains("unless") && rects.count(a["unless"].get<std::string>()))) {
                s_actRes["ok"] = true; s_actRes["skipped"] = true; b.results.push_back(s_actRes); b.i++; continue;
            }
            if (s_resolveT0 <= 0) s_resolveT0 = nowSec();
            int r = plan(app, b, a, err);
            if (r == 1 && nowSec() - s_resolveT0 < jget(a, "timeout", 5.0)) return;   // a dialog / menu still opening
            s_resolveT0 = 0;
            if (r) {
                s_actRes["ok"] = false; s_actRes["error"] = err; b.results.push_back(s_actRes);
                if (jget(a, "optional", false)) { b.i++; continue; }
                finish(app, b, "error", strf("action %d (%s): %s", (int)b.i, jget(a, "do", std::string()).c_str(), err.c_str())); s_q.pop_front(); return;
            }
            s_started = true; s_actT0 = nowSec();
        }
        std::string d = jget(a, "do", std::string());
        if (d == "until") {
            std::string what;
            if (!condition(app, a, what)) {
                if (nowSec() - s_actT0 < s_actEnd) return;
                s_actRes["ok"] = false; s_actRes["error"] = "timed out waiting for " + what; b.results.push_back(s_actRes);
                s_started = false;
                if (jget(a, "optional", false)) { b.i++; continue; }
                finish(app, b, "error", strf("action %d: timed out waiting for %s", (int)b.i, what.c_str())); s_q.pop_front(); return;
            }
            // settle a moment after the condition holds (the UI draws it once more)
        } else {
            runOps(app, b, err);
            if (!err.empty()) {
                s_actRes["ok"] = false; s_actRes["error"] = err; b.results.push_back(s_actRes);
                finish(app, b, "error", strf("action %d (%s): %s", (int)b.i, d.c_str(), err.c_str())); s_q.pop_front(); return;
            }
            if (s_opi < s_ops.size() || nowSec() - s_actT0 < s_actEnd) return;
            if (d == "shot" && s_shotFrames > 0) return;
        }
        s_actRes["ok"] = true; b.results.push_back(s_actRes);
        s_started = false; b.i++;
        if (s_pauseReq && !s_heldBtn && s_heldKeys.empty()) { s_paused = true; s_pauseReq = false; return; }
        // after anything the UI reacts to, let it draw before planning the next action against it
        if (!s_ops.empty() || d == "api" || d == "until") return;
    }
    if (b.i >= b.acts.size()) { finish(app, b, "done"); s_q.pop_front(); }
}

// talking (say / ask / tips / api) does not take the cursor; anything a hand does does
static bool needsCursor(const Batch& b) {
    static const char* hand[] = {"move", "click", "dclick", "rclick", "down", "up", "drag", "orbit", "pan", "wheel", "zoom", "key", "type", "focus"};
    for (auto& a : b.acts) { std::string d = jget(a, "do", std::string()); for (auto* h : hand) if (d == h) return true; }
    return false;
}

void tick(App& app) {
    if (!s_on) return;
    s_frame++;
    double now = nowSec();
    // the designer's own keys / mouse (only taken while Claude has the cursor), and the bar's buttons
    int ev = in::takeUserEvents(), cl = plat::driveOverlayClicks();
    if (s_control) {
        if ((ev & 1) || (cl & 1)) release(app, (cl & 1) ? "you clicked Stop" : "you pressed Esc");
        else if ((ev & 2) || (cl & 2)) pause(!s_paused, (cl & 2) ? "you clicked Pause" : "you pressed P");
        else if ((ev & (4 | 8)) && !s_q.empty() && !s_paused) pause(true, (ev & 8) ? "you clicked" : "you shook the mouse");
    }
    in::setTextActive(ImGui::GetIO().WantTextInput);
    if (now - s_lastPoll > 0.15) { s_lastPoll = now; pollBridge(app); }
    if (!s_on) return;
    if (!s_q.empty() && !s_control && needsCursor(s_q.front())) takeControl(app);
    if (s_control) {
        int st = s_paused ? 2 : !s_q.empty() ? 0 : 1;
        std::string text = st == 2 ? "Paused - you have the cursor" : st == 0 ? "Claude is driving 4D CASE" : "Claude is thinking ...";
        plat::driveOverlay(true, st, text);
    }
    if (!s_q.empty() && !s_paused) { step(app); app.requestRedraw(2); }
    // the recording skips dull time: after 5 s with nothing happening (Claude thinking, nobody touching anything) it pauses,
    // and it goes on as soon as Claude acts, a chat message arrives, Claude's status changes or the designer moves / types
    if (s_rec) {
        static double lastAct = 0; static int lastRev = -1; static std::string lastStatus;
        ImGuiIO& io = ImGui::GetIO();
        bool act = (!s_q.empty() && !s_paused) || agent().rev != lastRev || s_cStatus != lastStatus || io.MouseDelta.x != 0 || io.MouseDelta.y != 0 ||
                   io.MouseDown[0] || io.MouseDown[1] || io.MouseDown[2] || io.MouseWheel != 0 || io.InputQueueCharacters.Size > 0 || app.tabs.empty() || app.tab().cam.animating;
        lastRev = agent().rev; lastStatus = s_cStatus;
        for (auto& t : agent().plan) if (t.status == "active") { testrec::chapter(t.title); break; }   // a plan task = a chapter of the video
        if (act || lastAct == 0) lastAct = now;
        testrec::pause(now - lastAct > 5.0);
    }
    if (now - s_lastState > 0.5) { s_lastState = now; writeState(app); }
}

// a native file dialog is open (the UI thread waits in it): keep typing / pressing keys into the dialog; anything that
// needs the 4D CASE window waits until the dialog closes
static void modalTick(App& app) {
    if (!s_on || !s_control) return;
    int ev = in::takeUserEvents(), cl = plat::driveOverlayClicks();
    if ((ev & 1) || (cl & 1)) { release(app, (cl & 1) ? "you clicked Stop" : "you pressed Esc"); return; }
    if ((ev & 2) || (cl & 2)) pause(!s_paused, (cl & 2) ? "you clicked Pause" : "you pressed P");
    double now = nowSec();
    if (now - s_lastState > 0.5) { s_lastState = now; writeState(app); }
    if (s_paused || s_q.empty()) return;
    Batch& b = s_q.front();
    if (b.state != "running") return;
    for (int g = 0; g < 16 && b.i < b.acts.size(); g++) {
        const json& a = b.acts[b.i];
        std::string d = jget(a, "do", std::string()), err;
        if (!s_started) {
            if (d != "type" && d != "key" && d != "wait") return;
            s_actRes = json{{"i", (int)b.i}, {"do", d}, {"in_dialog", true}};
            if (plan(app, b, a, err)) {
                s_actRes["ok"] = false; s_actRes["error"] = err; b.results.push_back(s_actRes);
                finish(app, b, "error", strf("action %d (%s): %s", (int)b.i, d.c_str(), err.c_str())); s_q.pop_front(); return;
            }
            s_started = true; s_actT0 = nowSec();
        }
        runOps(app, b, err);
        if (!err.empty()) {
            s_actRes["ok"] = false; s_actRes["error"] = err; b.results.push_back(s_actRes);
            finish(app, b, "error", strf("action %d (%s): %s", (int)b.i, d.c_str(), err.c_str())); s_q.pop_front(); return;
        }
        if (s_opi < s_ops.size() || nowSec() - s_actT0 < s_actEnd) return;
        s_actRes["ok"] = true; b.results.push_back(s_actRes); s_started = false; b.i++;
    }
    if (b.i >= b.acts.size()) { finish(app, b, "done"); s_q.pop_front(); }
}

// full window (UI included) -> PNG for Claude, scaled to at most w px wide
void afterRender(App& app) {
    if (s_shotFrames > 0 && s_shots.empty()) s_shotFrames = 0;
    if (s_shots.empty()) return;
    if (--s_shotFrames > 0) { app.requestRedraw(2); return; }   // one more frame so the last input shows
    ImGuiIO& io = ImGui::GetIO();
    int W = (int)io.DisplaySize.x, H = (int)io.DisplaySize.y;
    std::vector<unsigned char> px((size_t)W * H * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(plat::background() ? GL_COLOR_ATTACHMENT0 : GL_BACK);   // background: the frame is in a buffer of our own
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    for (auto& s : s_shots) {
        int w = std::max(64, std::min(W, s.w)), h = (int)((double)H * w / W);
        std::vector<unsigned char> o((size_t)w * h * 3);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            // box filter over the source pixels (flipped: GL rows go bottom-up)
            int x0 = x * W / w, x1 = std::max(x0 + 1, (x + 1) * W / w), y0 = y * H / h, y1 = std::max(y0 + 1, (y + 1) * H / h);
            unsigned r = 0, g = 0, bl = 0, n = 0;
            for (int yy = y0; yy < y1; yy++) { const unsigned char* row = &px[(size_t)(H - 1 - yy) * W * 4]; for (int xx = x0; xx < x1; xx++) { r += row[xx * 4]; g += row[xx * 4 + 1]; bl += row[xx * 4 + 2]; n++; } }
            unsigned char* d = &o[((size_t)y * w + x) * 3]; d[0] = (unsigned char)(r / n); d[1] = (unsigned char)(g / n); d[2] = (unsigned char)(bl / n);
        }
        std::string tmp = s.path + ".tmp.png";
        if (stbi_write_png(tmp.c_str(), w, h, 3, o.data(), w * 3)) { std::error_code ec; fs::rename(P(tmp), P(s.path), ec); if (ec) { fs::remove(P(s.path), ec); fs::rename(P(tmp), P(s.path), ec); } }
    }
    s_shots.clear();
}

} // namespace drive
} // namespace c4d
