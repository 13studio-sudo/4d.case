// 4D CASE HUB - what runs on the computer: live OpenFOAM processes, their logs, and the planned run queue.
// Everything is read-only: the monitor never starts, stops or changes a run. A background thread at the lowest
// priority collects a Snapshot every few seconds; the UI only reads the latest snapshot.
#pragma once
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

enum class JobState { Running, Queued, Done, Failed, NotRunning, Cancelled };
const char* stateName(JobState s);

// an OpenFOAM log, parsed incrementally (only the new bytes are read on each refresh)
struct LogInfo {
    std::string path;
    uint64_t offset = 0;
    bool utf16 = false, bomChecked = false;
    std::string partial;
    std::string exec;
    int nProcs = 0;
    double firstTime = -1, secondTime = -1, time = -1, prevTime = -1, clock = -1;
    double courantMax = -1, courantMean = -1;
    bool ended = false, fatal = false;
    std::string fatalMsg;
    std::vector<std::pair<float, float>> hist;            // (clock s since log start, simulation time)
    std::vector<std::pair<std::string, double>> resid;   // initial residual per field, latest step
    std::vector<std::pair<std::string, double>> curResid;
    std::vector<std::string> tail;                        // latest lines
    int64_t mtime = 0;
};

// one stage of a run (like the 4D CASE CFD RUN PROCESS strip): block mesh, decompose, snappyHexMesh, ... solver
enum class StageState { Pending, Running, Done, Failed };
struct Stage {
    std::string id, title, log;
    StageState state = StageState::Pending;
    int64_t t0 = 0, t1 = 0;    // unix s (log created / last written)
};

// a process tree that "Stop" ends: the 4D CASE CFD command-line pipeline, an mpiexec job, or a single tool
struct StopRoot { uint32_t pid = 0; uint64_t created = 0; std::string name; };

struct Job {
    std::string key;           // lower-case case folder (or queue id)
    std::string id;            // queue id ("" = found on the PC, not in the queue)
    std::string name, caseDir, solver, step, source, plan, note, logPath, exec;
    JobState state = JobState::Queued;
    bool live = false, inQueue = false, iterBased = false, stepOnlyEta = false;
    int cores = 0;
    double cpu = 0;            // in cores (8.0 = eight cores busy)
    uint64_t memBytes = 0;
    double t0 = -1, t = -1, tEnd = -1;
    double rate = 0;           // simulation units per wall second (recent)
    double secPerStep = 0;
    double elapsed = -1;       // s since the run started
    double eta = -1;           // s left (-1 unknown)
    double courantMax = -1, courantMean = -1;
    int order = 1 << 30;
    double estHours = -1;
    std::string submitted, started, finished;
    int64_t startedUnix = 0;
    double planStart = -1, planEnd = -1;   // unix s, for the planned timeline
    std::vector<std::pair<float, float>> hist;
    std::vector<std::string> tail;
    std::vector<std::pair<std::string, double>> resid;
    std::vector<uint32_t> pids;
    std::vector<StopRoot> stopRoots;
    std::vector<Stage> stages;
    std::string queueFile, runOutput;   // queue JSON file; the queue entry's own "log" (pipeline output)
    bool solverRunning = false;         // a *Foam solver is running: "save and stop" is possible
    std::string fatalMsg;
    bool rested = false;                // over, and its logs are read: taken over from round to round
    double progress() const { return (t >= 0 && tEnd > t0 && t0 >= 0) ? std::max(0.0, std::min(1.0, (t - t0) / (tEnd - t0))) : -1; }
};

struct Snapshot {
    std::vector<Job> jobs;
    double cpuPct = 0;         // whole PC
    double ramFreeGB = 0, ramTotalGB = 0;
    int logicalCores = 0, physicalCores = 0;
    int foamProcesses = 0;
    std::string host, queueDir;
    int64_t at = 0;
    double collectMs = 0;
};

class Collector {
public:
    Collector();
    ~Collector();
    void start(double periodSeconds = 3.0);
    void stop();
    void refreshNow();
    void collectOnce(bool all = true);   // synchronous; all: read every old log now, not a few per round
    std::shared_ptr<const Snapshot> snapshot();
    static std::string queueDir();      // where a planned task is written: the public folder, or the work folder with MCP
    static std::string publicQueue();
    bool reading() const { return backlog_; }   // old logs are still being read

private:
    void loop();
    struct ProcCache { uint64_t created = 0; std::string cwd, cmd; uint64_t cpu100ns = 0; double wall = 0; };
    std::map<uint32_t, ProcCache> procs_;
    std::map<std::string, std::unique_ptr<LogInfo>> logs_;
    struct CtlCache { int64_t mtime = -1; double endTime = -1; };
    std::map<std::string, CtlCache> ctl_;
    uint64_t sysIdle_ = 0, sysTotal_ = 0;
    std::map<std::string, int> missing_;    // queue entries "running" but not seen live: consecutive misses
    std::shared_ptr<const Snapshot> snap_;
    std::mutex m_;
    std::condition_variable cv_;
    std::thread th_;
    std::atomic<bool> stop_{false}, kick_{false}, forget_{false};
    struct Rest { int64_t fileTime = 0, until = 0; Job job; };
    std::map<std::string, Rest> resting_;   // queue file -> a run that is over
    std::atomic<bool> backlog_{false};                  // old logs are still to be read: the next round follows at once
    double period_ = 3.0;
    void readLog(Job& j);
    void readStages(Job& j);
    LogInfo* parseLog(const std::string& path);
    double endTime(const std::string& caseDir);
    std::vector<Stage> stagesOf(const std::string& caseDir, bool live, const std::string& liveExe, bool open);
};

// Stop a run (only on the user's click, after a confirmation): ends the job's process trees.
// writeNow: instead ask the solver to write its fields and stop (system/controlDict stopAt writeNow).
bool stopJob(const Job& j, bool writeNow, std::string& message);

std::string fmtClock(int64_t unixTime);   // "Mon 30 Nov 15:09"
int64_t parseLocalTime(const std::string& s);
