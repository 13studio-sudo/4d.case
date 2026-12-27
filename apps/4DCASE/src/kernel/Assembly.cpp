// 4D CASE - assembly solver (see Assembly.h, docs/ASSEMBLY.md)
#include "kernel/Assembly.h"
#include "kernel/Document.h"
#include "kernel/Features.h"
#include "core/Util.h"
#include "core/Expr.h"
#include <algorithm>
#include <functional>
#include <set>
#include <cmath>

namespace c4d {
static const double ANG = 20.0, D2R = M_PI / 180;          // one radian weighs as much as 20 mm
M4 AsmPose::mat() const { M4 m; V3 x = q.rotate({1, 0, 0}), y = q.rotate({0, 1, 0}), z = q.rotate({0, 0, 1}); 
    m(0, 0) = x.x; m(1, 0) = x.y; m(2, 0) = x.z; m(0, 1) = y.x; m(1, 1) = y.y; m(2, 1) = y.z; m(0, 2) = z.x; m(1, 2) = z.y; m(2, 2) = z.z; m(0, 3) = p.x; m(1, 3) = p.y; m(2, 3) = p.z; return m; }
static V3 v3(const gp_Pnt& p) { return {p.X(), p.Y(), p.Z()}; }
static V3 v3(const gp_Dir& p) { return {p.X(), p.Y(), p.Z()}; }
static double wrap(double a) { return a - 2 * M_PI * std::round(a / (2 * M_PI)); }
static bool globMatch(const char* p, const char* s) { if (!*p) return !*s; if (*p == '*') return globMatch(p + 1, s) || (*s && globMatch(p, s + 1)); return *s && *p == *s && globMatch(p + 1, s + 1); }
static bool angular(AsmRun::T t) { return t == AsmRun::Rev || t == AsmRun::Cyl; }

bool asmGlob(const std::string& p, const std::string& s) { return globMatch(p.c_str(), s.c_str()); }
std::string groupLeaf(const std::string& g) { size_t k = g.rfind('/'); return k == std::string::npos ? g : g.substr(k + 1); }
std::string groupParent(const std::string& g) { size_t k = g.rfind('/'); return k == std::string::npos ? std::string() : g.substr(0, k); }
bool groupHas(const std::string& path, const std::string& pat) {
    if (path.empty()) return false; if (path == pat || asmGlob(pat, path)) return true; if (path.find('/') == std::string::npos) return false;
    std::vector<size_t> cut{0}; for (size_t i = 0; i < path.size(); i++) if (path[i] == '/') cut.push_back(i + 1); cut.push_back(path.size() + 1);
    for (size_t a = 0; a + 1 < cut.size(); a++) for (size_t b = a + 1; b < cut.size(); b++) if (asmGlob(pat, path.substr(cut[a], cut[b] - cut[a] - 1))) return true;
    return false;
}
int AsmRun::joint(const std::string& n) const { for (size_t i = 0; i < joints.size(); i++) if (joints[i].name == n) return (int)i; return -1; }
int AsmRun::comp(const std::string& n) const { for (size_t i = 0; i < comps.size(); i++) if (comps[i].name == n) return (int)i; return -1; }

void AsmRun::compile(Document& d) {
    comps.clear(); joints.clear(); couples.clear(); springs.clear(); belts.clear(); islands.clear(); poses.clear(); meshes.clear(); error.clear();
    const json& A = d.asmDef; comps.push_back({"ground", {}, {}, true, true}); if (!A.is_object()) return;
    auto err = [&](const std::string& s) { if (error.empty()) error = s; };
    const ModelState& st = d.state(); std::map<int, std::pair<int, int>> own; std::map<std::string, int> byName;
    for (auto& b : st.bodies) byName[b.name] = b.id;
    if (A.contains("comps")) for (auto& kv : A["comps"].items()) {
        int ci = kv.key() == "ground" ? 0 : (int)comps.size(); if (ci) comps.push_back({kv.key()});
        json l = kv.value().is_array() ? kv.value() : json::array({kv.value()});
        for (auto& e : l) { std::string s = e; bool any = false; int pr = s.rfind("group:", 0) == 0 ? 1 : s.find('*') != std::string::npos ? 2 : 3;
            for (auto& b : st.bodies) { bool m; if (pr == 1) { auto it = d.bodyProps.find(b.id); m = it != d.bodyProps.end() && groupHas(it->second.group, s.substr(6)); } else if (pr == 2) m = globMatch(s.c_str(), b.name.c_str()); else m = b.name == s;
                if (m) { any = true; auto& o = own[b.id]; if (pr >= o.second) o = {ci, pr}; } }
            if (!any) err("component " + kv.key() + ": no body matches " + s); }
    }
    for (auto& o : own) comps[o.second.first].bodies.push_back(o.first);
    auto cidx = [&](const json& j, const char* k) { std::string n = jget(j, k, std::string("ground")); int i = comp(n); if (i < 0) { err("no component named " + n); return 0; } return i; };
    if (A.contains("joints")) for (auto& j : A["joints"]) { try {
        static const std::map<std::string, T> ty = {{"fixed", Fixed}, {"rev", Rev}, {"slide", Slide}, {"cyl", Cyl}, {"ball", Ball}, {"planar", Planar}, {"inline", Inline}, {"pin", Pin}};
        Joint J; J.name = j.at("name"); auto it = ty.find(j.at("type").get<std::string>()); if (it == ty.end()) throw std::runtime_error("type: fixed rev slide cyl ball planar inline pin");
        J.type = it->second; J.a = cidx(j, "a"); J.b = cidx(j, "b"); json fr = j; if (J.type == Pin) fr.erase("x"); gp_Ax2 f = partFrame(fr); J.P = v3(f.Location()); J.X = v3(f.XDirection()); J.Y = v3(f.YDirection()); J.Z = v3(f.Direction());
        if (J.type == Pin) { json u = {{"ax", j.at("x")}}; J.UB = v3(partFrame(u).Direction()); }
        if (j.contains("lim")) { J.lim = true; J.lo = j["lim"].at(0); J.hi = j["lim"].at(1); } J.drv = jget(j, "drv", false); joints.push_back(J);
    } catch (std::exception& e) { err(std::string("joint ") + jget(j, "name", std::string("?")) + ": " + e.what()); } }
    if (A.contains("couple")) for (auto& c : A["couple"]) { Couple C; C.name = jget(c, "name", std::string("coupling"));      // {a, b, ratio}: b = ratio * a   or {terms: [[joint, k], ...], c}
        if (c.contains("terms")) { for (auto& q : c["terms"]) { int j = joint(q.at(0)); if (j < 0) err("no joint named " + q.at(0).get<std::string>()); else C.t.push_back({j, q.at(1)}); } C.c = jget(c, "c", 0.0); }
        else { int a = joint(jget(c, "a", std::string())), b = joint(jget(c, "b", std::string())); if (a < 0 || b < 0) { err("coupling " + C.name + ": unknown joint"); continue; } C.t = {{b, 1.0}, {a, -jget(c, "ratio", 1.0)}}; C.c = jget(c, "c", 0.0); }
        couples.push_back(C); }
    if (A.contains("springs")) for (auto& s : A["springs"]) { auto b = byName.find(jget(s, "body", std::string())); if (b == byName.end()) { err("spring: no body " + jget(s, "body", std::string())); continue; } json a = {{"at", s.at("at")}}, e = {{"at", s.at("bt")}}; springs.push_back({b->second, cidx(s, "a"), cidx(s, "b"), v3(partFrame(a).Location()), v3(partFrame(e).Location())}); }
    if (A.contains("belts")) for (auto& s : A["belts"]) { auto b = byName.find(jget(s, "body", std::string())); int j = joint(jget(s, "joint", std::string())); if (b == byName.end() || j < 0) { err("belt: unknown body or joint"); continue; }
        Belt B; B.body = b->second; B.path = std::make_shared<BeltPath>(s); gp_Trsf F; F.SetTransformation(gp_Ax3(partFrame(s)), gp_Ax3()); B.F = F; B.Fi = F.Inverted(); B.joint = j; B.r = jget(s, "z", 20.0) * B.path->p / (2 * M_PI) * jget(s, "sign", 1.0); belts.push_back(B); }
    home();
}
void AsmRun::home() { for (auto& c : comps) c.pose = AsmPose(); for (auto& j : joints) j.val = 0; for (auto& I : islands) I.last.clear(); poses.clear(); meshes.clear(); on = false; t = 0; worst = 0; islands.clear(); }

double AsmRun::raw(const Joint& j, const AsmPose& a, const AsmPose& b) const {
    if (angular(j.type)) { V3 x = b.dir(j.X); return std::atan2(x.dot(a.dir(j.Y)), x.dot(a.dir(j.X))); }
    return (b.pt(j.P) - a.pt(j.P)).dot(a.dir(j.Z));
}
double AsmRun::value(int i) const { const Joint& j = joints[i]; double v = raw(j, comps[j.a].pose, comps[j.b].pose); if (angular(j.type)) return (j.val + wrap(v - j.val)) / D2R; return v; }

int AsmRun::resid(const Joint& j, const AsmPose& a, const AsmPose& b, double* r) const {
    int n = 0; V3 d = b.pt(j.P) - a.pt(j.P); V3 xa = a.dir(j.X), ya = a.dir(j.Y), za = a.dir(j.Z);
    if (j.type == Pin) { r[0] = ANG * (za.dot(b.dir(j.UB)) - j.Z.dot(j.UB)); return 1; }
    if (j.type == Slide || j.type == Cyl || j.type == Inline) { r[n++] = d.dot(xa); r[n++] = d.dot(ya); }
    else if (j.type == Planar) r[n++] = d.dot(za); else { r[n++] = d.x; r[n++] = d.y; r[n++] = d.z; }
    if (j.type == Rev || j.type == Cyl || j.type == Planar || j.type == Slide || j.type == Fixed) { V3 zb = b.dir(j.Z); r[n++] = ANG * zb.dot(xa); r[n++] = ANG * zb.dot(ya); if (zb.dot(za) < 0) r[n - 1] += ANG * 2; }
    if (j.type == Slide || j.type == Fixed) { V3 xb = b.dir(j.X); r[n++] = ANG * std::atan2(xb.dot(ya), xb.dot(xa)); }
    return n;
}

// values that follow from the drivers alone, and the components they place directly
void AsmRun::propagate(const std::map<int, double>& drive) {
    for (auto& j : joints) j.known = false; for (auto& c : couples) c.used = false; for (auto& c : comps) c.known = c.ground;
    for (auto& d : drive) { joints[d.first].known = true; joints[d.first].val = angular(joints[d.first].type) ? d.second * D2R : d.second; }
    // coupling terms use degrees / mm
    auto get = [&](int i) { return angular(joints[i].type) ? joints[i].val / D2R : joints[i].val; };
    for (bool ch = true; ch;) { ch = false; for (auto& c : couples) if (!c.used) { int un = -1, k = 0; double s = c.c; for (size_t i = 0; i < c.t.size(); i++) if (!joints[c.t[i].first].known) { un = (int)i; k++; } else s -= c.t[i].second * get(c.t[i].first);
        if (k == 1) { auto& j = joints[c.t[un].first]; double v = s / c.t[un].second; j.val = angular(j.type) ? v * D2R : v; j.known = true; c.used = ch = true; } else if (k == 0) c.used = true; } }
    for (bool ch = true; ch;) { ch = false; for (auto& j : joints) { bool full = (j.known && (j.type == Rev || j.type == Slide)) || j.type == Fixed; if (!full || comps[j.a].known == comps[j.b].known) continue;
        bool fw = comps[j.a].known; double v = j.type == Fixed ? 0 : fw ? j.val : -j.val; const AsmPose& B = comps[fw ? j.a : j.b].pose; AsmPose R; if (j.type == Rev) { R.q = Quat::axisAngle(j.Z, v); R.p = j.P - R.q.rotate(j.P); } else if (j.type == Slide) R.p = j.Z * v;
        AsmPose& O = comps[fw ? j.b : j.a].pose; O.q = (B.q * R.q).normalized(); O.p = B.q.rotate(R.p) + B.p; comps[fw ? j.b : j.a].known = true; ch = true; } }
}

void AsmRun::newton(Island& I) {
    int n = (int)I.comps.size() * 6; if (!n) return; std::map<int, int> at; for (size_t i = 0; i < I.comps.size(); i++) at[I.comps[i]] = (int)i * 6;
    // rotation centre per component: the middle of its joints
    std::vector<V3> cen(I.comps.size()); std::vector<int> cnt(I.comps.size(), 0); for (int j : I.joints) for (int c : {joints[j].a, joints[j].b}) if (at.count(c)) { int k = at[c] / 6; cen[k] += joints[j].P; cnt[k]++; } for (size_t i = 0; i < cen.size(); i++) if (cnt[i]) cen[i] = cen[i] / cnt[i];
    auto moved = [&](int c, int dof, double h) { AsmPose P = comps[c].pose; V3 ax(dof % 3 == 0, dof % 3 == 1, dof % 3 == 2); if (dof >= 3) P.p += ax * h; else { V3 w = P.pt(cen[at[c] / 6]); Quat q = Quat::axisAngle(ax, h / ANG); P.p = q.rotate(P.p - w) + w; P.q = q * P.q; } return P; };
    double lam = 1e-9, best = 1e300;
    for (int it = 0; it < 40; it++) {
        std::vector<double> H(n * n, 0.0), g(n, 0.0); double cost = 0;
        auto block = [&](const std::vector<int>& cs, int m, const std::function<void(const std::map<int, AsmPose>&, double*)>& f) {
            std::map<int, AsmPose> P; for (int c : cs) P[c] = comps[c].pose; double r0[8], r1[8]; f(P, r0); for (int k = 0; k < m; k++) cost += r0[k] * r0[k];
            std::vector<int> cols; std::vector<std::array<double, 8>> J; const double h = 1e-5;
            for (int c : cs) if (at.count(c)) for (int q = 0; q < 6; q++) { auto s = P[c]; P[c] = moved(c, q, h); f(P, r1); P[c] = s; std::array<double, 8> v{}; for (int k = 0; k < m; k++) v[k] = (r1[k] - r0[k]) / h; cols.push_back(at[c] + q); J.push_back(v); }
            for (size_t a = 0; a < cols.size(); a++) { double s = 0; for (int k = 0; k < m; k++) s += J[a][k] * r0[k]; g[cols[a]] -= s; for (size_t b = 0; b < cols.size(); b++) { double u = 0; for (int k = 0; k < m; k++) u += J[a][k] * J[b][k]; H[cols[a] * n + cols[b]] += u; } } };
        auto uniq = [](std::vector<int> v) { std::sort(v.begin(), v.end()); v.erase(std::unique(v.begin(), v.end()), v.end()); return v; };
        for (int ji : I.joints) { const Joint& j = joints[ji]; double tmp[8]; int m = resid(j, comps[j.a].pose, comps[j.b].pose, tmp); block(uniq({j.a, j.b}), m, [&](const std::map<int, AsmPose>& P, double* r) { resid(j, P.at(j.a), P.at(j.b), r); });
            if (j.known) block(uniq({j.a, j.b}), 1, [&](const std::map<int, AsmPose>& P, double* r) { double v = raw(j, P.at(j.a), P.at(j.b)); r[0] = angular(j.type) ? ANG * wrap(v - j.val) : v - j.val; }); }
        for (int ci : I.couples) { const Couple& c = couples[ci]; std::vector<int> cs; for (auto& q : c.t) { cs.push_back(joints[q.first].a); cs.push_back(joints[q.first].b); }
            block(uniq(cs), 1, [&](const std::map<int, AsmPose>& P, double* r) { double s = -c.c; for (auto& q : c.t) { const Joint& j = joints[q.first]; double v = raw(j, P.at(j.a), P.at(j.b)); if (angular(j.type)) v = (j.val + wrap(v - j.val)) / D2R; s += q.second * v; } r[0] = s; }); }
        if (cost < 1e-14) break; if (it > 8 && cost > best * 0.999 && cost < 1e-6) break; best = std::min(best, cost);
        // Cholesky with a small damping, so free directions (a rod turning on its own axis) stay where they are
        std::vector<double> L; bool ok = false; for (int tr = 0; tr < 8 && !ok; tr++) { L = H; for (int i = 0; i < n; i++) L[i * n + i] += lam + 1e-10 * H[i * n + i]; ok = true;
            for (int i = 0; i < n && ok; i++) for (int k = 0; k <= i; k++) { double s = L[i * n + k]; for (int q = 0; q < k; q++) s -= L[i * n + q] * L[k * n + q]; if (i == k) { if (s <= 0) { ok = false; break; } L[i * n + i] = std::sqrt(s); } else L[i * n + k] = s / L[k * n + k]; } if (!ok) lam = std::max(lam * 100, 1e-8); }
        if (!ok) break; std::vector<double> x = g; for (int i = 0; i < n; i++) { for (int k = 0; k < i; k++) x[i] -= L[i * n + k] * x[k]; x[i] /= L[i * n + i]; } for (int i = n - 1; i >= 0; i--) { for (int k = i + 1; k < n; k++) x[i] -= L[k * n + i] * x[k]; x[i] /= L[i * n + i]; }
        double mx = 0; for (double v : x) mx = std::max(mx, std::fabs(v)); double sc = mx > 12 ? 12 / mx : 1;                       // at most about 35 degrees or 12 mm in one step
        for (size_t i = 0; i < I.comps.size(); i++) { AsmPose& P = comps[I.comps[i]].pose; V3 w = P.pt(cen[i]); V3 rv(x[6 * i], x[6 * i + 1], x[6 * i + 2]); rv = rv * (sc / ANG); V3 tr(x[6 * i + 3], x[6 * i + 4], x[6 * i + 5]); double a = rv.len(); Quat q = a > 1e-14 ? Quat::axisAngle(rv, a) : Quat(); P.p = q.rotate(P.p - w) + w + tr * sc; P.q = (q * P.q).normalized(); }
        if (mx < 1e-9) break;
    }
}

bool AsmRun::solve(Document& d, double time) {
    if (!d.asmDef.is_object()) return true; t = time; on = true; const json& A = d.asmDef; std::map<int, double> drv;
    auto& P = Expr::params(); auto keep = P; for (auto& q : d.params) P[q.first] = q.second; P["t"] = time;
    auto take = [&](const json& o) { for (auto& kv : o.items()) { int j = joint(kv.key()); if (j < 0) { error = "drive: no joint named " + kv.key(); continue; } if (kv.value().is_null()) { drv.erase(j); continue; } double v = 0; std::string e; if (kv.value().is_number()) v = kv.value(); else if (!Expr::eval(kv.value().get<std::string>(), ExprKind::Scalar, v, &e)) { error = "drive " + kv.key() + ": " + e; continue; } drv[j] = v; } };
    for (size_t i = 0; i < joints.size(); i++) if (joints[i].drv) drv[(int)i] = 0;
    if (A.contains("drive")) take(A["drive"]); dur = 4; if (A.contains("studies") && !study.empty() && A["studies"].contains(study)) { const json& s = A["studies"][study]; dur = jget(s, "dur", 4.0); if (s.contains("drive")) take(s["drive"]); }
    for (auto& m : manual) { int j = joint(m.first); if (j >= 0) drv[j] = m.second; }
    P = keep;
    propagate(drv);
    if (islands.empty()) {                                 // groups of components that must be solved together
        std::vector<int> par(comps.size()); for (size_t i = 0; i < par.size(); i++) par[i] = (int)i; std::function<int(int)> f = [&](int i) { return par[i] == i ? i : par[i] = f(par[i]); };
        for (auto& j : joints) if (!comps[j.a].known && !comps[j.b].known) par[f(j.a)] = f(j.b);
        for (auto& c : couples) if (!c.used) { int r = -1; for (auto& q : c.t) for (int k : {joints[q.first].a, joints[q.first].b}) if (!comps[k].known) { if (r < 0) r = k; else par[f(k)] = f(r); } }
        std::map<int, int> id; for (size_t i = 0; i < comps.size(); i++) if (!comps[i].known) { int r = f((int)i); if (!id.count(r)) { id[r] = (int)islands.size(); islands.push_back({}); } comps[i].island = id[r]; islands[id[r]].comps.push_back((int)i); }
        for (size_t i = 0; i < joints.size(); i++) { int c = !comps[joints[i].a].known ? joints[i].a : !comps[joints[i].b].known ? joints[i].b : -1; if (c >= 0) islands[comps[c].island].joints.push_back((int)i); }
        for (size_t i = 0; i < couples.size(); i++) if (!couples[i].used) for (auto& q : couples[i].t) { int c = !comps[joints[q.first].a].known ? joints[q.first].a : !comps[joints[q.first].b].known ? joints[q.first].b : -1; if (c >= 0) { islands[comps[c].island].couples.push_back((int)i); break; } }
        // known joints that lead into the island: large steps are cut into small ones so the solution stays on its branch
        for (auto& I : islands) { std::set<int> todo; for (int j : I.joints) { if (joints[j].known) todo.insert(j); for (int c : {joints[j].a, joints[j].b}) if (comps[c].known && !comps[c].ground) for (size_t q = 0; q < joints.size(); q++) if (joints[q].known && (joints[q].a == c || joints[q].b == c)) todo.insert((int)q); } I.edge.assign(todo.begin(), todo.end()); }
    }
    std::vector<double> want(joints.size()); std::vector<AsmPose> kp(comps.size()); for (size_t i = 0; i < joints.size(); i++) want[i] = joints[i].val; for (size_t i = 0; i < comps.size(); i++) kp[i] = comps[i].pose;
    for (auto& I : islands) { int sub = 1; std::map<int, double> dl; for (int e : I.edge) { bool ang = angular(joints[e].type); double a = I.last.count(e) ? I.last[e] : 0, dd = want[e] - a; if (ang) dd = wrap(dd); dl[e] = dd; sub = std::max(sub, (int)std::ceil(std::fabs(dd) / (ang ? 20 * D2R : 3.0))); }
        for (int s = 1; s <= sub; s++) { if (s < sub) { std::map<int, double> dd = drv; for (int e : I.edge) { double v = want[e] - dl[e] * (1 - double(s) / sub); dd[e] = angular(joints[e].type) ? v / D2R : v; } auto un = comps; propagate(dd); for (int c : I.comps) comps[c].pose = un[c].pose; }
            else if (sub > 1) { propagate(drv); }
            newton(I); }
        for (int e : I.edge) I.last[e] = want[e]; }
    worst = 0; worstName.clear(); for (auto& j : joints) { double r[8]; int n = resid(j, comps[j.a].pose, comps[j.b].pose, r); double s = 0; for (int k = 0; k < n; k++) s += r[k] * r[k]; s = std::sqrt(s); if (s > worst) { worst = s; worstName = j.name; } j.val = angular(j.type) ? j.val + wrap(raw(j, comps[j.a].pose, comps[j.b].pose) - j.val) : raw(j, comps[j.a].pose, comps[j.b].pose); }
    publish(d); return worst < 0.02;
}

// a running belt bends where it was straight: its mesh and edge lines need points all along it
void AsmRun::refineBelt(Belt& B) {
    auto f = std::make_shared<MeshData>(*B.src); f->gpuStamp = 0; f->fine = nullptr; const double L = B.path->L, lim = 0.7; auto& sv = B.sv; std::vector<uint32_t> I = f->idx; std::vector<int> F = f->triFace; F.resize(I.size() / 3, 1);
    auto uv = [&](const std::vector<float>& v, std::vector<float>& o) { o.resize(v.size()); for (size_t i = 0; i + 2 < v.size(); i += 3) { gp_Pnt p(v[i], v[i + 1], v[i + 2]); p.Transform(B.Fi); double s, q; B.path->nearest(p.X(), p.Y(), s, q); o[i] = (float)s; o[i + 1] = (float)q; o[i + 2] = (float)p.Z(); } }; uv(f->pos, sv);
    auto ds = [&](float a, float b) { return std::remainder((double)b - a, L); };
    for (int pass = 0; pass < 14; pass++) { std::map<std::pair<uint32_t, uint32_t>, uint32_t> mid; std::vector<uint32_t> J; std::vector<int> G; bool any = false;
        auto half = [&](uint32_t a, uint32_t b) -> int { double e = ds(sv[3 * a], sv[3 * b]); if (std::fabs(e) <= lim) return -1; auto k = std::minmax(a, b); auto it = mid.find(k); if (it != mid.end()) return (int)it->second; uint32_t n = (uint32_t)(sv.size() / 3);
            float s = (float)(sv[3 * a] + e / 2), q = (sv[3 * a + 1] + sv[3 * b + 1]) / 2, z = (sv[3 * a + 2] + sv[3 * b + 2]) / 2; for (float w : {s, q, z}) sv.push_back(w); gp_Pnt p = B.path->at(s, q); p.SetZ(z); p.Transform(B.F); f->pos.push_back((float)p.X()); f->pos.push_back((float)p.Y()); f->pos.push_back((float)p.Z());
            V3 m(f->nrm[3 * a] + f->nrm[3 * b], f->nrm[3 * a + 1] + f->nrm[3 * b + 1], f->nrm[3 * a + 2] + f->nrm[3 * b + 2]); if (m.len() > 1e-9) m = m.norm(); f->nrm.push_back((float)m.x); f->nrm.push_back((float)m.y); f->nrm.push_back((float)m.z); mid[k] = n; return (int)n; };
        for (size_t t = 0; t + 2 < I.size(); t += 3) { uint32_t v[3] = {I[t], I[t + 1], I[t + 2]}; int h[3]; int n = 0; for (int k = 0; k < 3; k++) { h[k] = half(v[k], v[(k + 1) % 3]); n += h[k] >= 0; } auto put = [&](uint32_t a, uint32_t b, uint32_t c) { J.push_back(a); J.push_back(b); J.push_back(c); G.push_back(F[t / 3]); };
            if (!n) put(v[0], v[1], v[2]); else { any = true; if (n == 3) { put(v[0], h[0], h[2]); put(h[0], v[1], h[1]); put(h[2], h[1], v[2]); put(h[0], h[1], h[2]); }
                else if (n == 1) { int k = h[0] >= 0 ? 0 : h[1] >= 0 ? 1 : 2; put(v[k], h[k], v[(k + 2) % 3]); put(h[k], v[(k + 1) % 3], v[(k + 2) % 3]); }
                else { int k = h[0] < 0 ? 0 : h[1] < 0 ? 1 : 2; uint32_t a = v[k], b = v[(k + 1) % 3], c = v[(k + 2) % 3]; uint32_t bc = h[(k + 1) % 3], ca = h[(k + 2) % 3]; put(c, ca, bc); put(ca, a, bc); put(a, b, bc); } } }
        I = J; F = G; if (!any) break; }
    f->idx = I; f->triFace = F; B.es.clear();
    for (auto& e : f->edges) { std::vector<float> o, r; uv(e, o); for (size_t i = 0; i + 2 < o.size(); i += 3) { if (i) { double q = ds(o[i - 3], o[i]); int n = std::max(1, (int)std::ceil(std::fabs(q) / lim)); for (int k = 1; k < n; k++) { double w = (double)k / n; r.push_back((float)(o[i - 3] + q * w)); r.push_back((float)(o[i - 2] + (o[i + 1] - o[i - 2]) * w)); r.push_back((float)(o[i - 1] + (o[i + 2] - o[i - 1]) * w)); } } for (int k = 0; k < 3; k++) r.push_back(o[i + k]); } B.es.push_back(r); e.assign(r.size(), 0.f); }
    B.fine = f;
}

void AsmRun::publish(Document& d) {
    poses.clear(); meshes.clear(); for (auto& c : comps) { double a = std::fabs(c.pose.q.x) + std::fabs(c.pose.q.y) + std::fabs(c.pose.q.z) + c.pose.p.len(); if (a < 1e-9) continue; M4 m = c.pose.mat(); for (int b : c.bodies) poses[b] = m; }
    for (auto& s : springs) { V3 a = comps[s.a].pose.pt(s.A), b = comps[s.b].pose.pt(s.B), u = (s.B - s.A), v = b - a; double k = v.len() / u.len(); V3 z = u.norm(), w = v.norm(); V3 ax = z.cross(w); double an = std::atan2(ax.len(), z.dot(w)); Quat q = ax.len() > 1e-12 ? Quat::axisAngle(ax, an) : Quat();
        M4 S; double zz[3] = {z.x, z.y, z.z}; for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) S(r, c) = (r == c) + (k - 1) * zz[r] * zz[c]; AsmPose R; R.q = q; M4 M = R.mat() * S; V3 o = a - M.point(s.A); M(0, 3) = o.x; M(1, 3) = o.y; M(2, 3) = o.z; poses[s.body] = M; }
    const ModelState& st = d.state();
    for (auto& B : belts) { const Body* b = nullptr; for (auto& q : st.bodies) if (q.id == B.body) b = &q; if (!b || !b->mesh) continue; double sh = joints[B.joint].val * B.r; sh = std::fmod(sh, B.path->L);
        if (B.src != b->mesh) { B.src = b->mesh; B.last = 1e300; refineBelt(B); }
        if (std::fabs(sh) < 1e-6) continue; if (std::fabs(sh - B.last) > 1e-6) { B.last = sh; auto m = std::make_shared<MeshData>(*B.fine); auto run = [&](std::vector<float>& v, std::vector<float>* nrm, const std::vector<float>& o) { for (size_t i = 0; i + 2 < v.size(); i += 3) { double d0, d1; if (nrm) B.path->at(o[i], 0, &d0); gp_Pnt p = B.path->at(o[i] + sh, o[i + 1], &d1); p.SetZ(o[i + 2]); p.Transform(B.F); v[i] = (float)p.X(); v[i + 1] = (float)p.Y(); v[i + 2] = (float)p.Z();
                    if (nrm) { gp_Vec q((*nrm)[i], (*nrm)[i + 1], (*nrm)[i + 2]); q.Transform(B.Fi); q.Rotate(gp_Ax1(gp_Pnt(), gp_Dir(0, 0, 1)), d1 - d0); q.Transform(B.F); (*nrm)[i] = (float)q.X(); (*nrm)[i + 1] = (float)q.Y(); (*nrm)[i + 2] = (float)q.Z(); } } };
                run(m->pos, &m->nrm, B.sv); for (size_t i = 0; i < m->edges.size(); i++) run(m->edges[i], nullptr, B.es[i]); m->verts.clear(); B.out = m; }
        meshes[B.body] = B.out; }
}

json AsmRun::report() const {
    json r = {{"study", study}, {"t", t}, {"dur", dur}, {"components", (int)comps.size() - 1}, {"joints", (int)joints.size()}, {"islands", (int)islands.size()}, {"worst", worst}, {"worstJoint", worstName}, {"closed", worst < 0.02}}; if (!error.empty()) r["error"] = error;
    json over = json::array(); for (size_t i = 0; i < joints.size(); i++) if (joints[i].lim) { double v = value((int)i); if (v < joints[i].lo - 1e-3 || v > joints[i].hi + 1e-3) over.push_back({joints[i].name, v}); } if (!over.empty()) r["outside_limits"] = over; return r;
}

static std::map<int, std::pair<std::shared_ptr<AsmRun>, std::pair<int, int>>>& runs() { static std::map<int, std::pair<std::shared_ptr<AsmRun>, std::pair<int, int>>> m; return m; }
AsmRun& asmRun(Document& d) {
    auto& e = runs()[d.uid]; d.state(); std::pair<int, int> stamp{d.asmRev, d.regenCount()};
    if (!e.first) { e.first = std::make_shared<AsmRun>(); e.second = {-1, -1}; }
    if (e.second != stamp) { bool was = e.first->on; double t = e.first->t; e.first->compile(d); e.second = stamp; if (was) e.first->solve(d, t); }
    return *e.first;
}
void asmFree(int uid) { runs().erase(uid); }
}
