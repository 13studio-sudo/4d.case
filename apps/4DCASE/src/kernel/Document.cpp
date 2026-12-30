#include "kernel/Document.h"
#include <set>
#include "core/Log.h"
#include "core/Settings.h"
#include "core/Util.h"
#include "core/Zip.h"
#include "core/Crash.h"
#include "core/Expr.h"
#include <atomic>
#include "core/Work.h"

namespace c4d {

static std::atomic<int> s_uid{1};

Feature Feature::fromJson(const json& j) {
    Feature f;
    f.id = jget(j, "id", 0); f.type = jget(j, "type", std::string()); f.name = jget(j, "name", std::string());
    f.p = j.contains("p") ? j["p"] : json::object(); f.suppressed = jget(j, "sup", false);
    return f;
}

Document::Document() {
    uid = s_uid++;
    branches.push_back(Branch());
    cache.push_back(ModelState::origin(originZ));
    validCount = 0;
}

void Document::initOrientation(const std::string& a) {
    upAxis = a == "Y" ? "Y" : a == "X" ? "X" : "Z";
    originZ = upAxis == "Z";
    cache.assign(1, ModelState::origin(originZ));
    cache.resize(feats().size() + 1);
    validCount = 0;
}

int Document::indexOf(int fid) const {
    auto& f = br().features;
    for (size_t i = 0; i < f.size(); i++) if (f[i].id == fid) return (int)i;
    return -1;
}
Feature* Document::feature(int fid) { int i = indexOf(fid); return i < 0 ? nullptr : &feats()[i]; }

void Document::setMarker(int m) {
    m = std::max(0, std::min((int)feats().size(), m));
    br().marker = m;
}

void Document::invalidateFrom(int idx) {
    if (idx < 0) idx = 0;
    validCount = std::min(validCount, idx);
}

void Document::ensureCache(int count) {
    auto& f = feats();
    count = std::max(0, std::min(count, (int)f.size()));
    if ((int)cache.size() < (int)f.size() + 1) cache.resize(f.size() + 1);
    if (validCount >= count) return;
    // user parameters available to feature expressions
    Expr::params() = params;
    const bool busy = work::state().on;      // opened beside the window (App::openFile): one line for each step, and Cancel between two steps
    for (int i = validCount; i < count; i++) {
        if (busy && work::stopped()) { validCount = i; return; }
        if (busy) work::step(strf("Building step %d of %d", i + 1, count), 0.10f + 0.60f * i / count);
        Activity act(strf("Regenerating %d/%d  %s", i + 1, count, f[i].name.c_str()), (float)(i + 1) / count);
        applyNames(cache[i]);   // a step finds the bodies before it under the names the user gave them, also when the file is opened
        cache[i + 1] = cache[i];
        Feature& ft = f[i];
        ft.error.clear();
        if (ft.suppressed) continue;
        work::Item line(strf("Step %d of %d: %s", i + 1, count, ft.name.c_str()));
        std::string err;
        bool ok = false;
        Crash::guard(("feature " + ft.name).c_str(), [&] { ok = runFeature(*this, cache[i + 1], ft, err); }, &err);
        if (!ok) {
            ft.error = err.empty() ? "failed" : err;
            cache[i + 1] = cache[i]; line.fail(ft.error);
            Log::warn("%s: %s", ft.name.c_str(), ft.error.c_str());
        }
        regenCounter++;
    }
    validCount = count;
}

void Document::applyNames(ModelState& st) const {
    if (bodyProps.empty()) return;
    for (auto& b : st.bodies) { auto it = bodyProps.find(b.id); if (it == bodyProps.end() || it->second.name.empty() || it->second.name == b.name) continue;
        if (b.born.empty()) b.born = b.name; b.name = it->second.name; }   // renamed by the user
}

void Document::applyVisibility(ModelState& st, int count) const {
    // a sketch consumed by an active (pre-marker) feature is hidden unless the user showed it
    std::set<int> consumed;
    const auto& fs = br().features;
    for (int i = 0; i < count && i < (int)fs.size(); i++) {
        const Feature& f = fs[i];
        if (f.suppressed || f.type == "sketch" || !f.p.contains("profiles") || !f.p["profiles"].is_array()) continue;
        for (auto& r : f.p["profiles"]) if (r.is_object() && r.contains("sk") && r["sk"].is_number_integer()) consumed.insert(r["sk"].get<int>());
    }
    applyNames(st);
    for (auto& b : st.bodies) b.visible = visible("b:" + std::to_string(b.id), true);
    for (auto& s : st.sketches) s.visible = visible("s:" + std::to_string(s.fid), !consumed.count(s.fid));
    // origin: XY / XZ / YZ planes and the origin point show by default, origin axes do not
    for (auto& c : st.constructs) c.visible = visible("c:" + std::to_string(c.id), c.id >= 0 || (c.id >= -3 || c.id == -7));
    for (auto& f : st.forms) f.visible = visible("f:" + std::to_string(f.id), true);
    for (auto& c : st.canvases) c.visible = visible("v:" + std::to_string(c.id), true);
}

const ModelState& Document::stateAt(int count) {
    count = std::max(0, std::min(count, (int)feats().size()));
    ensureCache(count);
    applyVisibility(cache[count], count);
    return cache[count];
}
const ModelState& Document::state() { return stateAt(marker()); }

std::string Document::uniqueName(const std::string& base) const {
    int n = 1;
    for (auto& f : br().features) if (startsWith(f.name, base)) n++;
    return strf("%s%d", base.c_str(), n);
}

int Document::addFeature(const std::string& type, const std::string& name, const json& p, bool cp) {
    if (cp) checkpoint();
    // a body is numbered 100 x feature + place: the numbers behind an import of more than 100 parts belong to it, the next feature starts after them
    for (auto& s : cache) for (auto& b : s.bodies) if (b.id < Document::farBody && b.id / 100 >= nextFeatureId) nextFeatureId = b.id / 100 + 1;
    Feature f; f.id = nextFeatureId++; f.type = type; f.name = name.empty() ? uniqueName(type) : name; f.p = p;
    int at = marker();
    feats().insert(feats().begin() + at, f);
    cache.insert(cache.begin() + at + 1, ModelState());
    invalidateFrom(at);
    br().marker = at + 1;
    dirty = true;
    Log::cmd("+ %s", f.name.c_str());
    return f.id;
}

bool Document::updateFeature(int fid, const json& p, bool cp) {
    int i = indexOf(fid); if (i < 0) return false;
    if (cp) checkpoint();
    feats()[i].p = p;
    invalidateFrom(i);
    dirty = true;
    return true;
}
bool Document::renameFeature(int fid, const std::string& n) {
    int i = indexOf(fid); if (i < 0) return false;
    checkpoint(); feats()[i].name = n; dirty = true; return true;
}
bool Document::removeFeature(int fid) {
    int i = indexOf(fid); if (i < 0) return false;
    checkpoint();
    feats().erase(feats().begin() + i);
    if (i + 1 < (int)cache.size()) cache.erase(cache.begin() + i + 1);
    if (br().marker > i) br().marker--;
    invalidateFrom(i);
    dirty = true;
    return true;
}
bool Document::suppressFeature(int fid, bool s) {
    int i = indexOf(fid); if (i < 0) return false;
    checkpoint(); feats()[i].suppressed = s; invalidateFrom(i); dirty = true; return true;
}

std::string Document::blobKey(const std::string& prefix, const std::string& data) { return strf("%s_%08x_%zu", prefix.c_str(), crc32(data.data(), data.size()), data.size()); }
std::string Document::addBlob(const std::string& prefix, const std::string& data) {
    std::string key = blobKey(prefix, data);
    blobs[key] = data;
    return key;
}

// ---------------------------------------------------------------- branches
int Document::branchFromMarker(const std::string& name) {
    checkpoint();
    Branch b;
    b.name = name.empty() ? strf("branch-%d", (int)branches.size()) : name;
    b.features.assign(br().features.begin(), br().features.begin() + marker());
    b.marker = (int)b.features.size();
    b.parent = cur; b.forkAt = marker();
    b.params = params;                 // a branch starts with the parameters of the moment it forks
    branches.push_back(b);
    switchBranch((int)branches.size() - 1);
    Log::info("Branch '%s' created at step %d", b.name.c_str(), b.forkAt);
    return cur;
}

void Document::switchBranch(int i) {
    if (i < 0 || i >= (int)branches.size()) return;
    if (cur >= 0 && cur < (int)branches.size()) branches[cur].params = params;   // keep the branch's own values
    loadBranch(i);
}

void Document::loadBranch(int i) {
    if (i < 0 || i >= (int)branches.size()) return;
    cur = i;
    params = branches[i].params;
    cache.assign(1, ModelState::origin(originZ));
    cache.resize(feats().size() + 1);
    validCount = 0;
    dirty = true;
}

bool Document::deleteBranch(int i) {
    if (branches.size() <= 1 || i < 0 || i >= (int)branches.size()) return false;
    checkpoint();
    branches[cur].params = params;
    int keep = cur > i ? cur - 1 : std::min(cur, (int)branches.size() - 2);
    branches.erase(branches.begin() + i);
    for (auto& b : branches) { if (b.parent == i) b.parent = -1; else if (b.parent > i) b.parent--; }
    loadBranch(keep);
    return true;
}

// ---------------------------------------------------------------- undo
static json timelineJson(const Document& d) {
    json j; j["cur"] = d.cur; j["next"] = d.nextFeatureId;
    json B = json::array();
    for (auto& b : d.branches) {
        json F = json::array(); for (auto& f : b.features) F.push_back(f.toJson());
        bool live = &b == &d.branches[d.cur];
        B.push_back({{"name", b.name}, {"marker", b.marker}, {"parent", b.parent}, {"forkAt", b.forkAt}, {"features", F},
                     {"params", live ? d.params : b.params}});
    }
    j["branches"] = B;
    json bp = json::object();
    for (auto& kv : d.bodyProps) bp[std::to_string(kv.first)] = {{"c", {kv.second.color.r, kv.second.color.g, kv.second.color.b, kv.second.color.a}}, {"m", kv.second.material}, {"o", kv.second.opacity}, {"g", kv.second.group}, {"n", kv.second.name}};
    j["bodyProps"] = bp; if (!d.groupHome.empty()) j["groupHome"] = d.groupHome;
    j["params"] = d.params;
    j["vis"] = d.vis;
    if (!d.asmDef.is_null()) j["asm"] = d.asmDef;
    return j;
}

void Document::checkpoint() {
    undoStack.push_back(timelineJson(*this).dump());
    while ((int)undoStack.size() > std::max(1, S().undoLimit)) undoStack.pop_front();
    redoStack.clear();
}

void Document::restoreSnapshot(const std::string& s) {
    std::vector<std::string> before;
    for (auto& f : feats()) before.push_back(f.toJson().dump());
    int oldCur = cur;
    json j = json::parse(s);
    branches.clear();
    auto docParams = jget(j, "params", std::map<std::string, double>());   // files before 0.0.29: one set for all branches
    for (auto& b : j["branches"]) {
        Branch br; br.name = b["name"]; br.marker = b["marker"]; br.parent = b["parent"]; br.forkAt = b["forkAt"];
        br.params = b.contains("params") ? b["params"].get<std::map<std::string, double>>() : docParams;
        for (auto& f : b["features"]) br.features.push_back(Feature::fromJson(f));
        branches.push_back(br);
    }
    cur = j["cur"]; nextFeatureId = j["next"];
    bodyProps.clear();
    if (j.contains("bodyProps")) for (auto& kv : j["bodyProps"].items()) {
        BodyProps p; auto c = kv.value()["c"]; p.color = Col{c[0], c[1], c[2], c[3]}; p.material = kv.value()["m"];
        p.opacity = jget(kv.value(), "o", 1.0f);
        p.group = jget(kv.value(), "g", std::string());
        p.name = jget(kv.value(), "n", std::string());
        bodyProps[std::stoi(kv.key())] = p;
    }
    groupHome = jget(j, "groupHome", std::map<std::string, std::string>());
    params = (cur >= 0 && cur < (int)branches.size()) ? branches[cur].params : docParams;
    auto oldParams = Expr::params();
    vis = jget(j, "vis", std::map<std::string, bool>());
    { json a = j.contains("asm") ? j["asm"] : json(); if (a != asmDef) { asmDef = a; asmRev++; } }
    if (cur != oldCur) { loadBranch(cur); return; }
    if (oldParams != params) { cache.resize(feats().size() + 1); invalidateFrom(0); dirty = true; return; }
    // regenerate from the first changed feature only
    auto& f = feats();
    size_t k = 0;
    while (k < f.size() && k < before.size() && f[k].toJson().dump() == before[k]) k++;
    cache.resize(f.size() + 1);
    invalidateFrom((int)k);
    dirty = true;
}

bool Document::undo() {
    if (undoStack.empty()) return false;
    redoStack.push_back(timelineJson(*this).dump());
    std::string s = undoStack.back(); undoStack.pop_back();
    restoreSnapshot(s);
    return true;
}
bool Document::redo() {
    if (redoStack.empty()) return false;
    undoStack.push_back(timelineJson(*this).dump());
    std::string s = redoStack.back(); redoStack.pop_back();
    restoreSnapshot(s);
    return true;
}

// ---------------------------------------------------------------- persistence
json Document::toJson() const {
    json j = timelineJson(*this);
    j["format"] = "4DCASE"; j["version"] = C4D_VERSION; j["name"] = name; j["units"] = S().units; j["upAxis"] = upAxis; j["originZ"] = originZ;
    return j;
}

bool Document::fromJson(const json& j) {
    const std::string f = jget(j, "format", std::string());
    if (f != "4DCASE" && f != "3DCASE") return false;   // designs of earlier versions open too
    name = jget(j, "name", name);
    upAxis = jget(j, "upAxis", std::string("Y"));   // designs saved before 0.0.3 were Y up
    originZ = jget(j, "originZ", false);
    restoreSnapshot(j.dump());
    switchBranch(cur);
    return true;
}

bool Document::save(const std::string& p, std::string* err) {
    if (!c4dfolder::mayWrite(p)) { if (err) *err = c4dfolder::refusal(p); return false; }
    std::vector<ZipEntry> z;
    z.push_back({"document.json", toJson().dump(1)});
    for (auto& kv : blobs) z.push_back({"blobs/" + kv.first, kv.second});
    for (auto& q : partsToFile(*this, 25)) z.push_back({"parts/" + q.first, q.second});   // finished shapes of slow parts: the file opens without building them again
    if (!zipWrite(p, z)) { if (err) *err = "cannot write " + p; return false; }
    path = p; name = fileStem(p); dirty = false;
    return true;
}

bool Document::load(const std::string& p, std::string* err) {
    std::vector<ZipEntry> z;
    work::step("Reading the file", 0.f);
    { work::Item line("Reading the file"); std::string why; if (!zipRead(p, z, &why)) { line.fail(why); if (err) *err = why; return false; } }
    int saved = 0, k = 0; for (auto& e : z) if (startsWith(e.name, "parts/")) saved++;
    work::Item content(saved ? strf("Loading the design and %d finished parts", saved) : std::string("Loading the design"));
    const ZipEntry* d = zipFind(z, "document.json");
    if (!d) { content.fail("document.json missing"); if (err) *err = "document.json missing"; return false; }
    blobs.clear();
    for (auto& e : z) if (startsWith(e.name, "blobs/")) blobs[e.name.substr(6)] = e.data;
        else if (startsWith(e.name, "parts/")) { if (work::stopped()) { if (err) *err = "canceled"; return false; } k++; work::step(strf("Loading finished part %d of %d", k, saved), 0.02f + 0.08f * k / saved); std::string x; Crash::guard("part shape", [&] { partFromFile(e.name.substr(6), e.data); }, &x); }
    try {
        if (!fromJson(json::parse(d->data))) { content.fail("not a 4D CASE document"); if (err) *err = "not a 4D CASE document"; return false; }
    } catch (std::exception& e) { content.fail(e.what()); if (err) *err = e.what(); return false; }
    path = p; name = fileStem(p); dirty = false;
    undoStack.clear(); redoStack.clear();
    return true;
}

} // namespace c4d
