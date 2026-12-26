// 4D CASE — log + live activity status. Thread-safe. Errors are also written
// as individual report files to temp/error so they can be reviewed and fixed.
#pragma once
#include <string>
#include <vector>
#include <mutex>
#include <functional>

namespace c4d {

enum class LogLevel { Debug = 0, Info, Cmd, Warn, Error };

struct LogEntry {
    double t;            // seconds since start
    std::string stamp;   // wall clock
    LogLevel lv;
    std::string msg;
};

class Log {
public:
    static void debug(const char* fmt, ...);
    static void info(const char* fmt, ...);
    static void cmd(const char* fmt, ...);
    static void warn(const char* fmt, ...);
    // error(): logs + writes temp/error/<stamp>_<n>.txt with context
    static void error(const char* fmt, ...);
    static void add(LogLevel lv, const std::string& msg);

    // copy of entries since index `from` (for incremental UI refresh)
    static std::vector<LogEntry> snapshot(size_t from = 0);
    static size_t count();
    static void clear();

    // "what is happening now" — shown at the top of the status panel
    static void setActivity(const std::string& text, float progress = -1.f);
    static void clearActivity();
    static std::string activity(float* progress = nullptr, double* since = nullptr);

    // extra context lines attached to error reports (current tool, doc, ...)
    static void setContextProvider(std::function<std::string()> fn);
    static void setErrorDir(const std::string& dir);
    static std::string errorDir();
    static void setFileLog(const std::string& path);   // mirrors log to a text file

    // event hook (recorder writes events next to the video)
    static void setListener(std::function<void(const LogEntry&)> fn);

private:
    static void writeErrorReport(const std::string& msg);
};

// RAII activity marker: Activity a("Meshing body 3");
struct Activity {
    explicit Activity(const std::string& s, float p = -1.f) { Log::setActivity(s, p); }
    ~Activity() { Log::clearActivity(); }
};

} // namespace c4d
