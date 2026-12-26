#include "Tools.h"
#include "C4dSuite.h"
#include "app/Util.h"
#include "FastDir.h"
#include "Library.h"
#include <nlohmann/json.hpp>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <psapi.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <functional>
#include <map>

namespace fs = std::filesystem;

static std::string overridesFile() { return util::join(hubDataDir(), "tools.json"); }
static std::string foundFile() { return util::join(hubDataDir(), "tools_found.json"); }   // where the tools were the last time

Tools::Tools() {
    auto add = [&](const char* id, const char* title, const char* role, std::vector<std::string> procs, int port) {
        ToolInfo t;
        t.id = id; t.title = title; t.role = role; t.procNames = procs; t.port = port;
        tools_.push_back(t);
    };
    add("4dcase", "4D CASE", "Modeller: concept, reference image or STEP/STL to a confirmed geometry", {"4dcase.exe"}, 47400);
    add("cfd", "4D CASE CFD", "Wind tunnel: OpenFOAM mesh and solve, Cd / Cl / Cm, flow fields", {"4dcase_cfd.exe"}, 47420);
    add("render", "4D CASE RENDERING", "Studio: the vehicle in light and materials, and the airflow around it", {"4dcase_rendering.exe"}, 47410);
}
Tools::~Tools() { stop(); if (openTh_.joinable()) openTh_.join(); }
void Tools::start() { stop_ = false; th_ = std::thread([this] { loop(); }); }
void Tools::stop() {
    stop_ = true;
    cv_.notify_all();
    if (th_.joinable()) th_.join();
}
void Tools::collectOnce() {
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
    scan();
    probe();
    { std::lock_guard<std::mutex> l(m_); if (!snap_ || snap_->apps.empty()) return; }
    Sleep(1200);   // a second look gives the CPU share of the background copies
    probe();
}
void Tools::refreshNow() { kick_ = true; cv_.notify_all(); }
std::shared_ptr<const ToolsSnapshot> Tools::snapshot() { std::lock_guard<std::mutex> l(m_); return snap_; }

void Tools::loop() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
    try {   // the tools of the last time are there at once
        nlohmann::json j = nlohmann::json::parse(util::readText(foundFile()));
        auto f = j.at("found").get<std::map<std::string, std::vector<std::string>>>();
        auto z = j.at("zips").get<std::vector<std::string>>();
        if (j.contains("picked")) {   // the tiles first, without a look at the disk (a hard disk needs seconds for it after a restart of the PC)
            {
                std::lock_guard<std::mutex> l(m_);
                for (auto& t : tools_) if (j["picked"].contains(t.id)) { t.launcher = j["picked"][t.id].at(0).get<std::string>(); t.version = j["picked"][t.id].at(1).get<std::string>(); t.zip = j["picked"][t.id].at(2).get<std::string>(); }
            }
            probe();
        }
        auto gone = [](std::vector<std::string>& v) { v.erase(std::remove_if(v.begin(), v.end(), [](const std::string& p) { return p.find("\\_") != std::string::npos || !util::fileExists(p); }), v.end()); };
        for (auto& [id, v] : f) gone(v);
        gone(z);
        use(f, z);
        probe();
        // the search for new cases has the disk first: two searches at once make a hard disk many times slower
        for (int k = 0; k < 60 && !stop_ && !kick_ && diskBusy && diskBusy(); ++k) {
            { std::unique_lock<std::mutex> l(m_); cv_.wait_for(l, std::chrono::seconds(2), [this] { return stop_.load() || kick_.load(); }); }
            probe();
        }
    } catch (...) {}
    while (!stop_) {
        bool full = kick_ || (int64_t)time(nullptr) - scannedAt_ > 900;   // a search of the drives: every 15 minutes, or the Update button
        if (full) { scan(); scannedAt_ = (int64_t)time(nullptr); }
        probe();
        std::unique_lock<std::mutex> l(m_);
        cv_.wait_for(l, std::chrono::seconds(2), [this] { return stop_.load() || kick_.load(); });
        if (kick_) scannedAt_ = 0;
        kick_ = false;
    }
    WSACleanup();
}

// version from a folder name such as 4DCASE_RENDERING_0.6.1 or 4DCASE_0.0.11 (bigger = newer)
static std::vector<int> versionOf(const std::string& path) {
    std::vector<int> v;
    std::string s = util::filename(util::parent(path));
    size_t i = s.find_last_of('_');
    if (i == std::string::npos) return v;
    for (auto& p : util::split(s.substr(i + 1), '.')) { if (p.empty() || !isdigit((unsigned char)p[0])) return {}; v.push_back(atoi(p.c_str())); }
    return v;
}

void Tools::scan() {
    std::map<std::string, std::string> wanted = {{"4d case.exe", "4dcase"}, {"4d case cfd.exe", "cfd"}, {"4d case rendering.exe", "render"}};
    std::map<std::string, std::vector<std::string>> found;
    std::vector<std::string> zips;
    static const std::set<std::string> skip = {"_toolchain", "$recycle.bin", "system volume information", "windows", "program files", "program files (x86)",
                                               "programdata", "appdata", "node_modules", "msys64", "build", "runs", "steamlibrary", "windowsapps", "toolchain",
                                               "processor0", "constant", "system", "postprocessing"};
    std::function<void(const std::wstring&, int)> walk = [&](const std::wstring& dir, int depth) {
        if (stop_) return;
        std::vector<std::wstring> sub;
        std::wstring base = dir.back() == L'\\' ? dir : dir + L"\\";
        listDir(dir, [&](const FastEntry& e) {
            std::string n = util::lower(util::narrow(e.name));
            if (!e.dir) {
                auto w = wanted.find(n);
                if (w != wanted.end()) found[w->second].push_back(util::narrow(base + e.name));
                if (util::startsWith(n, "4dcase_0.") && util::endsWith(n, ".zip")) zips.push_back(util::narrow(base + e.name));
            } else if (depth > 0 && !e.link && !n.empty() && n[0] != '.' && n[0] != '_' && !util::startsWith(n, "processor") && !skip.count(n)) sub.push_back(base + e.name);
            return true;
        });
        for (auto& s : sub) walk(s, depth - 1);
    };
    const char* only = getenv("C4D_HUB_ROOTS");      // only these folders (tests, pictures)
    if (only) for (auto& f : util::split(only, ';')) if (!f.empty()) walk(util::widen(f), 4);
    DWORD drives = only ? 0 : GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(drives & (1u << i)) || i == 2) continue;
        std::string root = std::string(1, char('A' + i)) + ":\\";
        if (GetDriveTypeA(root.c_str()) == DRIVE_FIXED) walk(util::widen(root), 4);
    }
    for (const char* env : {"PUBLIC", "USERPROFILE"}) {
        const char* p = getenv(env);
        if (p && *p && !only) walk(util::widen(p), 3);
    }
    if (stop_) return;
    // the newest zip by its version (0.1.1 after 0.0.36, not by the alphabet)
    auto zipVersion = [](const std::string& z) { std::string n = util::filename(z); return versionOf(n.substr(0, n.find('_', 7)) + "\\x"); };
    std::sort(zips.begin(), zips.end(), [&](const std::string& a, const std::string& b) { auto va = zipVersion(a), vb = zipVersion(b); return va != vb ? va < vb : a < b; });
    use(found, zips);
    nlohmann::json keep;
    keep["zips"] = zips;
    keep["found"] = found;
    { std::lock_guard<std::mutex> l(m_); for (auto& t : tools_) keep["picked"][t.id] = {t.launcher, t.version, t.zip}; }
    util::writeText(foundFile(), keep.dump(1, ' ', false, nlohmann::json::error_handler_t::replace));
}

// picks the newest of what was found, or the exe the user chose
void Tools::use(std::map<std::string, std::vector<std::string>> found, const std::vector<std::string>& zips) {
    // overrides chosen by the user
    std::map<std::string, std::string> over;
    nlohmann::json j = nlohmann::json::parse(util::readText(overridesFile()), nullptr, false);
    if (j.is_object()) for (auto& [k, v] : j.items()) if (v.is_string()) over[k] = v.get<std::string>();
    std::lock_guard<std::mutex> l(m_);
    for (auto& t : tools_) {
        auto& c = found[t.id];
        std::sort(c.begin(), c.end(), [](const std::string& a, const std::string& b) {
            auto va = versionOf(a), vb = versionOf(b);
            if (va != vb) return va > vb;
            return util::fileTime(a) > util::fileTime(b);
        });
        t.launcher = c.empty() ? "" : c.front();
        if (over.count(t.id) && util::fileExists(over[t.id])) t.launcher = over[t.id];
        auto v = versionOf(t.launcher);
        t.version.clear();
        for (size_t k = 0; k < v.size(); ++k) t.version += (k ? "." : "") + std::to_string(v[k]);
        if (t.id == "4dcase") {
            t.zip = zips.empty() ? "" : zips.back();
        }
    }
}

static bool portOpen(int port) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return false;
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    connect(s, (sockaddr*)&a, sizeof a);
    fd_set wr, ex;
    FD_ZERO(&wr); FD_ZERO(&ex);
    FD_SET(s, &wr); FD_SET(s, &ex);
    timeval tv{0, 150000};
    bool ok = select(0, nullptr, &wr, &ex, &tv) > 0 && FD_ISSET(s, &wr);
    closesocket(s);
    return ok;
}

struct FindWin { std::vector<uint32_t> pids; HWND best = nullptr; long area = 0; };
static BOOL CALLBACK enumWin(HWND h, LPARAM lp) {
    FindWin* f = (FindWin*)lp;
    if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (std::find(f->pids.begin(), f->pids.end(), pid) == f->pids.end()) return TRUE;
    if (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
    RECT r;
    GetWindowRect(h, &r);
    long a = (r.right - r.left) * (r.bottom - r.top);
    if (IsIconic(h)) a = 1;   // minimised windows still count
    if (a > f->area) { f->area = a; f->best = h; }
    return TRUE;
}

// ---- copies without a window on the screen
struct AppWin { std::string title; HWND hwnd = nullptr; bool visible = false; long area = -1; };
static BOOL CALLBACK enumApps(HWND h, LPARAM lp) {
    auto& f = *(std::map<uint32_t, AppWin>*)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    auto it = f.find(pid);
    if (it == f.end()) return TRUE;
    wchar_t b[300];
    int n = GetWindowTextW(h, b, 300);
    std::string t = util::narrow(std::wstring(b, n));
    if (!util::startsWith(t, "4D CASE") || GetWindow(h, GW_OWNER)) return TRUE;
    RECT r;
    GetWindowRect(h, &r);
    const bool vis = IsWindowVisible(h);
    const long area = IsIconic(h) ? 1 : (r.right - r.left) * (r.bottom - r.top);
    AppWin& w = it->second;
    if (!w.hwnd || (vis && !w.visible) || (vis == w.visible && area > w.area)) w = {t, h, vis, area};
    return TRUE;
}
static std::map<uint32_t, std::vector<int>> listenPorts() {
    std::map<uint32_t, std::vector<int>> r;
    DWORD len = 0;
    GetExtendedTcpTable(nullptr, &len, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
    std::vector<char> buf(len + 4096);
    len = (DWORD)buf.size();
    if (GetExtendedTcpTable(buf.data(), &len, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0) != NO_ERROR) return r;
    auto* t = (MIB_TCPTABLE_OWNER_PID*)buf.data();
    for (DWORD i = 0; i < t->dwNumEntries; ++i) r[t->table[i].dwOwningPid].push_back(ntohs((u_short)t->table[i].dwLocalPort));
    return r;
}
static uint64_t ft64(const FILETIME& f) { return ((uint64_t)f.dwHighDateTime << 32) | f.dwLowDateTime; }

static bool describe(BackgroundApp& a, uint64_t& busy) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, a.pid);
    if (!h) return false;
    wchar_t b[2048];
    DWORD n = 2048;
    if (QueryFullProcessImageNameW(h, 0, b, &n)) a.exe = util::narrow(std::wstring(b, n));
    PROCESS_MEMORY_COUNTERS mc{};
    mc.cb = sizeof mc;
    if (GetProcessMemoryInfo(h, &mc, sizeof mc)) a.memGB = mc.WorkingSetSize / 1e9;
    FILETIME c{}, e{}, k{}, u{};
    if (GetProcessTimes(h, &c, &e, &k, &u)) { busy = ft64(k) + ft64(u); a.started = (int64_t)(ft64(c) / 10000000ULL) - 11644473600LL; }
    CloseHandle(h);
    if (a.exe.empty()) return false;
    std::string bin = util::parent(a.exe), root = util::lower(util::filename(bin)) == "bin" ? util::parent(bin) : bin;
    a.version = util::readText(util::join(root, "VERSION"));
    while (!a.version.empty() && isspace((unsigned char)a.version.back())) a.version.pop_back();
    if (a.version.size() > 16) a.version.clear();
    auto parts = util::split(util::replaceAll(root, "/", "\\"), '\\');
    for (size_t i = 0; i + 1 < parts.size(); ++i) if (util::lower(parts[i]) == "projects") { a.project = parts[i + 1]; break; }
    if (a.project.empty()) a.project = util::filename(root);
    std::string pic = util::join(util::join(root, "temp"), "live_" + std::to_string(a.pid) + ".jpg");
    if (util::fileExists(pic)) { a.picture = pic; a.pictureTime = (int64_t)util::fileTime(pic); }
    // "4D CASE - LMP-012 *": the design and its unsaved mark
    size_t d = a.document.find(" - ");
    if (a.title.empty()) {   // an app of the suite the HUB does not know yet: its name from its window, without the version
        a.title = a.document.substr(0, d);
        size_t k = a.title.find_last_of(' ');
        if (k != std::string::npos && k + 1 < a.title.size() && isdigit((unsigned char)a.title[k + 1])) a.title.resize(k);
    }
    a.document = d == std::string::npos ? "" : a.document.substr(d + 3);
    return true;
}

void Tools::probe() {
    std::map<std::string, std::vector<uint32_t>> pids;
    HANDLE th = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (th != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{sizeof(pe)};
        for (BOOL ok = Process32FirstW(th, &pe); ok; ok = Process32NextW(th, &pe)) pids[util::lower(util::narrow(pe.szExeFile))].push_back(pe.th32ProcessID);
        CloseHandle(th);
    }
    std::vector<ToolInfo> copy;
    { std::lock_guard<std::mutex> l(m_); copy = tools_; }
    std::map<uint32_t, AppWin> wins;   // every process of the suite, by the name of its exe
    for (auto& [n, v] : pids) if ((util::startsWith(n, "4dcase") || util::startsWith(n, "4d case")) && n.find("hub") == std::string::npos) for (uint32_t p : v) wins[p];
    EnumWindows(enumApps, (LPARAM)&wins);
    auto ports = listenPorts();
    std::vector<BackgroundApp> bg;
    std::map<uint32_t, Cpu> cpu;
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    for (auto& [n, v] : pids)
        for (size_t i = 0; i < v.size();) {
                uint32_t p = v[i];
                auto w = wins.find(p);
                if (w == wins.end() || !w->second.hwnd) { ++i; continue; }   // none of ours, or without a window at all (MCP server, starter)
                if (w->second.visible) ++i;
                else v.erase(v.begin() + i);   // not the copy the person sees: the tile above must offer Launch
                BackgroundApp a;
                a.pid = p; a.window = w->second.visible; a.hwnd = w->second.hwnd; a.document = w->second.title;
                for (auto& t : copy) if (std::find(t.procNames.begin(), t.procNames.end(), n) != t.procNames.end()) { a.id = t.id; a.title = t.title; }
                uint64_t busy = 0;
                if (!describe(a, busy)) continue;
                if (ports.count(p)) { a.ports = ports[p]; std::sort(a.ports.begin(), a.ports.end()); }
                Cpu c;
                c.busy = busy; c.at = GetTickCount64();
                auto old = cpu_.find(p);
                if (old != cpu_.end() && busy >= old->second.busy) {
                    c.pct = old->second.pct;
                    if (c.at > old->second.at + 500) c.pct = (busy - old->second.busy) / 10000.0 / (double)(c.at - old->second.at) * 100.0 / std::max<DWORD>(1, si.dwNumberOfProcessors);
                    else c = old->second;
                }
                cpu[p] = c;
                a.cpuPct = c.pct;
                bg.push_back(a);
        }
    std::sort(bg.begin(), bg.end(), [](const BackgroundApp& a, const BackgroundApp& b) { return a.started != b.started ? a.started < b.started : a.pid < b.pid; });
    for (auto& t : copy) {
        FindWin f;
        for (auto& n : t.procNames) for (uint32_t p : pids[n]) f.pids.push_back(p);
        if (!f.pids.empty()) EnumWindows(enumWin, (LPARAM)&f);
        t.hwnd = f.best;
        t.running = f.best != nullptr;   // a window the person can use; MCP servers and copies in the background have none
        DWORD wp = 0;
        if (f.best) GetWindowThreadProcessId(f.best, &wp);
        t.pid = wp;
        for (auto& x : bg) if (wp && x.pid == wp && !x.version.empty()) t.version = x.version;   // the version that is open, not the newest installed one
        t.windowTitle.clear();
        if (f.best) { wchar_t b[256]; int n = GetWindowTextW(f.best, b, 256); t.windowTitle = util::narrow(std::wstring(b, n)); }
        t.apiUp = t.port > 0 && t.running && portOpen(t.port);
    }
    auto s = std::make_shared<ToolsSnapshot>();
    s->tools = copy;
    s->apps = bg;
    std::lock_guard<std::mutex> l(m_);
    cpu_ = cpu;
    for (size_t i = 0; i < tools_.size(); ++i) { tools_[i].running = copy[i].running; tools_[i].hwnd = copy[i].hwnd; tools_[i].apiUp = copy[i].apiUp; }
    snap_ = s;
}

bool Tools::launch(const ToolInfo& t, std::string& msg) {
    if (lookOnly) { msg = "Test: would start " + t.title; return false; }
    if (t.launcher.empty()) { msg = t.title + " is not installed: Install or Locate it first."; return false; }
    HINSTANCE r = ShellExecuteW(nullptr, L"open", util::widen(t.launcher).c_str(), nullptr, util::widen(util::parent(t.launcher)).c_str(), SW_SHOWNORMAL);
    bool ok = (INT_PTR)r > 32;
    msg = ok ? "Starting " + t.title + " ..." : "Could not start " + t.launcher;
    refreshNow();
    return ok;
}

bool Tools::install(const ToolInfo& t, std::string& msg) {
    if (lookOnly) { msg = "Test: would install " + t.title; return false; }
    if (t.zip.empty()) { msg = "No portable zip of " + t.title + " was found."; return false; }
    std::string dest = util::parent(t.zip);   // next to the zip
    if (!c4dfolder::mayWrite(dest)) { msg = c4dfolder::refusal(dest); return false; }
    std::string cmd = "powershell.exe -NoProfile -ExecutionPolicy Bypass -Command \"Expand-Archive -LiteralPath '" + t.zip + "' -DestinationPath '" + dest + "' -Force\"";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    std::wstring w = util::widen(cmd);
    if (!CreateProcessW(nullptr, &w[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, nullptr, &si, &pi)) {
        msg = "Could not start the unzip.";
        return false;
    }
    WaitForSingleObject(pi.hProcess, 120000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    msg = t.title + " unzipped to " + util::join(dest, util::stem(t.zip));
    refreshNow();
    return true;
}

void Tools::setLauncher(const std::string& id, const std::string& exe) {
    nlohmann::json j = nlohmann::json::parse(util::readText(overridesFile()), nullptr, false);
    if (!j.is_object()) j = nlohmann::json::object();
    j[id] = exe;
    util::writeText(overridesFile(), j.dump(2));
    refreshNow();
}

std::string Tools::lastMessage() { std::lock_guard<std::mutex> l(m_); return msg_; }

void Tools::openAll() {
    if (lookOnly) return;
    if (opening_.exchange(true)) return;
    if (openTh_.joinable()) openTh_.join();
    openTh_ = std::thread([this] {
        scan();
        probe();
        std::vector<ToolInfo> list;
        { std::lock_guard<std::mutex> l(m_); list = tools_; }
        std::string out;
        for (auto& t : list) {
            std::string m;
            if (t.running) { out += t.title + " is already open. "; continue; }
            if (t.launcher.empty() && !t.zip.empty()) {
                { std::lock_guard<std::mutex> l(m_); msg_ = "Installing " + t.title + " from its zip ..."; }
                install(t, m);
                scan();
                std::lock_guard<std::mutex> l(m_);
                for (auto& x : tools_) if (x.id == t.id) t.launcher = x.launcher;
            }
            if (t.launcher.empty()) { out += t.title + " not found (Locate it in TOOLS). "; continue; }
            launch(t, m);
            out += "Starting " + t.title + ". ";
            Sleep(800);   // one after another: each app's start window comes up in turn
        }
        { std::lock_guard<std::mutex> l(m_); msg_ = out; }
        refreshNow();
        opening_ = false;
    });
}

bool Tools::closeApp(const BackgroundApp& a, bool force, std::string& msg) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | (force ? PROCESS_TERMINATE : 0), FALSE, a.pid);
    wchar_t b[2048];
    DWORD n = 2048;
    const bool same = h && QueryFullProcessImageNameW(h, 0, b, &n) && util::narrow(std::wstring(b, n)) == a.exe;   // the number may belong to another program by now
    bool ok = false;
    if (same) ok = force ? TerminateProcess(h, 1) != 0 : a.hwnd && PostMessageW((HWND)a.hwnd, WM_CLOSE, 0, 0);
    if (h) CloseHandle(h);
    msg = ok ? (force ? a.title + " was ended." : a.title + " was asked to close.") : "Could not close " + a.title + " (process " + std::to_string(a.pid) + ").";
    return ok;
}

void Tools::activate(void* hwnd) {
    if (lookOnly) return;
    HWND h = (HWND)hwnd;
    if (!h) return;
    if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
    SetForegroundWindow(h);
}
