#include "Library.h"
#include "C4dSuite.h"
#include "app/Util.h"
#include "FastDir.h"
#include <nlohmann/json.hpp>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <deque>
#include <set>

namespace fs = std::filesystem;

static std::string norm(std::string p) {
    for (auto& c : p) if (c == '/') c = '\\';
    while (p.size() > 3 && p.back() == '\\') p.pop_back();
    return p;
}
static std::string key(const std::string& p) { return util::lower(norm(p)); }
static bool isNumber(const std::string& s) {
    if (s.empty()) return false;
    char* e = nullptr;
    strtod(s.c_str(), &e);
    return e && *e == 0 && (isdigit((unsigned char)s[0]) || s[0] == '-' || s[0] == '.');
}
static int64_t mtimeOf(const fs::path& p) {
    WIN32_FILE_ATTRIBUTE_DATA d{};
    if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &d)) return 0;
    uint64_t t = ((uint64_t)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime;
    return t > 116444736000000000ULL ? (int64_t)((t - 116444736000000000ULL) / 10000000ULL) : 0;
}
// first or last bytes of a file as text (UTF-16 logs from PowerShell made readable)
static std::string readPart(const fs::path& p, size_t n, bool tail) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return "";
    LARGE_INTEGER sz{};
    GetFileSizeEx(h, &sz);
    if (tail && (uint64_t)sz.QuadPart > n) {
        LARGE_INTEGER o;
        o.QuadPart = (sz.QuadPart - (LONGLONG)n) & ~1LL;
        SetFilePointerEx(h, o, nullptr, FILE_BEGIN);
    }
    std::string b(n, '\0');
    DWORD got = 0;
    ReadFile(h, &b[0], (DWORD)n, &got, nullptr);
    CloseHandle(h);
    b.resize(got);
    std::string r;
    r.reserve(b.size());
    for (char c : b) if (c != 0) r.push_back(c);
    return r;
}
static long long cellsOf(const fs::path& owner) {
    std::string h = readPart(owner, 4096, false);
    size_t k = h.find("nCells:");
    return k == std::string::npos ? -1 : atoll(h.c_str() + k + 7);
}

static const size_t kWorkers = 4;   // enough to wait for the disk in parallel, little enough to leave the solvers alone
static int64_t unixOf(uint64_t t) { return t > 116444736000000000ULL ? (int64_t)((t - 116444736000000000ULL) / 10000000ULL) : 0; }

// The stamp covers the listings of the folders in which a run writes. The same stamp means: nothing happened in the case
// since it was measured, so its summary and its size are taken from the last time.
CaseInfo summarizeCase(const std::string& dir, const CaseInfo* prev) {
    CaseInfo c;
    c.path = norm(dir);
    c.name = util::filename(c.path);
    c.location = util::parent(c.path);
    if (prev) c.firstSeen = prev->firstSeen;
    std::error_code ec;
    fs::path d(util::widen(c.path));
    uint64_t h = 1469598103934665603ULL;
    auto mix = [&](const void* p, size_t n) { for (size_t i = 0; i < n; ++i) { h ^= ((const unsigned char*)p)[i]; h *= 1099511628211ULL; } };
    auto stampEntry = [&](const FastEntry& e) { mix(e.name, wcslen(e.name) * sizeof(wchar_t)); mix(&e.size, 8); mix(&e.time, 8); };

    int64_t newest = 0;
    double latest = -1;
    bool appRun = false, hasSystem = false, hasLogs = false, hasPost = false;
    auto timeStep = [&](const FastEntry& e, const std::string& n, int& count) {
        double v = atof(n.c_str());
        if (v > 0) { ++count; newest = std::max(newest, unixOf(e.time)); }
        if (v > latest) { latest = v; c.latestTime = n; }
    };
    int64_t logTime = -1;
    auto log = [&](const FastEntry& e, const fs::path& in) {
        ++c.nLogs;
        int64_t t = unixOf(e.time);
        newest = std::max(newest, t);
        if (t >= logTime) { logTime = t; c.lastLog = util::narrow((in / e.name).wstring()); }
    };
    bool there = listDir(d.wstring(), [&](const FastEntry& e) {
        stampEntry(e);
        std::string n = util::narrow(e.name);
        if (e.dir) {
            std::string l = util::lower(n);
            if (l == "system") hasSystem = true;
            else if (l == "logs") hasLogs = true;
            else if (l == "postprocessing") hasPost = true;
            else if (n.size() > 9 && n.compare(0, 9, "processor") == 0 && isdigit((unsigned char)n[9])) ++c.nProcs;
            else if (isNumber(n)) timeStep(e, n, c.nTimes);
        } else {
            if (util::startsWith(n, "log.")) log(e, d);
            else if (n == "README_PEER_REVIEW.txt") appRun = true;
        }
        return true;
    });
    c.exists = there && hasSystem;
    if (!c.exists) return c;
    int procTimes = 0;
    if (c.nProcs > 0) {
        bool count = c.nTimes == 0;
        listDir((d / L"processor0").wstring(), [&](const FastEntry& e) {
            stampEntry(e);
            std::string n = util::narrow(e.name);
            if (count && e.dir && isNumber(n)) timeStep(e, n, procTimes);
            return true;
        });
        if (count) c.nTimes = procTimes;
    }
    if (hasLogs) listDir((d / L"logs").wstring(), [&](const FastEntry& e) { stampEntry(e); if (!e.dir) { log(e, d / L"logs"); appRun = true; } return true; });
    if (hasPost) listDir((d / L"postProcessing").wstring(), [&](const FastEntry& e) { stampEntry(e); if (e.dir) c.post.push_back(util::narrow(e.name)); return true; });
    listDir((d / L"constant").wstring(), [&](const FastEntry& e) { stampEntry(e); return true; });
    fs::path ctl = d / L"system" / L"controlDict";
    int64_t ct = mtimeOf(ctl), lt = c.lastLog.empty() ? 0 : mtimeOf(fs::path(util::widen(c.lastLog)));   // a log that is still open: its folder shows an old date
    mix(&ct, 8);
    mix(&lt, 8);
    c.modified = std::max({newest, ct, lt});
    c.stamp = std::to_string(h);
    if (prev && prev->exists && prev->stamp == c.stamp) return *prev;

    // controlDict: application, endTime
    std::string cd = util::readText(util::narrow(ctl.wstring()));
    for (auto& l : util::split(cd, '\n')) {
        std::string s = util::trim(l);
        auto val = [&](size_t n) { std::string v = util::trim(s.substr(n)); if (!v.empty() && v.back() == ';') v.pop_back(); return util::trim(v); };
        if (s.compare(0, 11, "application") == 0 && s.size() > 11 && isspace((unsigned char)s[11])) c.app = val(11);
        if (s.compare(0, 7, "endTime") == 0 && s.size() > 7 && isspace((unsigned char)s[7])) c.endTime = atof(val(7).c_str());
    }
    c.kind = appRun ? "4D CASE CFD run" : "OpenFOAM case";
    c.cells = cellsOf(d / L"constant" / L"polyMesh" / L"owner");
    if (c.nProcs > 0) {   // a run in parallel meshes in its processor folders; the case folder may still hold only the coarse block mesh
        long long sum = 0;
        for (int i = 0; i < c.nProcs; ++i) {
            long long n = cellsOf(d / util::widen("processor" + std::to_string(i)) / L"constant" / L"polyMesh" / L"owner");
            if (n < 0) { sum = -1; break; }
            sum += n;
        }
        c.cells = std::max(c.cells, sum);
    }
    if (!c.lastLog.empty()) {
        std::string t = readPart(fs::path(util::widen(c.lastLog)), 6000, true);
        c.ended = t.find("\nEnd") != std::string::npos;
        c.failed = t.find("FOAM FATAL") != std::string::npos;
    }
    c.hasResults = c.nTimes > 0 || c.nLogs > 0 || c.nProcs > 0;
    if (prev && prev->files >= 0) { c.bytes = prev->bytes; c.files = prev->files; }   // the last known size stays visible until the new one is there
    c.sized = false;
    return c;
}

// runs fn(0..n-1) on a few threads; the caller works too
template <class F> static void parallel(size_t n, F fn) {
    std::atomic<size_t> next{0};
    auto work = [&] { for (size_t i; (i = next++) < n;) fn(i); };
    std::vector<std::thread> th;
    int pr = GetThreadPriority(GetCurrentThread());
    for (size_t k = 1; k < std::min<size_t>(kWorkers, n); ++k) th.emplace_back([&, pr] { SetThreadPriority(GetCurrentThread(), pr); work(); });
    work();
    for (auto& t : th) t.join();
}

// ---------------------------------------------------------------- the library
std::string hubDataDir() {
    wchar_t b[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"C4D_HUB_USER_DIR", b, MAX_PATH);
    std::string d = n > 0 && n < MAX_PATH ? util::narrow(std::wstring(b, n)) : util::join(util::parent(util::appDataDir()), "4DCASE_HUB");
    c4dfolder::own(d);
    util::makeDirs(d);
    return d;
}
static std::string libFile() {
    std::string base = util::parent(util::appDataDir());
    std::string f = util::join(hubDataDir(), "cases.json"), old = util::join(util::join(base, "4DCASE_CFD_Monitor"), "cases.json");
    if (!getenv("C4D_HUB_USER_DIR") && !util::fileExists(f) && util::fileExists(old)) util::copyFile(old, f);   // the Monitor's list (0.2) carries over
    return f;
}

static std::string cacheFile() { return util::join(util::parent(libFile()), "cases_cache.json"); }
static double since(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count(); }

Library::~Library() { stop(); }
void Library::start() {
    stop_ = false;
    open();
    th_ = std::thread([this] { loop(); });
}
void Library::stop() {
    stop_ = true;
    cv_.notify_all();
    if (th_.joinable()) th_.join();
}
void Library::rescan() { fresh_ = true; kick_ = true; cv_.notify_all(); }
std::shared_ptr<const LibrarySnapshot> Library::snapshot() { std::lock_guard<std::mutex> l(m_); return snap_; }
LoadProgress Library::loadProgress() { std::lock_guard<std::mutex> l(m_); return load_; }
void Library::progress(int phase, int done, int total, int found, const std::string& current) {
    std::lock_guard<std::mutex> l(m_);
    load_.phase = phase;
    load_.done = done;
    load_.total = total;
    load_.found = found;
    load_.current = current;
}
void Library::remember(const std::string& dir) {
    if (dir.empty()) return;
    std::string k = key(dir);
    std::lock_guard<std::mutex> l(m_);
    if (!asked_.insert(k).second) return;   // once per folder
    if (listed_.count(k)) return;           // in the library already: nothing to do
    pending_.push_back(norm(dir));
    cv_.notify_all();
}
void Library::addRoot(const std::string& folder) {
    { std::lock_guard<std::mutex> l(m_); userRoots_.push_back(norm(folder)); }
    kick_ = true;
    cv_.notify_all();
}
void Library::forget(const std::string& dir) {
    {
        std::lock_guard<std::mutex> l(m_);
        forgotten_.push_back(key(dir));
        if (snap_) {   // gone from the list at once
            auto s = std::make_shared<LibrarySnapshot>(*snap_);
            s->cases.erase(std::remove_if(s->cases.begin(), s->cases.end(), [&](const CaseInfo& c) { return key(c.path) == key(dir); }), s->cases.end());
            snap_ = s;
        }
    }
    kick_ = true;
    cv_.notify_all();
}

// the list of the last time, straight from its file: the library is there with the first picture of the window
void Library::open() {
    if (loaded_) return;
    loaded_ = true;
    nlohmann::json j = nlohmann::json::parse(util::readText(libFile()), nullptr, false);
    if (j.is_object()) {
        if (j.contains("cases"))
            for (auto& c : j["cases"]) if (c.contains("path")) known_.push_back({c["path"].get<std::string>(), c.value("firstSeen", (int64_t)0)});
        if (j.contains("roots")) for (auto& r : j["roots"]) userRoots_.push_back(r.get<std::string>());
        if (j.contains("forgotten")) for (auto& r : j["forgotten"]) forgotten_.push_back(r.get<std::string>());
    }
    std::set<std::string> forgot(forgotten_.begin(), forgotten_.end());
    auto s = std::make_shared<LibrarySnapshot>();
    try {
        nlohmann::json a = nlohmann::json::parse(util::readText(cacheFile()));
        for (auto& c : a.at("cases")) {
            CaseInfo i;
            i.path = c.at("path");
            i.name = util::filename(i.path);
            i.location = util::parent(i.path);
            i.kind = c.value("kind", ""); i.app = c.value("app", ""); i.latestTime = c.value("latest", ""); i.lastLog = c.value("log", ""); i.stamp = c.value("stamp", "");
            i.exists = c.value("exists", true); i.hasResults = c.value("results", false); i.ended = c.value("ended", false); i.failed = c.value("failed", false); i.sized = c.value("sized", false);
            i.endTime = c.value("end", -1.0);
            i.nTimes = c.value("times", 0); i.nProcs = c.value("procs", 0); i.nLogs = c.value("logs", 0);
            i.cells = c.value("cells", -1LL); i.files = c.value("files", -1LL); i.bytes = c.value("bytes", (uint64_t)0);
            i.modified = c.value("modified", (int64_t)0); i.firstSeen = c.value("first", (int64_t)0);
            i.post = c.value("post", std::vector<std::string>());
            if (!forgot.count(key(i.path))) s->cases.push_back(i);
        }
        s->scannedAt = a.value("at", (int64_t)0);
    } catch (...) { s->cases.clear(); }   // no list yet, or a damaged one: the scan makes a new one
    if (s->cases.empty()) try {           // the first start of this version: take over what HUB 0.4 knew, then check it
        for (auto& c : nlohmann::json::parse(util::readText(util::join(util::parent(libFile()), "cases_summary.json")))) {
            CaseInfo i;
            i.path = c.at("path");
            i.name = util::filename(i.path);
            i.location = util::parent(i.path);
            i.kind = c.value("kind", ""); i.app = c.value("app", ""); i.latestTime = c.value("latest_time", "");
            i.exists = c.value("exists", true); i.hasResults = c.value("has_results", false); i.ended = c.value("finished", false); i.failed = c.value("failed", false);
            i.nTimes = c.value("time_steps", 0); i.nProcs = c.value("processors", 0);
            i.cells = c.value("cells", -1LL); i.files = c.value("files", -1LL); i.bytes = (uint64_t)c.value("bytes", 0.0);
            i.modified = c.value("modified", (int64_t)0);
            if (!forgot.count(key(i.path))) s->cases.push_back(i);
        }
    } catch (...) { s->cases.clear(); }
    s->scanning = true;
    std::lock_guard<std::mutex> l(m_);
    for (auto& c : s->cases) listed_.insert(key(c.path));
    if (!s->cases.empty()) { snap_ = s; load_.phase = LoadProgress::Checking; load_.found = (int)s->cases.size(); }
}
void Library::save(const LibrarySnapshot& s) {
    auto put = [](const std::string& f, const std::string& t) {
        if (util::writeText(f + ".tmp", t)) MoveFileExW(util::widen(f + ".tmp").c_str(), util::widen(f).c_str(), MOVEFILE_REPLACE_EXISTING);
    };
    nlohmann::json j, arr = nlohmann::json::array(), cache = nlohmann::json::array();
    j["cases"] = nlohmann::json::array();
    for (auto& k : known_) j["cases"].push_back({{"path", k.first}, {"firstSeen", k.second}});
    { std::lock_guard<std::mutex> l(m_); j["roots"] = userRoots_; j["forgotten"] = forgotten_; }
    put(libFile(), j.dump(2));
    for (auto& c : s.cases) {
        // a summary for the HUB's MCP server (list_cases, storage)
        arr.push_back({{"path", c.path}, {"name", c.name}, {"kind", c.kind}, {"app", c.app}, {"exists", c.exists}, {"bytes", (double)c.bytes},
                       {"files", c.files}, {"time_steps", c.nTimes}, {"latest_time", c.latestTime}, {"cells", c.cells}, {"processors", c.nProcs},
                       {"finished", c.ended}, {"failed", c.failed}, {"has_results", c.hasResults}, {"modified", (long long)c.modified}});
        cache.push_back({{"path", c.path}, {"kind", c.kind}, {"app", c.app}, {"latest", c.latestTime}, {"log", c.lastLog}, {"stamp", c.stamp}, {"exists", c.exists},
                         {"results", c.hasResults}, {"ended", c.ended}, {"failed", c.failed}, {"sized", c.sized}, {"end", c.endTime}, {"times", c.nTimes}, {"procs", c.nProcs},
                         {"logs", c.nLogs}, {"cells", c.cells}, {"files", c.files}, {"bytes", c.bytes}, {"modified", c.modified}, {"first", c.firstSeen}, {"post", c.post}});
    }
    auto text = [](const nlohmann::json& x) { return x.dump(1, ' ', false, nlohmann::json::error_handler_t::replace); };
    put(util::join(util::parent(libFile()), "cases_summary.json"), text(arr));
    put(cacheFile(), text({{"at", s.scannedAt}, {"cases", cache}}));
}

std::vector<std::string> Library::defaultRoots() {
    std::vector<std::string> r;
    if (const char* only = getenv("C4D_HUB_ROOTS")) { for (auto& f : util::split(only, ';')) if (!f.empty()) r.push_back(f); return r; }   // only these folders (tests, pictures)
    const char* pub = getenv("PUBLIC");
    if (pub && *pub) r.push_back(pub);
    const char* prof = getenv("USERPROFILE");
    if (prof && *prof) r.push_back(prof);
    DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(drives & (1u << i))) continue;
        std::string root = std::string(1, char('A' + i)) + ":\\";
        if (GetDriveTypeA(root.c_str()) != DRIVE_FIXED || i == 2) continue;   // C:\ itself: only Public and the user folder
        r.push_back(root);
    }
    return r;
}

// every folder with system\controlDict below the roots; several folders are read at the same time
std::vector<std::string> Library::findCases(const std::vector<std::string>& roots, int known) {
    static const std::set<std::string> skip = {"_toolchain", "$recycle.bin", "system volume information", "windows", "program files", "program files (x86)",
                                               "programdata", "appdata", "node_modules", "msys64", "constant", "system", "postprocessing", "dynamiccode",
                                               "recovery", "perflogs", "config.msi", "onedrive", "steamlibrary", "cache"};
    std::vector<std::string> found;
    std::deque<std::pair<std::wstring, int>> todo;
    for (auto& r : roots) todo.push_back({util::widen(r), 5});
    std::mutex m;
    std::condition_variable cv;
    int busy = 0;
    auto work = [&] {
        std::unique_lock<std::mutex> l(m);
        while (true) {
            cv.wait(l, [&] { return stop_.load() || !todo.empty() || busy == 0; });
            if (stop_ || todo.empty()) break;   // empty and nobody busy: all read
            auto [dir, depth] = todo.back();
            todo.pop_back();
            ++busy;
            int n = (int)found.size();
            l.unlock();
            progress(LoadProgress::Searching, 0, 0, std::max(n, known), util::narrow(dir));
            bool isCase = false;
            std::vector<std::pair<std::wstring, int>> sub;
            std::wstring base = dir.back() == L'\\' ? dir : dir + L"\\";
            listDir(dir, [&](const FastEntry& e) {
                if (!e.dir || e.link) return true;
                std::string name = util::lower(util::narrow(e.name));
                if (name == "system" && GetFileAttributesW(longPath(base + L"system\\controlDict").c_str()) != INVALID_FILE_ATTRIBUTES) { isCase = true; return false; }
                if (depth <= 0 || name.empty() || name[0] == '.' || isNumber(name) || util::startsWith(name, "processor") || skip.count(name)) return true;
                sub.push_back({base + e.name, depth - 1});
                return true;
            });
            l.lock();
            if (isCase) found.push_back(util::narrow(dir));
            else for (auto& x : sub) todo.push_back(std::move(x));
            --busy;
            cv.notify_all();
        }
        cv.notify_all();
    };
    std::vector<std::thread> th;
    int pr = GetThreadPriority(GetCurrentThread());
    for (size_t k = 1; k < kWorkers; ++k) th.emplace_back([&] { SetThreadPriority(GetCurrentThread(), pr); work(); });
    work();
    for (auto& t : th) t.join();
    std::sort(found.begin(), found.end());
    return found;
}

// disk use: every file under the case folder
bool Library::measure(CaseInfo& c) {
    std::vector<std::wstring> todo{util::widen(c.path)};
    uint64_t b = 0;
    long long n = 0;
    while (!todo.empty()) {
        if (stop_) return false;
        std::wstring dir = std::move(todo.back());
        todo.pop_back();
        listDir(dir, [&](const FastEntry& e) {
            if (e.dir) { if (!e.link) todo.push_back(dir + L"\\" + e.name); }
            else { b += e.size; ++n; }
            return true;
        });
    }
    c.bytes = b;
    c.files = n;
    c.sized = true;
    return true;
}

// Full: search the drives, then read what changed. Added: only the cases a run brought in, no search. Quick (tests): the known cases, no search, no sizes.
void Library::scanOnce(Mode mode) {
    auto t0 = std::chrono::steady_clock::now();
    open();
    bool fresh = mode == Full && fresh_.exchange(false);   // the Rescan button measures every case again
    std::vector<std::string> roots, pend;
    std::set<std::string> forgot;
    std::shared_ptr<const LibrarySnapshot> old;
    {
        std::lock_guard<std::mutex> l(m_);
        roots = defaultRoots();
        for (auto& u : userRoots_) roots.push_back(u);
        pend.swap(pending_);
        forgot.insert(forgotten_.begin(), forgotten_.end());
        old = snap_;
        if (old && !old->scanning) { auto s = std::make_shared<LibrarySnapshot>(*old); s->scanning = true; snap_ = s; }
    }
    std::map<std::string, const CaseInfo*> before;
    if (old) for (auto& c : old->cases) before[key(c.path)] = &c;
    std::set<std::string> seen;
    std::vector<std::string> found;
    auto addCase = [&](const std::string& p) {
        std::string k = key(p);
        if (!forgot.count(k) && seen.insert(k).second) found.push_back(norm(p));
    };
    if (old) for (auto& c : old->cases) addCase(c.path);
    for (auto& k : known_) addCase(k.first);
    for (auto& p : pend) addCase(p);
    double walkS = 0, readS = 0, sizeS = 0;
    if (mode == Full) {
        for (auto& p : findCases(roots, (int)found.size())) addCase(p);
        walkS = since(t0);
        if (stop_) return;
    }

    // summaries: a case without changes keeps what is known
    auto t1 = std::chrono::steady_clock::now();
    auto s = std::make_shared<LibrarySnapshot>();
    s->cases.resize(found.size());
    s->roots = roots;
    s->scanning = true;
    std::atomic<int> done{0};
    parallel(found.size(), [&](size_t i) {
        if (stop_) return;
        auto it = before.find(key(found[i]));
        const CaseInfo* prev = it == before.end() ? nullptr : it->second;
        if (mode == Added && prev) s->cases[i] = *prev;
        else s->cases[i] = summarizeCase(found[i], prev);
        progress(LoadProgress::Reading, ++done, (int)found.size(), (int)found.size(), found[i]);
    });
    if (stop_) return;
    int64_t now = (int64_t)time(nullptr);
    std::map<std::string, int64_t> first;
    for (auto& k : known_) first[key(k.first)] = k.second;
    for (auto& c : s->cases) {
        auto it = first.find(key(c.path));
        if (it != first.end()) c.firstSeen = it->second;
        else if (c.exists && mode != Quick) { known_.push_back({c.path, now}); c.firstSeen = now; }
        if (fresh) c.sized = false;
    }
    std::sort(s->cases.begin(), s->cases.end(), [](const CaseInfo& a, const CaseInfo& b) { return a.modified > b.modified; });
    int there = 0;
    for (auto& c : s->cases) there += c.exists;
    readS = since(t1);
    auto publish = [&](bool scanning) {   // a copy for the UI; the work goes on in s
        auto p = std::make_shared<LibrarySnapshot>(*s);
        p->scanning = scanning;
        std::lock_guard<std::mutex> l(m_);
        std::set<std::string> f(forgotten_.begin(), forgotten_.end());   // forgotten while the scan ran
        p->cases.erase(std::remove_if(p->cases.begin(), p->cases.end(), [&](const CaseInfo& c) { return f.count(key(c.path)) > 0; }), p->cases.end());
        for (auto& c : p->cases) listed_.insert(key(c.path));
        snap_ = p;
        return std::shared_ptr<const LibrarySnapshot>(p);
    };
    publish(mode != Quick);
    if (mode == Quick) { progress(LoadProgress::Done, there, there, there, ""); return; }

    // sizes: only of cases that changed
    auto t2 = std::chrono::steady_clock::now();
    std::vector<size_t> open;
    for (size_t i = 0; i < s->cases.size(); ++i) if (s->cases[i].exists && !s->cases[i].sized) open.push_back(i);
    std::mutex sm;
    auto shown = std::chrono::steady_clock::now(), saved = shown;
    save(*s);   // from now on the list is there at the next start, and each size as soon as it is measured
    done = 0;
    progress(LoadProgress::Measuring, 0, (int)open.size(), there, "");
    parallel(open.size(), [&](size_t k) {
        CaseInfo c;
        { std::lock_guard<std::mutex> l(sm); c = s->cases[open[k]]; }
        if (stop_ || !measure(c)) return;
        std::lock_guard<std::mutex> l(sm);
        s->cases[open[k]] = c;
        progress(LoadProgress::Measuring, ++done, (int)open.size(), there, c.path);
        if (since(shown) > 0.7) { shown = std::chrono::steady_clock::now(); publish(true); }
        if (since(saved) > 15) { saved = std::chrono::steady_clock::now(); save(*s); }
    });
    if (stop_) { save(*s); return; }
    sizeS = since(t2);
    known_.erase(std::remove_if(known_.begin(), known_.end(), [&](auto& k) { return forgot.count(key(k.first)) > 0; }), known_.end());
    s->scannedAt = now;
    s->scanSeconds = since(t0);
    s->walkSeconds = walkS;
    s->readSeconds = readS;
    s->sizeSeconds = sizeS;
    s->measured = (int)open.size();
    auto last = publish(false);
    save(*last);
    progress(LoadProgress::Done, there, there, there, "");
}

void Library::loop() {
    // the first look runs at normal priority: a few seconds of work, and at a low priority a busy solver would hold it up for minutes
    Mode mode = Full;
    while (!stop_) {
        scanOnce(mode);
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        std::unique_lock<std::mutex> l(m_);
        // the drives are searched every 15 minutes or with the Rescan button; a new run is added at once, without a search
        cv_.wait_for(l, std::chrono::minutes(15), [this] { return stop_.load() || kick_.load() || !pending_.empty(); });
        mode = !kick_.exchange(false) && !pending_.empty() ? Added : Full;
    }
}
