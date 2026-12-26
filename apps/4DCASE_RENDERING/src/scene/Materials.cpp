#include "scene/Materials.h"
#include "ui/C4dFolder.h"
#include "scene/Layers.h"
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <cctype>

namespace fs = std::filesystem;
namespace cr {

static glm::vec3 srgb(float r, float g, float b) { return glm::pow(glm::vec3(r, g, b), glm::vec3(2.2f)); }
static glm::vec3 hex(unsigned v) { return srgb(((v >> 16) & 255) / 255.f, ((v >> 8) & 255) / 255.f, (v & 255) / 255.f); }

static std::shared_ptr<Material> mk(const char* cat, const char* name, MatKind kind) {
    auto m = std::make_shared<Material>();
    m->category = cat; m->name = name; m->kind = kind; m->builtin = true;
    return m;
}

void MaterialLibrary::loadBuiltins() {
    items.clear();
    auto add = [&](std::shared_ptr<Material> m) { items.push_back(m); return m; };

    // ---- Paint: solid gloss, metallic, pearl, candy, matte
    auto solid = [&](const char* n, unsigned c) {
        auto m = add(mk("Paint", n, MatKind::CarPaint));
        m->baseColor = hex(c); m->roughness = 0.25f; m->clearcoat = 1.f; m->clearcoatRoughness = 0.015f;
    };
    solid("Paint Gloss Black", 0x050505); solid("Paint Gloss White", 0xE8E8E6); solid("Paint Rosso Red", 0x9E0A0A);
    solid("Paint Racing Yellow", 0xE8B400); solid("Paint Nardo Grey", 0x6E7072);
    auto metallic = [&](const char* n, unsigned c, unsigned flake, float amt) {
        auto m = add(mk("Paint", n, MatKind::CarPaint));
        m->baseColor = hex(c); m->roughness = 0.35f; m->clearcoat = 1.f; m->clearcoatRoughness = 0.01f;
        m->flakeAmount = amt; m->flakeColor = hex(flake); m->flakeRoughness = 0.3f; m->flakeScale = 4000.f;
    };
    metallic("Paint Metallic Silver", 0x8A8D90, 0xE0E2E6, 0.75f);
    metallic("Paint Metallic Gunmetal", 0x2A2C30, 0x8C9098, 0.6f);
    metallic("Paint Metallic Blue", 0x0B2A6B, 0x5A80D0, 0.55f);
    metallic("Paint Metallic Black", 0x060607, 0x4A4C50, 0.45f);
    metallic("Paint Pearl White", 0xE6E4DE, 0xF0E6FF, 0.35f);
    metallic("Paint Candy Red", 0x5A0006, 0xFF3030, 0.65f);
    metallic("Paint British Green", 0x0E2A1A, 0x3C7A50, 0.5f);
    {   // nearly black in the shade, pale green around the lights: tilted flakes and two sizes of flecks under a sharp clear coat
        auto m = add(mk("Paint", "Paint Moss Green Metallic", MatKind::FlakePaint));
        m->baseColor = hex(0x1D2725); m->patternColor = hex(0x1B3F37); m->pattern = 1.f; m->roughness = 0.3f; m->specular = 0.f;
        m->clearcoat = 1.f; m->clearcoatRoughness = 0.01f;
        m->flakeAmount = 1.f; m->flakeColor = hex(0xD2DAD4); m->flakeRoughness = 0.3f; m->flakeScale = 20000.f; m->flakeSpread = 0.1f;
    }
    {
        auto m = add(mk("Paint", "Paint Satin Black (Matte)", MatKind::CarPaint));
        m->baseColor = hex(0x0A0A0A); m->roughness = 0.5f; m->clearcoat = 0.6f; m->clearcoatRoughness = 0.38f;
    }
    {
        auto m = add(mk("Paint", "Paint Matte Grey Metallic", MatKind::CarPaint));
        m->baseColor = hex(0x4A4C4F); m->roughness = 0.5f; m->clearcoat = 0.5f; m->clearcoatRoughness = 0.4f;
        m->flakeAmount = 0.4f; m->flakeColor = hex(0x9A9DA2); m->flakeRoughness = 0.45f;
    }

    // ---- Metal
    auto metal = [&](const char* n, unsigned c, float rough) {
        auto m = add(mk("Metal", n, MatKind::Metal));
        m->baseColor = hex(c); m->metallic = 1.f; m->roughness = rough;
        return m;
    };
    {   // the default for every metal part of an imported vehicle: deep black with a lacquered gloss
        auto m = metal("Black Metal", 0x3A3A3E, 0.18f); m->clearcoat = 1.f; m->clearcoatRoughness = 0.02f;
    }
    metal("Black Chrome", 0x4A4B50, 0.04f);
    metal("Chrome", 0xF2F3F5, 0.02f);
    metal("Polished Aluminium", 0xD9DBDE, 0.07f);
    metal("Brushed Aluminium", 0xC8CACD, 0.28f);
    metal("Bead-blasted Aluminium", 0xB8BABD, 0.45f);
    metal("Stainless Steel", 0xB4B6B8, 0.15f);
    metal("Dark Steel", 0x4A4C4E, 0.3f);
    metal("Gunmetal Wheel", 0x34363A, 0.2f)->clearcoat = 0.8f;
    metal("Gold Anodized", 0xD4A440, 0.18f);
    metal("Red Anodized", 0xA0141A, 0.2f);
    metal("Blue Anodized", 0x1A3EA0, 0.2f);
    metal("Black Anodized", 0x141416, 0.22f);
    metal("Titanium", 0x9A938A, 0.22f);
    metal("Copper", 0xE0905A, 0.15f);
    metal("Brass", 0xD8B060, 0.15f);

    // ---- Glass & lenses
    {
        auto m = add(mk("Glass", "Clear Glass", MatKind::Glass));
        m->baseColor = glm::vec3(1); m->transmission = 1.f; m->roughness = 0.0f; m->ior = 1.5f;
    }
    {
        auto m = add(mk("Glass", "Tinted Windshield", MatKind::Glass));
        m->baseColor = glm::vec3(1); m->transmission = 1.f; m->roughness = 0.0f; m->transColor = hex(0x606A66); m->thinWalled = true;
    }
    {
        auto m = add(mk("Glass", "Smoked Visor", MatKind::Glass));
        m->baseColor = glm::vec3(1); m->transmission = 1.f; m->roughness = 0.0f; m->transColor = hex(0x2A2A2C); m->thinWalled = true;
    }
    {
        auto m = add(mk("Glass", "Headlamp Lens", MatKind::Glass));
        m->baseColor = glm::vec3(1); m->transmission = 1.f; m->roughness = 0.0f; m->ior = 1.49f; m->thinWalled = true;
    }
    {
        auto m = add(mk("Glass", "Tail Lamp Red", MatKind::Glass));
        m->baseColor = glm::vec3(1); m->transmission = 1.f; m->roughness = 0.02f; m->transColor = hex(0xB00010); m->thinWalled = true;
    }
    {
        auto m = add(mk("Glass", "Indicator Amber", MatKind::Glass));
        m->baseColor = glm::vec3(1); m->transmission = 1.f; m->roughness = 0.02f; m->transColor = hex(0xF08000); m->thinWalled = true;
    }
    {
        auto m = add(mk("Glass", "Frosted Ghost", MatKind::Ghost));
        m->baseColor = hex(0xF4F6FA); m->transmission = 0.95f; m->roughness = 0.12f; m->thinWalled = true;
        m->transColor = hex(0xE8ECF2); m->ior = 1.45f;
    }
    {
        auto m = add(mk("Glass", "Ghost Clear", MatKind::Ghost));
        m->baseColor = hex(0xF4F6FA); m->transmission = 0.97f; m->roughness = 0.04f; m->thinWalled = true; m->transColor = glm::vec3(0.96f);
    }

    // ---- Plastic
    auto plastic = [&](const char* n, unsigned c, float rough) {
        auto m = add(mk("Plastic", n, MatKind::Plastic)); m->baseColor = hex(c); m->roughness = rough; return m;
    };
    plastic("Gloss Black Plastic", 0x080808, 0.06f);
    plastic("Textured Black Plastic", 0x111111, 0.62f);
    plastic("Satin Grey Plastic", 0x505256, 0.4f);
    plastic("ABS White", 0xD8D8D4, 0.35f);
    plastic("Piano Black Trim", 0x030303, 0.02f)->clearcoat = 1.f;

    // ---- Rubber
    {
        auto m = add(mk("Rubber", "Tyre Rubber", MatKind::Rubber));
        m->baseColor = hex(0x161616); m->roughness = 0.78f; m->specular = 0.6f;
    }
    {
        auto m = add(mk("Rubber", "Slick Tyre (Used)", MatKind::Rubber));
        m->baseColor = hex(0x1E1E1E); m->roughness = 0.6f; m->specular = 0.7f;
    }
    {
        auto m = add(mk("Rubber", "Rubber Seal", MatKind::Rubber));
        m->baseColor = hex(0x0C0C0C); m->roughness = 0.55f;
    }

    // ---- Carbon
    {
        auto m = add(mk("Carbon", "Carbon Fibre Gloss", MatKind::Carbon));
        m->baseColor = hex(0x101012); m->patternColor = hex(0x2C2E32); m->pattern = 1.f; m->roughness = 0.3f;
        m->clearcoat = 1.f; m->clearcoatRoughness = 0.01f; m->texScale = 120.f; m->metallic = 0.3f;
    }
    {
        auto m = add(mk("Carbon", "Carbon Fibre Matte", MatKind::Carbon));
        m->baseColor = hex(0x101012); m->patternColor = hex(0x2A2C30); m->pattern = 1.f; m->roughness = 0.42f;
        m->clearcoat = 0.5f; m->clearcoatRoughness = 0.35f; m->texScale = 120.f; m->metallic = 0.3f;
    }

    // ---- Interior / soft
    {
        auto m = add(mk("Interior", "Leather Black", MatKind::Leather));
        m->baseColor = hex(0x121212); m->roughness = 0.45f; m->pattern = 0.6f; m->texScale = 600.f;
    }
    {
        auto m = add(mk("Interior", "Leather Tan", MatKind::Leather));
        m->baseColor = hex(0x8A5A34); m->roughness = 0.45f; m->pattern = 0.6f; m->texScale = 600.f;
    }
    {
        auto m = add(mk("Interior", "Alcantara Grey", MatKind::Fabric));
        m->baseColor = hex(0x3A3A3C); m->roughness = 0.9f; m->specular = 0.3f; m->pattern = 0.5f; m->texScale = 2000.f;
    }

    // ---- Clay / presentation
    {
        auto m = add(mk("Clay", "Studio Clay", MatKind::Standard)); m->baseColor = hex(0xB0ADA6); m->roughness = 0.55f;
    }
    {
        auto m = add(mk("Clay", "White Clay", MatKind::Standard)); m->baseColor = hex(0xE4E2DC); m->roughness = 0.5f;
    }
    {
        auto m = add(mk("Clay", "Dark Clay", MatKind::Standard)); m->baseColor = hex(0x3A3936); m->roughness = 0.5f;
    }

    // ---- Clay (modelling clays, primers and the silver film used on clay models)
    auto clay = [&](const char* n, unsigned c, float rough, float sheen) {
        auto m = add(mk("Clay", n, MatKind::Standard)); m->baseColor = hex(c); m->roughness = rough;
        m->clearcoat = sheen; m->clearcoatRoughness = 0.35f; m->specular = 0.8f; return m;
    };
    clay("Automotive Clay Tan", 0xB27A4E, 0.5f, 0.18f);
    clay("Automotive Clay Brown", 0x86553A, 0.5f, 0.15f);
    clay("Clay Grey (Milled)", 0x8F8E8A, 0.6f, 0.05f);
    clay("Clay Primer White", 0xD9D7D1, 0.45f, 0.2f);
    {
        auto m = add(mk("Clay", "Clay Di-Noc Silver Film", MatKind::Metal));
        m->baseColor = hex(0xC9CBCE); m->metallic = 0.85f; m->roughness = 0.22f; m->clearcoat = 0.6f; m->clearcoatRoughness = 0.05f;
    }
    {
        auto m = add(mk("Clay", "Clay Di-Noc Black Film", MatKind::CarPaint));
        m->baseColor = hex(0x0A0A0A); m->roughness = 0.3f; m->clearcoat = 1.f; m->clearcoatRoughness = 0.02f;
    }

    // ---- Wood (procedural grain; pattern 1 = planks with seams)
    auto wood = [&](const char* n, unsigned c, unsigned grain, float rough, float coat, float scale, float planks) {
        auto m = add(mk("Wood", n, MatKind::Wood)); m->baseColor = hex(c); m->patternColor = hex(grain);
        m->roughness = rough; m->clearcoat = coat; m->clearcoatRoughness = coat > 0.7f ? 0.02f : 0.3f;
        m->texScale = scale; m->pattern = planks; m->specular = 0.6f; return m;
    };
    wood("Model Wood (Jelutong)", 0xD9BC8F, 0xBE9A66, 0.6f, 0.0f, 8.f, 0.5f);
    wood("Oak", 0xBA8C58, 0x8A5D31, 0.5f, 0.2f, 10.f, 0.5f);
    wood("Walnut", 0x6E472B, 0x3D2412, 0.45f, 0.25f, 10.f, 0.5f);
    wood("Ash (Light)", 0xDCC7A4, 0xB59C73, 0.5f, 0.15f, 10.f, 0.5f);
    wood("Mahogany (Piano Gloss)", 0x6A2A17, 0x3C120A, 0.35f, 1.f, 12.f, 0.5f);
    wood("Open-pore Walnut (Interior)", 0x5E3B22, 0x2E1A0C, 0.5f, 0.35f, 14.f, 0.5f);
    wood("Oak Floor Planks", 0x9C6B3C, 0x5E3A1B, 0.45f, 0.35f, 6.f, 1.f);

    // ---- Prototype: the finishes of a silver and carbon endurance prototype
    {
        auto pr = [&](const char* n, MatKind k, unsigned c, float rough) { auto m = add(mk("Prototype", n, k)); m->baseColor = hex(c); m->roughness = rough; return m; };
        {   // fine aluminium flake under a matt clear coat: wide, soft highlights that follow the shape
            auto m = pr("Satin Silver", MatKind::CarPaint, 0xA6A9AE, 0.36f); m->metallic = 1.f; m->clearcoat = 0.5f; m->clearcoatRoughness = 0.28f;
            m->flakeAmount = 0.35f; m->flakeColor = hex(0xBFC4CA); m->flakeRoughness = 0.36f; m->flakeScale = 6000.f; m->flakeSpread = 0.18f;
        }
        auto carbon = [&](const char* n, unsigned c, unsigned w, float rough, float coat, float coatRough, float scale) {
            auto m = pr(n, MatKind::Carbon, c, rough); m->patternColor = hex(w); m->pattern = 1.f; m->metallic = 0.3f;
            m->clearcoat = coat; m->clearcoatRoughness = coatRough; m->texScale = scale;
        };
        carbon("Satin Carbon Twill", 0x0A0B0C, 0x2A2D30, 0.40f, 0.5f, 0.22f, 70.f);
        carbon("Satin Carbon Dark", 0x070808, 0x141618, 0.44f, 0.45f, 0.28f, 110.f);
        { auto m = pr("Satin Black Trim", MatKind::CarPaint, 0x0B0C0D, 0.45f); m->clearcoat = 0.6f; m->clearcoatRoughness = 0.25f; }
        { auto m = pr("Lime Green Satin", MatKind::CarPaint, 0x9CCB3B, 0.40f); m->clearcoat = 0.6f; m->clearcoatRoughness = 0.22f; }
        { auto m = pr("Gold Wheel Nut", MatKind::Metal, 0xD9A021, 0.24f); m->metallic = 1.f; }
        pr("Teal Print", MatKind::Plastic, 0x4F9E88, 0.45f);
        pr("Warm Grey Print", MatKind::Plastic, 0xA39E9E, 0.50f);
        { auto m = pr("Matt Black Wheel Cover", MatKind::Plastic, 0x101113, 0.50f); m->specular = 0.8f; }
        { auto m = pr("New Slick Tyre", MatKind::Rubber, 0x131415, 0.52f); m->specular = 0.8f; }
        { auto m = pr("Smoked Windscreen", MatKind::Glass, 0xFFFFFF, 0.f); m->transmission = 1.f; m->transColor = hex(0x4E575C); m->thinWalled = true; }
    }

    // ---- Photo: surfaces studied from photographs; Pattern = how strong the texture is, Pattern colour = its stains, Scale 1 = life size
    {
        auto ph = [&](const char* n, MatKind k, unsigned c, unsigned pat, float rough, float metal) {
            auto m = add(mk("Photo", n, k)); m->baseColor = hex(c); m->patternColor = hex(pat); m->pattern = 1.f; m->roughness = rough; m->metallic = metal; m->texScale = 1.f; return m;
        };
        ph("Cast Aluminium", MatKind::CastMetal, 0xB4B7B6, 0x6F7476, 0.40f, 1.f);
        ph("Cast Aluminium (Rough Sand)", MatKind::CastMetal, 0xA3A5A4, 0x5F6364, 0.54f, 1.f);
        ph("Cast Magnesium (Dark)", MatKind::CastMetal, 0x807F78, 0x4C4B45, 0.48f, 1.f);
        ph("Cast Iron", MatKind::CastMetal, 0x5C5A58, 0x3A332E, 0.58f, 0.9f);
        ph("Tyre Sidewall (Used)", MatKind::TyreRubber, 0x1A1B1D, 0x5A5A5A, 0.50f, 0.f)->specular = 0.9f;
        ph("Tyre Sidewall (New)", MatKind::TyreRubber, 0x131416, 0x2E2F31, 0.46f, 0.f)->specular = 0.9f;
        ph("Tyre Sidewall (Old, Bloomed)", MatKind::TyreRubber, 0x242423, 0x857C70, 0.60f, 0.f)->specular = 0.7f;
        ph("Exhaust Steel (Heat Stained)", MatKind::HotMetal, 0x9C9288, 0x2B2726, 0.42f, 1.f);
        ph("Exhaust Titanium (Blued)", MatKind::HotMetal, 0xAAA39C, 0x4A4350, 0.28f, 1.f);
        ph("Exhaust Nozzle (Sooty)", MatKind::HotMetal, 0x7C736D, 0x191718, 0.46f, 0.9f);
        ph("Nylon Black", MatKind::Nylon, 0x141517, 0x141517, 0.46f, 0.f)->specular = 0.9f;
        ph("Nylon Black Honeycomb", MatKind::NylonHoneycomb, 0x141517, 0x141517, 0.46f, 0.f)->specular = 0.9f;
        ph("Nylon Natural (White)", MatKind::Nylon, 0xD6D2C6, 0xD6D2C6, 0.50f, 0.f);
    }

    // ---- RC Car: what a 1:10 touring car is made of, studied from close-up photographs (life size: small parts, fine textures)
    {
        auto rc = [&](const char* n, MatKind k, unsigned c, unsigned pat, float amount, float rough, float metal) {
            auto m = add(mk("RC Car", n, k)); m->baseColor = hex(c); m->patternColor = hex(pat); m->pattern = amount; m->roughness = rough; m->metallic = metal; m->texScale = 1.f; return m;
        };
        rc("Copper Anodized (Milled)", MatKind::Machined, 0xD08E6C, 0xA8674A, 1.f, 0.27f, 1.f);
        rc("Bronze Anodized (Turned)", MatKind::Machined, 0xC6935F, 0xA3703F, 0.7f, 0.25f, 1.f);
        rc("Black Anodized (Satin)", MatKind::Machined, 0x15161A, 0x1E1F24, 0.35f, 0.40f, 0.f)->specular = 1.3f;
        rc("Black Anodized (Gloss Turned)", MatKind::Machined, 0x0E0F12, 0x1A1B20, 0.6f, 0.24f, 0.f)->specular = 1.5f;
        rc("Midnight Blue Anodized", MatKind::Machined, 0x24264A, 0x15162C, 0.5f, 0.32f, 0.9f);
        rc("Aluminium (Milled)", MatKind::Machined, 0xBDBFC1, 0x9A9C9F, 0.8f, 0.26f, 1.f);
        rc("Aluminium (Fine Blasted)", MatKind::CastMetal, 0xB3B5B7, 0x8E9092, 0.55f, 0.46f, 1.f);
        rc("Drive Shaft Steel (Brown)", MatKind::Machined, 0x8A5A44, 0x5A3829, 0.5f, 0.24f, 1.f);
        rc("Screw Steel (Nickel)", MatKind::Machined, 0xA59C88, 0x776F5F, 0.35f, 0.20f, 1.f);
        rc("Screw Steel (Black Oxide)", MatKind::Machined, 0x2A2A2C, 0x19191A, 0.4f, 0.30f, 0.9f);
        rc("Spring Steel (Black)", MatKind::Plastic, 0x0F1012, 0x0F1012, 0.f, 0.26f, 0.f)->specular = 1.2f;
        rc("Carbon Plate (Twill, Matt)", MatKind::CarbonPlate, 0x0B0C0D, 0x4A4E52, 1.f, 0.40f, 0.35f);
        { auto m = rc("Carbon Plate (Twill, Gloss)", MatKind::CarbonPlate, 0x090A0B, 0x3F4347, 1.f, 0.36f, 0.35f); m->clearcoat = 0.9f; m->clearcoatRoughness = 0.08f; }
        rc("Graphite Composite (Milled)", MatKind::Machined, 0x2B2D30, 0x393B3F, 0.55f, 0.50f, 0.f);
        rc("Reinforced Nylon (Arms)", MatKind::Nylon, 0x17181B, 0x17181B, 1.f, 0.44f, 0.f)->texScale = 2.5f;
        rc("Toothed Belt Rubber", MatKind::Nylon, 0x1B1C1D, 0x1B1C1D, 1.2f, 0.62f, 0.f)->texScale = 2.5f;
        rc("Foam Bumper", MatKind::Foam, 0x1D1E20, 0x1D1E20, 1.f, 1.f, 0.f)->specular = 0.4f;
        rc("White Wheel Nylon", MatKind::Nylon, 0xDEDDE2, 0xDEDDE2, 0.5f, 0.38f, 0.f)->texScale = 2.5f;
        rc("RC Slick Tyre", MatKind::Nylon, 0x161819, 0x161819, 0.6f, 0.40f, 0.f)->texScale = 4.f;
    }

    // ---- Real: the same materials after some use, built from layers (open one to see and change its stack)
    {
        using K = LayerKind;
        auto from = [&](const char* src, const char* n) {
            auto m = std::make_shared<Material>(*find(src)); m->category = "Real"; m->name = n; items.push_back(m); return m;
        };
        auto put = [](Material& m, K k, float amount, float cover = -1.f, float scale = 1.f) -> MaterialLayer& {
            MaterialLayer l = makeLayer(k); l.amount = amount; if (cover >= 0.f) l.coverage = cover; l.scale = scale; l.seed = (int)m.layers.size() * 7 + 2;
            m.layers.push_back(l); return m.layers.back();
        };
        auto paint = [&](Material& m) { put(m, K::OrangePeel, 0.35f); put(m, K::Swirl, 0.18f, 0.4f); put(m, K::Smudges, 0.25f, 0.4f); };
        { auto m = from("Paint Rosso Red", "Real Red Paint (Driven)"); paint(*m); put(*m, K::Dust, 0.12f); }
        { auto m = from("Paint Gloss Black", "Real Black Paint (Swirls)"); put(*m, K::OrangePeel, 0.35f); put(*m, K::Swirl, 0.45f, 0.6f); put(*m, K::Dust, 0.08f); }
        { auto m = from("Paint Metallic Silver", "Real Silver Paint (Race Worn)"); paint(*m); put(*m, K::Chips, 0.8f, 0.35f); put(*m, K::Scratches, 0.4f, 0.06f);
          auto& d = put(*m, K::Dust, 0.3f); d.up = 0.f; d.low = 1.f; d.color = {0.09f, 0.08f, 0.07f}; }
        { auto m = from("Paint Gloss White", "Real White Paint (Rally Mud)"); paint(*m); put(*m, K::Dust, 0.35f).color = {0.27f, 0.195f, 0.125f}; put(*m, K::Mud, 1.f, 0.42f, 0.6f).low = 0.9f; }
        { auto m = from("Paint Metallic Blue", "Real Blue Paint (Rain Drops)"); put(*m, K::OrangePeel, 0.35f); put(*m, K::Drops, 1.f, 0.9f); put(*m, K::Drops, 1.f, 0.5f, 1.7f); }
        { auto m = from("Carbon Fibre Gloss", "Real Carbon (Used)"); put(*m, K::Swirl, 0.3f, 0.5f); put(*m, K::Scratches, 0.35f, 0.06f); put(*m, K::Chips, 0.8f, 0.2f); put(*m, K::Dust, 0.15f); }
        { auto m = from("Tyre Sidewall (Used)", "Real Tyre (Dusty)"); put(*m, K::Dust, 0.35f); }
        { auto m = from("Paint Nardo Grey", "Real Steel Panel (Rusty)"); put(*m, K::Scratches, 0.5f, 0.12f); put(*m, K::Paint, 1.f, 0.42f); put(*m, K::Streaks, 0.45f).color = {0.20f, 0.08f, 0.03f}; put(*m, K::Dust, 0.2f); }
        { auto m = from("Headlamp Lens", "Real Glass (Dirty)"); put(*m, K::Smudges, 0.6f, 0.6f); put(*m, K::Dust, 0.22f); }
        { auto m = from("Gloss Black Plastic", "Real Plastic (Finger Marks)"); put(*m, K::Smudges, 0.8f, 0.7f); put(*m, K::Swirl, 0.5f); put(*m, K::Dust, 0.12f); }
    }

    // ---- Light emitters
    {
        auto m = add(mk("Light", "LED White", MatKind::Emissive));
        m->baseColor = glm::vec3(1); m->emission = glm::vec3(1.f, 0.98f, 0.95f); m->emissionStrength = 25.f;
    }
    {
        auto m = add(mk("Light", "Brake Light Red", MatKind::Emissive));
        m->baseColor = hex(0x400000); m->emission = glm::vec3(1.f, 0.02f, 0.01f); m->emissionStrength = 20.f;
    }
    {
        auto m = add(mk("Light", "DRL Cool White", MatKind::Emissive));
        m->baseColor = glm::vec3(1); m->emission = glm::vec3(0.85f, 0.92f, 1.f); m->emissionStrength = 40.f;
    }
    rebuildCategories();
}

void MaterialLibrary::rebuildCategories() {
    categories.clear();
    for (auto& m : items)
        if (std::find(categories.begin(), categories.end(), m->category) == categories.end()) categories.push_back(m->category);
}

std::shared_ptr<Material> MaterialLibrary::find(const std::string& name) const {
    for (auto& m : items) if (m->name == name) return m;
    return nullptr;
}

static std::string safeName(std::string s) {
    for (auto& c : s) if (!std::isalnum((unsigned char)c) && c != '-' && c != '_' && c != ' ') c = '_';
    return s;
}

std::string MaterialLibrary::saveDir() const { return c4dfolder::place("materials", userDir); }

void MaterialLibrary::loadUser() {
    if (userDir.empty()) return;
    std::error_code ec;
    fs::create_directories(userDir, ec);
    std::vector<fs::directory_entry> files;
    for (auto& e : fs::directory_iterator(fs::path(userDir), ec)) files.push_back(e);
    if (saveDir() != userDir) for (auto& e : fs::directory_iterator(fs::path(saveDir()), ec)) files.push_back(e);   // with MCP: the work folder too
    for (auto& e : files) {
        if (e.path().extension() != ".json") continue;
        try {
            std::ifstream f(e.path());
            nlohmann::json j; f >> j;
            auto m = std::make_shared<Material>(materialFromJson(j));
            m->builtin = false;
            if (m->category.empty() || m->category == "Plastic") m->category = j.value("category", std::string("My Materials"));
            items.push_back(m);
        } catch (...) {}
    }
    rebuildCategories();
}

bool MaterialLibrary::saveUser(const Material& m, std::string* err) {
    try {
        fs::create_directories(saveDir());
        std::ofstream f(fs::path(saveDir()) / (safeName(m.name) + ".json"));
        f << materialToJson(m).dump(2);
        auto existing = find(m.name);
        if (existing && !existing->builtin) { *existing = m; existing->builtin = false; existing->previewDirty = true; }
        else { auto c = std::make_shared<Material>(m); c->builtin = false; c->previewTex = 0; c->previewDirty = true; items.push_back(c); }
        rebuildCategories();
        return true;
    } catch (std::exception& e) { if (err) *err = e.what(); return false; }
}

bool MaterialLibrary::removeUser(const std::string& name) {
    std::error_code ec;
    if (!fs::remove(fs::path(saveDir()) / (safeName(name) + ".json"), ec) && c4dfolder::on()) return false;   // a material outside the work folder stays
    items.erase(std::remove_if(items.begin(), items.end(), [&](auto& m) { return !m->builtin && m->name == name; }), items.end());
    rebuildCategories();
    return true;
}

static nlohmann::json v3(const glm::vec3& v) { return {v.x, v.y, v.z}; }
static glm::vec3 gv3(const nlohmann::json& j, const char* k, glm::vec3 d) {
    if (!j.contains(k) || !j[k].is_array() || j[k].size() < 3) return d;
    return {j[k][0].get<float>(), j[k][1].get<float>(), j[k][2].get<float>()};
}

nlohmann::json materialToJson(const Material& m) {
    nlohmann::json j;
    j["format"] = "4dcase-rendering-material/1";
    j["name"] = m.name; j["category"] = m.category; j["kind"] = (int)m.kind;
    j["baseColor"] = v3(m.baseColor); j["metallic"] = m.metallic; j["roughness"] = m.roughness; j["ior"] = m.ior;
    j["specular"] = m.specular; j["transmission"] = m.transmission; j["transColor"] = v3(m.transColor); j["thinWalled"] = m.thinWalled;
    j["clearcoat"] = m.clearcoat; j["clearcoatRoughness"] = m.clearcoatRoughness;
    j["flakeAmount"] = m.flakeAmount; j["flakeScale"] = m.flakeScale; j["flakeRoughness"] = m.flakeRoughness;
    j["flakeColor"] = v3(m.flakeColor); j["flakeSpread"] = m.flakeSpread;
    j["emission"] = v3(m.emission); j["emissionStrength"] = m.emissionStrength; j["opacity"] = m.opacity;
    j["texScale"] = m.texScale; j["mapping"] = m.mapping; j["normalStrength"] = m.normalStrength;
    j["pattern"] = m.pattern; j["patternColor"] = v3(m.patternColor);
    j["texBase"] = m.texBase; j["texRough"] = m.texRough; j["texNormal"] = m.texNormal; j["texMetal"] = m.texMetal;
    if (!m.layers.empty()) j["layers"] = layersToJson(m.layers);
    return j;
}

Material materialFromJson(const nlohmann::json& j) {
    Material m;
    m.name = j.value("name", m.name); m.category = j.value("category", m.category); m.kind = (MatKind)j.value("kind", 0);
    m.baseColor = gv3(j, "baseColor", m.baseColor); m.metallic = j.value("metallic", m.metallic); m.roughness = j.value("roughness", m.roughness);
    m.ior = j.value("ior", m.ior); m.specular = j.value("specular", m.specular); m.transmission = j.value("transmission", m.transmission);
    m.transColor = gv3(j, "transColor", m.transColor); m.thinWalled = j.value("thinWalled", m.thinWalled);
    m.clearcoat = j.value("clearcoat", m.clearcoat); m.clearcoatRoughness = j.value("clearcoatRoughness", m.clearcoatRoughness);
    m.flakeAmount = j.value("flakeAmount", m.flakeAmount); m.flakeScale = j.value("flakeScale", m.flakeScale);
    m.flakeRoughness = j.value("flakeRoughness", m.flakeRoughness); m.flakeColor = gv3(j, "flakeColor", m.flakeColor);
    m.flakeSpread = j.value("flakeSpread", m.flakeSpread);
    m.emission = gv3(j, "emission", m.emission); m.emissionStrength = j.value("emissionStrength", m.emissionStrength);
    m.opacity = j.value("opacity", m.opacity); m.texScale = j.value("texScale", m.texScale); m.mapping = j.value("mapping", m.mapping);
    m.normalStrength = j.value("normalStrength", m.normalStrength); m.pattern = j.value("pattern", m.pattern);
    m.patternColor = gv3(j, "patternColor", m.patternColor);
    m.texBase = j.value("texBase", std::string()); m.texRough = j.value("texRough", std::string());
    m.texNormal = j.value("texNormal", std::string()); m.texMetal = j.value("texMetal", std::string());
    if (j.contains("layers")) m.layers = layersFromJson(j["layers"]);
    return m;
}

static std::string lower(std::string s) { for (auto& c : s) c = (char)std::tolower((unsigned char)c); return s; }
static bool has(const std::string& s, std::initializer_list<const char*> keys) {
    for (auto k : keys) if (s.find(k) != std::string::npos) return true;
    return false;
}

bool importPbrFolder(const std::string& folder, Material& out, std::string* err) {
    std::error_code ec;
    if (!fs::is_directory(folder, ec)) { if (err) *err = "Not a folder: " + folder; return false; }
    std::string base, rough, normalGL, normalDX, metal, gloss;
    for (auto& e : fs::directory_iterator(folder, ec)) {
        std::string ext = lower(e.path().extension().string());
        if (ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".tga" && ext != ".bmp") continue;
        std::string n = lower(e.path().stem().string());
        std::string p = e.path().string();
        if (has(n, {"basecolor", "base_color", "albedo", "diffuse", "_color", "_col", "diff_"})) base = p;
        else if (has(n, {"roughness", "_rough"})) rough = p;
        else if (has(n, {"gloss"})) gloss = p;
        else if (has(n, {"normalgl", "normal_gl", "nor_gl"})) normalGL = p;
        else if (has(n, {"normaldx", "normal_dx", "nor_dx"})) normalDX = p;
        else if (has(n, {"normal", "_nor", "_nrm"})) { if (normalGL.empty()) normalGL = p; }
        else if (has(n, {"metalness", "metallic", "_metal"})) metal = p;
    }
    if (base.empty() && rough.empty() && normalGL.empty() && normalDX.empty()) {
        if (err) *err = "No PBR maps found (expected names with Color / BaseColor / Albedo, Roughness, Normal, Metalness).";
        return false;
    }
    out = Material{};
    out.name = fs::path(folder).filename().string();
    out.category = "Downloaded";
    out.kind = MatKind::Standard;
    out.baseColor = glm::vec3(1);
    out.roughness = 1.f;
    out.texBase = base; out.texRough = rough.empty() ? gloss : rough;
    out.texNormal = normalGL.empty() ? normalDX : normalGL;
    out.texMetal = metal;
    out.metallic = metal.empty() ? 0.f : 1.f;
    out.mapping = 1; out.texScale = 1.f;
    return true;
}

Material guessMaterial(const MaterialLibrary& lib, const std::string& partName, const glm::vec3& col) {
    std::string n = lower(partName);
    auto pick = [&](const char* name) { auto m = lib.find(name); Material r = m ? *m : Material{}; r.builtin = false; r.previewTex = 0; return r; };
    if (has(n, {"rider", "dummy", "driver", "human", "mannequin", "body_rider"})) return pick("Frosted Ghost");
    if (has(n, {"tyre", "tire", "rubber"})) return pick("Tyre Rubber");
    if (has(n, {"wheel", "rim"})) return pick("Black Metal");
    if (has(n, {"glass", "windshield", "screen", "visor", "lens"})) return pick("Tinted Windshield");
    if (has(n, {"peg", "lever", "bracket", "bolt", "screw", "bar", "handle", "clamp", "disc", "brake", "caliper"})) return pick("Black Metal");
    if (has(n, {"fairing", "bodywork", "cowl", "panel", "tank", "tail", "hood", "bonnet", "door", "bumper"})) return pick("Paint Gloss Black");
    if (has(n, {"fender", "mudguard", "carbon"})) return pick("Paint Gloss Black");
    if (has(n, {"fork", "shock", "damper", "spring"})) return pick("Black Metal");
    if (has(n, {"swingarm", "chassis", "frame", "subframe", "arm"})) return pick("Black Metal");
    if (has(n, {"exhaust", "pipe", "muffler", "engine", "motor"})) return pick("Black Metal");
    if (has(n, {"seat", "leather"})) return pick("Leather Black");
    if (has(n, {"light", "lamp"})) return pick("Headlamp Lens");
    // everything else: black metal (default look is black only, no CAD colours)
    (void)col;
    Material m = pick("Black Metal");
    return m;
}

} // namespace cr
