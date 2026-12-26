// 4D CASE CFD - child process with captured output (Win32), killed with its whole tree on Stop
#pragma once
#include <functional>
#include <string>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

using EnvVars = std::vector<std::pair<std::string, std::string>>;  // "PATH" is prepended, others replace

class Process {
public:
    Process();
    ~Process();
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;

    // commandLine is passed to CreateProcessW as-is. onLine is called from the reader thread for each output line.
    bool start(const std::string& commandLine, const std::string& workDir, std::function<void(const std::string&)> onLine,
               std::string& err, const EnvVars& env = {}, bool lowPriority = true);
    // Wait for exit. Returns exit code, or -1 on error / still running after timeoutMs (when timeoutMs >= 0).
    int wait(int timeoutMs = -1);
    bool running() const;
    void kill();   // terminate the job (process tree)
    unsigned long pid() const { return pid_; }

private:
    void* proc_ = nullptr;
    void* job_ = nullptr;
    void* readPipe_ = nullptr;
    void* thread_ = nullptr;
    unsigned long pid_ = 0;
    std::function<void(const std::string&)> onLine_;
    static unsigned long __stdcall readerThread(void* self);
};

// Run a command and collect all output (for short probes). Returns exit code (-1 if it could not start).
int runCapture(const std::string& commandLine, const std::string& workDir, std::string& output, int timeoutMs = 20000);

// One OpenFOAM utility in the background (postProcess for moved planes / streamlines).
// Poll done() from the UI thread, then collect(); kill() and the destructor stop the process tree.
class ToolJob {
public:
    ~ToolJob() { kill(); if (thread_.joinable()) thread_.join(); }
    bool start(const std::string& cmd, const std::string& dir, const EnvVars& env);
    bool busy() const { return thread_.joinable(); }          // started and not collected yet
    bool done() const { return thread_.joinable() && !running_; }
    bool collect(std::string& err);                          // join; true if the tool exited with 0
    void kill();
private:
    std::thread thread_;
    std::atomic<bool> running_{false}, ok_{false};
    std::mutex mx_;
    std::unique_ptr<Process> proc_;
    std::string err_;
};
