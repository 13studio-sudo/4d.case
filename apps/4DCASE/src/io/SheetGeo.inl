// part of Sheet.cpp: small maths, body geometry, the sheet with its primitives, TrueType widths
const double PI = 3.14159265358979323846;
struct V3 { double x = 0, y = 0, z = 0; };
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double len(V3 a) { return std::sqrt(dot(a, a)); }
V3 unit(V3 a) { double l = len(a); return l > 1e-15 ? a * (1 / l) : V3{0, 0, 1}; }
struct P2 { double x = 0, y = 0; };
double dist(P2 a, P2 b) { return std::hypot(a.x - b.x, a.y - b.y); }

V3 v3(const json& j) { if (!j.is_array() || j.size() != 3) throw std::runtime_error("a point needs [x,y,z]: " + j.dump()); return {j[0].get<double>(), j[1].get<double>(), j[2].get<double>()}; }
P2 p2(const json& j) { if (!j.is_array() || j.size() < 2) throw std::runtime_error("a sheet position needs [x,y]: " + j.dump()); return {j[0].get<double>(), j[1].get<double>()}; }
template <class T> T get(const json& j, const char* k, T d) { auto i = j.find(k); return i == j.end() || i->is_null() ? d : i->get<T>(); }
std::string gets(const json& j, const char* k, const char* d = "") { return get<std::string>(j, k, d); }

bool glob(const char* p, const char* s) {
    for (; *p; p++, s++) {
        if (*p == '*') { while (*p == '*') p++; if (!*p) return true; for (; *s; s++) if (glob(p, s)) return true; return false; }
        if (!*s || (*p != '?' && tolower((unsigned char)*p) != tolower((unsigned char)*s))) return false;
    }
    return !*s;
}
bool listed(const json& j, const char* key, const std::string& name) {
    auto i = j.find(key);
    if (i == j.end() || i->is_null()) return false;
    if (i->is_string()) return glob(i->get<std::string>().c_str(), name.c_str());
    for (auto& g : *i) if (glob(g.get<std::string>().c_str(), name.c_str())) return true;
    return false;
}

// ---------------------------------------------------------------- geometry of a body
struct EdgeLine { std::vector<V3> p; bool smooth = false; std::vector<V3> n; TopoDS_Edge edge; std::vector<double> t; };   // n: normals along a tangent edge
struct AxisInfo { V3 p, d; double r = 0, a = 1e300, b = -1e300; bool full = false; };   // round face: axis, largest radius, extent a..b along d
struct Geo {
    std::vector<V3> v, n; std::vector<std::array<int, 3>> t; std::vector<char> flat;   // flat: triangle of a plane face
    std::vector<EdgeLine> e; std::vector<AxisInfo> ax;
    V3 lo{1e300, 1e300, 1e300}, hi{-1e300, -1e300, -1e300}; double defl = 1e300;
};

void bound(Geo& g) {
    for (auto& p : g.v) {
        g.lo = {std::min(g.lo.x, p.x), std::min(g.lo.y, p.y), std::min(g.lo.z, p.z)};
        g.hi = {std::max(g.hi.x, p.x), std::max(g.hi.y, p.y), std::max(g.hi.z, p.z)};
    }
}

V3 faceNormal(const TopoDS_Edge& e, const TopoDS_Face& f, double k, bool& ok) {
    double a, b; ok = false;
    Handle(Geom2d_Curve) c = BRep_Tool::CurveOnSurface(e, f, a, b);
    if (c.IsNull()) return {};
    gp_Pnt2d u = c->Value(a + (b - a) * k);
    BRepAdaptor_Surface s(f, Standard_False); gp_Pnt p; gp_Vec du, dv;
    s.D1(u.X(), u.Y(), p, du, dv);
    gp_Vec n = du.Crossed(dv);
    if (n.Magnitude() < 1e-12) return {};
    ok = true;
    V3 r = unit({n.X(), n.Y(), n.Z()});
    return f.Orientation() == TopAbs_REVERSED ? r * -1 : r;
}

Geo buildShape(const TopoDS_Shape& s, double defl, double ang) {
    Geo g; g.defl = defl;
    BRepMesh_IncrementalMesh mesher(s, defl, Standard_False, ang, Standard_True);
    TopTools_IndexedMapOfShape F; TopExp::MapShapes(s, TopAbs_FACE, F);
    for (int i = 1; i <= F.Extent(); i++) {
        TopoDS_Face f = TopoDS::Face(F(i)); TopLoc_Location l;
        Handle(Poly_Triangulation) t = BRep_Tool::Triangulation(f, l);
        if (t.IsNull()) continue;
        if (!t->HasNormals()) BRepLib_ToolTriangulatedShape::ComputeNormals(f, t);
        gp_Trsf T = l.Transformation(); int o = (int)g.v.size(); bool rev = f.Orientation() == TopAbs_REVERSED;
        BRepAdaptor_Surface as(f, Standard_False); bool flat = as.GetType() == GeomAbs_Plane;
        for (int k = 1; k <= t->NbNodes(); k++) {
            gp_Pnt p = t->Node(k).Transformed(T); g.v.push_back({p.X(), p.Y(), p.Z()});
            gp_Dir d = t->HasNormals() ? t->Normal(k) : gp_Dir(0, 0, 1); d.Transform(T);
            V3 n{d.X(), d.Y(), d.Z()}; g.n.push_back(rev ? n * -1 : n);
        }
        for (int k = 1; k <= t->NbTriangles(); k++) {
            int a, b, c; t->Triangle(k).Get(a, b, c); if (rev) std::swap(b, c);
            g.t.push_back({o + a - 1, o + b - 1, o + c - 1}); g.flat.push_back(flat);
        }
        if (as.GetType() == GeomAbs_Cylinder || as.GetType() == GeomAbs_Cone) {
            gp_Ax1 A = as.GetType() == GeomAbs_Cylinder ? as.Cylinder().Axis() : as.Cone().Axis();
            AxisInfo x; x.p = {A.Location().X(), A.Location().Y(), A.Location().Z()}; x.d = {A.Direction().X(), A.Direction().Y(), A.Direction().Z()};
            BRepAdaptor_Surface tr(f, Standard_True); x.full = std::abs(tr.LastUParameter() - tr.FirstUParameter()) > 3.1;
            for (int k = o; k < (int)g.v.size(); k++) { V3 q = g.v[k] - x.p; double h = dot(q, x.d); x.a = std::min(x.a, h); x.b = std::max(x.b, h); x.r = std::max(x.r, len(q - x.d * h)); }
            g.ax.push_back(x);
        }
    }
    TopTools_IndexedDataMapOfShapeListOfShape M; TopExp::MapShapesAndAncestors(s, TopAbs_EDGE, TopAbs_FACE, M);
    for (int i = 1; i <= M.Extent(); i++) {
        TopoDS_Edge e = TopoDS::Edge(M.FindKey(i));
        if (BRep_Tool::Degenerated(e) || M(i).IsEmpty()) continue;
        TopoDS_Face f = TopoDS::Face(M(i).First()), h = TopoDS::Face(M(i).Last()); EdgeLine L;
        if (M(i).Extent() == 2) {
            if (f.IsSame(h)) {   // seam of a closed face: not an edge of the part, unless it is sharp
                bool ok1, ok2; V3 a = faceNormal(e, f, .5, ok1), b = faceNormal(TopoDS::Edge(e.Reversed()), f, .5, ok2);
                if (!ok1 || !ok2 || dot(a, b) > .9986) continue;
            } else {
                int sm = 0, nn = 0;
                for (double k : {.15, .5, .85}) { bool ok1, ok2; V3 a = faceNormal(e, f, k, ok1), b = faceNormal(e, h, k, ok2); if (ok1 && ok2) { nn++; sm += dot(a, b) > .9986; L.n.push_back(a); } }
                L.smooth = nn && sm == nn;
            }
        }
        TopLoc_Location l; Handle(Poly_Triangulation) t = BRep_Tool::Triangulation(f, l);
        if (t.IsNull()) continue;
        Handle(Poly_PolygonOnTriangulation) P = BRep_Tool::PolygonOnTriangulation(e, t, l);
        if (P.IsNull()) continue;
        gp_Trsf T = l.Transformation();
        for (int k = 1; k <= P->NbNodes(); k++) { gp_Pnt p = t->Node(P->Node(k)).Transformed(T); L.p.push_back({p.X(), p.Y(), p.Z()}); if (P->HasParameters()) L.t.push_back(P->Parameter(k)); }
        L.edge = e; if (L.p.size() > 1) g.e.push_back(L);
    }
    bound(g);
    return g;
}

Geo buildMesh(const MeshData& m) {
    Geo g; size_t N = m.pos.size() / 3;
    for (size_t i = 0; i < N; i++) g.v.push_back({m.pos[3 * i], m.pos[3 * i + 1], m.pos[3 * i + 2]});
    for (size_t i = 0; i + 2 < m.idx.size(); i += 3) g.t.push_back({(int)m.idx[i], (int)m.idx[i + 1], (int)m.idx[i + 2]});
    bound(g);
    // weld by position: smooth normals, and the crease lines of the mesh
    double q = std::max(1e-9, len(g.hi - g.lo) * 1e-6);
    std::map<std::array<long long, 3>, int> W; std::vector<int> w(N);
    for (size_t i = 0; i < N; i++) { V3 p = g.v[i] - g.lo; w[i] = W.emplace(std::array<long long, 3>{std::llround(p.x / q), std::llround(p.y / q), std::llround(p.z / q)}, (int)i).first->second; }
    struct H { int f[2] = {-1, -1}; int a = 0, b = 0; };
    std::unordered_map<uint64_t, H> E; std::vector<V3> fn(g.t.size()), s(N);
    for (size_t i = 0; i < g.t.size(); i++) {
        auto& t = g.t[i]; V3 c = cross(g.v[t[1]] - g.v[t[0]], g.v[t[2]] - g.v[t[0]]); fn[i] = unit(c);
        for (int k = 0; k < 3; k++) {
            int a = w[t[k]], b = w[t[(k + 1) % 3]]; s[a] = s[a] + c;
            auto& h = E[((uint64_t)std::min(a, b) << 32) | (uint32_t)std::max(a, b)]; h.a = a; h.b = b; (h.f[0] < 0 ? h.f[0] : h.f[1]) = (int)i;
        }
    }
    Geo r; r.defl = 0; r.lo = g.lo; r.hi = g.hi;   // one vertex per corner: normals split at creases
    for (size_t i = 0; i < g.t.size(); i++) {
        std::array<int, 3> u;
        for (int k = 0; k < 3; k++) { V3 sn = unit(s[w[g.t[i][k]]]); u[k] = (int)r.v.size(); r.v.push_back(g.v[g.t[i][k]]); r.n.push_back(dot(sn, fn[i]) > .8 ? sn : fn[i]); }
        r.t.push_back(u); r.flat.push_back(0);
    }
    for (auto& k : E) { auto& h = k.second; if (h.f[1] < 0 || dot(fn[h.f[0]], fn[h.f[1]]) < .82) r.e.push_back({{g.v[h.a], g.v[h.b]}, false}); }
    return r;
}

// ---------------------------------------------------------------- sheet
enum Layer { VISIBLE, HIDDEN, TANGENT, HATCH, CENTER, DIM, FRAME, GRID, CUT, LAYERS };
const char* LNAME[] = {"VISIBLE", "HIDDEN", "TANGENT", "HATCH", "CENTER", "DIMENSION", "FRAME", "GRID", "CUTPLANE"};
struct Line { std::vector<P2> p; int layer; };
struct Fill { std::vector<P2> p; bool ink = true; };                        // ink: black, else the paper colour (clears the space behind a text)
struct Text { double x, y, h; std::string s; int anchor = 0; double rot = 0; bool title = false; };   // h = capital height, anchor 0 left 1 middle 2 right
struct Image { double x, y, w, h; int pw, ph; std::vector<unsigned char> rgb; };
struct Sheet {
    double w = 420, h = 297, wide = .35, thin = .18; bool dark = false, loose = false; std::string title;   // loose: a block that gets its place later
    std::vector<Image> images; std::vector<Line> lines; std::vector<Fill> fills; std::vector<Line> over; std::vector<Text> texts; std::vector<std::pair<P2, P2>> leads;   // leads: leader lines, checked for crossings; over: thin lines drawn above the cleared spaces
};
void seg(Sheet& s, double a, double b, double c, double d, int l) { s.lines.push_back({{{a, b}, {c, d}}, l}); }
void top(Sheet& s, double a, double b, double c, double d) { s.over.push_back({{{a, b}, {c, d}}, DIM}); }
void box(Sheet& s, double x0, double y0, double x1, double y1, int l) { s.lines.push_back({{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}, {x0, y0}}, l}); }
Line arcLine(double x, double y, double r, int l, double a0 = 0, double a1 = 2 * PI) {
    Line L; L.layer = l; int n = std::max(12, (int)std::ceil(std::abs(a1 - a0) / (2 * std::acos(1 - std::min(.5, .004 / std::max(r, .01))))));
    for (int i = 0; i <= n; i++) { double a = a0 + (a1 - a0) * i / n; L.p.push_back({x + r * std::cos(a), y + r * std::sin(a)}); }
    return L;
}
void arrow(Sheet& s, P2 tip, P2 from, double L) {
    double l = dist(tip, from); if (l < 1e-9) return;
    double dx = (tip.x - from.x) / l, dy = (tip.y - from.y) / l, w = L * .16;
    s.fills.push_back({{tip, {tip.x - dx * L - dy * w, tip.y - dy * L + dx * w}, {tip.x - dx * L + dy * w, tip.y - dy * L - dx * w}}});
}
void clearBox(Sheet& s, double x, double y, double w, double h) { s.fills.push_back({{{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}}, false}); }

// ---------------------------------------------------------------- TrueType: widths for the layout, the file itself goes into the PDF
struct Font {
    std::string data, name; int upm = 1000, asc = 800, desc = -200, cap = 700; std::vector<int> adv; std::map<int, int> cmap; int bb[4] = {0, -200, 1000, 800};
    bool ok() const { return !data.empty(); }
    int u16(size_t o) const { return o + 1 < data.size() ? ((unsigned char)data[o] << 8) | (unsigned char)data[o + 1] : 0; }
    int s16(size_t o) const { return (int16_t)u16(o); }
    size_t u32(size_t o) const { return ((size_t)u16(o) << 16) | (size_t)u16(o + 2); }
    void load(const std::string& path, const std::string& n) {
        name = n; std::string d; if (!readFile(path, d) || d.size() < 100) return;
        data = d; std::map<std::string, size_t> T;
        for (int i = 0, k = u16(4); i < k; i++) T[data.substr(12 + 16 * i, 4)] = u32(12 + 16 * i + 8);
        if (!T.count("head") || !T.count("hhea") || !T.count("hmtx") || !T.count("cmap")) { data.clear(); return; }
        upm = std::max(1, u16(T["head"] + 18)); for (int i = 0; i < 4; i++) bb[i] = s16(T["head"] + 36 + 2 * i);
        asc = s16(T["hhea"] + 4); desc = s16(T["hhea"] + 6);
        for (int i = 0, k = u16(T["hhea"] + 34); i < k; i++) adv.push_back(u16(T["hmtx"] + 4 * i));
        cap = upm * 7 / 10; if (T.count("OS/2") && u16(T["OS/2"]) >= 2 && s16(T["OS/2"] + 88) > 0) cap = s16(T["OS/2"] + 88);
        size_t c = T["cmap"];
        for (int i = 0, k = u16(c + 2); i < k; i++) {
            size_t o = c + u32(c + 4 + 8 * i + 4); if (u16(o) != 4) continue;
            int sc = u16(o + 6) / 2;
            for (int g = 0; g < sc; g++) {
                int e = u16(o + 14 + 2 * g), b = u16(o + 16 + 2 * sc + 2 * g), dl = u16(o + 16 + 4 * sc + 2 * g); size_t ro = o + 16 + 6 * sc + 2 * g; int r = u16(ro);
                for (int ch = b; ch <= e && ch < 0xffff; ch++) { int gi = r ? u16(ro + r + 2 * (ch - b)) : ch; if (gi || !r) gi = (gi + dl) & 0xffff; if (gi) cmap[ch] = gi; }
            }
            break;
        }
    }
    double width(int ch) const { if (!ok() || adv.empty()) return .56; auto i = cmap.find(ch); return (double)adv[std::min((size_t)(i == cmap.end() ? 0 : i->second), adv.size() - 1)] / upm; }
    double size(double capHeight) const { return ok() ? capHeight * upm / cap : capHeight / .718; }
};
std::vector<int> utf8(const std::string& s) {
    std::vector<int> o;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i]; int n = c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4, v = n == 1 ? c : c & (0xff >> (n + 1));
        for (int k = 1; k < n && i + k < s.size(); k++) v = (v << 6) | (s[i + k] & 0x3f);
        o.push_back(v); i += n;
    }
    return o;
}
int winAnsi(int c) {
    if (c < 128 || (c >= 160 && c < 256)) return c;
    switch (c) { case 0x2300: case 0x2205: return 0xD8; case 0x2212: case 0x2013: return 150; case 0x2014: return 151; case 0x2018: return 145; case 0x2019: return 146; case 0x201C: return 147; case 0x201D: return 148; case 0x2022: return 149; case 0x2026: return 133; }
    return '?';
}
int fromAnsi(int c) { switch (c) { case 150: return 0x2013; case 151: return 0x2014; case 145: return 0x2018; case 146: return 0x2019; case 147: return 0x201C; case 148: return 0x201D; case 149: return 0x2022; case 133: return 0x2026; } return c; }
double textWidth(const Font& f, const std::string& s, double h) { double w = 0; for (int c : utf8(s)) w += f.width(fromAnsi(winAnsi(c))); return w * f.size(h); }
std::string num(double v, int dec) { std::string s = strf("%.*f", dec, v); if (dec > 0) { while (s.back() == '0') s.pop_back(); if (s.back() == '.') s.pop_back(); } return s == "-0" ? "0" : s; }
std::string scaleText(double s) { auto r = [](double v) { return num(v, v < 10 ? 2 : 1); }; return s >= .9999 ? r(s) + " : 1" : "1 : " + r(1 / s); }
