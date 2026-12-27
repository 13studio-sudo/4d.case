// Local JSON-RPC API (like 4D CASE's): newline-delimited JSON-RPC 2.0 over TCP on 127.0.0.1:<port>.
// Network threads only queue requests; every command runs on the UI / GL thread in pumpApi().
// python/mcp/case4dr_mcp.py turns it into an MCP server for Claude.
#include "scene/Layers.h"
#include "App.h"
#include "io/SceneFile.h"
#include "util/Utf8.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <nlohmann/json.hpp>
#include "stb_image_write.h"
#include <atomic>
#include <condition_variable>
#include <ctime>
#include <deque>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <mutex>
#include <thread>

namespace fs = std::filesystem;
using nlohmann::json;
namespace cr {

struct App::ApiState {
    SOCKET listener = INVALID_SOCKET;
    std::thread acceptThread;
    std::atomic<bool> stop{false};
    std::atomic<int> clients{0};
    struct Request { json id; std::string method; json params; std::shared_ptr<std::promise<std::string>> reply; };
    std::mutex mu;
    std::deque<Request> queue;
    std::vector<std::thread> clientThreads;
    std::vector<SOCKET> clientSockets;
    struct Deferred { Request req; double deadline; int samples; std::string path; };
    std::vector<Deferred> deferred;
    std::string lastCommand;
};

static std::string rpcResult(const json& id, const json& result) { return json{{"jsonrpc", "2.0"}, {"id", id}, {"result", result}}.dump(-1, ' ', false, json::error_handler_t::replace) + "\n"; }
static std::string rpcError(const json& id, int code, const std::string& msg) {
    return json{{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", msg}}}}.dump(-1, ' ', false, json::error_handler_t::replace) + "\n";
}

int App::apiClients() const { return api_ ? api_->clients.load() : 0; }

void App::startApi() {
    stopApi();
    WSADATA w;
    if (WSAStartup(MAKEWORD(2, 2), &w) != 0) { log("API: WSAStartup failed", 2); return; }
    auto st = std::make_shared<ApiState>();
    st->listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons((u_short)ui.mcpPort);
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    BOOL excl = TRUE;
    setsockopt(st->listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&excl, sizeof excl);
    if (bind(st->listener, (sockaddr*)&a, sizeof a) != 0 || listen(st->listener, SOMAXCONN) != 0) {
        log("API: port " + std::to_string(ui.mcpPort) + " is busy (another 4D CASE RENDERING running?). MCP is off.", 1);
        closesocket(st->listener);
        return;
    }
    api_ = st;
    ApiState* S = st.get();
    st->acceptThread = std::thread([S]() {
        while (!S->stop) {
            fd_set fs; FD_ZERO(&fs); FD_SET(S->listener, &fs);
            timeval tv{0, 200000};
            if (select(0, &fs, nullptr, nullptr, &tv) <= 0) continue;
            SOCKET c = accept(S->listener, nullptr, nullptr);
            if (c == INVALID_SOCKET) continue;
            ++S->clients;
            std::lock_guard<std::mutex> l(S->mu);
            S->clientSockets.push_back(c);
            S->clientThreads.emplace_back([S, c]() {
                std::string buf;
                char chunk[8192];
                while (!S->stop) {
                    int n = recv(c, chunk, sizeof chunk, 0);
                    if (n <= 0) break;
                    buf.append(chunk, n);
                    size_t pos;
                    while ((pos = buf.find('\n')) != std::string::npos) {
                        std::string line = buf.substr(0, pos);
                        buf.erase(0, pos + 1);
                        if (line.find_first_not_of(" \r\t") == std::string::npos) continue;
                        std::string out;
                        try {
                            json req = json::parse(line);
                            ApiState::Request r;
                            r.id = req.value("id", json());
                            r.method = req.value("method", std::string());
                            r.params = req.contains("params") && req["params"].is_object() ? req["params"] : json::object();
                            r.reply = std::make_shared<std::promise<std::string>>();
                            auto fut = r.reply->get_future();
                            { std::lock_guard<std::mutex> l2(S->mu); S->queue.push_back(r); }
                            auto st = std::future_status::timeout;
                            for (int k = 0; k < 3000 && !S->stop && st != std::future_status::ready; ++k) st = fut.wait_for(std::chrono::milliseconds(200));   // ends when the app closes
                            if (st == std::future_status::ready) out = fut.get();
                            else out = rpcError(r.id, -32000, "timed out");
                        } catch (std::exception& e) { out = rpcError(json(), -32700, std::string("parse error: ") + e.what()); }
                        send(c, out.data(), (int)out.size(), 0);
                    }
                }
                closesocket(c);
                --S->clients;
            });
        }
    });
    log("API / MCP listening on 127.0.0.1:" + std::to_string(ui.mcpPort));
}

void App::stopApi() {
    if (!api_) return;
    api_->stop = true;
    closesocket(api_->listener);
    if (api_->acceptThread.joinable()) api_->acceptThread.join();
    {
        std::lock_guard<std::mutex> l(api_->mu);
        for (SOCKET c : api_->clientSockets) ::shutdown(c, SD_BOTH);
        for (auto& q : api_->queue) q.reply->set_value(rpcError(q.id, -32000, "4D CASE RENDERING is closing"));
        api_->queue.clear();
        for (auto& d : api_->deferred) d.req.reply->set_value(rpcError(d.req.id, -32000, "closing"));
        api_->deferred.clear();
    }
    for (auto& t : api_->clientThreads) if (t.joinable()) t.join();
    api_.reset();
    WSACleanup();
}

// ------------------------------------------------------------------ helpers for the commands
static glm::vec3 srgbHexToLinear(const std::string& h) {
    std::string s = h[0] == '#' ? h.substr(1) : h;
    unsigned v = (unsigned)std::stoul(s, nullptr, 16);
    glm::vec3 c(((v >> 16) & 255) / 255.f, ((v >> 8) & 255) / 255.f, (v & 255) / 255.f);
    return glm::pow(c, glm::vec3(2.2f));
}
// colours: [r, g, b] linear 0..1, or "#RRGGBB" (sRGB, like a colour picker)
static glm::vec3 jcolor(const json& j) {
    if (j.is_string()) return srgbHexToLinear(j.get<std::string>());
    if (j.is_array() && j.size() >= 3) return {j[0].get<float>(), j[1].get<float>(), j[2].get<float>()};
    if (j.is_number()) { float f = j.get<float>(); return glm::vec3(f); }
    throw std::runtime_error("color must be [r,g,b] (linear 0..1) or \"#RRGGBB\"");
}

// layers of a material or the floor: "layers" replaces the stack, "add_layer", "update_layer", "remove_layer" change it
static void editLayers(std::vector<MaterialLayer>& v, const json& p) {
    auto fix = [](json l) { if (l.contains("color")) { glm::vec3 c = jcolor(l["color"]); l["color"] = {c.x, c.y, c.z}; } return l; };
    if (p.contains("layers")) { json a = json::array(); for (auto& l : p["layers"]) a.push_back(fix(l)); v = layersFromJson(a); }
    if (p.contains("add_layer")) { auto n = layersFromJson(json::array({fix(p["add_layer"])})); v.insert(v.end(), n.begin(), n.end()); }
    if (p.contains("update_layer")) { int i = p["update_layer"].at("index"); if (i < 0 || i >= (int)v.size()) throw std::runtime_error("no such layer"); applyLayerJson(v[i], fix(p["update_layer"])); }
    if (p.contains("remove_layer")) { int i = p["remove_layer"]; if (i < 0 || i >= (int)v.size()) throw std::runtime_error("no such layer"); v.erase(v.begin() + i); }
}
static glm::vec3 jvec(const json& j) {
    if (j.is_array() && j.size() >= 3) return {j[0].get<float>(), j[1].get<float>(), j[2].get<float>()};
    if (j.is_object()) return {j.value("x", 0.f), j.value("y", 0.f), j.value("z", 0.f)};
    throw std::runtime_error("vector must be [x,y,z]");
}
static json vj(glm::vec3 v) { return {std::round(v.x * 1000) / 1000, std::round(v.y * 1000) / 1000, std::round(v.z * 1000) / 1000}; }
static std::string lower(std::string s) { for (auto& c : s) c = (char)std::tolower((unsigned char)c); return s; }
static const char* typeName(LightType t) {
    switch (t) { case LightType::Softbox: return "softbox"; case LightType::Strip: return "strip"; case LightType::Board: return "board";
                 case LightType::Flag: return "flag"; default: return "wall"; }
}
static LightType typeFrom(const std::string& s) {
    std::string t = lower(s);
    if (t == "strip" || t == "strip light") return LightType::Strip;
    if (t == "board" || t == "reflector" || t == "reflection board" || t == "bounce") return LightType::Board;
    if (t == "flag" || t == "black flag" || t == "negative") return LightType::Flag;
    if (t == "wall" || t == "panel") return LightType::Wall;
    return LightType::Softbox;
}

static json lightJson(const StudioLight& l, int i) {
    json j = {{"index", i}, {"name", l.name}, {"type", typeName(l.type)}, {"enabled", l.enabled}, {"group", l.group},
              {"aimed", l.aimed}, {"width", l.width}, {"height", l.height}, {"position", vj(l.position())},
              {"facing", vj(-glm::normalize(glm::vec3(l.xform[2])))}};
    if (l.aimed) { j["azimuth"] = l.azimuth; j["elevation"] = l.elevation; j["distance"] = l.distance; j["roll"] = l.roll; j["target"] = vj(l.target); }
    if (l.emits()) { j["intensity"] = l.intensity; j["temperature"] = l.temperature; j["softness"] = l.edgeSoftness; j["edge_brightness"] = l.edgeLevel; j["beam_angle"] = l.spread;
                     j["visible_to_camera"] = l.visibleToCamera; j["two_sided"] = l.twoSided; j["tint"] = vj(l.color); }
    else { j["color"] = vj(l.color); j["roughness"] = l.roughness; }
    return j;
}

static void applyLightParams(StudioLight& l, const json& p) {
    if (p.contains("name")) l.name = p["name"];
    if (p.contains("type")) l.type = typeFrom(p["type"]);
    if (p.contains("enabled")) l.enabled = p["enabled"];
    if (p.contains("group")) l.group = p["group"];
    if (p.contains("width")) l.width = p["width"];
    if (p.contains("height")) l.height = p["height"];
    if (p.contains("intensity")) l.intensity = p["intensity"];
    if (p.contains("temperature")) l.temperature = p["temperature"];
    if (p.contains("softness")) l.edgeSoftness = p["softness"];
    if (p.contains("edge_brightness")) l.edgeLevel = glm::clamp(p["edge_brightness"].get<float>(), 0.f, 1.f);
    if (p.contains("beam_angle")) l.spread = std::clamp(p["beam_angle"].get<float>(), 1.f, 180.f);
    if (p.contains("visible_to_camera")) l.visibleToCamera = p["visible_to_camera"];
    if (p.contains("two_sided")) l.twoSided = p["two_sided"];
    if (p.contains("color")) l.color = jcolor(p["color"]);
    if (p.contains("tint")) l.color = jcolor(p["tint"]);
    if (p.contains("roughness")) l.roughness = p["roughness"];
    bool aimedChange = false;
    for (const char* k : {"azimuth", "elevation", "distance", "roll"}) if (p.contains(k)) aimedChange = true;
    if (p.contains("target")) { l.target = jvec(p["target"]); aimedChange = true; }
    if (p.contains("azimuth")) l.azimuth = p["azimuth"];
    if (p.contains("elevation")) l.elevation = p["elevation"];
    if (p.contains("distance")) l.distance = p["distance"];
    if (p.contains("roll")) l.roll = p["roll"];
    if (aimedChange) l.aimed = true;
    if (p.contains("position")) {
        // free placement: position, facing direction (or a point to face)
        glm::vec3 pos = jvec(p["position"]);
        glm::vec3 dir = -glm::normalize(glm::vec3(l.xform[2]));
        if (p.contains("look_at")) dir = glm::normalize(jvec(p["look_at"]) - pos);
        else if (p.contains("facing")) dir = glm::normalize(jvec(p["facing"]));
        glm::vec3 up = std::abs(dir.y) > 0.98f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
        glm::mat4 m = glm::inverse(glm::lookAt(pos, pos + dir, up));
        l.xform = m; l.aimed = false;
    }
    if (l.aimed) l.updateXform();
}

// ------------------------------------------------------------------ the command table
void App::pumpApi() {
    if (!api_) return;
    std::deque<ApiState::Request> work;
    { std::lock_guard<std::mutex> l(api_->mu); work.swap(api_->queue); }
    if (work.empty() && api_->deferred.empty()) return;

    auto findLight = [&](const json& p) -> int {
        if (p.contains("index")) { int i = p["index"]; if (i >= 0 && i < (int)scene.lights.size()) return i; }
        std::string n = lower(p.value("light", p.value("name", std::string())));
        for (size_t i = 0; i < scene.lights.size(); ++i) if (lower(scene.lights[i].name) == n) return (int)i;
        throw std::runtime_error("no light named '" + n + "' (light.list shows them)");
    };
    auto findPart = [&](const std::string& name) -> int {
        std::string n = lower(name);
        for (size_t i = 0; i < scene.model.parts.size(); ++i) if (lower(scene.model.parts[i].name) == n) return (int)i;
        for (size_t i = 0; i < scene.model.parts.size(); ++i) if (lower(scene.model.parts[i].name).find(n) != std::string::npos) return (int)i;
        throw std::runtime_error("no part matching '" + name + "' (part.list shows them)");
    };
    auto vehicle = [&]() {
        glm::vec3 lo = glm::vec3(scene.model.xform * glm::vec4(scene.model.bmin, 1)), hi = glm::vec3(scene.model.xform * glm::vec4(scene.model.bmax, 1));
        glm::vec3 mn = glm::min(lo, hi), mx = glm::max(lo, hi);
        return json{{"centre", vj((mn + mx) * 0.5f)}, {"size", vj(mx - mn)}, {"min", vj(mn)}, {"max", vj(mx)}};
    };
    auto camJson = [&]() {
        auto& c = scene.camera;
        return json{{"yaw", c.yaw}, {"pitch", c.pitch}, {"distance", c.dist}, {"target", vj(c.target)}, {"focal_length_mm", c.focalLength},
                    {"position", vj(c.position())}, {"dof", c.dof}, {"fstop", c.fStop}, {"focus_distance", c.focusDist}};
    };
    auto envJson = [&]() {
        auto& e = scene.env; auto& f = scene.floor;
        const char* bg[] = {"gradient", "color", "hdri"};
        const char* pats[] = {"plain", "wood", "concrete", "grid", "turntable", "tiles", "rough concrete"};
        return json{{"studio", scene.studioName}, {"brightness", e.lightScale}, {"warmth", e.warmth},
                    {"gradient", {{"top", vj(e.topColor)}, {"horizon", vj(e.horizonColor)}, {"bottom", vj(e.bottomColor)}, {"intensity", e.intensity}}},
                    {"background", bg[std::clamp(e.bgMode, 0, 2)]}, {"background_color", vj(e.bgColor)},
                    {"haze", e.haze}, {"haze_variation", e.hazeVariation}, {"floating_dust", e.motes}, {"dust_size_mm", e.moteSize},
                    {"hdri", e.hdriPath}, {"hdri_rotation", e.hdriRotation}, {"hdri_intensity", e.hdriIntensity},
                    {"floor", {{"enabled", f.enabled}, {"color", vj(f.color)}, {"reflection", f.reflectivity}, {"blur", f.roughness},
                               {"fade_radius", f.fadeRadius}, {"pattern", pats[std::clamp(f.pattern, 0, 6)]}, {"platform", {f.platform.x * 2, f.platform.y * 2}}, {"layers", layersToJson(f.layers)}}},
                    {"image", {{"exposure", scene.settings.exposure}, {"tonemap", scene.settings.tonemap}, {"contrast", scene.settings.contrast},
                               {"saturation", scene.settings.saturation}, {"glow", scene.settings.glow}, {"vignette", scene.settings.vignette}, {"grain", scene.settings.grain},
                               {"fringe", scene.settings.fringe}, {"white_balance", scene.settings.whiteBalance}}}};
    };
    auto saveViewport = [&](const std::string& reqPath) -> json {
        RenderTarget& t = vpFull;
        if (!t.display) throw std::runtime_error("viewport not ready");
        std::vector<uint8_t> px((size_t)t.w * t.h * 4);
        glGetTextureImage(t.display, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)px.size(), px.data());
        std::string path = reqPath.empty() ? u8str(u8path(dataDir("api")) / ("viewport_" + timestamp() + ".png")) : c4dfolder::target(reqPath);
        std::error_code ec; fs::create_directories(u8path(path).parent_path(), ec);
        // keep it reasonable for a vision model: at most 1600 px wide
        int w = t.w, h = t.h;
        std::vector<uint8_t> out = px;
        if (w > 1600) {
            int f = (w + 1599) / 1600, nw = w / f, nh = h / f;
            out.assign((size_t)nw * nh * 4, 0);
            for (int y = 0; y < nh; ++y) for (int x = 0; x < nw; ++x) for (int c = 0; c < 4; ++c) {
                int acc = 0;
                for (int yy = 0; yy < f; ++yy) for (int xx = 0; xx < f; ++xx) acc += px[((size_t)(y * f + yy) * w + (x * f + xx)) * 4 + c];
                out[((size_t)y * nw + x) * 4 + c] = (uint8_t)(acc / (f * f));
            }
            w = nw; h = nh;
        }
        if (!stbi_write_png(path.c_str(), w, h, 4, out.data(), w * 4)) throw std::runtime_error("could not write " + path);
        return json{{"path", path}, {"width", w}, {"height", h}, {"samples", t.spp}, {"denoised", t.hasDenoised}};
    };

    using Fn = std::function<json(const json&)>;
    static std::map<std::string, std::pair<std::string, Fn>>* tablePtr = nullptr;
    std::map<std::string, std::pair<std::string, Fn>> T;
    auto def = [&](const char* name, const char* doc, Fn f) { T[name] = {doc, f}; };
    def("app.status", "version, scene, studio, counts, viewport samples", [&](const json&) {
        return json{{"app", "4D CASE RENDERING"}, {"version", CR_VERSION}, {"scene", scene.name}, {"studio", scene.studioName},
                    {"parts", scene.model.parts.size()}, {"lights", scene.lights.size()}, {"materials", scene.materials.size()},
                    {"samples", vpFull.spp}, {"rendering_job", job.running()}, {"importing", importRunning}, {"gpu", (const char*)glGetString(GL_RENDERER)}};
    });
    def("help", "every command and what it takes", [&](const json&) {
        json h = json::object();
        for (auto& [k, v] : *tablePtr) h[k] = v.first;
        return h;
    });
    def("scene.get", "everything about the studio: vehicle box, camera, environment, lights, parts with materials", [&](const json&) {
        json lights = json::array();
        for (size_t i = 0; i < scene.lights.size(); ++i) lights.push_back(lightJson(scene.lights[i], (int)i));
        json parts = json::array();
        for (auto& p : scene.model.parts)
            parts.push_back({{"name", p.name}, {"visible", p.visible}, {"material", scene.materials[std::clamp(p.material, 0, (int)scene.materials.size() - 1)]->name}});
        return json{{"units", "meters, Y up; the vehicle stands on the floor (y = 0)"}, {"vehicle", vehicle()}, {"camera", camJson()},
                    {"environment", envJson()}, {"lights", lights}, {"parts", parts}};
    });
    // ---- studios
    def("studio.list", "built-in and saved studios", [&](const json&) {
        json mine = json::array();
        for (auto& f : userStudios()) mine.push_back(u8str(u8path(f).stem()));
        json b = json::array();
        for (size_t i = 0; i < studioNames().size(); ++i) b.push_back({{"name", studioNames()[i]}, {"about", studioDescriptions()[i]}});
        return json{{"builtin", b}, {"mine", mine}};
    });
    def("studio.set", "{name} built-in studio (or index): replaces lights, walls, floor and background", [&](const json& p) {
        int idx = -1;
        if (p.contains("index")) idx = p["index"];
        std::string n = lower(p.value("name", std::string()));
        for (size_t i = 0; i < studioNames().size() && idx < 0; ++i) if (lower(studioNames()[i]) == n) idx = (int)i;
        if (idx < 0) for (auto& f : userStudios()) if (lower(u8str(u8path(f).stem())) == n) { loadStudioFile(f); return envJson(); }
        if (idx < 0 || idx >= (int)studioNames().size()) throw std::runtime_error("unknown studio; studio.list shows them");
        applyStudioPreset(idx);
        return envJson();
    });
    def("studio.empty", "remove every light / board / wall and darken the background (start a studio from scratch)", [&](const json&) {
        pushUndo();
        scene.lights.clear();
        scene.env.topColor = scene.env.horizonColor = scene.env.bottomColor = glm::vec3(0);
        scene.env.hdriPath.clear(); scene.env.bgMode = 0;
        scene.studioName = "Custom";
        scene.touchLights(); scene.touchEnv(); scene.touchMat(); markDirty();
        return envJson();
    });
    def("studio.save", "{name} save to My studios", [&](const json& p) {
        std::string n = p.value("name", scene.studioName);
        std::string path = c4dfolder::target(u8str(u8path(dataDir("studios")) / u8path(n + ".4dcrstudio")));
        if (!saveStudioFile(path)) throw std::runtime_error("could not save");
        scene.studioName = n;
        return json{{"path", path}};
    });
    def("studio.load", "{name or path}", [&](const json& p) {
        std::string path = p.value("path", std::string());
        if (path.empty()) for (auto& f : userStudios()) if (u8str(u8path(f).stem()) == p.value("name", std::string())) { path = f; break; }
        if (!loadStudioFile(path)) throw std::runtime_error("could not load " + path);
        return envJson();
    });
    def("studio.export", "{path} write a .4dcrstudio file", [&](const json& p) {
        const std::string path = c4dfolder::target(p.at("path"));
        if (!saveStudioFile(path)) throw std::runtime_error("could not write");
        return json{{"path", path}};
    });
    def("studio.rotate", "{degrees} turn all lights / walls around the vehicle", [&](const json& p) { pushUndo(); rotateStudio(p.value("degrees", 15.f)); return envJson(); });
    // ---- lights
    def("light.list", "all lights, boards, flags and walls", [&](const json&) {
        json a = json::array();
        for (size_t i = 0; i < scene.lights.size(); ++i) a.push_back(lightJson(scene.lights[i], (int)i));
        return a;
    });
    def("light.add", "{type: softbox|strip|board|flag|wall, name, azimuth, elevation, distance (aimed at the vehicle), or position + look_at|facing; "
                     "width, height, intensity, temperature, softness, edge_brightness 0..1, tint|color, visible_to_camera, two_sided, group}", [&](const json& p) {
        pushUndo();
        StudioLight l;
        l.type = typeFrom(p.value("type", std::string("softbox")));
        auto v = vehicle();
        glm::vec3 c = jvec(v["centre"]), size = jvec(v["size"]);
        float L = std::max(std::max(size.x, size.z), 0.5f);
        l.target = glm::vec3(c.x, c.y * 0.9f, c.z);
        l.name = p.value("name", std::string(typeName(l.type)) + " " + std::to_string(scene.lights.size() + 1));
        l.azimuth = 30; l.elevation = 35; l.distance = 1.4f * L + 0.6f;
        l.width = l.type == LightType::Strip ? 0.2f * L : 1.2f * L; l.height = l.type == LightType::Strip ? 1.0f * L : 0.7f * L;
        l.intensity = l.type == LightType::Strip ? 14.f : 6.f;
        l.color = l.type == LightType::Board ? glm::vec3(0.9f) : glm::vec3(1);
        l.visibleToCamera = false;
        l.updateXform();
        applyLightParams(l, p);
        scene.lights.push_back(l);
        scene.touchLights(); scene.touchMat(); markDirty();
        return lightJson(scene.lights.back(), (int)scene.lights.size() - 1);
    });
    def("light.update", "{light: name (or index), any light.add field}", [&](const json& p) {
        int i = findLight(p);
        pushUndo();
        json q = p; q.erase("light"); q.erase("index");
        if (q.contains("new_name")) { q["name"] = q["new_name"]; q.erase("new_name"); } else q.erase("name");
        applyLightParams(scene.lights[i], q);
        scene.touchLights(); scene.touchMat(); markDirty();
        return lightJson(scene.lights[i], i);
    });
    def("light.delete", "{light: name (or index)}", [&](const json& p) {
        int i = findLight(p);
        pushUndo();
        scene.lights.erase(scene.lights.begin() + i);
        scene.touchLights(); scene.touchMat(); markDirty();
        if (sel.kind == Selection::Light) sel = {};
        return json{{"deleted", i}};
    });
    // ---- environment / floor / image
    def("env.set", "{brightness, warmth, top, horizon, bottom (colors), intensity, background: gradient|color|hdri, background_color, "
                   "hdri (path or \"\"), hdri_rotation, hdri_intensity, haze 0..40 (1 thin, 5 stage smoke), haze_variation 0..1, floating_dust 0..1, dust_size_mm}", [&](const json& p) {
        pushUndo();
        auto& e = scene.env;
        if (p.contains("brightness")) e.lightScale = p["brightness"];
        if (p.contains("warmth")) e.warmth = p["warmth"];
        if (p.contains("top")) e.topColor = jcolor(p["top"]);
        if (p.contains("horizon")) e.horizonColor = jcolor(p["horizon"]);
        if (p.contains("bottom")) e.bottomColor = jcolor(p["bottom"]);
        if (p.contains("intensity")) e.intensity = p["intensity"];
        if (p.contains("background")) { std::string b = lower(p["background"]); e.bgMode = b == "color" || b == "colour" ? 1 : (b == "hdri" ? 2 : 0); }
        if (p.contains("background_color")) e.bgColor = jcolor(p["background_color"]);
        if (p.contains("hdri")) e.hdriPath = p["hdri"];
        if (p.contains("hdri_rotation")) e.hdriRotation = p["hdri_rotation"];
        if (p.contains("hdri_intensity")) e.hdriIntensity = p["hdri_intensity"];
        if (p.contains("haze")) e.haze = std::clamp(p["haze"].get<float>(), 0.f, 100.f);
        if (p.contains("haze_variation")) e.hazeVariation = std::clamp(p["haze_variation"].get<float>(), 0.f, 1.f);
        if (p.contains("floating_dust")) e.motes = std::clamp(p["floating_dust"].get<float>(), 0.f, 1.f);
        if (p.contains("dust_size_mm")) e.moteSize = std::clamp(p["dust_size_mm"].get<float>(), 0.05f, 10.f);
        scene.touchEnv(); scene.touchLights(); markDirty();
        return envJson();
    });
    def("floor.set", "{enabled, color, reflection 0..1, blur 0..0.6, fade_radius (m), pattern: plain|wood|concrete|grid|turntable|tiles|rough concrete, pattern_color, pattern_scale, platform [x, z] (m, tiles only: polished concrete around it, [0,0] = none), layers [ {kind, ...} ] (like material.edit)}", [&](const json& p) {
        pushUndo();
        auto& f = scene.floor;
        if (p.contains("enabled")) f.enabled = p["enabled"];
        if (p.contains("color")) f.color = jcolor(p["color"]);
        if (p.contains("reflection")) f.reflectivity = p["reflection"];
        if (p.contains("blur")) f.roughness = p["blur"];
        if (p.contains("fade_radius")) f.fadeRadius = p["fade_radius"];
        if (p.contains("pattern")) {
            std::string s = lower(p["pattern"]);
            f.pattern = s == "wood" ? 1 : s == "concrete" ? 2 : s == "grid" ? 3 : s == "turntable" ? 4 : s == "tiles" ? 5 : s == "rough concrete" ? 6 : 0;
        }
        if (p.contains("pattern_color")) f.patternColor = jcolor(p["pattern_color"]);
        editLayers(f.layers, p);
        if (p.contains("pattern_scale")) f.patternScale = p["pattern_scale"];
        if (p.contains("platform")) f.platform = {std::max(0.f, p["platform"].at(0).get<float>()) * 0.5f, std::max(0.f, p["platform"].at(1).get<float>()) * 0.5f};
        scene.touchMat(); scene.touchLights(); markDirty();
        return envJson();
    });
    def("image.set", "{exposure (EV), tonemap: linear|aces|agx|soft, contrast, saturation, bounces, denoise, look: clean|photo|film|night race, glow, vignette, grain, fringe 0..1, white_balance -1..1}", [&](const json& p) {
        auto& r = scene.settings;
        if (p.contains("look")) {
            std::string l = lower(p["look"]); int id = -1;
            for (size_t i = 0; i < lookNames().size(); ++i) if (lower(lookNames()[i]).find(l) != std::string::npos) { id = (int)i; break; }
            if (id < 0) throw std::runtime_error("unknown look '" + l + "': clean, photo, film, night race");
            applyLook(r, id);
        }
        for (auto& [k, v] : std::initializer_list<std::pair<const char*, float*>>{{"glow", &r.glow}, {"vignette", &r.vignette}, {"grain", &r.grain}, {"fringe", &r.fringe}})
            if (p.contains(k)) *v = std::clamp(p[k].get<float>(), 0.f, 1.f);
        if (p.contains("white_balance")) r.whiteBalance = std::clamp(p["white_balance"].get<float>(), -1.f, 1.f);
        if (p.contains("exposure")) r.exposure = p["exposure"];
        if (p.contains("tonemap")) { std::string t = lower(p["tonemap"]); r.tonemap = t == "linear" ? 0 : t == "agx" ? 2 : t == "soft" ? 3 : 1; }
        if (p.contains("contrast")) r.contrast = p["contrast"];
        if (p.contains("saturation")) r.saturation = p["saturation"];
        if (p.contains("bounces")) { r.maxBounces = p["bounces"]; scene.touchCam(); }
        if (p.contains("denoise")) r.denoise = p["denoise"];
        markDirty();
        return envJson()["image"];
    });
    // ---- camera
    def("camera.get", "orbit camera", [&](const json&) { return camJson(); });
    def("camera.set", "{yaw, pitch, distance, target [x,y,z], focal_length_mm, dof, fstop, focus_distance}", [&](const json& p) {
        pushUndo();
        auto& c = scene.camera;
        if (p.contains("yaw")) c.yaw = p["yaw"];
        if (p.contains("pitch")) c.pitch = p["pitch"];
        if (p.contains("distance")) c.dist = p["distance"];
        if (p.contains("target")) c.target = jvec(p["target"]);
        if (p.contains("focal_length_mm")) c.focalLength = p["focal_length_mm"];
        if (p.contains("dof")) c.dof = p["dof"];
        if (p.contains("fstop")) c.fStop = p["fstop"];
        if (p.contains("focus_distance")) c.focusDist = p["focus_distance"];
        scene.touchCam(); markDirty();
        return camJson();
    });
    def("camera.fit", "frame the vehicle", [&](const json&) { fitView(); return camJson(); });
    def("camera.view", "{name: front|back|left|right|top|home or a saved view}", [&](const json& p) {
        std::string n = lower(p.value("name", std::string("home")));
        const char* std6[] = {"front", "back", "left", "right", "top", "home"};
        for (int i = 0; i < 6; ++i) if (n == std6[i]) { setStandardView(i); return camJson(); }
        for (auto& v : scene.views) if (lower(v.name) == n) { pushUndo(); scene.camera = v.cam; scene.touchCam(); return camJson(); }
        throw std::runtime_error("unknown view");
    });
    def("camera.save_view", "{name}", [&](const json& p) {
        pushUndo();
        scene.views.push_back({p.value("name", "View " + std::to_string(scene.views.size() + 1)), scene.camera});
        markDirty();
        return json{{"views", scene.views.size()}};
    });
    // ---- parts and materials
    def("part.list", "parts with their materials", [&](const json&) {
        json a = json::array();
        for (auto& p : scene.model.parts)
            a.push_back({{"name", p.name}, {"visible", p.visible}, {"triangles", p.triCount()}, {"material", scene.materials[std::clamp(p.material, 0, (int)scene.materials.size() - 1)]->name}});
        return a;
    });
    def("part.show", "{part, visible}", [&](const json& p) {
        int i = findPart(p.at("part"));
        pushUndo();
        scene.model.parts[i].visible = p.value("visible", true);
        scene.touchXform(); markDirty();
        return json{{"part", scene.model.parts[i].name}, {"visible", scene.model.parts[i].visible}};
    });
    // many parts at once, for films in which a vehicle builds itself: position and visibility of every part by its number in part.list
    def("part.pose", "{poses:[[number, visible 0|1, x, y, z (m, model space), rx, ry, rz (degrees, about the part's own center), scale, cx, cy, cz (another center to turn about)]], home: true puts all parts back first}", [&](const json& p) {
        auto& P = scene.model.parts;
        scene.anchorDecals();
        if (p.value("home", false)) for (auto& q : P) q.xform = glm::mat4(1.f);
        int n = 0;
        if (p.contains("poses")) for (auto& e : p["poses"]) {
            size_t i = e.at(0).get<size_t>();
            if (i >= P.size()) throw std::runtime_error("no part number " + std::to_string(i));
            Part& q = P[i]; q.visible = e.at(1).get<int>() != 0; ++n;
            if (e.size() < 5) { q.xform = glm::mat4(1.f); continue; }
            auto v = [&](size_t k, float d) { return e.size() > k ? e.at(k).get<float>() : d; };
            glm::vec3 c = (q.bmin + q.bmax) * 0.5f;
            if (e.size() > 11) c = glm::vec3(v(9, 0), v(10, 0), v(11, 0));      // several parts that turn as one: their common centre
            glm::mat4 m = glm::translate(glm::mat4(1.f), glm::vec3(v(2, 0), v(3, 0), v(4, 0)) + c);
            m = glm::rotate(m, glm::radians(v(6, 0)), glm::vec3(0, 1, 0)); m = glm::rotate(m, glm::radians(v(5, 0)), glm::vec3(1, 0, 0)); m = glm::rotate(m, glm::radians(v(7, 0)), glm::vec3(0, 0, 1));
            q.xform = glm::translate(glm::scale(m, glm::vec3(v(8, 1))), -c);
        }
        scene.touchXform(); markDirty();
        return json{{"parts", n}};
    });
    def("part.boxes", "outer box of every part in model space: [[xmin, ymin, zmin, xmax, ymax, zmax], ..] in the order of part.list", [&](const json&) {
        json a = json::array();
        for (auto& q : scene.model.parts) a.push_back({q.bmin.x, q.bmin.y, q.bmin.z, q.bmax.x, q.bmax.y, q.bmax.z});
        return a;
    });
    def("material.list", "{category?} library material names", [&](const json& p) {
        std::string cat = lower(p.value("category", std::string()));
        json a = json::array();
        for (auto& m : library.items) if (cat.empty() || lower(m->category) == cat) a.push_back({{"name", m->name}, {"category", m->category}});
        return a;
    });
    def("material.assign", "{material: library or scene material name, part: name | parts: [names] | all: true}", [&](const json& p) {
        std::string mn = lower(p.at("material"));
        std::shared_ptr<Material> m;
        for (auto& x : library.items) if (lower(x->name) == mn) m = x;
        if (!m) for (auto& x : scene.materials) if (lower(x->name) == mn) m = x;
        if (!m) for (auto& x : library.items) if (lower(x->name).find(mn) != std::string::npos) { m = x; break; }
        if (!m) throw std::runtime_error("no material '" + mn + "'; material.list shows them");
        std::vector<int> targets;
        if (p.value("all", false)) for (size_t i = 0; i < scene.model.parts.size(); ++i) targets.push_back((int)i);
        if (p.contains("part")) targets.push_back(findPart(p["part"]));
        if (p.contains("parts")) for (auto& n : p["parts"]) targets.push_back(findPart(n));
        if (targets.empty()) throw std::runtime_error("give part, parts or all");
        for (int i : targets) assignMaterial(i, *m);
        return json{{"material", m->name}, {"parts", targets.size()}};
    });
    def("material.edit", "{part (edits that part's material) or material (scene material name); base_color, metallic, roughness, clearcoat, "
                         "clearcoat_roughness, flakes, flake_color, texture_scale (2 = half as large), spokes {count, angle (deg), radius (m)} (milled metal on a wheel: brushed along every spoke; count 0 = off), transmission, emission, emission_strength, opacity, layers [..] (replaces the stack, first = on the surface), add_layer {..}, "
                         "update_layer {index, ..}, remove_layer index. A layer: {kind: dust|mud|scratches|swirl marks|orange peel|stone chips|edge wear|smudges|streaks|"
                         "water drops|wet film|paint / rust|texture, amount, coverage 0..1, scale, height, color, roughness, metallic, up, low, crevice, edge 0..1 (where; all 0 = "
                         "everywhere), low_height (m), breakup, direction (deg), seed, tex_color, tex_roughness, tex_normal (paths), tex_scale (tiles per metre)}}", [&](const json& p) {
        std::shared_ptr<Material> m;
        if (p.contains("part")) m = scene.materials[scene.model.parts[findPart(p["part"])].material];
        else { std::string n = lower(p.at("material")); for (auto& x : scene.materials) if (lower(x->name) == n) m = x; }
        if (!m) throw std::runtime_error("material not found in the scene");
        pushUndo();
        if (p.contains("base_color")) m->baseColor = jcolor(p["base_color"]);
        if (p.contains("metallic")) m->metallic = p["metallic"];
        if (p.contains("roughness")) m->roughness = p["roughness"];
        if (p.contains("clearcoat")) m->clearcoat = p["clearcoat"];
        if (p.contains("clearcoat_roughness")) m->clearcoatRoughness = p["clearcoat_roughness"];
        if (p.contains("flakes")) m->flakeAmount = p["flakes"];
        if (p.contains("flake_color")) m->flakeColor = jcolor(p["flake_color"]);
        if (p.contains("texture_scale")) m->texScale = std::clamp(p["texture_scale"].get<float>(), 0.01f, 100.f);
        if (p.contains("spokes")) {
            const json& w = p["spokes"]; const float count = w.value("count", 0.f);
            const bool on = count > 1.5f && count < 100.f;
            m->flakeScale = on ? count : 3000.f;
            if (on) m->flakeColor = glm::vec3(glm::radians(w.value("angle", 0.f)), w.value("radius", 0.05f), 0.f);
        }
        if (p.contains("transmission")) m->transmission = p["transmission"];
        if (p.contains("emission")) m->emission = jcolor(p["emission"]);
        if (p.contains("emission_strength")) m->emissionStrength = p["emission_strength"];
        if (p.contains("opacity")) m->opacity = p["opacity"];
        editLayers(m->layers, p);
        m->previewDirty = true;
        scene.touchMat(); markDirty();
        return materialToJson(*m);
    });
    def("vehicle.condition", "{condition: perfect|showroom|road dust|24 h race|rally mud|rain|barn find|preserved racer, strength 0..2 (1), floor: true} a matching stack of layers on every material", [&](const json& p) {
        std::string n = lower(p.at("condition")); int id = -1;
        for (size_t i = 0; i < conditionNames().size(); ++i) if (lower(conditionNames()[i]).find(n) != std::string::npos) { id = (int)i; break; }
        if (id < 0) throw std::runtime_error("unknown condition '" + n + "'");
        setCondition(id, p.value("strength", 1.f), p.value("floor", true));
        json mats = json::array();
        for (auto& m : scene.materials) mats.push_back({{"material", m->name}, {"layers", m->layers.size()}});
        return json{{"condition", conditionNames()[id]}, {"materials", mats}, {"floor_layers", scene.floor.layers.size()}};
    });
    // ---- stickers
    auto decalJson = [&](const Decal& d, int i) {
        glm::vec3 wp = glm::vec3(scene.model.xform * glm::vec4(d.pos, 1));
        return json{{"index", i}, {"name", d.name}, {"image", d.image}, {"part", d.part >= 0 && d.part < (int)scene.model.parts.size() ? scene.model.parts[d.part].name : "(any)"},
                    {"position", vj(wp)}, {"width", d.width}, {"height", d.height}, {"rotation", d.rotation}, {"opacity", d.opacity},
                    {"roughness", d.roughness}, {"metallic", d.metallic}, {"tint", vj(d.tint)}, {"visible", d.visible},
                    {"flip_x", d.flipX}, {"flip_y", d.flipY}, {"depth", d.depth}};
    };
    auto findDecal = [&](const json& p) -> int {
        if (p.contains("index")) { int i = p["index"]; if (i >= 0 && i < (int)scene.decals.size()) return i; }
        std::string n = lower(p.value("sticker", p.value("name", std::string())));
        for (size_t i = 0; i < scene.decals.size(); ++i) if (lower(scene.decals[i].name) == n) return (int)i;
        throw std::runtime_error("no sticker named '" + n + "' (decal.list shows them)");
    };
    // snap a model-space point onto the surface by shooting along -normal from just outside
    auto snap = [&](glm::vec3 pm, glm::vec3 nm, PickResult& r) {
        glm::vec3 nw = glm::normalize(glm::mat3(scene.model.xform) * nm);
        glm::vec3 pw = glm::vec3(scene.model.xform * glm::vec4(pm, 1));
        return pickRay(pw + nw * 0.25f, -nw, r) && r.kind == 1;
    };
    auto applyDecalParams = [&](Decal& d, const json& p) {
        if (p.contains("new_name")) d.name = p["new_name"];
        if (p.contains("image")) { d.image = p["image"]; d.aspect = tracer.imageAspect(d.image); }
        if (p.contains("width")) { d.width = p["width"]; if (d.keepAspect && !p.contains("height")) d.height = d.width / std::max(d.aspect, 0.01f); }
        if (p.contains("height")) { d.height = p["height"]; if (d.keepAspect && !p.contains("width")) d.width = d.height * d.aspect; }
        if (p.contains("rotation")) d.rotation = p["rotation"];
        if (p.contains("opacity")) d.opacity = p["opacity"];
        if (p.contains("transparency")) d.opacity = 1.f - p["transparency"].get<float>();
        if (p.contains("roughness")) d.roughness = p["roughness"];
        if (p.contains("metallic")) d.metallic = p["metallic"];
        if (p.contains("tint")) d.tint = jcolor(p["tint"]);
        if (p.contains("visible")) d.visible = p["visible"];
        if (p.contains("flip_x")) d.flipX = p["flip_x"];
        if (p.contains("flip_y")) d.flipY = p["flip_y"];
        if (p.contains("depth")) d.depth = p["depth"];
        if (p.contains("slide")) {   // [du, dv] metres along the sticker's right / up, then back onto the surface
            glm::vec3 u, v, n; d.axes(u, v, n);
            glm::vec3 q = d.pos + u * p["slide"].at(0).get<float>() + v * p["slide"].at(1).get<float>();
            PickResult r;
            if (snap(q, n, r) && (d.part < 0 || r.id == d.part)) { d.pos = r.modelPos; d.normal = glm::normalize(r.modelNormal); }
            else d.pos = q;
        }
    };
    def("decal.list", "stickers", [&](const json&) {
        scene.anchorDecals();
        for (int i = 0; i < (int)scene.decals.size(); ++i) settleSticker(i);
        json a = json::array();
        for (size_t i = 0; i < scene.decals.size(); ++i) a.push_back(decalJson(scene.decals[i], (int)i));
        return a;
    });
    def("decal.add", "{image (png path), part (name), from: camera|+x|-x|+y|-y|+z|-z (direction it is projected from, default camera), "
                     "at [x,y,z] world point to aim at (default the part center), width, height, rotation, opacity, roughness, metallic, tint, name, any_part}",
        [&](const json& p) {
        std::string img = p.at("image");
        int part = p.contains("part") ? findPart(p["part"]) : -1;
        glm::vec3 aim;
        if (p.contains("at")) aim = jvec(p["at"]);
        else if (part >= 0) { auto& pt = scene.model.parts[part]; aim = glm::vec3(scene.model.xform * pt.xform * glm::vec4((pt.bmin + pt.bmax) * 0.5f, 1)); }
        else aim = jvec(vehicle()["centre"]);
        std::string from = lower(p.value("from", std::string("camera")));
        glm::vec3 dir;
        if (from == "+x") dir = {-1, 0, 0}; else if (from == "-x") dir = {1, 0, 0};
        else if (from == "+y" || from == "top") dir = {0, -1, 0}; else if (from == "-y") dir = {0, 1, 0};
        else if (from == "+z") dir = {0, 0, -1}; else if (from == "-z") dir = {0, 0, 1};
        else dir = glm::normalize(aim - scene.camera.position());
        auto v = vehicle();
        float L = glm::length(jvec(v["size"])) + 1.f;
        PickResult r;
        if (!pickRay(aim - dir * L, dir, r) || r.kind != 1)
            throw std::runtime_error("the ray did not hit the vehicle (hit kind " + std::to_string(r.kind) + ", t " + std::to_string(r.t) + "); try another 'from' or 'at'");
        if (part >= 0 && r.id != part && !p.contains("at")) {
            // the centre is hidden (e.g. a tyre's centre is the hub): search the part's outline for a visible spot
            auto& pt = scene.model.parts[part];
            glm::vec3 half = (pt.bmax - pt.bmin) * 0.5f;
            glm::vec3 a1 = glm::normalize(glm::cross(dir, std::abs(dir.y) > 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0)));
            glm::vec3 a2 = glm::cross(dir, a1);
            float rad = std::max({half.x, half.y, half.z});
            bool found = false;
            for (float k : {0.25f, 0.5f, 0.7f, 0.85f, 0.95f}) {
                for (int ang = 0; ang < 12 && !found; ++ang) {
                    float t = ang * 0.5236f;
                    glm::vec3 q = aim + (a1 * std::cos(t) + a2 * std::sin(t)) * (rad * k);
                    PickResult r2;
                    if (pickRay(q - dir * L, dir, r2) && r2.kind == 1 && r2.id == part) { r = r2; found = true; }
                }
                if (found) break;
            }
            if (!found) throw std::runtime_error("that part is hidden from that direction; try another 'from'");
        }
        pushUndo();
        Decal d;
        d.image = img; d.name = p.value("name", u8str(u8path(img).stem()));
        d.part = p.value("any_part", false) ? -1 : r.id;
        d.pos = r.modelPos; d.normal = glm::normalize(r.modelNormal);
        glm::mat3 inv = glm::inverse(glm::mat3(scene.model.xform));
        glm::vec3 up = inv * glm::vec3(0, 1, 0);
        if (std::abs(glm::dot(glm::normalize(up), d.normal)) > 0.9f) up = inv * glm::vec3(1, 0, 0);
        d.up = glm::normalize(up);
        glm::vec3 ext = scene.model.bmax - scene.model.bmin;
        float VL = std::max({ext.x, ext.y, ext.z, 0.2f});
        d.aspect = tracer.imageAspect(img);
        d.width = 0.18f * VL; d.height = d.width / std::max(d.aspect, 0.05f);
        d.depth = std::max(0.01f, 0.03f * VL);
        applyDecalParams(d, p);
        scene.decals.push_back(d); scene.anchorDecals();
        sel = {Selection::Decal, (int)scene.decals.size() - 1};   // shows the sticker gizmo in the viewport
        scene.touchDecals(); markDirty();
        return decalJson(scene.decals.back(), (int)scene.decals.size() - 1);
    });
    def("decal.update", "{sticker: name (or index), width, height, rotation, opacity | transparency, roughness, metallic, tint, visible, "
                        "flip_x, flip_y, depth, slide [du, dv] meters, image, new_name}", [&](const json& p) {
        int i = findDecal(p);
        pushUndo(); scene.anchorDecals(); settleSticker(i);
        applyDecalParams(scene.decals[i], p);
        scene.touchDecals(); markDirty();
        return decalJson(scene.decals[i], i);
    });
    def("decal.delete", "{sticker: name (or index)}", [&](const json& p) { int i = findDecal(p); deleteSticker(i); return json{{"deleted", i}}; });
    // ---- sticker grabber (reference photo -> cut-out PNGs -> placed stickers)
    auto refPreview = [&]() -> json {
        if (grab.ref.empty()) throw std::runtime_error("no reference photo: reference.set {path} first (or drop it into the STICKER GRABBER)");
        // a preview at most 1600 px wide; all box coordinates are in this preview's pixels
        int f = std::max(1, (grab.ref.w + 1599) / 1600);
        Image pv; pv.w = grab.ref.w / f; pv.h = grab.ref.h / f; pv.px.resize((size_t)pv.w * pv.h * 4);
        for (int y = 0; y < pv.h; ++y) for (int x = 0; x < pv.w; ++x) {
            int acc[4] = {0, 0, 0, 0};
            for (int yy = 0; yy < f; ++yy) for (int xx = 0; xx < f; ++xx) { const uint8_t* q = grab.ref.at(x * f + xx, y * f + yy); for (int c = 0; c < 4; ++c) acc[c] += q[c]; }
            uint8_t* p = pv.at(x, y); for (int c = 0; c < 4; ++c) p[c] = (uint8_t)(acc[c] / (f * f));
        }
        grab.previewScale = (float)f;
        std::string path = u8str(u8path(dataDir("api")) / "reference_preview.png");
        std::error_code ec; fs::create_directories(u8path(path).parent_path(), ec);
        savePng(path, pv);
        return json{{"path", grab.refPath}, {"preview", path}, {"width", pv.w}, {"height", pv.h},
                    {"note", "box coordinates are pixels of this preview image: [x0, y0, x1, y1], origin top-left"}};
    };
    auto boxFrom = [&](const json& b) {
        if (!b.is_array() || b.size() != 4) throw std::runtime_error("box must be [x0, y0, x1, y1] in preview pixels");
        float s = grab.previewScale;
        return glm::ivec4((int)(b[0].get<float>() * s), (int)(b[1].get<float>() * s), (int)(b[2].get<float>() * s), (int)(b[3].get<float>() * s));
    };
    def("reference.set", "{path} reference photo of a livery (also opens the STICKER GRABBER)", [&](const json& p) {
        if (!loadReference(p.at("path"))) throw std::runtime_error("could not read the image");
        return refPreview();
    });
    def("reference.get", "the current reference photo (preview path and size)", [&](const json&) { return refPreview(); });
    def("stickers.grab", "{stickers: [{name, box [x0,y0,x1,y1] preview px, background: auto|none|#RRGGBB, tolerance 0.02..0.6, split, part}], "
                         "clear} cut stickers out of the reference photo -> transparent PNGs (+ a numbered contact sheet)", [&](const json& p) {
        if (grab.ref.empty()) throw std::runtime_error("no reference photo (reference.set)");
        if (grab.previewScale <= 0) grab.previewScale = 1;
        if (p.value("clear", false)) { for (auto& it : grab.items) if (it.tex) glDeleteTextures(1, &it.tex); grab.items.clear(); }
        json made = json::array();
        std::vector<Image> sheet;
        for (auto& s : p.at("stickers")) {
            GrabItem base;
            base.name = s.value("name", "Sticker " + std::to_string(grab.items.size() + 1));
            base.box = boxFrom(s.at("box"));
            std::string bg = lower(s.value("background", std::string("auto")));
            if (bg == "none") base.opt.background = 2;
            else if (bg != "auto" && !bg.empty()) { base.opt.background = 1; base.opt.bgColor = glm::pow(jcolor(s["background"]), glm::vec3(1.f / 2.2f)); }
            base.opt.tolerance = s.value("tolerance", base.opt.tolerance);
            base.part = s.value("part", std::string());
            processGrabItem(base);
            std::vector<GrabItem> pieces;
            if (s.value("split", false)) {
                int k = 0;
                for (auto& [img, b] : splitPieces(base.cut, std::max(30, base.cut.w * base.cut.h / 400))) {
                    GrabItem it = base;
                    it.tex = 0;
                    it.name = base.name + " " + std::to_string(++k);
                    it.cut = img;
                    it.trimmed = glm::ivec4(base.trimmed.x + b.x, base.trimmed.y + b.y, base.trimmed.x + b.z, base.trimmed.y + b.w);
                    it.box = it.trimmed;
                    pieces.push_back(it);
                }
                if (base.tex) glDeleteTextures(1, &base.tex);
            } else pieces.push_back(base);
            for (auto& it : pieces) {
                it.dirty = false;
                std::string path = saveGrabItem(it);
                if (!it.tex) { processGrabItem(it); if (s.value("split", false)) {} }
                grab.items.push_back(it);
                sheet.push_back(it.cut);
                glm::vec3 rc = glm::pow(it.removed, glm::vec3(2.2f));
                made.push_back({{"index", grab.items.size() - 1}, {"name", it.name}, {"png", path}, {"size_px", {it.cut.w, it.cut.h}},
                                {"removed_paint", vj(rc)}});
            }
        }
        showGrabber = true;
        std::string sheetPath = u8str(u8path(dataDir("api")) / "stickers_sheet.png");
        savePng(sheetPath, contactSheet(sheet));
        return json{{"stickers", made}, {"sheet", sheetPath}};
    });
    def("stickers.list", "stickers grabbed from the reference so far", [&](const json&) {
        json a = json::array();
        for (size_t i = 0; i < grab.items.size(); ++i) a.push_back({{"index", i}, {"name", grab.items[i].name}, {"png", grab.items[i].png}});
        return a;
    });
    def("stickers.place", "{vehicle_box [x0,y0,x1,y1] preview px (front-most to rear-most, top to ground), "
                          "side: +z|-z|+x|-x|top (which side the photo shows), flip (the photo's vehicle faces the other way), "
                          "mirror (also on the other side), items: [indices or names] (default all)} put grabbed stickers where they are in the photo",
        [&](const json& p) {
        if (p.contains("vehicle_box")) { grab.vehicleBox = boxFrom(p["vehicle_box"]); grab.hasVehicleBox = true; }
        std::string sd = lower(p.value("side", std::string("+z")));
        grab.side = sd == "-z" ? 1 : sd == "+x" ? 2 : sd == "-x" ? 3 : sd == "top" ? 4 : 0;
        grab.flip = p.value("flip", false);
        grab.mirror = p.value("mirror", false);
        std::vector<int> items;
        for (auto& v : p.value("items", json::array())) {
            if (v.is_number()) items.push_back(v);
            else for (size_t i = 0; i < grab.items.size(); ++i) if (lower(grab.items[i].name) == lower(v.get<std::string>())) items.push_back((int)i);
        }
        std::string rep;
        int n = placeGrabbed(items, rep);
        if (n == 0 && !grab.hasVehicleBox) throw std::runtime_error(rep);
        return json{{"placed", n}, {"report", rep}};
    });
    // ---- viewport / renders / files
    def("viewport.screenshot", "{samples (wait until this many, default 64), path?} PNG of the viewport (max 1600 px wide)", [&](const json&) -> json {
        throw std::runtime_error("deferred");
    });
    auto pictureSize = [](int w, int h, int samples) {
        if (w < 16 || h < 16 || w > 16384 || h > 16384 || (double)w * h > 134e6) throw std::runtime_error("width and height: 16 to 16384 pixels, 134 megapixels at most");
        if (samples < 1 || samples > 1000000) throw std::runtime_error("samples: 1 to 1000000");
    };
    def("render.still", "{path, width, height, samples, format: png|jpg|hdr} starts a hi-res render (render.status to follow)", [&](const json& p) {
        if (importRunning) throw std::runtime_error("a model import is still running (app.status: importing). Start the picture when it is in the scene.");
        StillSettings st = still;
        st.width = p.value("width", 1920); st.height = p.value("height", 1080); st.samples = p.value("samples", 256); pictureSize(st.width, st.height, st.samples);
        std::string f = lower(p.value("format", std::string("png")));
        st.format = f == "jpg" || f == "jpeg" ? 1 : f == "hdr" ? 2 : 0;
        st.outPath = c4dfolder::target(p.value("path", u8str(u8path(renderFolder()) / ("api_" + timestamp()))));
        std::string err;
        if (!job.startStill(scene, st, err)) throw std::runtime_error(err);
        openRender(0);
        return json{{"started", true}, {"path", st.outPath}};
    });
    def("render.status", "progress of the running render (real-time engine or Blender Cycles)", [&](const json&) {
        return json{{"running", job.running()}, {"pending", job.pending()}, {"error", job.error()}, {"timing", job.timing_}, {"progress", job.progress()}, {"status", job.status()}, {"output", job.lastOutput()},
                    {"cycles_running", blender.running()}, {"cycles_progress", blender.progress()}, {"cycles_status", blender.status()},
                    {"cycles_output", blender.output()}, {"cycles_ok", blender.succeeded()}};
    });
    def("render.cancel", "stop the running render (real-time engine or Blender Cycles); its picture is not kept", [&](const json&) {
        const bool a = job.running(), b = blender.running();
        if (a) job.cancel(scene);
        if (b) blender.cancel();
        return json{{"stopped", a || b}};
    });
    def("render.cycles", "{path, width, height, samples} final render in Blender Cycles (render.status to follow)", [&](const json& p) {
        BlenderSettings b = blenderSet;
        b.width = p.value("width", 1920); b.height = p.value("height", 1080); b.samples = p.value("samples", 256); pictureSize(b.width, b.height, b.samples);
        b.outPath = c4dfolder::target(p.value("path", u8str(u8path(renderFolder()) / ("cycles_" + timestamp() + ".png"))));
        std::string err;
        if (!blender.start(scene, b, rootDir, err)) throw std::runtime_error(err);
        return json{{"started", true}, {"path", b.outPath}};
    });
    def("model.import", "{path, units: auto|mm|cm|m|inch, up: auto|z|y, quality: 0..2, replace: true}", [&](const json& p) {
        ImportOptions o;
        std::string u = lower(p.value("units", std::string("auto")));
        o.units = u == "mm" ? 1 : u == "cm" ? 2 : u == "m" ? 3 : u == "inch" ? 4 : 0;
        std::string up = lower(p.value("up", std::string("auto")));
        o.upAxis = up == "z" ? 1 : up == "y" ? 2 : 0;
        o.quality = p.value("quality", 1);
        importModelAsync(p.at("path"), o, p.value("replace", true));
        return json{{"started", true}};
    });
    def("scene.save", "{path?}", [&](const json& p) {
        std::string path = p.value("path", scene.filePath);
        if (!path.empty()) path = c4dfolder::target(path);
        std::string err;
        if (path.empty() || !cr::saveScene(path, scene, err)) throw std::runtime_error(err.empty() ? "give a path" : err);
        scene.filePath = path;
        return json{{"path", path}};
    });
    def("scene.open", "{path}", [&](const json& p) { if (!openScene(p.at("path"))) throw std::runtime_error("could not open"); return json{{"scene", scene.name}}; });
    def("undo", "undo the last change", [&](const json&) { undo(); return json{{"ok", true}}; });
    def("redo", "redo", [&](const json&) { redo(); return json{{"ok", true}}; });
    tablePtr = &T;

    // run the queued commands
    for (auto& r : work) {
        api_->lastCommand = r.method;
        if (r.method == "viewport.screenshot") {
            try {
                const int want = std::clamp(r.params.value("samples", 64), 1, 100000);
                api_->deferred.push_back({r, glfwGetTime() + std::clamp(r.params.value("timeout", 40.0), 0.0, 600.0), want, r.params.value("path", std::string())});
            } catch (std::exception& e) { r.reply->set_value(rpcError(r.id, -32602, e.what())); continue; }
            vpFull.reset();   // fresh image from the current state
            ++generation; nextDenoiseAt = 8;
            continue;
        }
        auto it = T.find(r.method);
        // MCP panel: every call, newest first
        ApiCall rec;
        {
            time_t tt = time(nullptr);
            tm lt{};
            localtime_s(&lt, &tt);
            char tb[16];
            strftime(tb, sizeof tb, "%H:%M:%S", &lt);
            rec.time = tb;
            rec.method = r.method;
            rec.args = r.params.dump();
            if (rec.args.size() > 240) rec.args = rec.args.substr(0, 240) + "...";
        }
        double t0 = glfwGetTime();
        auto record = [&](bool ok, const std::string& err) {
            rec.ok = ok;
            rec.error = err;
            rec.ms = (int)((glfwGetTime() - t0) * 1000);
            apiCalls.push_front(rec);
            if (apiCalls.size() > 60) apiCalls.pop_back();
        };
        if (it == T.end()) { r.reply->set_value(rpcError(r.id, -32601, "unknown method '" + r.method + "' (help lists them)")); record(false, "unknown method"); continue; }
        // a running picture reads the scene as it is: a change now would end up as a ghost in it
        auto ends = [&](const char* e) { std::string_view m = r.method, x = e; return m.size() >= x.size() && m.substr(m.size() - x.size()) == x; };
        const bool harmless = r.method == "app.status" || r.method == "help" || r.method.rfind("render.", 0) == 0 || ends(".get") || ends(".list") || r.method == "part.boxes" || r.method == "viewport.screenshot" ||
                              r.method == "scene.save" || r.method == "studio.save" || r.method == "studio.export" || r.method == "model.import";      // an import is put in when the picture is done
        if (job.running() && !harmless) {
            const std::string e = r.method + " was refused: a render is running (render.status). Try again when it is finished.";
            r.reply->set_value(rpcError(r.id, -32001, e)); record(false, e); continue;
        }
        try {
            json res = it->second.second(r.params);
            r.reply->set_value(rpcResult(r.id, res));
            record(true, "");
            if (r.method != "app.status" && r.method != "help" && r.method.find(".get") == std::string::npos && r.method.find(".list") == std::string::npos)
                log("Claude / API: " + r.method);
        } catch (std::exception& e) {
            // "[json.exception.out_of_range.403] key 'path' not found" -> "'path' is missing (help shows what a command takes)"
            std::string t = e.what();
            if (t.rfind("[json.exception.", 0) == 0) {
                if (size_t k = t.find("] "); k != std::string::npos) t = t.substr(k + 2);
                if (size_t a = t.find("key '"), b = t.find("' not found"); a == 0 && b != std::string::npos) t = t.substr(4, b - 3) + " is missing";
                t = r.method + ": " + t + " (help shows what a command takes)";
            }
            r.reply->set_value(rpcError(r.id, -32001, t));
            record(false, t);
        }
    }
    // screenshots wait for enough samples (and the denoiser when it is on)
    for (size_t i = 0; i < api_->deferred.size();) {
        auto& d = api_->deferred[i];
        bool enough = vpFull.spp >= d.samples && (!scene.settings.denoise || vpFull.hasDenoised || vpFull.spp >= d.samples * 4);
        bool late = glfwGetTime() > d.deadline;
        if ((enough || late) && !tracer.busy() && !job.running()) {
            try {
                if (vpFull.hasDenoised) { vpFull.denoiseBlend = 1.f; }
                int selId = -100;
                tracer.tonemap(vpFull, scene.settings, selId, 0);
                d.req.reply->set_value(rpcResult(d.req.id, saveViewport(d.path)));
            } catch (std::exception& e) { d.req.reply->set_value(rpcError(d.req.id, -32001, e.what())); }
            api_->deferred.erase(api_->deferred.begin() + i);
        } else ++i;
    }
}

} // namespace cr
