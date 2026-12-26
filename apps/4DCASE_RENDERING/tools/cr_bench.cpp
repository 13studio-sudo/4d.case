// Headless renderer test and benchmark.
// cr_bench <scene.4dcr> <out.png> [--size WxH] [--spp N] [--shaders dir] [--frames N]
// Prints scene load, BVH build, samples / second, denoise time; writes the denoised image.
#include "render/PathTracer.h"
#include "render/Denoiser.h"
#include "render/RenderJob.h"
#include "io/SceneFile.h"
#include "scene/Layers.h"
#include <GLFW/glfw3.h>
#include "stb_image_write.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

using clk = std::chrono::steady_clock;
static double ms(clk::time_point a) { return std::chrono::duration<double, std::milli>(clk::now() - a).count(); }

int main(int argc, char** argv) {
    if (argc < 3) { std::printf("usage: cr_bench <scene.4dcr> <out.png> [--size WxH] [--spp N] [--shaders dir]\n"); return 2; }
    int W = 1920, H = 1080, spp = 256;
    std::string shaders = "resources/shaders";
    int studio = -1, filter = 0;
    int cond = -1, look = -1; float strength = 1.f, haze = -1.f, motes = -1.f, ev = 1e9f, fstop = 0.f; std::string only;
    float focal = 0.f, yaw = 1e9f, pitch = 1e9f, zoom = 1.f, lift = 0.f, sx = 0.f, sz = 0.f;
    for (int i = 3; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--size") && i + 1 < argc) std::sscanf(argv[++i], "%dx%d", &W, &H);
        else if (!std::strcmp(argv[i], "--spp") && i + 1 < argc) spp = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--shaders") && i + 1 < argc) shaders = argv[++i];
        else if (!std::strcmp(argv[i], "--studio") && i + 1 < argc) studio = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--mm") && i + 1 < argc) focal = (float)std::atof(argv[++i]);
        else if (!std::strcmp(argv[i], "--cam") && i + 1 < argc) std::sscanf(argv[++i], "%f,%f,%f,%f,%f,%f", &yaw, &pitch, &zoom, &lift, &sx, &sz);
        else if (!std::strcmp(argv[i], "--condition") && i + 1 < argc) std::sscanf(argv[++i], "%d,%f", &cond, &strength);
        else if (!std::strcmp(argv[i], "--look") && i + 1 < argc) look = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--air") && i + 1 < argc) std::sscanf(argv[++i], "%f,%f", &haze, &motes);
        else if (!std::strcmp(argv[i], "--ev") && i + 1 < argc) ev = (float)std::atof(argv[++i]);
        else if (!std::strcmp(argv[i], "--fstop") && i + 1 < argc) fstop = (float)std::atof(argv[++i]);
        else if (!std::strcmp(argv[i], "--only") && i + 1 < argc) only = argv[++i];      // one layer kind on everything
        else if (!std::strcmp(argv[i], "--filter") && i + 1 < argc) filter = std::atoi(argv[++i]);
    }
    if (!glfwInit()) { std::printf("glfwInit failed\n"); return 1; }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow* win = glfwCreateWindow(64, 64, "bench", nullptr, nullptr);
    if (!win) { std::printf("no GL 4.6 context\n"); return 1; }
    glfwMakeContextCurrent(win);
    glewExperimental = GL_TRUE;
    glewInit();
    std::printf("GL: %s | %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));

    auto t0 = clk::now();
    cr::Scene scene; std::string err;
    if (!cr::loadScene(argv[1], scene, err)) { std::printf("scene: %s\n", err.c_str()); return 1; }
    std::printf("scene loaded: %zu parts, %zu tris in %.0f ms\n", scene.model.parts.size(), scene.model.triCount(), ms(t0));
    if (focal > 0.f) scene.camera.focalLength = focal;
    if (yaw < 1e8f) {   // --cam yaw,pitch,distance factor,target lift (m)
        scene.camera.yaw = yaw; scene.camera.pitch = pitch; scene.frameCamera();
        scene.camera.dist *= zoom; scene.camera.target += glm::vec3(sx, lift, sz); scene.touchCam();
    }
    if (studio >= 0) { cr::buildStudio(scene, studio); std::printf("studio: %s, %zu lights\n", scene.studioName.c_str(), scene.lights.size()); }
    if (cond >= 0) cr::applyCondition(scene, cond, strength, true);
    if (!only.empty()) { auto l = cr::layersFromJson(nlohmann::json::array({{{"kind", only}}})); for (auto& m : scene.materials) m->layers = l; scene.touchMat(); }
    if (look >= 0) cr::applyLook(scene.settings, look);
    if (haze >= 0.f) scene.env.haze = haze;
    if (motes >= 0.f) scene.env.motes = motes;
    if (ev < 1e8f) scene.settings.exposure += ev;
    if (fstop > 0.f) { scene.camera.dof = true; scene.camera.fStop = fstop; scene.camera.focusDist = scene.camera.dist; }

    cr::PathTracer pt;
    auto ts = clk::now();
    if (!pt.init(shaders, err)) { std::printf("shader: %s\n", err.c_str()); return 1; }
    std::printf("shaders ready in %.1f s\n", ms(ts) / 1000.0);
    cr::Denoiser dn;
    if (!dn.init(err)) std::printf("denoiser: %s\n", err.c_str());
    t0 = clk::now();
    pt.sync(scene);
    while (pt.busy()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    pt.sync(scene);
    std::printf("BVH build %.0f ms (wall %.0f ms)\n", pt.stats().bvhBuildMs, ms(t0));

    cr::RenderTarget t; t.create(W, H);
    cr::CameraParams cam = cr::CameraParams::from(scene.camera, (float)W / H);
    // warm up
    pt.trace(t, scene, cam, 1); glFinish(); t.reset();
    t0 = clk::now();
    int rows = std::max(16, 1600000 / W);
    for (int s = 0; s < spp; ++s)
        for (int y = 0; y < H; y += rows) pt.trace(t, scene, cam, 1, y, std::min(H, y + rows));
    glFinish();
    double tr = ms(t0);
    std::printf("%d spp at %dx%d in %.0f ms -> %.1f ms/spp, %.1f Msamples/s\n", spp, W, H, tr, tr / spp, (double)W * H * spp / (tr * 1000.0));

    std::vector<float> c, a, n;
    cr::Denoiser::readTarget(t, c, a, n);
    std::vector<float> out(c.size());
    t0 = clk::now();
    bool ok = dn.denoiseNow(W, H, c.data(), a.data(), n.data(), out.data(), true);
    std::printf("denoise (HQ) %s in %.0f ms\n", ok ? "ok" : "FAILED", ms(t0));
    std::vector<float> rgba((size_t)W * H * 4);
    for (size_t i = 0; i < (size_t)W * H; ++i) { rgba[i * 4] = out[i * 3]; rgba[i * 4 + 1] = out[i * 3 + 1]; rgba[i * 4 + 2] = out[i * 3 + 2]; rgba[i * 4 + 3] = 1; }
    glTextureSubImage2D(t.denoised, 0, 0, 0, W, H, GL_RGBA, GL_FLOAT, rgba.data());
    t.hasDenoised = ok; t.denoiseBlend = 1.f;
    pt.tonemap(t, scene.settings, -100);
    std::vector<uint8_t> px((size_t)W * H * 4);
    glGetTextureImage(t.display, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)px.size(), px.data());
    stbi_write_png(argv[2], W, H, 4, px.data(), W * 4);
    // also the raw (noisy) image
    t.hasDenoised = false; pt.tonemap(t, scene.settings, -100, filter);
    glGetTextureImage(t.display, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)px.size(), px.data());
    std::string raw = std::string(argv[2]); raw.insert(raw.size() - 4, "_raw");
    stbi_write_png(raw.c_str(), W, H, 4, px.data(), W * 4);
    GLenum e = glGetError();
    std::printf("GL error: 0x%x\nwrote %s\n", e, argv[2]);
    t.destroy(); pt.shutdown(); dn.shutdown();
    glfwDestroyWindow(win); glfwTerminate();
    return 0;
}
