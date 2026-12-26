// 4D CASE HUB - Stop a run, only when the user clicks Stop and confirms.
// Force stop ends the run's process trees (the 4D CASE CFD command-line pipeline, or the mpiexec job, with every
// solver rank); a launching script or the 4D CASE CFD app itself is never ended: it sees the step fail and carries on.
// "Save and stop" asks the solver to write its fields and exit (system/controlDict: stopAt writeNow).
#include "Collector.h"
#include "app/Util.h"
#include <nlohmann/json.hpp>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <tlhelp32.h>
#include <ctime>
#include <map>
#include <set>

using util::fmt;

static uint64_t createdOf(uint32_t pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return 0;
    FILETIME c, e, k, u;
    uint64_t r = 0;
    if (GetProcessTimes(h, &c, &e, &k, &u)) r = ((uint64_t)c.dwHighDateTime << 32) | c.dwLowDateTime;
    CloseHandle(h);
    return r;
}

static void markQueue(const Job& j, const char* state, const std::string& note) {
    if (j.queueFile.empty()) return;
    std::string text = util::readText(j.queueFile);
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF) text = text.substr(3);
    nlohmann::json q = nlohmann::json::parse(text, nullptr, false);
    if (q.is_discarded() || !q.is_object()) return;
    time_t t = time(nullptr);
    tm lt{};
    localtime_s(&lt, &t);
    char b[32];
    strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", &lt);
    q["state"] = state;
    q["finished"] = b;
    std::string old = q.contains("note") && q["note"].is_string() ? q["note"].get<std::string>() : "";
    q["note"] = old.empty() ? note : old + "; " + note;
    std::string tmp = j.queueFile + ".tmp";
    if (util::writeText(tmp, q.dump(4))) MoveFileExW(util::widen(tmp).c_str(), util::widen(j.queueFile).c_str(), MOVEFILE_REPLACE_EXISTING);
}

bool stopJob(const Job& j, bool writeNow, std::string& msg) {
    if (writeNow) {
        std::string cd = util::join(util::join(j.caseDir, "system"), "controlDict");
        std::string t = util::readText(cd);
        size_t p = t.find("\nstopAt");
        if (p == std::string::npos) { msg = "No stopAt entry in " + cd; return false; }
        ++p;
        size_t e = t.find(';', p);
        if (e == std::string::npos) { msg = "Cannot read " + cd; return false; }
        t.replace(p, e - p, "stopAt          writeNow");
        if (!util::writeText(cd, t)) { msg = "Cannot write " + cd; return false; }
        msg = "The solver writes the current fields at the end of this time step and stops (" + cd + ").";
        return true;
    }
    // process table: pid -> parent, created
    struct P { uint32_t ppid; std::string name; uint64_t created = 0; };
    std::map<uint32_t, P> ps;
    HANDLE th = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (th == INVALID_HANDLE_VALUE) { msg = "Cannot list processes"; return false; }
    PROCESSENTRY32W pe{sizeof(pe)};
    for (BOOL ok = Process32FirstW(th, &pe); ok; ok = Process32NextW(th, &pe)) ps[pe.th32ProcessID] = {pe.th32ParentProcessID, util::lower(util::narrow(pe.szExeFile))};
    CloseHandle(th);
    std::vector<uint32_t> order;   // roots first, then their trees
    std::set<uint32_t> in;
    auto addTree = [&](uint32_t root) {
        std::vector<uint32_t> q{root};
        for (size_t i = 0; i < q.size(); ++i) {
            uint32_t cur = q[i];
            if (!in.insert(cur).second) continue;
            order.push_back(cur);
            uint64_t pc = ps[cur].created ? ps[cur].created : (ps[cur].created = createdOf(cur));
            for (auto& [pid, p] : ps) {
                if (p.ppid != cur || pid == cur || in.count(pid)) continue;
                p.created = p.created ? p.created : createdOf(pid);
                if (p.created >= pc) q.push_back(pid);   // a real child, not a reused parent id
            }
        }
    };
    for (auto& r : j.stopRoots) {
        auto it = ps.find(r.pid);
        if (it == ps.end() || createdOf(r.pid) != r.created) continue;   // gone, or the id now belongs to another process
        if (it->second.name == "4dcase_cfd.exe" || it->second.name == "powershell.exe" || it->second.name == "explorer.exe") continue;
        addTree(r.pid);
    }
    for (uint32_t pid : j.pids)   // the solver ranks themselves, in case a root was missed
        if (ps.count(pid) && !in.count(pid)) addTree(pid);
    if (order.empty()) { msg = "Nothing to stop: the run's processes have already ended."; return false; }
    int killed = 0;
    std::string names;
    std::map<std::string, int> count;
    for (uint32_t pid : order) {
        HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
        if (!h) continue;
        if (TerminateProcess(h, 1)) { ++killed; ++count[ps[pid].name]; }
        CloseHandle(h);
    }
    for (auto& c : count) names += (names.empty() ? "" : ", ") + fmt("%s x%d", c.first.c_str(), c.second);
    msg = fmt("Stopped %d process(es): %s.", killed, names.c_str());
    if (killed > 0 && j.inQueue) markQueue(j, "cancelled", "stopped from 4D CASE HUB");
    return killed > 0;
}
