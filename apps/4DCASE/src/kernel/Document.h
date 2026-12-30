// 4D CASE — a design document: feature timeline with branches, cached replay
// states for instant scrubbing, undo/redo snapshots and .case persistence.
#pragma once
#include <string>
#include <vector>
#include <deque>
#include <map>
#include "core/Json.h"
#include "kernel/Model.h"

namespace c4d {

struct Feature {
    int id = 0;
    std::string type;       // sketch extrude revolve ... (see Features.cpp)
    std::string name;
    json p = json::object();
    bool suppressed = false;
    std::string error;      // last regeneration error (not saved)
    json toJson() const { return json{{"id", id}, {"type", type}, {"name", name}, {"p", p}, {"sup", suppressed}}; }
    static Feature fromJson(const json& j);
};

struct Branch {
    std::string name = "main";
    std::vector<Feature> features;
    int marker = 0;         // number of active features (timeline position)
    int parent = -1, forkAt = 0;
    std::map<std::string, double> params;   // this branch's user parameters (the active branch's live copy is Document::params)
};

class Document {
public:
    Document();
    std::string name = "Untitled";
    std::string path;
    bool dirty = false;
    std::string upAxis = "Z";          // modeling orientation of this design: X | Y | Z (view only, geometry is not rotated)
    bool originZ = true;               // origin-plane convention fixed at creation (XZ sketch Y = +Z); old designs: false
    void initOrientation(const std::string& a);   // new designs only: sets upAxis and the origin convention
    int uid = 0;
    json asmDef;                       // assembly: components, joints, couplings, motion studies (Assembly.h)
    int asmRev = 0;                    // raised on every change of asmDef

    std::vector<Branch> branches;
    int cur = 0;
    int nextFeatureId = 1;
    std::map<std::string, std::string> blobs;          // imported geometry, images
    std::map<int, std::string> partKey;                // part feature -> key of its finished shape (Features.cpp)
    std::map<int, BodyProps> bodyProps;                // appearance / material per body id
    std::map<std::string, std::string> groupHome;      // component name -> its place in the assembly tree (parts built again go back there)
    std::map<std::string, double> params;              // user parameters
    std::map<std::string, bool> vis;                   // visibility overrides: b:<id> s:<fid> c:<id> f:<id> v:<id>
    void setVisible(const std::string& key, bool on) { vis[key] = on; applyVis = true; }
    bool visible(const std::string& key, bool def) const { auto it = vis.find(key); return it == vis.end() ? def : it->second; }

    // --- timeline ---
    Branch& br() { return branches[cur]; }
    const Branch& br() const { return branches[cur]; }
    std::vector<Feature>& feats() { return branches[cur].features; }
    int marker() const { return branches[cur].marker; }
    void setMarker(int m);
    int indexOf(int fid) const;
    Feature* feature(int fid);

    // state after the marker (regenerates lazily)
    const ModelState& state();
    const ModelState& stateAt(int count);              // after `count` features
    void invalidateFrom(int featureIndex);
    int regenCount() const { return regenCounter; }

    // edits (each records an undo checkpoint)
    int addFeature(const std::string& type, const std::string& name, const json& p, bool cp = true);  // inserted at marker
    bool updateFeature(int fid, const json& p, bool checkpoint = true);
    bool renameFeature(int fid, const std::string& n);
    bool removeFeature(int fid);
    bool suppressFeature(int fid, bool s);
    std::string uniqueName(const std::string& base) const;

    // --- branches ---
    int branchFromMarker(const std::string& name);
    void switchBranch(int i);
    void loadBranch(int i);            // make branch i current (its parameters become the live ones), no store
    bool deleteBranch(int i);

    // --- undo ---
    void checkpoint();
    bool undo();
    bool redo();
    bool canUndo() const { return !undoStack.empty(); }
    bool canRedo() const { return !redoStack.empty(); }

    // --- persistence ---
    json toJson() const;
    bool fromJson(const json& j);
    bool save(const std::string& path, std::string* err = nullptr);
    bool load(const std::string& path, std::string* err = nullptr);

    std::string addBlob(const std::string& prefix, const std::string& data);
    static std::string blobKey(const std::string& prefix, const std::string& data);   // the name addBlob gives this data
    static constexpr int farBody = 1000000000;      // numbers from here: a body whose own number was already taken (a pattern that grew past 100 later)
    int bodyIdFor(int fid, int k) const { return fid * 100 + k; }

    const std::vector<ModelState>& states() const { return cache; }   // the model after every feature (0 = empty)
private:
    std::vector<ModelState> cache;
    int validCount = 0;      // cache[0..validCount] valid
    int regenCounter = 0;
    bool applyVis = true;
    void applyVisibility(ModelState& st, int count) const;
    void applyNames(ModelState& st) const;
    std::deque<std::string> undoStack, redoStack;
    void ensureCache(int count);
    void restoreSnapshot(const std::string& s);
};

// executes one feature on a state; implemented in Features.cpp
bool runFeature(Document& doc, ModelState& st, Feature& f, std::string& err);
std::vector<std::pair<std::string, std::string>> partsToFile(const Document& doc, double minMs);   // finished shapes of parts that took longer than minMs: key, data
void partFromFile(const std::string& key, const std::string& data);
// rebuild sketch-derived data (profiles) after editing
void rebuildSketchObj(SketchObj& so);

} // namespace c4d
