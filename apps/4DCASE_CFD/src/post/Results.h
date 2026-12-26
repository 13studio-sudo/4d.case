// 4D CASE CFD - reading OpenFOAM results: force coefficient histories and sampled surfaces (VTK)
#pragma once
#include "../geom/Vec.h"
#include <cstdint>
#include <map>
#include <string>
#include <vector>

// A postProcessing table (coefficient.dat, force.dat ...), columns by name
struct Series {
    std::vector<std::string> cols;
    std::vector<std::vector<double>> rows;
    int col(const std::string& name) const;
    bool empty() const { return rows.empty(); }
    std::vector<float> column(int c) const;
};
// Read every <dir>/<time>/<file> (restarts) into one series sorted by time.
Series readSeries(const std::string& foDir, const std::string& fileName);
// Mean and standard deviation of column c over rows with time >= tFrom
void seriesStats(const Series& s, int c, double tFrom, double& mean, double& stdev);

struct SurfaceField {
    int ncomp = 1;
    std::vector<float> data;   // ncomp per point
};
struct Surface {
    std::string name;
    std::vector<V3> pts;
    std::vector<uint32_t> tris;
    std::vector<uint32_t> edges;                   // polygon edges (pairs), for drawing the mesh
    std::vector<uint32_t> segs;                    // LINES cells as point pairs (streamlines)
    std::map<std::string, SurfaceField> fields;   // all converted to point data
    bool valid() const { return !pts.empty() && !tris.empty(); }
};
bool readVtkLegacy(const std::string& path, Surface& out, std::string& err);

// Everything the RESULTS workspace shows
struct CaseResults {
    std::string caseDir;
    Series coeffs, coeffsLes, forces, forcesLes;
    std::map<std::string, Series> parts;        // per-region forces (key = region)
    std::string surfaceTime;
    std::vector<Surface> surfaces;              // vehicle, planeY, planeZ, planeX, isoQ
    double lastScan = 0;
    int64_t stamp = 0;                          // newest file time seen

    // re-read coefficient tables (cheap); surfaces only if a newer time exists or force==true
    void refresh(bool loadSurfaces, bool force = false);
    const Surface* surface(const std::string& name) const;
    std::vector<std::string> surfaceTimes() const;   // cached for 1 s (called every frame)
    mutable std::vector<std::string> timesCache_;
    mutable double timesAt_ = -1;
    mutable std::string timesDir_;
    void waitWritten(const std::string& t) const;   // until the solver has finished writing this step (its files stop growing)
    bool loadSurfaceTime(const std::string& t);
};

// Standard summary values
struct CoeffSummary {
    bool valid = false;
    bool les = false;
    double Cd = 0, Cl = 0, Cm = 0, ClF = 0, ClR = 0;
    double CdStd = 0, ClStd = 0;
    double drag = 0, lift = 0, downforce = 0;   // N
    double iterations = 0;                      // or time span averaged
    double avgFrom = 0;
    double ClCd() const { return Cd != 0 ? Cl / Cd : 0; }
};
CoeffSummary summarize(const CaseResults& r, double rho, double U, double Aref, double lesAvgStart, double steadyAvgFrac = 0.2);
