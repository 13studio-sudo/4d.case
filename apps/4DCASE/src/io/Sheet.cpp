// 4D CASE - engineering drawing engine, see Sheet.h and docs/DRAWING.md
#include "io/Sheet.h"
#include "core/Orient.h"
#include "core/Util.h"
#include "kernel/Model.h"
#include <array>
#include <atomic>
#include <cmath>
#include <map>
#include <set>
#include <thread>
#include <unordered_map>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepBndLib.hxx>
#include "kernel/Measure.h"
#include <BRepGProp.hxx>
#include <BRepLib_ToolTriangulatedShape.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <Geom2d_Curve.hxx>
#include <Poly_PolygonOnTriangulation.hxx>
#include <Poly_Triangulation.hxx>
#include <TopExp.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Circ.hxx>
#include <gp_Cone.hxx>
#include <gp_Cylinder.hxx>

#include "stb_image_write.h"
extern "C" unsigned char* stbi_zlib_compress(unsigned char* data, int data_len, int* out_len, int quality);
extern "C" unsigned char* stbi_write_png_to_mem(const unsigned char* pixels, int stride_bytes, int x, int y, int n, int* out_len);

namespace c4d {
namespace io {
using nlohmann::json;
namespace {
#include "io/SheetGeo.inl"
#include "io/SheetView.inl"
#include "io/SheetNotes.inl"
#include "io/SheetArrange.inl"
#include "io/SheetOut.inl"

void boxOf(const DrawBody& b, V3& lo, V3& hi) {
    if (b.mesh) { lo = {b.mesh->bbMin[0], b.mesh->bbMin[1], b.mesh->bbMin[2]}; hi = {b.mesh->bbMax[0], b.mesh->bbMax[1], b.mesh->bbMax[2]}; return; }
    Bnd_Box x; BRepBndLib::AddOptimal(b.shape, x, Standard_False, Standard_False); if (x.IsVoid()) { lo = hi = {}; return; } x.Get(lo.x, lo.y, lo.z, hi.x, hi.y, hi.z);
}
double autoScale(double q) { static const double S[] = {50, 20, 10, 5, 4, 2, 1, 1 / 1.5, .5, .4, .25, .2, .1, 1 / 15., .05, .04, .02, .01, .005, .002, .001}; for (double s : S) if (s <= q) return s; return q; }
} // namespace

json drawSheets(const std::vector<DrawBody>& bodies, const json& spec, char up, const std::string& fontDir) {
    if (bodies.empty()) throw std::runtime_error("no bodies to draw");
    json sheets = spec.contains("sheets") ? spec["sheets"] : json::array({spec}); if (sheets.empty()) throw std::runtime_error("no sheets");
    double t0 = nowSec(); Ctx c; c.bodies = &bodies; c.up = up; c.threads = std::max(2u, std::min(24u, std::thread::hardware_concurrency())); c.geo.resize(bodies.size());
    c.mono.load(fontDir + "/ShareTechMono-Regular.ttf", "ShareTechMono"); c.head.load(fontDir + "/Michroma-Regular.ttf", "Michroma");
    std::vector<V3> lo(bodies.size()), hi(bodies.size()); for (size_t i = 0; i < bodies.size(); i++) boxOf(bodies[i], lo[i], hi[i]);
    // which bodies each view shows, its scale, and the finest mesh each body needs
    struct Plan { json j; View v; }; std::vector<std::vector<Plan>> plan(sheets.size()); std::vector<double> defl(bodies.size(), 1e300);
    for (size_t s = 0; s < sheets.size(); s++) {
        json& J = sheets[s]; if (spec.contains("defaults")) { json d = spec["defaults"]; d.merge_patch(J); J = d; }
        int n = 0; for (auto& j : J.value("views", json::array())) {
            Plan p; p.j = j; View& v = p.v; v.id = gets(j, "id", strf("%zu.%d", s + 1, ++n).c_str()); dirOf(j, up, v); V3 a{1e300, 1e300, 1e300}, b{-1e300, -1e300, -1e300};
            for (int i = 0; i < (int)bodies.size(); i++) { if ((j.contains("bodies") && !listed(j, "bodies", bodies[i].name)) || listed(j, "exclude", bodies[i].name)) continue; v.body.push_back(i); a = {std::min(a.x, lo[i].x), std::min(a.y, lo[i].y), std::min(a.z, lo[i].z)}; b = {std::max(b.x, hi[i].x), std::max(b.y, hi[i].y), std::max(b.z, hi[i].z)}; if (listed(j, "uncut", bodies[i].name)) v.uncut.insert(i); }
            if (v.body.empty()) throw std::runtime_error("view " + v.id + " shows no body: " + j.value("bodies", json()).dump());
            v.ref = (a + b) * .5; if (j.contains("ref")) v.ref = v3(j["ref"]); if (j.contains("at")) v.at = p2(j["at"]);
            v.s = get(j, "scale", get(J, "scale", 0.)); if (v.s <= 0) { P2 f = j.contains("fit") ? p2(j["fit"]) : P2{160, 120}; double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300; for (int k = 0; k < 8; k++) { V3 q{k & 1 ? b.x : a.x, k & 2 ? b.y : a.y, k & 4 ? b.z : a.z}; double x = dot(q, v.r), y = dot(q, v.u); x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); } v.s = autoScale(std::min(f.x / std::max(1e-9, x1 - x0), f.y / std::max(1e-9, y1 - y0))); }
            auto plane = [&](const json& q) { Plane3 l; l.p = q.contains("p") ? v3(q["p"]) : v.ref; l.n = q.contains("n") ? unit(v3(q["n"])) : v.d; return l; };
            if (j.contains("section")) { auto& q = j["section"]; Region r; r.pl.push_back(plane(q)); v.reg.push_back(r); if (q.contains("depth")) { Region f; f.cap = false; Plane3 l = r.pl[0]; l.p = l.p - l.n * q["depth"].get<double>(); l.n = l.n * -1; f.pl.push_back(l); v.reg.push_back(f); } }
            if (j.contains("cut")) { auto corner = [&](const json& c) { Region r; for (auto& q : c) r.pl.push_back(plane(q)); if (r.pl.size()) v.reg.push_back(r); }; auto& c = j["cut"]; if (c.size() && c[0].is_array()) for (auto& q : c) corner(q); else corner(c); }                     // corner cut out
            if (j.contains("wedge")) {   // opened about an axis: p, axis, from, to in degrees (from = +ref direction)
                auto& q = j["wedge"]; V3 o = v3(q.at("p")), ax = unit(v3(q.at("axis"))), e = v3(q.at("zero")); e = unit(e - ax * dot(e, ax)); V3 f = cross(ax, e); double a0 = q.at("from").get<double>() * PI / 180, a1 = q.at("to").get<double>() * PI / 180; if (a1 - a0 > PI + 1e-9) throw std::runtime_error("wedge: at most 180 degrees");
                Region r; r.pl.push_back({o, f * std::cos(a0) - e * std::sin(a0)}); r.pl.push_back({o, (f * std::cos(a1) - e * std::sin(a1)) * -1}); v.reg.push_back(r);
            }
            if (j.contains("detail")) { auto& q = j["detail"]; v.round = true; v.ref = v3(q.at("c")); v.cc = v.at; v.cr = q.at("r").get<double>() * v.s; }
            double d = get(j, "quality", 1.) * .03 / v.s; for (int i : v.body) defl[i] = std::min(defl[i], std::max(d, 1e-4));
            plan[s].push_back(std::move(p));
        }
    }
    double ang = get(spec, "angle", .25); std::vector<int> need; for (int i = 0; i < (int)bodies.size(); i++) if (defl[i] < 1e299) need.push_back(i);
    parallel(std::min(8u, c.threads), need.size(), [&](size_t k) { int i = need[k]; try { c.geo[i] = bodies[i].mesh ? buildMesh(*bodies[i].mesh) : buildShape(bodies[i].shape, defl[i], ang); } catch (...) {} });
    for (int i : need) if (c.geo[i].t.empty()) c.warn.push_back("body " + bodies[i].name + " could not be meshed");
    double t1 = nowSec(); std::vector<Sheet> out; json rep = {{"sheets", json::array()}, {"dims", json::array()}};
    for (size_t s = 0; s < sheets.size(); s++) {
        const json& J = sheets[s]; Sheet sh; paper(sh, J); double th = get(J, "text", sh.w > 800 ? 3.5 : 2.5), ar = th * 1.15, sc = get(J, "scale", plan[s].empty() ? 1. : plan[s][0].v.s); json vr = json::array(), shifts = json::object(), balance; std::set<int> shown; int dec = get(J, "dec", get(spec, "dec", 2));
        bool even = J.contains("arrange"); std::vector<Block> blocks; blocks.reserve(plan[s].size() + J.value("tables", json::array()).size() + J.value("texts", json::array()).size() + 1); auto fresh = [&](const std::string& id, P2 at) -> Sheet& { blocks.push_back({id, {}, {1e300, 1e300}, {-1e300, -1e300}, at}); Sheet& q = blocks.back().s; q.w = sh.w; q.h = sh.h; q.wide = sh.wide; q.thin = sh.thin; q.dark = sh.dark; q.loose = true; return q; };
        Sheet& page = sh; for (auto& p : plan[s]) {
            View& v = p.v; const json& j = p.j; bool apart = even || j.contains("shift"); Sheet& sh = apart ? fresh(v.id, v.at) : page; auto from = mark(sh); Painter(c, sh, v, j).run(); double mid = (v.lo.x + v.hi.x) / 2; Notes N{c, sh, v, get(j, "text", th), ar, dec, rep["dims"]}; shown.insert(v.seen.begin(), v.seen.end());
            auto safe = [&](const json& q, auto f) { try { f(); } catch (const std::exception& e) { c.warn.push_back("view " + v.id + ": " + e.what() + "  " + q.dump().substr(0, 160)); } };
            for (auto& q : j.value("centerlines", json::array())) safe(q, [&] { P2 a = v.proj(v3(q.at(0))), b = v.proj(v3(q.at(1))); double l = std::max(1e-9, dist(a, b)), e = 4; seg(sh, a.x - (b.x - a.x) / l * e, a.y - (b.y - a.y) / l * e, b.x + (b.x - a.x) / l * e, b.y + (b.y - a.y) / l * e, CENTER); });
            for (auto& q : j.value("circles", json::array())) safe(q, [&] { P2 a = v.proj(v3(q.at("c"))); sh.lines.push_back(arcLine(a.x, a.y, q.at("r").get<double>() * v.s, gets(q, "layer") == "thin" ? DIM : CENTER)); });   // pitch circles
            std::string how = j.contains("balloons") && j["balloons"].is_object() ? gets(j["balloons"], "layout") : ""; bool self = how == "on" || how == "radial"; if (j.contains("balloons") && !self) safe(j["balloons"], [&] { N.balloons(j["balloons"]); });
            if (get(j, "autodims", false) && v.lo.x < v.hi.x) safe(j, [&] { json a = {{"type", "h"}, {"off", -10}}, b = {{"type", "v"}, {"off", -10}}; auto w = [&](double X, double Y) { V3 q = v.world(X, Y, dot(v.ref, v.d)); return json::array({q.x, q.y, q.z}); }; P2 l{1e300, 1e300}, h{-1e300, -1e300}; for (int i : v.body) for (int k = 0; k < 8; k++) { P2 q = v.proj({k & 1 ? hi[i].x : lo[i].x, k & 2 ? hi[i].y : lo[i].y, k & 4 ? hi[i].z : lo[i].z}); l = {std::min(l.x, q.x), std::min(l.y, q.y)}; h = {std::max(h.x, q.x), std::max(h.y, q.y)}; } a["a"] = w(l.x, l.y); a["b"] = w(h.x, l.y); b["a"] = w(l.x, l.y); b["b"] = w(l.x, h.y); auto keep = v.snap; v.snap = {{l.x, l.y}, {h.x, l.y}, {l.x, h.y}}; N.one(a); N.one(b); v.snap = keep; });
            bool early = j.contains("labelat"); if (early) N.caption(j, sc, mid);
            json own = json::array(); for (auto& q : j.value("dims", json::array())) if (gets(q, "type") == "note" && get(q, "auto", false)) { json k = q; if (!k.contains("dot")) k["dot"] = false; own.push_back(k); } else safe(q, [&] { N.one(q); });
            if (!own.empty()) safe(own, [&] { N.place(own, true); });   // notes that look for their own place
            if (j.contains("labels")) safe(j["labels"], [&] { N.place(j["labels"], true); });
            if (self) safe(j["balloons"], [&] { N.place(j["balloons"], false); });
            for (auto& q : j.value("marks", json::array())) safe(q, [&] { N.mark(q); });
            if (!early) N.caption(j, sc, mid);
            json seen = json::array(); if (get(spec, "list", false)) for (int i : v.seen) seen.push_back(bodies[i].name);
            vr.push_back({{"id", v.id}, {"scale", scaleText(v.s)}, {"bodies", v.body.size()}, {"visible", v.seen.size()}, {"box", {std::round(v.lo.x * 10) / 10, std::round(v.lo.y * 10) / 10, std::round(v.hi.x * 10) / 10, std::round(v.hi.y * 10) / 10}}}); if (!seen.empty()) vr.back()["names"] = seen;
            if (apart && !even) { P2 q = p2(j["shift"]); put(page, sh, q.x, q.y); }
            if (!apart) { P2 a{1e300, 1e300}, b{-1e300, -1e300}; extent(c, sh, a, b, from); double q = std::min({a.x - 20, a.y - 10, sh.w - 10 - b.x, sh.h - 10 - b.y}); if (q >= 0 && q < 5) c.warn.push_back(strf("view %s stands only %.1f mm from the frame, use \"arrange\" for even margins", v.id.c_str(), q)); }
            if (!apart && (v.lo.x < 20 || v.lo.y < 10 || v.hi.x > sh.w - 10 || v.hi.y > sh.h - 10)) c.warn.push_back("view " + v.id + " leaves the frame of sheet " + std::to_string(s + 1));
            v.z.clear(); v.z.shrink_to_fit(); v.id2.clear(); v.id2.shrink_to_fit();
        }
        double mass = 0; if (gets(J, "mass") == "auto") for (int i : shown) if (!bodies[i].shape.IsNull()) { double rho = get(J, "density", (double)bodies[i].density); if (rho <= 0) continue; GProp_GProps g; measure::volume(bodies[i].shape, g); mass += g.Mass() * rho * 1e-6; }
        auto tableAt = [&](Sheet& sh, json t) { if (even || t.contains("shift")) { t["at"] = {100, 300}; if (!even) { P2 q = p2(t["shift"]); t["at"] = {100 + q.x, 300 + q.y}; } } try { table(c, sh, t, get(t, "text", th)); } catch (const std::exception& e) { c.warn.push_back(std::string("table: ") + e.what()); } };
        auto textAt = [&](Sheet& sh, json t) { if (even || t.contains("shift")) { t["at"] = {100, 300}; if (!even) { P2 q = p2(t["shift"]); t["at"] = {100 + q.x, 300 + q.y}; } } try { P2 p = p2(t.at("at")); double h = get(t, "h", th); int k = 0; for (auto& q : split(t.at("text").get<std::string>(), '\n')) sh.texts.push_back({p.x, p.y - h * 1.75 * k++, h, q, get(t, "anchor", 0), 0, get(t, "title", false)}); } catch (const std::exception& e) { c.warn.push_back(std::string("text: ") + e.what()); } };
        if (even) {
            int k = 0; for (auto& t : J.value("tables", json::array())) tableAt(fresh(gets(t, "id", strf("table%d", ++k).c_str()), {}), t);
            k = 0; for (auto& t : J.value("texts", json::array())) textAt(fresh(gets(t, "id", strf("text%d", ++k).c_str()), {}), t);
            for (auto& b : blocks) extent(c, b.s, b.lo, b.hi); double m = get(J, "margin", 10.); Arrange A(blocks, m); A.run(J["arrange"], sh);
            if (A.least < m - .05) c.warn.push_back(strf("sheet %zu: the smallest margin is %.1f mm (wanted %.1f), draw a view smaller or move a block", s + 1, A.least, m));
            for (auto& q : A.tight) c.warn.push_back(strf("sheet %zu: ", s + 1) + q); balance = A.balance;
            for (auto& b : blocks) shifts[b.id] = {std::round(b.at.x * 1000) / 1000, std::round(b.at.y * 1000) / 1000};
            for (auto& b : blocks) for (auto& q : vr) if (q["id"] == b.id) q["box"] = {std::round(b.lo.x * 10) / 10, std::round(b.lo.y * 10) / 10, std::round(b.hi.x * 10) / 10, std::round(b.hi.y * 10) / 10};
        }
        frameAndBlock(c, sh, J, (int)s + 1 + get(spec, "first", 1) - 1, get(spec, "of", (int)sheets.size()), sc, mass);
        if (!even) { for (auto& t : J.value("tables", json::array())) tableAt(sh, t); for (auto& t : J.value("texts", json::array())) textAt(sh, t); }
        int cross = 0; for (size_t a = 0; a < sh.leads.size(); a++) for (size_t b = a + 1; b < sh.leads.size(); b++) cross += Notes::crossing(sh.leads[a].first, sh.leads[a].second, sh.leads[b].first, sh.leads[b].second);
        if (cross) c.warn.push_back("sheet " + std::to_string(s + 1) + ": " + std::to_string(cross) + " leader lines cross, use \"labels\" or balloons with layout \"on\" or \"radial\"");
        size_t pts = 0; for (auto& l : sh.lines) pts += l.p.size(); rep["sheets"].push_back({{"title", sh.title}, {"size", {sh.w, sh.h}}, {"views", vr}, {"lines", sh.lines.size()}, {"points", pts}}); if (even) { rep["sheets"].back()["shift"] = shifts; rep["sheets"].back()["balance"] = balance; } out.push_back(std::move(sh));
    }
    json files = json::array(), paths = spec.contains("paths") ? spec["paths"] : json::array({spec.at("path")});
    for (auto& q : paths) {
        std::string p = q, e = fileExt(p), err = "cannot write ";
        if (e == "pdf") { if (!writeFile(p, toPdf(out, c))) throw std::runtime_error(err + p); files.push_back(p); continue; }
        if (e != "svg" && e != "dxf") throw std::runtime_error("drawing file: .pdf .svg .dxf");
        for (size_t s = 0; s < out.size(); s++) { std::string f = out.size() == 1 ? p : p.substr(0, p.size() - 4) + strf("_%02zu.", s + 1) + e; if (!writeFile(f, e == "svg" ? toSvg(out[s], c) : toDxf(out[s], c))) throw std::runtime_error(err + f); files.push_back(f); }
    }
    rep["files"] = files; rep["warnings"] = c.warn; rep["seconds"] = {{"mesh", std::round((t1 - t0) * 100) / 100}, {"draw", std::round((nowSec() - t1) * 100) / 100}};
    return rep;
}

json autoDrawing(const std::vector<DrawBody>& bodies, const json& o, char up) {
    V3 a{1e300, 1e300, 1e300}, b{-1e300, -1e300, -1e300}; for (auto& d : bodies) { V3 l, h; boxOf(d, l, h); a = {std::min(a.x, l.x), std::min(a.y, l.y), std::min(a.z, l.z)}; b = {std::max(b.x, h.x), std::max(b.y, h.y), std::max(b.z, h.z)}; }
    Sheet sh; paper(sh, o); auto ext = [&](const char* t) { View v; dirOf({{"type", t}}, up, v); P2 l{1e300, 1e300}, h{-1e300, -1e300}; for (int k = 0; k < 8; k++) { V3 q{k & 1 ? b.x : a.x, k & 2 ? b.y : a.y, k & 4 ? b.z : a.z}; double x = dot(q, v.r), y = dot(q, v.u); l = {std::min(l.x, x), std::min(l.y, y)}; h = {std::max(h.x, x), std::max(h.y, y)}; } return P2{std::max(1e-6, h.x - l.x), std::max(1e-6, h.y - l.y)}; };
    P2 f = ext("front"), t = ext("top"), r = ext("right"), i = ext("iso"); bool sec = get(o, "section", false), bom = get(o, "bom", false), hid = get(o, "hidden", false), iso = get(o, "iso", true);
    // two layouts: the three views left of the title block, or above it. The one with the larger scale wins, "arrange" then makes all margins even
    const double m = 12, pad = 24, W = sh.w - 30, H = sh.h - 20; int n = (int)std::min<size_t>(bodies.size(), 60), per = n > 24 ? (n + 1) / 2 : n; double tw = bom ? (n > 24 ? 176 : 86) : 0, tt = bom ? (per + 1) * 4.2 + 5 : 0;
    auto best = [&](double w, double h) { return autoScale(std::min((w - 2 * pad) / (f.x + r.x), (h - 2 * pad - 6) / (f.y + t.y))); };
    double s1 = best(W - TITLE_W - 2 * m, H - 2 * m), s2 = best(W - std::max(tw, iso ? 70. : 0.) - 3 * m, H - TITLE_H - 2 * m); bool beside = s1 >= s2; double s = beside ? s1 : s2, fx = 300, fy = 300, gap = pad;
    double rx = fx + (f.x + r.x) * s / 2 + gap, ty = fy + (f.y + t.y) * s / 2 + gap, iw = beside ? TITLE_W - m : W - (f.x + r.x) * s - 2 * pad - 3 * m, ih = H - TITLE_H - 3 * m - (bom ? tt + m : 0);
    json V = json::array(); auto view = [&](const char* k, double x, double y) { json v = {{"id", k}, {"type", k}, {"at", {x, y}}, {"scale", s}, {"hidden", hid}, {"axes", true}, {"tangent", false}, {"autodims", std::string(k) != "right"}}; return v; };
    json F = view("front", fx, fy); if (sec) { F["section"] = json::object(); F["label"] = "SECTION A-A"; F["hidden"] = false; } V.push_back(F); json T = view("top", fx, ty); if (sec) { V3 m = (a + b) * .5; View v; dirOf({{"type", "top"}}, up, v); V3 p = m - v.r * (f.x / 2), q = m + v.r * (f.x / 2); T["marks"] = {{{"type", "cut"}, {"letter", "A"}, {"a", {p.x, p.y, p.z}}, {"b", {q.x, q.y, q.z}}}}; T["autodims"] = false; T["dims"] = json::array(); } V.push_back(T); V.push_back(view("right", rx, fy));
    json col = json::array(); if (iso) { double q = std::min(iw / i.x, ih / i.y) * .96; if (q > s * .2) { V.push_back({{"id", "iso"}, {"type", "iso"}, {"scale", std::min(q, s)}, {"at", {300, 300}}, {"shaded", true}, {"tangent", false}, {"showscale", false}}); col.push_back("iso"); } }
    json S = o; S["views"] = V; S["scale"] = s; S["mass"] = "auto"; if (bom) { json rows = json::array(); int k = 0; for (auto& d : bodies) if (k < n) rows.push_back({++k, d.name, 1, d.material}); S["tables"] = {{{"head", {"NO.", "NAME", "QTY", "MATERIAL"}}, {"rows", rows}, {"widths", {8, 44, 8, 26}}, {"align", "clcl"}, {"title", "PARTS LIST"}, {"text", 2}, {"split", std::max(1, per)}}}; col.push_back("table1"); }
    json group = {{"group", {"front", "top", "right"}}}, left = json::array({group}); if (beside) { col.push_back("title"); left.push_back({{"rows", col}}); S["arrange"] = {{"cols", left}}; } else { if (!col.empty()) left.push_back({{"rows", col}}); S["arrange"] = json::array({left, json::array({"title"})}); }
    return S;
}

} // namespace io
} // namespace c4d
