#include "ui3d/C4dFolder.h"
#include "TriMesh.h"
#include "../app/Util.h"
#include <stdexcept>
#include <unordered_map>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <filesystem>
#include <sstream>

extern "C" char* stbi_zlib_decode_noheader_malloc(const char* buffer, int len, int* outlen);

Box3 TriMesh::bounds() const {
    Box3 b;
    for (const V3& v : verts) b.add(v);
    return b;
}
Box3 TriMesh::bounds(const M4& xf) const {
    Box3 b;
    for (const V3& v : verts) b.add(xf.point(v));
    return b;
}
double TriMesh::area() const {
    if (areaCache_ >= 0 && areaTris_ == tris.size() && areaVerts_ == verts.size() && areaData_ == (const void*)verts.data())
        return areaCache_;
    double a = 0;
    for (size_t t = 0; t < triCount(); ++t) {
        const V3 &p = verts[tris[3 * t]], &q = verts[tris[3 * t + 1]], &r = verts[tris[3 * t + 2]];
        a += 0.5 * length(cross(q - p, r - p));
    }
    areaTris_ = tris.size();
    areaVerts_ = verts.size();
    areaData_ = verts.data();
    return areaCache_ = a;
}
size_t TriMesh::openEdgeCount() const {
    std::unordered_map<uint64_t, int> e;
    e.reserve(tris.size() * 2);
    for (size_t t = 0; t < triCount(); ++t)
        for (int k = 0; k < 3; ++k) {
            uint64_t a = tris[3 * t + k], b = tris[3 * t + (k + 1) % 3];
            if (a > b) std::swap(a, b);
            e[(a << 32) | b]++;
        }
    size_t open = 0;
    for (auto& kv : e)
        if (kv.second != 2) ++open;
    return open;
}
void TriMesh::weld(float tol) {
    if (verts.empty()) return;
    float inv = 1.f / std::max(tol, 1e-9f);
    std::unordered_map<uint64_t, uint32_t> grid;
    grid.reserve(verts.size());
    std::vector<uint32_t> remap(verts.size());
    std::vector<V3> nv;
    nv.reserve(verts.size());
    for (size_t i = 0; i < verts.size(); ++i) {
        const V3& p = verts[i];
        int64_t ix = (int64_t)std::floor(p.x * inv), iy = (int64_t)std::floor(p.y * inv), iz = (int64_t)std::floor(p.z * inv);
        uint64_t key = ((uint64_t)(ix & 0x1FFFFF) << 42) | ((uint64_t)(iy & 0x1FFFFF) << 21) | (uint64_t)(iz & 0x1FFFFF);
        auto it = grid.find(key);
        if (it != grid.end()) remap[i] = it->second;
        else { remap[i] = (uint32_t)nv.size(); grid.emplace(key, remap[i]); nv.push_back(p); }
    }
    verts.swap(nv);
    std::vector<uint32_t> nt; std::vector<uint16_t> nr;
    nt.reserve(tris.size()); nr.reserve(triRegion.size());
    for (size_t t = 0; t < triCount(); ++t) {
        uint32_t a = remap[tris[3 * t]], b = remap[tris[3 * t + 1]], c = remap[tris[3 * t + 2]];
        if (a == b || b == c || a == c) continue;  // degenerate after weld
        nt.push_back(a); nt.push_back(b); nt.push_back(c);
        nr.push_back(triRegion[t]);
    }
    tris.swap(nt); triRegion.swap(nr);
}

// ---------------------------------------------------------------- file reading
std::string readFileMaybeGz(const std::string& path) {
    std::ifstream f(std::filesystem::path(util::widen(path)), std::ios::binary);
    if (!f) throw std::runtime_error("Cannot open " + path);
    std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (data.size() >= 18 && (unsigned char)data[0] == 0x1f && (unsigned char)data[1] == 0x8b) {
        // gzip: skip header (RFC 1952)
        unsigned flg = (unsigned char)data[3];
        size_t p = 10;
        if (flg & 4) { size_t xlen = (unsigned char)data[p] | ((unsigned char)data[p + 1] << 8); p += 2 + xlen; }
        if (flg & 8) { while (p < data.size() && data[p]) ++p; ++p; }
        if (flg & 16) { while (p < data.size() && data[p]) ++p; ++p; }
        if (flg & 2) p += 2;
        if (p >= data.size()) throw std::runtime_error("Bad gzip header in " + path);
        int outLen = 0;
        char* out = stbi_zlib_decode_noheader_malloc(data.data() + p, (int)(data.size() - p - 8), &outLen);
        if (!out) throw std::runtime_error("Cannot decompress " + path);
        std::string res(out, (size_t)outLen);
        free(out);
        return res;
    }
    return data;
}

static uint16_t regionIndex(TriMesh& m, const std::string& name) {
    for (size_t i = 0; i < m.regions.size(); ++i)
        if (m.regions[i] == name) return (uint16_t)i;
    m.regions.push_back(name);
    return (uint16_t)(m.regions.size() - 1);
}

static std::string cleanName(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t')) ++b;
    s = s.substr(b);
    for (char& c : s)
        if (!(isalnum((unsigned char)c) || c == '_' || c == '-')) c = '_';
    if (s.empty()) s = "surface";
    return s;
}

static void parseObj(const std::string& d, TriMesh& m) {
    uint16_t cur = 0;
    bool haveRegion = false;
    const char* p = d.data();
    const char* end = p + d.size();
    std::vector<int> idx;
    while (p < end) {
        const char* eol = (const char*)memchr(p, '\n', end - p);
        if (!eol) eol = end;
        if (p[0] == 'v' && p[1] == ' ') {
            char* q;
            float x = strtof(p + 2, &q), y = strtof(q, &q), z = strtof(q, &q);
            m.verts.push_back({x, y, z});
        } else if ((p[0] == 'g' || p[0] == 'o') && (p[1] == ' ' || p[1] == '\t')) {
            cur = regionIndex(m, cleanName(std::string(p + 2, eol)));
            haveRegion = true;
        } else if (p[0] == 'f' && p[1] == ' ') {
            if (!haveRegion) { cur = regionIndex(m, "surface"); haveRegion = true; }
            idx.clear();
            const char* q = p + 2;
            while (q < eol) {
                while (q < eol && (*q == ' ' || *q == '\t')) ++q;
                if (q >= eol || *q == '\r') break;
                char* r;
                long v = strtol(q, &r, 10);
                if (r == q) break;
                if (v < 0) v = (long)m.verts.size() + v + 1;
                idx.push_back((int)v - 1);
                q = r;
                while (q < eol && *q != ' ' && *q != '\t') ++q;  // skip /vt/vn
            }
            for (size_t k = 1; k + 1 < idx.size(); ++k) {
                m.tris.push_back(idx[0]); m.tris.push_back(idx[k]); m.tris.push_back(idx[k + 1]);
                m.triRegion.push_back(cur);
            }
        }
        p = eol + 1;
    }
}

static void parseStlAscii(const std::string& d, TriMesh& m) {
    std::istringstream in(d);
    std::string tok, line;
    uint16_t cur = 0;
    std::vector<V3> pts;
    int solidCount = 0;
    while (in >> tok) {
        if (tok == "solid") {
            std::getline(in, line);
            cur = regionIndex(m, cleanName(line.empty() ? "solid" + std::to_string(solidCount) : line));
            ++solidCount;
        } else if (tok == "vertex") {
            V3 v; in >> v.x >> v.y >> v.z;
            pts.push_back(v);
            if (pts.size() == 3) {
                uint32_t b = (uint32_t)m.verts.size();
                for (auto& q : pts) m.verts.push_back(q);
                m.tris.push_back(b); m.tris.push_back(b + 1); m.tris.push_back(b + 2);
                m.triRegion.push_back(cur);
                pts.clear();
            }
        } else if (tok == "endloop") pts.clear();
    }
    if (m.regions.empty()) m.regions.push_back("surface");
}

static void parseStlBinary(const std::string& d, TriMesh& m) {
    if (d.size() < 84) throw std::runtime_error("STL too short");
    uint32_t n;
    memcpy(&n, d.data() + 80, 4);
    if (84 + (size_t)n * 50 > d.size()) throw std::runtime_error("STL truncated");
    m.regions.push_back("surface");
    m.verts.reserve(n * 3);
    for (uint32_t t = 0; t < n; ++t) {
        const char* r = d.data() + 84 + (size_t)t * 50 + 12;
        uint32_t b = (uint32_t)m.verts.size();
        for (int k = 0; k < 3; ++k) {
            float v[3];
            memcpy(v, r + 12 * k, 12);
            m.verts.push_back({v[0], v[1], v[2]});
        }
        m.tris.push_back(b); m.tris.push_back(b + 1); m.tris.push_back(b + 2);
        m.triRegion.push_back(0);
    }
}

TriMesh loadMesh(const std::string& path) {
    std::string lower = util::lower(path);
    if (util::endsWith(lower, ".gz")) lower = lower.substr(0, lower.size() - 3);
    std::string d = readFileMaybeGz(path);
    TriMesh m;
    if (util::endsWith(lower, ".obj")) parseObj(d, m);
    else if (util::endsWith(lower, ".stl")) {
        bool ascii = d.size() > 5 && strncmp(d.data(), "solid", 5) == 0;
        if (ascii) {
            // Some binary STLs start with "solid" too: check the size formula.
            if (d.size() >= 84) {
                uint32_t n; memcpy(&n, d.data() + 80, 4);
                if (84 + (size_t)n * 50 == d.size()) ascii = false;
            }
        }
        if (ascii) parseStlAscii(d, m); else parseStlBinary(d, m);
    } else throw std::runtime_error("Unsupported file type (use STL or OBJ): " + path);
    if (m.tris.empty()) throw std::runtime_error("No triangles found in " + path);
    for (uint32_t i : m.tris)
        if (i >= m.verts.size()) throw std::runtime_error("Bad vertex index in " + path);
    if (m.verts.size() > 3 * m.triCount() * 0.9) m.weld(1e-6f * std::max(1.f, length(m.bounds().size())));
    return m;
}

void saveObj(const TriMesh& m, const std::string& path, const M4& xf, const std::string& prefix) {
    if (!c4dfolder::mayWrite(path)) throw std::runtime_error(c4dfolder::refusal(path));
    FILE* f = _wfopen(util::widen(path).c_str(), L"wb");
    if (!f) throw std::runtime_error("Cannot write " + path);
    std::vector<char> buf(1 << 20);
    setvbuf(f, buf.data(), _IOFBF, buf.size());
    fprintf(f, "# 4D CASE CFD surface export\n");
    for (const V3& v : m.verts) {
        V3 p = xf.point(v);
        fprintf(f, "v %.7g %.7g %.7g\n", p.x, p.y, p.z);
    }
    // write grouped by region so each region becomes one patch
    for (size_t r = 0; r < m.regions.size(); ++r) {
        bool any = false;
        for (size_t t = 0; t < m.triCount(); ++t) {
            if (m.triRegion[t] != r) continue;
            if (!any) { fprintf(f, "g %s%s\n", prefix.c_str(), m.regions[r].c_str()); any = true; }
            fprintf(f, "f %u %u %u\n", m.tris[3 * t] + 1, m.tris[3 * t + 1] + 1, m.tris[3 * t + 2] + 1);
        }
    }
    fclose(f);
}

void saveStlAscii(const TriMesh& m, const std::string& path, const M4& xf) {
    if (!c4dfolder::mayWrite(path)) throw std::runtime_error(c4dfolder::refusal(path));
    FILE* f = _wfopen(util::widen(path).c_str(), L"wb");
    if (!f) throw std::runtime_error("Cannot write " + path);
    for (size_t r = 0; r < m.regions.size(); ++r) {
        fprintf(f, "solid %s\n", m.regions[r].c_str());
        for (size_t t = 0; t < m.triCount(); ++t) {
            if (m.triRegion[t] != r) continue;
            V3 a = xf.point(m.verts[m.tris[3 * t]]), b = xf.point(m.verts[m.tris[3 * t + 1]]), c = xf.point(m.verts[m.tris[3 * t + 2]]);
            V3 n = normalize(cross(b - a, c - a));
            fprintf(f, " facet normal %g %g %g\n  outer loop\n   vertex %.7g %.7g %.7g\n   vertex %.7g %.7g %.7g\n   vertex %.7g %.7g %.7g\n  endloop\n endfacet\n",
                    n.x, n.y, n.z, a.x, a.y, a.z, b.x, b.y, b.z, c.x, c.y, c.z);
        }
        fprintf(f, "endsolid %s\n", m.regions[r].c_str());
    }
    fclose(f);
}

double projectedArea(const std::vector<const TriMesh*>& meshes, const std::vector<M4>& xfs, V3 dir, double h,
                     double* outHeight, double* outWidth) {
    dir = normalize(dir);
    V3 up = std::fabs(dir.z) < 0.9f ? V3(0, 0, 1) : V3(0, 1, 0);
    V3 ex = normalize(cross(up, dir)), ey = cross(dir, ex);
    double u0 = 1e30, u1 = -1e30, v0 = 1e30, v1 = -1e30;
    for (size_t k = 0; k < meshes.size(); ++k)
        for (const V3& p0 : meshes[k]->verts) {
            V3 p = xfs[k].point(p0);
            double u = dot(p, ex), v = dot(p, ey);
            u0 = std::min(u0, u); u1 = std::max(u1, u); v0 = std::min(v0, v); v1 = std::max(v1, v);
        }
    if (u0 > u1) return 0;
    if (outWidth) *outWidth = u1 - u0;
    if (outHeight) *outHeight = v1 - v0;
    int nu = (int)((u1 - u0) / h) + 2, nv = (int)((v1 - v0) / h) + 2;
    if ((double)nu * nv > 6e7) {  // keep memory bounded
        double s = std::sqrt((double)nu * nv / 6e7);
        h *= s; nu = (int)((u1 - u0) / h) + 2; nv = (int)((v1 - v0) / h) + 2;
    }
    std::vector<uint8_t> img((size_t)nu * nv, 0);
    for (size_t k = 0; k < meshes.size(); ++k) {
        const TriMesh& m = *meshes[k];
        for (size_t t = 0; t < m.triCount(); ++t) {
            V3 P[3];
            double U[3], W[3];
            for (int i = 0; i < 3; ++i) {
                P[i] = xfs[k].point(m.verts[m.tris[3 * t + i]]);
                U[i] = (dot(P[i], ex) - u0) / h; W[i] = (dot(P[i], ey) - v0) / h;
            }
            double d = (U[1] - U[0]) * (W[2] - W[0]) - (U[2] - U[0]) * (W[1] - W[0]);
            if (std::fabs(d) < 1e-12) continue;
            int i0 = std::max(0, (int)std::floor(std::min({U[0], U[1], U[2]})));
            int i1 = std::min(nu - 1, (int)std::ceil(std::max({U[0], U[1], U[2]})));
            int j0 = std::max(0, (int)std::floor(std::min({W[0], W[1], W[2]})));
            int j1 = std::min(nv - 1, (int)std::ceil(std::max({W[0], W[1], W[2]})));
            for (int j = j0; j <= j1; ++j) {
                double y = j + 0.5;
                for (int i = i0; i <= i1; ++i) {
                    double x = i + 0.5;
                    double l1 = ((U[1] - x) * (W[2] - y) - (U[2] - x) * (W[1] - y)) / d;
                    double l2 = ((U[2] - x) * (W[0] - y) - (U[0] - x) * (W[2] - y)) / d;
                    if (l1 >= 0 && l2 >= 0 && l1 + l2 <= 1) img[(size_t)j * nu + i] = 1;
                }
            }
        }
    }
    size_t c = 0;
    for (uint8_t b : img) c += b;
    return c * h * h;
}
