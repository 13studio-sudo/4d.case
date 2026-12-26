// RENDER window: hi-res stills, videos (turntable / orbit / camera path) and Blender Cycles final frames.
#include "App.h"
#include "ui/Theme.h"
#include "ui/Icons.h"
#include "util/Utf8.h"
#include <GL/glew.h>
#include <filesystem>

namespace fs = std::filesystem;
namespace cr {

static ImTextureRef texRef(GLuint t) { return ImTextureRef((ImTextureID)(intptr_t)t); }

namespace {
struct Res { const char* name; int w, h; };
const Res kRes[] = {
    {"HD 1280 x 720", 1280, 720},       {"Full HD 1920 x 1080", 1920, 1080}, {"4K UHD 3840 x 2160", 3840, 2160},
    {"5K 5120 x 2880", 5120, 2880},     {"8K 7680 x 4320", 7680, 4320},     {"Square 2048", 2048, 2048},
    {"A4 300 dpi 3508 x 2480", 3508, 2480}, {"Instagram 1080 x 1350", 1080, 1350}, {"Custom", 0, 0}};
}

static void resolutionPicker(int& preset, int& w, int& h, const char* id) {
    ImGui::PushID(id);
    const char* cur = kRes[preset].name;
    if (ImGui::BeginCombo("Resolution", cur)) {
        for (int i = 0; i < IM_ARRAYSIZE(kRes); ++i)
            if (ImGui::Selectable(kRes[i].name, preset == i)) { preset = i; if (kRes[i].w) { w = kRes[i].w; h = kRes[i].h; } }
        ImGui::EndCombo();
    }
    int wh[2] = {w, h};
    if (ImGui::InputInt2("Width x height", wh)) { w = std::clamp(wh[0], 16, 16384); h = std::clamp(wh[1], 16, 16384); preset = IM_ARRAYSIZE(kRes) - 1; }
    ImGui::PopID();
}

void App::drawRenderDialog() {
    ImGui::SetNextWindowSize(ImVec2(theme::px(660), std::min(theme::px(820), ImGui::GetMainViewport()->WorkSize.y * 0.9f)), ImGuiCond_FirstUseEver);
    if (renderFocusRequest) { ImGui::SetNextWindowFocus(); ImGui::SetNextWindowCollapsed(false); renderFocusRequest = false; }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    bool open = true;
    if (!ImGui::Begin("RENDER", &open, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoScrollbar)) { ImGui::End(); if (!open) showRender = false; return; }
    if (!open) showRender = false;
    bool busy = job.running() || blender.running();

    if (ImGui::BeginTabBar("rtabs")) {
        ImGuiTabItemFlags f0 = renderTabRequest == 0 ? ImGuiTabItemFlags_SetSelected : 0;
        ImGuiTabItemFlags f1 = renderTabRequest == 1 ? ImGuiTabItemFlags_SetSelected : 0;
        ImGuiTabItemFlags f2 = renderTabRequest == 2 ? ImGuiTabItemFlags_SetSelected : 0;
        renderTabRequest = -1;
        ImGui::BeginDisabled(busy);
        ImGui::PushItemWidth(-theme::px(160));
        if (ImGui::BeginTabItem("STILL IMAGE", nullptr, f0)) {
            renderTab = 0;
            static int pre = 2;
            resolutionPicker(pre, still.width, still.height, "still");
            ImGui::SliderInt("Samples", &still.samples, 16, 8192, "%d", ImGuiSliderFlags_Logarithmic);
            ImGui::SliderFloat("Time limit", &still.timeLimit, 0, 3600, still.timeLimit <= 0 ? "none" : "%.0f s", ImGuiSliderFlags_Logarithmic);
            ImGui::Checkbox("Denoise (Open Image Denoise, high quality)", &still.denoise);
            const char* fmts[] = {"PNG", "JPEG", "HDR (linear)", "PNG + HDR"};
            ImGui::Combo("Format", &still.format, fmts, 4);
            char out[1024]; snprintf(out, sizeof out, "%s", still.outPath.c_str());
            if (ImGui::InputText("File", out, sizeof out)) still.outPath = out;
            ImGui::SameLine();
            if (ImGui::Button("...##s")) { auto p = saveFileDialog("PNG image|*.png|JPEG|*.jpg|HDR|*.hdr", "render.png", "png"); if (!p.empty()) still.outPath = p; }
            double mpx = still.width * (double)still.height / 1e6;
            ImGui::TextDisabled("%.1f megapixels; estimated %.0f s on this GPU", mpx,
                                tracer.stats().lastTraceMs > 0 && vpW > 0 ? tracer.stats().lastTraceMs * 0 + mpx / std::max(0.1, (double)vpW * vpH / 1e6) * std::max(lastSampleTime, 0.05) / std::max(1, vpFull.spp) * still.samples : 0.0);
            ImGui::Spacing();
            if (theme::accentButton("Render still", ImVec2(theme::px(160), 0))) {
                std::string err;
                StillSettings s = still;
                if (s.outPath.empty()) s.outPath = u8str(u8path(defaultRenderFolder()) / "render");
                fs::path p = u8path(s.outPath);
                p.replace_extension();
                s.outPath = u8str(p) + "_" + timestamp();
                if (!job.startStill(scene, s, err)) log(err, 2); else log("Rendering still " + std::to_string(s.width) + "x" + std::to_string(s.height));
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("VIDEO", nullptr, f1)) {
            renderTab = 1;
            static int pre = 1;
            resolutionPicker(pre, video.width, video.height, "video");
            const char* motions[] = {"Turntable (the vehicle spins)", "Camera orbit", "Camera path through saved views"};
            ImGui::Combo("Motion", &video.motion, motions, 3);
            if (video.motion < 2) ImGui::SliderFloat("Angle", &video.degrees, -720, 720, "%.0f deg");
            else ImGui::TextDisabled("%zu saved views (CAMERA > Save view)", scene.views.size());
            ImGui::SliderFloat("Length", &video.seconds, 1, 60, "%.1f s");
            const int fpsOpts[] = {24, 25, 30, 50, 60};
            int fi = 2; for (int i = 0; i < 5; ++i) if (fpsOpts[i] == video.fps) fi = i;
            const char* fpsNames[] = {"24", "25", "30", "50", "60"};
            if (ImGui::Combo("Frames / second", &fi, fpsNames, 5)) video.fps = fpsOpts[fi];
            ImGui::SliderInt("Samples / frame", &video.samplesPerFrame, 8, 2048, "%d", ImGuiSliderFlags_Logarithmic);
            ImGui::Checkbox("Denoise every frame", &video.denoise);
            ImGui::Checkbox("MP4 (H.264)", &video.mp4);
            ImGui::SameLine();
            ImGui::Checkbox("PNG frame sequence", &video.pngSequence);
            ImGui::SliderInt("Bitrate", &video.bitrateMbps, 4, 120, "%d Mbit/s");
            char dir[1024]; snprintf(dir, sizeof dir, "%s", video.outDir.c_str());
            if (ImGui::InputText("Folder", dir, sizeof dir)) video.outDir = dir;
            ImGui::SameLine();
            if (ImGui::Button("...##v")) { auto d = pickFolderDialog("Video output folder"); if (!d.empty()) video.outDir = d; }
            char nm[128]; snprintf(nm, sizeof nm, "%s", video.baseName.c_str());
            if (ImGui::InputText("Name", nm, sizeof nm)) video.baseName = nm;
            int frames = (int)std::lround(video.seconds * video.fps);
            ImGui::TextDisabled("%d frames", frames);
            ImGui::Spacing();
            if (theme::accentButton("Render video", ImVec2(theme::px(160), 0))) {
                std::string err;
                VideoSettings v = video;
                v.baseName = (v.baseName.empty() ? "render" : v.baseName) + "_" + timestamp();
                if (!job.startVideo(scene, v, err)) log(err, 2); else log("Rendering video: " + std::to_string(frames) + " frames");
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("BLENDER CYCLES", nullptr, f2)) {
            renderTab = 2;
            std::string exe = BlenderBridge::findBlender(exeDir);
            if (exe.empty()) ImGui::TextColored(ImVec4(1, 0.6f, 0.3f, 1), "Blender not found. The full package ships it in the blender\\ folder.");
            else ImGui::TextDisabled("Blender: %s", exe.c_str());
            ImGui::TextWrapped("Exports this studio (vehicle, materials, softboxes, boards, floor, camera) to Blender and renders it with "
                               "Cycles on the GPU (OptiX / CUDA). Also saves the .blend so you can keep working in Blender.");
            static int pre = 2;
            resolutionPicker(pre, blenderSet.width, blenderSet.height, "blender");
            ImGui::SliderInt("Samples##b", &blenderSet.samples, 16, 8192, "%d", ImGuiSliderFlags_Logarithmic);
            ImGui::Checkbox("Denoise##b", &blenderSet.denoise);
            ImGui::SameLine();
            ImGui::Checkbox("GPU", &blenderSet.gpu);
            ImGui::SameLine();
            ImGui::Checkbox("Save .blend", &blenderSet.keepBlend);
            char out[1024]; snprintf(out, sizeof out, "%s", blenderSet.outPath.c_str());
            if (ImGui::InputText("File##b", out, sizeof out)) blenderSet.outPath = out;
            ImGui::SameLine();
            if (ImGui::Button("...##b")) { auto p = saveFileDialog("PNG image|*.png", "cycles.png", "png"); if (!p.empty()) blenderSet.outPath = p; }
            ImGui::Spacing();
            ImGui::BeginDisabled(exe.empty());
            if (theme::accentButton("Render in Cycles", ImVec2(theme::px(160), 0))) {
                std::string err;
                BlenderSettings b = blenderSet;
                fs::path p = u8path(b.outPath); p.replace_extension();
                b.outPath = u8str(p) + "_" + timestamp() + ".png";
                if (!blender.start(scene, b, rootDir, err)) log(err, 2); else log("Blender Cycles started");
            }
            ImGui::EndDisabled();
            ImGui::EndTabItem();
        }
        ImGui::PopItemWidth();
        ImGui::EndDisabled();
        ImGui::EndTabBar();
    }

    ImGui::Separator();
    // ---- progress / result
    if (job.running()) {
        ImGui::ProgressBar(job.progress(), ImVec2(-theme::px(90), 0), job.status().c_str());
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) job.cancel(scene);
        double eta = job.eta();
        ImGui::TextDisabled("elapsed %.0f s%s", job.elapsed(), eta >= 0 ? ("   remaining ~" + std::to_string((int)eta) + " s").c_str() : "");
        RenderTarget& t = job.target();
        if (t.display) {
            // fit inside the space left (width and height): an image sized from the width alone makes the
            // scrollbar come and go every frame, which made this window flicker
            ImVec2 av = ImGui::GetContentRegionAvail();
            float a = (float)t.w / t.h;
            ImVec2 sz(av.x, av.x / a);
            if (sz.y > av.y) sz = ImVec2(std::max(av.y, 1.f) * a, std::max(av.y, 1.f));
            if (sz.x > 4 && sz.y > 4) ImGui::Image(texRef(t.display), sz);
        }
    } else if (blender.running()) {
        ImGui::ProgressBar(blender.progress(), ImVec2(-theme::px(90), 0), blender.status().c_str());
        ImGui::SameLine();
        if (ImGui::Button("Cancel##bl")) blender.cancel();
        if (ImGui::CollapsingHeader("Blender log")) {
            ImGui::BeginChild("blog", ImVec2(0, theme::px(160)));
            ImGui::PushFont(fontMono, 0.f);
            std::string lg = blender.log();
            ImGui::TextUnformatted(lg.c_str());
            ImGui::SetScrollHereY(1.0f);
            ImGui::PopFont();
            ImGui::EndChild();
        }
    } else {
        std::string last = job.lastOutput();
        std::string st = job.status();
        static std::string lastBlender;
        if (!blender.output().empty() && blender.succeeded() && lastBlender != blender.output()) { lastBlender = blender.output(); log("Cycles: " + lastBlender); }
        if (!st.empty()) ImGui::TextWrapped("%s", st.c_str());
        if (!blender.status().empty()) ImGui::TextWrapped("Cycles: %s", blender.status().c_str());
        if (!last.empty()) { if (ImGui::Button("Show in Explorer")) openInExplorer(last); ImGui::SameLine(); }
        if (ImGui::Button("Open renders folder")) openInExplorer(renderFolder());
        RenderTarget& t = job.target();
        if (t.display && t.spp > 0) {
            // fit inside the space left (width and height): an image sized from the width alone makes the
            // scrollbar come and go every frame, which made this window flicker
            ImVec2 av = ImGui::GetContentRegionAvail();
            float a = (float)t.w / t.h;
            ImVec2 sz(av.x, av.x / a);
            if (sz.y > av.y) sz = ImVec2(std::max(av.y, 1.f) * a, std::max(av.y, 1.f));
            if (sz.x > 4 && sz.y > 4) ImGui::Image(texRef(t.display), sz);
        }
    }
    ImGui::End();
}

}
