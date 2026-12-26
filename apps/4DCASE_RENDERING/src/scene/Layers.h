// Material layers: what time and use put on a surface. Any number can be stacked on a material or the floor,
// from the surface outwards (first layer lies directly on the material).
#pragma once
#include "scene/Scene.h"
#include <nlohmann/json.hpp>

namespace cr {
const std::vector<std::string>& layerNames();          // index = LayerKind
const std::vector<std::string>& layerAbout();
MaterialLayer makeLayer(LayerKind k);                  // sensible starting values
nlohmann::json layersToJson(const std::vector<MaterialLayer>& l);
std::vector<MaterialLayer> layersFromJson(const nlohmann::json& j);
void applyLayerJson(MaterialLayer& l, const nlohmann::json& j);   // only the keys that are there

// Whole-vehicle conditions: a matching stack of layers on every material (and the floor). Replaces the last condition,
// layers added by hand stay.
const std::vector<std::string>& conditionNames();
const std::vector<std::string>& conditionAbout();
void applyCondition(Scene& s, int id, float strength, bool floorToo);

// Camera looks: glow, grain, vignette and lens fringes in one go
const std::vector<std::string>& lookNames();
void applyLook(RenderSettings& r, int id);
}
