#include "scene/Layers.h"
#include "ui/C4dFolder.h"
#include "render/BlenderBridge.h"
#include "scene/Materials.h"
#include "util/Utf8.h"
#include <nlohmann/json.hpp>
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <regex>

namespace fs = std::filesystem;
using nlohmann::json;
namespace cr {

static json v3(glm::vec3 v) { return {v.x, v.y, v.z}; }
// our world is Y up, Blender is Z up: (x, y, z) -> (x, -z, y)
static glm::vec3 toB(glm::vec3 p) { return {p.x, -p.z, p.y}; }

std::string BlenderBridge::findBlender(const std::string& appDir) {
    if (const char* env = getenv("CR_BLENDER")) { std::error_code e0; if (fs::exists(u8path(env), e0)) return env; }
    std::vector<fs::path> c = {u8path(appDir) / "blender" / "blender.exe", u8path(appDir) / ".." / "blender" / "blender.exe"};
    // bundled folder may keep Blender's versioned name
    std::error_code ec;
    for (auto base : {u8path(appDir) / "blender", u8path(appDir) / ".." / "blender", u8path(appDir) / ".." / ".." / "toolchain" / "blender"})   // the last one: the workspace of 13STUDIO
        if (fs::is_directory(base, ec))
            for (auto& e : fs::directory_iterator(base, ec)) if (e.is_directory()) c.push_back(e.path() / "blender.exe");
    fs::path pf = u8path("C:/Program Files/Blender Foundation");
    if (fs::is_directory(pf, ec))
        for (auto& e : fs::directory_iterator(pf, ec)) c.push_back(e.path() / "blender.exe");
    for (auto& p : c) if (fs::exists(p, ec)) return u8str(fs::weakly_canonical(p, ec));
    return {};
}

bool exportStudio(const Scene& s, const std::string& dir, const BlenderSettings& bs, std::string& jsonPath, std::string& err) {
    std::error_code ec;
    fs::create_directories(u8path(dir), ec);
    fs::path objPath = u8path(dir) / "model.obj";
    {
        std::ofstream f(objPath, std::ios::binary);
        if (!f) { err = "Cannot write " + u8str(objPath); return false; }
        f << "# 4D CASE RENDERING export (Y up; Blender turns it Z up on import)\n";
        size_t base = 1;
        char line[160];
        auto write = [&](const Part& p, const glm::mat4& M, const std::string& object, int material) {
            glm::mat3 N = glm::transpose(glm::inverse(glm::mat3(M)));
            f << "o " << object << "\nusemtl mat" << material << "\n";
            for (auto& v : p.pos) { glm::vec3 w = glm::vec3(M * glm::vec4(v, 1)); snprintf(line, sizeof line, "v %.6f %.6f %.6f\n", w.x, w.y, w.z); f << line; }
            for (auto& n : p.nrm) { glm::vec3 w = glm::normalize(N * n); snprintf(line, sizeof line, "vn %.5f %.5f %.5f\n", w.x, w.y, w.z); f << line; }
            for (size_t i = 0; i + 2 < p.idx.size(); i += 3) {
                size_t a = base + p.idx[i], b = base + p.idx[i + 1], c = base + p.idx[i + 2];
                snprintf(line, sizeof line, "f %zu//%zu %zu//%zu %zu//%zu\n", a, a, b, b, c, c); f << line;
            }
            base += p.pos.size();
        };
        for (size_t pi = 0; pi < s.model.parts.size(); ++pi)
            if (s.model.parts[pi].visible && !s.model.parts[pi].idx.empty())
                write(s.model.parts[pi], s.model.xform * s.model.parts[pi].xform, "part" + std::to_string(pi), s.model.parts[pi].material);
        if (s.set.mesh) for (size_t pi = 0; pi < s.set.mesh->parts.size(); ++pi)
            write(s.set.mesh->parts[pi], s.set.xform, "scenery" + std::to_string(pi), (int)s.materials.size() + s.set.mesh->parts[pi].material);
    }
    json j;
    j["obj"] = "model.obj";
    {
        nlohmann::json parts = nlohmann::json::array();
        for (size_t pi = 0; pi < s.model.parts.size(); ++pi)
            if (s.model.parts[pi].visible && !s.model.parts[pi].idx.empty())
                parts.push_back({{"object", "part" + std::to_string(pi)}, {"material", s.model.parts[pi].material}, {"name", s.model.parts[pi].name}});
        if (s.set.mesh) for (size_t pi = 0; pi < s.set.mesh->parts.size(); ++pi)
            parts.push_back({{"object", "scenery" + std::to_string(pi)}, {"material", (int)s.materials.size() + s.set.mesh->parts[pi].material}, {"name", s.set.mesh->parts[pi].name}});
        j["parts"] = parts;
    }
    json mats = json::array();
    for (auto& m : s.materials) mats.push_back(materialToJson(*m));
    if (s.set.mesh) for (auto& m : s.set.mesh->materials) mats.push_back(materialToJson(m));
    j["materials"] = mats;
    json lights = json::array();
    for (auto& l : s.lights) {
        if (!l.enabled) continue;
        glm::vec3 X = glm::vec3(l.xform[0]), Y = glm::vec3(l.xform[1]), Z = glm::vec3(l.xform[2]);
        bool emitter = l.type == LightType::Softbox || l.type == LightType::Strip;
        glm::vec3 rad = kelvinToRGB(l.temperature + s.env.warmth) * l.color * (l.intensity * s.env.lightScale);
        lights.push_back({{"name", l.name}, {"emitter", emitter}, {"centre", v3(toB(glm::vec3(l.xform[3])))},
                          {"x", v3(toB(glm::normalize(X)))}, {"y", v3(toB(glm::normalize(Y)))}, {"normal", v3(toB(-glm::normalize(Z)))},
                          {"width", l.width * glm::length(X)}, {"height", l.height * glm::length(Y)},
                          {"radiance", v3(rad)}, {"color", v3(l.type == LightType::Flag ? l.color * 0.02f : l.color * 0.9f)},
                          {"visibleToCamera", l.visibleToCamera}, {"twoSided", l.twoSided},
                          {"soft", l.edgeSoftness}, {"edgeLevel", l.edgeLevel}, {"spread", l.spread}, {"openBack", l.openBack}, {"oneSided", l.type == LightType::Wall}});
    }
    j["lights"] = lights;
    json decals = json::array();
    for (auto& own : s.decals) {
        Decal d;
        if (!s.placedDecal(own, d)) continue;
        if (!d.visible || d.image.empty()) continue;
        glm::vec3 u, v, n;
        d.axes(u, v, n);
        glm::mat3 R = glm::mat3(s.model.xform);
        glm::vec3 c = glm::vec3(s.model.xform * glm::vec4(d.pos, 1));
        decals.push_back({{"image", d.image}, {"object", d.part >= 0 ? "part" + std::to_string(d.part) : std::string()},
                          {"centre", v3(toB(c))}, {"u", v3(toB(R * u * (d.width * 0.5f)))}, {"v", v3(toB(R * v * (d.height * 0.5f)))},
                          {"n", v3(toB(R * n * d.depth))}, {"opacity", d.opacity}, {"roughness", d.roughness}, {"metallic", d.metallic},
                          {"tint", v3(d.tint)}, {"flipX", d.flipX}, {"flipY", d.flipY}});
    }
    j["decals"] = decals;
    glm::vec3 c = glm::vec3(s.model.xform * glm::vec4((s.model.bmin + s.model.bmax) * 0.5f, 1));
    j["floor"] = {{"enabled", s.floor.enabled}, {"color", v3(s.floor.color)}, {"roughness", s.floor.roughness},
                  {"reflectivity", s.floor.reflectivity}, {"fade", s.floor.fadeRadius}, {"centre", v3(toB(glm::vec3(c.x, s.floor.y, c.z)))},
                  {"pattern", s.floor.pattern}, {"patternColor", v3(s.floor.patternColor)}, {"patternScale", s.floor.patternScale},
                  {"platform", {s.floor.platform.x, s.floor.platform.y}}, {"rotation", s.floor.rotation}};
    j["env"] = {{"top", v3(s.env.topColor * s.env.intensity)}, {"horizon", v3(s.env.horizonColor * s.env.intensity)},
                {"bottom", v3(s.env.bottomColor * s.env.intensity)}, {"hdri", s.env.hdriPath}, {"hdriRotation", s.env.hdriRotation},
                {"hdriIntensity", s.env.hdriIntensity}, {"hdriVisible", s.env.hdriVisible}};
    j["floor"]["layers"] = layersToJson(s.floor.layers);
    j["air"] = {{"haze", s.env.haze}, {"hazeVariation", s.env.hazeVariation}, {"motes", s.env.motes}, {"moteSize", s.env.moteSize}};
    j["photo"] = {{"glow", s.settings.glow}, {"vignette", s.settings.vignette}, {"grain", s.settings.grain}, {"fringe", s.settings.fringe}, {"whiteBalance", s.settings.whiteBalance}};
    const Camera& cam = s.camera;
    j["camera"] = {{"position", v3(toB(cam.position()))}, {"target", v3(toB(cam.target))}, {"focal", cam.focalLength},
                   {"dof", cam.dof}, {"fstop", cam.fStop}, {"focus", cam.focusDist}};
    const char* view = s.settings.tonemap == 0 ? "Standard" : (s.settings.tonemap == 3 ? "Filmic" : "AgX");
    j["render"] = {{"width", bs.width}, {"height", bs.height}, {"samples", bs.samples}, {"denoise", bs.denoise}, {"gpu", bs.gpu},
                   {"bounces", s.settings.maxBounces}, {"exposure", s.settings.exposure}, {"view", view},
                   {"output", bs.outPath}, {"saveBlend", bs.keepBlend}};
    fs::path jp = u8path(dir) / "scene.json";
    std::ofstream jf(jp);
    jf << j.dump(1);
    jsonPath = u8str(jp);
    return (bool)jf;
}

BlenderBridge::~BlenderBridge() { cancel(); join(); }

void BlenderBridge::join() { if (th_.joinable()) th_.join(); }

std::string BlenderBridge::status() { std::lock_guard<std::mutex> l(mu_); return status_; }
std::string BlenderBridge::log() { std::lock_guard<std::mutex> l(mu_); return log_; }

void BlenderBridge::cancel() {
    cancel_ = true;
    std::lock_guard<std::mutex> l(mu_);
    if (process_) TerminateProcess((HANDLE)process_, 1);
}

bool BlenderBridge::start(const Scene& s, const BlenderSettings& bs, const std::string& appDir, std::string& err) {
    if (running_) { err = "Blender is already rendering."; return false; }
    if (!c4dfolder::mayWrite(bs.outPath)) { err = c4dfolder::refusal(bs.outPath); return false; }
    join();
    std::string exe = findBlender(appDir);
    if (exe.empty()) { err = "Blender was not found (expected blender\\blender.exe beside the app, or an installed Blender)."; return false; }
    fs::path script = u8path(appDir) / "resources" / "blender" / "render_scene.py";
    if (!fs::exists(script)) script = u8path(appDir) / ".." / "resources" / "blender" / "render_scene.py";
    if (!fs::exists(script)) { err = "render_scene.py not found in resources\\blender."; return false; }
    wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp);
    std::string dir = c4dfolder::place("temp\\blender_export", u8str(fs::path(tmp) / "4DCASE_RENDERING" / "blender_export"));
    std::string jsonPath;
    status_ = "Exporting the studio";
    if (!exportStudio(s, dir, bs, jsonPath, err)) return false;
    out_ = bs.outPath;
    running_ = true; ok_ = false; cancel_ = false; progress_ = 0.f;
    log_.clear();
    th_ = std::thread([this, exe, script, jsonPath, samples = bs.samples]() {
        std::wstring cmd = L"\"" + u8path(exe).wstring() + L"\" -b --factory-startup -noaudio -P \"" + script.wstring() + L"\" -- \"" +
                           u8path(jsonPath).wstring() + L"\"";
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        HANDLE rd = nullptr, wr = nullptr;
        CreatePipe(&rd, &wr, &sa, 0);
        SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOW si{}; si.cb = sizeof(si); si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.hStdOutput = wr; si.hStdError = wr; si.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi{};
        std::vector<wchar_t> buf(cmd.begin(), cmd.end()); buf.push_back(0);
        BOOL okc = CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | NORMAL_PRIORITY_CLASS, nullptr, nullptr, &si, &pi);
        CloseHandle(wr);
        if (!okc) {
            std::lock_guard<std::mutex> l(mu_); status_ = "Could not start Blender"; running_ = false; CloseHandle(rd); return;
        }
        { std::lock_guard<std::mutex> l(mu_); process_ = pi.hProcess; status_ = "Blender is starting"; }
        std::string pending;
        char chunk[4096]; DWORD n = 0;
        std::regex sampleRe(R"(Sample (\d+)/(\d+))");
        while (ReadFile(rd, chunk, sizeof chunk, &n, nullptr) && n > 0) {
            pending.append(chunk, n);
            size_t pos;
            while ((pos = pending.find('\n')) != std::string::npos) {
                std::string line = pending.substr(0, pos);
                pending.erase(0, pos + 1);
                std::smatch m;
                std::lock_guard<std::mutex> l(mu_);
                if (std::regex_search(line, m, sampleRe)) {
                    float a = std::stof(m[1]), b = std::stof(m[2]);
                    progress_ = b > 0 ? a / b : 0.f;
                    status_ = "Cycles: sample " + m[1].str() + " / " + m[2].str();
                } else if (line.find("CASE4D:") != std::string::npos) {
                    status_ = line.substr(line.find("CASE4D:") + 7);
                }
                log_ += line + "\n";
                if (log_.size() > 200000) log_.erase(0, 100000);
            }
        }
        WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code);
        {
            std::lock_guard<std::mutex> l(mu_);
            CloseHandle(pi.hProcess); CloseHandle(pi.hThread); process_ = nullptr;
            std::error_code ec;
            ok_ = code == 0 && fs::exists(u8path(out_), ec);
            status_ = cancel_ ? "Cancelled" : (ok_ ? "Saved " + out_ : "Blender failed (see the log)");
            progress_ = 1.f;
        }
        CloseHandle(rd);
        running_ = false;
    });
    return true;
}

}
