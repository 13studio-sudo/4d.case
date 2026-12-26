// Nineteen photo studios for automotive design. Rooms are built from walls (one-sided cards, so the camera may sit
// outside), emissive panels and strips, and a patterned floor. Sizes follow the vehicle and the camera.
#include "scene/Scene.h"
#include "scene/Layers.h"
#include <glm/gtx/component_wise.hpp>
#include <algorithm>
#include <cmath>

namespace cr {

const std::vector<std::string>& studioNames() {
    static const std::vector<std::string> n = {
        "Dark Studio", "Black Infinity", "Grey Studio", "White Cyclorama", "Grid Light Room",
        "Zebra Light Room", "Wind Tunnel", "Clay Model Room", "Wood Model Room", "Design Showroom",
        "Light Arches", "Warm Seamless", "Light Beam", "Hard Side Light", "Rim Silhouette", "Soft Backlight",
        "Aircraft Hangar", "Race Garage", "Blue Vignette"};
    return n;
}
const std::vector<std::string>& studioDescriptions() {
    static const std::vector<std::string> d = {
        "Black cyclorama, glossy black floor, top + side softboxes and a rim strip.",
        "Pure black void, mirror floor, only rim strips: silhouettes and character lines.",
        "Neutral grey gradient, satin floor, three soft boxes: honest, calm reviews.",
        "Bright white infinity cove: catalogue and press shots.",
        "Dark room under a ceiling of square light panels.",
        "Parallel light strips on the ceiling and walls: zebra reflections to judge surface continuity.",
        "Long tunnel with light lines, turntable floor with a measuring grid.",
        "Design-studio clay room: dark walls, a big grid of ceiling panels, concrete floor.",
        "Warm model shop: wooden plank floor, plaster walls, warm ceiling lights and a window.",
        "Showroom: mirror-black floor, giant LED wall behind, linear ceiling lights.",
        "Black hall with arches of white light panels, ribbed garage tiles and a polished concrete apron.",
        "Bright warm paper backdrop that melts into the floor: calm press shots.",
        "Dark studio, a soft beam of light on the wall behind and a pool of light on the floor.",
        "One hard light from the side: long shadow over rough concrete, the rest stays dark.",
        "Black on black: hard light from behind draws only the outline and the rough floor.",
        "Dark shape against a soft grey backlight: the roof and shoulder lines glow.",
        "Night hangar in cold teal light: polished concrete, steel roof, a white delta-wing jet with red glowing engines. The jet is placed for the current view.",
        "Low concrete garage of a race team: roller door behind, pipes under the ceiling, grey painted floor, one soft light over the car.",
        "Dark blue-grey backdrop that falls off to black, worn concrete floor and one very large soft light from above."};
    return d;
}

namespace {
struct Ctx {
    Scene& s;
    glm::vec3 c;       // vehicle centre (world)
    float L, W, H;     // length, width, height
    glm::vec3 ax;      // length axis (x or z)
    glm::vec3 side;    // width axis
    float RX, RZ, RH;  // room half sizes along ax / side, room height
};

glm::mat4 frame(glm::vec3 c, glm::vec3 n, glm::vec3 up) {
    glm::vec3 z = -glm::normalize(n);
    if (std::abs(glm::dot(glm::normalize(up), z)) > 0.99f) up = std::abs(z.x) < 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 0, 1);
    glm::vec3 x = glm::normalize(glm::cross(up, z));
    glm::vec3 y = glm::cross(z, x);
    glm::mat4 m(1.f);
    m[0] = glm::vec4(x, 0); m[1] = glm::vec4(y, 0); m[2] = glm::vec4(z, 0); m[3] = glm::vec4(c, 1);
    return m;
}

void panel(Ctx& k, const std::string& name, const std::string& group, LightType t, glm::vec3 c, glm::vec3 n, glm::vec3 up,
           float w, float h, float intensity, bool visible, float kelvin = 6000.f, float soft = 0.05f) {
    StudioLight l;
    l.name = name; l.group = group; l.type = t; l.aimed = false;
    l.xform = frame(c, n, up);
    l.width = w; l.height = h; l.intensity = intensity; l.visibleToCamera = visible; l.temperature = kelvin;
    l.edgeSoftness = soft; l.target = k.c;
    k.s.lights.push_back(l);
}

void wall(Ctx& k, const std::string& name, glm::vec3 c, glm::vec3 n, glm::vec3 up, float w, float h, glm::vec3 col, float rough = 0.9f) {
    StudioLight l;
    l.name = name; l.group = "Room"; l.type = LightType::Wall; l.aimed = false;
    l.xform = frame(c, n, up);
    l.width = w; l.height = h; l.color = col; l.roughness = rough; l.target = k.c;
    k.s.lights.push_back(l);
}

void aimed(Ctx& k, const std::string& name, LightType t, float az, float el, float dist, float w, float h, float I, float roll = 0,
           float soft = 0.2f, float kelvin = 6500.f) {
    StudioLight l;
    l.name = name; l.type = t; l.azimuth = az; l.elevation = el; l.distance = dist; l.width = w; l.height = h;
    l.intensity = I; l.roll = roll; l.edgeSoftness = soft; l.temperature = kelvin; l.visibleToCamera = false;
    l.target = glm::vec3(k.c.x, k.c.y * 0.9f, k.c.z);
    l.updateXform();
    k.s.lights.push_back(l);
}

// placed around the vehicle as seen from the camera: az 0 = camera side, 90 = right of the picture, 180 = behind
StudioLight& aimedView(Ctx& k, const std::string& name, LightType t, float az, float el, float dist, float w, float h, float I, float roll,
                       float soft, float kelvin, float spread) {
    aimed(k, name, t, k.s.camera.yaw + az, el, dist, w, h, I, roll, soft, kelvin);
    StudioLight& l = k.s.lights.back();
    while (l.azimuth > 180.f) l.azimuth -= 360.f;
    while (l.azimuth < -180.f) l.azimuth += 360.f;
    l.spread = spread;
    l.updateXform();
    return l;
}

// a closed room around the vehicle (floor is the studio floor)
void room(Ctx& k, glm::vec3 wallCol, glm::vec3 ceilCol, bool ends = true) {
    glm::vec3 up(0, 1, 0);
    glm::vec3 f(k.c.x, 0, k.c.z);
    wall(k, "Wall +side", f + k.side * k.RZ + up * k.RH * 0.5f, -k.side, up, 2 * k.RX, k.RH, wallCol);
    wall(k, "Wall -side", f - k.side * k.RZ + up * k.RH * 0.5f, k.side, up, 2 * k.RX, k.RH, wallCol);
    if (ends) {
        wall(k, "Wall front", f + k.ax * k.RX + up * k.RH * 0.5f, -k.ax, up, 2 * k.RZ, k.RH, wallCol);
        wall(k, "Wall back", f - k.ax * k.RX + up * k.RH * 0.5f, k.ax, up, 2 * k.RZ, k.RH, wallCol);
    }
    wall(k, "Ceiling", f + up * k.RH, -up, k.ax, 2 * k.RX, 2 * k.RZ, ceilCol);
}

Ctx context(Scene& s) {
    glm::vec3 lo = glm::vec3(s.model.xform * glm::vec4(s.model.bmin, 1)), hi = glm::vec3(s.model.xform * glm::vec4(s.model.bmax, 1));
    glm::vec3 mn = glm::min(lo, hi), mx = glm::max(lo, hi), ext = mx - mn;
    Ctx k{s, (mn + mx) * 0.5f, 0, 0, 0, {1, 0, 0}, {0, 0, 1}, 0, 0, 0};
    if (ext.z > ext.x) { k.ax = {0, 0, 1}; k.side = {1, 0, 0}; }
    k.L = std::max(std::max(ext.x, ext.z), 0.5f);
    k.W = std::max(std::min(ext.x, ext.z), 0.3f);
    k.H = std::max(ext.y, 0.3f);
    float d = std::max(s.camera.dist, k.L * 1.5f);
    k.RX = std::max(d * 1.15f, k.L * 1.6f);
    k.RZ = std::max(d * 1.05f, k.L * 1.3f);
    k.RH = std::max(k.H * 2.6f, 3.2f);
    return k;
}
} // namespace

void buildStudio(Scene& s, int id) {
    Camera cam = s.camera;
    if (id == 0) { s.setupDefaultStudio(); s.camera = cam; s.studioName = studioNames()[0]; s.touchLights(); s.touchEnv(); s.touchMat(); return; }
    s.lights.clear();
    setStudioScenery(s, "");
    Ctx k = context(s);
    s.floor = Floor{};
    s.env = Environment{};
    s.env.topColor = s.env.horizonColor = s.env.bottomColor = glm::vec3(0);
    glm::vec3 up(0, 1, 0), f(k.c.x, 0, k.c.z);
    const float L = k.L;
    switch (id) {
    case 1: { // Black Infinity
        s.floor.color = glm::vec3(0.002f); s.floor.roughness = 0.015f; s.floor.reflectivity = 1.f; s.floor.fadeRadius = 1.4f * L;
        aimed(k, "Top Line", LightType::Strip, 0, 86, 1.2f * L + 0.8f, 0.12f * L, 1.4f * L, 14, 90, 0.2f);
        aimed(k, "Rim Left", LightType::Strip, 135, 32, 1.6f * L + 0.6f, 0.15f * L, 1.1f * L, 24, 0, 0.15f);
        aimed(k, "Rim Right", LightType::Strip, -170, 32, 1.6f * L + 0.6f, 0.15f * L, 1.1f * L, 20, 0, 0.15f);
        aimed(k, "Kicker", LightType::Softbox, 40, 8, 1.6f * L + 0.6f, 1.2f * L, 0.35f * L, 1.2f, 0, 0.7f);
        break;
    }
    case 2: { // Grey Studio
        s.env.topColor = glm::vec3(0.30f); s.env.horizonColor = glm::vec3(0.15f); s.env.bottomColor = glm::vec3(0.06f);
        s.floor.color = glm::vec3(0.09f); s.floor.roughness = 0.22f; s.floor.reflectivity = 0.5f; s.floor.fadeRadius = 2.2f * L;
        aimed(k, "Top Softbox", LightType::Softbox, -10, 78, 1.3f * L + 0.8f, 1.6f * L, 0.9f * L, 4, 0, 0.4f);
        aimed(k, "Side Softbox", LightType::Softbox, 32, 16, 1.5f * L + 0.8f, 1.8f * L, 0.6f * L, 2.5f, 0, 0.6f);
        aimed(k, "Back Softbox", LightType::Softbox, 165, 30, 1.4f * L + 0.8f, 1.2f * L, 0.7f * L, 3, 0, 0.4f);
        break;
    }
    case 3: { // White Cyclorama
        s.env.topColor = glm::vec3(0.95f); s.env.horizonColor = glm::vec3(0.88f); s.env.bottomColor = glm::vec3(0.8f);
        s.floor.color = glm::vec3(0.78f); s.floor.roughness = 0.35f; s.floor.reflectivity = 0.12f; s.floor.fadeRadius = 1000.f;
        aimed(k, "Top Softbox", LightType::Softbox, 0, 80, 1.3f * L + 0.8f, 1.8f * L, 1.0f * L, 2.5f, 0, 0.5f);
        aimed(k, "Left Softbox", LightType::Softbox, 70, 20, 1.5f * L + 0.8f, 1.2f * L, 0.8f * L, 1.5f, 0, 0.5f);
        aimed(k, "Right Softbox", LightType::Softbox, -110, 20, 1.5f * L + 0.8f, 1.2f * L, 0.8f * L, 1.5f, 0, 0.5f);
        break;
    }
    case 4: { // Grid Light Room
        room(k, glm::vec3(0.03f), glm::vec3(0.015f));
        s.floor.pattern = 2; s.floor.color = glm::vec3(0.05f); s.floor.patternColor = glm::vec3(0.08f); s.floor.patternScale = 1.5f;
        s.floor.roughness = 0.18f; s.floor.reflectivity = 0.3f; s.floor.fadeRadius = 1000.f;
        int nx = 6, nz = 4;
        float cx = 2 * k.RX / nx, cz = 2 * k.RZ / nz;
        for (int i = 0; i < nx; ++i)
            for (int j = 0; j < nz; ++j) {
                glm::vec3 p = f + k.ax * (-k.RX + cx * (i + 0.5f)) + k.side * (-k.RZ + cz * (j + 0.5f)) + up * (k.RH - 0.01f);
                panel(k, "Panel " + std::to_string(i * nz + j + 1), "Ceiling grid", LightType::Softbox, p, -up, k.ax, cx * 0.7f, cz * 0.7f, 4.f, true, 5600, 0.04f);
            }
        break;
    }
    case 5: { // Zebra Light Room
        room(k, glm::vec3(0.008f), glm::vec3(0.008f));
        s.floor.color = glm::vec3(0.01f); s.floor.roughness = 0.3f; s.floor.reflectivity = 0.35f; s.floor.fadeRadius = 1000.f;
        int n = 13;
        float sw = std::max(0.05f, L * 0.025f);
        for (int j = 0; j < n; ++j) {   // ceiling stripes along the length
            glm::vec3 p = f + k.side * (-k.RZ * 0.9f + 1.8f * k.RZ * (j + 0.5f) / n) + up * (k.RH - 0.01f);
            panel(k, "Ceiling stripe " + std::to_string(j + 1), "Ceiling stripes", LightType::Strip, p, -up, k.side, 1.8f * k.RX, sw, 14.f, true, 6500, 0.02f);
        }
        int m = 9;
        for (int sgn = -1; sgn <= 1; sgn += 2)
            for (int j = 0; j < m; ++j) {   // horizontal stripes on both long walls
                float y = 0.25f + (k.RH - 0.5f) * (j + 0.5f) / m;
                glm::vec3 p = f + k.side * ((float)sgn * (k.RZ - 0.01f)) + up * y;
                panel(k, std::string(sgn > 0 ? "Wall + stripe " : "Wall - stripe ") + std::to_string(j + 1), "Wall stripes", LightType::Strip,
                      p, -(float)sgn * k.side, up, 1.8f * k.RX, sw, 10.f, true, 6500, 0.02f);
            }
        break;
    }
    case 6: { // Wind Tunnel
        k.RX *= 1.8f;
        room(k, glm::vec3(0.06f, 0.065f, 0.075f), glm::vec3(0.05f, 0.055f, 0.06f), false);
        s.floor.pattern = 4; s.floor.color = glm::vec3(0.045f); s.floor.patternColor = glm::vec3(0.22f); s.floor.patternScale = 2.f;
        s.floor.roughness = 0.25f; s.floor.reflectivity = 0.35f; s.floor.fadeRadius = 1000.f;
        float sw = std::max(0.08f, L * 0.03f);
        for (int j = -1; j <= 1; ++j)
            panel(k, "Ceiling line " + std::to_string(j + 2), "Tunnel lights", LightType::Strip, f + k.side * (j * k.RZ * 0.45f) + up * (k.RH - 0.01f), -up,
                  k.side, 2 * k.RX, sw, 10.f, true, 6200, 0.02f);
        for (int sgn = -1; sgn <= 1; sgn += 2)
            panel(k, sgn > 0 ? "Wall line +" : "Wall line -", "Tunnel lights", LightType::Strip, f + k.side * ((float)sgn * (k.RZ - 0.01f)) + up * (k.RH * 0.8f),
                  -(float)sgn * k.side, up, 2 * k.RX, sw, 8.f, true, 6200, 0.02f);
        break;
    }
    case 7: { // Clay Model Room
        room(k, glm::vec3(0.045f), glm::vec3(0.01f));
        s.floor.pattern = 2; s.floor.color = glm::vec3(0.05f); s.floor.patternColor = glm::vec3(0.085f); s.floor.patternScale = 1.f;
        s.floor.roughness = 0.35f; s.floor.reflectivity = 0.22f; s.floor.fadeRadius = 1000.f;
        int nx = 7, nz = 3;
        float cx = 2 * k.RX * 0.85f / nx, cz = 2 * k.RZ * 0.6f / nz;
        for (int i = 0; i < nx; ++i)
            for (int j = 0; j < nz; ++j) {
                glm::vec3 p = f + k.ax * (-k.RX * 0.85f + cx * (i + 0.5f)) + k.side * (-k.RZ * 0.6f + cz * (j + 0.5f)) + up * (k.RH - 0.01f);
                panel(k, "Panel " + std::to_string(i * nz + j + 1), "Ceiling grid", LightType::Softbox, p, -up, k.ax, cx * 0.93f, cz * 0.93f, 5.f, true, 5000, 0.03f);
            }
        break;
    }
    case 8: { // Wood Model Room
        room(k, glm::vec3(0.55f, 0.52f, 0.47f), glm::vec3(0.6f, 0.58f, 0.55f));
        s.floor.pattern = 1; s.floor.color = glm::vec3(0.30f, 0.16f, 0.07f); s.floor.patternColor = glm::vec3(0.16f, 0.08f, 0.035f);
        s.floor.patternScale = 6.f; s.floor.roughness = 0.25f; s.floor.reflectivity = 0.35f; s.floor.fadeRadius = 1000.f;
        int nx = 3, nz = 2;
        for (int i = 0; i < nx; ++i)
            for (int j = 0; j < nz; ++j) {
                glm::vec3 p = f + k.ax * (-k.RX * 0.6f + 1.2f * k.RX * (i + 0.5f) / nx) + k.side * (-k.RZ * 0.5f + k.RZ * (j + 0.5f) / nz * 1.0f) +
                              up * (k.RH - 0.01f);
                panel(k, "Ceiling light " + std::to_string(i * nz + j + 1), "Ceiling lights", LightType::Softbox, p, -up, k.ax, 0.9f * L * 0.6f, 0.6f * L * 0.5f,
                      5.f, true, 4300, 0.1f);
            }
        panel(k, "Window", "Window", LightType::Softbox, f - k.side * (k.RZ - 0.02f) + up * (k.RH * 0.55f), k.side, up, 1.2f * k.RX, k.RH * 0.55f, 3.f, true, 7000, 0.15f);
        break;
    }
    case 9: { // Design Showroom
        room(k, glm::vec3(0.02f), glm::vec3(0.01f));
        s.floor.color = glm::vec3(0.003f); s.floor.roughness = 0.03f; s.floor.reflectivity = 1.f; s.floor.fadeRadius = 1000.f;
        // LED wall on the far side from the camera
        glm::vec3 cd = s.camera.position() - k.c; cd.y = 0;
        glm::vec3 back = glm::dot(cd, k.side) > 0 ? -k.side : k.side;
        panel(k, "LED Wall", "LED wall", LightType::Softbox, f + back * (k.RZ - 0.03f) + up * (k.RH * 0.45f), -back, up, 1.6f * k.RX, k.RH * 0.7f, 0.9f, true, 6800, 0.5f);
        for (int j = 0; j < 5; ++j)
            panel(k, "Ceiling line " + std::to_string(j + 1), "Ceiling lines", LightType::Strip,
                  f + k.side * (-k.RZ * 0.6f + 1.2f * k.RZ * j / 4.f) + up * (k.RH - 0.01f), -up, k.side, 1.6f * k.RX, std::max(0.06f, L * 0.02f), 12.f, true, 5600, 0.02f);
        aimed(k, "Key Softbox", LightType::Softbox, 20, 45, 1.3f * L + 0.8f, 1.4f * L, 0.7f * L, 3, 0, 0.4f);
        break;
    }
    case 10: { // Light Arches: arches of light panels across the hall, joined by bands along the walls and the ceiling
        const float u = std::max(L / 4.2f, k.H / 1.35f);            // drawn for a 4.2 m car
        const float ax = 3.75f * u, ys = 2.15f * u, yt = 2.95f * u, tx = 2.6f * u, pitch = 1.6f * u, sw = 0.30f * u, gap = 0.05f * u;
        const int arches = 5;
        const float z0 = -0.5f * pitch * (arches - 1);
        const float yb = 1.15f * u;                                  // band height on the walls
        auto at = [&](float x, float y, float z) { return f + k.ax * x + up * y + k.side * z; };
        auto lit = [&](const char* n, int i, glm::vec3 a, glm::vec3 b, glm::vec3 nrm, float w) {   // a panel from a to b
            glm::vec3 d = b - a; float len = glm::length(d);
            panel(k, std::string(n) + " " + std::to_string(i), "Light arches", LightType::Strip, (a + b) * 0.5f, nrm, d, w, len - gap, 1.25f, true, 6900, 0.04f);
            s.lights.back().openBack = true;
        };
        k.RX = std::max(k.RX, ax + 0.6f * u); k.RZ = std::max(k.RZ, 5.f * u); k.RH = std::max(k.RH, yt + 0.4f * u);
        room(k, glm::vec3(0.005f, 0.007f, 0.011f), glm::vec3(0.003f, 0.004f, 0.006f));
        int n = 0;
        for (int i = 0; i < arches; ++i) {
            float z = z0 + pitch * i;
            for (int sg = -1; sg <= 1; sg += 2) {
                float x = sg * ax;
                lit("Post", ++n, at(x, 0.02f * u, z), at(x, yb, z), -(float)sg * k.ax, sw);
                lit("Post", ++n, at(x, yb, z), at(x, ys, z), -(float)sg * k.ax, sw);
                glm::vec3 a = at(x, ys, z), b = at(sg * tx, yt, z), dn = glm::normalize(b - a);
                glm::vec3 nr = -up - dn * glm::dot(-up, dn);
                lit("Slope", ++n, a, b, glm::normalize(nr), sw);
            }
            const float xs[4] = {-tx, -0.4f * tx, 0.4f * tx, tx};
            for (int j = 0; j < 3; ++j) lit("Beam", ++n, at(xs[j], yt, z), at(xs[j + 1], yt, z), -up, sw);
            if (i + 1 < arches) for (int sg = -1; sg <= 1; sg += 2) {
                lit("Wall band", ++n, at(sg * ax, yb, z + sw * 0.5f), at(sg * ax, yb, z + pitch - sw * 0.5f), -(float)sg * k.ax, sw * 0.9f);
                lit("Ceiling band", ++n, at(sg * 0.4f * tx, yt, z + sw * 0.5f), at(sg * 0.4f * tx, yt, z + pitch - sw * 0.5f), -up, sw * 0.9f);
            }
        }
        // a long gridded bank over the car: the crisp shoulder line and the lit tiles around it
        panel(k, "Overhead bank", "Key", LightType::Softbox, at(0, yt - 0.25f * u, 0), -up, k.ax, 0.40f * u, 4.6f * u, 30.f, false, 7600, 0.1f);
        s.lights.back().spread = 95.f;
        // a faint blue glow on the far wall lifts the roof line off the black
        {
            glm::vec3 cd = s.camera.position() - k.c;
            float bk = glm::dot(cd, k.side) > 0 ? -1.f : 1.f;
            panel(k, "Wall glow", "Key", LightType::Softbox, at(0, 0.5f * k.RH, bk * (k.RZ - 0.03f)), -bk * k.side, up, 2 * k.RX, k.RH, 0.022f, true, 14000, 1.f);
            s.lights.back().openBack = true;
        }
        s.floor.pattern = 5; s.floor.color = glm::vec3(0.017f, 0.023f, 0.033f); s.floor.patternColor = glm::vec3(0.125f, 0.163f, 0.20f);
        s.floor.patternScale = 8.f / u; s.floor.roughness = 0.24f; s.floor.reflectivity = 0.8f; s.floor.fadeRadius = 1000.f;
        {
            glm::vec3 h = k.ax * (ax + 0.35f * u) + k.side * (0.5f * pitch * (arches - 1) - 0.3f * u);
            s.floor.platform = {std::abs(h.x), std::abs(h.z)};
        }
        break;
    }
    case 11: { // Warm Seamless
        s.env.topColor = glm::vec3(0.27f, 0.236f, 0.215f); s.env.horizonColor = glm::vec3(0.34f, 0.292f, 0.262f); s.env.bottomColor = glm::vec3(0.36f, 0.32f, 0.295f);
        s.floor.color = glm::vec3(0.80f, 0.725f, 0.675f); s.floor.roughness = 0.5f; s.floor.reflectivity = 0.08f; s.floor.fadeRadius = 1.15f * L;
        aimedView(k, "Overhead Bank", LightType::Softbox, 0, 84, 1.2f * L + 0.8f, 2.6f * L, 1.8f * L, 1.8f, 0, 0.7f, 5200, 180);
        aimedView(k, "Front Fill", LightType::Softbox, 25, 18, 1.7f * L + 0.8f, 1.8f * L, 0.7f * L, 0.35f, 0, 0.7f, 5000, 180);
        aimedView(k, "Back Glow", LightType::Softbox, 180, 38, 1.6f * L + 0.8f, 2.0f * L, 0.6f * L, 1.6f, 0, 0.6f, 5200, 180);
        break;
    }
    case 12: { // Light Beam
        glm::vec3 v = glm::normalize(glm::vec3(std::sin(glm::radians(s.camera.yaw)), 0, std::cos(glm::radians(s.camera.yaw))));   // to the camera
        glm::vec3 r = glm::cross(up, v);                                                                                             // picture right
        const float back = 1.9f * L;
        {   // a painted cove: the floor runs up a wide curve into the wall, no line behind the vehicle
            const float u = L / 4.7f;
            glm::mat4 X(1.f);
            X[0] = glm::vec4(r * u, 0); X[1] = glm::vec4(up * u, 0); X[2] = glm::vec4(v * u, 0); X[3] = glm::vec4(f, 1);
            setStudioScenery(s, "sweep", glm::vec4(back / u, 0.6f * 4.7f, 8.f * 4.7f, 4.4f * 4.7f), X);
        }
        s.floor.pattern = 6; s.floor.color = glm::vec3(0.12f, 0.115f, 0.11f); s.floor.patternColor = glm::vec3(0.19f, 0.18f, 0.17f);
        s.floor.patternScale = 1.f; s.floor.roughness = 0.45f; s.floor.reflectivity = 0.15f; s.floor.fadeRadius = 1000.f;
        aimedView(k, "Pool Spot", LightType::Softbox, -65, 66, 1.5f * L + 0.6f, 0.28f * L, 0.28f * L, 190, 0, 0.5f, 4900, 50);
        aimedView(k, "Top Line", LightType::Strip, 180, 74, 1.1f * L + 0.6f, 0.10f * L, 1.5f * L, 12, 90, 0.3f, 5000, 100);
        {   // the beam: a gridded spot low behind the vehicle, raking up across the backdrop
            glm::vec3 p = f - v * (back - 0.95f * L) - r * 0.45f * L + up * 0.10f * L;
            glm::vec3 to = f - v * back + r * 0.75f * L + up * 1.05f * L;
            panel(k, "Beam Spot", "Beam", LightType::Softbox, p, glm::normalize(to - p), up, 0.34f * L, 0.12f * L, 150.f, false, 6000, 0.6f);
            s.lights.back().spread = 80.f; s.lights.back().openBack = true;
        }
        break;
    }
    case 13: { // Hard Side Light
        s.floor.pattern = 6; s.floor.color = glm::vec3(0.24f, 0.235f, 0.23f); s.floor.patternColor = glm::vec3(0.36f, 0.35f, 0.34f);
        s.floor.patternScale = 1.f; s.floor.roughness = 0.5f; s.floor.reflectivity = 0.06f; s.floor.fadeRadius = 3.2f * L;
        s.env.horizonColor = glm::vec3(0.004f); s.env.topColor = glm::vec3(0.012f);
        aimedView(k, "Hard Key", LightType::Softbox, 112, 24, 2.2f * L + 0.6f, 0.16f * L, 0.16f * L, 900, 0, 0.1f, 5600, 58);
        aimedView(k, "Low Fill", LightType::Softbox, -20, 40, 1.8f * L + 0.6f, 1.4f * L, 0.7f * L, 0.12f, 0, 0.7f, 6800, 180);
        break;
    }
    case 14: { // Rim Silhouette
        s.floor.pattern = 6; s.floor.color = glm::vec3(0.12f); s.floor.patternColor = glm::vec3(0.22f);
        s.floor.patternScale = 1.f; s.floor.roughness = 0.6f; s.floor.reflectivity = 0.f; s.floor.fadeRadius = 2.6f * L;
        aimedView(k, "Rim Bar", LightType::Strip, 176, 30, 1.6f * L + 0.6f, 0.08f * L, 1.5f * L, 22, 90, 0.15f, 6500, 48);
        aimedView(k, "Back Spot Right", LightType::Softbox, 140, 26, 1.9f * L + 0.6f, 0.14f * L, 0.14f * L, 70, 0, 0.1f, 6500, 40);
        aimedView(k, "Back Spot Left", LightType::Softbox, -128, 30, 1.8f * L + 0.6f, 0.14f * L, 0.14f * L, 45, 0, 0.1f, 6500, 40);
        break;
    }
    case 15: { // Soft Backlight
        s.floor.color = glm::vec3(0.004f); s.floor.roughness = 0.4f; s.floor.reflectivity = 0.06f; s.floor.fadeRadius = 0.95f * L;
        s.env.topColor = glm::vec3(0.003f); s.env.horizonColor = glm::vec3(0.008f); s.env.bottomColor = glm::vec3(0.045f);
        glm::vec3 v = glm::normalize(glm::vec3(std::sin(glm::radians(s.camera.yaw)), 0, std::cos(glm::radians(s.camera.yaw))));
        // the lit paper: it darkens to the brightness of the floor and the floor fades into it, like a curved sweep without a corner
        panel(k, "Backlight", "Backlight", LightType::Softbox, f - v * 2.6f * L + up * 1.67f * L, v, up, 7.6f * L, 3.6f * L, 0.62f, true, 6600, 0.6f);
        s.lights.back().edgeLevel = 0.20f;
        panel(k, "Sweep", "Backlight", LightType::Softbox, f - v * 2.6f * L - up * 1.63f * L, v, up, 7.6f * L, 3.0f * L, 0.62f * 0.20f, true, 6600, 0.f);
        aimedView(k, "Top Glow", LightType::Softbox, 180, 68, 1.2f * L + 0.6f, 1.6f * L, 0.35f * L, 1.6f, 0, 0.6f, 6500, 120);
        break;
    }
    case 16: { // Aircraft Hangar: the jet stands behind the car as seen from the camera (front, rear or side view)
        const float u = L / 4.7f;
        glm::vec3 n = std::abs(k.ax.x) > 0.5f ? -k.ax : k.ax, z = glm::cross(n, up);   // 4D CASE cars point to -X; cars along Z to +Z
        glm::vec3 cd = s.camera.position() - f; cd.y = 0;
        cd = glm::length(cd) > 1e-4f ? glm::normalize(cd) : k.side;
        const float along = glm::dot(cd, n), sgn = glm::dot(cd, z) < 0 ? -1.f : 1.f;
        const int view = along > 0.8f ? 0 : (along < -0.8f ? 1 : 2);          // front, rear, side
        const glm::vec4 prm = view == 0 ? glm::vec4(-6.f, 0, -1, 0) : (view == 1 ? glm::vec4(14.5f, 0, 1, 0) : glm::vec4(-15.f, -sgn * 13.f, -sgn, 0));
        glm::mat4 X(1.f);
        X[0] = glm::vec4(n * u, 0); X[1] = glm::vec4(up * u, 0); X[2] = glm::vec4(z * u, 0); X[3] = glm::vec4(f, 1);
        setStudioScenery(s, "hangar", prm, X);
        const glm::mat4 J = X * hangarJetFrame(prm);
        auto at = [&](float x, float y, float zz) { return glm::vec3(X * glm::vec4(x, y, zz, 1)); };
        auto jet = [&](float st, float y, float zz) { return glm::vec3(J * glm::vec4(40.f - st, y, zz, 1)); };
        auto lit = [&](const char* name, const char* grp, glm::vec3 c, glm::vec3 d, glm::vec3 uu, float w, float h, float I, float K, glm::vec3 tint, float spread, bool vis = false, float soft = 0.4f) {
            panel(k, name, grp, LightType::Softbox, c, glm::normalize(d), uu, w * u, h * u, I, vis, K, soft);
            s.lights.back().color = tint; s.lights.back().spread = spread; s.lights.back().openBack = true; s.lights.back().edgeLevel = 0.f;
        };
        const glm::vec3 teal(0.37f, 0.90f, 0.94f), cyan(0.50f, 0.93f, 1.f);
        for (int e = 0; e < 4; ++e)
            lit("Engine glow", "Engines", glm::vec3(J * glm::vec4(hangarNozzle(e), 1)), -n, up, 1.0f, 1.0f, 22.f, 6500, glm::vec3(1.f, 0.012f, 0.012f), 180, false, 0.5f);
        // under the jet: two cold floods on its belly, one behind the main gear and one towards the nose
        lit("Belly flood", "Jet", jet(43.f, 0.9f, 0), up, n, 2.2f, 3.0f, 120.f, 9000, cyan, 120);
        lit("Nose flood", "Jet", jet(26.f, 0.5f, 0), up + n * 0.35f, n, 1.4f, 4.0f, 34.f, 8000, cyan, 130);
        for (int e = -1; e <= 1; e += 2) lit("Wing flood", "Jet", jet(47.f, 0.5f, e * 8.5f), up, n, 1.6f, 1.6f, 60.f, 9000, cyan, 130);
        // the hall itself: a weak teal wash from the roof
        lit("Hall wash", "Hall", at(prm.x * 0.6f, 9.0f, 0), -up, n, 40.f, 60.f, 0.28f, 7600, teal, 180, false, 0.6f);
        lit("Roof wash", "Hall", at(prm.x + 7.f, 8.6f, prm.y * 0.3f), up, n, 50.f, 40.f, 0.55f, 7600, teal, 180, false, 0.3f);
        for (int e = -1; e <= 1; e += 2) {
            lit(e < 0 ? "Wall wash -" : "Wall wash +", "Hall", at(prm.x + 7.f, 6.0f, prm.y * 0.3f + e * 24.f), z * (float)e, up, 76.f, 6.f, 1.5f, 7600, teal, 180, false, 0.3f);
            lit(e < 0 ? "End wash -" : "End wash +", "Hall", at(prm.x + 7.f + e * 34.f, 6.0f, prm.y * 0.3f), n * (float)e, up, 56.f, 6.f, 1.5f, 7600, teal, 180, false, 0.3f);
        }
        if (view == 2) {
            aimedView(k, "Hard Key", LightType::Softbox, -78, 21, 2.7f * L, 0.14f * L, 0.14f * L, 1700, 0, 0.1f, 6800, 70);
            s.lights.back().openBack = true;
        }
        lit("Overhead bank", "Key", at(0, view == 2 ? 4.6f : 3.6f, 0), -up, n, 1.5f, 4.6f, view == 2 ? 1.3f : 6.5f, 6900, glm::vec3(0.86f, 0.97f, 1.f), 110);
        aimedView(k, "Low Fill", LightType::Softbox, view == 2 ? 40.f : -28.f, 14, 1.9f * L, 0.9f * L, 0.5f * L, view == 2 ? 0.35f : 1.5f, 0, 0.7f, 7600, 120);
        s.lights.back().openBack = true;
        s.floor.pattern = 2; s.floor.color = glm::vec3(0.052f, 0.058f, 0.062f); s.floor.patternColor = glm::vec3(0.15f, 0.165f, 0.172f);
        s.floor.patternScale = 0.55f / u; s.floor.roughness = 0.13f; s.floor.reflectivity = 0.8f; s.floor.fadeRadius = 1000.f;
        break;
    }
    case 17: { // Race Garage: the roller door stands behind the vehicle as seen from the camera, square to it
        const float u = L / 4.7f;
        glm::vec3 cd = s.camera.position() - f; const float cy = cd.y / u; cd.y = 0;
        glm::vec3 x = std::abs(glm::dot(cd, k.ax)) >= std::abs(glm::dot(cd, k.side)) ? k.ax : k.side;
        if (glm::dot(cd, x) < 0) x = -x;
        const glm::vec3 z = glm::cross(x, up);
        // the room is as large as the camera needs: it always stands inside
        const float cx = glm::dot(cd, x) / u, cz = glm::dot(cd, z) / u;
        const float F = std::max(8.f, cx + 1.2f), zp = std::max(5.0f, cz + 1.f), zm = std::max(4.6f, -cz + 1.f), H = std::clamp(cy + 0.80f, 3.35f, 7.f);
        glm::mat4 X(1.f);
        X[0] = glm::vec4(x * u, 0); X[1] = glm::vec4(up * u, 0); X[2] = glm::vec4(z * u, 0); X[3] = glm::vec4(f, 1);
        setStudioScenery(s, "garage", glm::vec4(F, zp, zm, H), X);
        auto at = [&](float a, float b, float c) { return glm::vec3(X * glm::vec4(a, b, c, 1)); };
        auto lit = [&](const char* name, glm::vec3 c, glm::vec3 d, glm::vec3 uu, float w, float h, float I, float K, float spread, float soft) {
            panel(k, name, "Garage", LightType::Softbox, c, glm::normalize(d), uu, w * u, h * u, I, false, K, soft);
            s.lights.back().spread = spread; s.lights.back().openBack = true; s.lights.back().edgeLevel = 0.f;
        };
        const float ly = std::min(H - 0.60f, 3.2f);
        lit("Overhead Softbox", at(0.6f, ly, 0.25f), -up + x * 0.10f, x, 2.3f, 4.2f, 3.4f, 6400, 130, 0.5f);
        lit("Front Softbox", at(std::min(F - 0.8f, 5.6f), ly - 0.1f, 1.9f), glm::vec3(f + up * 0.5f * u) - at(std::min(F - 0.8f, 5.6f), ly - 0.1f, 1.9f), up, 1.6f, 1.0f, std::abs(glm::dot(x, k.ax)) > 0.5f ? 3.6f : 9.f, 6400, 110, 0.6f);   // more on a flank than on a nose
        lit("Door Wash", at(-2.9f, H - 0.75f, 0.f), -x - up * 0.55f, up, 6.0f, 0.4f, 3.6f, 6300, 150, 0.6f);
        lit("Ceiling Wash", at(-0.8f, 1.9f, 0.f), up - x * 0.25f, x, 4.0f, 6.0f, 0.75f, 6300, 180, 0.6f);
        s.env.horizonColor = glm::vec3(0.002f); s.env.topColor = glm::vec3(0.003f);
        s.floor.pattern = 0; s.floor.color = glm::vec3(0.140f, 0.163f, 0.182f);
        // painted concrete that has seen some work: wiped patches and fine scratches (scaled for a full size car)
        for (LayerKind kind : {LayerKind::Scratches, LayerKind::Smudges}) {
            MaterialLayer l = makeLayer(kind); l.group = "studio"; l.amount = 0.5f; l.coverage = 0.4f; l.scale *= 2.f * u;
            s.floor.layers.push_back(l);
        }
        s.floor.roughness = 0.20f; s.floor.reflectivity = 0.45f; s.floor.fadeRadius = 1000.f;
        break;
    }
    case 18: { // Blue Vignette
        glm::vec3 v = glm::normalize(glm::vec3(std::sin(glm::radians(s.camera.yaw)), 0, std::cos(glm::radians(s.camera.yaw))));
        s.floor.pattern = 6; s.floor.color = glm::vec3(0.105f, 0.115f, 0.128f); s.floor.patternColor = glm::vec3(0.165f, 0.177f, 0.193f);
        s.floor.patternScale = 1.f; s.floor.roughness = 0.45f; s.floor.reflectivity = 0.05f; s.floor.fadeRadius = 1.15f * L;
        s.env.topColor = glm::vec3(0.0015f, 0.002f, 0.003f); s.env.horizonColor = glm::vec3(0.002f, 0.003f, 0.0045f); s.env.bottomColor = glm::vec3(0.003f, 0.004f, 0.006f);
        // one tall backdrop, brightest behind the vehicle; it runs on below the floor, which fades into it
        panel(k, "Blue Backdrop", "Backdrop", LightType::Softbox, f - v * 2.7f * L + up * 0.15f * L, v, up, 6.4f * L, 4.8f * L, 0.034f, true, 6500, 1.f);
        s.lights.back().color = glm::vec3(0.50f, 0.71f, 1.f); s.lights.back().edgeLevel = 0.f;
        aimedView(k, "Overhead Softbox", LightType::Softbox, 0, 80, 0.75f * L + 0.6f, 1.5f * L, 0.75f * L, 2.0f, 0, 0.5f, 6700, 110);
        aimedView(k, "Rear Line", LightType::Strip, 180, 52, 1.1f * L + 0.6f, 0.10f * L, 1.3f * L, 5.f, 90, 0.3f, 7000, 90);
        aimedView(k, "Low Fill", LightType::Softbox, 0, 28, 1.9f * L + 0.6f, 1.3f * L, 0.6f * L, 0.45f, 0, 0.7f, 7200, 180);
        break;
    }
    default: break;
    }
    s.camera = cam;
    s.studioName = studioNames()[std::clamp(id, 0, (int)studioNames().size() - 1)];
    s.touchLights(); s.touchEnv(); s.touchMat();
}

} // namespace cr
