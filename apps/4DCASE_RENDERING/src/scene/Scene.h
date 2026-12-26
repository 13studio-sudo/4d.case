// 4D CASE RENDERING - scene model: parts, materials, studio lights / boards, floor, environment, camera.
#pragma once
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <string>
#include <vector>
#include <memory>
#include <cstdint>

namespace cr {

// ---------------------------------------------------------------- materials
enum class MatKind : int { Standard = 0, CarPaint = 1, Metal = 2, Glass = 3, Ghost = 4, Rubber = 5, Plastic = 6,
                            Carbon = 7, Emissive = 8, Leather = 9, Fabric = 10, Wood = 11, Concrete = 12, Grid = 13,
                            Turntable = 14, Tiles = 15, RoughConcrete = 16,
                            CastMetal = 17, TyreRubber = 18, HotMetal = 19, Nylon = 20, NylonHoneycomb = 21,
                            Machined = 22, CarbonPlate = 23, Foam = 24, FlakePaint = 25,
                            Sweep = 26 };   // studio backdrop: the floor runs up the curve and turns into this colour

// ---- material layers (Layers.cpp)
enum class LayerKind : int { Dust, Mud, Scratches, Swirl, OrangePeel, Chips, EdgeWear, Smudges, Streaks, Drops, Wet, Paint, Texture };
struct MaterialLayer {
    LayerKind kind = LayerKind::Dust;
    bool enabled = true;
    std::string group;            // "condition" when a vehicle condition put it there
    float amount = 0.5f;          // strength / opacity
    float coverage = 0.5f;        // how much of the allowed area is hit
    float scale = 1.f;            // size of the marks, 1 = life size
    float height = 0.5f;          // relief
    glm::vec3 color{0.4f};
    float roughness = 0.95f, metallic = 0.f;
    // where it sits; all 0 = everywhere
    float up = 0.f, low = 0.f, crevice = 0.f, edge = 0.f;
    float lowHeight = 0.6f;       // "low" fades out at this height above the floor (m)
    float breakup = 0.5f;         // patchiness
    float direction = 0.f;        // degrees: streaks 0 = down, 90 = along the body
    int seed = 0;
    std::string texBase, texRough, texNormal;
    float texScale = 1.f;         // texture tiles per metre
};

struct Material {
    std::string name = "Material";
    std::string category = "Plastic";
    MatKind kind = MatKind::Standard;
    glm::vec3 baseColor{0.8f};
    float metallic = 0.f;
    float roughness = 0.4f;
    float ior = 1.5f;
    float specular = 1.f;        // scales dielectric F0
    float transmission = 0.f;    // 0..1
    glm::vec3 transColor{1.f};   // transmission tint
    bool thinWalled = false;     // ghost / thin shells: no refraction bending
    float clearcoat = 0.f;
    float clearcoatRoughness = 0.03f;
    float flakeAmount = 0.f;     // metallic flake layer weight 0..1
    float flakeScale = 3000.f;   // flake cells per metre
    float flakeRoughness = 0.25f;
    glm::vec3 flakeColor{0.9f};
    float flakeSpread = 0.35f;   // flake normal randomness
    glm::vec3 emission{0.f};
    float emissionStrength = 0.f;
    float opacity = 1.f;         // cut-out alpha (stochastic)
    float texScale = 1.f;        // texture / procedural tiles per metre (triplanar) or per uv unit
    int mapping = 1;             // 0 uv, 1 triplanar
    float normalStrength = 1.f;
    float pattern = 0.f;         // procedural pattern strength (carbon weave, leather grain, fabric)
    glm::vec3 patternColor{0.02f};
    // texture file paths (optional, for downloaded PBR sets)
    std::string texBase, texRough, texNormal, texMetal;
    std::vector<MaterialLayer> layers;   // from the surface outwards
    int texBaseId = -1, texRoughId = -1, texNormalId = -1, texMetalId = -1; // layers in GPU texture array
    unsigned int previewTex = 0; // GL texture with the material ball
    bool previewDirty = true;
    bool builtin = false;
};

// ---------------------------------------------------------------- geometry
struct Part {
    std::string name;
    std::string group;            // assembly path
    std::vector<glm::vec3> pos;   // model space (metres, Y up)
    std::vector<glm::vec3> nrm;
    std::vector<glm::vec2> uv;    // optional
    std::vector<uint32_t> idx;
    int material = 0;
    bool visible = true;
    glm::mat4 xform{1.f};         // per-part placement on top of the model transform
    glm::vec3 bmin{0}, bmax{0};
    glm::vec3 importColor{0.7f};
    std::vector<uint32_t> faceTriStart; // transient: first triangle of every CAD face (import only)
    size_t triCount() const { return idx.size() / 3; }
    void computeBounds();
};

struct Model {
    std::string name = "Model";
    std::string sourcePath;
    std::vector<Part> parts;
    glm::mat4 xform{1.f};         // whole model placement in the studio (rigid)
    glm::vec3 bmin{0}, bmax{0};
    std::vector<std::string> importNotes;   // what the import repaired or could not load (not saved)
    size_t triCount() const { size_t n = 0; for (auto& p : parts) n += p.triCount(); return n; }
    void computeBounds();
};

// ---------------------------------------------------------------- studio
// Wall: a studio surface (wall / ceiling / backdrop), visible from its front only, so the camera can sit outside
enum class LightType : int { Softbox = 0, Strip = 1, Board = 2, Flag = 3, Wall = 4 };

struct StudioLight {
    std::string name = "Softbox";
    std::string group;            // e.g. "Ceiling grid" (studio presets)
    LightType type = LightType::Softbox;
    bool enabled = true;
    // placement: orbit around the target, aimed at it
    float azimuth = 30.f, elevation = 35.f, distance = 3.5f, roll = 0.f;
    glm::vec3 target{0.f, 0.6f, 0.f};
    bool aimed = true;            // placement driven by azimuth / elevation / distance
    glm::mat4 xform{1.f};         // rect in local XY, emits along local -Z (toward the target)
    float width = 2.0f, height = 1.2f;
    float intensity = 8.f;        // radiance multiplier
    float temperature = 6500.f;   // Kelvin
    glm::vec3 color{1.f};         // board albedo or light tint
    float edgeSoftness = 0.15f;   // softbox falloff toward the edges
    float edgeLevel = 0.35f;      // brightness left at the very edge when the edges are soft (0..1)
    float spread = 180.f;         // beam angle in degrees: 180 = open softbox, less = honeycomb grid / spotlight
    bool visibleToCamera = true;
    bool twoSided = false;
    bool openBack = false;        // built-in panels: the camera looks through them from behind (no black housing)
    float roughness = 0.9f;       // boards / walls
    void updateXform();
    bool emits() const { return type == LightType::Softbox || type == LightType::Strip; }
    glm::vec3 position() const { return glm::vec3(xform[3]); }
};

struct Floor {
    bool enabled = true;
    glm::vec3 color{0.005f};
    float roughness = 0.04f;
    float reflectivity = 1.0f;    // coat strength
    float fadeRadius = 6.f;       // beyond this the floor melts into the background
    float y = 0.f;
    int pattern = 0;              // 0 plain, 1 wood planks, 2 concrete, 3 grid lines, 4 turntable, 5 garage tiles, 6 rough concrete
    glm::vec3 patternColor{0.1f};
    float patternScale = 1.f;     // planks / grid cells per metre
    glm::vec2 platform{0.f};      // garage tiles: half size in x / z (m), polished concrete around it; 0 = tiles everywhere
    std::vector<MaterialLayer> layers;   // dust, puddles, mud on the floor
    float rotation = 0.f;         // degrees; tiles and rough concrete turn with the studio
};

struct Environment {
    glm::vec3 topColor{0.0f};
    glm::vec3 horizonColor{0.004f};
    glm::vec3 bottomColor{0.0f};
    float intensity = 1.f;
    std::string hdriPath;
    float hdriRotation = 0.f;     // degrees
    float hdriIntensity = 1.f;
    bool hdriVisible = false;     // camera sees the HDRI (otherwise the gradient)
    float lightScale = 1.f;       // studio brightness: multiplies every softbox / strip
    float warmth = 0.f;           // added to every light's colour temperature (K)
    int bgMode = 0;               // camera background: 0 gradient, 1 solid colour, 2 HDRI
    glm::vec3 bgColor{0.f};
    // the air in the studio
    float haze = 0.f;             // density per 100 m: light beams become visible
    float hazeVariation = 0.4f;   // 0 even fog, 1 drifting smoke
    float motes = 0.f;            // floating dust in the light, 0..1
    float moteSize = 0.5f;        // mm
    bool hasHdri() const { return !hdriPath.empty(); }
};

struct Camera {
    glm::vec3 target{0.f, 0.6f, 0.f};
    float yaw = -35.f, pitch = 8.f, dist = 4.2f;
    float focalLength = 50.f;     // mm on a 36 mm sensor
    float fStop = 16.f;
    float focusDist = 4.2f;
    bool dof = false;
    glm::vec3 position() const;
    glm::vec3 forward() const;
    float vfov(float aspect) const; // vertical fov in radians
    glm::mat4 view() const;
};

struct RenderSettings {
    int maxBounces = 12;
    float clampIndirect = 20.f;
    float exposure = 0.f;         // EV
    int tonemap = 1;              // 0 linear, 1 ACES, 2 AgX, 3 Filmic soft
    float contrast = 1.f;
    float saturation = 1.f;
    // the photograph: light scattered in the lens, darker corners, film grain, colour fringes, white balance (- cold, + warm)
    float glow = 0.f, vignette = 0.f, grain = 0.f, fringe = 0.f, whiteBalance = 0.f;
    bool denoise = true;
    int viewportMaxSamples = 1024;
    bool groundShadows = true;
};

struct SavedView { std::string name; Camera cam; };

// A sticker (decal): a PNG projected onto the vehicle along its normal, like KeyShot labels. Works on CAD surfaces
// without UVs. Stored in model space so it follows the vehicle.
struct Decal {
    std::string name = "Sticker";
    std::string image;             // PNG / JPG path (alpha = shape)
    int part = -1;                 // only this part (index), -1 = every part it touches
    glm::vec3 pos{0.f};            // centre on the surface (model space)
    glm::vec3 normal{0, 0, 1};     // projection direction (out of the surface)
    glm::vec3 up{0, 1, 0};         // image "up" before rotation
    float width = 0.2f, height = 0.1f;   // metres
    float rotation = 0.f;          // degrees around the normal
    float depth = 0.03f;           // projection reach in front of / behind the surface (m)
    float opacity = 1.f;
    float roughness = 0.35f;       // sticker finish
    float metallic = 0.f;
    glm::vec3 tint{1.f};
    bool flipX = false, flipY = false;
    bool visible = true;
    bool keepAspect = true;
    float aspect = 2.f;            // image width / height
    int texLayer = -1;             // GPU layer (renderer)
    glm::mat4 base{1.f};           // placement of its part when pos / normal / up / size were set: the sticker travels with the part from there
    bool anchored = false;         // base is set
    // projection frame (u right, v up, n out) after rotation
    void axes(glm::vec3& u, glm::vec3& v, glm::vec3& n) const;
};

// 3D scenery of a studio (StudioSet.cpp): made in code, shared between undo steps and copies of the scene
struct SetMesh {
    std::vector<Part> parts;          // Part::material indexes `materials` below
    std::vector<Material> materials;
};
struct StudioSet {
    std::string name;                 // "" = none, "hangar", "garage", "sweep"
    glm::vec4 params{0.f};            // placement of the pieces (meaning depends on the scenery)
    glm::mat4 xform{1.f};             // scenery metres -> world
    std::shared_ptr<const SetMesh> mesh;
};

struct Scene {
    std::string name = "Untitled";
    std::string filePath;
    Model model;
    std::vector<std::shared_ptr<Material>> materials;   // scene materials (assigned)
    std::vector<StudioLight> lights;
    Floor floor;
    Environment env;
    StudioSet set;                // 3D scenery around the vehicle
    Camera camera;
    RenderSettings settings;
    std::vector<SavedView> views;
    std::vector<Decal> decals;
    // change tracking for the renderer
    // one counter for all scenes: a freshly opened scene can never look like the one before it
    static uint64_t nextVersion() { static uint64_t v = 1; return ++v; }
    uint64_t geomVersion = 1, matVersion = 1, lightVersion = 1, envVersion = 1, camVersion = 1, xformVersion = 1, decalVersion = 1;
    void touchGeom() { geomVersion = nextVersion(); }
    void touchMat() { matVersion = nextVersion(); }
    void touchLights() { lightVersion = nextVersion(); }
    void touchEnv() { envVersion = nextVersion(); }
    void touchCam() { camVersion = nextVersion(); }
    void touchXform() { xformVersion = nextVersion(); }
    void anchorDecals();                                  // new stickers: remember where their part stands now
    bool placedDecal(const Decal& d, Decal& out) const;   // the sticker as its part stands now; false when the part has no size
    void touchDecals() { decalVersion = nextVersion(); }
    int addMaterial(const Material& m);
    int findMaterial(const std::string& name) const;
    void setupDefaultStudio();    // dark studio, glossy black floor, 3 softboxes
    std::string studioName = "Dark Studio";
    void frameCamera();           // camera looks at the model
};

glm::vec3 kelvinToRGB(float kelvin);

// Splits a wheel into rim and tyre by distance from the hub (the axis is the box's thinnest direction).
// ratio: fraction of the outer radius where the tyre starts.
bool splitWheel(const Part& wheel, float ratio, Part& rim, Part& tyre);
std::string cleanPartName(std::string n);

// Photo studios for automotive design (Studios.cpp)
const std::vector<std::string>& studioNames();
const std::vector<std::string>& studioDescriptions();
void buildStudio(Scene& s, int id);
// 3D scenery (StudioSet.cpp). An empty name removes it.
void setStudioScenery(Scene& s, const std::string& name, glm::vec4 params = glm::vec4(0.f), const glm::mat4& xform = glm::mat4(1.f));
glm::mat4 hangarJetFrame(glm::vec4 params);   // jet metres -> scenery metres
glm::vec3 hangarNozzle(int engine);           // engine 0..3, jet metres
// Welds coincident vertices and rebuilds smooth normals, keeping edges sharper than creaseDeg.
// Between 12 degrees and creaseDeg a single bend stays an edge too; only bends that repeat (a rounding made of facets) are smoothed.
// For faceted data (mesh-converted CAD bodies, STL) that would otherwise render as facets.
void smoothNormals(Part& p, float creaseDeg);
// Drops triangles that duplicate another one (same three corners, any order / winding).
// Coincident copies trap secondary rays and show up as black / white "camouflage". Returns the count removed.
size_t removeDuplicateTriangles(Part& p);
// Drops CAD faces that duplicate another face anywhere in the model (same centroid and area). Overlapping
// copies z-fight and show up as a "camouflage" of two materials. Copies are removed from the larger part.
size_t removeDuplicateFaces(Model& m, std::string* report = nullptr);
// Same idea per triangle: drops triangles of a larger part that lie on the surface of a smaller part.
size_t removeOverlappingTriangles(Model& m, std::string* report = nullptr);

} // namespace cr
