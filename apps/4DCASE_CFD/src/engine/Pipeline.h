// 4D CASE CFD - the run: mesh -> RANS -> (LES), each step an OpenFOAM program, monitored live
#pragma once
#include "Engine.h"
#include "../case/CaseModel.h"
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

enum class StepState { Pending, Running, Done, Failed, Skipped };

struct Step {
    std::string id;       // blockMesh, snappyHexMesh, simpleFoam ...
    std::string title;    // shown in the RUN panel
    std::string app;      // OpenFOAM program ("" = internal step)
    std::string args;
    bool parallel = false;
    bool optional = false;   // a failure is logged and the run goes on
    StepState state = StepState::Pending;
    double tStart = 0, tEnd = 0;
    std::string logFile;
    std::string error;
};

struct Residuals {
    std::map<std::string, std::vector<float>> series;   // field -> initial residual per iteration / time step
    std::vector<float> time;                             // iteration number or physical time
    float courantMax = 0, courantMean = 0;
    double simTime = 0;                                  // latest Time =
    double execTime = 0;                                 // latest ExecutionTime
};

class Pipeline {
public:
    ~Pipeline();
    // Build the list of steps for a case. fromStep lets the user resume (e.g. skip meshing).
    void plan(const CaseModel& m, const Engine& e, const std::string& caseDir);
    bool start(int fromStep, std::string& err);
    void stop();                 // kill the running program
    void requestWriteNow();      // ask the solver to write and stop (graceful)
    bool running() const { return running_; }
    bool finished() const { return finished_; }
    bool failed() const { return failed_; }

    std::vector<Step> steps() const;
    Residuals residuals() const;
    std::vector<std::string> tail(size_t n) const;   // last lines of output
    // lines added since `cursor` (a running count of all lines); updates cursor. Returns false if some were dropped.
    bool linesSince(size_t& cursor, std::vector<std::string>& out) const;
    size_t totalLines() const { std::lock_guard<std::mutex> g(mx_); return total_; }
    int currentStep() const { return current_; }
    std::string caseDir() const { return caseDir_; }
    int nProcs() const { return nProcs_; }
    double elapsed() const;
    // Total solver iterations / end time planned (for progress)
    double planEnd(const std::string& stepId) const;

private:
    void worker(int fromStep);
    bool runFoam(Step& s);
    bool runInternal(Step& s);
    void onLine(const std::string& line);

    CaseModel model_;
    Engine engine_;
    std::string caseDir_;
    int nProcs_ = 1;
    mutable std::mutex mx_;
    std::vector<Step> steps_;
    Residuals res_;
    std::vector<std::string> lines_;
    size_t total_ = 0;      // lines ever received (lines_ keeps the newest)
    std::unique_ptr<std::thread> thread_;
    std::unique_ptr<class Process> proc_;
    std::atomic<bool> running_{false}, finished_{false}, failed_{false}, stopReq_{false}, diverged_{false};
    int blowUp_ = 0;        // LES time steps in a row with a runaway Courant number
    std::atomic<int> current_{-1};
    double t0_ = 0, t1_ = 0;
    FILE* log_ = nullptr;
};
