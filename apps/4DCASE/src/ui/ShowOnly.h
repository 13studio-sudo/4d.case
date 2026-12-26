// 4D CASE: Show only / Show all / Find in browser for the viewport and browser right-click menus.
// A face, edge or vertex counts as its body. Show all brings back what Show only hid (or every hidden body).
#pragma once
#include <algorithm>
#include <string>
#include <vector>
#include "app/App.h"

namespace c4d {
namespace ui {

inline std::vector<int> selectedBodyIds(App& app) {
    std::vector<int> ids;
    for (auto& s : app.sel())
        if (s.owner >= 0 && (s.kind == PK::Body || s.kind == PK::Face || s.kind == PK::Edge || s.kind == PK::Vertex) &&
            std::find(ids.begin(), ids.end(), s.owner) == ids.end())
            ids.push_back(s.owner);
    return ids;
}

inline std::vector<std::string>& hiddenByShowOnly() { static std::vector<std::string> v; return v; }

inline void showOnly(App& app, std::vector<int> keep) {
    if (keep.empty()) return;
    Document& d = app.doc();
    std::vector<std::pair<int, bool>> all;                       // copy first: setVisible rebuilds the state
    for (auto& b : app.displayState().bodies) all.push_back({b.id, b.visible});
    auto& hid = hiddenByShowOnly();
    for (auto& [id, vis] : all) {
        bool k = std::find(keep.begin(), keep.end(), id) != keep.end();
        std::string key = "b:" + std::to_string(id);
        if (!k && vis) { d.setVisible(key, false); hid.push_back(key); }
        else if (k && !vis) d.setVisible(key, true);
    }
    d.state(); app.requestRedraw();
}

inline void showAll(App& app) {
    Document& d = app.doc();
    auto& hid = hiddenByShowOnly();
    if (hid.empty()) {
        std::vector<int> off;
        for (auto& b : app.displayState().bodies) if (!b.visible) off.push_back(b.id);
        for (int id : off) d.setVisible("b:" + std::to_string(id), true);
    } else {
        for (auto& k : hid) d.setVisible(k, true);
    }
    hid.clear();
    d.state(); app.requestRedraw();
}

inline void findInBrowser(App& app, int bodyId) {
    if (bodyId < 0) return;
    app.revealBody = bodyId;                                     // the browser opens Bodies and scrolls to it
    S().showBrowser = true;
    app.requestRedraw();
}

}  // namespace ui
}  // namespace c4d
