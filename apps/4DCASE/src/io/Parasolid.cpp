#ifdef _WIN32
#include <windows.h>
#endif
#include "io/Parasolid.h"
#include "core/Work.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepLib.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <ElCLib.hxx>
#include <GeomAPI_Interpolate.hxx>
#include <GeomFill_Pipe.hxx>
#include <GeomLProp_SLProps.hxx>
#include <Geom2d_BSplineCurve.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Geom_Circle.hxx>
#include <Geom_ConicalSurface.hxx>
#include <Geom_CylindricalSurface.hxx>
#include <Geom_Ellipse.hxx>
#include <Geom_Line.hxx>
#include <Geom_OffsetSurface.hxx>
#include <Geom_Plane.hxx>
#include <Geom_SphericalSurface.hxx>
#include <Geom_SurfaceOfLinearExtrusion.hxx>
#include <Geom_SurfaceOfRevolution.hxx>
#include <Geom_ToroidalSurface.hxx>
#include <Geom_TrimmedCurve.hxx>
#include <Precision.hxx>
#include <ShapeAnalysis_Curve.hxx>
#include <ShapeAnalysis_Surface.hxx>
#include <ShapeBuild_ReShape.hxx>
#include <ShapeFix_Face.hxx>
#include <ShapeFix.hxx>
#include <ShapeFix_Edge.hxx>
#include <Standard_Failure.hxx>
#include <TColStd_Array1OfInteger.hxx>
#include <TColStd_Array1OfReal.hxx>
#include <TColStd_HArray1OfReal.hxx>
#include <TColgp_Array1OfPnt.hxx>
#include <TColgp_Array1OfPnt2d.hxx>
#include <TColgp_Array2OfPnt.hxx>
#include <TColStd_Array2OfReal.hxx>
#include <TColgp_HArray1OfPnt.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>

namespace c4d {
namespace io {
namespace {

const double MM = 1000.0, NUL = std::numeric_limits<double>::quiet_NaN();
[[noreturn]] void bad(const std::string& s) { throw std::runtime_error(s); }

// ---------------------------------------------------------------- the file: nodes of typed fields
// n: 0 one value, -1 as many as the node says, else a fixed number.  kinds: d n u w integers, p pointer, f real, c l characters, v h vector, i interval, b box
struct Field { std::string name; char kind; int n; };
struct Node { int type = 0; uint32_t at = 0; int var = 0; const std::vector<Field>* f = nullptr; };

int width(char k) { return k == 'v' || k == 'h' ? 3 : k == 'i' ? 2 : k == 'b' ? 6 : 1; }

// the fields of schema 13006, which every newer file refers to
const std::map<int, std::vector<Field>>& base() {
    static const std::map<int, std::vector<Field>> B = [] {
        const std::string G = "node_id:d attributes_features:p owner:p next:p previous:p geometric_owner:p sense:c ";
        const std::pair<int, std::string> T[] = {
            {10, "highest_node_id:d attributes_features:p attribute_chains:p list:p surface:p curve:p point:p key:p res_size:f res_linear:f ref_instance:p next:p previous:p state:u owner:p type:u sub_instance:p"},
            {11, "node_id:d attributes_features:p type:u part:p transform:p assembly:p next_in_part:p prev_in_part:p next_of_part:p prev_of_part:p"},
            {12, "highest_node_id:d attributes_features:p attribute_chains:p surface:p curve:p point:p key:p res_size:f res_linear:f ref_instance:p next:p previous:p state:u owner:p body_type:u nom_geom_state:u shell:p boundary_surface:p boundary_curve:p boundary_point:p region:p edge:p vertex:p"},
            {13, "node_id:d attributes_features:p body:p next:p face:p edge:p vertex:p region:p front_face:p"},
            {14, "node_id:d attributes_features:p tolerance:f next:p previous:p loop:p shell:p surface:p sense:c next_on_surface:p previous_on_surface:p next_front:p previous_front:p front_shell:p"},
            {15, "node_id:d attributes_features:p halfedge:p face:p next:p"},
            {16, "node_id:d attributes_features:p tolerance:f halfedge:p previous:p next:p curve:p next_on_curve:p previous_on_curve:p owner:p"},
            {17, "attributes_features:p loop:p forward:p backward:p vertex:p other:p edge:p curve:p next_at_vx:p sense:c"},
            {18, "node_id:d attributes_features:p halfedge:p previous:p next:p point:p tolerance:f owner:p"},
            {19, "node_id:d attributes_features:p body:p next:p previous:p shell:p type:c"},
            {23, "string:c*"}, {29, "node_id:d attributes_features:p owner:p next:p previous:p pvec:v"},
            {30, G + "pvec:v direction:v"}, {31, G + "centre:v normal:v x_axis:v radius:f"}, {32, G + "centre:v normal:v x_axis:v major_radius:f minor_radius:f"},
            {38, G + "surface:p2 chart:p start:p end:p"},
            {40, "base_parameter:f base_scale:f chart_count:d chordal_error:f angular_error:f parameter_error:f2 hvec:h*"},
            {41, "type:c hvec:h*"}, {45, "vertices:f*"},
            {50, G + "pvec:v normal:v x_axis:v"}, {51, G + "pvec:v axis:v radius:f x_axis:v"}, {52, G + "pvec:v axis:v radius:f sin_half_angle:f cos_half_angle:f x_axis:v"},
            {53, G + "centre:v radius:f axis:v x_axis:v"}, {54, G + "centre:v axis:v major_radius:f minor_radius:f x_axis:v"},
            {56, G + "blend_type:c surface:p2 spine:p range:f2 thumb_weight:f2 boundary:p2 start:p end:p"}, {59, G + "boundary:n blend:p"},
            {60, G + "check:c true_offset:l surface:p offset:f scale:f"}, {67, G + "section:p sweep:v scale:f"},
            {68, G + "profile:p base:v axis:v start:v end:v start_param:f end_param:f x_axis:v scale:f"},
            {70, "node_id:d owner:p next:p previous:p list_length:d block_length:d size_of_entry:d finger_index:d finger_block:p list_block:p"},
            {74, "n_entries:d next_block:p entries:p*"}, {79, "string:c*"},
            {80, "next:p identifier:p type_id:d actions:u8 field_names:p legal_owners:l14 fields:u*"},
            {81, "node_id:d definition:p owner:p next:p previous:p next_of_type:p previous_of_type:p fields:p*"},
            {82, "values:d*"}, {83, "values:f*"}, {84, "values:c*"}, {85, "values:v*"}, {86, "values:v*"}, {87, "values:v*"}, {88, "values:d*"}, {89, "values:v*"}, {98, "values:w*"},
            {90, "node_id:d attributes_features:p owner:p type:u first_member:p next:p previous:p"},
            {91, "dummy_node_id:d owning_feature:p owner:p next:p previous:p next_member:p previous_member:p"},
            {100, "node_id:d owner:p next:p previous:p rotation:f9 translation:v scale:f flag:u perspective:v"},
            {120, G + "type:c data:p tf:p trans:p"}, {130, G + "type:c data:p tf:p trans:p"}, {124, G + "nurbs:p data:p"},
            {125, "original_uint:i original_vint:i extended_uint:i extended_vint:i self_int:u ous:c oue:c ovs:c ove:c eus:c eue:c evs:c eve:c analytic_form_type:c swept_form_type:c spun_form_type:c blend_form_type:c analytic_form:p swept_form:p spun_form:p blend_form:p"},
            {126, "u_periodic:l v_periodic:l u_degree:n v_degree:n n_u_vertices:d n_v_vertices:d u_knot_type:u v_knot_type:u n_u_knots:d n_v_knots:d rational:l u_closed:l v_closed:l surface_form:u vertex_dim:n bspline_vertices:p u_knot_mult:p v_knot_mult:p u_knots:p v_knots:p"},
            {127, "mult:n*"}, {128, "knots:f*"}, {129, "axis_pt:v axis_dir:v hand:c turns:i pitch:f gap_tol:f tol:f"},
            {133, G + "basis_curve:p point_1:v point_2:v parm_1:f parm_2:f"}, {134, G + "nurbs:p data:p"}, {135, "self_int:u analytic_form:p"},
            {136, "degree:n n_vertices:d vertex_dim:n n_knots:d knot_type:u periodic:l closed:l rational:l curve_form:u bspline_vertices:p knot_mult:p knots:p"},
            {137, G + "surface:p b_curve:p original:p tolerance_to_original:f"}, {141, "owner:p next:p previous:p shared_geometry:p"},
            {163, "axis_pt:v axis_dir:v hand:c turns:i pitch:f gap_tol:f tol:f"}, {184, "axis_pt:v axis_dir:v point:v hand:c turns:i pitch:f tol:f"}};
        std::map<int, std::vector<Field>> m;
        for (auto& t : T) {
            auto& v = m[t.first]; size_t i = 0; const std::string& s = t.second;
            while (i < s.size()) {
                size_t e = s.find(' ', i); if (e == std::string::npos) e = s.size();
                std::string w = s.substr(i, e - i); i = e + 1; if (w.empty()) continue;
                size_t c = w.find(':'); std::string n = w.substr(c + 2); v.push_back({w.substr(0, c), w[c + 1], n.empty() ? 0 : n == "*" ? -1 : std::atoi(n.c_str())});
            }
        }
        return m;
    }();
    return B;
}

struct File {
    std::string t, version; size_t p = 0;
    std::map<int, std::vector<Field>> schema; std::unordered_map<int, Node> nodes; std::vector<double> pool;

    double num(bool* null = nullptr) {
        while (p < t.size() && t[p] == ' ') p++;
        if (p >= t.size()) bad("the file ends in the middle");
        if (t[p] == '?') { p++; if (null) *null = true; return NUL; }
        const char* s = t.c_str() + p; char* e = nullptr; const size_t p0 = p;
        while (p < t.size() && std::strchr("+-.eE0123456789", t[p])) p++;
        if (p == p0) bad("a number is missing");
        std::string w(s, p - p0); double v = std::strtod(w.c_str(), &e); if (*e) bad("'" + w + "' is not a number");
        if (p < t.size() && t[p] == ' ') p++;
        return v;
    }
    int whole() { double v = num(); if (std::isnan(v)) return 0; if (std::fabs(v) > 2e9) bad("a number is too large"); return (int)v; }
    int chr() { if (p >= t.size()) bad("the file ends in the middle"); unsigned char c = t[p++]; if (c == '\\' && p < t.size()) { unsigned char d = t[p++]; return d == '\\' ? '\\' : d == '0' ? 0 : d == 'n' || d == 'r' ? ' ' : d; } return c; }
    std::string text(int n) { if (n < 0 || p + n > t.size()) bad("a text is too long"); std::string s; for (int i = 0; i < n; i++) s += (char)chr(); return s; }
    void read(char k) {
        const int w = width(k);
        if (k == 'c' || k == 'l') { pool.push_back(chr()); return; }
        for (int i = 0; i < w; i++) { bool null = false; pool.push_back(num(&null)); if (null && w == 3 && i == 0) { pool.push_back(NUL); pool.push_back(NUL); return; } }
    }
    Field field() { Field f; f.name = text(whole()); const int cls = whole(), n = whole(); f.n = n == 0 ? 0 : n == 1 ? -1 : n; f.kind = 'p'; if (!cls) { std::string k = text(whole()); f.kind = k.empty() ? 'd' : k[0]; } return f; }

    void parse(const std::string& d) {
        size_t h = d.find("**END_OF_HEADER"); if (h != std::string::npos) h = d.find('\n', h); else h = 0; if (h == std::string::npos) bad("no data after the header");
        t.reserve(d.size()); for (size_t i = h; i < d.size(); i++) if (d[i] != '\n' && d[i] != '\r') t += d[i];
        while (p < t.size() && t[p] == ' ') p++;
        if (p >= t.size() || t[p] != 'T') bad(d.compare(0, 2, "PS") == 0 || (p < t.size() && t[p] == 'B') ? "this is a binary Parasolid file; save it as text (.x_t)" : "not a Parasolid text file");
        p++; const std::string made = text(whole()), sch = text(whole());
        version = sch; const bool embedded = std::count(sch.begin(), sch.end(), '_') >= 3;
        if (embedded) whole();                                        // number of node types
        if (whole() != 0) bad("the file has user fields, which are not supported");
        int last = 0; size_t beat = 0;
        while (true) {
            if ((++beat & 4095) == 0) { if (work::stopped()) bad("canceled"); work::step("Reading the file", 0.10f * p / t.size()); }
            const int ty = whole(); if (ty == 1) break;                // the end mark
            auto it = schema.find(ty);
            if (it == schema.end()) it = learn(ty, embedded, last);
            const std::vector<Field>& F = it->second; bool var = false; for (auto& f : F) var |= f.n < 0;
            Node n; n.type = ty; n.var = var ? whole() : 0; n.f = &F; const int id = whole(); n.at = (uint32_t)pool.size();
            if (n.var < 0 || (size_t)n.var > t.size()) bad("a list has a wrong length");
            for (auto& f : F) { const int m = f.n == 0 ? 1 : f.n < 0 ? n.var : f.n; for (int i = 0; i < m; i++) read(f.kind); }
            nodes[id] = n; last = ty;
        }
    }
    std::map<int, std::vector<Field>>::iterator learn(int ty, bool embedded, int last) {
        auto b = base().find(ty); std::vector<Field> out;
        const int n = embedded ? whole() : 255;
        if (n == 255) { if (b == base().end()) bad("node type " + std::to_string(ty) + " (after type " + std::to_string(last) + ") is not known"); out = b->second; }
        else if (b != base().end()) {
            size_t k = 0;
            for (bool on = true; on;) switch (chr()) {
                case 'C': if (k >= b->second.size()) bad("the schema of node type " + std::to_string(ty) + " does not fit"); out.push_back(b->second[k++]); break;
                case 'D': k++; break;
                case 'I': case 'A': out.push_back(field()); break;
                case 'Z': on = false; break;
                default: bad("the schema of node type " + std::to_string(ty) + " can not be read");
            }
        } else { text(whole()); text(whole()); for (int i = 0; i < n; i++) out.push_back(field()); }   // a type newer than 13006 describes itself
        return schema.emplace(ty, std::move(out)).first;
    }

    // ---- access
    int type(int id) const { auto i = nodes.find(id); return i == nodes.end() ? 0 : i->second.type; }
    const double* find(int id, const char* name, int* count = nullptr) const {
        auto i = nodes.find(id); if (i == nodes.end()) return nullptr;
        const double* v = pool.data() + i->second.at;
        for (auto& f : *i->second.f) { const int m = (f.n == 0 ? 1 : f.n < 0 ? i->second.var : f.n), w = m * width(f.kind); if (f.name == name) { if (count) *count = m; return v; } v += w; }
        return nullptr;
    }
    double real(int id, const char* n, int k = 0) const { int c = 0; const double* v = find(id, n, &c); return v && k < c ? v[k] : NUL; }
    int ref(int id, const char* n, int k = 0) const { double v = real(id, n, k); return std::isnan(v) ? 0 : (int)v; }
    char ch(int id, const char* n) const { double v = real(id, n); return std::isnan(v) ? '?' : (char)(int)v; }
    gp_XYZ vec(int id, const char* n) const { const double* v = find(id, n); if (!v || std::isnan(v[0])) bad(std::string("no value for ") + n); return gp_XYZ(v[0], v[1], v[2]); }
    gp_Pnt pnt(int id, const char* n) const { return gp_Pnt(vec(id, n) * MM); }
    gp_Dir dir(int id, const char* n) const { return gp_Dir(vec(id, n)); }
    std::string str(int id, const char* n) const { int c = 0; const double* v = find(id, n, &c); std::string s; if (v) for (int i = 0; i < c; i++) s += (char)(unsigned char)(int)v[i]; return s; }

    // the name an attribute gives to a body, an instance or an assembly
    std::string nameOf(int id) const {
        std::string best; int a = ref(id, "attributes_features");
        for (int k = 0; a && k < 200 && type(a) == 81; k++, a = ref(a, "next")) {
            const std::string d = str(ref(ref(a, "definition"), "identifier"), "string");
            const bool uni = d == "SDL/TYSA_UNAME", plain = d == "SDL/TYSA_NAME" || d == "ATTRIB_XPARASOLID_NAME"; if (!uni && !plain) continue;
            const int v = ref(a, "fields"); int c = 0; const double* q = find(v, "values", &c); if (!q || !c) continue;
            if (type(v) == 98) { std::string s; for (int i = 0; i < c; i++) { unsigned u = (unsigned)q[i]; if (u < 0x80) s += (char)u; else if (u < 0x800) { s += (char)(0xC0 | u >> 6); s += (char)(0x80 | (u & 63)); } else { s += (char)(0xE0 | (u >> 12 & 15)); s += (char)(0x80 | (u >> 6 & 63)); s += (char)(0x80 | (u & 63)); } } if (!s.empty()) return s; }
            else if (best.empty() || uni) best = xtText(str(v, "values"));
        }
        return best;
    }
};

// ---------------------------------------------------------------- one body
struct Lost { std::string why; };

struct Builder {
    const File& F; BRep_Builder bb; int lost = 0, rough = 0, faces = 0; double worst = 0; std::vector<std::string> notes;
    std::map<int, Handle(Geom_Surface)> surfs; std::map<int, bool> flips; std::map<int, Handle(Geom_Curve)> curves; std::map<int, TopoDS_Vertex> verts; std::map<int, TopoDS_Edge> edges; std::set<int> busy;
    explicit Builder(const File& f) : F(f) {}

    gp_Ax3 frame(int id, const char* o, const char* z) { return gp_Ax3(F.pnt(id, o), F.dir(id, z), F.dir(id, "x_axis")); }
    void knots(int kn, int mu, std::vector<double>& k, std::vector<int>& m) {
        int a = 0, b = 0; const double *x = F.find(kn, "knots", &a), *y = F.find(mu, "mult", &b); if (!x || !y || a != b || a < 2) bad("spline without knots");
        for (int i = 0; i < a; i++) if (y[i] > 0) { k.push_back(x[i]); m.push_back((int)y[i]); }      // the list can end with empty places
        if (k.size() < 2) bad("spline without knots");
    }

    // -------- curves, in their own direction, mm
    Handle(Geom_Curve) curve(int id) {
        auto it = curves.find(id); if (it != curves.end()) return it->second;
        if (!busy.insert(id).second) bad("a curve refers to itself");
        Handle(Geom_Curve) c;
        try { c = makeCurve(id); } catch (...) { busy.erase(id); throw; }
        busy.erase(id); return curves[id] = c;
    }
    Handle(Geom_Curve) makeCurve(int id) {
        switch (F.type(id)) {
            case 30: return new Geom_Line(F.pnt(id, "pvec"), F.dir(id, "direction"));
            case 31: return new Geom_Circle(gp_Ax2(F.pnt(id, "centre"), F.dir(id, "normal"), F.dir(id, "x_axis")), F.real(id, "radius") * MM);
            case 32: {
                double a = F.real(id, "major_radius") * MM, b = F.real(id, "minor_radius") * MM; gp_Ax2 ax(F.pnt(id, "centre"), F.dir(id, "normal"), F.dir(id, "x_axis"));
                if (b > a) bad("ellipse with wrong radii"); return new Geom_Ellipse(ax, a, b);
            }
            case 134: {
                const int n = F.ref(id, "nurbs"); std::vector<double> k; std::vector<int> m; knots(F.ref(n, "knots"), F.ref(n, "knot_mult"), k, m);
                const int nv = F.ref(n, "n_vertices"), dim = F.ref(n, "vertex_dim"), deg = F.ref(n, "degree"); int c = 0; const double* q = F.find(F.ref(n, "bspline_vertices"), "vertices", &c);
                if (!q || nv < 2 || dim < 3 || c < nv * dim) bad("spline without control points");
                TColgp_Array1OfPnt P(1, nv); TColStd_Array1OfReal W(1, nv); TColStd_Array1OfReal K(1, (int)k.size()); TColStd_Array1OfInteger M(1, (int)m.size());
                for (int i = 0; i < nv; i++) { const double* v = q + i * dim; double w = dim > 3 ? v[3] : 1; W(i + 1) = w; P(i + 1) = gp_Pnt(v[0] / w * MM, v[1] / w * MM, v[2] / w * MM); }
                for (size_t i = 0; i < k.size(); i++) { K((int)i + 1) = k[i]; M((int)i + 1) = m[i]; }
                Handle(Geom_BSplineCurve) s = dim > 3 ? new Geom_BSplineCurve(P, W, K, M, deg) : new Geom_BSplineCurve(P, K, M, deg);
                if (m[0] <= deg) s->Segment(s->FirstParameter(), s->LastParameter());       // more knots than one turn needs
                if (F.ch(n, "periodic") == 'T' && s->IsClosed()) try { s->SetPeriodic(); } catch (const Standard_Failure&) {}
                return s;
            }
            case 133: { Handle(Geom_Curve) c = F.type(F.ref(id, "basis_curve")) == 137 ? onSurface(F.ref(id, "basis_curve"), F.real(id, "parm_1"), F.real(id, "parm_2")) : curve(F.ref(id, "basis_curve"));
                        return F.type(F.ref(id, "basis_curve")) != 137 && F.real(id, "parm_1") > F.real(id, "parm_2") ? c->Reversed() : c; }
            case 137: return onSurface(id, NUL, NUL);
            case 38: return meeting(id);
        }
        bad("curve type " + std::to_string(F.type(id)) + " is not known");
    }

    static Handle(Geom_Curve) through(const std::vector<gp_Pnt>& in, const std::vector<double>* par = nullptr) {
        std::vector<gp_Pnt> p; std::vector<double> u;
        for (size_t i = 0; i < in.size(); i++) if (p.empty() || p.back().Distance(in[i]) > 1e-6) { u.push_back(par ? (*par)[i] : p.empty() ? 0 : u.back() + p.back().Distance(in[i])); p.push_back(in[i]); }
        if (p.size() < 2) bad("a curve shrinks to a point");
        if (p.size() == 2) {
            TColgp_Array1OfPnt P(1, 2); P(1) = p[0]; P(2) = p[1]; TColStd_Array1OfReal K(1, 2); K(1) = u[0]; K(2) = u[1]; TColStd_Array1OfInteger M(1, 2); M(1) = M(2) = 2;
            return new Geom_BSplineCurve(P, K, M, 1);
        }
        Handle(TColgp_HArray1OfPnt) P = new TColgp_HArray1OfPnt(1, (int)p.size()); Handle(TColStd_HArray1OfReal) U = new TColStd_HArray1OfReal(1, (int)p.size());
        for (size_t i = 0; i < p.size(); i++) { P->SetValue((int)i + 1, p[i]); U->SetValue((int)i + 1, u[i]); }
        GeomAPI_Interpolate g(P, U, Standard_False, 1e-7);
        if (p.front().Distance(p.back()) < 1e-6 && p.size() > 4) {      // closed: the same direction at both ends
            gp_Vec t(p[p.size() - 2], p[1]); double h = (u[1] - u[0]) + (u[u.size() - 1] - u[u.size() - 2]); if (t.Magnitude() > 1e-9) g.Load(t / h, t / h, Standard_False);
        }
        g.Perform(); if (!g.IsDone()) bad("a curve can not be drawn through its points");
        return g.Curve();
    }

    // a parameter of the file on the curve we made of it
    double curveParam(int id, double t) { const int ty = F.type(id); return ty == 30 || ty == 38 ? t * MM : ty == 133 ? curveParam(F.ref(id, "basis_curve"), t) : t; }
    gp_Pnt surfacePoint(int id, double u, double v) {
        Handle(Geom_Surface) s = surface(id);
        switch (F.type(id)) {
            case 50: return s->Value(u * MM, v * MM);
            case 51: return s->Value(u, v * MM);
            case 52: return s->Value(u, v * MM / F.real(id, "cos_half_angle"));
            case 53: case 54: case 124: return s->Value(u, v);
            case 67: return s->Value(curveParam(F.ref(id, "section"), u), v * MM);
            case 68: return s->Value(v, curveParam(F.ref(id, "profile"), u));
            case 60: { const int b = F.ref(id, "surface"); gp_Pnt q = surfacePoint(b, u, v); Handle(ShapeAnalysis_Surface) a = new ShapeAnalysis_Surface(surface(b)); gp_Pnt2d w = a->ValueOfUV(q, 1e-6); return s->Value(w.X(), w.Y()); }
        }
        bad("a curve lies on a surface of type " + std::to_string(F.type(id)));
    }
    // a curve given in the parameters of a surface
    Handle(Geom_Curve) onSurface(int id, double from, double to) {
        const int b = F.ref(id, "b_curve"), n = F.ref(b, "nurbs"), sid = F.ref(id, "surface"); std::vector<double> k; std::vector<int> m; knots(F.ref(n, "knots"), F.ref(n, "knot_mult"), k, m);
        const int nv = F.ref(n, "n_vertices"), dim = F.ref(n, "vertex_dim"), deg = F.ref(n, "degree"); int c = 0; const double* q = F.find(F.ref(n, "bspline_vertices"), "vertices", &c);
        if (!q || nv < 2 || dim < 2 || c < nv * dim) bad("spline without control points");
        TColgp_Array1OfPnt2d P(1, nv); TColStd_Array1OfReal W(1, nv); TColStd_Array1OfReal K(1, (int)k.size()); TColStd_Array1OfInteger M(1, (int)m.size());
        for (int i = 0; i < nv; i++) { const double* v = q + i * dim; double w = dim > 2 ? v[2] : 1; W(i + 1) = w; P(i + 1) = gp_Pnt2d(v[0] / w, v[1] / w); }
        for (size_t i = 0; i < k.size(); i++) { K((int)i + 1) = k[i]; M((int)i + 1) = m[i]; }
        Handle(Geom2d_BSplineCurve) s = dim > 2 ? new Geom2d_BSplineCurve(P, W, K, M, deg) : new Geom2d_BSplineCurve(P, K, M, deg);
        const double lo = s->FirstParameter(), hi = s->LastParameter(); if (std::isnan(from) || std::isnan(to)) { from = lo; to = hi; }
        const bool turn = F.ch(n, "periodic") == 'T'; auto at = [&](double x) { if (turn) { while (x > hi + 1e-12) x -= hi - lo; while (x < lo - 1e-12) x += hi - lo; } gp_Pnt2d w = s->Value(std::max(lo, std::min(hi, x))); return surfacePoint(sid, w.X(), w.Y()); };
        // more points where the curve through them would leave the surface curve
        std::vector<double> u; const int n0 = std::max(8, 2 * (nv - deg) + 2); for (int i = 0; i <= n0; i++) u.push_back(from + (to - from) * i / n0);
        return refine(u, at, 2e-4);
    }
    template <class Fn> static Handle(Geom_Curve) refine(std::vector<double> u, Fn at, double tol) {
        std::vector<gp_Pnt> p; for (double x : u) p.push_back(at(x));
        double len = 0; for (size_t i = 1; i < p.size(); i++) len += p[i - 1].Distance(p[i]); if (len < 1e-6) bad("a curve shrinks to a point");
        const double k = len / (u.back() - u.front()), u0 = u.front(); std::vector<double> w; for (double x : u) w.push_back((x - u0) * k);      // the parameter runs from 0 to the length
        for (int pass = 0;; pass++) {
            Handle(Geom_Curve) c = through(p, &w); if (pass == 5 || p.size() > 500) return c;
            std::vector<double> w2; std::vector<gp_Pnt> p2; bool more = false;
            for (size_t i = 0; i < p.size(); i++) {
                w2.push_back(w[i]); p2.push_back(p[i]); if (i + 1 == p.size() || p[i].Distance(p[i + 1]) < 1e-3) continue;
                const double mid = (w[i] + w[i + 1]) / 2; gp_Pnt q = at(u0 + mid / k);
                if (q.Distance(c->Value(mid)) > tol) { w2.push_back(mid); p2.push_back(q); more = true; }
            }
            if (!more) return c;
            w = w2; p = p2;
        }
    }

    // -------- the curve where two surfaces meet: the file gives a few points of it, the rest is found on the surfaces
    struct Foot { Handle(ShapeAnalysis_Surface) s; gp_Pnt2d uv; bool has = false; };
    static bool foot(Foot& f, const gp_Pnt& x, gp_Pnt& q, gp_Vec& n) {
        f.uv = f.has ? f.s->NextValueOfUV(f.uv, x, 1e-7) : f.s->ValueOfUV(x, 1e-7); f.has = true; gp_Vec du, dv; f.s->Surface()->D1(f.uv.X(), f.uv.Y(), q, du, dv); n = du.Crossed(dv);
        if (n.Magnitude() < 1e-12) return false; n.Normalize(); return true;
    }
    static double ownParam(const Handle(Geom_Curve)& c, const gp_Pnt& p, double* gap = nullptr) {
        ShapeAnalysis_Curve a; gp_Pnt q; double t = 0; Handle(Geom_Curve) k = c; const double d = a.Project(k, p, 1e-7, q, t, Standard_False); if (gap) *gap = d; return t;
    }
    Handle(Geom_Curve) meeting(int id) {
        const int ch = F.ref(id, "chart"); int n = 0; const double* h = F.find(ch, "hvec", &n); if (!h || n < 1) bad("an intersection curve without points");
        std::vector<gp_Pnt> p; std::vector<double> u; double t0 = F.real(ch, "base_parameter"), k = F.real(ch, "base_scale"); if (std::isnan(t0)) t0 = 0; t0 *= MM; if (std::isnan(k) || k <= 0) k = 1;      // as long as the curve, in mm
        auto put = [&](const gp_Pnt& q, bool front) {
            if (p.empty()) { p.push_back(q); u.push_back(t0); return; }
            const double d = (front ? p.front() : p.back()).Distance(q); if (d < 1e-6) return;
            if (front) { p.insert(p.begin(), q); u.insert(u.begin(), u.front() - k * d); } else { p.push_back(q); u.push_back(u.back() + k * d); }
        };
        for (int i = 0; i < n; i++) if (!std::isnan(h[3 * i])) put(gp_Pnt(h[3 * i] * MM, h[3 * i + 1] * MM, h[3 * i + 2] * MM), false);
        for (int e = 0; e < 2; e++) { const int l = F.ref(id, e ? "end" : "start"); const double* q = F.find(l, "hvec"); if (q && !std::isnan(q[0]) && F.ch(l, "type") == 'T') put(gp_Pnt(q[0] * MM, q[1] * MM, q[2] * MM), e == 0); }
        if (p.size() < 2) bad("an intersection curve without points");
        const int s1 = F.ref(id, "surface", 0), s2 = F.ref(id, "surface", 1);
        std::function<bool(gp_Pnt&, const gp_Vec&)> pull;                       // moves a point around the curve onto it
        try {
            const int b = F.type(s1) == 59 ? s1 : F.type(s2) == 59 ? s2 : 0;
            if (b) {                                                             // the edge of a blend: straight from its middle line to the surface it touches
                const int bl = F.ref(b, "blend"); Handle(Geom_Curve) sp = curve(F.ref(bl, "spine")); auto f = std::make_shared<Foot>(); const int o = b == s1 ? s2 : s1, on = F.type(o) == 59 || F.type(o) == 56 ? F.ref(bl, "surface", F.ref(b, "boundary")) : o; const double R = std::fabs(F.real(bl, "range")) * MM;
                f->s = new ShapeAnalysis_Surface(surface(on));
                pull = [sp, f, R](gp_Pnt& x, const gp_Vec&) { gp_Pnt c = sp->Value(ownParam(sp, x)), q; gp_Vec m; if (!foot(*f, c, q, m) || std::fabs(q.Distance(c) - R) > 0.01) return false; x = q; return true; };
            } else {
                auto a = std::make_shared<Foot>(), c = std::make_shared<Foot>(); a->s = new ShapeAnalysis_Surface(surface(s1)); c->s = new ShapeAnalysis_Surface(surface(s2));
                pull = [a, c](gp_Pnt& x, const gp_Vec& dir) {
                    const gp_Pnt x0 = x; gp_Vec d = dir; if (d.Magnitude() < 1e-12) return false; d.Normalize();
                    for (int i = 0; i < 12; i++) {
                        gp_Pnt q1, q2; gp_Vec n1, n2; if (!foot(*a, x, q1, n1) || !foot(*c, x, q2, n2)) return false;
                        const double r1 = gp_Vec(x, q1).Dot(n1), r2 = gp_Vec(x, q2).Dot(n2), r3 = gp_Vec(x, x0).Dot(d); if (std::fabs(r1) + std::fabs(r2) < 2e-6) return true;
                        const gp_Vec c23 = n2.Crossed(d), c31 = d.Crossed(n1), c12 = n1.Crossed(n2); const double det = n1.Dot(c23);
                        if (std::fabs(det) < 1e-5) { x = gp_Pnt((q1.XYZ() + q2.XYZ()) / 2); if (q1.Distance(q2) < 1e-5) return true; continue; }   // the surfaces touch
                        x.Translate((c23 * r1 + c31 * r2 + c12 * r3) / det);
                    }
                    return false;
                };
            }
        } catch (const std::exception& e) { note(std::string("a curve uses the points of the file only: ") + e.what()); } catch (const Standard_Failure&) { note("a curve uses the points of the file only"); }
        if (pull) {
            const double lim = std::max(0.2, 3 * MM * (std::isnan(F.real(ch, "chordal_error")) ? 0 : F.real(ch, "chordal_error")));
            for (int pass = 0; pass < 7 && p.size() < 500; pass++) {
                Handle(Geom_Curve) c = through(p, &u); std::vector<gp_Pnt> p2; std::vector<double> u2; bool more = false;
                for (size_t i = 0; i < p.size(); i++) {
                    p2.push_back(p[i]); u2.push_back(u[i]); if (i + 1 == p.size() || p[i].Distance(p[i + 1]) < 0.01) continue;
                    const double mid = (u[i] + u[i + 1]) / 2; gp_Pnt g; gp_Vec d; c->D1(mid, g, d); gp_Pnt q = g; if (!pull(q, d) || q.Distance(g) > lim) continue;
                    if (q.Distance(g) > 2e-4) { p2.push_back(q); u2.push_back(mid); more = true; }
                }
                p = p2; u = u2; if (!more) break;
            }
        }
        return through(p, &u);
    }

    // -------- surfaces, mm. flips: our normal points against the one of the file
    Handle(Geom_Surface) surface(int id) {
        auto it = surfs.find(id); if (it != surfs.end()) return it->second;
        if (!busy.insert(id).second) bad("a surface refers to itself");
        Handle(Geom_Surface) s; bool flip = false;
        try { s = makeSurface(id, flip); } catch (...) { busy.erase(id); throw; }
        busy.erase(id); flips[id] = flip; return surfs[id] = s;
    }
    Handle(Geom_Surface) makeSurface(int id, bool& flip) {
        switch (F.type(id)) {
            case 50: return new Geom_Plane(frame(id, "pvec", "normal"));
            case 51: return new Geom_CylindricalSurface(frame(id, "pvec", "axis"), F.real(id, "radius") * MM);
            case 52: return new Geom_ConicalSurface(frame(id, "pvec", "axis"), std::atan2(F.real(id, "sin_half_angle"), F.real(id, "cos_half_angle")), F.real(id, "radius") * MM);
            case 53: return new Geom_SphericalSurface(frame(id, "centre", "axis"), F.real(id, "radius") * MM);
            case 54: {
                const double a = F.real(id, "major_radius") * MM, b = F.real(id, "minor_radius") * MM; gp_Ax3 ax = frame(id, "centre", "axis");
                if (a > 0) return new Geom_ToroidalSurface(ax, a, b);
                const double v = std::acos(std::min(1.0, -a / b)); gp_Dir x = ax.XDirection(), z = ax.Direction();   // the inner part of a torus that cuts itself
                Handle(Geom_Circle) c = new Geom_Circle(gp_Ax2(ax.Location().Translated(gp_Vec(x) * a), x.Crossed(z), x), b);
                return new Geom_SurfaceOfRevolution(new Geom_TrimmedCurve(c, -v, v), gp_Ax1(ax.Location(), z));
            }
            case 124: {
                const int n = F.ref(id, "nurbs"); std::vector<double> ku, kv; std::vector<int> mu, mv; knots(F.ref(n, "u_knots"), F.ref(n, "u_knot_mult"), ku, mu); knots(F.ref(n, "v_knots"), F.ref(n, "v_knot_mult"), kv, mv);
                const int nu = F.ref(n, "n_u_vertices"), nv = F.ref(n, "n_v_vertices"), dim = F.ref(n, "vertex_dim"), du = F.ref(n, "u_degree"), dv = F.ref(n, "v_degree"); int c = 0; const double* q = F.find(F.ref(n, "bspline_vertices"), "vertices", &c);
                if (!q || nu < 2 || nv < 2 || dim < 3 || (long long)c < (long long)nu * nv * dim) bad("spline surface without control points");
                TColgp_Array2OfPnt P(1, nu, 1, nv); TColStd_Array2OfReal W(1, nu, 1, nv); TColStd_Array1OfReal KU(1, (int)ku.size()), KV(1, (int)kv.size()); TColStd_Array1OfInteger MU(1, (int)mu.size()), MV(1, (int)mv.size());
                for (int i = 0; i < nu; i++) for (int j = 0; j < nv; j++) { const double* v = q + (i * nv + j) * dim; const double w = dim > 3 ? v[3] : 1; W(i + 1, j + 1) = w; P(i + 1, j + 1) = gp_Pnt(v[0] / w * MM, v[1] / w * MM, v[2] / w * MM); }
                for (size_t i = 0; i < ku.size(); i++) { KU((int)i + 1) = ku[i]; MU((int)i + 1) = mu[i]; } for (size_t i = 0; i < kv.size(); i++) { KV((int)i + 1) = kv[i]; MV((int)i + 1) = mv[i]; }
                Handle(Geom_BSplineSurface) s = dim > 3 ? new Geom_BSplineSurface(P, W, KU, KV, MU, MV, du, dv) : new Geom_BSplineSurface(P, KU, KV, MU, MV, du, dv);
                if (mu[0] <= du || mv[0] <= dv) { double a, b, e, f; s->Bounds(a, b, e, f); s->Segment(a, b, e, f); }
                try { if (F.ch(n, "u_periodic") == 'T' && s->IsUClosed()) s->SetUPeriodic(); if (F.ch(n, "v_periodic") == 'T' && s->IsVClosed()) s->SetVPeriodic(); } catch (const Standard_Failure&) {}   // faces may cross the seam
                return s;
            }
            case 67: return new Geom_SurfaceOfLinearExtrusion(curve(F.ref(id, "section")), F.dir(id, "sweep"));
            case 68: {
                flip = true; const int pr = F.ref(id, "profile"); Handle(Geom_Curve) c = curve(pr); const double a = F.real(id, "start_param"), b = F.real(id, "end_param");
                if (!std::isnan(a) && !std::isnan(b) && b > a) try { c = new Geom_TrimmedCurve(c, curveParam(pr, a), curveParam(pr, b)); } catch (const Standard_Failure&) {}   // the profile ends on the axis
                return new Geom_SurfaceOfRevolution(c, gp_Ax1(F.pnt(id, "base"), F.dir(id, "axis")));
            }
            case 60: {
                const int b = F.ref(id, "surface"); Handle(Geom_Surface) s = surface(b); flip = flips[b]; const double o = F.real(id, "offset") * MM * (flip ? -1 : 1) * (F.ch(b, "sense") == '-' ? -1 : 1);
                return new Geom_OffsetSurface(s, o);
            }
            case 56: return tube(id, nullptr);
        }
        bad("surface type " + std::to_string(F.type(id)) + " is not known");
    }
    // a rolling-ball blend is a piece of the tube around the path of the middle of the ball
    Handle(Geom_Surface) tube(int id, const std::vector<gp_Pnt>* around) {
        const double r = std::fabs(F.real(id, "range")) * MM; Handle(Geom_Curve) c = curve(F.ref(id, "spine")); if (!(r > 1e-6)) bad("a blend without radius");
        if (std::fabs(std::fabs(F.real(id, "range", 1)) * MM - r) > 1e-6) bad("a blend with two radii");
        Handle(Geom_Circle) o = Handle(Geom_Circle)::DownCast(c);
        if (!o.IsNull() && o->Radius() > r * 1.0001) return new Geom_ToroidalSurface(gp_Ax3(o->Position()), o->Radius(), r);
        Handle(Geom_Line) l = Handle(Geom_Line)::DownCast(c);
        if (!l.IsNull()) return new Geom_CylindricalSurface(gp_Ax3(l->Position().Location(), l->Position().Direction()), r);
        double a = c->FirstParameter(), b = c->LastParameter();
        if (around && !around->empty()) {                                            // only the piece the face needs
            std::vector<double> t; for (auto& q : *around) t.push_back(ownParam(c, q)); std::sort(t.begin(), t.end()); double lo = t.front(), hi = t.back();
            if (c->IsPeriodic()) { const double P = c->Period(); double gap = lo + P - hi; for (size_t i = 0; i + 1 < t.size(); i++) if (t[i + 1] - t[i] > gap) { gap = t[i + 1] - t[i]; lo = t[i + 1]; hi = t[i] + P; } const double m = std::min(0.03 * (hi - lo), gap * 0.4); a = lo - m; b = hi + m; }
            else { const double m = 0.03 * (hi - lo); a = std::max(a, lo - m); b = std::min(b, hi + m); }
        }
        if (!(b - a > 1e-9)) bad("a blend without length");
        GeomFill_Pipe g(new Geom_TrimmedCurve(c, a, b), r); g.Perform(1e-4, Standard_False, GeomAbs_C1, 11, 60); if (!g.IsDone() || g.Surface().IsNull()) bad("a blend can not be rebuilt");
        return g.Surface();
    }

    // -------- topology
    TopoDS_Vertex vertex(int id) {
        auto it = verts.find(id); if (it != verts.end()) return it->second;
        const double t = F.real(id, "tolerance"); TopoDS_Vertex v; bb.MakeVertex(v, F.pnt(F.ref(id, "point"), "pvec"), std::max(1e-5, std::isnan(t) ? 0 : t * MM)); return verts[id] = v;
    }
    void note(const std::string& s) { if (notes.size() < 40) notes.push_back(s); }
    TopoDS_Edge edge(int id) {
        auto it = edges.find(id); if (it != edges.end()) return it->second;
        int f = F.ref(id, "halfedge"); if (!f) bad("an edge without faces");
        int o = F.ref(f, "other"); if (F.ch(f, "sense") == '-' && o) std::swap(f, o); if (F.ch(f, "sense") != '+') o = 0;
        const int vb = F.ref(f, "vertex"), va = o ? F.ref(o, "vertex") : F.ref(F.ref(f, "backward"), "vertex");
        Handle(Geom_Curve) c; const int cid = F.ref(id, "curve"); const double et = F.real(id, "tolerance"), tolE = std::isnan(et) ? 0 : et * MM; std::string why;
        try {
            if (cid) { c = curve(cid); if (F.ch(cid, "sense") == '-') c = c->Reversed(); }
            else for (int h : {f, o}) {                                           // an edge with a tolerance: the curve is kept on each side of it
                const int k = h ? F.ref(h, "curve") : 0; if (!k || !c.IsNull()) continue;
                try { c = curve(k); if ((F.ch(k, "sense") == '-') != (h == o)) c = c->Reversed(); } catch (const std::exception& e) { why = e.what(); } catch (const Standard_Failure&) { why = "a curve on a surface fails"; }
            }
        } catch (const std::exception& e) { why = e.what(); } catch (const Standard_Failure& e) { why = std::string("curve: ") + e.GetMessageString(); }
        TopoDS_Vertex A, B; if (va) A = vertex(va); if (vb) B = vertex(vb);
        if (c.IsNull()) {
            if (!va || !vb || va == vb) bad("an edge has no curve (" + why + ")");
            c = through({BRep_Tool::Pnt(A), BRep_Tool::Pnt(B)}); rough++; note("an edge is replaced by a line (" + why + ")");
        }
        double t1 = c->FirstParameter(), t2 = c->LastParameter(); const double len = Precision::IsInfinite(t1) || Precision::IsInfinite(t2) ? 0 : t2 - t1;
        if (!va && !vb) {
            // a full circle starts at the seam of the round face beside it, so that the repair does not have to cut it in two
            Handle(Geom_Circle) o2 = Handle(Geom_Circle)::DownCast(c);
            if (!o2.IsNull()) for (int h : {f, o}) {
                const int s = h ? F.ref(F.ref(F.ref(h, "loop"), "face"), "surface") : 0, ty = F.type(s); if (ty != 51 && ty != 52 && ty != 53 && ty != 54) continue;
                if (!F.dir(s, "axis").IsParallel(o2->Axis().Direction(), 1e-6)) continue;
                t1 = ElCLib::Parameter(o2->Circ(), o2->Location().Translated(gp_Vec(F.dir(s, "x_axis")) * o2->Radius())); t2 = t1 + c->Period(); break;
            }
            bb.MakeVertex(A, c->Value(t1), 1e-5); B = A;
        }
        else {
            const gp_Pnt a = BRep_Tool::Pnt(A), b = BRep_Tool::Pnt(B); const bool bounded = !c->IsPeriodic() && Handle(Geom_Line)::DownCast(c).IsNull(), closed = bounded && c->Value(t1).Distance(c->Value(t2)) < 1e-5;
            const double eps = std::max(1e-4, tolE);
            if (bounded && !closed && !cid && c->Value(t1).Distance(b) + c->Value(t2).Distance(a) < c->Value(t1).Distance(a) + c->Value(t2).Distance(b)) c = c->Reversed();
            t1 = c->FirstParameter(); t2 = c->LastParameter(); const double x1 = t1, x2 = t2;
            double p1 = bounded && c->Value(t1).Distance(a) < eps ? t1 : ownParam(c, a), p2 = bounded && c->Value(t2).Distance(b) < eps ? t2 : ownParam(c, b);
            if (c->IsPeriodic()) { const double P = c->Period(); while (p2 <= p1 + 1e-9 * P) p2 += P; while (p2 > p1 + P * (1 + 1e-9)) p2 -= P; if (va == vb) p2 = p1 + P; }
            else if (p2 <= p1 + 1e-10 * len) {
                Handle(Geom_BSplineCurve) s = Handle(Geom_BSplineCurve)::DownCast(c); if (!s.IsNull()) s = Handle(Geom_BSplineCurve)::DownCast(s->Copy());
                if (closed && !s.IsNull()) { s->SetPeriodic(); c = s; p1 = ownParam(c, a); p2 = ownParam(c, b); while (p2 <= p1 + 1e-9 * len) p2 += c->Period(); }
                else if (bounded) { note("an edge runs against its curve"); p1 = x1; p2 = x2; } else bad("an edge without length");
            }
            t1 = p1; t2 = p2;
        }
        TopoDS_Edge e; bb.MakeEdge(e, c, std::max(1e-5, tolE)); const double g1 = c->Value(t1).Distance(BRep_Tool::Pnt(A)), g2 = c->Value(t2).Distance(BRep_Tool::Pnt(B)), g = std::max(g1, g2);
        if (g > std::max(0.02, 1.5 * tolE)) { rough++; note("an edge ends " + std::to_string(g) + " mm beside its corner (curve type " + std::to_string(F.type(cid ? cid : F.ref(f, "curve"))) + ")"); } worst = std::max(worst, g);
        bb.UpdateVertex(A, g1 * 1.01 + 1e-6); bb.UpdateVertex(B, g2 * 1.01 + 1e-6);
        bb.Add(e, A.Oriented(TopAbs_FORWARD)); bb.Add(e, B.Oriented(TopAbs_REVERSED)); bb.Range(e, t1, t2);
        return edges[id] = e;
    }
    TopoDS_Face face(int id) {
        const int sid = F.ref(id, "surface"); if (!sid) bad("a face without a surface");
        std::vector<TopoDS_Wire> wires; std::vector<gp_Pnt> pts; std::vector<gp_Vec> tan; std::vector<TopoDS_Edge> used; std::vector<std::vector<TopoDS_Edge>> loops;
        for (int l = F.ref(id, "loop"), g = 0; l && g < 100000; l = F.ref(l, "next"), g++) {
            std::vector<TopoDS_Edge> es; const int h0 = F.ref(l, "halfedge"); int h = h0;
            for (int q = 0; h && q < 100000; q++) { if (const int e = F.ref(h, "edge")) es.push_back(TopoDS::Edge(edge(e).Oriented(F.ch(h, "sense") == '-' ? TopAbs_REVERSED : TopAbs_FORWARD))); h = F.ref(h, "forward"); if (h == h0) break; }
            if (!es.empty()) loops.push_back(es);                                // a loop of one point (the tip of a cone) is put back by the repair
        }
        Handle(Geom_Surface) s; bool back = (F.ch(id, "sense") == '-') != (F.ch(sid, "sense") == '-');
        if (F.type(sid) == 56) {
            for (auto& L : loops) for (auto& e : L) { double a, b; Handle(Geom_Curve) c = BRep_Tool::Curve(e, a, b); for (int i = 0; i <= 8; i++) { gp_Pnt q; gp_Vec t; c->D1(a + (b - a) * i / 8, q, t); if (t.Magnitude() < 1e-12) continue; t.Normalize(); pts.push_back(q); tan.push_back(e.Orientation() == TopAbs_REVERSED ? -t : t); } }
            s = tube(sid, &pts); gp_XYZ m; for (auto& q : pts) m += q.XYZ(); m /= (double)std::max<size_t>(1, pts.size());
            // which side is out: the face lies left of its edges
            Handle(Geom_Curve) sp = curve(F.ref(sid, "spine")); double sum = 0; for (size_t i = 0; i < pts.size(); i++) { gp_Vec n(sp->Value(ownParam(sp, pts[i])), pts[i]); if (n.Magnitude() < 1e-9) continue; n.Normalize(); sum += n.Crossed(tan[i]).Dot(gp_Vec(pts[i], gp_Pnt(m))); }
            Foot f; f.s = new ShapeAnalysis_Surface(s); gp_Pnt q; gp_Vec n; double side = 0; for (size_t i = 0; i < pts.size(); i += 5) if (foot(f, pts[i], q, n)) side += n.Dot(gp_Vec(sp->Value(ownParam(sp, pts[i])), pts[i]));
            back = (sum > 0) != (side > 0);
        } else { s = surface(sid); back = back != flips[sid]; }
        faces++;
        if (loops.empty()) {
            double a, b, c, d; s->Bounds(a, b, c, d); if (std::max({std::fabs(a), std::fabs(b), std::fabs(c), std::fabs(d)}) > 1e50) bad("a face without an end");
            TopoDS_Face f = BRepBuilderAPI_MakeFace(s, 1e-5).Face(); if (back) f.Reverse(); return f;
        }
        TopoDS_Face f; bb.MakeFace(f, s, 1e-5);
        for (auto& L : loops) { TopoDS_Wire w; bb.MakeWire(w); if (back) for (size_t i = L.size(); i-- > 0;) bb.Add(w, L[i].Reversed()); else for (auto& e : L) bb.Add(w, e); w.Closed(Standard_True); bb.Add(f, w); }
        if (back) f.Reverse();
        return f;
    }
    TopoDS_Shell shell(const std::vector<int>& ids) {
        TopoDS_Shell sh; bb.MakeShell(sh); int n = 0;
        for (int f : ids) { std::string why; try { bb.Add(sh, face(f)); n++; } catch (const std::exception& e) { why = e.what(); } catch (const Standard_Failure& e) { why = std::string("kernel: ") + e.GetMessageString(); } if (!why.empty()) { lost++; note("a face is missing: " + why); } }
        if (!n) return TopoDS_Shell(); sh.Closed(n == (int)ids.size()); return sh;
    }
    std::vector<int> facesOf(int sh, const char* first, const char* next) { std::vector<int> v; for (int f = F.ref(sh, first), g = 0; f && g < 2000000; f = F.ref(f, next), g++) v.push_back(f); return v; }

    TopoDS_Shape body(int id) {
        std::vector<TopoDS_Shape> out; std::set<int> seen;
        for (int r = F.ref(id, "region"); r; r = F.ref(r, "next")) {
            if (F.ch(r, "type") != 'S') continue;
            TopoDS_Solid so; bb.MakeSolid(so); int n = 0;
            for (int s = F.ref(r, "shell"); s; s = F.ref(s, "next")) { auto v = facesOf(s, "face", "next"); for (int f : v) seen.insert(f); TopoDS_Shell sh = v.empty() ? TopoDS_Shell() : shell(v); if (!sh.IsNull()) { bb.Add(so, sh); n++; } }
            if (n) out.push_back(repair(so));
        }
        std::vector<int> open;                                                   // sheets: faces with no material on either side
        auto more = [&](int s) { for (auto& v : {facesOf(s, "face", "next"), facesOf(s, "front_face", "next_front")}) for (int f : v) if (seen.insert(f).second) open.push_back(f); };
        for (int r = F.ref(id, "region"); r; r = F.ref(r, "next")) for (int s = F.ref(r, "shell"); s; s = F.ref(s, "next")) more(s);
        for (int s = F.ref(id, "shell"); s; s = F.ref(s, "next")) more(s);
        if (!open.empty()) { TopoDS_Shell sh = shell(open); if (!sh.IsNull()) { sh.Closed(Standard_False); out.push_back(repair(sh)); } }
        if (out.empty()) return TopoDS_Shape(); if (out.size() == 1) return out[0];
        TopoDS_Compound c; bb.MakeCompound(c); for (auto& s : out) bb.Add(c, s); return c;
    }
    TopoDS_Shape repair(const TopoDS_Shape& in) {
        TopoDS_Shape s = in;
        // face by face: curves on the surfaces, seams, tips of cones. Which side is out is known from the file, so the shells are left alone
        Handle(ShapeBuild_ReShape) ctx = new ShapeBuild_ReShape;
        for (TopExp_Explorer x(in, TopAbs_FACE); x.More(); x.Next()) {
            if (work::stopped()) return in;
            try {
                TopoDS_Face f = TopoDS::Face(ctx->Apply(x.Current())); Handle(ShapeFix_Face) ff = new ShapeFix_Face(f); ff->SetContext(ctx); ff->SetPrecision(1e-4); ff->SetMaxTolerance(0.1);
                ff->FixSmallAreaWireMode() = 0; ff->Perform(); if (!ff->Result().IsNull() && !ff->Result().IsSame(f)) ctx->Replace(f, ff->Result());
            } catch (const Standard_Failure& e) { note(std::string("the repair of a face failed: ") + e.GetMessageString()); }
        }
        try { s = ctx->Apply(in); ShapeFix::SameParameter(s, Standard_False, 0.0); ShapeFix_Edge fe; for (TopExp_Explorer x(s, TopAbs_FACE); x.More(); x.Next()) for (TopExp_Explorer y(x.Current(), TopAbs_EDGE); y.More(); y.Next()) fe.FixVertexTolerance(TopoDS::Edge(y.Current()), TopoDS::Face(x.Current())); BRepLib::UpdateTolerances(s); } catch (const Standard_Failure&) { note("the repair of a body failed"); }
        for (TopExp_Explorer x(s, TopAbs_SOLID); x.More() && s.ShapeType() == TopAbs_SOLID; x.Next()) { TopoDS_Solid so = TopoDS::Solid(x.Current()); try { if (BRepLib::OrientClosedSolid(so)) return so; } catch (const Standard_Failure&) {} }
        return s;
    }
};

} // namespace

std::string xtText(const std::string& raw) {
    bool ascii = true, utf = true;
    for (size_t i = 0; i < raw.size(); i++) { unsigned char c = raw[i]; if (c < 0x80) continue; ascii = false; int n = c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1; if (n < 0 || i + n >= raw.size() + 0) { utf = false; break; } while (n--) if (((unsigned char)raw[++i] & 0xC0) != 0x80) { utf = false; break; } if (!utf) break; }
    if (ascii || utf) return raw;
#ifdef _WIN32
    const UINT own = GetACP(); std::vector<UINT> pages; if (own == 932 || own == 936 || own == 949 || own == 950) pages.push_back(own);
    for (UINT p : {950u, 936u, 932u, 1252u}) pages.push_back(p);
    for (UINT p : pages) {
        int n = MultiByteToWideChar(p, MB_ERR_INVALID_CHARS, raw.data(), (int)raw.size(), nullptr, 0); if (n <= 0) continue;
        std::wstring w(n, 0); MultiByteToWideChar(p, 0, raw.data(), (int)raw.size(), &w[0], n);
        int m = WideCharToMultiByte(CP_UTF8, 0, w.data(), n, nullptr, 0, nullptr, nullptr); std::string s(m, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), n, &s[0], m, nullptr, nullptr); return s;
    }
#endif
    std::string s = raw; for (char& c : s) if ((unsigned char)c >= 0x80) c = '?'; return s;
}

bool readParasolid(const std::string& data, std::vector<XtPart>& parts, XtReport& rep, std::string& err) {
    File F;
    try { F.parse(data); } catch (const std::exception& e) { err = std::string(e.what()) == "canceled" ? "canceled" : std::string("Parasolid file: ") + e.what(); return false; }
    rep.version = F.version;
    std::vector<int> bodies, asms; std::set<int> placed;
    for (auto& n : F.nodes) { if (n.second.type == 12) bodies.push_back(n.first); if (n.second.type == 10) asms.push_back(n.first); if (n.second.type == 11) placed.insert(F.ref(n.first, "part")); }
    std::sort(bodies.begin(), bodies.end()); std::sort(asms.begin(), asms.end());
    if (bodies.empty()) { err = "the Parasolid file has no bodies"; return false; }
    std::vector<TopoDS_Shape> shapes(bodies.size()); std::vector<std::string> names; std::vector<std::unique_ptr<Builder>> made(bodies.size()); std::map<int, size_t> at;
    for (size_t i = 0; i < bodies.size(); i++) { at[bodies[i]] = i; std::string n = F.nameOf(bodies[i]); names.push_back(n.empty() ? "part " + std::to_string(i + 1) : n); }
    work::many(bodies.size(), [&](size_t i) {
        work::Item line("Building " + names[i]); made[i].reset(new Builder(F));
        try { if (F.ref(bodies[i], "body_type") != 2) shapes[i] = made[i]->body(bodies[i]); } catch (const Standard_Failure& e) { made[i]->note(names[i] + ": " + e.GetMessageString()); } catch (const std::exception& e) { made[i]->note(names[i] + ": " + e.what()); }
        if (shapes[i].IsNull()) line.fail(F.ref(bodies[i], "body_type") == 2 ? "only lines, no surface" : "can not be built"); else if (made[i]->lost) line.fail(std::to_string(made[i]->lost) + " faces are missing");
    }, "Building part", 0.10f, 0.58f);
    if (work::stopped()) { err = "canceled"; return false; }
    for (size_t i = 0; i < bodies.size(); i++) if (made[i]) {
        rep.bodies++; rep.faces += made[i]->faces; rep.lostFaces += made[i]->lost; rep.roughEdges += made[i]->rough; rep.worst = std::max(rep.worst, made[i]->worst); if (shapes[i].IsNull()) rep.wires++;
        for (auto& s : made[i]->notes) if (rep.notes.size() < 200) rep.notes.push_back(names[i] + ": " + s);
    }
    // the assembly: every instance places a body or another assembly
    auto place = [&](int inst) {
        gp_Trsf t; const int x = F.ref(inst, "transform"); if (!x) return t; const double *r = F.find(x, "rotation"), *m = F.find(x, "translation"); double s = F.real(x, "scale"); if (!r || !m) return t; if (std::isnan(s) || s == 0) s = 1;
        t.SetValues(r[0] * s, r[1] * s, r[2] * s, m[0] * MM * s, r[3] * s, r[4] * s, r[5] * s, m[1] * MM * s, r[6] * s, r[7] * s, r[8] * s, m[2] * MM * s); return t;
    };
    std::function<void(int, const gp_Trsf&, int)> walk = [&](int id, const gp_Trsf& t, int deep) {
        if (deep > 60) return;
        if (F.type(id) == 12) {
            const TopoDS_Shape& s = shapes[at[id]]; if (s.IsNull()) return; TopoDS_Shape q = s;
            if (t.Form() != gp_Identity) q = std::fabs(t.ScaleFactor() - 1) > 1e-9 || t.IsNegative() ? BRepBuilderAPI_Transform(s, t, Standard_True).Shape() : s.Moved(TopLoc_Location(t));
            parts.push_back({q, names[at[id]]}); return;
        }
        for (int i = F.ref(id, "sub_instance"), g = 0; i && g < 1000000; i = F.ref(i, "next_in_part"), g++) walk(F.ref(i, "part"), t * place(i), deep + 1);
    };
    try { for (int a : asms) if (!placed.count(a)) walk(a, gp_Trsf(), 0); for (int b : bodies) if (!placed.count(b)) walk(b, gp_Trsf(), 0); }
    catch (const Standard_Failure& e) { err = std::string("Parasolid assembly: ") + e.GetMessageString(); return false; }
    rep.parts = (int)parts.size(); if (parts.empty()) { err = "nothing in the Parasolid file could be built"; return false; }
    return true;
}

} // namespace io
} // namespace c4d
