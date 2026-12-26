#include <array>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include "io/IO.h"
#include "kernel/Features.h"
#include "core/Util.h"
#include "core/Log.h"
#include <cstring>
#include <cmath>
#include <map>
#include <sstream>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepBuilderAPI_MakeSolid.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Wire.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopExp_Explorer.hxx>

namespace c4d {

static void finalize(MeshData& m) {
    // per-vertex normals from faces when missing
    size_t nv = m.pos.size() / 3;
    if (m.nrm.size() != m.pos.size()) {
        m.nrm.assign(m.pos.size(), 0.f);
        for (size_t t = 0; t + 2 < m.idx.size(); t += 3) {
            uint32_t a = m.idx[t], b = m.idx[t + 1], c = m.idx[t + 2];
            float ux = m.pos[3 * b] - m.pos[3 * a], uy = m.pos[3 * b + 1] - m.pos[3 * a + 1], uz = m.pos[3 * b + 2] - m.pos[3 * a + 2];
            float vx = m.pos[3 * c] - m.pos[3 * a], vy = m.pos[3 * c + 1] - m.pos[3 * a + 1], vz = m.pos[3 * c + 2] - m.pos[3 * a + 2];
            float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
            for (uint32_t q : {a, b, c}) { m.nrm[3 * q] += nx; m.nrm[3 * q + 1] += ny; m.nrm[3 * q + 2] += nz; }
        }
        for (size_t i = 0; i < nv; i++) {
            float l = std::sqrt(m.nrm[3 * i] * m.nrm[3 * i] + m.nrm[3 * i + 1] * m.nrm[3 * i + 1] + m.nrm[3 * i + 2] * m.nrm[3 * i + 2]);
            if (l > 0) for (int k = 0; k < 3; k++) m.nrm[3 * i + k] /= l;
        }
    }
    m.triFace.assign(m.idx.size() / 3, 1);
    m.nFaces = 1;
    for (int k = 0; k < 3; k++) { m.bbMin[k] = 1e30f; m.bbMax[k] = -1e30f; }
    for (size_t i = 0; i < m.pos.size(); i += 3) for (int k = 0; k < 3; k++) { m.bbMin[k] = std::min(m.bbMin[k], m.pos[i + k]); m.bbMax[k] = std::max(m.bbMax[k], m.pos[i + k]); }
}

namespace io {

std::shared_ptr<MeshData> readStl(const std::string& d, std::string& err) {
    auto m = std::make_shared<MeshData>();
    bool ascii = d.size() > 5 && lower(d.substr(0, 5)) == "solid";
    if (ascii && d.size() >= 84) {
        uint32_t n; memcpy(&n, d.data() + 80, 4);
        if ((size_t)84 + (size_t)n * 50 == d.size()) ascii = false;   // binary file starting with "solid"
    }
    std::map<std::tuple<float, float, float>, uint32_t> weld;
    auto addV = [&](float x, float y, float z) {
        auto k = std::make_tuple(x, y, z); auto it = weld.find(k); if (it != weld.end()) return it->second;
        uint32_t id = (uint32_t)(m->pos.size() / 3); m->pos.push_back(x); m->pos.push_back(y); m->pos.push_back(z); weld[k] = id; return id;
    };
    if (!ascii) {
        if (d.size() < 84) { err = "STL too short"; return nullptr; }
        uint32_t n; memcpy(&n, d.data() + 80, 4);
        if (84 + (size_t)n * 50 > d.size()) { err = "STL truncated"; return nullptr; }
        for (uint32_t t = 0; t < n; t++) {
            const char* p = d.data() + 84 + t * 50 + 12;
            float v[9]; memcpy(v, p, 36);
            for (int k = 0; k < 3; k++) m->idx.push_back(addV(v[3 * k], v[3 * k + 1], v[3 * k + 2]));
        }
    } else {
        std::istringstream is(d); std::string tok; float x, y, z; std::vector<uint32_t> tri;
        while (is >> tok) {
            if (tok == "vertex") { is >> x >> y >> z; tri.push_back(addV(x, y, z)); if (tri.size() == 3) { m->idx.insert(m->idx.end(), tri.begin(), tri.end()); tri.clear(); } }
            else if (tok == "endloop") tri.clear();
        }
    }
    if (m->idx.empty()) { err = "no triangles"; return nullptr; }
    finalize(*m);
    return m;
}

std::shared_ptr<MeshData> readObj(const std::string& d, std::string& err) {
    auto m = std::make_shared<MeshData>();
    std::istringstream is(d); std::string line;
    while (std::getline(is, line)) {
        if (line.size() < 2) continue;
        if (line[0] == 'v' && line[1] == ' ') { float x = 0, y = 0, z = 0; sscanf(line.c_str() + 2, "%f %f %f", &x, &y, &z); m->pos.push_back(x); m->pos.push_back(y); m->pos.push_back(z); }
        else if (line[0] == 'f' && line[1] == ' ') {
            std::istringstream ls(line.substr(2)); std::string t; std::vector<int> poly;
            int nv = (int)(m->pos.size() / 3);
            while (ls >> t) { int i = atoi(t.c_str()); if (i < 0) i = nv + i + 1; if (i >= 1 && i <= nv) poly.push_back(i - 1); }
            for (size_t k = 1; k + 1 < poly.size(); k++) { m->idx.push_back(poly[0]); m->idx.push_back(poly[k]); m->idx.push_back(poly[k + 1]); }
        }
    }
    if (m->idx.empty()) { err = "no faces in OBJ"; return nullptr; }
    finalize(*m);
    return m;
}

// OBJ with its objects / groups: one mesh per group, so every part can be selected, hidden and deleted.
// Many exporters write some triangles twice: once in the named group and again in a group that holds the whole model.
// Such a triangle stays only in its smallest group; otherwise a deleted part would still be there in the other group.
bool readObjParts(const std::string& d, std::vector<ObjPart>& parts, size_t& twins, std::string& err) {
    std::vector<float> P; std::vector<std::vector<std::array<int, 3>>> F; std::vector<std::string> N; std::map<std::string, int> G; int cur = -1; twins = 0;
    auto group = [&](const std::string& n) { auto i = G.find(n); if (i == G.end()) { i = G.emplace(n, (int)F.size()).first; F.emplace_back(); N.push_back(n); } cur = i->second; };
    size_t p = 0; std::vector<int> poly;
    while (p < d.size()) {
        size_t e = d.find('\n', p); if (e == std::string::npos) e = d.size(); const char* s = d.c_str() + p; size_t n = e - p; p = e + 1; if (n < 2) continue;
        char sp = s[1]; if (sp != ' ' && sp != '\t') continue;
        if (s[0] == 'v') { char* q = const_cast<char*>(s + 2); for (int k = 0; k < 3; k++) P.push_back(strtof(q, &q)); }
        else if (s[0] == 'g' || s[0] == 'o') { std::string t = trim(std::string(s + 2, n - 2)); group(t.empty() ? "default" : t); }
        else if (s[0] == 'f') {
            if (cur < 0) group("default");
            int nv = (int)(P.size() / 3); poly.clear(); const char* q = s + 2; const char* z = s + n;
            while (q < z) { while (q < z && (*q == ' ' || *q == '\t' || *q == '\r')) q++; if (q >= z) break; int i = atoi(q); if (i < 0) i = nv + i + 1; if (i >= 1 && i <= nv) poly.push_back(i - 1); while (q < z && *q != ' ' && *q != '\t' && *q != '\r') q++; }
            for (size_t k = 1; k + 1 < poly.size(); k++) F[cur].push_back({poly[0], poly[k], poly[k + 1]});
        }
    }
    size_t tot = 0; for (auto& f : F) tot += f.size(); if (!tot) { err = "no faces in OBJ"; return false; }
    // one index per position, then the corners of a triangle name it, whatever its vertex numbers are
    std::vector<int> w(P.size() / 3); { std::unordered_map<std::string, int> W; W.reserve(w.size()); for (size_t i = 0; i < w.size(); i++) w[i] = W.emplace(std::string((const char*)&P[3 * i], 12), (int)i).first->second; }
    if (F.size() > 1) {
        std::vector<int> ord(F.size()); for (size_t i = 0; i < ord.size(); i++) ord[i] = (int)i; std::stable_sort(ord.begin(), ord.end(), [&](int a, int b) { return F[a].size() < F[b].size(); });
        struct H { size_t operator()(const std::array<int, 3>& t) const { return (size_t)t[0] * 73856093u ^ (size_t)t[1] * 19349663u ^ (size_t)t[2] * 83492791u; } }; std::unordered_set<std::array<int, 3>, H> seen; seen.reserve(tot);
        for (int g : ord) { auto& f = F[g]; std::vector<std::array<int, 3>> keep, mine; for (auto& t : f) { std::array<int, 3> k{w[t[0]], w[t[1]], w[t[2]]}; std::sort(k.begin(), k.end()); if (seen.count(k)) { twins++; continue; } keep.push_back(t); mine.push_back(k); } seen.insert(mine.begin(), mine.end()); f.swap(keep); }
    }
    for (size_t g = 0; g < F.size(); g++) { if (F[g].empty()) continue; ObjPart o; o.name = N[g]; std::unordered_map<int, uint32_t> M; for (auto& t : F[g]) for (int k : t) { int v = w[k]; auto i = M.emplace(v, (uint32_t)(o.pos.size() / 3)); if (i.second) for (int q = 0; q < 3; q++) o.pos.push_back(P[3 * v + q]); o.idx.push_back(i.first->second); } parts.push_back(std::move(o)); }
    return true;
}

// pieces of a triangle mesh that do not touch each other, largest first
std::vector<ObjPart> looseParts(const MeshData& m) {
    size_t n = m.pos.size() / 3; std::vector<int> w(n), u(n); std::unordered_map<std::string, int> W; W.reserve(n); for (size_t i = 0; i < n; i++) { w[i] = W.emplace(std::string((const char*)&m.pos[3 * i], 12), (int)i).first->second; u[i] = (int)i; }
    std::function<int(int)> find = [&](int a) { while (u[a] != a) a = u[a] = u[u[a]]; return a; }; for (size_t t = 0; t + 2 < m.idx.size(); t += 3) { int a = find(w[m.idx[t]]), b = find(w[m.idx[t + 1]]), c = find(w[m.idx[t + 2]]); u[b] = a; u[find(c)] = a; }
    std::map<int, ObjPart> R; std::map<int, std::unordered_map<int, uint32_t>> M; for (size_t t = 0; t + 2 < m.idx.size(); t += 3) { int r = find(w[m.idx[t]]); auto& o = R[r]; auto& q = M[r]; for (int k = 0; k < 3; k++) { int v = w[m.idx[t + k]]; auto i = q.emplace(v, (uint32_t)(o.pos.size() / 3)); if (i.second) for (int a = 0; a < 3; a++) o.pos.push_back(m.pos[3 * v + a]); o.idx.push_back(i.first->second); } }
    std::vector<ObjPart> out; for (auto& k : R) out.push_back(std::move(k.second)); std::sort(out.begin(), out.end(), [](const ObjPart& a, const ObjPart& b) { return a.idx.size() > b.idx.size(); }); return out;
}

std::shared_ptr<MeshData> meshFromArrays(std::vector<float> pos, std::vector<float> nrm, std::vector<uint32_t> idx) {
    auto m = std::make_shared<MeshData>();
    m->pos = std::move(pos); m->nrm = std::move(nrm); m->idx = std::move(idx);
    finalize(*m);
    return m;
}

bool writeStl(const std::string& path, const std::vector<std::shared_ptr<MeshData>>& meshes) {
    std::string out(80, '\0');
    std::string hdr = "4D CASE " C4D_VERSION " binary STL"; memcpy(&out[0], hdr.data(), hdr.size());
    uint32_t n = 0; for (auto& m : meshes) n += (uint32_t)(m->idx.size() / 3);
    out.append((const char*)&n, 4);
    for (auto& m : meshes) for (size_t t = 0; t + 2 < m->idx.size(); t += 3) {
        float v[12];
        const float* a = &m->pos[3 * m->idx[t]]; const float* b = &m->pos[3 * m->idx[t + 1]]; const float* c = &m->pos[3 * m->idx[t + 2]];
        float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2], vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
        float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx, l = std::sqrt(nx * nx + ny * ny + nz * nz); if (l > 0) { nx /= l; ny /= l; nz /= l; }
        v[0] = nx; v[1] = ny; v[2] = nz; memcpy(v + 3, a, 12); memcpy(v + 6, b, 12); memcpy(v + 9, c, 12);
        out.append((const char*)v, 48); out.append(2, '\0');
    }
    return writeFile(path, out);
}

bool writeObj(const std::string& path, const std::vector<std::shared_ptr<MeshData>>& meshes, const std::vector<std::string>& names) {
    std::ostringstream os;
    os << "# 4D CASE " C4D_VERSION "\n";
    size_t base = 1;
    for (size_t i = 0; i < meshes.size(); i++) {
        auto& m = *meshes[i];
        os << "o " << (i < names.size() ? names[i] : strf("body%zu", i)) << "\n";
        os.precision(9);   // every float digit: the vertices stay exactly where the tessellation put them
        for (size_t k = 0; k < m.pos.size(); k += 3) os << "v " << m.pos[k] << " " << m.pos[k + 1] << " " << m.pos[k + 2] << "\n";
        os.precision(6);
        for (size_t k = 0; k < m.nrm.size(); k += 3) os << "vn " << m.nrm[k] << " " << m.nrm[k + 1] << " " << m.nrm[k + 2] << "\n";
        for (size_t t = 0; t + 2 < m.idx.size(); t += 3) {
            size_t a = m.idx[t] + base, b = m.idx[t + 1] + base, c = m.idx[t + 2] + base;
            os << "f " << a << "//" << a << " " << b << "//" << b << " " << c << "//" << c << "\n";
        }
        base += m.pos.size() / 3;
    }
    return writeFile(path, os.str());
}

} // namespace io

std::string meshToBlob(const MeshData& m) {
    std::string s = "C3DM";
    uint32_t nv = (uint32_t)(m.pos.size() / 3), nt = (uint32_t)(m.idx.size() / 3);
    s.append((const char*)&nv, 4); s.append((const char*)&nt, 4);
    s.append((const char*)m.pos.data(), m.pos.size() * 4);
    s.append((const char*)m.idx.data(), m.idx.size() * 4);
    return s;
}

std::shared_ptr<MeshData> meshFromBlob(const std::string& s) {
    if (s.size() < 12 || s.compare(0, 4, "C3DM") != 0) return nullptr;
    uint32_t nv, nt; memcpy(&nv, s.data() + 4, 4); memcpy(&nt, s.data() + 8, 4);
    if (12 + (size_t)nv * 12 + (size_t)nt * 12 > s.size()) return nullptr;
    auto m = std::make_shared<MeshData>();
    m->pos.resize(nv * 3); memcpy(m->pos.data(), s.data() + 12, nv * 12);
    m->idx.resize(nt * 3); memcpy(m->idx.data(), s.data() + 12 + nv * 12, nt * 12);
    finalize(*m);
    return m;
}

TopoDS_Shape brepFromMesh(const MeshData& m) {
    BRepBuilderAPI_Sewing sew(1e-5);
    size_t nt = m.idx.size() / 3;
    if (nt > 200000) throw std::runtime_error("mesh too large to convert (>200k triangles)");
    for (size_t t = 0; t < nt; t++) {
        auto P = [&](uint32_t i) { return gp_Pnt(m.pos[3 * i], m.pos[3 * i + 1], m.pos[3 * i + 2]); };
        gp_Pnt a = P(m.idx[3 * t]), b = P(m.idx[3 * t + 1]), c = P(m.idx[3 * t + 2]);
        if (a.Distance(b) < 1e-9 || b.Distance(c) < 1e-9 || a.Distance(c) < 1e-9) continue;
        BRepBuilderAPI_MakePolygon poly(a, b, c, Standard_True);
        if (!poly.IsDone()) continue;
        BRepBuilderAPI_MakeFace mf(poly.Wire(), Standard_True);
        if (mf.IsDone()) sew.Add(mf.Face());
    }
    sew.Perform();
    TopoDS_Shape s = sew.SewedShape();
    for (TopExp_Explorer ex(s, TopAbs_SHELL); ex.More(); ex.Next()) {
        BRepBuilderAPI_MakeSolid ms(TopoDS::Shell(ex.Current()));
        if (ms.IsDone() && TopoDS::Shell(ex.Current()).Closed()) return ms.Solid();
    }
    return s;
}

} // namespace c4d
