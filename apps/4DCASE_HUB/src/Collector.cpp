#include "Collector.h"
#include "C4dSuite.h"
#include "app/Util.h"
#include "FastDir.h"
#include <nlohmann/json.hpp>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <set>

namespace fs = std::filesystem;
using util::fmt;

const char* stateName(JobState s) {
    switch (s) {
        case JobState::Running: return "RUNNING";
        case JobState::Queued: return "QUEUED";
        case JobState::Done: return "DONE";
        case JobState::Failed: return "FAILED";
        case JobState::NotRunning: return "NOT RUNNING";
        case JobState::Cancelled: return "CANCELLED";
    }
    return "";
}

static std::string normPath(std::string p) {
    for (auto& c : p) if (c == '/') c = '\\';
    while (p.size() > 3 && p.back() == '\\') p.pop_back();
    return p;
}
static std::string keyOf(const std::string& p) { return util::lower(normPath(p)); }
static bool under(const std::string& k, const std::string& root) {   // k is root or inside it
    return k == root || (k.size() > root.size() && k.compare(0, root.size(), root) == 0 && k[root.size()] == '\\');
}
static uint64_t ft64(const FILETIME& f) { return ((uint64_t)f.dwHighDateTime << 32) | f.dwLowDateTime; }
static int64_t ftUnix(uint64_t t) { return t > 116444736000000000ULL ? (int64_t)((t - 116444736000000000ULL) / 10000000ULL) : 0; }

std::string fmtClock(int64_t t) {
    if (t <= 0) return "";
    time_t tt = (time_t)t;
    tm lt{};
    localtime_s(&lt, &tt);
    char b[64];
    strftime(b, sizeof b, "%a %d %b %H:%M", &lt);
    return b;
}
int64_t parseLocalTime(const std::string& s) {
    tm t{};
    if (sscanf(s.c_str(), "%d-%d-%d %d:%d:%d", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec) < 5) return 0;
    t.tm_year -= 1900;
    t.tm_mon -= 1;
    t.tm_isdst = -1;
    return (int64_t)mktime(&t);
}

// ---- command line and working folder of another process (read from its PEB; read-only)
namespace {
typedef LONG(NTAPI* NtQIP)(HANDLE, ULONG, PVOID, ULONG, PULONG);
struct PBI { PVOID r1; PVOID peb; PVOID r2[2]; ULONG_PTR pid; PVOID r3; };
struct US64 { USHORT len, max; ULONG pad; PWSTR buf; };

bool readProcStrings(HANDLE h, std::string& cwd, std::string& cmd) {
    static NtQIP q = (NtQIP)(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess");
    if (!q) return false;
    PBI pbi{};
    ULONG len = 0;
    if (q(h, 0, &pbi, sizeof(pbi), &len) != 0 || !pbi.peb) return false;
    PVOID params = nullptr;
    SIZE_T rd = 0;
    if (!ReadProcessMemory(h, (char*)pbi.peb + 0x20, &params, sizeof(params), &rd) || !params) return false;
    auto readUS = [&](size_t off, std::string& out) {
        US64 us{};
        if (!ReadProcessMemory(h, (char*)params + off, &us, sizeof(us), &rd) || !us.buf || !us.len) return;
        std::wstring w(us.len / 2, L'\0');
        if (ReadProcessMemory(h, us.buf, &w[0], us.len, &rd)) out = util::narrow(w);
    };
    readUS(0x38, cwd);   // CurrentDirectory.DosPath
    readUS(0x70, cmd);   // CommandLine
    return true;
}

std::vector<std::string> splitArgs(const std::string& cmd) {
    std::vector<std::string> r;
    if (cmd.empty()) return r;
    int n = 0;
    LPWSTR* a = CommandLineToArgvW(util::widen(cmd).c_str(), &n);
    if (!a) return r;
    for (int i = 0; i < n; ++i) r.push_back(util::narrow(a[i]));
    LocalFree(a);
    return r;
}

bool isFoamTool(const std::string& lname) {
    static const char* tools[] = {"snappyhexmesh.exe", "blockmesh.exe", "checkmesh.exe", "decomposepar.exe", "reconstructpar.exe",
                                  "reconstructparmesh.exe", "renumbermesh.exe", "postprocess.exe", "surfacefeatureextract.exe",
                                  "foamtovtk.exe", "redistributepar.exe", "mapfields.exe", "setfields.exe", "potentialfoam.exe"};
    if (lname.size() > 8 && lname.compare(lname.size() - 8, 8, "foam.exe") == 0) return true;
    for (const char* t : tools) if (lname == t) return true;
    return false;
}
bool isSolver(const std::string& lname) {
    return lname.size() > 8 && lname.compare(lname.size() - 8, 8, "foam.exe") == 0 && lname != "potentialfoam.exe" && lname != "foamtovtk.exe";
}

std::string getS(const nlohmann::json& j, const char* k) {
    auto it = j.find(k);
    if (it == j.end() || it->is_null()) return "";
    if (it->is_string()) return it->get<std::string>();
    return it->dump();
}
double getD(const nlohmann::json& j, const char* k, double def) {
    auto it = j.find(k);
    if (it == j.end()) return def;
    if (it->is_number()) return it->get<double>();
    if (it->is_string()) { char* e = nullptr; std::string s = it->get<std::string>(); double v = strtod(s.c_str(), &e); return e != s.c_str() ? v : def; }
    return def;
}

std::string findLog(const std::string& caseDir) {
    std::string best;
    uint64_t bt = 0;
    auto scan = [&](const fs::path& dir, bool logsDir) {
        listDir(dir.wstring(), [&](const FastEntry& e) {
            if (e.dir) return true;
            std::string n = util::lower(util::narrow(e.name));
            bool ok = logsDir ? util::endsWith(n, ".log") : (util::startsWith(n, "log.") || n == "log");
            if (!ok) return true;
            std::wstring p = (dir / e.name).wstring();
            uint64_t t = e.time;   // the folder may show an old date for a log that is still open: ask the file
            WIN32_FILE_ATTRIBUTE_DATA a{};
            if (GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &a)) t = ((uint64_t)a.ftLastWriteTime.dwHighDateTime << 32) | a.ftLastWriteTime.dwLowDateTime;
            if (best.empty() || t > bt) { bt = t; best = util::narrow(p); }
            return true;
        });
    };
    fs::path d(util::widen(caseDir));
    scan(d, false);
    scan(d / L"logs", true);
    return best;
}
}  // namespace

std::string Collector::queueDir() { return c4dfolder::ready() ? c4dfolder::in("4DCASE_CFD\\queue") : publicQueue(); }
std::string Collector::publicQueue() {
    const char* pub = getenv("PUBLIC");   // the Windows public folder (all users)
    const char* sd = getenv("SystemDrive");
    std::string base = pub && *pub ? std::string(pub) : std::string(sd && *sd ? sd : "C:") + "\\Users\\Public";
    return util::join(util::join(base, "4DCASE_CFD"), "queue");
}

Collector::Collector() = default;
Collector::~Collector() { stop(); }

void Collector::start(double periodSeconds) {
    period_ = periodSeconds;
    stop_ = false;
    th_ = std::thread([this] { loop(); });
}
void Collector::stop() {
    stop_ = true;
    cv_.notify_all();
    if (th_.joinable()) th_.join();
}
void Collector::refreshNow() { forget_ = true; kick_ = true; cv_.notify_all(); }
std::shared_ptr<const Snapshot> Collector::snapshot() {
    std::lock_guard<std::mutex> l(m_);
    return snap_;
}
void Collector::loop() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    while (!stop_) {
        collectOnce(false);
        std::unique_lock<std::mutex> l(m_);
        cv_.wait_for(l, std::chrono::milliseconds(backlog_ ? 50 : (int)(period_ * 1000)), [this] { return stop_.load() || kick_.load(); });
        kick_ = false;
    }
}

// ---- OpenFOAM log, read incrementally (UTF-8/ASCII or the UTF-16 that PowerShell redirection writes)
LogInfo* Collector::parseLog(const std::string& path) {
    auto& up = logs_[util::lower(path)];
    if (!up) { up = std::make_unique<LogInfo>(); up->path = path; }
    LogInfo& L = *up;
    HANDLE h = CreateFileW(util::widen(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return &L;
    LARGE_INTEGER sz{};
    GetFileSizeEx(h, &sz);
    FILETIME wt{};
    GetFileTime(h, nullptr, nullptr, &wt);
    L.mtime = ftUnix(ft64(wt));
    uint64_t size = (uint64_t)sz.QuadPart;
    if (size < L.offset) { std::string p = L.path; L = LogInfo(); L.path = p; }   // rewritten
    DWORD got = 0;
    if (!L.bomChecked && size >= 3) {
        unsigned char b[3] = {0, 0, 0};
        ReadFile(h, b, 3, &got, nullptr);
        L.utf16 = b[0] == 0xFF && b[1] == 0xFE;
        L.offset = L.utf16 ? 2 : (b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) ? 3 : 0;
        L.bomChecked = true;
    }
    auto line = [&](const std::string& s) {
        const char* c = s.c_str();
        auto starts = [&](const char* p) { return strncmp(c, p, strlen(p)) == 0; };
        if (starts("Time = ")) {
            double v = atof(c + 7);
            L.prevTime = L.time;
            L.time = v;
            if (L.firstTime < 0) L.firstTime = v;
            else if (L.secondTime < 0) L.secondTime = v;
            if (!L.curResid.empty()) L.resid = L.curResid;
            L.curResid.clear();
        } else if (starts("ExecutionTime = ")) {
            const char* k = strstr(c, "ClockTime = ");
            if (k) {
                L.clock = atof(k + 12);
                if (L.time >= 0) {
                    L.hist.emplace_back((float)L.clock, (float)L.time);
                    if (L.hist.size() > 4000) {   // keep the whole run, at half the density
                        std::vector<std::pair<float, float>> h2;
                        for (size_t i = 0; i < L.hist.size(); i += 2) h2.push_back(L.hist[i]);
                        if (h2.back() != L.hist.back()) h2.push_back(L.hist.back());
                        L.hist.swap(h2);
                    }
                }
            }
        } else if (starts("Courant Number mean: ")) {
            L.courantMean = atof(c + 21);
            const char* k = strstr(c, "max: ");
            if (k) L.courantMax = atof(k + 5);
        } else if (const char* k = strstr(c, "Solving for ")) {
            const char* r = strstr(c, "Initial residual = ");
            const char* e = strchr(k, ',');
            if (r && e) {
                std::string f(k + 12, e);
                bool seen = false;
                for (auto& p : L.curResid) seen |= p.first == f;
                if (!seen) L.curResid.emplace_back(f, atof(r + 19));
            }
        } else if (starts("Exec ")) {
            const char* k = strchr(c, ':');
            if (k) {   // "<folder>\bin\pisoFoam.exe -parallel" -> "pisoFoam -parallel"
                std::string e = util::trim(k + 1);
                size_t sp = e.find(' ');
                std::string exe = util::filename(e.substr(0, sp)), rest = sp == std::string::npos ? "" : e.substr(sp);
                if (util::endsWith(util::lower(exe), ".exe")) exe = exe.substr(0, exe.size() - 4);
                L.exec = exe + rest;
            }
        } else if (starts("nProcs ")) {
            const char* k = strchr(c, ':');
            if (k) L.nProcs = atoi(k + 1);
        } else if (s == "End") {
            L.ended = true;
        } else if (strstr(c, "FOAM FATAL") || strstr(c, "FOAM aborting")) {
            L.fatal = true;
            if (L.fatalMsg.empty()) L.fatalMsg = s;
        }
        if (s.find_first_not_of(" \t") != std::string::npos || (!L.tail.empty() && !L.tail.back().empty())) L.tail.push_back(s);
        if (L.tail.size() > 600) L.tail.erase(L.tail.begin(), L.tail.begin() + 200);
    };
    LARGE_INTEGER pos;
    pos.QuadPart = (LONGLONG)L.offset;
    SetFilePointerEx(h, pos, nullptr, FILE_BEGIN);
    std::vector<char> buf;
    while (L.offset < size) {
        uint64_t n = std::min<uint64_t>(size - L.offset, 4u << 20);
        if (L.utf16) n &= ~1ULL;
        if (n == 0) break;
        buf.resize((size_t)n);
        if (!ReadFile(h, buf.data(), (DWORD)n, &got, nullptr) || got == 0) break;
        if (L.utf16) got &= ~1u;
        L.offset += got;
        std::string text;
        if (L.utf16) {
            text.reserve(got / 2);
            for (DWORD i = 0; i + 1 < got; i += 2) {
                unsigned v = (unsigned char)buf[i] | ((unsigned)(unsigned char)buf[i + 1] << 8);
                text.push_back(v < 128 ? (char)v : '?');
            }
        } else text.assign(buf.data(), got);
        size_t start = 0;
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] != '\n') continue;
            std::string s = L.partial + text.substr(start, i - start);
            L.partial.clear();
            if (!s.empty() && s.back() == '\r') s.pop_back();
            line(s);
            start = i + 1;
        }
        L.partial += text.substr(start);
        if (L.partial.size() > 65536) L.partial.clear();
    }
    CloseHandle(h);
    return &L;
}

double Collector::endTime(const std::string& caseDir) {
    std::string p = util::join(util::join(caseDir, "system"), "controlDict");
    int64_t mt = util::fileTime(p);
    CtlCache& c = ctl_[util::lower(p)];
    if (mt == c.mtime) return c.endTime;
    c.mtime = mt;
    c.endTime = -1;
    std::string t = util::readText(p);
    for (auto& l : util::split(t, '\n')) {
        std::string s = util::trim(l);
        if (s.compare(0, 7, "endTime") == 0 && s.size() > 7 && (s[7] == ' ' || s[7] == '\t')) {
            char* e = nullptr;
            const char* v = s.c_str() + 7;
            double d = strtod(v, &e);
            if (e != v) c.endTime = d;
        }
    }
    return c.endTime;
}

// ---- stages of a run, from its logs
namespace {
struct StepT { const char* id; const char* title; bool optional; };
// the 4D CASE CFD pipeline (src/engine/Pipeline.cpp), in order
const StepT kAppSteps[] = {
    {"features", "Feature edges", true}, {"blockMesh", "Wind tunnel block mesh", false}, {"decompose", "Split for parallel", false},
    {"snappy", "Mesh around the vehicle (snappyHexMesh)", false}, {"restore0", "Initial and boundary conditions", false},
    {"checkMesh", "Mesh quality check", false}, {"meshView", "Mesh view (slice + surface)", true}, {"potential", "Potential flow start", false},
    {"simple", "Steady RANS (simpleFoam)", false}, {"lesPrep", "Switch to LES", true}, {"piso", "Transient LES (pisoFoam)", true},
    {"reconstructMesh", "Collect the mesh (reconstructParMesh)", false}, {"reconstruct", "Collect results (reconstructPar)", false},
    {"vtk", "Export VTK (foamToVTK)", true}};
// OpenFOAM tools run by hand / by Allrun scripts (log.<app>)
std::string toolTitle(const std::string& app) {
    static const std::pair<const char*, const char*> t[] = {
        {"surfaceFeatureExtract", "Feature edges"}, {"surfaceFeatures", "Feature edges"}, {"blockMesh", "Block mesh"},
        {"decomposePar", "Split for parallel"}, {"snappyHexMesh", "Mesh around the geometry (snappyHexMesh)"}, {"topoSet", "Cell sets (topoSet)"},
        {"checkMesh", "Mesh quality check"}, {"renumberMesh", "Renumber mesh"}, {"potentialFoam", "Potential flow start"},
        {"simpleFoam", "Steady RANS (simpleFoam)"}, {"pisoFoam", "Transient (pisoFoam)"}, {"pimpleFoam", "Transient (pimpleFoam)"},
        {"reconstructParMesh", "Collect the mesh (reconstructParMesh)"}, {"reconstructPar", "Collect results (reconstructPar)"},
        {"foamToVTK", "Export VTK (foamToVTK)"}, {"postProcess", "Post-processing"}, {"redistributePar", "Redistribute (redistributePar)"}};
    for (auto& p : t) if (app == p.first) return p.second;
    return app;
}
void fileTimes(const std::string& p, int64_t& created, int64_t& written) {
    WIN32_FILE_ATTRIBUTE_DATA d{};
    created = written = 0;
    if (GetFileAttributesExW(util::widen(p).c_str(), GetFileExInfoStandard, &d)) {
        created = ftUnix(ft64(d.ftCreationTime));
        written = ftUnix(ft64(d.ftLastWriteTime));
    }
}
}  // namespace

std::vector<Stage> Collector::stagesOf(const std::string& caseDir, bool live, const std::string& liveExe, bool open) {
    std::vector<Stage> out;
    std::error_code ec;
    fs::path d(util::widen(caseDir));
    // 4D CASE CFD run: logs\NN_<id>.log
    std::vector<std::pair<int, std::string>> app;
    if (fs::is_directory(d / L"logs", ec))
        for (fs::directory_iterator it(d / L"logs", ec), end; !ec && it != end; it.increment(ec)) {
            std::string n = util::narrow(it->path().filename().wstring());
            if (n.size() > 7 && isdigit((unsigned char)n[0]) && isdigit((unsigned char)n[1]) && n[2] == '_' && util::endsWith(n, ".log"))
                app.push_back({atoi(n.c_str()), util::narrow(it->path().wstring())});
        }
    if (!app.empty()) {
        std::sort(app.begin(), app.end());
        int lastT = -1;
        for (size_t i = 0; i < app.size(); ++i) {
            Stage s;
            s.log = app[i].second;
            s.id = util::stem(s.log).substr(3);
            s.title = s.id;
            for (int k = 0; k < (int)(sizeof kAppSteps / sizeof kAppSteps[0]); ++k)
                if (s.id == kAppSteps[k].id) { s.title = kAppSteps[k].title; lastT = std::max(lastT, k); }
            fileTimes(s.log, s.t0, s.t1);
            LogInfo* L = parseLog(s.log);
            bool last = i + 1 == app.size();
            s.state = L->fatal ? StageState::Failed : (last && live) ? StageState::Running : StageState::Done;
            out.push_back(s);
        }
        if (open)
            for (int k = lastT + 1; k < (int)(sizeof kAppSteps / sizeof kAppSteps[0]); ++k)
                if (!kAppSteps[k].optional) { Stage s; s.id = kAppSteps[k].id; s.title = kAppSteps[k].title; out.push_back(s); }
        return out;
    }
    // OpenFOAM case run by hand or by a script: log.<app>[_suffix]
    for (fs::directory_iterator it(d, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        std::string n = util::narrow(it->path().filename().wstring());
        if (!util::startsWith(n, "log.") || n.size() < 5) continue;
        Stage s;
        s.log = util::narrow(it->path().wstring());
        std::string rest = n.substr(4);
        size_t us = rest.find('_');
        std::string a = rest.substr(0, us), suffix = us == std::string::npos ? "" : util::replaceAll(rest.substr(us + 1), "_", " ");
        s.id = rest;
        s.title = toolTitle(a) + (suffix.empty() ? "" : " (" + suffix + ")");
        fileTimes(s.log, s.t0, s.t1);
        LogInfo* L = parseLog(s.log);
        s.state = L->fatal ? StageState::Failed : StageState::Done;
        if (live && util::lower(a) == util::lower(liveExe)) s.state = StageState::Running;
        out.push_back(s);
    }
    std::sort(out.begin(), out.end(), [](const Stage& a, const Stage& b) { return a.t0 < b.t0; });
    // an older log of the running tool is done (or was stopped); only the newest one runs
    for (size_t i = 0; i < out.size(); ++i)
        if (out[i].state == StageState::Running)
            for (size_t k = i + 1; k < out.size(); ++k)
                if (out[k].state == StageState::Running) { out[i].state = StageState::Done; break; }
    return out;
}

// progress, speed and time left of a run, from its log
void Collector::readLog(Job& j) {
    if (j.state == JobState::Queued || j.state == JobState::Cancelled) return;
    if (j.logPath.empty() && !j.caseDir.empty()) j.logPath = findLog(j.caseDir);
    if (j.logPath.empty()) j.logPath = j.runOutput;
    if (j.logPath.empty()) return;
    LogInfo* L = parseLog(j.logPath);
    if (j.live && L->mtime > 0 && j.startedUnix > 0 && L->mtime < j.startedUnix - 60) { j.logPath.clear(); return; }   // an old log
    j.exec = L->exec;
    j.t = L->time;
    j.courantMax = L->courantMax;
    j.courantMean = L->courantMean;
    j.hist = L->hist;
    j.tail.assign(L->tail.size() > 300 ? L->tail.end() - 300 : L->tail.begin(), L->tail.end());
    j.resid = L->curResid.empty() ? L->resid : (L->resid.empty() ? L->curResid : L->resid);
    j.fatalMsg = L->fatalMsg;
    std::string lp = util::lower(j.logPath);
    j.stepOnlyEta = lp.find("\\logs\\") != std::string::npos;
    if (j.stepOnlyEta) {   // 4D CASE CFD pipeline: logs\05_simple.log
        std::string s = util::stem(j.logPath);
        if (s.size() > 3 && isdigit((unsigned char)s[0]) && s[2] == '_') s = "step " + s.substr(0, 2) + " " + s.substr(3);
        j.step = s;
    }
    if (j.solver.empty() && !L->exec.empty()) j.solver = util::split(L->exec, ' ')[0];
    if (j.cores == 0 && L->nProcs > 0) j.cores = L->nProcs;
    if (L->firstTime >= 0) j.t0 = L->secondTime > L->firstTime ? L->firstTime - (L->secondTime - L->firstTime) : L->firstTime;
    if (j.tEnd <= 0) {
        std::string cd = j.caseDir;
        if (j.stepOnlyEta) cd = util::parent(util::parent(j.logPath));
        else if (!L->path.empty()) cd = util::parent(L->path);
        j.tEnd = endTime(cd);
    }
    double dt = L->time - L->prevTime;
    j.iterBased = L->prevTime >= 0 && std::fabs(dt - 1.0) < 1e-9;
    if (j.iterBased && j.t0 < 0) j.t0 = 0;
    if (!L->hist.empty()) {
        auto b = L->hist.back();
        size_t i = L->hist.size() - 1;
        while (i > 0 && L->hist[i].first > b.first - 1800) --i;   // the last 30 minutes
        auto a = L->hist[i];
        if (b.first - a.first > 20 && b.second > a.second) j.rate = (b.second - a.second) / (b.first - a.first);
        if (j.rate > 0 && dt > 0) j.secPerStep = dt / j.rate;
        if (!j.live && j.elapsed < 0) j.elapsed = b.first;
    }
    if (j.live && L->ended) j.state = JobState::Running;   // finishing
    if (!j.live && L->ended) j.state = JobState::Done;
    if (j.rate > 0 && j.tEnd > j.t && j.t >= 0 && (j.live || j.state == JobState::Running)) j.eta = (j.tEnd - j.t) / j.rate;
    if (j.state == JobState::Done) j.eta = 0;
}

// the stages of a run (RUN PROCESS strip)
void Collector::readStages(Job& j) {
    if (j.state == JobState::Queued || j.state == JobState::Cancelled || j.caseDir.empty()) return;
    bool open = j.live || j.state == JobState::Running || j.state == JobState::NotRunning;
    j.stages = stagesOf(j.caseDir, j.live, j.live ? j.solver : "", open);
    int n = (int)j.stages.size();
    for (int i = 0; i < n; ++i)
        if (j.stages[i].state == StageState::Running) j.step = fmt("%d/%d  %s", i + 1, n, j.stages[i].title.c_str());
}

void Collector::collectOnce(bool all) {
    LARGE_INTEGER q0, q1, qf;
    QueryPerformanceCounter(&q0);
    auto S = std::make_shared<Snapshot>();
    Snapshot& snap = *S;
    int64_t now = (int64_t)time(nullptr);
    snap.at = now;
    snap.queueDir = queueDir();
    {
        wchar_t b[256];
        DWORD n = 256;
        if (GetComputerNameW(b, &n)) snap.host = util::narrow(std::wstring(b, n));
    }
    MEMORYSTATUSEX ms{sizeof(ms)};
    GlobalMemoryStatusEx(&ms);
    snap.ramFreeGB = ms.ullAvailPhys / 1073741824.0;
    snap.ramTotalGB = ms.ullTotalPhys / 1073741824.0;
    snap.logicalCores = (int)GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    {
        static int phys = 0;
        if (!phys) {
            DWORD len = 0;
            GetLogicalProcessorInformation(nullptr, &len);
            std::vector<SYSTEM_LOGICAL_PROCESSOR_INFORMATION> v(len / sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION) + 1);
            if (GetLogicalProcessorInformation(v.data(), &len))
                for (size_t i = 0; i < len / sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION); ++i) phys += v[i].Relationship == RelationProcessorCore;
            if (!phys) phys = snap.logicalCores;
        }
        snap.physicalCores = phys;
    }
    {
        FILETIME fi, fk, fu;
        if (GetSystemTimes(&fi, &fk, &fu)) {
            uint64_t idle = ft64(fi), total = ft64(fk) + ft64(fu);
            if (sysTotal_ && total > sysTotal_) snap.cpuPct = 100.0 * (1.0 - double(idle - sysIdle_) / double(total - sysTotal_));
            sysIdle_ = idle;
            sysTotal_ = total;
        }
    }

    // ---- processes
    struct P { uint32_t pid, ppid; std::string name, lname; };
    std::vector<P> ps;
    std::map<uint32_t, size_t> byPid;
    HANDLE th = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (th != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{sizeof(pe)};
        for (BOOL ok = Process32FirstW(th, &pe); ok; ok = Process32NextW(th, &pe)) {
            P p{pe.th32ProcessID, pe.th32ParentProcessID, util::narrow(pe.szExeFile), ""};
            p.lname = util::lower(p.name);
            byPid[p.pid] = ps.size();
            ps.push_back(p);
        }
        CloseHandle(th);
    }
    std::set<uint32_t> seen;
    struct Live { double cpu = 0; uint64_t mem = 0; uint64_t created = 0; };
    auto info = [&](uint32_t pid, bool wantCpu, Live* out) -> ProcCache* {
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
        if (!h) h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!h) return nullptr;
        FILETIME c, e, k, u;
        uint64_t created = 0, cpu = 0;
        if (GetProcessTimes(h, &c, &e, &k, &u)) { created = ft64(c); cpu = ft64(k) + ft64(u); }
        double wall = util::secondsSinceStart();   // sampled with the CPU times
        ProcCache& pc = procs_[pid];
        if (pc.created != created) { pc = ProcCache(); pc.created = created; readProcStrings(h, pc.cwd, pc.cmd); }
        if (wantCpu && out) {
            if (pc.wall > 0 && wall > pc.wall && cpu >= pc.cpu100ns) out->cpu = (cpu - pc.cpu100ns) * 1e-7 / (wall - pc.wall);
            pc.cpu100ns = cpu;
            pc.wall = wall;
            PROCESS_MEMORY_COUNTERS pm{};
            if (GetProcessMemoryInfo(h, &pm, sizeof(pm))) out->mem = pm.WorkingSetSize;
            out->created = created;
        }
        CloseHandle(h);
        seen.insert(pid);
        return &pc;
    };
    // who started it: the 4D CASE CFD app, its command-line pipeline, a PowerShell script, ...
    auto launcher = [&](uint32_t pid) -> std::string {
        uint32_t cur = pid;
        for (int depth = 0; depth < 10; ++depth) {
            auto it = byPid.find(cur);
            if (it == byPid.end()) break;
            const P& p = ps[it->second];
            if (depth > 0) {
                if (p.lname == "4dcase_cfd.exe") return "4D CASE CFD app";
                if (util::startsWith(p.lname, "cfd_selftest")) return "4D CASE CFD pipeline (command line)";
                if (p.lname == "powershell.exe" || p.lname == "pwsh.exe" || p.lname == "cmd.exe" || p.lname == "bash.exe" || p.lname == "python.exe") {
                    ProcCache* pc = info(p.pid, false, nullptr);
                    std::string script;
                    if (pc) {
                        auto a = splitArgs(pc->cmd);
                        for (size_t i = 0; i + 1 < a.size(); ++i)
                            if (util::lower(a[i]) == "-file" || util::lower(a[i]) == "/c" || util::endsWith(util::lower(a[i + 1]), ".ps1") || util::endsWith(util::lower(a[i + 1]), ".py")) { script = util::filename(a[i + 1]); break; }
                    }
                    return script.empty() ? p.name : "script " + script;
                }
            }
            if (p.ppid == cur || p.ppid == 0) break;
            cur = p.ppid;
        }
        return "OpenFOAM (started directly)";
    };
    // what "Stop" ends for this process: the 4D CASE CFD command-line pipeline above it, else its mpiexec job, else itself.
    // Never the 4D CASE CFD app or a script: they see the step fail and carry on (the app stops its run, a queue script moves on).
    auto stopRootOf = [&](uint32_t pid) -> StopRoot {
        uint32_t cur = pid, mpi = 0, sel = 0;
        for (int depth = 0; depth < 10; ++depth) {
            auto it = byPid.find(cur);
            if (it == byPid.end()) break;
            const P& p = ps[it->second];
            if (p.lname == "4dcase_cfd.exe" || p.lname == "powershell.exe" || p.lname == "pwsh.exe" || p.lname == "cmd.exe" || p.lname == "explorer.exe") break;
            if (p.lname == "mpiexec.exe" && !mpi) mpi = p.pid;
            if (util::startsWith(p.lname, "cfd_selftest")) { sel = p.pid; break; }
            if (p.ppid == cur || p.ppid == 0) break;
            cur = p.ppid;
        }
        StopRoot r;
        r.pid = sel ? sel : mpi ? mpi : pid;
        r.name = ps[byPid[r.pid]].name;
        ProcCache* pc = info(r.pid, false, nullptr);
        r.created = pc ? pc->created : 0;
        return r;
    };
    auto addRoot = [](Job& j, const StopRoot& r) {
        for (auto& x : j.stopRoots) if (x.pid == r.pid) return;
        if (r.created) j.stopRoots.push_back(r);
    };

    std::map<std::string, Job> live;
    std::map<std::string, std::map<std::string, int>> exes;
    for (auto& p : ps) {
        if (!isFoamTool(p.lname)) continue;
        ++snap.foamProcesses;
        Live lv;
        ProcCache* pc = info(p.pid, true, &lv);
        std::string caseDir = pc ? pc->cwd : "";
        if (pc) {
            auto a = splitArgs(pc->cmd);
            for (size_t i = 1; i + 1 < a.size(); ++i)
                if (a[i] == "-case") {
                    caseDir = a[i + 1];
                    if (!(caseDir.size() > 1 && (caseDir[1] == ':' || caseDir[0] == '\\'))) caseDir = util::join(pc->cwd, caseDir);
                }
        }
        caseDir = normPath(caseDir);
        std::string key = caseDir.empty() ? "?" + p.lname : keyOf(caseDir);
        Job& j = live[key];
        if (j.key.empty()) {
            j.key = key;
            j.caseDir = caseDir;
            j.live = true;
            j.state = JobState::Running;
            j.source = launcher(p.pid);
        }
        std::string exe = p.name.size() > 4 ? p.name.substr(0, p.name.size() - 4) : p.name;
        ++exes[key][exe];
        j.pids.push_back(p.pid);
        addRoot(j, stopRootOf(p.pid));
        if (isSolver(p.lname)) j.solverRunning = true;
        j.cpu += lv.cpu;
        j.memBytes += lv.mem;
        int64_t cu = ftUnix(lv.created);
        if (cu > 0 && (j.startedUnix == 0 || cu < j.startedUnix)) j.startedUnix = cu;
    }
    for (auto& [key, m] : exes) {
        Job& j = live[key];
        std::string best;
        int bestN = 0;
        bool bestSolver = false;
        for (auto& [exe, n] : m) {
            bool sol = isSolver(util::lower(exe) + ".exe");
            if (best.empty() || (sol && !bestSolver) || (sol == bestSolver && n > bestN)) { best = exe; bestN = n; bestSolver = sol; }
        }
        j.solver = best;
        j.step = best;
        j.cores = bestN;
    }
    // the 4D CASE CFD command-line pipeline between two OpenFOAM steps still counts as running
    for (auto& p : ps) {
        if (!util::startsWith(p.lname, "cfd_selftest")) continue;
        ProcCache* pc = info(p.pid, false, nullptr);
        if (!pc) continue;
        auto a = splitArgs(pc->cmd);
        std::string out;
        for (size_t i = 1; i + 1 < a.size(); ++i) if (a[i] == "--out") out = a[i + 1];
        if (out.empty()) continue;
        std::string k = keyOf(out);
        bool has = false;
        for (auto& [key, j] : live)
            if (under(key, k)) { has = true; j.source = "4D CASE CFD pipeline (command line)"; }
        if (!has) {
            Job& j = live[k];
            j.key = k;
            j.caseDir = normPath(out);
            j.live = true;
            j.state = JobState::Running;
            j.solver = "4D CASE CFD pipeline";
            j.step = "between steps";
            j.source = "4D CASE CFD pipeline (command line)";
            addRoot(j, StopRoot{p.pid, pc->created, p.name});
            FILETIME c, e, kk, u;
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p.pid);
            if (h) { if (GetProcessTimes(h, &c, &e, &kk, &u)) j.startedUnix = ftUnix(ft64(c)); CloseHandle(h); }
        }
    }
    for (auto it = procs_.begin(); it != procs_.end();) it = seen.count(it->first) ? std::next(it) : procs_.erase(it);

    // ---- the planned queue (%PUBLIC%\4DCASE_CFD\queue\*.json)
    std::vector<Job> jobs;
    std::set<std::string> claimed;
    std::error_code ec;
    std::vector<fs::path> files;
    for (const std::string& q : snap.queueDir == publicQueue() ? std::vector<std::string>{snap.queueDir} : std::vector<std::string>{snap.queueDir, publicQueue()})   // with MCP: the work folder too
        for (fs::directory_iterator it(fs::path(util::widen(q)), ec), end; !ec && it != end; it.increment(ec))
            if (it->path().extension() == L".json") files.push_back(it->path());
    std::sort(files.begin(), files.end());
    if (forget_.exchange(false)) resting_.clear();   // Update button: read everything again
    for (auto& f : files) {
        std::string fk = util::narrow(f.wstring());
        int64_t fm = util::fileTime(fk);
        auto rest = resting_.find(fk);
        if (rest != resting_.end() && rest->second.fileTime == fm && now < rest->second.until) {
            bool alive = false;   // it may have been started again
            std::string ck = keyOf(rest->second.job.caseDir);
            if (rest->second.job.state == JobState::NotRunning && !ck.empty()) for (auto& [key, j] : live) alive |= under(key, ck) || under(ck, key);
            if (!alive) { jobs.push_back(rest->second.job); continue; }
        }
        std::string text = util::readText(util::narrow(f.wstring()));
        if (text.size() >= 3 && (unsigned char)text[0] == 0xEF) text = text.substr(3);
        nlohmann::json q = nlohmann::json::parse(text, nullptr, false);
        if (q.is_discarded() || !q.is_object()) continue;
        Job e;
        e.inQueue = true;
        e.id = getS(q, "id");
        if (e.id.empty()) e.id = util::narrow(f.stem().wstring());
        e.name = getS(q, "name");
        e.caseDir = normPath(getS(q, "case"));
        e.solver = getS(q, "solver");
        e.plan = getS(q, "plan");
        e.note = getS(q, "note");
        e.runOutput = getS(q, "log");   // the solver log is found in the case folder; this is the fallback
        e.queueFile = util::narrow(f.wstring());
        e.cores = (int)getD(q, "cores", 0);
        e.order = (int)getD(q, "order", 1 << 30);
        e.estHours = getD(q, "est_hours", -1);
        e.tEnd = getD(q, "end_time", -1);
        e.submitted = getS(q, "submitted");
        e.started = getS(q, "started");
        e.finished = getS(q, "finished");
        std::string st = util::lower(getS(q, "state"));
        e.state = st == "running" ? JobState::Running : st == "done" ? JobState::Done : st == "failed" ? JobState::Failed
                : st == "cancelled" ? JobState::Cancelled : JobState::Queued;
        std::string ck = keyOf(e.caseDir);
        Job* match = nullptr;
        if (!ck.empty() && e.state != JobState::Done && e.state != JobState::Failed && e.state != JobState::Cancelled)
            for (auto& [key, j] : live)
                if (!claimed.count(key) && (under(key, ck) || under(ck, key))) { match = &j; claimed.insert(key); break; }
        if (match) {   // the planned task is running now
            Job& j = *match;
            j.id = e.id; j.inQueue = true; j.name = e.name; j.plan = e.plan; j.note = e.note; j.order = e.order; j.estHours = e.estHours;
            j.submitted = e.submitted; j.started = e.started;
            if (e.tEnd > 0) j.tEnd = e.tEnd;
            j.runOutput = e.runOutput;
            j.queueFile = e.queueFile;
            if (!e.started.empty()) { int64_t s = parseLocalTime(e.started); if (s > 0) j.startedUnix = s; }
            missing_.erase(e.id);
            continue;
        }
        e.key = "queue:" + e.id;
        if (!e.started.empty()) e.startedUnix = parseLocalTime(e.started);
        if (e.state == JobState::Running) {   // planned as running, but no OpenFOAM process for it now
            int miss = ++missing_[e.id];
            std::string lp = findLog(e.caseDir);
            if (lp.empty()) lp = e.runOutput;
            LogInfo* L = lp.empty() ? nullptr : parseLog(lp);
            if (L && L->ended) e.state = JobState::Done;
            else if (L && L->fatal) e.state = JobState::Failed;
            else if (miss >= 3 || !L || now - L->mtime > 600) e.state = JobState::NotRunning;   // no process and a quiet log: it does not run
        } else missing_.erase(e.id);
        jobs.push_back(e);
    }
    for (auto& [key, j] : live) jobs.push_back(j);

    // ---- logs and stages. A run that is over does not change: it is read once and then kept. The first round reads old logs
    // for a quarter of a second at a time, so that the running ones are on the screen at once.
    auto over = [](const Job& j) { return !j.live && j.state != JobState::Running && j.state != JobState::Queued; };
    std::set<std::string> inUse;
    for (auto& j : jobs) {
        if (over(j)) continue;
        readLog(j);
        readStages(j);
        inUse.insert(util::lower(j.logPath));
        for (auto& s : j.stages) inUse.insert(util::lower(s.log));
    }
    backlog_ = false;
    LARGE_INTEGER b0, b1, bf;
    QueryPerformanceCounter(&b0);
    QueryPerformanceFrequency(&bf);
    for (auto& j : jobs) {
        if (j.rested || !over(j)) continue;
        if (stop_) return;
        QueryPerformanceCounter(&b1);
        if (!all && (b1.QuadPart - b0.QuadPart) * 1000 / bf.QuadPart > 250) { backlog_ = true; break; }
        readLog(j);
        readStages(j);
        std::vector<std::string> read{j.logPath};
        for (auto& s : j.stages) read.push_back(s.log);
        for (auto& p : read) if (!inUse.count(util::lower(p))) logs_.erase(util::lower(p));   // the text is not needed again
        if (j.queueFile.empty()) continue;
        j.rested = true;
        resting_[j.queueFile] = {util::fileTime(j.queueFile), now + (j.state == JobState::NotRunning ? 60 : 3600), j};
    }
    for (auto& j : jobs) {
        if (j.startedUnix > 0 && (j.live || j.state == JobState::Running || j.state == JobState::NotRunning)) j.elapsed = (double)(now - j.startedUnix);
        if (j.name.empty()) {
            std::string p = j.caseDir;
            std::string a = util::filename(p), b = util::filename(util::parent(p));
            j.name = b.empty() ? a : b + "\\" + a;
        }
        if (j.solver.empty() && !j.exec.empty()) j.solver = j.exec;
    }

    // ---- order: running, not running, queued (planned order), finished (latest first)
    auto rank = [](const Job& j) {
        switch (j.state) {
            case JobState::Running: return 0;
            case JobState::NotRunning: return 1;
            case JobState::Queued: return 2;
            default: return 3;
        }
    };
    std::stable_sort(jobs.begin(), jobs.end(), [&](const Job& a, const Job& b) {
        if (rank(a) != rank(b)) return rank(a) < rank(b);
        if (rank(a) == 3) return a.finished > b.finished;
        return a.order < b.order;
    });
    // ---- planned timeline: the running jobs, then the queue one after another
    double cursor = (double)now;
    for (auto& j : jobs) {
        if (j.state != JobState::Running) continue;
        j.planStart = j.startedUnix > 0 ? (double)j.startedUnix : (double)now;
        if (j.eta >= 0 && !j.stepOnlyEta) j.planEnd = now + j.eta;
        else if (j.estHours > 0 && j.startedUnix > 0) j.planEnd = std::max(now + std::max(0.0, j.eta), j.startedUnix + j.estHours * 3600);   // never before the end of the step that runs now
        else if (j.eta >= 0) j.planEnd = now + j.eta;
        if (j.planEnd > cursor) cursor = j.planEnd;
    }
    for (auto& j : jobs) {
        if (j.state != JobState::Queued) continue;
        j.planStart = cursor;
        if (j.estHours > 0) { j.planEnd = cursor + j.estHours * 3600; cursor = j.planEnd; }
    }

    snap.jobs = std::move(jobs);
    QueryPerformanceCounter(&q1);
    QueryPerformanceFrequency(&qf);
    snap.collectMs = (q1.QuadPart - q0.QuadPart) * 1000.0 / qf.QuadPart;
    std::lock_guard<std::mutex> l(m_);
    snap_ = S;
}
