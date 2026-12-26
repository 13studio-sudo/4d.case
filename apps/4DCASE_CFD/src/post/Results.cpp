#include "Results.h"
#include "../app/Util.h"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <set>
#include <thread>
#include <unordered_set>

using util::join;

int Series::col(const std::string& name) const {
    for (size_t i = 0; i < cols.size(); ++i)
        if (cols[i] == name) return (int)i;
    return -1;
}
std::vector<float> Series::column(int c) const {
    std::vector<float> v;
    if (c < 0) return v;
    v.reserve(rows.size());
    for (auto& r : rows) v.push_back(c < (int)r.size() ? (float)r[c] : 0.f);
    return v;
}

static std::vector<std::string> splitWs(const std::string& s) {
    std::vector<std::string> r;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && isspace((unsigned char)s[i])) ++i;
        size_t b = i;
        while (i < s.size() && !isspace((unsigned char)s[i])) ++i;
        if (i > b) r.push_back(s.substr(b, i - b));
    }
    return r;
}

static void parseTable(const std::string& text, Series& s, bool keepHeader) {
    std::vector<std::string> header;
    const char* p = text.c_str();
    const char* end = p + text.size();
    std::vector<double> row;
    while (p < end) {
        const char* eol = (const char*)memchr(p, '\n', end - p);
        if (!eol) eol = end;
        if (*p == '#') {
            std::string h(p + 1, eol);
            auto w = splitWs(h);
            if (!w.empty() && (w[0] == "Time" || w[0] == "time")) header = w;
        } else {
            row.clear();
            const char* q = p;
            while (q < eol) {
                if (*q == '(' || *q == ')' || *q == ' ' || *q == '\t' || *q == '\r') { ++q; continue; }
                char* e;
                double v = strtod(q, &e);
                if (e == q) { ++q; continue; }
                row.push_back(v);
                q = e;
            }
            if (!row.empty()) s.rows.push_back(row);
        }
        p = eol + 1;
    }
    if (keepHeader && !header.empty()) s.cols = header;
}

Series readSeries(const std::string& foDir, const std::string& fileName) {
    Series s;
    std::vector<std::pair<double, std::string>> times;
    for (const std::string& d : util::listDir(foDir, true, false)) {
        char* e; double t = strtod(d.c_str(), &e);
        if (*e == 0) times.push_back({t, d});
    }
    std::sort(times.begin(), times.end());
    for (auto& t : times) {
        std::string dir = join(foDir, t.second);
        // the file may get a suffix on restart (coefficient_0.dat)
        for (const std::string& f : util::listDir(dir, false, true)) {
            if (f != fileName && !(util::startsWith(f, util::stem(fileName) + "_") && util::endsWith(f, ".dat"))) continue;
            Series part;
            parseTable(util::readText(join(dir, f)), part, true);
            if (s.cols.empty()) s.cols = part.cols;
            // drop rows that overlap in time (restart re-writes)
            double lastT = s.rows.empty() ? -1e300 : s.rows.back()[0];
            for (auto& r : part.rows)
                if (r[0] > lastT) s.rows.push_back(r);
        }
    }
    // OpenFOAM 8 style "Cm Cd Cl" header without '# Time' line
    if (s.cols.empty() && !s.rows.empty()) s.cols.push_back("Time");
    return s;
}

void seriesStats(const Series& s, int c, double tFrom, double& mean, double& sd) {
    mean = sd = 0;
    if (c < 0) return;
    double sum = 0, sum2 = 0;
    int n = 0;
    for (auto& r : s.rows)
        if (r[0] >= tFrom && c < (int)r.size()) { sum += r[c]; sum2 += r[c] * r[c]; ++n; }
    if (!n) return;
    mean = sum / n;
    sd = std::sqrt(std::max(0.0, sum2 / n - mean * mean));
}

// ---------------------------------------------------------------- VTK legacy (ascii + binary big-endian)
namespace {
struct Rd {
    const std::string& s;
    size_t p = 0;
    bool binary = false;
    explicit Rd(const std::string& t) : s(t) {}
    bool eof() const { return p >= s.size(); }
    std::string line() {
        size_t e = s.find('\n', p);
        if (e == std::string::npos) e = s.size();
        std::string r = s.substr(p, e - p);
        p = e + 1;
        if (!r.empty() && r.back() == '\r') r.pop_back();
        return r;
    }
    std::string nonEmptyLine() {
        while (!eof()) { std::string l = util::trim(line()); if (!l.empty()) return l; }
        return {};
    }
    static uint32_t be32(const unsigned char* b) { return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3]; }
    // read n numbers of type into doubles
    bool nums(size_t n, const std::string& type, std::vector<double>& out) {
        out.resize(n);
        if (binary) {
            size_t sz = (type == "double" || type == "vtktypeint64" || type == "long") ? 8 : 4;
            if (p + n * sz > s.size()) return false;
            const unsigned char* b = (const unsigned char*)s.data() + p;
            for (size_t i = 0; i < n; ++i, b += sz) {
                if (type == "float") { uint32_t u = be32(b); float f; memcpy(&f, &u, 4); out[i] = f; }
                else if (type == "double") { uint64_t u = (uint64_t)be32(b) << 32 | be32(b + 4); double d; memcpy(&d, &u, 8); out[i] = d; }
                else if (sz == 8) { uint64_t u = (uint64_t)be32(b) << 32 | be32(b + 4); out[i] = (double)(int64_t)u; }
                else out[i] = (double)(int32_t)be32(b);
            }
            p += n * sz;
            if (p < s.size() && s[p] == '\n') ++p;
            return true;
        }
        const char* c = s.c_str() + p;
        for (size_t i = 0; i < n; ++i) {
            char* e;
            out[i] = strtod(c, &e);
            if (e == c) return false;
            c = e;
        }
        p = c - s.c_str();
        return true;
    }
};
}  // namespace

static bool readVtkLegacyImpl(const std::string& path, Surface& out, std::string& err);
bool readVtkLegacy(const std::string& path, Surface& out, std::string& err) {
    try {
        return readVtkLegacyImpl(path, out, err);
    } catch (std::exception& e) {
        err = path + ": " + e.what();
        return false;
    }
}
static bool readVtkLegacyImpl(const std::string& path, Surface& out, std::string& err) {
    bool ok = false;
    std::string text = util::readText(path, &ok);
    if (!ok) { err = "Cannot read " + path; return false; }
    // The native Windows OpenFOAM build writes files in text mode: every 0x0A byte (also inside binary blocks)
    // became 0x0D 0x0A. Undo that exactly when the header line shows it.
    {
        size_t nl = text.find('\n');
        if (nl != std::string::npos && nl > 0 && text[nl - 1] == '\r') {
            std::string fixed;
            fixed.reserve(text.size());
            for (size_t i = 0; i < text.size(); ++i) {
                if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') continue;
                fixed += text[i];
            }
            text.swap(fixed);
        }
    }
    Rd r(text);
    r.line();  // # vtk DataFile Version
    r.line();  // title
    std::string fmtLine = util::trim(r.line());
    r.binary = util::lower(fmtLine) == "binary";
    out = Surface();
    out.name = util::stem(path);
    std::vector<std::vector<uint32_t>> polys;
    std::map<std::string, SurfaceField> cellFields;
    enum { NONE, POINTS_DATA, CELLS_DATA } mode = NONE;
    size_t nPts = 0, nCells = 0;
    std::vector<double> buf;
    while (!r.eof()) {
        std::string l = r.nonEmptyLine();
        if (l.empty()) break;
        auto w = splitWs(l);
        const std::string& k = w[0];
        if (k == "DATASET") continue;
        if (k == "POINTS" && w.size() >= 3) {
            nPts = std::stoul(w[1]);
            if (!r.nums(nPts * 3, w[2], buf)) { err = "Bad POINTS"; return false; }
            out.pts.resize(nPts);
            for (size_t i = 0; i < nPts; ++i) out.pts[i] = V3((float)buf[3 * i], (float)buf[3 * i + 1], (float)buf[3 * i + 2]);
        } else if ((k == "POLYGONS" || k == "TRIANGLE_STRIPS" || k == "VERTICES" || k == "LINES") && w.size() >= 3) {
            size_t n = std::stoul(w[1]), size = std::stoul(w[2]);
            // VTK 5.1 style: OFFSETS / CONNECTIVITY blocks follow
            size_t save = r.p;
            std::string nxt = r.nonEmptyLine();
            if (util::startsWith(nxt, "OFFSETS")) {
                auto w2 = splitWs(nxt);
                std::vector<double> offs, conn;
                if (!r.nums(n, w2.size() > 1 ? w2[1] : "vtktypeint64", offs)) { err = "Bad OFFSETS"; return false; }
                std::string cl = r.nonEmptyLine();
                auto w3 = splitWs(cl);
                if (!r.nums(size, w3.size() > 1 ? w3[1] : "vtktypeint64", conn)) { err = "Bad CONNECTIVITY"; return false; }
                if (k == "LINES")
                    for (size_t i = 0; i + 1 < n; ++i)
                        for (size_t j = (size_t)offs[i]; j + 1 < (size_t)offs[i + 1]; ++j) { out.segs.push_back((uint32_t)conn[j]); out.segs.push_back((uint32_t)conn[j + 1]); }
                if (k == "POLYGONS")
                    for (size_t i = 0; i + 1 < n; ++i) {
                        std::vector<uint32_t> poly;
                        for (size_t j = (size_t)offs[i]; j < (size_t)offs[i + 1]; ++j) poly.push_back((uint32_t)conn[j]);
                        polys.push_back(poly);
                    }
            } else {
                r.p = save;
                if (!r.nums(size, "int", buf)) { err = "Bad POLYGONS"; return false; }
                if (k == "LINES") {
                    size_t i = 0;
                    for (size_t c = 0; c < n && i < buf.size(); ++c) {
                        size_t m = (size_t)buf[i++];
                        for (size_t j = 0; j < m && i < buf.size(); ++j, ++i)
                            if (j + 1 < m && i + 1 < buf.size()) { out.segs.push_back((uint32_t)buf[i]); out.segs.push_back((uint32_t)buf[i + 1]); }
                    }
                }
                if (k == "POLYGONS") {
                    size_t i = 0;
                    for (size_t c = 0; c < n && i < buf.size(); ++c) {
                        size_t m = (size_t)buf[i++];
                        std::vector<uint32_t> poly;
                        for (size_t j = 0; j < m && i < buf.size(); ++j) poly.push_back((uint32_t)buf[i++]);
                        polys.push_back(poly);
                    }
                }
            }
        } else if (k == "POINT_DATA") { mode = POINTS_DATA; nPts = std::stoul(w[1]); }
        else if (k == "CELL_DATA") { mode = CELLS_DATA; nCells = std::stoul(w[1]); }
        else if (k == "FIELD" && w.size() >= 3) {
            int na = std::stoi(w[2]);
            for (int a = 0; a < na; ++a) {
                std::string al = r.nonEmptyLine();
                auto aw = splitWs(al);
                if (aw.size() < 4) { err = "Bad FIELD array"; return false; }
                int nc = std::stoi(aw[1]);
                size_t nt = std::stoul(aw[2]);
                if (!r.nums(nt * nc, aw[3], buf)) { err = "Bad FIELD data " + aw[0]; return false; }
                SurfaceField f; f.ncomp = nc; f.data.assign(buf.begin(), buf.end());
                (mode == CELLS_DATA ? cellFields : out.fields)[aw[0]] = std::move(f);
            }
        } else if ((k == "SCALARS" || k == "VECTORS" || k == "NORMALS") && w.size() >= 3) {
            int nc = k == "SCALARS" ? (w.size() >= 4 ? std::stoi(w[3]) : 1) : 3;
            if (k == "SCALARS") {
                size_t save = r.p;
                std::string lt = r.nonEmptyLine();
                if (!util::startsWith(lt, "LOOKUP_TABLE")) r.p = save;
            }
            size_t nt = mode == CELLS_DATA ? nCells : nPts;
            if (!r.nums(nt * nc, w[2], buf)) { err = "Bad data " + w[1]; return false; }
            SurfaceField f; f.ncomp = nc; f.data.assign(buf.begin(), buf.end());
            (mode == CELLS_DATA ? cellFields : out.fields)[w[1]] = std::move(f);
        } else if (k == "METADATA") {
            // skip until blank line
            while (!r.eof()) { std::string ml = r.line(); if (util::trim(ml).empty()) break; }
        }
    }
    // polygon edges (unique) for mesh display
    {
        std::unordered_set<uint64_t> seen;
        seen.reserve(polys.size() * 3);
        for (auto& pl : polys)
            for (size_t j = 0; j < pl.size(); ++j) {
                uint32_t a = pl[j], b = pl[(j + 1) % pl.size()];
                if (a >= nPts || b >= nPts) continue;
                uint64_t k = a < b ? ((uint64_t)a << 32 | b) : ((uint64_t)b << 32 | a);
                if (seen.insert(k).second) { out.edges.push_back(a); out.edges.push_back(b); }
            }
    }
    // triangulate (fan)
    std::vector<uint32_t> triCell;
    for (size_t c = 0; c < polys.size(); ++c) {
        auto& pl = polys[c];
        for (size_t j = 1; j + 1 < pl.size(); ++j) {
            if (pl[0] >= nPts || pl[j] >= nPts || pl[j + 1] >= nPts) continue;
            out.tris.push_back(pl[0]); out.tris.push_back(pl[j]); out.tris.push_back(pl[j + 1]);
            triCell.push_back((uint32_t)c);
        }
    }
    // cell data -> point data (area-free average over the faces that use each point)
    if (!cellFields.empty() && !polys.empty()) {
        std::vector<int> cnt(out.pts.size(), 0);
        for (auto& pl : polys) for (uint32_t v : pl) if (v < cnt.size()) cnt[v]++;
        for (auto& kv : cellFields) {
            if (out.fields.count(kv.first)) continue;
            const SurfaceField& cf = kv.second;
            if (cf.data.size() < polys.size() * cf.ncomp) continue;
            SurfaceField pf; pf.ncomp = cf.ncomp; pf.data.assign(out.pts.size() * cf.ncomp, 0.f);
            for (size_t c = 0; c < polys.size(); ++c)
                for (uint32_t v : polys[c])
                    if (v < out.pts.size())
                        for (int k2 = 0; k2 < cf.ncomp; ++k2) pf.data[v * cf.ncomp + k2] += cf.data[c * cf.ncomp + k2];
            for (size_t v = 0; v < out.pts.size(); ++v)
                if (cnt[v]) for (int k2 = 0; k2 < cf.ncomp; ++k2) pf.data[v * cf.ncomp + k2] /= cnt[v];
            out.fields[kv.first] = std::move(pf);
        }
    }
    return true;
}

// ---------------------------------------------------------------- CaseResults
static std::string pp(const std::string& c) { return join(c, "postProcessing"); }
// sampled surfaces folder: 4D CASE CFD runs write "surfaces"; hand-run cases may use another surfaces* name
static std::string surfDir(const std::string& c) {
    std::string d = join(pp(c), "surfaces");
    if (util::dirExists(d)) return d;
    for (const std::string& s : util::listDir(pp(c), true, false))
        if (util::startsWith(s, "surfaces")) return join(pp(c), s);
    return d;
}

void CaseResults::refresh(bool loadSurfaces, bool force) {
    lastScan = util::secondsSinceStart();
    std::string p = pp(caseDir);
    coeffs = readSeries(join(p, "forceCoeffs"), "coefficient.dat");
    if (coeffs.empty()) coeffs = readSeries(join(p, "forces"), "coefficient.dat");   // hand-run cases name the function "forces"
    if (coeffs.empty()) coeffs = readSeries(join(p, "forceCoeffs"), "forceCoeffs.dat");
    if (coeffs.empty()) coeffs = readSeries(join(p, "forces"), "forceCoeffs.dat");  // OpenFOAM 8 tutorial layout
    coeffsLes = readSeries(join(p, "forceCoeffsLES"), "coefficient.dat");
    forces = readSeries(join(p, "forces"), "force.dat");
    forcesLes = readSeries(join(p, "forcesLES"), "force.dat");
    parts.clear();
    for (const std::string& d : util::listDir(p, true, false)) {
        bool les = util::startsWith(d, "forcesLES_");
        if (!les && !util::startsWith(d, "forces_")) continue;
        std::string region = d.substr(les ? 10 : 7);
        Series s = readSeries(join(p, d), "force.dat");
        if (s.empty()) continue;
        if (les || !parts.count(region)) parts[region] = std::move(s);
    }
    if (!loadSurfaces) return;
    auto times = surfaceTimes();
    if (times.empty()) return;
    std::string latest = times.back();
    if (latest != surfaceTime || force) loadSurfaceTime(latest);
}

// End time [s] of the transient stage, or -1 while the case is steady. The run writes both stages into one folder:
// iterations (15 .. 300) and then seconds (0.0005 .. 0.06), so the numbers alone do not give the order.
static double transientEnd(const std::string& c) {
    std::string app, end;
    std::string t = util::readText(join(join(c, "system"), "controlDict"));
    for (std::string line : util::split(t, '\n')) {
        for (char& ch : line) if (ch == '\t' || ch == '\r' || ch == ';') ch = ' ';
        line = util::trim(line);
        size_t sp = line.find(' ');
        if (sp == std::string::npos) continue;
        std::string k = line.substr(0, sp), v = util::trim(line.substr(sp));
        if (k == "application" && app.empty()) app = v;
        if (k == "endTime" && end.empty()) end = v;
    }
    if (!util::startsWith(app, "piso") && !util::startsWith(app, "pimple")) return -1;
    char* e; double v = strtod(end.c_str(), &e);
    return e != end.c_str() && v > 0 ? v : -1;
}

// in the order they were calculated: the steady iterations, then the seconds of the transient stage
std::vector<std::string> CaseResults::surfaceTimes() const {
    double now = util::secondsSinceStart();
    if (timesDir_ == caseDir && timesAt_ >= 0 && now - timesAt_ < 1.0) return timesCache_;
    timesDir_ = caseDir;
    timesAt_ = now;
    timesCache_.clear();
    std::vector<std::pair<double, std::string>> t;
    for (const std::string& d : util::listDir(surfDir(caseDir), true, false)) {
        char* e; double v = strtod(d.c_str(), &e);
        if (*e == 0) t.push_back({v, d});
    }
    double tEnd = transientEnd(caseDir);
    auto steady = [&](double v) { return tEnd > 0 && v > tEnd * (1 + 1e-6) && v == std::floor(v); };
    std::sort(t.begin(), t.end(), [&](const std::pair<double, std::string>& a, const std::pair<double, std::string>& b) {
        bool sa = steady(a.first), sb = steady(b.first);
        return sa != sb ? sa : a < b;
    });
    for (auto& x : t) timesCache_.push_back(x.second);
    return timesCache_;
}

void CaseResults::waitWritten(const std::string& t) const {
    const std::string dir = join(surfDir(caseDir), t);
    auto size = [&] {
        uintmax_t n = 0;
        for (const std::string& f : util::listDir(dir, false, true)) { std::error_code e; auto k = std::filesystem::file_size(std::filesystem::path(util::widen(join(dir, f))), e); if (!e) n += k; }
        return n;
    };
    uintmax_t a = size();
    for (int i = 0; i < 12; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        uintmax_t b = size();
        if (b > 0 && a == b) return;
        a = b;
    }
}

bool CaseResults::loadSurfaceTime(const std::string& t) {
    std::string dir = join(surfDir(caseDir), t);
    std::vector<Surface> loaded;
    for (const std::string& f : util::listDir(dir, false, true)) {
        if (!util::endsWith(util::lower(f), ".vtk")) continue;
        Surface s;
        std::string err;
        if (readVtkLegacy(join(dir, f), s, err) && s.valid()) {
            // file names may carry the field ("p_vehicle.vtk") in older writers: merge by surface name
            std::string name = s.name;
            bool merged = false;
            for (auto& L : loaded)
                if (L.name == name && L.pts.size() == s.pts.size()) {
                    for (auto& kv : s.fields) L.fields[kv.first] = kv.second;
                    merged = true;
                }
            if (!merged) loaded.push_back(std::move(s));
        }
    }
    if (loaded.empty()) return false;
    surfaces = std::move(loaded);
    surfaceTime = t;
    return true;
}

const Surface* CaseResults::surface(const std::string& name) const {
    for (auto& s : surfaces)
        if (s.name == name) return &s;
    return nullptr;
}

CoeffSummary summarize(const CaseResults& r, double rho, double U, double Aref, double lesAvgStart, double frac) {
    CoeffSummary c;
    const Series* s = &r.coeffs;
    bool les = !r.coeffsLes.empty() && r.coeffsLes.rows.size() > 20;
    if (les) s = &r.coeffsLes;
    if (s->empty()) return c;
    c.les = les;
    double tEnd = s->rows.back()[0];
    double tFrom = les ? lesAvgStart : tEnd - frac * (tEnd - s->rows.front()[0]);
    if (les && tFrom >= tEnd) tFrom = s->rows.front()[0] + 0.5 * (tEnd - s->rows.front()[0]);
    c.avgFrom = tFrom;
    c.iterations = tEnd;
    int iCd = s->col("Cd"), iCl = s->col("Cl"), iCm = s->col("CmPitch");
    if (iCm < 0) iCm = s->col("Cm");
    int iClf = s->col("Cl(f)"), iClr = s->col("Cl(r)");
    if (iCd < 0 && s->rows[0].size() >= 4) { iCm = 1; iCd = 2; iCl = 3; iClf = 4; iClr = 5; }  // OpenFOAM 8 order
    seriesStats(*s, iCd, tFrom, c.Cd, c.CdStd);
    seriesStats(*s, iCl, tFrom, c.Cl, c.ClStd);
    double d;
    seriesStats(*s, iCm, tFrom, c.Cm, d);
    seriesStats(*s, iClf, tFrom, c.ClF, d);
    seriesStats(*s, iClr, tFrom, c.ClR, d);
    double q = 0.5 * rho * U * U * Aref;
    c.drag = c.Cd * q;
    c.lift = c.Cl * q;
    c.downforce = -c.lift;
    c.valid = true;
    return c;
}
