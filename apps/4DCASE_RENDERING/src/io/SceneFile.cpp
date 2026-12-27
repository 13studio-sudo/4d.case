#include "scene/Layers.h"
#include "ui/C4dFolder.h"
#include "io/SceneFile.h"
#include "io/Importer.h"
#include "scene/Materials.h"
#include <nlohmann/json.hpp>
#include <filesystem>
#include "util/Utf8.h"
#include <fstream>

namespace fs = std::filesystem;
using nlohmann::json;
namespace cr {

static json v3(const glm::vec3& v) { return {v.x, v.y, v.z}; }
static glm::vec3 gv3(const json& j, const char* k, glm::vec3 d) {
    if (!j.contains(k) || !j[k].is_array() || j[k].size() < 3) return d;
    return {j[k][0].get<float>(), j[k][1].get<float>(), j[k][2].get<float>()};
}
static json m4(const glm::mat4& m) { json a = json::array(); for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r) a.push_back(m[c][r]); return a; }
static glm::mat4 gm4(const json& j, const char* k) {
    glm::mat4 m(1.f);
    if (!j.contains(k) || !j[k].is_array() || j[k].size() != 16) return m;
    for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r) m[c][r] = j[k][c * 4 + r].get<float>();
    return m;
}
static json camToJson(const Camera& c) {
    return {{"target", v3(c.target)}, {"yaw", c.yaw}, {"pitch", c.pitch}, {"dist", c.dist}, {"focal", c.focalLength},
            {"fstop", c.fStop}, {"focus", c.focusDist}, {"dof", c.dof}};
}
static Camera camFromJson(const json& j) {
    Camera c;
    c.target = gv3(j, "target", c.target); c.yaw = j.value("yaw", c.yaw); c.pitch = j.value("pitch", c.pitch);
    c.dist = j.value("dist", c.dist); c.focalLength = j.value("focal", c.focalLength); c.fStop = j.value("fstop", c.fStop);
    c.focusDist = j.value("focus", c.focusDist); c.dof = j.value("dof", c.dof);
    return c;
}


// ------------------------------------------------------------------ the studio part (shared by scenes and .4dcrstudio files)
static void studioToJson(const Scene& s, json& j) {
    json lights = json::array();
    for (auto& l : s.lights)
        lights.push_back({{"name", l.name}, {"type", (int)l.type}, {"enabled", l.enabled}, {"azimuth", l.azimuth},
                          {"elevation", l.elevation}, {"distance", l.distance}, {"roll", l.roll}, {"target", v3(l.target)},
                          {"aimed", l.aimed}, {"xform", m4(l.xform)}, {"width", l.width}, {"height", l.height},
                          {"intensity", l.intensity}, {"temperature", l.temperature}, {"color", v3(l.color)},
                          {"edge", l.edgeSoftness}, {"edgeLevel", l.edgeLevel}, {"visible", l.visibleToCamera}, {"twoSided", l.twoSided}, {"spread", l.spread}, {"openBack", l.openBack},
                          {"group", l.group}, {"roughness", l.roughness}});
    j["lights"] = lights;
    j["floor"] = {{"enabled", s.floor.enabled}, {"color", v3(s.floor.color)}, {"roughness", s.floor.roughness},
                  {"reflectivity", s.floor.reflectivity}, {"fade", s.floor.fadeRadius}, {"y", s.floor.y},
                  {"pattern", s.floor.pattern}, {"patternColor", v3(s.floor.patternColor)}, {"patternScale", s.floor.patternScale},
                  {"platform", {s.floor.platform.x, s.floor.platform.y}}, {"rotation", s.floor.rotation}};
    if (!s.floor.layers.empty()) j["floor"]["layers"] = layersToJson(s.floor.layers);
    j["studio"] = s.studioName;
    if (s.set.mesh) j["scenery"] = {{"name", s.set.name}, {"params", {s.set.params.x, s.set.params.y, s.set.params.z, s.set.params.w}}, {"xform", m4(s.set.xform)}};
    j["env"] = {{"top", v3(s.env.topColor)}, {"horizon", v3(s.env.horizonColor)}, {"bottom", v3(s.env.bottomColor)},
                {"intensity", s.env.intensity}, {"hdri", s.env.hdriPath}, {"hdriRotation", s.env.hdriRotation},
                {"hdriIntensity", s.env.hdriIntensity}, {"hdriVisible", s.env.hdriVisible}, {"lightScale", s.env.lightScale},
                {"warmth", s.env.warmth}, {"bgMode", s.env.bgMode}, {"bgColor", v3(s.env.bgColor)},
                {"haze", s.env.haze}, {"hazeVariation", s.env.hazeVariation}, {"motes", s.env.motes}, {"moteSize", s.env.moteSize}};
    auto& r = s.settings;
    j["render"] = {{"bounces", r.maxBounces}, {"clamp", r.clampIndirect}, {"exposure", r.exposure}, {"tonemap", r.tonemap},
                   {"contrast", r.contrast}, {"saturation", r.saturation}, {"glow", r.glow}, {"vignette", r.vignette}, {"grain", r.grain},
                   {"fringe", r.fringe}, {"whiteBalance", r.whiteBalance}, {"denoise", r.denoise}, {"maxSamples", r.viewportMaxSamples}};
}

static void studioFromJson(const json& j, const fs::path& dir, Scene& n) {
    n.studioName = j.value("studio", std::string("Dark Studio"));
    n.lights.clear();
    for (auto& l : j.value("lights", json::array())) {
        StudioLight L;
        L.name = l.value("name", L.name); L.type = (LightType)l.value("type", 0); L.enabled = l.value("enabled", true);
        L.azimuth = l.value("azimuth", L.azimuth); L.elevation = l.value("elevation", L.elevation);
        L.distance = l.value("distance", L.distance); L.roll = l.value("roll", L.roll); L.target = gv3(l, "target", L.target);
        L.aimed = l.value("aimed", true); L.xform = gm4(l, "xform"); L.width = l.value("width", L.width);
        L.height = l.value("height", L.height); L.intensity = l.value("intensity", L.intensity);
        L.temperature = l.value("temperature", L.temperature); L.color = gv3(l, "color", L.color);
        L.edgeSoftness = l.value("edge", L.edgeSoftness); L.edgeLevel = l.value("edgeLevel", 0.35f); L.visibleToCamera = l.value("visible", true);
        L.twoSided = l.value("twoSided", false); L.spread = l.value("spread", 180.f); L.openBack = l.value("openBack", false);
        L.group = l.value("group", std::string()); L.roughness = l.value("roughness", 0.9f);
        L.updateXform();
        n.lights.push_back(L);
    }
    if (j.contains("floor")) {
        auto& fl = j["floor"];
        n.floor.enabled = fl.value("enabled", true); n.floor.color = gv3(fl, "color", n.floor.color);
        n.floor.roughness = fl.value("roughness", n.floor.roughness); n.floor.reflectivity = fl.value("reflectivity", n.floor.reflectivity);
        n.floor.fadeRadius = fl.value("fade", n.floor.fadeRadius); n.floor.y = fl.value("y", 0.f);
        n.floor.pattern = fl.value("pattern", 0); n.floor.patternColor = gv3(fl, "patternColor", n.floor.patternColor);
        n.floor.patternScale = fl.value("patternScale", 1.f);
        n.floor.layers.clear(); if (fl.contains("layers")) n.floor.layers = layersFromJson(fl["layers"]);
        n.floor.platform = glm::vec2(0); n.floor.rotation = fl.value("rotation", 0.f);
        if (fl.contains("platform") && fl["platform"].is_array() && fl["platform"].size() == 2)
            n.floor.platform = {fl["platform"].at(0).get<float>(), fl["platform"].at(1).get<float>()};
    }
    if (j.contains("env")) {
        auto& e = j["env"];
        n.env.topColor = gv3(e, "top", n.env.topColor); n.env.horizonColor = gv3(e, "horizon", n.env.horizonColor);
        n.env.bottomColor = gv3(e, "bottom", n.env.bottomColor); n.env.intensity = e.value("intensity", 1.f);
        n.env.hdriPath = e.value("hdri", std::string()); n.env.hdriRotation = e.value("hdriRotation", 0.f);
        n.env.hdriIntensity = e.value("hdriIntensity", 1.f); n.env.hdriVisible = e.value("hdriVisible", false);
        n.env.lightScale = e.value("lightScale", 1.f); n.env.warmth = e.value("warmth", 0.f);
        n.env.bgMode = e.value("bgMode", 0); n.env.bgColor = gv3(e, "bgColor", n.env.bgColor);
        n.env.haze = e.value("haze", 0.f); n.env.hazeVariation = e.value("hazeVariation", 0.4f); n.env.motes = e.value("motes", 0.f); n.env.moteSize = e.value("moteSize", 0.5f);
        if (!n.env.hdriPath.empty() && fs::path(cr::u8path(n.env.hdriPath)).is_relative())
            n.env.hdriPath = u8str(dir / cr::u8path(n.env.hdriPath));
    }
    glm::vec4 sp(0.f);
    json sc = j.value("scenery", json::object());
    if (sc.contains("params") && sc["params"].is_array() && sc["params"].size() == 4) for (int i = 0; i < 4; ++i) sp[i] = sc["params"].at(i).get<float>();
    setStudioScenery(n, sc.value("name", std::string()), sp, sc.contains("xform") ? gm4(sc, "xform") : glm::mat4(1.f));
    if (j.contains("render")) {
        auto& r = j["render"];
        n.settings.maxBounces = r.value("bounces", 12); n.settings.clampIndirect = r.value("clamp", 20.f);
        n.settings.exposure = r.value("exposure", 0.f); n.settings.tonemap = r.value("tonemap", 1);
        n.settings.contrast = r.value("contrast", 1.f); n.settings.saturation = r.value("saturation", 1.f);
        n.settings.glow = r.value("glow", 0.f); n.settings.vignette = r.value("vignette", 0.f); n.settings.grain = r.value("grain", 0.f);
        n.settings.fringe = r.value("fringe", 0.f); n.settings.whiteBalance = r.value("whiteBalance", 0.f);
        n.settings.denoise = r.value("denoise", true); n.settings.viewportMaxSamples = r.value("maxSamples", 1024);
    }
}

static void vehicleFrame(const Scene& s, glm::vec3& c, float& L) {
    glm::vec3 lo = glm::vec3(s.model.xform * glm::vec4(s.model.bmin, 1)), hi = glm::vec3(s.model.xform * glm::vec4(s.model.bmax, 1));
    glm::vec3 mn = glm::min(lo, hi), mx = glm::max(lo, hi);
    c = (mn + mx) * 0.5f;
    L = std::max(std::max(mx.x - mn.x, mx.z - mn.z), 0.1f);
}

bool saveStudio(const std::string& path, const Scene& s, std::string& err) {
    if (!c4dfolder::mayWrite(path)) { err = c4dfolder::refusal(path); return false; }
    try {
        json j;
        j["format"] = "4dcase-rendering-studio/1";
        j["name"] = u8str(cr::u8path(path).stem());
        studioToJson(s, j);
        glm::vec3 c; float L;
        vehicleFrame(s, c, L);
        j["vehicleCentre"] = v3(c);
        j["vehicleLength"] = L;
        std::error_code ec;
        fs::create_directories(cr::u8path(path).parent_path(), ec);
        std::ofstream f(cr::u8path(path));
        f << j.dump(1);
        if (!f) { err = "Could not write " + path; return false; }
        return true;
    } catch (std::exception& e) { err = e.what(); return false; }
}

bool loadStudio(const std::string& path, Scene& s, std::string& err) {
    try {
        std::ifstream f(cr::u8path(path));
        if (!f) { err = "Cannot open " + path; return false; }
        json j; f >> j;
        if (!j.contains("lights")) { err = "Not a studio file: " + path; return false; }
        Scene tmp;
        tmp.model = Model{};
        studioFromJson(j, cr::u8path(path).parent_path(), tmp);
        // fit the studio to this vehicle: move it to the vehicle and scale it by the length ratio
        glm::vec3 c; float L;
        vehicleFrame(s, c, L);
        glm::vec3 c0 = gv3(j, "vehicleCentre", c);
        float L0 = j.value("vehicleLength", L);
        float k = L0 > 0 ? L / L0 : 1.f;
        auto mapP = [&](glm::vec3 p) { return c + (p - c0) * k; };
        for (auto& l : tmp.lights) {
            l.width *= k; l.height *= k;
            if (l.aimed) { l.target = mapP(l.target); l.distance *= k; l.updateXform(); }
            else {
                glm::vec3 p = glm::vec3(l.xform[3]);
                l.xform[3] = glm::vec4(mapP(p), 1);
                l.target = mapP(l.target);
            }
        }
        tmp.floor.fadeRadius = tmp.floor.fadeRadius >= 999.f ? tmp.floor.fadeRadius : tmp.floor.fadeRadius * k;
        tmp.floor.platform *= k;
        if (s.set.mesh || tmp.set.mesh) {     // the scenery stands on the floor, so it scales about the point under the vehicle
            glm::vec3 a(c.x, 0, c.z), b(c0.x, 0, c0.z);
            s.set = tmp.set;
            s.set.xform = glm::translate(glm::mat4(1.f), a) * glm::scale(glm::mat4(1.f), glm::vec3(k)) * glm::translate(glm::mat4(1.f), -b) * tmp.set.xform;
            s.touchGeom();
        }
        s.lights = tmp.lights; s.floor = tmp.floor; s.env = tmp.env; s.studioName = j.value("name", tmp.studioName);
        s.settings.exposure = tmp.settings.exposure; s.settings.tonemap = tmp.settings.tonemap;
        s.settings.contrast = tmp.settings.contrast; s.settings.saturation = tmp.settings.saturation;
        s.touchLights(); s.touchEnv(); s.touchMat();
        return true;
    } catch (std::exception& e) { err = std::string("Studio file error: ") + e.what(); return false; }
}

bool saveScene(const std::string& path, const Scene& s, std::string& err) {
    if (!c4dfolder::mayWrite(path)) { err = c4dfolder::refusal(path); return false; }
    try {
        fs::path p = cr::u8path(path);
        fs::path meshPath = p; meshPath.replace_extension(".4dcrm");
        if (!saveMeshCache(u8str(meshPath), s.model)) { err = "Could not write " + u8str(meshPath); return false; }
        json j;
        j["format"] = "4dcase-rendering-scene/1";
        j["name"] = s.name;
        j["mesh"] = u8str(meshPath.filename());
        j["source"] = s.model.sourcePath;
        j["modelXform"] = m4(s.model.xform);
        json parts = json::array();
        for (auto& pt : s.model.parts)
            parts.push_back({{"name", pt.name}, {"material", pt.material}, {"visible", pt.visible}, {"xform", m4(pt.xform)}});
        j["parts"] = parts;
        json mats = json::array();
        for (auto& m : s.materials) mats.push_back(materialToJson(*m));
        j["materials"] = mats;
        studioToJson(s, j);
        j["camera"] = camToJson(s.camera);
        json decals = json::array();
        for (auto& d : s.decals)
            decals.push_back({{"name", d.name}, {"image", d.image}, {"part", d.part}, {"pos", v3(d.pos)}, {"normal", v3(d.normal)},
                              {"up", v3(d.up)}, {"width", d.width}, {"height", d.height}, {"rotation", d.rotation}, {"depth", d.depth},
                              {"opacity", d.opacity}, {"roughness", d.roughness}, {"metallic", d.metallic}, {"tint", v3(d.tint)},
                              {"flipX", d.flipX}, {"flipY", d.flipY}, {"visible", d.visible}, {"keepAspect", d.keepAspect}, {"aspect", d.aspect}});
        for (size_t i = 0; i < decals.size(); ++i) if (s.decals[i].anchored) decals[i]["base"] = m4(s.decals[i].base);
        j["decals"] = decals;
        json views = json::array();
        for (auto& v : s.views) views.push_back({{"name", v.name}, {"camera", camToJson(v.cam)}});
        j["views"] = views;
        std::ofstream f(p);
        f << j.dump(1);
        if (!f) { err = "Could not write " + path; return false; }
        return true;
    } catch (std::exception& e) { err = e.what(); return false; }
}

bool loadScene(const std::string& path, Scene& s, std::string& err) {
    try {
        fs::path p = cr::u8path(path);
        std::ifstream f(p);
        if (!f) { err = "Cannot open " + path; return false; }
        json j; f >> j;
        Scene n;
        n.filePath = path;
        n.name = j.value("name", u8str(p.stem()));
        fs::path meshPath = p.parent_path() / cr::u8path(j.value("mesh", std::string()));
        if (!loadMeshCache(u8str(meshPath), n.model)) { err = "Cannot read the mesh " + u8str(meshPath); return false; }
        n.model.sourcePath = j.value("source", n.model.sourcePath);
        n.model.xform = gm4(j, "modelXform");
        for (auto& m : j.value("materials", json::array())) n.materials.push_back(std::make_shared<Material>(materialFromJson(m)));
        if (n.materials.empty()) n.materials.push_back(std::make_shared<Material>());
        auto parts = j.value("parts", json::array());
        for (size_t i = 0; i < parts.size() && i < n.model.parts.size(); ++i) {
            auto& pt = n.model.parts[i];
            pt.material = std::clamp(parts[i].value("material", 0), 0, (int)n.materials.size() - 1);
            pt.visible = parts[i].value("visible", true);
            pt.xform = gm4(parts[i], "xform");
        }
        n.model.computeBounds();
        studioFromJson(j, p.parent_path(), n);
        if (j.contains("camera")) n.camera = camFromJson(j["camera"]);
        for (auto& e : j.value("decals", json::array())) {
            Decal d;
            d.name = e.value("name", d.name); d.image = e.value("image", std::string()); d.part = e.value("part", -1);
            d.pos = gv3(e, "pos", d.pos); d.normal = gv3(e, "normal", d.normal); d.up = gv3(e, "up", d.up);
            d.width = e.value("width", d.width); d.height = e.value("height", d.height); d.rotation = e.value("rotation", 0.f);
            d.depth = e.value("depth", d.depth); d.opacity = e.value("opacity", 1.f); d.roughness = e.value("roughness", d.roughness);
            d.metallic = e.value("metallic", 0.f); d.tint = gv3(e, "tint", d.tint); d.flipX = e.value("flipX", false);
            d.flipY = e.value("flipY", false); d.visible = e.value("visible", true); d.keepAspect = e.value("keepAspect", true);
            d.aspect = e.value("aspect", d.aspect);
            if (!d.image.empty() && fs::path(cr::u8path(d.image)).is_relative()) d.image = u8str(p.parent_path() / cr::u8path(d.image));
            if (e.contains("base")) { d.base = gm4(e, "base"); d.anchored = true; }
            n.decals.push_back(d);
        }
        n.anchorDecals();                    // older files: the position was stored as the part stands
        for (auto& v : j.value("views", json::array())) n.views.push_back({v.value("name", std::string("View")), camFromJson(v["camera"])});
        s = std::move(n);
        s.touchGeom(); s.touchMat(); s.touchLights(); s.touchEnv(); s.touchCam(); s.touchXform(); s.touchDecals();
        return true;
    } catch (std::exception& e) { err = std::string("Scene file error: ") + e.what(); return false; }
}

} // namespace cr
