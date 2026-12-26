// Material library: built-in automotive material balls, user materials (JSON) and downloaded PBR texture sets.
#pragma once
#include "scene/Scene.h"
#include <nlohmann/json.hpp>

namespace cr {

struct MaterialLibrary {
    std::vector<std::shared_ptr<Material>> items;   // built-ins first, then user materials
    std::vector<std::string> categories;
    std::string userDir;                            // %APPDATA%\13STUDIO\4DCASE_RENDERING\materials
    void loadBuiltins();
    void loadUser();
    std::string saveDir() const;                    // userDir, or materials in the work folder with MCP
    bool saveUser(const Material& m, std::string* err = nullptr);
    bool removeUser(const std::string& name);
    std::shared_ptr<Material> find(const std::string& name) const;
    void rebuildCategories();
};

nlohmann::json materialToJson(const Material& m);
Material materialFromJson(const nlohmann::json& j);

// Builds a material from a folder of PBR maps (ambientCG, Poly Haven, Quixel style names).
bool importPbrFolder(const std::string& folder, Material& out, std::string* err);

// Picks a sensible starting material for an imported part from its name and CAD colour.
Material guessMaterial(const MaterialLibrary& lib, const std::string& partName, const glm::vec3& cadColor);

} // namespace cr
