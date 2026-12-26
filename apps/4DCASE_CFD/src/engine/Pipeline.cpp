#include "Pipeline.h"
#include "Process.h"
#include "../case/CaseIO.h"
#include "../app/Util.h"
#include <cstring>

using util::fmt;
using util::join;

Pipeline::~Pipeline() {
    stop();
    if (thread_ && thread_->joinable()) thread_->join();
}

void Pipeline::plan(const CaseModel& m, const Engine& e, const std::string& caseDir) {
    std::lock_guard<std::mutex> g(mx_);
    model_ = m;
    engine_ = e;
    // parallel plan: cluster hosts and extra mpiexec arguments
    {
        std::string extra;
        std::vector<std::pair<std::string, int>> hs;
        for (std::string t : util::split(util::replaceAll(util::replaceAll(m.solver.hosts, "\r", " "), "\n", " "), ' ')) {
            t = util::trim(t);
            if (t.empty()) continue;
            size_t k = t.find(':');
            hs.push_back({t.substr(0, k), k == std::string::npos ? 1 : std::max(1, atoi(t.c_str() + k + 1))});
        }
        if (!hs.empty() && e.kind == Engine::Native) {
            extra = "-hosts " + std::to_string(hs.size());
            for (auto& h : hs) extra += " " + h.first + " " + std::to_string(h.second);
        } else if (!hs.empty()) {
            extra = "--host ";
            for (size_t i = 0; i < hs.size(); ++i) extra += (i ? "," : "") + hs[i].first + ":" + std::to_string(hs[i].second);
        }
        if (!m.solver.mpiArgs.empty()) extra += (extra.empty() ? "" : " ") + util::trim(m.solver.mpiArgs);
        engine_.mpiExtra = extra;
    }
    caseDir_ = caseDir;
    nProcs_ = (m.solver.nProcs > 1 && e.canParallel()) ? m.solver.nProcs : 1;
    steps_.clear();
    auto add = [&](const char* id, const char* title, const char* app, std::string args, bool par) {
        Step s; s.id = id; s.title = title; s.app = app; s.args = std::move(args); s.parallel = par && nProcs_ > 1;
        steps_.push_back(s);
    };
    if (m.mesh.featureLevel > 0 || (m.replica() && m.needFeatures)) add("features", "Feature edges", "surfaceFeatureExtract", "", false);
    add("blockMesh", "Wind tunnel block mesh", "blockMesh", "", false);
    if (nProcs_ > 1) add("decompose", "Split for parallel", "decomposePar", "-force", false);
    add("snappy", "Mesh around the vehicle (snappyHexMesh)", "snappyHexMesh", "-overwrite", true);
    add("restore0", "Initial and boundary conditions", "", "", false);
    add("checkMesh", "Mesh quality check", "checkMesh", "", true);
    add("meshView", "Mesh view (slice + surface)", "postProcess", "-dict system/meshSlices -time 0", true);
    steps_.back().optional = true;
    add("potential", "Potential flow start", "potentialFoam", m.replica() ? "-writephi" : "", true);
    add("simple", "Steady RANS (simpleFoam)", "simpleFoam", "", true);
    if (m.solver.runLes) {
        add("lesPrep", "Switch to LES", "", "", false);
        add("piso", "Transient LES (pisoFoam)", "pisoFoam", "", true);
    }
    // peer review: one serial OpenFOAM case (ParaView: case.foam, Tecplot 360: OpenFOAM loader), optional VTK files
    if (nProcs_ > 1 && m.post.reconstruct) {
        // snappyHexMesh ran in parallel: the full mesh exists only in processor*/ until it is put back together
        add("reconstructMesh", "Collect the mesh (reconstructParMesh)", "reconstructParMesh", "-constant", false);
        steps_.back().optional = true;
        add("reconstruct", "Collect results (reconstructPar)", "reconstructPar", "", false);
        steps_.back().optional = true;
    }
    if (m.post.exportVtk) {
        add("vtk", "Export VTK (foamToVTK)", "foamToVTK", "-legacy -latestTime", false);
        steps_.back().optional = true;
    }
}

double Pipeline::planEnd(const std::string& id) const {
    if (id == "simple") return model_.solver.steadyIters;
    if (id == "piso") return model_.solver.endTime;
    return 0;
}

bool Pipeline::start(int fromStep, std::string& err) {
    if (running_) { err = "A run is already going"; return false; }
    if (thread_ && thread_->joinable()) thread_->join();
    if (!engine_.ok()) { err = "OpenFOAM is not set up (Settings > General)"; return false; }
    if (!engine_.selectPstream(nProcs_ > 1, err)) return false;
    {
        std::lock_guard<std::mutex> g(mx_);
        for (size_t i = 0; i < steps_.size(); ++i) {
            steps_[i].state = (int)i < fromStep ? StepState::Skipped : StepState::Pending;
            steps_[i].error.clear();
        }
        res_ = Residuals();
        lines_.clear();
        total_ = 0;
    }
    running_ = true; finished_ = false; failed_ = false; stopReq_ = false;
    t0_ = util::secondsSinceStart(); t1_ = 0;
    std::string logDir = join(caseDir_, "logs");
    util::makeDirs(logDir);
    thread_ = std::make_unique<std::thread>(&Pipeline::worker, this, fromStep);
    return true;
}

void Pipeline::stop() {
    stopReq_ = true;
    std::lock_guard<std::mutex> g(mx_);
    if (proc_) proc_->kill();
}

void Pipeline::requestWriteNow() {
    std::string cd = join(caseDir_, "system\\controlDict");
    std::string t = util::readText(cd);
    size_t p = t.find("stopAt");
    if (p == std::string::npos) return;
    size_t e = t.find(';', p);
    t.replace(p, e - p, "stopAt          writeNow");
    util::writeText(cd, t);
}

double Pipeline::elapsed() const {
    if (t0_ == 0) return 0;
    return (t1_ > 0 ? t1_ : util::secondsSinceStart()) - t0_;
}

std::vector<Step> Pipeline::steps() const { std::lock_guard<std::mutex> g(mx_); return steps_; }
Residuals Pipeline::residuals() const { std::lock_guard<std::mutex> g(mx_); return res_; }
std::vector<std::string> Pipeline::tail(size_t n) const {
    std::lock_guard<std::mutex> g(mx_);
    size_t b = lines_.size() > n ? lines_.size() - n : 0;
    return std::vector<std::string>(lines_.begin() + b, lines_.end());
}

void Pipeline::worker(int fromStep) {
    for (int i = fromStep; i < (int)steps_.size(); ++i) {
        if (stopReq_) break;
        current_ = i;
        Step s;
        {
            std::lock_guard<std::mutex> g(mx_);
            steps_[i].state = StepState::Running;
            steps_[i].tStart = util::secondsSinceStart();
            steps_[i].logFile = join(join(caseDir_, "logs"), fmt("%02d_%s.log", i + 1, steps_[i].id.c_str()));
            s = steps_[i];
            if (s.id == "piso" || s.id == "simple") res_ = Residuals();  // fresh plots per solver
        }
        log_ = _wfopen(util::widen(s.logFile).c_str(), L"wb");
        bool ok = s.app.empty() ? runInternal(s) : runFoam(s);
        if (log_) { fclose(log_); log_ = nullptr; }
        {
            std::lock_guard<std::mutex> g(mx_);
            steps_[i].tEnd = util::secondsSinceStart();
            steps_[i].state = ok ? StepState::Done : StepState::Failed;
            steps_[i].error = s.error;
        }
        if (!ok && s.optional && !stopReq_) {
            std::lock_guard<std::mutex> g(mx_);
            steps_[i].state = StepState::Skipped;
            lines_.push_back("(optional step " + s.id + " did not work; the run goes on)");
            ++total_;
            continue;
        }
        if (!ok) { failed_ = !stopReq_ || true; break; }
    }
    current_ = -1;
    t1_ = util::secondsSinceStart();
    finished_ = !failed_ && !stopReq_;
    running_ = false;
}

void Pipeline::onLine(const std::string& line) {
    if (log_) { fwrite(line.data(), 1, line.size(), log_); fputc('\n', log_); }
    std::lock_guard<std::mutex> g(mx_);
    lines_.push_back(line);
    ++total_;
    if (lines_.size() > 20000) lines_.erase(lines_.begin(), lines_.begin() + 5000);
    // ---- parse solver output
    const char* l = line.c_str();
    if (strncmp(l, "Time = ", 7) == 0) {
        double t = atof(l + 7);
        res_.simTime = t;
        res_.time.push_back((float)t);
        for (auto& kv : res_.series) kv.second.resize(res_.time.size() - 1, kv.second.empty() ? 1.f : kv.second.back());
        return;
    }
    const char* sf = strstr(l, "Solving for ");
    if (sf) {
        const char* ir = strstr(sf, "Initial residual = ");
        const char* comma = strchr(sf + 12, ',');
        if (ir && comma && !res_.time.empty()) {
            std::string field(sf + 12, comma);
            float r = (float)atof(ir + 19);
            auto& v = res_.series[field];
            // first solve of this field in this time step only (PISO correctors repeat p)
            if (v.size() < res_.time.size()) { v.resize(res_.time.size() - 1, r); v.push_back(r); }
        }
        return;
    }
    if (strncmp(l, "Courant Number mean: ", 21) == 0) {
        const char* mx = strstr(l, "max: ");
        res_.courantMean = (float)atof(l + 21);
        if (mx) res_.courantMax = (float)atof(mx + 5);
        // a diverged LES can go on for hours with meaningless fields: stop it after three such time steps
        blowUp_ = (!(res_.courantMax < 1000.f) || !(res_.courantMean < 1000.f)) ? blowUp_ + 1 : 0;
        if (blowUp_ >= 3 && !diverged_) { diverged_ = true; if (proc_) proc_->kill(); }
        return;
    }
    if (strncmp(l, "ExecutionTime = ", 16) == 0) res_.execTime = atof(l + 16);
}

bool Pipeline::runFoam(Step& s) {
    int n = s.parallel ? nProcs_ : 1;
    std::string cmd = engine_.command(s.app, s.args, caseDir_, n);
    onLine("$ " + cmd);
    std::string err;
    diverged_ = false; blowUp_ = 0;
    auto p = std::make_unique<Process>();
    if (!p->start(cmd, caseDir_, [this](const std::string& l) { onLine(l); }, err, engine_.env(), !model_.solver.normalPriority)) {
        s.error = err;
        onLine(err);
        return false;
    }
    {
        std::lock_guard<std::mutex> g(mx_);
        proc_ = std::move(p);
    }
    int code = proc_->wait();
    {
        std::lock_guard<std::mutex> g(mx_);
        proc_.reset();
    }
    if (stopReq_) { s.error = "Stopped"; return false; }
    if (diverged_) {
        s.error = fmt("The LES diverged (Courant number above 1000) and was stopped. Make the time step smaller: %g s or less, then start the LES from the RANS result again.",
                      model_.solver.dt / 5);
        return false;
    }
    if (code != 0) {
        // find the FOAM FATAL message for a readable error
        std::lock_guard<std::mutex> g(mx_);
        for (size_t i = 0; i < lines_.size(); ++i)
            if (lines_[i].find("FOAM FATAL") != std::string::npos || lines_[i].find("FOAM parallel run exiting") != std::string::npos) {
                s.error = lines_[i];
                for (size_t k = i + 1; k < std::min(lines_.size(), i + 6); ++k) s.error += " " + util::trim(lines_[k]);
                break;
            }
        if (s.error.empty()) s.error = fmt("%s stopped with exit code %d", s.app.c_str(), code);
        return false;
    }
    // snappyHexMesh can "succeed" with an empty mesh when locationInMesh is wrong
    if (s.id == "snappy") {
        std::lock_guard<std::mutex> g(mx_);
        for (const std::string& l : lines_)
            if (l.find("Found point") != std::string::npos && l.find("not in mesh") != std::string::npos) { s.error = l; return false; }
    }
    return true;
}

bool Pipeline::runInternal(Step& s) {
    std::string err;
    if (s.id == "restore0") {
        std::string src = join(caseDir_, "0.orig");
        std::vector<std::string> targets;
        for (const std::string& d : util::listDir(caseDir_, true, false))
            if (util::startsWith(d, "processor")) targets.push_back(join(join(caseDir_, d), "0"));
        if (nProcs_ <= 1 || targets.empty()) targets = {join(caseDir_, "0")};
        for (const std::string& t : targets) {
            util::removeTree(t);
            if (!util::copyTree(src, t)) { s.error = "Cannot copy 0.orig to " + t; onLine(s.error); return false; }
            onLine("Copied initial conditions to " + t);
        }
        // snappy writes level fields into the mesh time directory with -overwrite; harmless, but keep 0 clean
        return true;
    }
    if (s.id == "lesPrep") {
        if (!writeLesStage(model_, caseDir_, err)) { s.error = err; onLine(err); return false; }
        onLine("LES control files in place; the converged RANS fields are the LES start (t = 0), the earlier RANS times are in RANS/" +
               std::string(model_.solver.les == LesModel::SpalartAllmarasDDES && !model_.replica() ? ", nuTilda = RANS nut." : "."));
        return true;
    }
    s.error = "Unknown step " + s.id;
    return false;
}

bool Pipeline::linesSince(size_t& cursor, std::vector<std::string>& out) const {
    std::lock_guard<std::mutex> g(mx_);
    size_t first = total_ - lines_.size();   // running index of lines_[0]
    bool complete = true;
    if (cursor > total_) cursor = 0;          // a new run started
    if (cursor < first) { complete = false; cursor = first; }
    for (size_t i = cursor - first; i < lines_.size(); ++i) out.push_back(lines_[i]);
    cursor = total_;
    return complete;
}