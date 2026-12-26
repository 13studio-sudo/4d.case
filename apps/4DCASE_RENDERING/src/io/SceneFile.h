// .4dcr scene files: JSON (studio, materials, camera, part assignments) + a .4dcrm binary mesh beside it.
#pragma once
#include "scene/Scene.h"
#include <string>

namespace cr {
bool saveScene(const std::string& path, const Scene& s, std::string& err);
bool loadScene(const std::string& path, Scene& s, std::string& err);
// .4dcrstudio: lights, walls, floor, environment and image settings without the vehicle. Loading fits the studio
// to the current vehicle (moved to it and scaled by the length ratio).
bool saveStudio(const std::string& path, const Scene& s, std::string& err);
bool loadStudio(const std::string& path, Scene& s, std::string& err);
}
