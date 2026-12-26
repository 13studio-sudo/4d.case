#include "Process.h"
#include "../app/Util.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mutex>
#include <vector>

Process::Process() {}
Process::~Process() {
    kill();
    wait(3000);
    if (thread_) { WaitForSingleObject(thread_, 2000); CloseHandle(thread_); }
    if (readPipe_) CloseHandle(readPipe_);
    if (proc_) CloseHandle(proc_);
    if (job_) CloseHandle(job_);
}

bool Process::start(const std::string& cmd, const std::string& dir, std::function<void(const std::string&)> onLine,
                    std::string& err, const EnvVars& envVars, bool lowPriority) {
    onLine_ = std::move(onLine);
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 1 << 16)) { err = "CreatePipe failed"; return false; }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);

    job_ = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
    li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &li, sizeof(li));

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = nul;
    si.hStdOutput = wr;
    si.hStdError = wr;
    PROCESS_INFORMATION pi{};
    std::wstring wcmd = util::widen(cmd);
    std::wstring wdir = util::widen(dir);

    // environment: inherit, optionally prepend to PATH
    std::vector<wchar_t> envBlock;
    if (!envVars.empty()) {
        wchar_t* env = GetEnvironmentStringsW();
        std::vector<std::wstring> entries;
        for (wchar_t* p = env; *p; p += wcslen(p) + 1) entries.push_back(p);
        FreeEnvironmentStringsW(env);
        for (const auto& kv : envVars) {
            std::wstring key = util::widen(kv.first) + L"=";
            std::wstring val = util::widen(kv.second);
            bool found = false;
            for (std::wstring& e : entries) {
                if (_wcsnicmp(e.c_str(), key.c_str(), key.size()) == 0) {
                    found = true;
                    if (kv.first == "PATH")
                        e = key + val + L";" + e.substr(key.size());
                    else
                        e = key + val;
                }
            }
            if (!found) entries.push_back(key + val);
        }
        for (const std::wstring& e : entries) {
            envBlock.insert(envBlock.end(), e.begin(), e.end());
            envBlock.push_back(0);
        }
        envBlock.push_back(0);
    }
    BOOL ok = CreateProcessW(nullptr, &wcmd[0], nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | (lowPriority ? BELOW_NORMAL_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS),
                             envBlock.empty() ? nullptr : envBlock.data(), wdir.empty() ? nullptr : wdir.c_str(), &si, &pi);
    CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) {
        DWORD e = GetLastError();
        CloseHandle(rd);
        err = util::fmt("Could not start (error %lu): %s", e, cmd.c_str());
        return false;
    }
    AssignProcessToJobObject(job_, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    proc_ = pi.hProcess;
    pid_ = pi.dwProcessId;
    readPipe_ = rd;
    thread_ = CreateThread(nullptr, 0, &Process::readerThread, this, 0, nullptr);
    return true;
}

unsigned long __stdcall Process::readerThread(void* self) {
    Process* p = (Process*)self;
    char buf[8192];
    std::string line;
    DWORD n;
    while (ReadFile(p->readPipe_, buf, sizeof buf, &n, nullptr) && n > 0) {
        for (DWORD i = 0; i < n; ++i) {
            char c = buf[i];
            if (c == '\n' || c == '\r') {
                if (!line.empty() && p->onLine_) p->onLine_(line);
                line.clear();
            } else if (line.size() < 8192) line += c;
        }
    }
    if (!line.empty() && p->onLine_) p->onLine_(line);
    return 0;
}

int Process::wait(int timeoutMs) {
    if (!proc_) return -1;
    DWORD r = WaitForSingleObject(proc_, timeoutMs < 0 ? INFINITE : (DWORD)timeoutMs);
    if (r != WAIT_OBJECT_0) return -1;
    if (thread_) WaitForSingleObject(thread_, 5000);
    DWORD code = 0;
    GetExitCodeProcess(proc_, &code);
    return (int)code;
}
bool Process::running() const {
    return proc_ && WaitForSingleObject(proc_, 0) == WAIT_TIMEOUT;
}
void Process::kill() {
    if (job_) TerminateJobObject(job_, 1);
    else if (proc_) TerminateProcess(proc_, 1);
}

int runCapture(const std::string& cmd, const std::string& dir, std::string& out, int timeoutMs) {
    Process p;
    std::mutex mx;
    std::string err;
    if (!p.start(cmd, dir, [&](const std::string& l) { std::lock_guard<std::mutex> g(mx); out += l; out += "\n"; }, err)) {
        out = err;
        return -1;
    }
    int code = p.wait(timeoutMs);
    if (code == -1 && p.running()) { p.kill(); p.wait(2000); }
    return code;
}

bool ToolJob::start(const std::string& cmd, const std::string& dir, const EnvVars& env) {
    if (thread_.joinable()) return false;
    running_ = true;
    ok_ = false;
    err_.clear();
    thread_ = std::thread([this, cmd, dir, env]() {
        std::string e, out;
        {
            std::lock_guard<std::mutex> g(mx_);
            proc_ = std::make_unique<Process>();
        }
        bool ok = proc_->start(cmd, dir, [&out](const std::string& l) { out += l + "\n"; if (out.size() > 65536) out.erase(0, out.size() - 32768); }, e, env)
                  && proc_->wait() == 0;
        ok_ = ok;
        if (!ok) err_ = e.empty() ? out.substr(out.size() > 600 ? out.size() - 600 : 0) : e;
        running_ = false;
    });
    return true;
}

bool ToolJob::collect(std::string& err) {
    if (!thread_.joinable()) return false;
    thread_.join();
    {
        std::lock_guard<std::mutex> g(mx_);
        proc_.reset();
    }
    err = err_;
    return ok_;
}

void ToolJob::kill() {
    std::lock_guard<std::mutex> g(mx_);
    if (proc_) proc_->kill();
}
