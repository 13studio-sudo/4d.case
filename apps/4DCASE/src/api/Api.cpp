#include <thread>
#include <atomic>
#include "api/AsmApi.h"
#include "api/Api.h"
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif
#include "app/Agent.h"
#include "app/TestRec.h"
#include "app/Drive.h"
#include "app/App.h"
#include "ui/ShowOnly.h"
#include "ui/UI.h"
#include "kernel/Features.h"
#include "kernel/Mesher.h"
#include "io/IO.h"
#include "core/Log.h"
#include "core/Paths.h"
#include "core/Settings.h"
#include "core/Orient.h"
#include "tools/Tools.h"
#include "core/Util.h"
#include "rec/Recorder.h"
#include "stb_image.h"
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include "kernel/Measure.h"
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <Bnd_Box.hxx>
#include <BRepBndLib.hxx>

namespace c4d {
namespace api {

using Fn = std::function<json(App&, const json&)>;
struct Entry { MethodInfo info; Fn fn; };

static json planeRef(const json& v, App& a) {
    if (v.is_string()) {
        std::string s = upper(v.get<std::string>());
        if (s == "XY") return {{"c", -1}}; if (s == "XZ") return {{"c", -2}}; if (s == "YZ") return {{"c", -3}};
    }
    if (v.is_number_integer()) return {{"c", v.get<int>()}};
    if (v.is_object()) return v;
    return {{"c", groundPlaneId(a.upAxis())}};
}

static int lastSketch(App& a, const json& p) {
    if (p.contains("sketch")) return p["sketch"].get<int>();
    auto& f = a.doc().feats();
    for (int i = a.doc().marker() - 1; i >= 0; i--) if (f[i].type == "sketch" && !f[i].suppressed) return f[i].id;
    return -1;
}

static json profilesArg(App& a, const json& p) {
    int sk = lastSketch(a, p);
    const SketchObj* so = a.doc().state().sketch(sk);
    if (!so) throw std::runtime_error("no sketch with profiles");
    json arr = json::array();
    if (p.contains("profiles") && p["profiles"].is_string()) {   // "largest" | "smallest" (by area)
        bool small = p["profiles"] == "smallest"; int best = -1; double ba = small ? 1e300 : -1;
        for (size_t i = 0; i < so->profiles.size(); i++) { GProp_GProps g; measure::surface(so->profiles[i], g); if (small ? g.Mass() < ba : g.Mass() > ba) { ba = g.Mass(); best = (int)i; } }
        if (best >= 0) arr.push_back(profileRef(a.doc().state(), sk, best));
    } else if (p.contains("profiles") && p["profiles"].is_array()) { for (auto& i : p["profiles"]) arr.push_back(profileRef(a.doc().state(), sk, i.get<int>())); }
    else for (size_t i = 0; i < so->profiles.size(); i++) arr.push_back(profileRef(a.doc().state(), sk, (int)i));
    if (arr.empty()) throw std::runtime_error("sketch has no closed profiles");
    return arr;
}

static int bodyByName(App& a, const json& n) {   // a body by its (browser) name
    std::string name = n.is_string() ? n.get<std::string>() : std::string();
    for (auto& b : a.doc().state().bodies) if (b.name == name) return b.id;
    throw std::runtime_error("no body named '" + name + "'");
}
static int lastBody(App& a, const json& p) {
    if (p.contains("body")) return p["body"].get<int>();
    auto ids = a.selectedBodies();
    if (!ids.empty()) return ids[0];
    auto& b = a.doc().state().bodies;
    if (b.empty()) throw std::runtime_error("no bodies");
    return b.back().id;
}

static json featureResult(App& a, int fid) {
    Feature* f = a.doc().feature(fid);
    json r = {{"id", fid}, {"name", f ? f->name : ""}};
    if (f && !f->error.empty()) { r["error"] = f->error; }
    r["bodies"] = (int)a.doc().state().bodies.size();
    return r;
}

static json addF(App& a, const std::string& type, json p, const std::string& name = "") {
    if (type.empty()) throw std::runtime_error("type: a kind of feature is needed, feature.types lists them");
    if (a.inSketch()) a.finishSketch(true);
    int fid = a.addFeature(type, name.empty() ? a.doc().uniqueName(type == "sketch" ? "Sketch" : std::string(1, (char)toupper(type[0])) + type.substr(1)) : name, p);
    return featureResult(a, fid);
}

static SketchData& liveSketch(App& a) {
    if (!a.inSketch()) a.beginSketch(planeRef(json(), a), -1);
    if (!a.inSketch()) throw std::runtime_error("cannot start sketch");
    return a.sketch()->data;
}

static double num(const json& p, const char* k, double d) {
    if (p.contains(k) && !p[k].is_null() && !p[k].is_number() && !p[k].is_string()) throw std::runtime_error(std::string(k) + ": a number or an expression in quotes is needed");
    return fval(p, k, d, ExprKind::Length);
}

static std::vector<Entry>& table() {
    static std::vector<Entry> t;
    if (!t.empty()) return t;
    auto add = [&](const std::string& n, const std::string& help, std::vector<std::string> pos, Fn fn) { t.push_back({{n, help, pos}, fn}); };

    // ---------------- app
    add("help", "list commands", {}, [](App&, const json&) {
        json r = json::array(); for (auto& e : table()) r.push_back(e.info.name + "  " + e.info.help); return r; });
    add("app.status", "version, activity, document, tool, selection", {}, [](App& a, const json&) {
        float pr; std::string act = Log::activity(&pr);
        return json{{"version", C4D_VERSION}, {"activity", act}, {"document", a.doc().name}, {"features", (int)a.doc().feats().size()},
                    {"marker", a.doc().marker()}, {"branch", a.doc().br().name}, {"bodies", (int)a.doc().state().bodies.size()},
                    {"tool", a.tool ? a.tool->title() : ""}, {"sketchMode", a.inSketch()}, {"formMode", a.inForm()},
                    {"selection", (int)a.sel().size()}, {"tabs", (int)a.tabs.size()}, {"units", S().units}, {"recording", Recorder::active()}, {"videos", Paths::videos()}, {"work_folder", c4dfolder::ready() ? c4dfolder::root() : ""}}; });
    add("view.spin", "render benchmark: turn the view every frame for {seconds}; then app.perf gives frames per second", {}, [](App& a, const json& p) {
        double t = jget(p, "seconds", 5.0); a.spinStart = nowSec(); a.spinUntil = a.spinStart + t; a.spinFrames = 0; a.requestRedraw(); return json{{"seconds", t}}; });
    add("app.perf", "performance: bodies, B-rep faces, display triangles, memory, last view.spin frames per second", {}, [](App& a, const json&) {
        long faces = 0, tris = 0; int nb = 0;
        for (auto& b : a.doc().state().bodies) { if (!b.visible) continue; nb++; if (!b.shape.IsNull()) faces += b.topo().faces.Extent(); if (b.mesh) tris += (long)b.mesh->idx.size() / 3; }
        json r = {{"bodies", nb}, {"faces", faces}, {"triangles", tris}, {"features", (int)a.doc().feats().size()}};
        if (a.spinUntil < 0 && a.spinFrames > 0) r["spin_fps"] = a.spinFrames / std::max(1e-3, -a.spinUntil - a.spinStart);
        else if (a.spinUntil > 0) r["spinning"] = true;
#ifdef _WIN32
        PROCESS_MEMORY_COUNTERS pm; if (K32GetProcessMemoryInfo(GetCurrentProcess(), &pm, sizeof pm)) r["mem_mb"] = (double)pm.WorkingSetSize / 1048576.0;
#endif
        return r; });
    add("app.log", "recent log lines {n}", {"n"}, [](App&, const json& p) {
        int n = jget(p, "n", 50); auto s = Log::snapshot(); json r = json::array();
        for (size_t i = s.size() > (size_t)n ? s.size() - n : 0; i < s.size(); i++) r.push_back(s[i].stamp + " " + s[i].msg); return r; });
    add("app.errors", "list error reports in temp/error {read:true}", {}, [](App&, const json& p) {
        json r = json::array(); std::error_code ec;
        for (auto& e : fs::directory_iterator(P(Paths::errors()), ec)) { json o = {{"file", U8(e.path().filename())}}; if (jget(p, "read", false)) { std::string t; readFile(U8(e.path()), t); o["text"] = t; } r.push_back(o); }
        return r; });
    add("app.screenshot", "save the viewport as PNG {path}", {"path"}, [](App& a, const json& p) {
        std::string path = jget(p, "path", c4dfolder::place("screenshots", Paths::temp() + "/screenshots") + "/shot_" + timeStamp(true) + ".png");
        if (!a.screenshot(path)) throw std::runtime_error("screenshot failed"); return json{{"path", path}}; });
    add("app.settings", "get settings, or set {key, value} (meshQuality re-meshes the shown bodies; meshSmooth true|false and meshAngle (degrees, 31) round the display of imported OBJ / STL / FBX meshes, the triangles themselves stay; showFlow + flowSpacing draw flow lines)", {"key", "value"}, [](App& a, const json& p) {
        json s = S().toJson();
        if (p.contains("key")) { s[p["key"].get<std::string>()] = p["value"]; S().fromJson(s); S().save(Paths::settingsFile()); }
        if (p.contains("key") && (p["key"] == "uiScale" || p["key"] == "fontSize" || p["key"] == "theme")) { ui::applyStyle(); a.resetPanelPos = true; a.requestRedraw(); }
        if (p.contains("key") && p["key"] == "meshQuality") {
            for (auto& t : a.tabs) for (auto& b : const_cast<ModelState&>(t->doc->state()).bodies) if (!b.meshOnly) b.mesh.reset();
            a.requestRedraw();
        }
        return S().toJson(); });
    add("app.quit", "quit the application without asking about unsaved designs {ask: true to ask}", {}, [](App& a, const json& p) {
        if (!jget(p, "ask", false)) a.quitConfirmed = true;
        plat::requestQuit(); return json("bye"); });

    // ---------------- documents
    add("doc.new", "new design tab", {"name"}, [](App& a, const json& p) { a.newTab(jget(p, "name", std::string())); return json{{"tab", a.active}}; });
    add("doc.open", "open a .case file {path}", {"path"}, [](App& a, const json& p) { if (!a.openFile(p.at("path"))) throw std::runtime_error("open failed"); return json("ok"); });
    add("param.set", "user parameters {name: value, ...} or {name, value}: feature values can use them (\"WB/2\")", {}, [](App& a, const json& p) {
        a.doc().checkpoint();
        auto& P = a.doc().params;
        if (p.contains("name")) P[p["name"].get<std::string>()] = p.at("value").get<double>();
        else for (auto it = p.begin(); it != p.end(); ++it) if (it.value().is_number()) P[it.key()] = it.value().get<double>();
        a.doc().invalidateFrom(0); a.doc().dirty = true; a.afterModelChange();
        return json(P); });
    add("param.list", "user parameters", {}, [](App& a, const json&) { return json(a.doc().params); });
    add("doc.save", "save {path}", {"path"}, [](App& a, const json& p) {
        std::string path = jget(p, "path", a.doc().path); if (path.empty()) path = c4dfolder::place("designs", Paths::root()) + "/" + a.doc().name + ".case";
        std::string err; if (!a.doc().save(path, &err)) throw std::runtime_error(err); return json{{"path", path}}; });
    add("doc.list", "open tabs", {}, [](App& a, const json&) { json r = json::array(); for (size_t i = 0; i < a.tabs.size(); i++) r.push_back({{"index", i}, {"name", a.tabs[i]->doc->name}, {"active", (int)i == a.active}}); return r; });
    add("doc.activate", "switch tab {index}", {"index"}, [](App& a, const json& p) { int i = p.at("index"); if (i < 0 || i >= (int)a.tabs.size()) throw std::runtime_error("bad index"); a.active = i; return json("ok"); });
    add("doc.close", "close a tab {index: of doc.list (the open one when left out), discard: true to close a design with unsaved changes}", {}, [](App& a, const json& p) {
        const int i = jget(p, "index", a.active); if (i < 0 || i >= (int)a.tabs.size()) throw std::runtime_error("bad index");
        const std::string name = a.tabs[i]->doc->name;
        if (a.tabs[i]->doc->dirty && !jget(p, "discard", false)) throw std::runtime_error("'" + name + "' has unsaved changes: doc.save first, or discard: true");
        a.closeTab(i, true); return json{{"closed", name}, {"tabs", a.tabs.size()}}; });
    add("undo", "undo (inside a sketch or form: its last edit)", {}, [](App& a, const json&) { a.undo(); return json("ok"); });
    add("redo", "redo", {}, [](App& a, const json&) { a.redo(); return json("ok"); });

    // ---------------- timeline
    add("feature.list", "features on the current branch", {}, [](App& a, const json&) {
        json r = json::array(); int i = 0;
        for (auto& f : a.doc().feats()) r.push_back({{"index", i++}, {"id", f.id}, {"type", f.type}, {"name", f.name}, {"suppressed", f.suppressed}, {"error", f.error}, {"active", i <= a.doc().marker()}});
        return r; });
    add("feature.get", "feature params {id}", {"id"}, [](App& a, const json& p) { Feature* f = a.doc().feature(p.at("id")); if (!f) throw std::runtime_error("no such feature"); return f->toJson(); });
    add("feature.add", "add {type, name, params}", {"type"}, [](App& a, const json& p) { return addF(a, p.at("type"), p.value("params", json::object()), jget(p, "name", std::string())); });
    add("feature.update", "replace params {id, params}", {"id"}, [](App& a, const json& p) { if (!a.doc().updateFeature(p.at("id"), p.at("params"))) throw std::runtime_error("no such feature"); a.doc().state(); a.afterModelChange(); return featureResult(a, p["id"]); });
    add("feature.delete", "delete {id}", {"id"}, [](App& a, const json& p) { a.doc().removeFeature(p.at("id")); a.afterModelChange(); return json("ok"); });
    add("feature.suppress", "suppress {id, on}", {"id"}, [](App& a, const json& p) { a.doc().suppressFeature(p.at("id"), jget(p, "on", true)); a.afterModelChange(); return json("ok"); });
    add("feature.rename", "rename {id, name}", {"id", "name"}, [](App& a, const json& p) { a.doc().renameFeature(p.at("id"), p.at("name")); return json("ok"); });
    asmCommands([&](const std::string& n, const std::string& h, std::vector<std::string> pos, std::function<json(App&, const json&)> fn) { add(n, h, pos, fn); });
    add("feature.types", "available feature types", {}, [](App&, const json&) { return json(featureTypes()); });
    add("timeline.seek", "move the history marker {marker}", {"marker"}, [](App& a, const json& p) { a.doc().setMarker(p.at("marker")); a.afterModelChange(); return json{{"marker", a.doc().marker()}}; });
    add("timeline.branch", "branch the design at the marker {name}", {"name"}, [](App& a, const json& p) { a.doc().branchFromMarker(jget(p, "name", std::string())); a.afterModelChange(); return json{{"branch", a.doc().br().name}}; });
    add("timeline.switch", "switch branch {index}", {"index"}, [](App& a, const json& p) { a.doc().switchBranch(p.at("index")); a.afterModelChange(); return json{{"branch", a.doc().br().name}}; });
    add("timeline.branches", "list branches", {}, [](App& a, const json&) { json r = json::array(); int i = 0; for (auto& b : a.doc().branches) r.push_back({{"index", i}, {"name", b.name}, {"features", (int)b.features.size()}, {"current", i++ == a.doc().cur}}); return r; });

    // ---------------- bodies
    add("body.list", "bodies with volume, bounds, group, color, material {fast: true = without volume and bounds}", {}, [](App& a, const json& p) {
        // volume and bounds of a big NURBS body take seconds; they are cached per shape (a body whose shape did not
        // change since the last call costs nothing), so scripts can list after every step
        // keep: holds the shape so that its address is not used again. The same part in another place has a line of its own (its bounds differ)
        struct Geo { double vol = 0; double bb[6] = {0, 0, 0, 0, 0, 0}; int faces = 0, edges = 0; TopoDS_Shape keep; }; typedef std::pair<const void*, size_t> Key;
        static std::map<Key, Geo> cache; auto keyOf = [](const TopoDS_Shape& x) { return Key(x.TShape().get(), (size_t)x.Location().HashCode()); };
        auto known = [&](const TopoDS_Shape& x) { auto i = cache.find(keyOf(x)); return i != cache.end() && i->second.keep.IsSame(x) ? i : cache.end(); };
        bool fast = jget(p, "fast", false);
        json r = json::array();
        std::set<Key> seen;
        if (!fast) {   // bodies not measured yet: all cores (200 bodies with blade rows: minutes on one)
            std::vector<const Body*> todo; std::set<Key> k;
            for (auto& b : a.doc().state().bodies) if (!b.shape.IsNull() && known(b.shape) == cache.end() && k.insert(keyOf(b.shape)).second) todo.push_back(&b);
            std::vector<Geo> res(todo.size()); std::vector<char> ok(todo.size(), 0); std::atomic<size_t> next{0}; std::vector<std::thread> th;
            auto work = [&] { for (size_t i; (i = next++) < todo.size();) try { GProp_GProps gp; measure::volume(todo[i]->shape, gp); Geo g; g.vol = gp.Mass(); Bnd_Box bb; BRepBndLib::Add(todo[i]->shape, bb); if (!bb.IsVoid()) bb.Get(g.bb[0], g.bb[1], g.bb[2], g.bb[3], g.bb[4], g.bb[5]); g.keep = todo[i]->shape; res[i] = g; ok[i] = 1; } catch (...) {} };
            if (todo.size() > 3) { for (unsigned i = 0; i < std::max(1u, std::min(16u, std::thread::hardware_concurrency())); i++) th.emplace_back(work); for (auto& t : th) t.join(); }
            for (size_t i = 0; i < todo.size(); i++) if (ok[i]) { res[i].faces = todo[i]->topo().faces.Extent(); res[i].edges = todo[i]->topo().edges.Extent(); cache[keyOf(todo[i]->shape)] = res[i]; }
        }
        for (auto& b : a.doc().state().bodies) {
            json o = {{"id", b.id}, {"name", b.name}, {"visible", b.visible}, {"surface", b.surface}, {"mesh", b.meshOnly}, {"feature", b.ownerFeature}};
            { auto it = a.doc().bodyProps.find(b.id); if (it != a.doc().bodyProps.end()) { if (!it->second.group.empty()) o["group"] = it->second.group; if (it->second.color.a > 0) o["color"] = {it->second.color.r, it->second.color.g, it->second.color.b}; if (!it->second.material.empty()) o["material"] = it->second.material; } }
            if (!b.shape.IsNull() && !fast) {
                const Key key = keyOf(b.shape); seen.insert(key);
                auto it = known(b.shape);
                if (it == cache.end()) {
                    Geo g; GProp_GProps gp; measure::volume(b.shape, gp); g.vol = gp.Mass();
                    Bnd_Box bb; BRepBndLib::Add(b.shape, bb); if (!bb.IsVoid()) bb.Get(g.bb[0], g.bb[1], g.bb[2], g.bb[3], g.bb[4], g.bb[5]);
                    g.faces = b.topo().faces.Extent(); g.edges = b.topo().edges.Extent(); g.keep = b.shape; cache[key] = g; it = cache.find(key);
                }
                const Geo& g = it->second;
                o["volume_mm3"] = g.vol; o["bbox"] = {g.bb[0], g.bb[1], g.bb[2], g.bb[3], g.bb[4], g.bb[5]}; o["faces"] = g.faces; o["edges"] = g.edges;
            }
            r.push_back(o);
        }
        if (!fast && cache.size() > 4 * seen.size() + 64) for (auto it = cache.begin(); it != cache.end();) it = seen.count(it->first) ? std::next(it) : cache.erase(it);
        return r; });
    add("body.visible", "show/hide {id, on|toggle}", {"id"}, [](App& a, const json& p) {
        // visibility is display state: toggled on the cached state of every step so scrubbing keeps it
        int id = p.at("id"); bool tog = jget(p, "toggle", false);
        const Body* b = a.doc().state().body(id); if (!b) throw std::runtime_error("no such body");
        bool on = tog ? !b->visible : jget(p, "on", true); a.doc().setVisible("b:" + std::to_string(id), on); a.doc().state(); return json{{"visible", on}}; });
    add("body.find", "find a body in the browser: opens and scrolls to its row, which blinks with an amber frame {id}", {"id"}, [](App& a, const json& p) {
        int id = p.at("id"); if (!a.doc().state().body(id)) throw std::runtime_error("no such body"); ui::findInBrowser(a, {id}); return json("ok"); });
    add("body.show_all", "show every body", {}, [](App& a, const json&) { ui::showAll(a, true); return json("ok"); });
    add("body.props", "appearance/material {id | name, color:[r,g,b], material, opacity 0.05..1 (glass, lenses)}", {"id"}, [](App& a, const json& p) {
        int id = p.contains("name") ? bodyByName(a, p["name"]) : p.at("id").get<int>();
        if (!a.doc().state().body(id)) throw std::runtime_error("no body with id " + std::to_string(id));
        auto& bp = a.doc().bodyProps[id];
        if (p.contains("color")) { auto c = p["color"]; bp.color = Col{c[0], c[1], c[2], 1}; }
        if (p.contains("material")) bp.material = p["material"];
        if (p.contains("opacity")) bp.opacity = std::max(0.05f, std::min(1.f, p["opacity"].get<float>()));
        a.doc().dirty = true; return json("ok"); });

    // ---------------- sketch
    add("sketch.begin", "start a sketch {plane: XY|XZ|YZ|construct id, look (default true; false keeps the camera - scripted builds)}", {"plane"}, [](App& a, const json& p) { a.beginSketch(planeRef(p.value("plane", json()), a), -1, jget(p, "look", true)); return json{{"sketchMode", a.inSketch()}}; });
    add("sketch.edit", "edit an existing sketch {id}", {"id"}, [](App& a, const json& p) { a.beginSketch(json(), p.at("id")); return json("ok"); });
    add("sketch.finish", "finish the active sketch", {}, [](App& a, const json&) { a.finishSketch(true); auto& f = a.doc().feats(); return json{{"sketch", f.empty() ? -1 : f[a.doc().marker() - 1].id}}; });
    add("sketch.line", "line {x1,y1,x2,y2}", {"x1", "y1", "x2", "y2"}, [](App& a, const json& p) {
        SketchData& d = liveSketch(a); a.sketchCheckpoint();
        int e = d.addLine(d.addPt(num(p, "x1", 0), num(p, "y1", 0)), d.addPt(num(p, "x2", 10), num(p, "y2", 0))); a.sketchChanged(); return json{{"entity", e}}; });
    add("sketch.rect", "rectangle {x,y,w,h,center}", {"w", "h", "x", "y"}, [](App& a, const json& p) {
        SketchData& d = liveSketch(a); a.sketchCheckpoint();
        double w = num(p, "w", 20), h = num(p, "h", 10), x = num(p, "x", 0), y = num(p, "y", 0);
        if (jget(p, "center", true)) { x -= w / 2; y -= h / 2; }
        int p0 = d.addPt(x, y), p1 = d.addPt(x + w, y), p2 = d.addPt(x + w, y + h), p3 = d.addPt(x, y + h);
        int l0 = d.addLine(p0, p1), l1 = d.addLine(p1, p2), l2 = d.addLine(p2, p3), l3 = d.addLine(p3, p0);
        d.addCon("horizontal", {l0}); d.addCon("horizontal", {l2}); d.addCon("vertical", {l1}); d.addCon("vertical", {l3});
        d.addCon("length", {l0}, w); d.addCon("length", {l1}, h);
        a.sketchChanged(); return json{{"entities", {l0, l1, l2, l3}}}; });
    add("sketch.circle", "circle {x,y,d}", {"d", "x", "y"}, [](App& a, const json& p) {
        SketchData& d = liveSketch(a); a.sketchCheckpoint();
        int e = d.addCircle(d.addPt(num(p, "x", 0), num(p, "y", 0)), num(p, "d", 10) / 2); d.addCon("diameter", {e}, num(p, "d", 10));
        a.sketchChanged(); return json{{"entity", e}}; });
    add("sketch.arc", "arc {cx,cy,x1,y1,x2,y2}", {}, [](App& a, const json& p) {
        SketchData& d = liveSketch(a); a.sketchCheckpoint();
        int e = d.addArc(d.addPt(num(p, "cx", 0), num(p, "cy", 0)), d.addPt(num(p, "x1", 10), num(p, "y1", 0)), d.addPt(num(p, "x2", 0), num(p, "y2", 10)));
        a.sketchChanged(); return json{{"entity", e}}; });
    add("sketch.polygon", "regular polygon {x,y,d,n}", {"d", "n"}, [](App& a, const json& p) {
        SketchData& d = liveSketch(a); a.sketchCheckpoint();
        const double sides = fval(p, "n", 6, ExprKind::Scalar); if (!(sides >= 3 && sides <= 360)) throw std::runtime_error("n: a polygon has 3 to 360 sides");
        int n = (int)sides; double r = num(p, "d", 20) / 2, cx = num(p, "x", 0), cy = num(p, "y", 0);
        std::vector<int> pts; for (int i = 0; i < n; i++) pts.push_back(d.addPt(cx + r * cos(2 * M_PI * i / n), cy + r * sin(2 * M_PI * i / n)));
        json es = json::array(); for (int i = 0; i < n; i++) es.push_back(d.addLine(pts[i], pts[(i + 1) % n]));
        a.sketchChanged(); return json{{"entities", es}}; });
    add("sketch.slot", "slot {x1,y1,x2,y2,w}", {}, [](App& a, const json& p) {
        SketchData& d = liveSketch(a); a.sketchCheckpoint();
        double x1 = num(p, "x1", 0), y1 = num(p, "y1", 0), x2 = num(p, "x2", 20), y2 = num(p, "y2", 0), r = num(p, "w", 6) / 2;
        double L = std::hypot(x2 - x1, y2 - y1); if (L < 1e-9) throw std::runtime_error("zero length");
        double nx = -(y2 - y1) / L * r, ny = (x2 - x1) / L * r;
        int c1 = d.addPt(x1, y1), c2 = d.addPt(x2, y2), a1 = d.addPt(x1 + nx, y1 + ny), b1 = d.addPt(x2 + nx, y2 + ny), a2 = d.addPt(x1 - nx, y1 - ny), b2 = d.addPt(x2 - nx, y2 - ny);
        d.addLine(a2, b2); d.addArc(c2, b2, b1); d.addLine(b1, a1); d.addArc(c1, a1, a2);
        a.sketchChanged(); return json("ok"); });
    add("sketch.spline", "fit-point spline through {pts:[[x,y],...], closed}", {"pts"}, [](App& a, const json& p) {
        SketchData& d = liveSketch(a); a.sketchCheckpoint();
        std::vector<int> ids; for (auto& q : p.at("pts")) ids.push_back(d.addPt(q.at(0).get<double>(), q.at(1).get<double>()));
        if (ids.size() < 2) throw std::runtime_error("a spline needs 2 points or more");
        if (jget(p, "closed", false) && ids.size() > 2) ids.push_back(ids.front());
        int e = d.addSpline(ids, false); a.sketchChanged(); return json{{"entity", e}}; });
    add("sketch.poly", "lines through {pts:[[x,y],...], closed (default true)}", {"pts"}, [](App& a, const json& p) {
        SketchData& d = liveSketch(a); a.sketchCheckpoint();
        std::vector<int> ids; for (auto& q : p.at("pts")) ids.push_back(d.addPt(q.at(0).get<double>(), q.at(1).get<double>()));
        json ents = json::array();
        for (size_t i = 0; i + 1 < ids.size(); i++) ents.push_back(d.addLine(ids[i], ids[i + 1]));
        if (jget(p, "closed", true) && ids.size() > 2) ents.push_back(d.addLine(ids.back(), ids.front()));
        a.sketchChanged(); return json{{"entities", ents}}; });
    add("sketch.point", "point {x,y}", {"x", "y"}, [](App& a, const json& p) { SketchData& d = liveSketch(a); a.sketchCheckpoint(); int e = d.addPoint(d.addPt(num(p, "x", 0), num(p, "y", 0))); a.sketchChanged(); return json{{"entity", e}}; });
    add("sketch.constraint", "constraint/dimension {type, refs:[ids], value}", {"type"}, [](App& a, const json& p) {
        SketchData& d = liveSketch(a); a.sketchCheckpoint();
        int c = d.addCon(p.at("type"), p.at("refs").get<std::vector<int>>(), fval(p, "value", 0, p["type"] == "angle" ? ExprKind::Angle : ExprKind::Length));
        double err = d.solve(); a.sketchChanged(); return json{{"constraint", c}, {"residual", err}, {"dof", d.dof()}}; });
    add("sketch.get", "entities of the active sketch", {}, [](App& a, const json&) { if (!a.inSketch()) throw std::runtime_error("not in sketch mode"); return a.sketch()->data.toJson(); });
    add("sketch.profiles", "profiles of a sketch {sketch} -> [{index, area, center: [x, y] in the sketch}]", {"sketch"}, [](App& a, const json& p) {
        int sk = lastSketch(a, p); const SketchObj* so = a.doc().state().sketch(sk); if (!so) throw std::runtime_error("no sketch");
        json r = json::array(); for (size_t i = 0; i < so->profiles.size(); i++) { GProp_GProps g; measure::surface(so->profiles[i], g); gp_Pnt2d c = toSketch(so->plane, g.CentreOfMass()); r.push_back({{"index", i}, {"area", g.Mass()}, {"center", {c.X(), c.Y()}}}); }
        return json{{"sketch", sk}, {"profiles", r}}; });

    // ---------------- features (shortcuts)
    add("extrude", "extrude profiles of the last sketch {dist, profiles:[i], op, extent, taper, targets:[body ids], single: true = one body for all profiles}", {"dist"}, [](App& a, const json& p) {
        json q = {{"profiles", profilesArg(a, p)}, {"dist", p.value("dist", json(10))}, {"op", jget(p, "op", std::string("new"))}, {"extent", jget(p, "extent", std::string("one"))}};
        if (p.contains("taper")) q["taper"] = p["taper"]; if (p.contains("dist2")) q["dist2"] = p["dist2"];
        if (jget(p, "single", false)) q["single"] = true;
        if (p.contains("targets")) q["targets"] = p["targets"];   // join / cut / intersect only these bodies (else every body it touches)
        return addF(a, "extrude", q); });
    add("revolve", "revolve last sketch profiles {axis: X|Y|Z, angle, op}", {"angle"}, [](App& a, const json& p) {
        std::string ax = upper(jget(p, "axis", std::string("Y"))); int id = ax == "X" ? -4 : ax == "Z" ? -6 : -5;
        json q = {{"profiles", profilesArg(a, p)}, {"axis", {{"c", id}}}, {"angle", p.value("angle", json(360))}, {"op", jget(p, "op", std::string("new"))}};
        if (p.contains("targets")) q["targets"] = p["targets"];
        return addF(a, "revolve", q); });
    // ---------------- surface / form shortcuts (bodywork: lofted sections, subdivision cages, thickened surfaces)
    add("loft", "loft through the largest profile of each sketch {sketches:[ids] | last: n (the last n sketches), surface, ruled, op, targets}", {}, [](App& a, const json& p) {
        std::vector<int> sks;
        if (p.contains("sketches")) for (auto& v : p["sketches"]) sks.push_back(v.get<int>());
        else {
            int n = jget(p, "last", 2); auto& f = a.doc().feats();
            for (int i = a.doc().marker() - 1; i >= 0 && (int)sks.size() < n; i--) if (f[i].type == "sketch" && !f[i].suppressed) sks.insert(sks.begin(), f[i].id);
        }
        if (sks.size() < 2) throw std::runtime_error("a loft needs two sketches or more");
        json prof = json::array();
        for (int sk : sks) {
            const SketchObj* so = a.doc().state().sketch(sk); if (!so || so->profiles.empty()) throw std::runtime_error(strf("sketch %d has no closed profile", sk));
            int best = 0; double ba = -1;
            for (size_t i = 0; i < so->profiles.size(); i++) { GProp_GProps g; measure::surface(so->profiles[i], g); if (g.Mass() > ba) { ba = g.Mass(); best = (int)i; } }
            prof.push_back(profileRef(a.doc().state(), sk, best));
        }
        json q = {{"profiles", prof}, {"surface", jget(p, "surface", false)}, {"ruled", jget(p, "ruled", false)}, {"op", jget(p, "op", std::string("new"))}};
        if (p.contains("targets")) q["targets"] = p["targets"];
        return addF(a, "loft", q); });
    add("form", "a FORM cage (Catmull-Clark subdivision) {name, v:[x,y,z,...], f:[[vertex ids]], crease:[[a,b]] or [[a,b,w]] (w 1 = G1 tangent, 0.5 = G2), sym (2 = mirror across y = 0), convert (to a B-rep body, default true), classa (quintic G3 conversion), levels, disp (preview 1 cage / 2 smooth + cage / 3 smooth)}", {"v", "f"}, [](App& a, const json& p) {
        std::string nm = jget(p, "name", std::string("Form"));
        json cage = {{"v", p.at("v")}, {"f", p.at("f")}, {"crease", p.value("crease", json::array())}, {"sym", jget(p, "sym", 0)}, {"symOff", 0.0}, {"circ", 0}};
        json r = addF(a, "form", {{"cages", json::array({json{{"name", nm}, {"cage", cage}, {"disp", jget(p, "disp", 2)}}})}}, a.doc().uniqueName("Form"));
        if (r.contains("error") || !jget(p, "convert", true)) return r;
        int formId = r["id"].get<int>() * 100;
        bool ca = jget(p, "classa", false);
        json c = addF(a, "formconvert", {{"forms", json::array({formId})}, {"levels", jget(p, "levels", 2)}, {"classa", ca}}, a.doc().uniqueName(ca ? "Class-A" : "Convert"));
        if (ca) c["classa"] = classAReport();
        c["form"] = r["id"]; return c; });
    add("form.display", "smooth preview of FORM bodies {level: 1 cage | 2 smooth + cage | 3 smooth, name (default: all)}", {"level"}, [](App& a, const json& p) {
        int lv = std::clamp(p.at("level").get<int>(), 1, 3); std::string nm = jget(p, "name", std::string()); int n = 0, first = -1;
        auto& fs = a.doc().feats();
        for (int i = 0; i < (int)fs.size(); i++) {
            if (fs[i].type != "form" || !fs[i].p.contains("cages")) continue;
            for (auto& c : fs[i].p["cages"]) if (nm.empty() || jget(c, "name", std::string()) == nm) { c["disp"] = lv; n++; if (first < 0) first = i; }
        }
        if (first >= 0) { a.doc().invalidateFrom(first); a.doc().dirty = true; a.afterModelChange(); }
        return json{{"forms", n}, {"level", lv}}; });
    add("surface.grid", "NURBS patch through a point grid {rows, cols, pts:[x,y,z,...] row-major (numbers or parameter expressions), deg (max degree, default 3), tol (mm, default 0.2), name}", {"rows", "cols", "pts"}, [](App& a, const json& p) {
        json q = {{"rows", p.at("rows")}, {"cols", p.at("cols")}, {"pts", p.at("pts")}, {"deg", jget(p, "deg", 3)}, {"tol", jget(p, "tol", 0.2)}};
        return addF(a, "gridsurf", q, a.doc().uniqueName(jget(p, "name", std::string("Grid surface")))); });
    add("surface.bspline", "exact B-spline surface {udeg, vdeg, nu, nv, poles:[x,y,z,...] (u major: pole (i,j) at 3*(i*nv+j); each a number or a parameter expression such as 712.3+0.84*H), uknots, umults, vknots, vmults, name}", {"poles"}, [](App& a, const json& p) {
        json q = p; q.erase("name"); std::string nm = jget(p, "name", std::string("Surface"));
        json r = addF(a, "bsplsurf", q, a.doc().uniqueName(nm));
        if (!r.contains("error") && p.contains("name")) {   // the body carries the name exactly (name:<it> references)
            int fid = r["id"]; for (auto& b : a.doc().state().bodies) if (b.ownerFeature == fid) { a.doc().bodyProps[b.id].name = nm; a.doc().dirty = true; a.doc().state(); break; }
        }
        return r; });
    add("surface.trim", "trim a surface body by tool bodies {body, tools:[ids], keep:[[x,y,z]...] (pieces nearest these stay) or drop:[[x,y,z]...], keepTools}", {"tools"}, [](App& a, const json& p) {
        int bid = lastBody(a, p);
        json q = {{"body", bid}, {"tools", p.at("tools")}, {"keepTools", jget(p, "keepTools", false)}};
        if (p.contains("keep")) q["keep"] = p["keep"]; if (p.contains("drop")) q["drop"] = p["drop"];
        return addF(a, "splitkeep", q, a.doc().uniqueName("Trim")); });
    add("body.delete", "delete bodies {bodies:[ids | name:<body>]} (names that are gone are skipped)", {"bodies"}, [](App& a, const json& p) {
        json ids = json::array(); for (auto& b : p.at("bodies")) if (b.is_number_integer() && a.doc().state().body(b.get<int>())) ids.push_back(b);
        if (ids.empty()) return json{{"deleted", 0}};
        json r = addF(a, "delete", {{"bodies", ids}}, a.doc().uniqueName("Delete")); r["deleted"] = ids.size(); return r; });
    add("stitch", "sew surface bodies into one (a closed shell becomes a solid) {bodies:[ids], tol (mm, default 0.05)}", {"bodies"}, [](App& a, const json& p) {
        return addF(a, "stitch", {{"bodies", p.at("bodies")}, {"tol", jget(p, "tol", 0.05)}}); });
    add("form.export", "write FORM bodies as an OBJ mesh {path, level (0 = the cage itself, low-poly; 1-4 = subdivided, Sub-D / high-refinement), name (default: all)}", {"path"}, [](App& a, const json& p) {
        int lv = std::clamp(jget(p, "level", 0), 0, 4); std::string nm = jget(p, "name", std::string());
        std::string path = p.at("path"); std::FILE* fp = std::fopen(path.c_str(), "wb"); if (!fp) throw std::runtime_error("cannot write " + path);
        std::fprintf(fp, "# 4D CASE FORM export, level %d\n", lv); long base = 1; int n = 0, nf = 0;
        for (auto& fo : a.doc().state().forms) {
            if (!nm.empty() && fo.name != nm) continue;
            std::vector<double> V; std::vector<std::vector<int>> F; std::set<std::pair<int, int>> Cs;
            fo.cage.subdivide(lv, V, F, &Cs); if (lv > 0) fo.cage.limitPositions(V, F, Cs);
            std::fprintf(fp, "o %s\n", fo.name.c_str());
            for (size_t i = 0; i < V.size() / 3; i++) std::fprintf(fp, "v %.4f %.4f %.4f\n", V[3 * i], V[3 * i + 1], V[3 * i + 2]);
            for (auto& q : F) { std::fprintf(fp, "f"); for (int v : q) std::fprintf(fp, " %ld", base + v); std::fprintf(fp, "\n"); nf++; }
            base += (long)(V.size() / 3); n++;
        }
        std::fclose(fp); return json{{"forms", n}, {"faces", nf}, {"path", path}}; });
    add("form.convert", "convert a FORM cage to a smooth B-rep body {name (default: the last form), levels, classa (one quintic B-spline per grid region: G3 inside, G marks set the isoparm continuity)}", {}, [](App& a, const json& p) {
        const auto& forms = a.doc().state().forms; if (forms.empty()) throw std::runtime_error("no form");
        int id = forms.back().id; std::string nm = jget(p, "name", std::string());
        if (!nm.empty()) { id = -1; for (auto& fo : forms) if (fo.name == nm) id = fo.id; if (id < 0) throw std::runtime_error("no form named " + nm); }
        bool ca = jget(p, "classa", false);
        json r = addF(a, "formconvert", {{"forms", json::array({id})}, {"levels", jget(p, "levels", 2)}, {"classa", ca}}, a.doc().uniqueName(ca ? "Class-A" : "Convert"));
        if (ca && !r.contains("error")) r["classa"] = classAReport();
        return r; });
    // a cage by name: the open FORM session first, else the form feature (edited in place, replayed)
    auto withCage = [](App& a, const json& p, const std::function<void(FormCage&)>& fn) {
        std::string nm = jget(p, "name", std::string());
        if (auto* fs = a.form()) for (auto& o : fs->forms) if (nm.empty() || o.name == nm) { a.formCheckpoint(); fn(o.cage); o.mesh.reset(); a.requestRedraw(); return json{{"form", o.name}}; }
        auto& feats = a.doc().feats();
        for (int i = (int)feats.size() - 1; i >= 0; i--) {
            if (feats[i].type != "form" || !feats[i].p.contains("cages")) continue;
            for (auto& c : feats[i].p["cages"]) if (nm.empty() || jget(c, "name", std::string()) == nm) {
                FormCage cg; cg.fromJson(c["cage"]); fn(cg); c["cage"] = cg.toJson();
                a.doc().invalidateFrom(i); a.doc().dirty = true; a.afterModelChange();
                return json{{"form", jget(c, "name", std::string())}};
            }
        }
        throw std::runtime_error(nm.empty() ? "no form" : "no form named " + nm);
    };
    add("form.continuity", "mark continuity on a FORM cage {name, g: 0 sharp | 1 tangent | 2 curvature | 3 ultra-smooth (faired), edges:[[a,b]...] or faces:[ids] (an area: its border edges; G3 also fairs the area), or lines:[{row|col: k}] on a grid cage}", {"g"}, [withCage](App& a, const json& p) {
        int g = std::clamp(p.at("g").get<int>(), 0, 3); int ne = 0;
        json r = withCage(a, p, [&](FormCage& c) {
            std::vector<std::pair<int, int>> es; std::vector<int> fv;
            if (p.contains("edges")) for (auto& e : p["edges"]) es.push_back(FormCage::E(e.at(0).get<int>(), e.at(1).get<int>()));
            if (p.contains("faces")) {
                std::map<std::pair<int, int>, int> cnt;
                for (auto& fj : p["faces"]) { int fi = fj; if (fi < 0 || fi >= (int)c.f.size()) continue; auto& q = c.f[fi];
                    for (size_t k = 0; k < q.size(); k++) { cnt[FormCage::E(q[k], q[(k + 1) % q.size()])]++; fv.push_back(q[k]); } }
                std::map<std::pair<int, int>, int> all; for (auto& q : c.f) for (size_t k = 0; k < q.size(); k++) all[FormCage::E(q[k], q[(k + 1) % q.size()])]++;
                for (auto& kv : cnt) if (kv.second == 1 && all[kv.first] == 2) es.push_back(kv.first);   // area border, not the cage's open border
            }
            c.setContinuity(es, g);
            if (g == 3 && !fv.empty()) c.fair(fv);
            ne = (int)es.size();
        });
        r["edges"] = ne; r["g"] = "G" + std::to_string(g); return r; });
    add("form.edit", "open a FORM feature for editing {name (a cage in it; default: the last form feature)}; select its cage with select kind 'form vertex', owner = form id", {}, [](App& a, const json& p) {
        std::string nm = jget(p, "name", std::string()); auto& feats = a.doc().feats();
        for (int i = (int)feats.size() - 1; i >= 0; i--) {
            if (feats[i].type != "form" || !feats[i].p.contains("cages")) continue;
            int k = 0;
            for (auto& c : feats[i].p["cages"]) {
                if (nm.empty() || jget(c, "name", std::string()) == nm) { int fid = feats[i].id; a.beginForm(fid); return json{{"form", fid * 100 + k}, {"feature", fid}}; }
                k++;
            }
        }
        throw std::runtime_error("no form feature"); });
    add("form.finish", "close the FORM session {commit (default true)}", {}, [](App& a, const json& p) { a.finishForm(jget(p, "commit", true)); return json("ok"); });
    add("form.tangent", "set the tangency handle of a border vertex of a FORM cage {name, vertex, dir:[x,y,z] (out of the surface, along it), length (mm, 0 = keep)}", {"vertex", "dir"}, [withCage](App& a, const json& p) {
        bool ok = false; int w = -1;
        json r = withCage(a, p, [&](FormCage& c) {
            int v = p.at("vertex"); auto d = p.at("dir");
            w = c.tangentHandle(v);
            ok = c.setTangent(v, d.at(0).get<double>(), d.at(1).get<double>(), d.at(2).get<double>(), jget(p, "length", 0.0));
        });
        if (!ok) throw std::runtime_error("not a border vertex with a cross edge");
        r["moved"] = w; return r; });
    add("analyze.continuity", "continuity report of a body {body (default: last)}: inside faces (B-spline C^k -> G class) and across shared edges (gap, angle, curvature: G0 / G1 / G2)", {}, [](App& a, const json& p) {
        int bid = lastBody(a, p); const Body* b = a.doc().state().body(bid); if (!b) throw std::runtime_error("no body");
        json r = analyzeContinuity(b->shape); r["body"] = bid; r["name"] = b->name; r.erase("faces");
        return r; });
    add("thicken", "thicken a surface body into a solid {body, t, keep (the surface, default false), op, targets}", {"t"}, [](App& a, const json& p) {
        int bid = lastBody(a, p); std::string nm; if (const Body* b = a.doc().state().body(bid)) nm = b->name;
        json q = {{"bodies", json::array({bid})}, {"t", p.value("t", json(2))}, {"op", jget(p, "op", std::string("new"))}};
        if (p.contains("targets")) q["targets"] = p["targets"];
        json r = addF(a, "thicken", q);
        if (r.contains("error")) return r;
        if (!jget(p, "keep", false)) {
            int fid = r["id"];
            addF(a, "delete", {{"bodies", json::array({bid})}}, a.doc().uniqueName("Delete"));
            // the solid takes the surface's name
            int sid = -1; for (auto& b : a.doc().state().bodies) if (b.ownerFeature == fid) { sid = b.id; break; }
            if (sid >= 0 && !nm.empty()) { a.doc().bodyProps[sid].name = nm; a.doc().dirty = true; a.doc().state(); }
        }
        return r; });
    add("mirror", "mirror bodies {bodies:[ids], groups:[names] (found by name on every regenerate), plane: XY|XZ|YZ (default XZ: left <-> right), op: new|join}", {}, [](App& a, const json& p) {
        json bodies = p.value("bodies", json::array()), groups = p.value("groups", json::array());
        if (bodies.empty() && groups.empty()) for (int id : a.selectedBodies(true)) bodies.push_back(id);
        return addF(a, "mirror", {{"plane", planeRef(p.value("plane", json("XZ")), a)}, {"bodies", bodies}, {"groups", groups}, {"op", jget(p, "op", std::string("new"))}}); });
    add("box", "box {w,d,h,x,y,plane,op}", {"w", "d", "h"}, [](App& a, const json& p) {
        json q = json{{"plane", planeRef(p.value("plane", json()), a)}, {"w", p.value("w", json(20))}, {"d", p.value("d", json(20))}, {"h", p.value("h", json(20))},
                               {"x", p.value("x", json(0))}, {"y", p.value("y", json(0))}, {"op", jget(p, "op", std::string("new"))}};
        if (p.contains("targets")) q["targets"] = p["targets"];
        return addF(a, "box", q); });
    add("cylinder", "cylinder {dia,h,x,y,plane,op}", {"dia", "h"}, [](App& a, const json& p) {
        json q = json{{"plane", planeRef(p.value("plane", json()), a)}, {"dia", p.value("dia", json(20))}, {"h", p.value("h", json(20))}, {"x", p.value("x", json(0))}, {"y", p.value("y", json(0))}, {"op", jget(p, "op", std::string("new"))}};
        if (p.contains("targets")) q["targets"] = p["targets"];
        return addF(a, "cylinder", q); });
    add("sphere", "sphere {dia,x,y,z,op}", {"dia"}, [](App& a, const json& p) {
        json q = json{{"plane", planeRef(p.value("plane", json()), a)}, {"dia", p.value("dia", json(20))}, {"x", p.value("x", json(0))}, {"y", p.value("y", json(0))}, {"z", p.value("z", json(0))}, {"op", jget(p, "op", std::string("new"))}};
        if (p.contains("targets")) q["targets"] = p["targets"];
        return addF(a, "sphere", q); });
    auto edgesOf = [](App& a, const json& p, bool) {
        int bid = lastBody(a, p); const Body* b = a.doc().state().body(bid); if (!b) throw std::runtime_error("no body");
        json arr = json::array();
        std::vector<int> pick; if (p.contains("edges") && p["edges"].is_array()) for (auto& e : p["edges"]) pick.push_back(e);
        else { for (auto& s : a.sel()) if (s.kind == PK::Edge && s.owner == bid) pick.push_back(s.sub); }
        if (pick.empty()) for (int i = 1; i <= b->topo().edges.Extent(); i++) pick.push_back(i);
        for (int i : pick) arr.push_back(GeomRef::make(a.doc().state(), Sel{PK::Edge, bid, i}).toJson());
        return arr;
    };
    add("fillet", "fillet edges {r, body, edges:[idx]} (default: selected or all edges); r as a list [40, 20, 8] tries each until one works (no failed feature is left)", {"r"}, [edgesOf](App& a, const json& p) {
        json rs = p.value("r", json(2));
        if (!rs.is_array()) return addF(a, "fillet", {{"edges", edgesOf(a, p, true)}, {"r", rs}});
        std::string last;
        for (auto& r : rs) {
            json res = addF(a, "fillet", {{"edges", edgesOf(a, p, true)}, {"r", r}});
            if (!res.contains("error")) { res["r"] = r; return res; }
            last = res["error"].get<std::string>(); a.doc().removeFeature(res["id"].get<int>()); a.afterModelChange();
        }
        throw std::runtime_error("no fillet radius worked (" + last + ")"); });
    add("chamfer", "chamfer edges {d, body, edges:[idx]}", {"d"}, [edgesOf](App& a, const json& p) { return addF(a, "chamfer", {{"edges", edgesOf(a, p, true)}, {"d", p.value("d", json(1))}}); });
    add("shell", "shell a body {t, body, faces:[idx]}", {"t"}, [](App& a, const json& p) {
        int bid = lastBody(a, p); json faces = json::array();
        if (p.contains("faces")) for (auto& i : p["faces"]) faces.push_back(GeomRef::make(a.doc().state(), Sel{PK::Face, bid, i.get<int>()}).toJson());
        else for (auto& s : a.sel()) if (s.kind == PK::Face) faces.push_back(GeomRef::make(a.doc().state(), s).toJson());
        return addF(a, "shell", {{"body", bid}, {"faces", faces}, {"t", p.value("t", json(1))}}); });
    add("combine", "combine bodies {target, tools:[ids], op}", {"op"}, [](App& a, const json& p) {
        auto ids = a.selectedBodies(); int target = jget(p, "target", ids.empty() ? -1 : ids[0]);
        json tools = p.value("tools", json::array()); if (tools.empty()) for (size_t i = 1; i < ids.size(); i++) tools.push_back(ids[i]);
        return addF(a, "combine", {{"target", target}, {"tools", tools}, {"op", jget(p, "op", std::string("join"))}}); });
    add("move", "move bodies {dx,dy,dz, rx,ry,rz (deg), bodies, copy}", {"dx", "dy", "dz"}, [](App& a, const json& p) {
        gp_Trsf t, r;
        double rx = fval(p, "rx", 0, ExprKind::Angle), ry = fval(p, "ry", 0, ExprKind::Angle), rz = fval(p, "rz", 0, ExprKind::Angle);
        gp_Trsf tx, ty, tz; tx.SetRotation(gp_Ax1(gp_Pnt(), gp_Dir(1, 0, 0)), rx * M_PI / 180); ty.SetRotation(gp_Ax1(gp_Pnt(), gp_Dir(0, 1, 0)), ry * M_PI / 180); tz.SetRotation(gp_Ax1(gp_Pnt(), gp_Dir(0, 0, 1)), rz * M_PI / 180);
        t.SetTranslation(gp_Vec(num(p, "dx", 0), num(p, "dy", 0), num(p, "dz", 0)));
        gp_Trsf m = t * tz * ty * tx;
        json M = json::array(); for (int i = 1; i <= 3; i++) for (int j = 1; j <= 4; j++) M.push_back(m.Value(i, j));
        json bodies = p.value("bodies", json::array()); if (bodies.empty()) for (int id : a.selectedBodies(true)) bodies.push_back(id);
        json q = {{"bodies", bodies}, {"m", M}, {"copy", jget(p, "copy", false)}};
        // a value given as an expression ("WB/2") keeps the move parametric: it is evaluated again on every regenerate
        bool expr = false; for (auto* k : {"dx", "dy", "dz", "rx", "ry", "rz"}) if (p.contains(k) && p[k].is_string()) expr = true;
        if (expr) { q["param"] = true; for (auto* k : {"dx", "dy", "dz", "rx", "ry", "rz"}) if (p.contains(k)) q[k] = p[k]; }
        return addF(a, "move", q); });
    add("pattern", "pattern bodies {bodies, kind: circular|linear, axis: X|Y|Z (circular), count, angle; dir1: X|Y|Z, n1, d1 (linear); op: new|join}", {}, [](App& a, const json& p) {
        auto ax = [](const json& v) -> json { std::string s = v.is_string() ? v.get<std::string>() : ""; if (s == "X") return {{"c", -4}}; if (s == "Y") return {{"c", -5}}; if (s == "Z") return {{"c", -6}}; return v; };
        json q = {{"bodies", p.value("bodies", json::array())}, {"kind", jget(p, "kind", std::string("circular"))}, {"op", jget(p, "op", std::string("new"))}};
        for (auto* k : {"count", "angle", "n1", "d1", "n2", "d2"}) if (p.contains(k)) q[k] = p[k];
        if (p.contains("axis")) q["axis"] = ax(p["axis"]);
        if (p.contains("dir1")) q["dir1"] = ax(p["dir1"]);
        if (p.contains("dir2")) q["dir2"] = ax(p["dir2"]);
        return addF(a, "pattern", q); });
    add("pipe", "tube along a 3D path {pts:[[x,y,z]..], bend (corner radius, mm), spline, dia, hollow, thickness, op, targets, name} or {path:[{sk}|{edge}]}", {}, [](App& a, const json& p) {
        json path = p.value("path", json::array());
        if (p.contains("pts")) { json it = {{"pts", p["pts"]}}; if (p.contains("bend")) it["bend"] = p["bend"]; if (p.contains("spline")) it["spline"] = p["spline"]; path = json::array({it}); }
        json q = {{"path", path}, {"op", jget(p, "op", std::string("new"))}};
        for (auto* k : {"dia", "hollow", "thickness", "targets"}) if (p.contains(k)) q[k] = p[k];
        return addF(a, "pipe", q, jget(p, "name", std::string())); });
    add("coil", "coil spring {plane, x, y, dia, pitch, revs, section, op, targets}", {}, [](App& a, const json& p) {
        json q = {{"plane", planeRef(p.value("plane", json("XY")), a)}, {"op", jget(p, "op", std::string("new"))}};
        for (auto* k : {"x", "y", "dia", "pitch", "revs", "section"}) if (p.contains(k)) q[k] = p[k];
        if (p.contains("targets")) q["targets"] = p["targets"];
        return addF(a, "coil", q); });
    add("plane.offset", "offset construction plane {plane, d, visible} -> its id for sketch.begin is plane (feature id x 100; drive: \"last-plane\")", {"d"}, [](App& a, const json& p) {
        json r = addF(a, "cplane", {{"mode", "offset"}, {"refs", {planeRef(p.value("plane", json()), a)}}, {"d", p.value("d", json(10))}, {"visible", jget(p, "visible", true)}}, jget(p, "name", a.doc().uniqueName("Plane")));
        r["plane"] = r["id"].get<int>() * 100;
        if (!jget(p, "visible", true)) { a.doc().setVisible("c:" + std::to_string(r["plane"].get<int>()), false); a.doc().state(); }
        return r; });

    // ---------------- io
    add("canvas", "insert a canvas image {path, plane: XY|XZ|YZ|construct id, w (mm), cx, cy (center, mm), rot, alpha, flipX, flipY, name}", {"path"}, [](App& a, const json& p) {
        std::string data; if (!readFile(p.at("path").get<std::string>(), data)) throw std::runtime_error("cannot read image");
        int iw = 0, ih = 0, comp = 0;
        if (!stbi_info_from_memory((const unsigned char*)data.data(), (int)data.size(), &iw, &ih, &comp) || iw <= 0) throw std::runtime_error("not a png/jpg/bmp image");
        double W = num(p, "w", 100), H = W * ih / iw, cx = num(p, "cx", 0), cy = num(p, "cy", 0);   // cx, cy: image centre on the plane
        json q = {{"blob", a.doc().addBlob("img", data)}, {"plane", planeRef(p.value("plane", json()), a)}, {"x", cx - W / 2}, {"y", cy - H / 2}, {"w", W}, {"h", H},
                  {"rot", jget(p, "rot", 0.0)}, {"flipX", jget(p, "flipX", false)}, {"flipY", jget(p, "flipY", false)}, {"alpha", jget(p, "alpha", 0.6)}};
        return addF(a, "canvas", q, jget(p, "name", std::string()));
    });
    add("import", "import a file: step, iges, x_t (Parasolid text), brep, stl, obj, fbx, blend, dxf {path, up: X|Y|Z (file orientation), units: mm|cm|m|in (STL/OBJ/FBX/BLEND; FBX/BLEND default: from file), ask: true = show the options pop-out}", {"path"}, [](App& a, const json& p) {
        std::string path = p.at("path");
        if (jget(p, "ask", false)) { a.openInteractive(path); return json("asking"); }   // show the UI pop-out
        App::ImportOpts o = App::defaultImportOpts(fileExt(path));
        if (p.contains("up")) o.fileUp = normAxis(upper(p["up"].get<std::string>()));
        if (p.contains("units")) o.units = p["units"].get<std::string>();
        if (!a.importFile(path, o)) throw std::runtime_error("import failed");
        return json("ok"); });
    add("work.state", "how far the opening of a large file is {on, title, stage, part 0..1, seconds}; answers also while the file is being read", {}, [](App&, const json&) { return json{{"on", false}}; });
    add("work.log", "the list of the opening box: one line for each step of the last opened file [{text, state: at work | OK | failed | canceled, note, seconds}]", {}, [](App&, const json&) { return json::array(); });
    add("work.cancel", "stop the opening of a large file; the design stays as it was", {}, [](App&, const json&) { return json{{"on", false}}; });
    add("export", "export visible bodies {path, quality: 0..1 of .stl and .obj (0.8), 0 = the mesh on the screen, quick} (.step .iges .stl .obj .brep)", {"path"}, [](App& a, const json& p) { if (!a.exportFile(p.at("path"), jget(p, "selection", false), std::clamp(jget(p, "quality", 0.8), 0.0, 1.0))) throw std::runtime_error("export failed"); return json{{"path", p["path"]}}; });
    add("drawing", "engineering drawing {path | paths: [.pdf .svg .dxf], auto: {size, section, bom, iso, hidden, title, number, ...}} lays out one sheet by itself, or {path, sheets: [{size, scale, title, number, views: [...], tables, texts, arrange: [[...], [..., title]]}]} draws what you describe (arrange = even margins, always use it): "
        "sections, cutaways, details, dimensions, tolerances, balloons, parts lists (docs/DRAWING.md). Returns every measured value and warnings", {"path"}, [](App& a, const json& p) { json q = p; if (!q.contains("auto") && !q.contains("sheets") && !q.contains("views")) q["auto"] = json::object(); return a.drawing(q); });
    add("mesh.split", "split mesh bodies into pieces that do not touch each other {bodies: [ids | name:<body>]}", {"bodies"}, [](App& a, const json& p) { return addF(a, "meshsplit", {{"bodies", p.at("bodies")}}, a.doc().uniqueName("SplitMesh")); });

    // ---------------- view / selection / tools
    add("view.fit", "zoom to fit (F6)", {}, [](App& a, const json&) { a.fitView(); return json("ok"); });
    add("view.origin", "show / hide the origin planes, axes and point {on}", {"on"}, [](App& a, const json& p) { a.setOriginVisible(jget(p, "on", true)); return json("ok"); });
    add("view.analysis", "surface analysis shading {mode: none | zebra | curvature | draft | iso | metal (studio reflections)}", {"mode"}, [](App& a, const json& p) {
        static const char* m[] = {"none", "zebra", "curvature", "draft", "iso", "metal"}; std::string k = p.at("mode");
        for (int i = 0; i < 6; i++) if (k == m[i]) { a.tab().analysis = i; a.requestRedraw(); return json{{"mode", k}}; }
        throw std::runtime_error("mode: none | zebra | curvature | draft | iso | metal"); });
    add("view.home", "home view", {}, [](App& a, const json&) { a.homeView(a.tab().cam); return json("ok"); });
    add("view.background", "viewport background {mode: theme | solid | gradient, color (solid) or top + bottom: \"#rrggbb\" or [r,g,b] 0..1}", {"mode"}, [](App& a, const json& p) {
        auto colOf = [](const json& v, Col d) {
            if (v.is_string()) { std::string h = v.get<std::string>(); if (!h.empty() && h[0] == '#') h = h.substr(1);
                if (h.size() != 6) throw std::runtime_error("color: #rrggbb"); unsigned x = (unsigned)std::stoul(h, nullptr, 16);
                return Col{((x >> 16) & 255) / 255.f, ((x >> 8) & 255) / 255.f, (x & 255) / 255.f, 1}; }
            if (v.is_array() && v.size() >= 3) return Col{v.at(0).get<float>(), v.at(1).get<float>(), v.at(2).get<float>(), 1};
            return d; };
        std::string m = lower(jget(p, "mode", std::string(p.contains("bottom") ? "gradient" : p.contains("color") || p.contains("top") ? "solid" : "theme")));
        if (m == "theme" || m == "default") S().bgMode = 0;
        else if (m == "solid") { S().bgMode = 1; S().bgTop = colOf(p.contains("color") ? p["color"] : jget(p, "top", json()), S().bgTop); }
        else if (m == "gradient") { S().bgMode = 2; S().bgTop = colOf(jget(p, "top", json()), S().bgTop); S().bgBottom = colOf(jget(p, "bottom", json()), S().bgBottom); }
        else throw std::runtime_error("mode: theme | solid | gradient");
        a.requestRedraw();
        auto hx = [](const Col& c) { char b[8]; snprintf(b, 8, "#%02X%02X%02X", (int)std::lround(c.r * 255), (int)std::lround(c.g * 255), (int)std::lround(c.b * 255)); return std::string(b); };
        Col t, b; S().background(t, b);
        return json{{"mode", S().bgMode == 0 ? "theme" : S().bgMode == 1 ? "solid" : "gradient"}, {"top", hx(t)}, {"bottom", hx(b)}}; });
    add("view.set", "named view {dir: front|back|top|bottom|left|right|iso}", {"dir"}, [](App& a, const json& p) {
        std::string d = lower(jget(p, "dir", std::string("iso")));
        OrientFrame fr = orientFrame(a.upAxis());
        V3 up(fr.up[0], fr.up[1], fr.up[2]), right(fr.right[0], fr.right[1], fr.right[2]), back(fr.back[0], fr.back[1], fr.back[2]);
        if (d == "iso" || d == "home") { a.homeView(a.tab().cam); return json("ok"); }
        V3 f = d == "front" ? back : d == "back" ? -back : d == "top" ? -up : d == "bottom" ? up : d == "left" ? right : -right;
        V3 u = d == "top" ? back : d == "bottom" ? -back : up;
        a.tab().cam.setView(f, u); a.applyCamLock(); return json("ok"); });
    add("view.persp", "perspective on/off {on}", {"on"}, [](App& a, const json& p) { a.tab().cam.persp = jget(p, "on", !a.tab().cam.persp); S().perspective = a.tab().cam.persp; return json{{"perspective", a.tab().cam.persp}}; });
    add("select", "select {kind: body|face|edge|vertex|profile|sketch|curve|plane|canvas|form vertex|form edge|form face, owner, sub, add}", {"kind", "owner", "sub"}, [](App& a, const json& p) {
        std::string k = lower(jget(p, "kind", std::string("body")));
        PK kind = k == "face" ? PK::Face : k == "edge" ? PK::Edge : k == "vertex" ? PK::Vertex : k == "profile" ? PK::Profile : k == "sketch" ? PK::Sketch :
                  k == "curve" ? PK::SkEnt : k == "plane" ? PK::CPlane : k == "canvas" ? PK::Canvas :
                  k == "form vertex" ? PK::FormVert : k == "form edge" ? PK::FormEdge : k == "form face" ? PK::FormFace : PK::Body;
        a.select(Sel{kind, p.at("owner"), jget(p, "sub", 0)}, jget(p, "add", false), false); return json{{"selection", (int)a.sel().size()}}; });
    add("select.clear", "clear selection", {}, [](App& a, const json&) { a.clearSelection(); return json("ok"); });
    add("select.get", "current selection", {}, [](App& a, const json&) { json r = json::array(); for (auto& s : a.sel()) r.push_back({{"kind", pkName(s.kind)}, {"owner", s.owner}, {"sub", s.sub}}); return r; });
    add("tool.start", "start a toolbar tool {id}", {"id"}, [](App& a, const json& p) { a.startTool(p.at("id")); return json{{"tool", a.tool ? a.tool->title() : ""}}; });
    add("tool.list", "all tool ids", {}, [](App&, const json&) { json r = json::array(); for (auto& d : toolDefs()) r.push_back({{"id", d.id}, {"label", d.label}, {"ws", d.ws}, {"group", d.group}, {"key", d.key}, {"implemented", d.implemented}}); return r; });
    add("tool.ok", "confirm the active tool", {}, [](App& a, const json&) { if (a.tool && a.tool->ok(a)) a.endTool(true); return json("ok"); });
    add("tool.cancel", "cancel the active tool", {}, [](App& a, const json&) { a.endTool(false); return json("ok"); });
    add("delete", "delete the selection (bodies, sketches, profiles, construction, canvases, sketch curves)", {}, [](App& a, const json&) {
        deleteSelection(a); return json{{"features", (int)a.doc().feats().size()}}; });

    // ---------------- recorder / loop / add-ins / claude
    add("record.start", "start full-screen recording (temp/video)", {}, [](App&, const json&) { Recorder::start(Paths::videos()); return json{{"file", Recorder::currentFile()}}; });
    add("record.stop", "stop recording", {}, [](App&, const json&) { std::string f = Recorder::currentFile(); Recorder::stop(); return json{{"file", f}}; });
    add("loop", "start the improvement loop {prompt, iterations}", {"prompt", "iterations"}, [](App& a, const json& p) {
        if (!loopStart(a, jget(p, "prompt", std::string("Improve 4D CASE")), (int)fval(p, "iterations", 1, ExprKind::Scalar))) throw std::runtime_error("loop failed to start");
        return json(loopStatus()); });
    add("loop.stop", "stop the improvement loop", {}, [](App&, const json&) { loopStop(); return json(loopStatus()); });
    add("loop.status", "loop status", {}, [](App&, const json&) { return json(loopStatus()); });
    add("addin.run", "run an add-in or script {name}", {"name"}, [](App& a, const json& p) {
        std::string n = p.at("name"); std::string dir = Paths::addins() + "/" + n; std::string entry = dir + "/main.py";
        std::string mf; if (readFile(dir + "/manifest.json", mf)) { try { entry = dir + "/" + json::parse(mf).value("entry", std::string("main.py")); } catch (...) {} }
        if (!fs::exists(P(entry))) throw std::runtime_error("add-in not found: " + entry);
        a.spawnPython(entry, n); return json("started"); });
    add("addin.list", "installed add-ins", {}, [](App&, const json&) {
        json r = json::array(); std::error_code ec;
        for (auto& e : fs::directory_iterator(P(Paths::addins()), ec)) if (e.is_directory()) r.push_back(U8(e.path().filename())); return r; });
    add("ui.addCommand", "add-in command button {id, label}", {"id", "label"}, [](App& a, const json& p) {
        std::string id = p.at("id"); for (auto& c : a.addinCommands) if (c.first == id) return json("exists");
        a.addinCommands.push_back({id, jget(p, "label", id)}); return json("ok"); });
    add("events.poll", "pending UI events for add-ins", {}, [](App& a, const json&) { json r = json::array(); while (!a.addinEvents.empty()) { r.push_back(a.addinEvents.front()); a.addinEvents.pop_front(); } return r; });
    add("claude", "message the AGENT (Claude Code CLI + MCP) {prompt}", {"prompt"}, [](App& a, const json& p) { a.askClaude(p.at("prompt")); return json("started"); });
    add("agent.ask", "AGENT: ask the designer a question with clickable options {question, options: [label | {label, description}], multi} - then end your turn",
        {"question"}, [](App&, const json& p) { return json(agent().ask(p)); });
    add("agent.place", "AGENT back to its default place (bottom right of the viewport, clear of the toolbars and BROWSER) {lift: screen px higher, height: px} (films: clear of a caption or counter)", {}, [](App& a, const json& p) {
        a.agentLift = (float)num(p, "lift", 0); a.agentHeight = (float)num(p, "height", 0); a.resetPanelPos = true; a.requestRedraw(); return json("ok"); });
    add("agent.plan", "AGENT: show / update the build plan {tasks: [{title, status: pending|active|done}]}", {}, [](App&, const json& p) { return json(agent().setPlan(p)); });
    add("tips.show", "show the TIPS panel {title, text (lines; '- ' = bullet), step}", {"text"}, [](App& a, const json& p) {
        a.tipsTitle = jget(p, "title", std::string()); a.tipsText = jget(p, "text", std::string()); a.tipsStep = jget(p, "step", std::string()); a.tipsRev++;
        S().showTips = false; return json("ok"); });   // TIPS panel removed in 0.0.16: kept as a no-op for old scripts
    add("ui.present", "presentation mode: cursor halo, click ripples, keys shown {on}", {}, [](App&, const json& p) { S().presentMode = jget(p, "on", true); return json("ok"); });
    add("tips.hide", "hide the TIPS panel", {}, [](App&, const json&) { S().showTips = false; return json("ok"); });
    add("ui.rects", "screen rectangles of named widgets in the last frame {prefix} (btn:<tool id>, menu:, grp:, dlg:ok, field:<label>, agent:, ask:, browser:)", {}, [](App&, const json& p) {
        std::string pre = jget(p, "prefix", std::string()); json r = json::object();
        for (auto& kv : ui::uiRects()) if (startsWith(kv.first, pre)) r[kv.first] = {kv.second[0], kv.second[1], kv.second[2], kv.second[3]};
        return r; });
    add("view.orbit", "turn the view around the target {yaw, pitch} (degrees; turntables)", {}, [](App& a, const json& p) {
        double yaw = fval(p, "yaw", 0, ExprKind::Angle) * M_PI / 180, pitch = fval(p, "pitch", 0, ExprKind::Angle) * M_PI / 180;
        a.tab().cam.orbit(-yaw / 0.008, -pitch / 0.008, a.worldUp(), true); a.applyCamLock(); a.requestRedraw(); return json("ok"); });
    add("view.frame", "fit the view to a box {x0,y0,z0,x1,y1,z1} (keeps the direction)", {}, [](App& a, const json& p) {
        a.frameMin = V3(num(p, "x0", -50), num(p, "y0", -50), num(p, "z0", 0)); a.frameMax = V3(num(p, "x1", 50), num(p, "y1", 50), num(p, "z1", 0));
        a.frameBox = true; a.fitView(jget(p, "animate", true)); return json("ok"); });
    add("view.lock", "lock the aim point and distance {on, x,y,z | box:[x0,y0,z0,x1,y1,z1], dist | zoom, shift: px left of center (default: center of the part AGENT leaves free)}; orbit and view.set still turn the view, nothing zooms or pans it (films)", {"on"}, [](App& a, const json& p) {
        a.camLock = jget(p, "on", true);
        if (!a.camLock) return json{{"lock", false}};
        Camera& c = a.tab().cam; c.animating = false;
        double shift = 0, freeW = 0; a.panelShift(shift, freeW);
        if (p.contains("box") && p["box"].is_array() && p["box"].size() == 6) {
            auto& b = p["box"]; V3 lo(b.at(0).get<double>(), b.at(1).get<double>(), b.at(2).get<double>()), hi(b.at(3).get<double>(), b.at(4).get<double>(), b.at(5).get<double>());
            a.camLockTarget = (lo + hi) * 0.5;
            double r = std::max(1.0, (hi - lo).len() * 0.5), nd = r / std::sin(c.fovy / 2) * 1.05;
            if (freeW > 0 && c.vpH > 0 && freeW < c.vpH) nd *= c.vpH / freeW;
            a.camLockDist = nd / std::max(0.05, num(p, "zoom", 1));
        } else {
            a.camLockTarget = V3(num(p, "x", c.target.x), num(p, "y", c.target.y), num(p, "z", c.target.z));
            a.camLockDist = num(p, "dist", c.dist) / std::max(0.05, num(p, "zoom", 1));
        }
        a.camLockShift = p.contains("shift") ? num(p, "shift", 0) : -1;
        a.applyCamLock(); a.requestRedraw();
        return json{{"lock", true}, {"target", {a.camLockTarget.x, a.camLockTarget.y, a.camLockTarget.z}}, {"dist", a.camLockDist}}; });
    add("view.project", "screen position of a model point {x,y,z} -> {x, y} in the window, {vx, vy} in the viewport (app.screenshot pixels)", {"x", "y", "z"}, [](App& a, const json& p) {
        ImVec2 o; if (!a.toScreen(V3(num(p, "x", 0), num(p, "y", 0), num(p, "z", 0)), o)) throw std::runtime_error("behind the camera");
        return json{{"x", o.x}, {"y", o.y}, {"vx", o.x - a.vpX}, {"vy", o.y - a.vpY}}; });
    add("canvas.fade", "fade all canvases {k: 0..1 times their own opacity; 1 = normal; not saved} (films: hide them gradually)", {"k"}, [](App& a, const json& p) {
        a.canvasFade = (float)std::max(0.0, std::min(1.0, num(p, "k", 1))); a.requestRedraw(); return json{{"fade", a.canvasFade}}; });
    add("canvas.visible", "show / hide canvases {name | id (all when omitted), on}", {}, [](App& a, const json& p) {
        bool on = jget(p, "on", false); int n = 0; std::string name = jget(p, "name", std::string()); int id = jget(p, "id", -1000000);
        std::vector<int> ids;
        for (auto& c : a.doc().state().canvases) if ((name.empty() && id == -1000000) || c.name == name || c.id == id || c.fid == id) ids.push_back(c.id);
        for (int cid : ids) { a.doc().setVisible("v:" + std::to_string(cid), on); n++; }
        a.doc().state(); a.requestRedraw(); return json{{"canvases", n}, {"visible", on}}; });
    add("body.rename", "rename a body {id, name}", {"id", "name"}, [](App& a, const json& p) {
        if (!a.doc().state().body(p.at("id").get<int>())) throw std::runtime_error("no body with this id");
        a.doc().bodyProps[p.at("id").get<int>()].name = p.at("name").get<std::string>(); a.doc().dirty = true; a.doc().state(); return json("ok"); });
    add("body.group", "put bodies in a browser group (folder) {ids: [id] | names: [name] | id, group} (empty group = none)", {"group"}, [](App& a, const json& p) {
        std::vector<int> ids;
        if (p.contains("ids") && p["ids"].is_array()) for (auto& i : p["ids"]) ids.push_back(i);
        else if (p.contains("names") && p["names"].is_array()) for (auto& n : p["names"]) ids.push_back(bodyByName(a, n));
        else if (p.contains("id")) ids.push_back(p["id"]);
        else ids = a.selectedBodies();
        const std::string g = a.groupPath(jget(p, "group", std::string())); for (int id : ids) a.doc().bodyProps[id].group = g;
        a.doc().dirty = true; return json{{"bodies", (int)ids.size()}}; });

    // ---------------- groups (0.0.22): a group is a named set of bodies that is built, selected, moved, rotated and scaled as one
    auto groupName = [](const json& p) { std::string g = jget(p, "group", jget(p, "name", std::string())); if (g.empty()) throw std::runtime_error("give the group name {group}"); return g; };
    auto groupBox = [](App& a, const std::string& g, double bb[6]) {
        Bnd_Box box; for (int id : a.groupMembers(g)) if (const Body* b = a.doc().state().body(id)) if (!b->shape.IsNull()) BRepBndLib::Add(b->shape, box);
        if (box.IsVoid()) return false; box.Get(bb[0], bb[1], bb[2], bb[3], bb[4], bb[5]); return true; };
    add("group.list", "groups with their bodies and bounds", {}, [groupBox](App& a, const json&) {
        std::vector<std::string> gs;
        for (auto& b : a.doc().state().bodies) { auto it = a.doc().bodyProps.find(b.id); if (it != a.doc().bodyProps.end() && !it->second.group.empty() && std::find(gs.begin(), gs.end(), it->second.group) == gs.end()) gs.push_back(it->second.group); }
        json r = json::array();
        for (auto& g : gs) {
            json o = {{"group", g}, {"name", groupLeaf(g)}, {"assembly", groupParent(g)}, {"ids", a.groupMembers(g)}, {"active", g == a.activeGroup}};
            double bb[6]; if (groupBox(a, g, bb)) o["bbox"] = {bb[0], bb[1], bb[2], bb[3], bb[4], bb[5]};
            r.push_back(o);
        }
        return r; });
    add("group.create", "make a group {group, ids: [id] | names: [name] (default: the selection)}; no name = next free \"Group N\"", {"group"}, [](App& a, const json& p) {
        std::vector<int> ids;
        if (p.contains("ids") && p["ids"].is_array()) for (auto& i : p["ids"]) ids.push_back(i);
        else if (p.contains("names") && p["names"].is_array()) for (auto& n : p["names"]) ids.push_back(bodyByName(a, n));
        else ids = a.selectedBodies();
        std::string g = a.groupBodies(ids, jget(p, "group", std::string()));
        return json{{"group", g}, {"bodies", (int)ids.size()}}; });
    add("group.active", "build into a group: bodies made from now on join it {group} (empty = off)", {"group"}, [](App& a, const json& p) {
        a.activeGroup = jget(p, "group", std::string()); a.requestRedraw(); return json{{"active", a.activeGroup}}; });
    add("group.select", "select every body of a group {group, add: false}", {"group"}, [groupName](App& a, const json& p) {
        std::string g = groupName(p); if (!jget(p, "add", false)) a.sel().clear();
        for (int id : a.groupMembers(g)) a.sel().insert(Sel{PK::Body, id, 0});
        if (a.tool) a.tool->onSelection(a); a.requestRedraw(); return json{{"selected", (int)a.groupMembers(g).size()}}; });
    add("group.rename", "rename a group {group, to}", {"group", "to"}, [groupName](App& a, const json& p) {
        std::string g = groupName(p), to = p.at("to").get<std::string>();
        g = a.groupPath(g); if (to.find('/') == std::string::npos && !groupParent(g).empty()) to = groupParent(g) + "/" + to;
        a.groupRepath(g, to);                            // features that move / scale the group by name follow the rename
        return json{{"group", to}}; });
    add("group.into", "sort a component or an assembly into an assembly {group | groups: [..], to} (to: name or path, new names are made, empty = top level). Several parts are a component, several components are an assembly, and assemblies can hold assemblies", {"to"}, [](App& a, const json& p) {
        json r = json::array(); std::vector<std::string> L; if (p.contains("groups")) for (auto& g : p["groups"]) L.push_back(g); if (p.contains("group")) L.push_back(p["group"]); if (L.empty()) throw std::runtime_error("give {group} or {groups}");
        for (auto& g : L) { std::string q = a.groupPath(g); if (a.groupMembers(q).empty()) throw std::runtime_error("no group '" + g + "'"); r.push_back(a.groupInto(q, p.at("to").get<std::string>())); } return json{{"groups", r}}; });
    add("group.tree", "the assembly tree {tree: {\"Drivetrain\": {\"Engine\": [\"Crankcase*\", \"Piston\"], \"Gearbox\": [..]}, ..}} sorts the parts: an object is an assembly, a list of part names (wildcards, group:X) a component; the first entry that names a part wins. Without tree: returns the present one with the number of parts", {}, [](App& a, const json& p) {
        auto& d = a.doc(); if (p.contains("tree")) { std::set<int> done; int n = 0; json miss = json::array(); std::map<int, std::string> old; for (auto& b : d.state().bodies) old[b.id] = d.bodyProps[b.id].group; d.groupHome.clear();
            std::function<void(const json&, const std::string&)> walk = [&](const json& t, const std::string& path) {
                if (t.is_object()) { for (auto& kv : t.items()) walk(kv.value(), path.empty() ? kv.key() : path + "/" + kv.key()); return; }
                for (auto& e : t) { std::string s = e; bool any = false; for (auto& b : d.state().bodies) { bool m = s == b.name || (startsWith(s, "group:") && groupHas(old[b.id], s.substr(6))) || (s.find('*') != std::string::npos && asmGlob(s, b.name)); if (!m) continue; any = true; if (done.insert(b.id).second) { const std::string& o = old[b.id]; if (!o.empty() && !d.groupHome.count(groupLeaf(o))) d.groupHome[groupLeaf(o)] = path; d.bodyProps[b.id].group = path; n++; } } if (!any) miss.push_back(s); } };
            walk(p["tree"], ""); d.dirty = true; a.requestRedraw(); json left = json::array(); for (auto& b : d.state().bodies) if (!done.count(b.id)) left.push_back(b.name); return json{{"sorted", n}, {"not_found", miss}, {"left", left}}; }
        json r = json::object(); for (auto& b : d.state().bodies) { std::string g = d.bodyProps[b.id].group; json* q = &r; while (!g.empty()) { size_t k = g.find('/'); std::string h = g.substr(0, k); q = &(*q)[h]; g = k == std::string::npos ? "" : g.substr(k + 1); } if (!q->contains("parts") || !(*q)["parts"].is_number()) (*q)["parts"] = 0; (*q)["parts"] = (*q)["parts"].get<int>() + 1; } return r; });
    add("group.material", "one material for every part of a component or assembly {group, material, color: false = keep the colors}", {"group", "material"}, [groupName](App& a, const json& p) {
        const ui::Material* m = ui::findMaterial(p["material"]); int n = 0; for (int id : a.groupMembers(groupName(p))) { auto& bp = a.doc().bodyProps[id]; bp.material = p["material"]; if (m && jget(p, "color", true)) bp.color = Col{m->r, m->g, m->b, 1}; n++; } a.doc().dirty = true; a.requestRedraw(); return json{{"bodies", n}, {"known", m != nullptr}}; });
    add("group.visible", "show or hide a component or assembly {group, on: true, only: false (true = hide everything else)}", {"group"}, [groupName](App& a, const json& p) {
        std::set<int> in; for (int id : a.groupMembers(groupName(p))) in.insert(id); bool on = jget(p, "on", true), only = jget(p, "only", false); std::vector<int> all; for (auto& b : a.doc().state().bodies) all.push_back(b.id); for (int id : all) { if (in.count(id)) a.doc().setVisible("b:" + std::to_string(id), on || only); else if (only) a.doc().setVisible("b:" + std::to_string(id), false); } a.doc().state(); a.requestRedraw(); return json{{"bodies", (int)in.size()}}; });
    add("group.ungroup", "dissolve a group: its parts and components go one level up {group}", {"group"}, [groupName](App& a, const json& p) {
        std::string g = a.groupPath(groupName(p)); int n = (int)a.groupMembers(g).size(); a.groupRepath(g, groupParent(g));   // what is in it goes one level up
        return json{{"bodies", n}}; });
    add("group.move", "move / rotate a whole group as one timeline feature {group, dx, dy, dz, rx, ry, rz (deg, expressions of user parameters allowed), pivot: \"center\" | [x,y,z] (rotation center, default origin), copy, name}; the group is found by name on every regenerate", {"group"}, [groupName, groupBox](App& a, const json& p) {
        std::string g = groupName(p);
        if (a.groupMembers(g).empty()) throw std::runtime_error("group '" + g + "' has no bodies");
        json fp = {{"groups", json::array({g})}, {"bodies", json::array()}, {"param", true}, {"copy", jget(p, "copy", false)}};
        for (const char* k : {"dx", "dy", "dz", "rx", "ry", "rz"}) fp[k] = p.contains(k) ? p[k] : json("0");
        if (p.contains("pivot")) {
            json pv = p["pivot"];
            if (pv.is_string() && pv == "center") fp["pivot"] = "center";   // the group's centre, found on every regenerate
            else if (pv.is_array() && pv.size() >= 3) { fp["px"] = pv[0]; fp["py"] = pv[1]; fp["pz"] = pv[2]; }
        }
        return addF(a, "move", fp, jget(p, "name", std::string("Move group " + g))); });
    add("group.scale", "scale a whole group as one timeline feature {group, s | sx, sy, sz, point: \"center\" | [x,y,z] (default: group center), name}", {"group", "s"}, [groupName](App& a, const json& p) {
        std::string g = groupName(p);
        if (a.groupMembers(g).empty()) throw std::runtime_error("group '" + g + "' has no bodies");
        json pt = p.value("point", json("center"));   // "center": the group's centre, found on every regenerate
        json fp = {{"groups", json::array({g})}, {"bodies", json::array()}, {"point", pt}};
        for (const char* k : {"s", "sx", "sy", "sz"}) if (p.contains(k)) fp[k] = p[k];
        return addF(a, "scale", fp, jget(p, "name", std::string("Scale group " + g))); });
    add("agent.say", "AGENT: the agent's message to the designer {text, images: [paths]}", {"text"}, [](App&, const json& p) {
        std::vector<std::string> im; for (auto& i : p.value("images", json::array())) im.push_back(i.get<std::string>());
        agent().say(jget(p, "text", std::string()), im); return json("ok"); });
    add("agent.inbox", "AGENT: new messages from the designer (text + image paths) since the last call", {}, [](App&, const json&) { return agent().inbox(); });
    add("agent.pick", "AGENT: answer the open question {options: [index | label], msg}", {}, [](App& a, const json& p) {
        return json(agent().pick(a, jget(p, "msg", -1), p.value("options", json::array()))); });
    add("agent.attach", "AGENT: attach an image file to the next designer message {path}", {"path"}, [](App& a, const json& p) {
        if (!agent().attachFile(p.at("path"))) throw std::runtime_error("not an image"); a.agentShowChat = true; S().showStatus = true; return json("ok"); });
    add("agent.reset", "AGENT: new conversation", {}, [](App&, const json&) { agent().reset(); return json("ok"); });
    add("agent.send", "AGENT: send a message as the designer {text} (with any pasted images)", {"text"}, [](App& a, const json& p) {
        a.agentShowChat = true; S().showStatus = true; agent().send(a, jget(p, "text", std::string())); return json("sent"); });
    add("agent.status", "AGENT: conversation state", {}, [](App&, const json&) {
        json plan = json::array(); for (auto& t : agent().plan) plan.push_back({{"title", t.title}, {"status", t.status}});
        return json{{"running", agent().running()}, {"session", agent().sessionId}, {"messages", (int)agent().msgs.size()}, {"steps", agent().steps},
                    {"pending_images", (int)agent().pending.size()}, {"plan", plan}, {"transcript", agent().transcript()}}; });
    add("test.start", "start the independent full-screen test recorder {fps, max (s)} -> temp/video/test_<time>.mp4 + .chat.json", {},
        [](App& a, const json& p) { return testrec::start(a, p); });
    add("test.stop", "stop the test recorder (it finishes the video)", {}, [](App&, const json&) { return testrec::stop(); });
    add("test.status", "test recorder state", {}, [](App&, const json&) { return testrec::status(); });
    add("test.chapter", "the test video goes on in a new chapter {title} (one file per chapter, joined into the full video at the end)", {},
        [](App&, const json& p) { testrec::chapter(jget(p, "title", std::string())); return testrec::status(); });
    // Claude session: Claude watches the AGENT chat and drives the real cursor (see Drive.h; docs/CLAUDE_SESSION.md)
    add("drive.start", "open a Claude session: record the screen, AGENT messages go to Claude {record, tempo}", {}, [](App& a, const json& p) { drive::start(a, p); return drive::state(a); });
    add("drive.end", "close the Claude session (the recording is saved)", {}, [](App& a, const json&) { drive::end(a, "ended through the API"); return drive::state(a); });
    add("drive.release", "Claude gives the cursor back to the designer", {}, [](App& a, const json&) { drive::release(a, "done"); return drive::state(a); });
    add("drive.pause", "pause / resume Claude's cursor {on}", {"on"}, [](App& a, const json& p) { drive::pause(jget(p, "on", !drive::paused()), "paused through the API"); return drive::state(a); });
    add("drive.run", "play a batch of human actions with the real cursor {actions: [{do: move|click|dclick|rclick|drag|orbit|pan|wheel|key|type|wait|until|api|say|tips|shot|focus, ...}], tempo}", {"actions"},
        [](App& a, const json& p) { return drive::submit(a, p.value("actions", json::array()), jget(p, "tempo", 1.0)); });
    add("drive.status", "a batch's progress and results {id} (no id: the session state)", {"id"}, [](App& a, const json& p) { return drive::status(a, jget(p, "id", -1)); });
    add("cmd", "run a command-line string {line}", {"line"}, [](App& a, const json& p) { return json(runCommandLine(a, jget(p, "line", std::string()))); });
    add("log", "write a line to the status log {text}", {"text"}, [](App&, const json& p) { Log::info("%s", jget(p, "text", std::string()).c_str()); return json("ok"); });
    return t;
}

const std::vector<MethodInfo>& methods() {
    static std::vector<MethodInfo> m;
    if (m.empty()) for (auto& e : table()) m.push_back(e.info);
    return m;
}

// ---------------- the work folder (C4dFolder): with MCP every output goes in there, whoever asks
static int s_remote = 0;
Remote::Remote() { ++s_remote; }
Remote::~Remote() { --s_remote; }

static json inWorkFolder(const std::string& method, json p) {
    if (!c4dfolder::on() || !p.is_object()) return p;
    if (s_remote) {
        if (method == "addin.run" || method == "loop") throw std::runtime_error("Not allowed: " + method + " starts Python, which the work folder does not limit. A person starts it in the app.");
        if (method == "app.settings" && p.contains("key"))
            for (const char* k : {"pythonExe", "claudeExe", "driveFolder", "serverPort", "serverEnabled", "control"})
                if (p["key"] == k) throw std::runtime_error(std::string("Not allowed: only a person changes ") + k + ", in SETTINGS.");
    }
    static const std::set<std::string> writes = {"doc.save", "export", "export.parts", "form.export", "drawing", "app.screenshot", "screenshot", "shot", "view.render", "view.film", "ui.film", "asm.bake", "test.start"};
    if (!writes.count(method)) return p;
    auto place = [](json& v, bool dir) {
        if (!v.is_string() || v.get<std::string>().empty()) return;
        const std::string f = c4dfolder::target(v.get<std::string>());
        std::error_code ec; fs::create_directories(dir ? P(f) : P(f).parent_path(), ec);
        v = f;
    };
    if (p.contains("path")) place(p["path"], false);
    if (p.contains("dir")) place(p["dir"], true);
    if (p.contains("paths") && p["paths"].is_array()) for (auto& q : p["paths"]) place(q, false);
    if (method == "export.parts" && p.contains("items") && p.contains("dir"))
        for (auto& it : p["items"]) if (it.contains("file")) c4dfolder::check(U8(P(p["dir"].get<std::string>()) / P(it["file"].get<std::string>())));
    if (p.contains("ffmpeg")) {      // a program of the computer, called ffmpeg, and none that was put into the work folder
        const std::string e = p["ffmpeg"].get<std::string>(), n = lower(fileName(e));
        if ((n != "ffmpeg" && n != "ffmpeg.exe") || (e != fileName(e) && c4dfolder::mayWrite(e))) throw std::runtime_error("Not allowed: ffmpeg must be the program ffmpeg.exe, outside the work folder");
    }
    if (p.contains("codec")) {       // options with one plain value each, so that no second output file can be named
        static const std::set<std::string> ok = {"-c:v", "-vcodec", "-preset", "-crf", "-pix_fmt", "-b:v", "-maxrate", "-minrate", "-bufsize", "-profile:v", "-level", "-level:v", "-tune", "-g", "-bf", "-refs", "-qp", "-cq", "-cq:v", "-rc", "-rc:v", "-q:v", "-movflags", "-tag:v", "-r", "-threads", "-spatial-aq", "-temporal-aq", "-rc-lookahead", "-multipass", "-compression_level"};
        std::istringstream in(p["codec"].get<std::string>()); std::string k, v;
        while (in >> k) {
            if (!ok.count(k) || !(in >> v) || v[0] == '-' || v.find_first_of("/\\=,;") != std::string::npos) throw std::runtime_error("Not allowed as a codec option with MCP: " + k);
        }
    }
    return p;
}

// numbers of steps and copies that would keep the program busy for hours
static void inBounds(const json& p) {
    if (!p.is_object()) return;
    static const std::vector<std::tuple<const char*, double, double>> most = {{"steps", 0, 100000}, {"frames", 1, 1000000}, {"count", 1, 20000}, {"levels", 0, 6}, {"iterations", 0, 1000}};
    for (auto& [k, lo, hi] : most) if (p.contains(k) && p[k].is_number() && !(p[k].get<double>() >= lo && p[k].get<double>() <= hi)) throw std::runtime_error(strf("%s: a number from %.0f to %.0f", k, lo, hi));
}

json call(App& app, const std::string& method, const json& params) {
    for (auto& e : table()) if (e.info.name == method) {
        // "group": the bodies this call makes join that group (any modelling command)
        struct PG { App& a; ~PG() { a.pendingGroup.clear(); } } pg{app};
        if (params.is_object() && params.contains("group") && params["group"].is_string() && method.rfind("group.", 0) != 0 && method != "body.group")
            app.pendingGroup = app.groupPath(params["group"].get<std::string>());
        try { inBounds(params); return json{{"ok", true}, {"result", e.fn(app, inWorkFolder(method, params.is_null() ? json::object() : params))}}; }
        catch (const std::exception& ex) {
            // "[json.exception.out_of_range.403] key 'path' not found" -> "'path' is missing"
            std::string t = ex.what();
            if (t.rfind("[json.exception.", 0) == 0) {
                if (size_t k = t.find("] "); k != std::string::npos) t = t.substr(k + 2);
                if (size_t b = t.find("' not found"); t.rfind("key '", 0) == 0 && b != std::string::npos) t = t.substr(4, b - 3) + " is missing";
                t = method + ": " + t + " (help shows what a command takes)";
            }
            return json{{"ok", false}, {"error", t}};
        }
        catch (const Standard_Failure& ex) { return json{{"ok", false}, {"error", std::string("OCCT: ") + ex.GetMessageString()}}; }
    }
    return json{{"ok", false}, {"error", "unknown method '" + method + "' (try: help)"}};
}

static json parseValue(const std::string& v) {
    if (v.empty()) return "";
    try { return json::parse(v); } catch (...) {}
    return v;
}

std::string runCommandLine(App& app, const std::string& raw) {
    std::string line = trim(raw);
    if (line.empty()) return "";
    Log::cmd("> %s", line.c_str());
    if (line[0] == '?') { app.askClaude(trim(line.substr(1))); return "asking Claude..."; }
    // tokenise respecting quotes
    std::vector<std::string> tok; std::string cur; bool q = false;
    for (size_t i = 0; i < line.size(); i++) {
        char c = line[i];
        if (c == '"') { q = !q; continue; }
        if (!q && (c == ' ' || c == '\t')) { if (!cur.empty()) { tok.push_back(cur); cur.clear(); } continue; }
        if (!q && c == '{') { std::string rest = line.substr(i); tok.push_back(rest); cur.clear(); i = line.size(); break; }
        cur += c;
    }
    if (!cur.empty()) tok.push_back(cur);
    if (tok.empty()) return "";
    std::string method = tok[0];
    // aliases
    static const std::map<std::string, std::string> alias = {{"save", "doc.save"}, {"open", "doc.open"}, {"new", "doc.new"}, {"status", "app.status"},
        {"errors", "app.errors"}, {"shot", "app.screenshot"}, {"screenshot", "app.screenshot"}, {"fit", "view.fit"}, {"home", "view.home"}, {"view", "view.set"},
        {"seek", "timeline.seek"}, {"branch", "timeline.branch"}, {"features", "feature.list"}, {"bodies", "body.list"}, {"sketch", "sketch.begin"},
        {"finish", "sketch.finish"}, {"line", "sketch.line"}, {"rect", "sketch.rect"}, {"circle", "sketch.circle"}, {"polygon", "sketch.polygon"},
        {"tool", "tool.start"}, {"rec", "record.start"}, {"stop", "record.stop"}, {"tools", "tool.list"}, {"addin", "addin.run"}};
    auto a = alias.find(method); if (a != alias.end()) method = a->second;
    if (method == "test" && tok.size() > 1 && (tok[1] == "start" || tok[1] == "stop" || tok[1] == "status")) { method = "test." + tok[1]; tok.erase(tok.begin() + 1); }
    if (method == "loop" && tok.size() > 1 && tok[1] == "stop") method = "loop.stop";
    if (method == "loop" && tok.size() > 1 && tok[1] == "status") method = "loop.status";
    const MethodInfo* mi = nullptr; for (auto& m : methods()) if (m.name == method) mi = &m;
    if (!mi) {
        if (S().cmdUnknownToClaude) { app.askClaude(line); return "asking Claude..."; }
        Log::warn("unknown command '%s' — type help, or start with ? to ask Claude", tok[0].c_str());
        return "unknown";
    }
    json params = json::object();
    size_t posi = 0;
    for (size_t i = 1; i < tok.size(); i++) {
        const std::string& t = tok[i];
        if (!t.empty() && t[0] == '{') { try { auto j = json::parse(t); for (auto& kv : j.items()) params[kv.key()] = kv.value(); } catch (std::exception& e) { Log::warn("bad JSON: %s", e.what()); } continue; }
        size_t eq = t.find('=');
        if (eq != std::string::npos) params[t.substr(0, eq)] = parseValue(t.substr(eq + 1));
        else if (posi < mi->positional.size()) params[mi->positional[posi++]] = parseValue(t);
    }
    json r = call(app, method, params);
    std::string out = r.value("ok", false) ? r["result"].dump(-1, ' ', false, json::error_handler_t::replace) : ("error: " + r.value("error", std::string("?")));
    if (out.size() > 4000) out = out.substr(0, 4000) + " ...";
    if (r.value("ok", false)) Log::info("%s", out.c_str()); else Log::warn("%s", out.c_str());
    return out;
}

} // namespace api
} // namespace c4d
