#include "Settings.h"
#include "Util.h"
#include "../ui3d/C4dSuite.h"
#include <nlohmann/json.hpp>
#include <thread>
#include <cstdio>
#include <algorithm>

using json = nlohmann::json;

std::string Settings::path() const { return util::join(util::appDataDir(), "settings.json"); }

void Settings::load() {
    unsigned hw = std::thread::hardware_concurrency();
    nProcs = hw >= 4 ? (int)hw / 2 : 1;   // physical cores on SMT CPUs
    bool ok = false;
    std::string t = util::readText(path(), &ok);
    if (!ok) return;
    try {
        json j = json::parse(t);
        enginePath = j.value("enginePath", "");
        runsDir = j.value("runsDir", "");
        nProcs = j.value("nProcs", nProcs);
        showStart = j.value("showStart", true);
        showDiag = j.value("showDiag", true);
        perspective = j.value("perspective", false);
        colorMap = j.value("colorMapV2", 1);
        oldLook = !j.contains("theme");
        c4dui::look().fromJson(j);
        c4dui::control().fromJson(j);
        if (j.contains("geoSurface") && j["geoSurface"].is_array() && j["geoSurface"].size() == 3) {
            geoSurfaceSet = true;
            for (int i = 0; i < 3; ++i) geoSurface[i] = j["geoSurface"].at(i).get<float>();
        }
        if (j.contains("geoLine") && j["geoLine"].is_array() && j["geoLine"].size() == 4) {
            geoLineSet = true;
            for (int i = 0; i < 4; ++i) geoLine[i] = j["geoLine"].at(i).get<float>();
        }
        recent.clear();
        for (auto& r : j.value("recent", json::array())) recent.push_back(r.get<std::string>());
    } catch (...) {
    }
}

void Settings::save() const {
    json j;
    j["enginePath"] = enginePath;
    j["runsDir"] = runsDir;
    j["nProcs"] = nProcs;
    j["showStart"] = showStart;
    j["showDiag"] = showDiag;
    j["perspective"] = perspective;
    j["colorMapV2"] = colorMap;
    c4dui::look().toJson(j);
    c4dui::control().toJson(j);
    if (geoSurfaceSet) j["geoSurface"] = {geoSurface[0], geoSurface[1], geoSurface[2]};
    if (geoLineSet) j["geoLine"] = {geoLine[0], geoLine[1], geoLine[2], geoLine[3]};
    j["recent"] = recent;
    util::writeText(path(), j.dump(2));
}

void Settings::addRecent(const std::string& p) {
    for (size_t i = 0; i < recent.size(); ++i)
        if (recent[i] == p) { recent.erase(recent.begin() + i); break; }
    recent.insert(recent.begin(), p);
    if (recent.size() > 8) recent.resize(8);
}

std::string Settings::effectiveRunsDir() const {
    if (c4dfolder::ready()) return !runsDir.empty() && c4dfolder::mayWrite(runsDir) ? runsDir : c4dfolder::place("runs");
    if (!runsDir.empty()) return runsDir;
    // portable: <program folder>\runs next to bin\ (the folder the zip was extracted to), if writable and without spaces
    static std::string portable;   // checked once per session (the probe writes a file)
    static bool checked = false;
    if (!checked) {
        checked = true;
        std::string exe = util::exeDir();
        std::string rootDir = util::lower(util::filename(exe)) == "bin" ? util::parent(exe) : exe;
        std::string d = util::join(rootDir, "runs");
        if (d.find(' ') == std::string::npos && util::makeDirs(d)) {
            std::string probe = util::join(d, ".write_test");
            if (util::writeText(probe, "ok")) { std::remove(probe.c_str()); portable = d; }
        }
    }
    if (!portable.empty()) return portable;
    std::string d = util::join(util::documentsDir(), "runs");
    if (d.find(' ') != std::string::npos) d = "C:\\4DCASE_CFD_runs";  // OpenFOAM does not like spaces in paths
    return d;
}
