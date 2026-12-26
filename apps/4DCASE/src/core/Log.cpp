#include "core/Log.h"
#include "core/Util.h"
#include <cstdarg>
#include <atomic>

namespace c4d {

namespace {
std::mutex g_mx;
std::vector<LogEntry> g_entries;
std::string g_activity;
float g_progress = -1.f;
double g_activitySince = 0;
std::function<std::string()> g_ctx;
std::function<void(const LogEntry&)> g_listener;
std::string g_errorDir;
std::string g_fileLog;
std::atomic<int> g_errCount{0};
const size_t kMaxEntries = 20000;

std::string vfmt(const char* fmt, va_list ap) {
    char buf[4096];
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    if (n < 0) return {};
    return std::string(buf, (size_t)std::min(n, (int)sizeof(buf) - 1));
}
const char* lvName(LogLevel l) {
    switch (l) { case LogLevel::Debug: return "DBG"; case LogLevel::Info: return "INF"; case LogLevel::Cmd: return "CMD";
                 case LogLevel::Warn: return "WRN"; case LogLevel::Error: return "ERR"; }
    return "?";
}
}

void Log::add(LogLevel lv, const std::string& msg) {
    LogEntry e{nowSec(), timeStamp(), lv, msg};
    std::function<void(const LogEntry&)> listener;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        g_entries.push_back(e);
        if (g_entries.size() > kMaxEntries) g_entries.erase(g_entries.begin(), g_entries.begin() + kMaxEntries / 4);
        listener = g_listener;
        if (!g_fileLog.empty()) {
            FILE* f = nullptr;
#ifdef _WIN32
            f = _wfopen(P(g_fileLog).wstring().c_str(), L"ab");
#else
            f = fopen(g_fileLog.c_str(), "ab");
#endif
            if (f) { fprintf(f, "%s [%s] %s\n", e.stamp.c_str(), lvName(lv), msg.c_str()); fclose(f); }
        }
    }
    if (listener) listener(e);
}

#define C4D_LOGFN(name, lvl) \
    void Log::name(const char* fmt, ...) { va_list ap; va_start(ap, fmt); std::string s = vfmt(fmt, ap); va_end(ap); add(lvl, s); }
C4D_LOGFN(debug, LogLevel::Debug)
C4D_LOGFN(info, LogLevel::Info)
C4D_LOGFN(cmd, LogLevel::Cmd)
C4D_LOGFN(warn, LogLevel::Warn)

void Log::error(const char* fmt, ...) {
    va_list ap; va_start(ap, fmt); std::string s = vfmt(fmt, ap); va_end(ap);
    add(LogLevel::Error, s);
    writeErrorReport(s);
}

void Log::writeErrorReport(const std::string& msg) {
    std::string dir, ctx;
    std::vector<LogEntry> tail;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        dir = g_errorDir;
        size_t n = g_entries.size(), from = n > 40 ? n - 40 : 0;
        tail.assign(g_entries.begin() + from, g_entries.end());
    }
    if (dir.empty()) return;
    if (g_ctx) { try { ctx = g_ctx(); } catch (...) {} }
    int k = ++g_errCount;
    std::string path = dir + "/" + timeStamp(true) + strf("_%03d.txt", k);
    std::string body;
    body += "4D CASE error report\n";
    body += "version: " C4D_VERSION "\n";
    body += "time:    " + timeStamp() + "\n";
    body += "message: " + msg + "\n\n";
    body += "--- context ---\n" + ctx + "\n";
    body += "--- recent log ---\n";
    for (auto& e : tail) body += e.stamp + " [" + lvName(e.lv) + "] " + e.msg + "\n";
    body += "\n--- status ---\nopen\n";   // reviewer flips this to 'fixed <commit>' once handled
    std::error_code ec; fs::create_directories(P(dir), ec);
    writeFile(path, body);
}

std::vector<LogEntry> Log::snapshot(size_t from) {
    std::lock_guard<std::mutex> lk(g_mx);
    if (from >= g_entries.size()) return {};
    return std::vector<LogEntry>(g_entries.begin() + from, g_entries.end());
}
size_t Log::count() { std::lock_guard<std::mutex> lk(g_mx); return g_entries.size(); }
void Log::clear() { std::lock_guard<std::mutex> lk(g_mx); g_entries.clear(); }

void Log::setActivity(const std::string& text, float progress) {
    std::lock_guard<std::mutex> lk(g_mx);
    if (g_activity != text) g_activitySince = nowSec();
    g_activity = text; g_progress = progress;
}
void Log::clearActivity() { std::lock_guard<std::mutex> lk(g_mx); g_activity.clear(); g_progress = -1.f; }
std::string Log::activity(float* progress, double* since) {
    std::lock_guard<std::mutex> lk(g_mx);
    if (progress) *progress = g_progress;
    if (since) *since = g_activitySince;
    return g_activity;
}
void Log::setContextProvider(std::function<std::string()> fn) { g_ctx = std::move(fn); }
void Log::setErrorDir(const std::string& d) { std::lock_guard<std::mutex> lk(g_mx); g_errorDir = d; }
std::string Log::errorDir() { std::lock_guard<std::mutex> lk(g_mx); return g_errorDir; }
void Log::setFileLog(const std::string& p) { std::lock_guard<std::mutex> lk(g_mx); g_fileLog = p; }
void Log::setListener(std::function<void(const LogEntry&)> fn) { std::lock_guard<std::mutex> lk(g_mx); g_listener = std::move(fn); }

} // namespace c4d
