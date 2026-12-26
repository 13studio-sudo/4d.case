// 4D CASE — FBX (binary + ASCII 7.x) and Blender .blend readers. See SceneIO.h.
#include "io/SceneIO.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <unordered_map>
#include "stb_image.h"   // stbi_zlib_decode_* (zlib / deflate)

namespace c4d {
namespace io {

// ------------------------------------------------------------------ 4x4 matrices (row major, column vectors)
struct M4 {
    double m[4][4];
    static M4 I() { M4 r{}; for (int i = 0; i < 4; i++) r.m[i][i] = 1; return r; }
    M4 operator*(const M4& b) const {
        M4 r{};
        for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { double s = 0; for (int k = 0; k < 4; k++) s += m[i][k] * b.m[k][j]; r.m[i][j] = s; }
        return r;
    }
    void apply(const double* v, double* o) const { for (int i = 0; i < 3; i++) o[i] = m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2] + m[i][3]; }
};
static M4 T(double x, double y, double z) { M4 r = M4::I(); r.m[0][3] = x; r.m[1][3] = y; r.m[2][3] = z; return r; }
static M4 S(double x, double y, double z) { M4 r = M4::I(); r.m[0][0] = x; r.m[1][1] = y; r.m[2][2] = z; return r; }
static M4 Rax(int ax, double deg) {
    double a = deg * 3.14159265358979323846 / 180, c = std::cos(a), s = std::sin(a);
    M4 r = M4::I();
    int i = (ax + 1) % 3, j = (ax + 2) % 3;
    r.m[i][i] = c; r.m[i][j] = -s; r.m[j][i] = s; r.m[j][j] = c;
    return r;
}
// euler angles applied in the order given ("XYZ": X first, then Y, then Z => Rz * Ry * Rx)
static M4 euler(const double* d, const char* order) {
    M4 r = M4::I();
    for (int k = 0; k < 3; k++) { int ax = order[k] - 'X'; r = Rax(ax, d[ax]) * r; }
    return r;
}
static M4 inv(const M4& a) {           // general 4x4 inverse (Gauss-Jordan)
    double t[4][8];
    for (int i = 0; i < 4; i++) for (int j = 0; j < 8; j++) t[i][j] = j < 4 ? a.m[i][j] : (j - 4 == i);
    for (int c = 0; c < 4; c++) {
        int p = c; for (int r = c + 1; r < 4; r++) if (std::fabs(t[r][c]) > std::fabs(t[p][c])) p = r;
        if (std::fabs(t[p][c]) < 1e-300) return M4::I();
        if (p != c) for (int j = 0; j < 8; j++) std::swap(t[p][j], t[c][j]);
        double d = t[c][c]; for (int j = 0; j < 8; j++) t[c][j] /= d;
        for (int r = 0; r < 4; r++) if (r != c) { double f = t[r][c]; if (f != 0) for (int j = 0; j < 8; j++) t[r][j] -= f * t[c][j]; }
    }
    M4 r; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) r.m[i][j] = t[i][j + 4];
    return r;
}

static void fan(const std::vector<uint32_t>& poly, std::vector<uint32_t>& idx) {
    for (size_t k = 1; k + 1 < poly.size(); k++) { idx.push_back(poly[0]); idx.push_back(poly[k]); idx.push_back(poly[k + 1]); }
}

// ================================================================== FBX
struct FProp {
    char t = 0;
    int64_t i = 0;
    double d = 0;
    std::string s;
    std::vector<double> ad;
    std::vector<int64_t> ai;
    double num() const { return (t == 'D' || t == 'F' || t == 'n') ? d : (double)i; }
    bool isNum() const { return t && strchr("YCILFDn", t); }
};
struct FNode {
    std::string name;
    std::vector<FProp> p;
    std::vector<FNode> k;
    const FNode* find(const char* n) const { for (auto& c : k) if (c.name == n) return &c; return nullptr; }
};

// ---------------- binary
struct FBin {
    const uint8_t* b; size_t n; size_t pos = 0; bool wide = false; std::string err;
    template <class X> X get() { X v{}; if (pos + sizeof(X) > n) { err = "truncated"; pos = n; return v; } memcpy(&v, b + pos, sizeof(X)); pos += sizeof(X); return v; }
    bool array(char t, FProp& p) {
        uint32_t len = get<uint32_t>(), enc = get<uint32_t>(), clen = get<uint32_t>();
        size_t es = (t == 'd' || t == 'l') ? 8 : (t == 'b') ? 1 : 4;
        if (pos + clen > n) { err = "truncated array"; return false; }
        std::string raw;
        const uint8_t* src = b + pos;
        if (enc == 1) {
            raw.resize((size_t)len * es);
            int got = len ? stbi_zlib_decode_buffer(&raw[0], (int)raw.size(), (const char*)src, (int)clen) : 0;
            if (got != (int)raw.size()) { err = "bad compressed array"; return false; }
            src = (const uint8_t*)raw.data();
        } else if ((size_t)clen < (size_t)len * es) { err = "short array"; return false; }
        pos += clen;
        if (t == 'd' || t == 'f') {
            p.t = 'd'; p.ad.resize(len);
            for (uint32_t k = 0; k < len; k++) { if (t == 'd') memcpy(&p.ad[k], src + 8 * k, 8); else { float f; memcpy(&f, src + 4 * k, 4); p.ad[k] = f; } }
        } else {
            p.t = 'l'; p.ai.resize(len);
            for (uint32_t k = 0; k < len; k++) {
                if (t == 'l') memcpy(&p.ai[k], src + 8 * k, 8);
                else if (t == 'i') { int32_t v; memcpy(&v, src + 4 * k, 4); p.ai[k] = v; }
                else p.ai[k] = src[k];
            }
        }
        return true;
    }
    bool node(FNode& out, bool& null) {
        uint64_t end, np, plen;
        if (wide) { end = get<uint64_t>(); np = get<uint64_t>(); plen = get<uint64_t>(); }
        else { end = get<uint32_t>(); np = get<uint32_t>(); plen = get<uint32_t>(); }
        uint8_t nl = get<uint8_t>();
        null = end == 0 && np == 0 && plen == 0 && nl == 0;
        if (null || !err.empty()) return err.empty();
        if (end > n || pos + nl > n) { err = "bad node"; return false; }
        out.name.assign((const char*)b + pos, nl); pos += nl;
        size_t pstart = pos;
        for (uint64_t i = 0; i < np && err.empty(); i++) {
            FProp p; char t = (char)get<uint8_t>();
            switch (t) {
                case 'Y': p.t = 'I'; p.i = get<int16_t>(); break;
                case 'C': p.t = 'I'; p.i = get<uint8_t>(); break;
                case 'I': p.t = 'I'; p.i = get<int32_t>(); break;
                case 'L': p.t = 'L'; p.i = get<int64_t>(); break;
                case 'F': p.t = 'D'; p.d = get<float>(); break;
                case 'D': p.t = 'D'; p.d = get<double>(); break;
                case 'S': case 'R': { uint32_t l = get<uint32_t>(); if (pos + l > n) { err = "bad string"; break; } p.t = 'S'; p.s.assign((const char*)b + pos, l); pos += l; break; }
                case 'f': case 'd': case 'l': case 'i': case 'b': if (!array(t, p)) return false; break;
                default: err = std::string("unknown property type ") + t; return false;
            }
            out.p.push_back(std::move(p));
        }
        pos = pstart + plen;
        while (pos < end && err.empty()) {
            FNode c; bool nul = false;
            if (!node(c, nul)) return false;
            if (nul) break;
            out.k.push_back(std::move(c));
        }
        pos = end;
        return err.empty();
    }
};

// ---------------- ASCII (FBX 7.x)
struct FAscii {
    const char* s; size_t n; size_t pos = 0; std::string err;
    void ws(bool nl) {
        while (pos < n) {
            char c = s[pos];
            if (c == ';') { while (pos < n && s[pos] != '\n') pos++; continue; }
            if (c == ' ' || c == '\t' || c == '\r' || (nl && c == '\n')) { pos++; continue; }
            break;
        }
    }
    bool ident(std::string& o) {
        size_t a = pos;
        while (pos < n && (isalnum((unsigned char)s[pos]) || s[pos] == '_' || s[pos] == '|' || s[pos] == '-' || s[pos] == '.')) pos++;
        o.assign(s + a, pos - a);
        return pos > a;
    }
    bool nodes(std::vector<FNode>& out, bool top) {
        for (;;) {
            ws(true);
            if (pos >= n) return top || (err = "unexpected end", false);
            if (s[pos] == '}') { if (top) { err = "unbalanced }"; return false; } pos++; return true; }
            FNode nd;
            if (!ident(nd.name) || pos >= n || s[pos] != ':') { err = "syntax error near byte " + std::to_string(pos); return false; }
            pos++;
            bool arr = nd.name == "a";
            FProp acc; acc.t = 'n';           // numbers of an "a:" array collected in one property
            for (;;) {
                ws(false);
                if (pos >= n) break;
                char c = s[pos];
                if (c == '\n' || c == '{' || c == '}') break;
                if (c == '*') { pos++; while (pos < n && isdigit((unsigned char)s[pos])) pos++; ws(false); continue; }
                if (c == ',') { pos++; ws(true); continue; }          // empty property ("Content: , "...")
                FProp p;
                if (c == '"') {
                    size_t e = pos + 1; while (e < n && s[e] != '"') e++;
                    p.t = 'S'; p.s.assign(s + pos + 1, e - pos - 1); pos = std::min(n, e + 1);
                } else if (c == '-' || c == '+' || c == '.' || isdigit((unsigned char)c)) {
                    const char* a0 = s + pos; char* e = nullptr;
                    double v = strtod(a0, &e);
                    if (e == a0) { err = "bad number"; return false; }
                    bool isint = true; for (const char* q = a0; q < e; q++) if (*q == '.' || *q == 'e' || *q == 'E') { isint = false; break; }
                    pos = e - s;
                    if (arr) acc.ad.push_back(v);
                    else if (isint) { p.t = 'L'; p.i = strtoll(a0, nullptr, 10); }   // exact 64-bit ids
                    else { p.t = 'D'; p.d = v; }
                } else {
                    std::string id; if (!ident(id)) { err = "bad token near byte " + std::to_string(pos); return false; }
                    p.t = 'S'; p.s = id;
                }
                if (p.t) nd.p.push_back(std::move(p));
                ws(false);
                if (pos < n && s[pos] == ',') { pos++; ws(true); continue; }
                break;
            }
            if (arr) { acc.t = 'd'; nd.p.push_back(std::move(acc)); }
            ws(false);
            if (pos < n && s[pos] == '{') { pos++; if (!nodes(nd.k, false)) return false; }
            out.push_back(std::move(nd));
        }
    }
};

static std::vector<double> numsOf(const FNode* nd) {
    std::vector<double> v;
    if (!nd) return v;
    for (auto& p : nd->p) {
        if (!p.ad.empty()) return p.ad;
        if (!p.ai.empty()) { v.assign(p.ai.begin(), p.ai.end()); return v; }
    }
    if (const FNode* a = nd->find("a")) return numsOf(a);
    for (auto& p : nd->p) if (p.isNum()) v.push_back(p.num());
    return v;
}
static std::vector<int64_t> intsOf(const FNode* nd) {
    std::vector<int64_t> v;
    if (!nd) return v;
    for (auto& p : nd->p) if (!p.ai.empty()) return p.ai;
    for (double d : numsOf(nd)) v.push_back((int64_t)std::llround(d));
    return v;
}

// Properties70 -> name: numbers / string
struct FProps {
    std::map<std::string, std::vector<double>> num;
    std::map<std::string, std::string> str;
    explicit FProps(const FNode* n) {
        const FNode* p = n ? n->find("Properties70") : nullptr;
        if (!p) return;
        for (auto& c : p->k) {
            if (c.name != "P" || c.p.empty()) continue;
            std::vector<double> v;
            for (size_t i = 4; i < c.p.size(); i++) if (c.p[i].isNum()) v.push_back(c.p[i].num()); else if (c.p[i].t == 'S') str[c.p[0].s] = c.p[i].s;
            num[c.p[0].s] = v;
        }
    }
    double get(const std::string& k, int i, double def) const { auto it = num.find(k); return it != num.end() && (int)it->second.size() > i ? it->second[i] : def; }
    void v3(const std::string& k, double* o, double def) const { for (int i = 0; i < 3; i++) o[i] = get(k, i, def); }
};

static std::string fbxName(const FNode& n) {
    std::string s = n.p.size() > 1 && n.p[1].t == 'S' ? n.p[1].s : "";
    size_t z = s.find(std::string("\x00\x01", 2));
    if (z != std::string::npos) s = s.substr(0, z);
    size_t c = s.find("::");
    if (c != std::string::npos) s = s.substr(c + 2);
    return s;
}

static M4 fbxLocal(const FProps& P) {
    double t[3], r[3], s[3], pre[3], post[3], rp[3], sp[3], ro[3], so[3];
    P.v3("Lcl Translation", t, 0); P.v3("Lcl Rotation", r, 0); P.v3("Lcl Scaling", s, 1);
    P.v3("PreRotation", pre, 0); P.v3("PostRotation", post, 0); P.v3("RotationPivot", rp, 0); P.v3("ScalingPivot", sp, 0);
    P.v3("RotationOffset", ro, 0); P.v3("ScalingOffset", so, 0);
    static const char* orders[] = {"XYZ", "XZY", "YZX", "YXZ", "ZXY", "ZYX", "XYZ"};
    int ord = (int)P.get("RotationOrder", 0, 0); if (ord < 0 || ord > 6) ord = 0;
    M4 R = euler(r, orders[ord]), Rpre = euler(pre, "XYZ"), Rpost = euler(post, "XYZ");
    return T(t[0], t[1], t[2]) * T(ro[0], ro[1], ro[2]) * T(rp[0], rp[1], rp[2]) * Rpre * R * inv(Rpost) * T(-rp[0], -rp[1], -rp[2]) *
           T(so[0], so[1], so[2]) * T(sp[0], sp[1], sp[2]) * S(s[0], s[1], s[2]) * T(-sp[0], -sp[1], -sp[2]);
}

bool readFbx(const std::string& data, std::vector<SceneMesh>& out, SceneInfo& info, std::string& err) {
    std::vector<FNode> top;
    static const char magic[] = "Kaydara FBX Binary  ";
    if (data.size() > 27 && memcmp(data.data(), magic, 20) == 0) {
        FBin r{(const uint8_t*)data.data(), data.size()};
        uint32_t ver; memcpy(&ver, data.data() + 23, 4);
        r.wide = ver >= 7500; r.pos = 27;
        while (r.pos < r.n) {
            FNode nd; bool null = false;
            if (!r.node(nd, null)) { err = "FBX: " + r.err; return false; }
            if (null) break;
            top.push_back(std::move(nd));
        }
    } else {
        if (data.find("FBXHeaderExtension") == std::string::npos) { err = "not an FBX file"; return false; }
        if (data.find("FBXVersion: 6") != std::string::npos || data.find("FBXVersion: 5") != std::string::npos) {
            err = "ASCII FBX 6 or older: re-export as FBX 2013 or newer (binary or ASCII 7.x)"; return false;
        }
        FAscii a{data.data(), data.size()};
        if (!a.nodes(top, true)) { err = "FBX ASCII: " + a.err; return false; }
    }
    const FNode *objects = nullptr, *conns = nullptr, *gs = nullptr;
    for (auto& n : top) { if (n.name == "Objects") objects = &n; else if (n.name == "Connections") conns = &n; else if (n.name == "GlobalSettings") gs = &n; }
    if (!objects) { err = "FBX has no Objects"; return false; }
    // axes and units
    FProps G(gs);
    int up = (int)G.get("UpAxis", 0, 1), ups = (int)G.get("UpAxisSign", 0, 1), fr = (int)G.get("FrontAxis", 0, 2), frs = (int)G.get("FrontAxisSign", 0, 1);
    int co = (int)G.get("CoordAxis", 0, 0), cos_ = (int)G.get("CoordAxisSign", 0, 1);
    double unit = G.get("UnitScaleFactor", 0, 1.0);          // centimetres per file unit
    if (up < 0 || up > 2) up = 1;
    if (fr < 0 || fr > 2) fr = 2;
    if (co < 0 || co > 2) co = 0;
    if (up == fr || up == co || fr == co) { up = 1; fr = 2; co = 0; ups = frs = cos_ = 1; }
    // ours: X = right (coord axis), Y = -front, Z = up
    double A[3][3] = {{0}};
    A[0][co] = cos_; A[1][fr] = -frs; A[2][up] = ups;
    double det = A[0][0] * (A[1][1] * A[2][2] - A[1][2] * A[2][1]) - A[0][1] * (A[1][0] * A[2][2] - A[1][2] * A[2][0]) + A[0][2] * (A[1][0] * A[2][1] - A[1][1] * A[2][0]);
    if (det < 0) for (int j = 0; j < 3; j++) A[1][j] = -A[1][j];
    double mm = unit * 10.0;
    M4 conv = M4::I();
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) conv.m[i][j] = A[i][j] * mm;
    char unitTxt[64]; snprintf(unitTxt, sizeof unitTxt, "%g mm per unit", mm);
    info.units = unitTxt; info.unitMM = mm; info.up = std::string(1, char('X' + up));
    // objects
    std::unordered_map<int64_t, const FNode*> geo, model;
    for (auto& o : objects->k) {
        if (o.p.empty()) continue;
        int64_t id = o.p[0].i;
        if (o.name == "Geometry" && o.p.size() > 2 && o.p[2].s == "Mesh") geo[id] = &o;
        else if (o.name == "Model") model[id] = &o;
    }
    std::unordered_map<int64_t, int64_t> parent;                // model -> parent model
    std::vector<std::pair<int64_t, int64_t>> geoModel;          // geometry -> model
    if (conns) for (auto& c : conns->k) {
        if (c.name != "C" || c.p.size() < 3 || c.p[0].s != "OO") continue;
        int64_t ch = c.p[1].i, pa = c.p[2].i;
        if (geo.count(ch) && model.count(pa)) geoModel.push_back({ch, pa});
        else if (model.count(ch) && model.count(pa)) parent[ch] = pa;
    }
    std::unordered_map<int64_t, M4> world;
    std::function<M4(int64_t, int)> W = [&](int64_t id, int depth) -> M4 {
        auto it = world.find(id); if (it != world.end()) return it->second;
        M4 l = fbxLocal(FProps(model[id]));
        auto p = parent.find(id);
        M4 w = (p != parent.end() && depth < 256) ? W(p->second, depth + 1) * l : l;
        world[id] = w; return w;
    };
    std::map<std::string, int> seen;
    for (auto& gm : geoModel) {
        const FNode* g = geo[gm.first];
        const FNode* m = model[gm.second];
        std::vector<double> V = numsOf(g->find("Vertices"));
        std::vector<int64_t> PI = intsOf(g->find("PolygonVertexIndex"));
        if (V.size() < 9 || PI.size() < 3) continue;
        FProps MP(m);
        double gt[3], gr[3], gsc[3];
        MP.v3("GeometricTranslation", gt, 0); MP.v3("GeometricRotation", gr, 0); MP.v3("GeometricScaling", gsc, 1);
        M4 X = conv * W(gm.second, 0) * T(gt[0], gt[1], gt[2]) * euler(gr, "XYZ") * S(gsc[0], gsc[1], gsc[2]);
        SceneMesh sm;
        sm.name = fbxName(*m); if (sm.name.empty()) sm.name = fbxName(*g);
        if (sm.name.empty()) sm.name = "Mesh";
        if (seen[sm.name]++) sm.name += " " + std::to_string(seen[sm.name]);
        size_t nv = V.size() / 3;
        sm.pos.resize(nv * 3);
        for (size_t i = 0; i < nv; i++) { double o[3]; X.apply(&V[3 * i], o); for (int k = 0; k < 3; k++) sm.pos[3 * i + k] = (float)o[k]; }
        // mirrored transforms flip the winding
        double d3 = X.m[0][0] * (X.m[1][1] * X.m[2][2] - X.m[1][2] * X.m[2][1]) - X.m[0][1] * (X.m[1][0] * X.m[2][2] - X.m[1][2] * X.m[2][0]) + X.m[0][2] * (X.m[1][0] * X.m[2][1] - X.m[1][1] * X.m[2][0]);
        std::vector<uint32_t> poly;
        for (int64_t q : PI) {
            bool last = q < 0; int64_t v = last ? ~q : q;
            if (v >= 0 && (size_t)v < nv) poly.push_back((uint32_t)v);
            if (last) { if (d3 < 0) std::reverse(poly.begin(), poly.end()); fan(poly, sm.idx); poly.clear(); }
        }
        if (!sm.idx.empty()) out.push_back(std::move(sm));
    }
    info.skipped = (int)model.size() - (int)geoModel.size();
    if (info.skipped < 0) info.skipped = 0;
    if (out.empty()) { err = "FBX contains no meshes"; return false; }
    return true;
}

// ================================================================== Blender .blend
struct Blend {
    const uint8_t* b = nullptr; size_t n = 0; int ps = 8; bool le = true; int version = 0; bool large = false;
    struct Block { uint32_t code; int64_t len; uint64_t old; int sdna; int64_t nr; size_t off; };
    std::vector<Block> blocks;
    std::unordered_map<uint64_t, size_t> byOld;
    std::vector<std::string> names, types;
    std::vector<int> tlen;
    struct Field { std::string type, name, key; int off, size; bool ptr; int arr; };
    struct Struct { std::string type; int size; std::vector<Field> f; std::unordered_map<std::string, int> idx; };
    std::vector<Struct> st;
    std::unordered_map<std::string, int> stIdx;

    template <class X> X rd(size_t o) const { X v{}; if (o + sizeof(X) <= n) memcpy(&v, b + o, sizeof(X)); return v; }
    uint64_t ptr(size_t o) const { return ps == 8 ? rd<uint64_t>(o) : rd<uint32_t>(o); }
    const Field* field(const std::string& s, const std::string& k) const {
        auto it = stIdx.find(s); if (it == stIdx.end()) return nullptr;
        auto& S_ = st[it->second]; auto f = S_.idx.find(k); return f == S_.idx.end() ? nullptr : &S_.f[f->second];
    }
    bool has(const std::string& s, const std::string& k) const { return field(s, k) != nullptr; }
    size_t at(size_t base, const std::string& s, const std::string& k) const { const Field* f = field(s, k); return f ? base + f->off : (size_t)-1; }
    int i32(size_t base, const std::string& s, const std::string& k, int def = 0) const {
        const Field* f = field(s, k); if (!f) return def;
        if (f->size == 2) return rd<int16_t>(base + f->off);
        if (f->size == 1) return rd<int8_t>(base + f->off);
        return rd<int32_t>(base + f->off);
    }
    uint64_t p(size_t base, const std::string& s, const std::string& k) const { const Field* f = field(s, k); return f && f->ptr ? ptr(base + f->off) : 0; }
    const Block* blk(uint64_t old) const { auto it = byOld.find(old); return it == byOld.end() ? nullptr : &blocks[it->second]; }
    std::string idName(size_t base) const {
        size_t o = at(base, "ID", "name"); if (o == (size_t)-1) return "";
        std::string s; for (size_t i = o + 2; i < o + 66 && i < n && b[i]; i++) s += (char)b[i];   // skip the 2-letter ID code
        return s;
    }
    void floats(size_t o, int cnt, double* out) const { for (int i = 0; i < cnt; i++) out[i] = rd<float>(o + 4 * i); }

    bool parse(std::string& err) {
        if (n < 12 || memcmp(b, "BLENDER", 7) != 0) { err = "not a .blend file"; return false; }
        size_t off;
        if (b[7] == '-' || b[7] == '_') {                 // classic 12-byte header
            ps = b[7] == '-' ? 8 : 4; le = b[8] == 'v'; version = atoi(std::string((const char*)b + 9, 3).c_str()); off = 12;
        } else {                                           // Blender 5.0+: "BLENDER17-01v0500"
            int hs = atoi(std::string((const char*)b + 7, 2).c_str());
            int fmt = atoi(std::string((const char*)b + 10, 2).c_str());
            if (hs < 17 || n < (size_t)hs) { err = "unknown .blend header"; return false; }
            ps = 8; le = b[12] == 'v'; version = atoi(std::string((const char*)b + 13, 4).c_str()); off = hs;
            large = fmt >= 1;
        }
        if (!le) { err = "big-endian .blend files are not supported"; return false; }
        while (off + 8 < n) {
            Block k{};
            k.code = rd<uint32_t>(off);
            size_t h;
            if (large) {                                   // code, sdna, old (8), len (8), nr (8)
                k.sdna = rd<int32_t>(off + 4); k.old = rd<uint64_t>(off + 8); k.len = rd<int64_t>(off + 16); k.nr = rd<int64_t>(off + 24); h = 32;
            } else {
                k.len = rd<int32_t>(off + 4); k.old = ptr(off + 8); k.sdna = rd<int32_t>(off + 8 + ps); k.nr = rd<int32_t>(off + 12 + ps); h = 16 + ps;
            }
            if (k.len < 0 || off + h + (size_t)k.len > n) break;
            k.off = off + h;
            blocks.push_back(k);
            if (k.old) byOld.emplace(k.old, blocks.size() - 1);
            off += h + (size_t)k.len;
            if (memcmp(&k.code, "ENDB", 4) == 0) break;
        }
        const Block* dna = nullptr;
        for (auto& k : blocks) if (memcmp(&k.code, "DNA1", 4) == 0) dna = &k;
        if (!dna) { err = ".blend has no DNA block"; return false; }
        size_t q = dna->off, e = dna->off + dna->len;
        auto tag = [&](const char* t) { if (q + 4 > e || memcmp(b + q, t, 4) != 0) return false; q += 4; return true; };
        auto align = [&] { q = (q + 3) & ~(size_t)3; };
        auto strs = [&](std::vector<std::string>& v) {
            int cnt = rd<int32_t>(q); q += 4;
            for (int i = 0; i < cnt && q < e; i++) { size_t a = q; while (q < e && b[q]) q++; v.emplace_back((const char*)b + a, q - a); q++; }
        };
        if (!tag("SDNA") || !tag("NAME")) { err = "bad DNA"; return false; }
        strs(names); align();
        if (!tag("TYPE")) { err = "bad DNA types"; return false; }
        strs(types); align();
        if (!tag("TLEN")) { err = "bad DNA lengths"; return false; }
        for (size_t i = 0; i < types.size(); i++) tlen.push_back(rd<int16_t>(q + 2 * i));
        q += 2 * types.size(); align();
        if (!tag("STRC")) { err = "bad DNA structs"; return false; }
        int ns = rd<int32_t>(q); q += 4;
        for (int i = 0; i < ns && q < e; i++) {
            Struct S_; int t = rd<int16_t>(q), nf = rd<int16_t>(q + 2); q += 4;
            S_.type = types[t]; S_.size = tlen[t];
            int o = 0;
            for (int j = 0; j < nf; j++) {
                int ft = rd<int16_t>(q), fn = rd<int16_t>(q + 2); q += 4;
                Field f; f.type = types[ft]; f.name = names[fn];
                f.ptr = f.name[0] == '*' || f.name.compare(0, 2, "(*") == 0;
                int mult = 1; size_t br = 0;
                while ((br = f.name.find('[', br)) != std::string::npos) { mult *= atoi(f.name.c_str() + br + 1); br++; }
                f.arr = mult;
                f.size = (f.ptr ? ps : tlen[ft]) * mult;
                std::string k = f.name; k = k.substr(0, k.find('['));
                k.erase(std::remove_if(k.begin(), k.end(), [](char c) { return c == '*' || c == '(' || c == ')'; }), k.end());
                f.key = k; f.off = o; o += f.size;
                S_.idx[k] = (int)S_.f.size(); S_.f.push_back(f);
            }
            stIdx[S_.type] = (int)st.size(); st.push_back(std::move(S_));
        }
        return true;
    }
    // CustomData layer data block by layer name
    const Block* layer(size_t meshBase, const char* cd, const char* lname) const {
        size_t cb = at(meshBase, "Mesh", cd); if (cb == (size_t)-1) return nullptr;
        uint64_t lp = p(cb, "CustomData", "layers"); int tot = i32(cb, "CustomData", "totlayer");
        const Block* L = blk(lp); if (!L) return nullptr;
        auto it = stIdx.find("CustomDataLayer"); if (it == stIdx.end()) return nullptr;
        int ls = st[it->second].size;
        for (int i = 0; i < tot; i++) {
            size_t lb = L->off + (size_t)i * ls;
            size_t no = at(lb, "CustomDataLayer", "name");
            std::string nm; for (size_t k = no; k < no + 64 && k < n && b[k]; k++) nm += (char)b[k];
            if (nm == lname) return blk(p(lb, "CustomDataLayer", "data"));
        }
        return nullptr;
    }
};

static M4 quatM(const double* q) {    // w x y z
    double w = q[0], x = q[1], y = q[2], z = q[3], l = std::sqrt(w * w + x * x + y * y + z * z);
    if (l < 1e-12) return M4::I();
    w /= l; x /= l; y /= l; z /= l;
    M4 r = M4::I();
    r.m[0][0] = 1 - 2 * (y * y + z * z); r.m[0][1] = 2 * (x * y - w * z); r.m[0][2] = 2 * (x * z + w * y);
    r.m[1][0] = 2 * (x * y + w * z); r.m[1][1] = 1 - 2 * (x * x + z * z); r.m[1][2] = 2 * (y * z - w * x);
    r.m[2][0] = 2 * (x * z - w * y); r.m[2][1] = 2 * (y * z + w * x); r.m[2][2] = 1 - 2 * (x * x + y * y);
    return r;
}

bool readBlend(const std::string& data, std::vector<SceneMesh>& out, SceneInfo& info, std::string& err) {
    std::string inflated;
    const std::string* src = &data;
    if (data.size() > 4 && (uint8_t)data[0] == 0x28 && (uint8_t)data[1] == 0xB5 && (uint8_t)data[2] == 0x2F && (uint8_t)data[3] == 0xFD) {
        err = "this .blend is saved compressed (Zstandard): in Blender use File > Save As with 'Compress' off, then import it"; return false;
    }
    if (data.size() > 18 && (uint8_t)data[0] == 0x1F && (uint8_t)data[1] == 0x8B) {      // gzip (Blender 2.x 'Compress')
        size_t o = 10; uint8_t fl = (uint8_t)data[3];
        if (fl & 4) { o += 2 + ((uint8_t)data[o] | ((uint8_t)data[o + 1] << 8)); }
        if (fl & 8) { while (o < data.size() && data[o]) o++; o++; }
        if (fl & 16) { while (o < data.size() && data[o]) o++; o++; }
        if (fl & 2) o += 2;
        int len = 0;
        char* r = stbi_zlib_decode_malloc_guesssize_headerflag(data.data() + o, (int)(data.size() - o), (int)data.size() * 4, &len, 0);
        if (!r) { err = "cannot decompress .blend"; return false; }
        inflated.assign(r, len); free(r); src = &inflated;
    }
    Blend B; B.b = (const uint8_t*)src->data(); B.n = src->size();
    if (!B.parse(err)) return false;
    info.units = "1000 mm per unit (Blender meters)"; info.unitMM = 1000; info.up = "Z";
    // world matrices
    std::unordered_map<size_t, M4> worldCache;
    std::function<M4(size_t, int)> world = [&](size_t ob, int depth) -> M4 {
        auto it = worldCache.find(ob); if (it != worldCache.end()) return it->second;
        M4 w = M4::I();
        const char* saved = B.has("Object", "obmat") ? "obmat" : B.has("Object", "object_to_world") ? "object_to_world" : nullptr;
        if (saved && B.field("Object", saved)->size >= 64) {
            double f[16]; B.floats(B.at(ob, "Object", saved), 16, f);
            for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) w.m[i][j] = f[4 * j + i];   // float[4][4] column-major
        } else {                                       // 4.2+: compose loc / rot / scale, parent * parentinv * local
            double loc[3] = {0, 0, 0}, dl[3] = {0, 0, 0}, sz[3] = {1, 1, 1}, ds[3] = {1, 1, 1}, rot[3] = {0, 0, 0}, dr[3] = {0, 0, 0}, q[4] = {1, 0, 0, 0}, dq[4] = {1, 0, 0, 0};
            auto f3 = [&](const char* k, double* o, int c) { size_t a = B.at(ob, "Object", k); if (a != (size_t)-1) B.floats(a, c, o); };
            f3("loc", loc, 3); f3("dloc", dl, 3); f3("scale", sz, 3); f3("size", sz, 3); f3("dscale", ds, 3); f3("rot", rot, 3); f3("drot", dr, 3); f3("quat", q, 4); f3("dquat", dq, 4);
            int rm = B.i32(ob, "Object", "rotmode", 1);
            static const char* ord[] = {"XYZ", "XYZ", "XZY", "YXZ", "YZX", "ZXY", "ZYX"};
            for (double* a : {rot, dr}) for (int k = 0; k < 3; k++) a[k] *= 180.0 / 3.14159265358979323846;
            M4 R = rm == 0 ? quatM(dq) * quatM(q) : (rm >= 1 && rm <= 6) ? euler(dr, ord[rm]) * euler(rot, ord[rm]) : M4::I();
            M4 l = T(loc[0] + dl[0], loc[1] + dl[1], loc[2] + dl[2]) * R * S(sz[0] * ds[0], sz[1] * ds[1], sz[2] * ds[2]);
            uint64_t par = B.p(ob, "Object", "parent");
            const Blend::Block* pb = par ? B.blk(par) : nullptr;
            if (pb && depth < 64) {
                M4 pi = M4::I();
                if (B.has("Object", "parentinv")) { double f[16]; B.floats(B.at(ob, "Object", "parentinv"), 16, f); for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) pi.m[i][j] = f[4 * j + i]; }
                w = world(pb->off, depth + 1) * pi * l;
            } else w = l;
        }
        worldCache[ob] = w; return w;
    };
    std::map<std::string, int> seen;
    std::string mods;
    int skipped = 0;
    for (auto& k : B.blocks) {
        if (memcmp(&k.code, "OB\0\0", 4) != 0) continue;
        size_t ob = k.off;
        int type = B.i32(ob, "Object", "type");
        if (type != 1) { skipped++; continue; }                       // OB_MESH
        const Blend::Block* me = B.blk(B.p(ob, "Object", "data"));
        if (!me || memcmp(&me->code, "ME\0\0", 4) != 0) { skipped++; continue; }
        size_t mb = me->off;
        auto cnt = [&](const char* a, const char* b2) { return B.has("Mesh", a) ? B.i32(mb, "Mesh", a) : B.i32(mb, "Mesh", b2); };
        int nv = cnt("totvert", "verts_num"), np = cnt("totpoly", "faces_num"), nl = cnt("totloop", "corners_num");
        if (nv <= 0 || np <= 0) { skipped++; continue; }
        // positions
        std::vector<double> P((size_t)nv * 3);
        const Blend::Block* vb = B.has("Mesh", "mvert") ? B.blk(B.p(mb, "Mesh", "mvert")) : nullptr;
        if (vb) {
            int vs = B.st[B.stIdx["MVert"]].size; size_t co = B.field("MVert", "co")->off;
            for (int i = 0; i < nv; i++) B.floats(vb->off + (size_t)i * vs + co, 3, &P[3 * i]);
        } else if ((vb = B.layer(mb, "vdata", "position")) || (vb = B.layer(mb, "vert_data", "position"))) {
            for (int i = 0; i < nv * 3; i++) P[i] = B.rd<float>(vb->off + 4 * (size_t)i);
        } else { skipped++; continue; }
        // faces: loop start / count, corner -> vertex
        std::vector<int> fs, fc, cv;
        const Blend::Block* pb = B.has("Mesh", "mpoly") ? B.blk(B.p(mb, "Mesh", "mpoly")) : nullptr;
        if (pb) {
            int sz = B.st[B.stIdx["MPoly"]].size; size_t ls = B.field("MPoly", "loopstart")->off, tl = B.field("MPoly", "totloop")->off;
            for (int i = 0; i < np; i++) { fs.push_back(B.rd<int32_t>(pb->off + (size_t)i * sz + ls)); fc.push_back(B.rd<int32_t>(pb->off + (size_t)i * sz + tl)); }
        } else {
            const char* key = B.has("Mesh", "face_offset_indices") ? "face_offset_indices" : "poly_offset_indices";
            const Blend::Block* ob2 = B.blk(B.p(mb, "Mesh", key));
            if (!ob2) { skipped++; continue; }
            for (int i = 0; i < np; i++) { int a = B.rd<int32_t>(ob2->off + 4 * (size_t)i), c = B.rd<int32_t>(ob2->off + 4 * (size_t)(i + 1)); fs.push_back(a); fc.push_back(c - a); }
        }
        const Blend::Block* lb = B.has("Mesh", "mloop") ? B.blk(B.p(mb, "Mesh", "mloop")) : nullptr;
        if (lb) {
            int sz = B.st[B.stIdx["MLoop"]].size; size_t vo = B.field("MLoop", "v")->off;
            for (int i = 0; i < nl; i++) cv.push_back(B.rd<int32_t>(lb->off + (size_t)i * sz + vo));
        } else if ((lb = B.layer(mb, "ldata", ".corner_vert")) || (lb = B.layer(mb, "corner_data", ".corner_vert"))) {
            for (int i = 0; i < nl; i++) cv.push_back(B.rd<int32_t>(lb->off + 4 * (size_t)i));
        } else { skipped++; continue; }
        // modifiers: mirror is applied, others noted
        std::vector<int> mirrorAxes;
        uint64_t mp = B.p(ob, "Object", "modifiers");
        for (int guard = 0; mp && guard < 64; guard++) {
            const Blend::Block* m = B.blk(mp); if (!m) break;
            const std::string& sn = B.st[m->sdna].type;
            if (sn == "MirrorModifierData") {
                int fl = B.i32(m->off, "MirrorModifierData", "flag");
                for (int a = 0; a < 3; a++) if (fl & (1 << (3 + a))) mirrorAxes.push_back(a);
                if (mirrorAxes.empty()) { int ax = B.i32(m->off, "MirrorModifierData", "axis"); mirrorAxes.push_back(ax >= 0 && ax < 3 ? ax : 0); }
            } else if (mods.find(sn) == std::string::npos) mods += (mods.empty() ? "" : ", ") + sn.substr(0, sn.find("ModifierData"));
            mp = B.ptr(m->off);                                       // ModifierData.next
        }
        M4 X = S(1000, 1000, 1000) * world(ob, 0);
        SceneMesh sm;
        sm.name = B.idName(ob); if (sm.name.empty()) sm.name = "Mesh";
        if (seen[sm.name]++) sm.name += " " + std::to_string(seen[sm.name]);
        std::vector<double> Pall = P;
        int copies = 1;
        for (int ax : mirrorAxes) {                                   // mirror in object space, about its origin
            size_t cur = Pall.size();
            for (size_t i = 0; i < cur; i += 3) { double v[3] = {Pall[i], Pall[i + 1], Pall[i + 2]}; v[ax] = -v[ax]; Pall.insert(Pall.end(), v, v + 3); }
            copies *= 2;
        }
        sm.pos.resize(Pall.size());
        for (size_t i = 0; i < Pall.size(); i += 3) { double o[3]; X.apply(&Pall[i], o); for (int c = 0; c < 3; c++) sm.pos[i + c] = (float)o[c]; }
        double d3 = X.m[0][0] * (X.m[1][1] * X.m[2][2] - X.m[1][2] * X.m[2][1]) - X.m[0][1] * (X.m[1][0] * X.m[2][2] - X.m[1][2] * X.m[2][0]) + X.m[0][2] * (X.m[1][0] * X.m[2][1] - X.m[1][1] * X.m[2][0]);
        for (int c = 0; c < copies; c++) {
            int flips = 0; for (size_t a = 0; a < mirrorAxes.size(); a++) if (c & (1 << a)) flips++;
            // copy index c: which mirror steps it came from (binary digits), each flips the winding
            bool rev = ((flips & 1) != 0) != (d3 < 0);
            std::vector<uint32_t> poly;
            for (int f = 0; f < np; f++) {
                poly.clear();
                for (int j = 0; j < fc[f]; j++) { int li = fs[f] + j; if (li >= 0 && li < (int)cv.size() && cv[li] >= 0 && cv[li] < nv) poly.push_back((uint32_t)(cv[li] + c * nv)); }
                if (rev) std::reverse(poly.begin(), poly.end());
                fan(poly, sm.idx);
            }
        }
        if (!sm.idx.empty()) out.push_back(std::move(sm));
    }
    info.skipped = skipped;
    if (!mods.empty()) info.note = "modifiers not applied: " + mods;
    if (out.empty()) { err = ".blend contains no mesh objects"; return false; }
    return true;
}

// ================================================================== crease normals
void creaseNormals(const std::vector<float>& pos, const std::vector<uint32_t>& idx, float deg,
                   std::vector<float>& opos, std::vector<float>& onrm, std::vector<uint32_t>& oidx) {
    size_t nt = idx.size() / 3, nv = pos.size() / 3;
    std::vector<float> fn(nt * 3);
    for (size_t t = 0; t < nt; t++) {
        const float *a = &pos[3 * idx[3 * t]], *b = &pos[3 * idx[3 * t + 1]], *c = &pos[3 * idx[3 * t + 2]];
        float u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        float n[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
        float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        for (int k = 0; k < 3; k++) fn[3 * t + k] = l > 0 ? n[k] / l : 0;
    }
    // vertex -> incident triangles (CSR)
    std::vector<uint32_t> start(nv + 1, 0), list(idx.size());
    for (uint32_t v : idx) start[v + 1]++;
    for (size_t i = 0; i < nv; i++) start[i + 1] += start[i];
    std::vector<uint32_t> fill(start.begin(), start.end() - 1);
    for (size_t c = 0; c < idx.size(); c++) list[fill[idx[c]]++] = (uint32_t)(c / 3);
    float cs = std::cos(deg * 3.14159265f / 180);
    opos.clear(); onrm.clear(); oidx.assign(idx.size(), 0);
    opos.reserve(pos.size() * 2); onrm.reserve(pos.size() * 2);
    // per vertex: group incident faces into smoothing clusters (seeded by each face, faces within the crease angle)
    std::vector<int> cl;
    for (size_t v = 0; v < nv; v++) {
        uint32_t a = start[v], e = start[v + 1];
        size_t m = e - a; if (!m) continue;
        cl.assign(m, -1);
        std::vector<std::array<float, 3>> cn;
        for (size_t i = 0; i < m; i++) {
            uint32_t t = list[a + i];
            int found = -1;
            for (size_t g = 0; g < cn.size(); g++) {
                float l = std::sqrt(cn[g][0] * cn[g][0] + cn[g][1] * cn[g][1] + cn[g][2] * cn[g][2]);
                if (l > 0 && (cn[g][0] * fn[3 * t] + cn[g][1] * fn[3 * t + 1] + cn[g][2] * fn[3 * t + 2]) / l >= cs) { found = (int)g; break; }
            }
            if (found < 0) { found = (int)cn.size(); cn.push_back({0, 0, 0}); }
            for (int k = 0; k < 3; k++) cn[found][k] += fn[3 * t + k];
            cl[i] = found;
        }
        uint32_t base = (uint32_t)(opos.size() / 3);
        for (auto& g : cn) {
            float l = std::sqrt(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]);
            for (int k = 0; k < 3; k++) { opos.push_back(pos[3 * v + k]); onrm.push_back(l > 0 ? g[k] / l : 0); }
        }
        for (size_t i = 0; i < m; i++) {
            uint32_t t = list[a + i];
            for (int c = 0; c < 3; c++) if (idx[3 * t + c] == v) oidx[3 * t + c] = base + cl[i];
        }
    }
}

} // namespace io
} // namespace c4d
