// 4D CASE CFD - headless self test: import the benchmark sample, write a coarse case, run OpenFOAM, read results.
// Usage: cfd_selftest [--sample DIR] [--out DIR] [--levels MIN MAX] [--box L] [--iters N] [--procs N] [--les T] [--no-run]
#include "case/CaseIO.h"
#include "engine/Pipeline.h"
#include "post/Results.h"
#include "app/Util.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL: " __VA_ARGS__); printf("\n"); } else { printf("ok:   " __VA_ARGS__); printf("\n"); } } while (0)

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    std::string sample = util::join(util::parent(util::exeDir()), "samples\\LES_RL9-10_v100ms");
    // a source checkout: the exe is in build\, the samples one folder up
    if (!util::dirExists(sample)) sample = util::join(util::parent(util::parent(util::exeDir())), "samples\\LES_RL9-10_v100ms");
    std::string out = util::join(util::publicDir(), "4DCASE_CFD_selftest");
    int lmin = 5, lmax = 6, box = 3, iters = 30, procs = 1;
    double les = 0;
    bool run = true;
    int nearLevel = 0;
    int bench = 0;
    double uOverride = 0;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--sample" && i + 1 < argc) sample = argv[++i];
        else if (a == "--out" && i + 1 < argc) out = argv[++i];
        else if (a == "--levels" && i + 2 < argc) { lmin = atoi(argv[++i]); lmax = atoi(argv[++i]); }
        else if (a == "--box" && i + 1 < argc) box = atoi(argv[++i]);
        else if (a == "--iters" && i + 1 < argc) iters = atoi(argv[++i]);
        else if (a == "--procs" && i + 1 < argc) procs = atoi(argv[++i]);
        else if (a == "--les" && i + 1 < argc) les = atof(argv[++i]);
        else if (a == "--no-run") run = false;
        else if (a == "--near" && i + 1 < argc) nearLevel = atoi(argv[++i]);
        else if (a == "--bench" && i + 1 < argc) bench = atoi(argv[++i]);
        else if (a == "--u" && i + 1 < argc) uOverride = atof(argv[++i]);
        else if (a == "--vtk" && i + 1 < argc) {
            Surface s; std::string e2;
            bool r2 = readVtkLegacy(argv[++i], s, e2);
            printf("vtk %s: %s pts=%zu tris=%zu fields=%zu %s\n", argv[i], r2 ? "ok" : "FAIL", s.pts.size(), s.tris.size(), s.fields.size(), e2.c_str());
            for (auto& kv : s.fields) printf("  %s ncomp=%d n=%zu\n", kv.first.c_str(), kv.second.ncomp, kv.second.data.size());
            return r2 ? 0 : 1;
        }
    }
    auto t0 = std::chrono::steady_clock::now();
    auto secs = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };

    // ---- benchmark replica: write (and optionally run) one of the three benchmark cases unchanged
    if (bench > 0) {
        std::string dir = util::join(util::parent(sample), benchFolder((BenchId)bench));
        CaseModel bm; ImportReport br; std::string e;
        bool okb = importFoamCase(dir, bm, br, e);
        CHECK(okb, "import benchmark %d (%s) %s", bench, dir.c_str(), e.c_str());
        if (!okb) return 1;
        bm.tier = Tier::Original; bm.bench.setFor((BenchId)bench); bm.solver.nProcs = procs;
        if (uOverride > 0) bm.flow.U = uOverride;
        if (iters > 0) bm.solver.steadyIters = iters;
        if (les > 0) { bm.solver.endTime = les; bm.solver.writeEvery = 1000000; bm.solver.avgStart = les / 2; }
        else bm.solver.runLes = false;
        printf("      Aref=%.3f U=%.1f ras=%s les=%d needFeatures=%d iters=%d\n", bm.ref.Aref, bm.flow.U, rasName(bm.solver.ras), (int)bm.solver.runLes, (int)bm.needFeatures, bm.solver.steadyIters);
        util::removeTree(out);
        WriteOptions wo; wo.nProcs = procs;
        okb = writeFoamCase(bm, out, wo, e);
        CHECK(okb, "write replica %s %s", out.c_str(), e.c_str());
        if (!okb || !run) return fails ? 1 : 0;
        Engine eg; eg.detect();
        Pipeline pp; pp.plan(bm, eg, out);
        okb = pp.start(0, e);
        CHECK(okb, "start %s", e.c_str());
        while (pp.running()) std::this_thread::sleep_for(std::chrono::milliseconds(500));
        for (auto& s : pp.steps()) printf("      step %-10s %-7s %7.0fs %s\n", s.id.c_str(), s.state == StepState::Done ? "done" : s.state == StepState::Skipped ? "skipped" : s.state == StepState::Failed ? "FAILED" : "-", s.tEnd - s.tStart, s.error.c_str());
        CaseResults cr; cr.caseDir = out; cr.refresh(false);
        CoeffSummary s = summarize(cr, bm.flow.rho, bm.flow.U, bm.ref.Aref, bm.solver.avgStart);
        printf("      Cd=%.4f Cl=%.4f Cm=%.4f (%s)  reference Cd=%.4f Cl=%.4f\n", s.Cd, s.Cl, s.Cm, s.les ? "LES mean" : "RANS mean", bm.bench.Cd, bm.bench.Cl);
        CHECK(pp.finished(), "benchmark run finished");
        return fails ? 1 : 0;
    }
    // ---- 1. import
    CaseModel m;
    ImportReport rep;
    std::string err;
    bool ok = importFoamCase(sample, m, rep, err);
    CHECK(ok, "import sample case (%s) %s", sample.c_str(), err.c_str());
    if (!ok) return 1;
    printf("      parts=%zu boxes=%zu U=%.1f Aref=%.3f domain=(%.0f %.0f %.0f)-(%.0f %.0f %.0f) n=%dx%dx%d [%.2fs]\n", m.parts.size(), m.boxes.size(),
           m.flow.U, m.ref.Aref, m.domain.lo.x, m.domain.lo.y, m.domain.lo.z, m.domain.hi.x, m.domain.hi.y, m.domain.hi.z,
           m.domain.nx, m.domain.ny, m.domain.nz, secs());
    for (auto& n : rep.notes) printf("      note: %s\n", n.c_str());
    CHECK(m.parts.size() == 1 && m.parts[0].mesh->triCount() > 400000, "motorbike geometry loaded (%zu triangles, %zu regions)",
          m.parts.empty() ? 0 : m.parts[0].mesh->triCount(), m.parts.empty() ? 0 : m.parts[0].mesh->regions.size());
    CHECK(m.domain.ground == GroundBC::Moving && m.domain.top == SideBC::Symmetry, "boundary types read from 0/U");
    CHECK(std::fabs(m.flow.U - 100) < 1e-6, "inlet 100 m/s");

    std::vector<const TriMesh*> ms{m.parts[0].mesh.get()};
    std::vector<M4> xs{m.parts[0].transform()};
    double A = projectedArea(ms, xs, V3(1, 0, 0), 0.002);
    CHECK(A > 0.4 && A < 0.65, "frontal area %.4f m^2 (paper 0.52)", A);

    // ---- 2. round trip json
    std::string js = m.toJson();
    CaseModel m2;
    CHECK(m2.fromJson(js, err) && m2.parts.size() == m.parts.size() && m2.boxes.size() == m.boxes.size(), "case json round trip");

    // ---- 3. coarse case for a quick run
    m.ref.Aref = 0.52;
    for (auto& p : m.parts) { p.levelMin = lmin; p.levelMax = lmax; }
    for (auto& b : m.boxes) b.level = box;
    m.solver.steadyIters = iters;
    if (nearLevel > 0) {
        Box3 g = m.geometryBounds(); V3 s = g.size();
        RefBox nb; nb.name = "nearBox"; nb.level = nearLevel;
        nb.lo = V3(g.lo.x - 0.15f * s.x, g.lo.y - 0.25f * s.y, m.domain.lo.z);
        nb.hi = V3(g.hi.x + 0.8f * s.x, g.hi.y + 0.25f * s.y, g.hi.z + 0.3f * s.z);
        m.boxes.push_back(nb);
    }
    m.solver.nProcs = procs;
    m.solver.runLes = les > 0;
    if (les > 0) { m.solver.endTime = les; m.solver.dt = 1e-3; m.solver.writeEvery = std::max(1, (int)(les / 1e-3)); m.solver.avgStart = les / 2; }
    m.domain.ground = GroundBC::ZeroGradient; m.domain.top = SideBC::ZeroGradient; m.domain.sides = SideBC::ZeroGradient;  // paper BCs
    printf("      estimated cells %.2fM, min cell %.1f mm\n", m.estimateCells() / 1e6, m.minCellSize() * 1000);
    util::removeTree(out);
    WriteOptions wo; wo.nProcs = procs;
    ok = writeFoamCase(m, out, wo, err);
    CHECK(ok, "write OpenFOAM case to %s %s [%.2fs]", out.c_str(), err.c_str(), secs());
    if (!ok || !run) return fails ? 1 : 0;

    // ---- 4. run
    Engine e;
    ok = e.detect();
    CHECK(ok, "engine: %s", e.status.c_str());
    if (!ok) return 1;
    Pipeline pl;
    pl.plan(m, e, out);
    ok = pl.start(0, err);
    CHECK(ok, "pipeline start %s", err.c_str());
    size_t shown = 0;
    while (pl.running()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        auto st = pl.steps();
        for (; shown < st.size() && st[shown].state != StepState::Pending && st[shown].state != StepState::Running; ++shown)
            printf("      step %-12s %s %.1fs %s\n", st[shown].id.c_str(), st[shown].state == StepState::Done ? "done" : st[shown].state == StepState::Skipped ? "skip" : "FAILED",
                   st[shown].tEnd - st[shown].tStart, st[shown].error.c_str());
    }
    auto st = pl.steps();
    for (; shown < st.size(); ++shown)
        printf("      step %-12s %s %.1fs %s\n", st[shown].id.c_str(), st[shown].state == StepState::Done ? "done" : st[shown].state == StepState::Pending ? "not run" : "FAILED",
               st[shown].tEnd - st[shown].tStart, st[shown].error.c_str());
    CHECK(pl.finished(), "pipeline finished [%.1fs]", secs());
    if (!pl.finished()) {
        for (auto& l : pl.tail(25)) printf("      | %s\n", l.c_str());
        return 1;
    }
    Residuals r = pl.residuals();
    CHECK(r.time.size() >= (size_t)std::min(iters, 5), "residual history parsed (%zu entries, fields %zu)", r.time.size(), r.series.size());

    // ---- 5. results
    CaseResults cr;
    cr.caseDir = out;
    cr.refresh(true, true);
    CHECK(!cr.coeffs.empty(), "force coefficients read (%zu rows, %zu cols)", cr.coeffs.rows.size(), cr.coeffs.cols.size());
    CoeffSummary s = summarize(cr, m.flow.rho, m.flow.U, m.ref.Aref, m.solver.avgStart);
    printf("      Cd=%.4f Cl=%.4f Cm=%.4f drag=%.1f N downforce=%.1f N (%s)\n", s.Cd, s.Cl, s.Cm, s.drag, s.downforce, s.les ? "LES" : "RANS");
    CHECK(s.valid && s.Cd > 0.05 && s.Cd < 3, "drag coefficient in a sane range");
    CHECK(!cr.parts.empty(), "per-region forces read (%zu regions)", cr.parts.size());
    for (const char* name : {"vehicle", "planeY", "planeZ", "planeX", "isoQ"}) {
        const Surface* sf = cr.surface(name);
        CHECK(sf && sf->valid(), "surface %s (%zu points, %zu fields)", name, sf ? sf->pts.size() : 0, sf ? sf->fields.size() : 0);
    }
    printf("\n%s  (%d failures, %.1fs)\n", fails ? "SELFTEST FAILED" : "SELFTEST PASSED", fails, secs());
    return fails ? 1 : 0;
}
