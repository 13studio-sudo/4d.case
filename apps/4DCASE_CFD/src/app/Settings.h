// 4D CASE CFD - user settings (settings.json in appDataDir())
#pragma once
#include <string>
#include <vector>

struct Settings {
    std::string enginePath;     // OpenFOAM install folder (empty = search)
    std::string runsDir;        // where cases are written and run
    int nProcs = 8;
    bool showStart = true;
    bool showDiag = true;      // SYSTEM CHECK window at start
    bool perspective = false;
    std::vector<std::string> recent;
    int colorMap = 1;
    // geometry display colours (palette button): until picked, every display mode keeps its own default
    bool geoSurfaceSet = false, geoLineSet = false;
    float geoSurface[3] = {0.86f, 0.87f, 0.89f};
    float geoLine[4] = {0.16f, 0.17f, 0.19f, 0.55f};
    // theme, colours, sizes, viewport background, toolbox and keys: c4dui::look(), under the names 4D CASE uses, in the same file
    bool oldLook = false;   // the file is from before 0.7.0 (its SETTINGS window had another size)

    void load();
    void save() const;
    std::string path() const;
    void addRecent(const std::string& p);
    std::string effectiveRunsDir() const;  // falls back to a folder without spaces
};
