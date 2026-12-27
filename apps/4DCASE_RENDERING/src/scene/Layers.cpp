#include "scene/Layers.h"
#include <algorithm>
#include <cctype>
#include <functional>
#include <stdexcept>

namespace cr {
using nlohmann::json;

const std::vector<std::string>& layerNames() {
    static const std::vector<std::string> n = {"Dust", "Mud", "Scratches", "Swirl marks", "Orange peel", "Stone chips", "Edge wear", "Smudges",
                                               "Streaks", "Water drops", "Wet film", "Paint / rust", "Texture"};
    return n;
}
const std::vector<std::string>& layerAbout() {
    static const std::vector<std::string> n = {
        "A thin veil of dust: settles on top, low down and in crevices, and shows most at a low angle.",
        "Splashes and dried patches with real thickness.",
        "Single scratches through the lacquer.",
        "Fine hairlines from washing and polishing: they light up in circles around every highlight.",
        "The soft waviness of sprayed lacquer: reflections stop being perfect.",
        "Small chips down to the primer or the metal.",
        "Paint worn away at the edges of the part.",
        "Wiped grease and fingermarks: the gloss turns uneven.",
        "Dirt that ran down the surface, or along the body in the air stream (direction 90).",
        "Drops of water that act as small lenses.",
        "A closed film of water: puddles on a floor, wet paint.",
        "A second paint, primer or rust in patches.",
        "A photo texture set (color, roughness, normal) over the material."};
    return n;
}

MaterialLayer makeLayer(LayerKind k) {
    MaterialLayer l; l.kind = k;
    switch (k) {
    case LayerKind::Dust: l.amount = 0.35f; l.color = {0.42f, 0.37f, 0.30f}; l.up = 0.7f; l.low = 0.4f; l.crevice = 0.5f; break;
    case LayerKind::Mud: l.amount = 1.f; l.coverage = 0.4f; l.color = {0.165f, 0.112f, 0.070f}; l.roughness = 0.85f; l.low = 1.f; break;
    case LayerKind::Scratches: l.amount = 0.4f; l.coverage = 0.08f; l.color = {0.45f, 0.45f, 0.45f}; break;
    case LayerKind::Swirl: l.amount = 0.2f; l.coverage = 0.4f; break;
    case LayerKind::OrangePeel: l.amount = 0.4f; break;
    case LayerKind::Chips: l.amount = 1.f; l.coverage = 0.25f; l.color = {0.56f, 0.50f, 0.47f}; l.roughness = 0.6f; l.low = 0.6f; l.breakup = 1.f; break;
    case LayerKind::EdgeWear: l.amount = 1.f; l.coverage = 0.6f; l.color = {0.45f, 0.45f, 0.46f}; l.metallic = 1.f; l.roughness = 0.35f; l.edge = 1.f; break;
    case LayerKind::Smudges: l.amount = 0.4f; l.coverage = 0.5f; break;
    case LayerKind::Streaks: l.amount = 0.4f; l.coverage = 0.45f; l.color = {0.05f, 0.045f, 0.04f}; l.roughness = 0.6f; break;
    case LayerKind::Drops: l.amount = 1.f; l.coverage = 0.6f; l.height = 0.6f; break;
    case LayerKind::Wet: l.amount = 1.f; l.coverage = 0.5f; l.up = 1.f; break;
    case LayerKind::Paint: l.amount = 1.f; l.coverage = 0.4f; l.color = {0.16f, 0.055f, 0.02f}; l.roughness = 0.9f; break;
    case LayerKind::Texture: l.amount = 1.f; l.coverage = 1.f; l.color = {1.f, 1.f, 1.f}; l.roughness = 1.f; l.breakup = 0.f; break;
    }
    return l;
}

static std::string key(std::string s) { std::string r; for (char c : s) if (std::isalnum((unsigned char)c)) r += (char)std::tolower((unsigned char)c); return r; }

json layersToJson(const std::vector<MaterialLayer>& v) {
    json a = json::array();
    for (auto& l : v)
        a.push_back({{"kind", layerNames()[(int)l.kind]}, {"enabled", l.enabled}, {"group", l.group}, {"amount", l.amount}, {"coverage", l.coverage},
                     {"scale", l.scale}, {"height", l.height}, {"color", {l.color.x, l.color.y, l.color.z}}, {"roughness", l.roughness}, {"metallic", l.metallic},
                     {"up", l.up}, {"low", l.low}, {"crevice", l.crevice}, {"edge", l.edge}, {"low_height", l.lowHeight}, {"breakup", l.breakup},
                     {"direction", l.direction}, {"seed", l.seed}, {"tex_color", l.texBase}, {"tex_roughness", l.texRough}, {"tex_normal", l.texNormal},
                     {"tex_scale", l.texScale}});
    return a;
}

void applyLayerJson(MaterialLayer& l, const json& j) {
    auto f = [&](const char* k, float& v) { if (j.contains(k) && j[k].is_number()) v = j[k].get<float>(); };
    if (j.contains("enabled")) l.enabled = j["enabled"].get<bool>();
    if (j.contains("group")) l.group = j["group"].get<std::string>();
    f("amount", l.amount); f("coverage", l.coverage); f("scale", l.scale); f("height", l.height); f("roughness", l.roughness); f("metallic", l.metallic);
    f("up", l.up); f("low", l.low); f("crevice", l.crevice); f("edge", l.edge); f("low_height", l.lowHeight); f("breakup", l.breakup);
    f("direction", l.direction); f("tex_scale", l.texScale);
    if (j.contains("seed")) l.seed = j["seed"].get<int>();
    if (j.contains("color") && j["color"].is_array() && j["color"].size() >= 3) l.color = {j["color"].at(0).get<float>(), j["color"].at(1).get<float>(), j["color"].at(2).get<float>()};
    if (j.contains("tex_color")) l.texBase = j["tex_color"].get<std::string>();
    if (j.contains("tex_roughness")) l.texRough = j["tex_roughness"].get<std::string>();
    if (j.contains("tex_normal")) l.texNormal = j["tex_normal"].get<std::string>();
    l.scale = std::clamp(l.scale, 0.05f, 50.f);
}

std::vector<MaterialLayer> layersFromJson(const json& j) {
    std::vector<MaterialLayer> v;
    if (!j.is_array()) return v;
    for (auto& e : j) {
        std::string k = key(e.value("kind", std::string("dust")));
        int id = -1;
        for (size_t i = 0; i < layerNames().size(); ++i) if (key(layerNames()[i]) == k || (k.size() > 2 && key(layerNames()[i]).find(k) != std::string::npos)) { id = (int)i; break; }
        if (id < 0) throw std::runtime_error("unknown layer kind '" + e.value("kind", std::string()) + "'");
        MaterialLayer l = makeLayer((LayerKind)id);
        applyLayerJson(l, e);
        v.push_back(l);
    }
    return v;
}

const std::vector<std::string>& conditionNames() {
    static const std::vector<std::string> n = {"Perfect", "Showroom", "Road dust", "24 h race", "Rally mud", "Rain", "Barn find", "Preserved racer"};
    return n;
}
const std::vector<std::string>& conditionAbout() {
    static const std::vector<std::string> n = {
        "No layers: computer-perfect surfaces.", "Sprayed lacquer, the faintest hairlines and a trace of dust: how a clean car really looks.",
        "A week on dry roads.", "Paint still shines: a dull film and rubber specks low down, groups of small stone chips.", "Dried dust low down and small thrown mud drops behind the wheels.",
        "Drops, wet paint and puddles.", "Years of dust, worn edges and rust.",
        "A historic race car in a collection: polished paint, one loose group of small flecks, dull and chipped only along the sill."};
    return n;
}

void applyCondition(Scene& s, int id, float k, bool floorToo) {
    using K = LayerKind;
    k = std::clamp(k, 0.f, 2.f);
    auto drop = [](std::vector<MaterialLayer>& v) { v.erase(std::remove_if(v.begin(), v.end(), [](const MaterialLayer& l) { return l.group == "condition"; }), v.end()); };
    auto put = [&](std::vector<MaterialLayer>& v, K kind, std::function<void(MaterialLayer&)> f) {
        MaterialLayer l = makeLayer(kind); f(l); l.group = "condition"; l.seed = (int)v.size() * 7 + 1;
        l.amount = std::clamp(l.amount, 0.f, 1.f); l.coverage = std::clamp(l.coverage, 0.f, 1.f); v.push_back(l);
    };
    const float H = std::max(0.3f, (s.model.bmax.y - s.model.bmin.y));
    for (auto& mp : s.materials) {
        Material& m = *mp;
        drop(m.layers); m.previewDirty = true;
        if (id <= 0 || m.kind == MatKind::Emissive) continue;
        const bool glass = m.transmission > 0.3f, rubber = m.kind == MatKind::Rubber, lacquer = m.clearcoat > 0.3f && !glass, gloss = lacquer || m.roughness < 0.35f || glass;
        auto& v = m.layers;
        if (lacquer) put(v, K::OrangePeel, [&](auto& l) { l.amount = 0.35f; });
        if (gloss && !glass) put(v, K::Swirl, [&](auto& l) { l.amount = (id == 1 || id == 7 ? 0.10f : id == 6 ? 0.35f : 0.18f) * k; l.coverage = 0.4f; });
        switch (id) {
        case 1:
            if (gloss) put(v, K::Smudges, [&](auto& l) { l.amount = 0.12f * k; l.coverage = 0.35f; });
            put(v, K::Dust, [&](auto& l) { l.amount = 0.045f * k; l.color = glm::vec3(0.5f, 0.49f, 0.47f); l.up = 0.8f; l.low = 0.3f; });
            break;
        case 2:
            if (gloss) put(v, K::Smudges, [&](auto& l) { l.amount = 0.4f * k; });
            put(v, K::Streaks, [&](auto& l) { l.amount = 0.22f * k; l.color = {0.30f, 0.26f, 0.21f}; l.low = 0.6f; l.lowHeight = 0.8f * H; });
            put(v, K::Dust, [&](auto& l) { l.amount = 0.42f * k; l.up = 0.5f; l.low = 0.9f; l.crevice = 0.6f; l.lowHeight = 0.7f * H; });
            break;
        case 3:
        case 7: {
            // what photographs of raced cars show: most of the paint is clean and glossy. Flecks of 1 to 3 mm sit in loose groups,
            // a soft dull film fades in towards the sill, and only the sill itself has a few flat bare patches.
            const bool race = id == 3;
            if (glass) {
                put(v, K::Chips, [&](auto& l) { l.amount = 0.55f; l.coverage = 0.16f * k; l.scale = 0.8f; l.color = {0.5f, 0.5f, 0.5f}; l.low = 0.f; l.breakup = 0.6f; });
                put(v, K::Dust, [&](auto& l) { l.amount = 0.05f * k; l.up = 0.3f; l.low = 0.6f; });
                break;
            }
            if (!rubber) {
                put(v, K::Paint, [&](auto& l) { l.amount = 0.75f; l.coverage = 0.34f * k; l.scale = 0.5f; l.color = {0.27f, 0.23f, 0.22f}; l.roughness = 0.6f; l.height = 0.15f; l.low = 1.f; l.lowHeight = 0.26f * H; l.breakup = 1.f; });
                put(v, K::Chips, [&](auto& l) { l.amount = 0.75f; l.coverage = (race ? 0.42f : 0.34f) * k; l.low = 0.8f; l.lowHeight = 0.95f * H; });
                put(v, K::Scratches, [&](auto& l) { l.amount = 0.35f * k; l.coverage = 0.035f * k; l.low = 0.6f; });
            }
            if (gloss) put(v, K::Smudges, [&](auto& l) { l.amount = (race ? 0.35f : 0.15f) * k; l.coverage = 0.4f; l.low = 0.6f; l.lowHeight = 0.8f * H; });
            put(v, K::Dust, [&](auto& l) { l.amount = (race ? 0.50f : 0.42f) * k; l.color = {0.055f, 0.042f, 0.042f}; l.up = 0.f; l.low = 1.f; l.crevice = 0.3f; l.lowHeight = (race ? 0.70f : 0.52f) * H; l.breakup = 0.25f; });
            if (race) put(v, K::Mud, [&](auto& l) { l.amount = 0.8f; l.coverage = 0.15f * k; l.scale = 0.24f; l.height = 0.2f; l.color = {0.018f, 0.017f, 0.016f}; l.roughness = 0.9f; l.lowHeight = 0.6f * H; });
            break;
        }
        case 4:
            if (!glass && !rubber) put(v, K::Chips, [&](auto& l) { l.amount = 0.75f; l.coverage = 0.3f * k; });
            put(v, K::Dust, [&](auto& l) { l.amount = 0.42f * k; l.color = {0.27f, 0.195f, 0.125f}; l.up = 0.15f; l.low = 1.f; l.lowHeight = 0.85f * H; });
            put(v, K::Mud, [&](auto& l) { l.coverage = 0.40f * k; l.scale = 0.40f; l.height = 0.3f; l.lowHeight = 0.60f * H; });
            break;
        case 5:
            put(v, K::Drops, [&](auto& l) { l.coverage = 0.95f * k; l.height = 0.75f; });
            put(v, K::Drops, [&](auto& l) { l.coverage = 0.6f * k; l.scale = 1.7f; l.height = 0.8f; l.breakup = 0.8f; });
            break;
        case 6:
            if (!glass && !rubber) {
                put(v, K::Scratches, [&](auto& l) { l.amount = 0.45f * k; l.coverage = 0.08f * k; });
                put(v, K::EdgeWear, [&](auto& l) { l.color = {0.13f, 0.05f, 0.02f}; l.metallic = 0.f; l.roughness = 0.9f; l.coverage = 0.35f * k; });
                put(v, K::Paint, [&](auto& l) { l.coverage = 0.14f * k; l.low = 0.8f; l.lowHeight = 0.6f * H; });
            }
            put(v, K::Streaks, [&](auto& l) { l.amount = 0.45f * k; l.color = {0.16f, 0.13f, 0.10f}; });
            put(v, K::Dust, [&](auto& l) { l.amount = 0.80f * k; l.up = 0.9f; l.low = 0.4f; l.crevice = 0.8f; });
            break;
        }
    }
    if (floorToo) {
        auto& v = s.floor.layers;
        drop(v);
        if (id == 1) put(v, K::Dust, [&](auto& l) { l.amount = 0.05f * k; l.up = l.low = l.crevice = 0.f; });
        if (id == 2) put(v, K::Dust, [&](auto& l) { l.amount = 0.22f * k; l.up = l.low = l.crevice = 0.f; });
        if (id == 3 || id == 7) {      // seen only in the reflections: a wiped, streaky gloss, a rare long scuff, small dark specks
            put(v, K::Smudges, [&](auto& l) { l.amount = 0.60f * k; l.coverage = 0.75f; l.scale = 2.2f; });
            put(v, K::Scratches, [&](auto& l) { l.amount = 0.45f * k; l.coverage = 0.05f * k; l.scale = 5.f; l.low = 0.f; });
            put(v, K::Chips, [&](auto& l) { l.amount = 0.8f; l.coverage = 0.035f * k; l.scale = 1.4f; l.low = 0.f; l.breakup = 0.4f; l.color = {0.02f, 0.019f, 0.018f}; });
        }
        if (id == 4) { put(v, K::Dust, [&](auto& l) { l.amount = 0.45f * k; l.color = {0.27f, 0.195f, 0.125f}; l.up = l.low = l.crevice = 0.f; }); put(v, K::Mud, [&](auto& l) { l.coverage = 0.13f * k; l.low = 0.f; l.scale = 0.9f; l.height = 0.25f; }); }
        if (id == 5) put(v, K::Wet, [&](auto& l) { l.coverage = 0.60f * k; l.up = 0.f; });
        if (id == 6) put(v, K::Dust, [&](auto& l) { l.amount = 0.6f * k; l.up = l.low = l.crevice = 0.f; });
    }
    s.touchMat();
}

const std::vector<std::string>& lookNames() {
    static const std::vector<std::string> n = {"Clean", "Photo", "Film", "Night race"};
    return n;
}
void applyLook(RenderSettings& r, int id) {
    r.glow = r.vignette = r.grain = r.fringe = r.whiteBalance = 0.f; r.contrast = 1.f; r.saturation = 1.f;
    if (id == 1) { r.glow = 0.22f; r.vignette = 0.30f; r.grain = 0.22f; r.fringe = 0.20f; r.contrast = 1.04f; }
    if (id == 2) { r.glow = 0.32f; r.vignette = 0.45f; r.grain = 0.55f; r.fringe = 0.35f; r.whiteBalance = 0.12f; r.contrast = 1.08f; r.saturation = 0.90f; }
    if (id == 3) { r.glow = 0.60f; r.vignette = 0.55f; r.grain = 0.50f; r.fringe = 0.45f; r.whiteBalance = -0.08f; r.contrast = 1.06f; }
}
} // namespace cr
