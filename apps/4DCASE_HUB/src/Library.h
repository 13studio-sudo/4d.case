// 4D CASE HUB - CASE LIBRARY: every OpenFOAM / 4D CASE CFD case on the computer, found by itself and remembered.
// The list of the last time is shown at once (cases_cache.json). A background thread then walks the usual places (%PUBLIC%, the user folder, the program folders and
// their runs\ on every fixed drive, folders the user adds) for folders with system\controlDict, and reads a summary and the size
// of each case that changed (solver, time steps, processors, cells, logs, postProcessing) and keeps the list in
// cases.json in the settings folder, so a case stays listed (marked missing) even when its folder moves.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

struct CaseInfo {
    std::string path, name, kind, app, location;
    bool exists = true, hasResults = false, ended = false, failed = false;
    double endTime = -1;
    std::string latestTime;
    int nTimes = 0, nProcs = 0, nLogs = 0;
    long long cells = -1;
    std::vector<std::string> post;   // postProcessing functions
    std::string lastLog;
    uint64_t bytes = 0;              // disk space used by the case folder (0 until measured)
    long long files = -1;
    int64_t modified = 0, firstSeen = 0;
    std::string stamp;               // fingerprint of the folders a run writes to
    bool sized = false;              // bytes and files belong to this stamp
};

struct LibrarySnapshot {
    std::vector<CaseInfo> cases;     // newest first
    std::vector<std::string> roots;  // folders searched
    bool scanning = false;
    int64_t scannedAt = 0;
    double scanSeconds = 0, walkSeconds = 0, readSeconds = 0, sizeSeconds = 0;
    int measured = 0;                // cases whose size was measured in this scan
};

// what the scan is doing (read by the UI every frame)
struct LoadProgress {
    enum Phase { Starting, Checking, Searching, Reading, Measuring, Done };
    int phase = Starting;
    int done = 0, total = 0;         // cases read in this phase (total 0: not known yet)
    int found = 0;                   // cases known so far
    std::string current;             // folder or case being read
};

std::string hubDataDir();            // settings folder; C4D_HUB_USER_DIR overrides it (tests, second copy)

class Library {
public:
    ~Library();
    void start();
    void stop();
    void rescan();
    void remember(const std::string& caseDir);    // a running / queued case (from the monitor)
    void addRoot(const std::string& folder);      // user folder, searched from now on
    void forget(const std::string& caseDir);
    std::shared_ptr<const LibrarySnapshot> snapshot();
    LoadProgress loadProgress();
    enum Mode { Full, Added, Quick };
    void scanOnce(Mode mode = Full);               // synchronous (tests); see Library.cpp

private:
    void loop();
    void open();
    void save(const LibrarySnapshot& s);
    std::vector<std::string> findCases(const std::vector<std::string>& roots, int known);
    bool measure(CaseInfo& c);
    std::vector<std::string> defaultRoots();
    std::mutex m_;
    std::condition_variable cv_;
    std::thread th_;
    std::atomic<bool> stop_{false}, kick_{false}, fresh_{false};
    std::shared_ptr<const LibrarySnapshot> snap_;
    std::vector<std::pair<std::string, int64_t>> known_;   // path, first seen
    std::vector<std::string> userRoots_, forgotten_, pending_;
    std::set<std::string> asked_, listed_;
    LoadProgress load_;
    void progress(int phase, int done, int total, int found, const std::string& current);
    bool loaded_ = false;
};

CaseInfo summarizeCase(const std::string& dir, const CaseInfo* prev = nullptr);
