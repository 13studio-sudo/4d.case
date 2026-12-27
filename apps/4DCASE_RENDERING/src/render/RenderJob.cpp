#include "render/RenderJob.h"
#include "ui/C4dFolder.h"
#include "util/Utf8.h"
#include "stb_image_write.h"
#include <windows.h>
#include <shlobj.h>
#include <filesystem>
#include <ctime>
#include <cmath>

namespace fs = std::filesystem;
namespace cr {

std::string defaultRenderFolder() {
    if (c4dfolder::ready()) return c4dfolder::place("renders");
    PWSTR p = nullptr;
    std::string base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &p))) { base = u8str(fs::path(p)); CoTaskMemFree(p); }
    else base = ".";
    fs::path d = u8path(base) / "4D CASE RENDERING" / "renders";
    std::error_code ec; fs::create_directories(d, ec);
    return u8str(d);
}

std::string timestamp() {
    std::time_t t = std::time(nullptr);
    std::tm tm{}; localtime_s(&tm, &t);
    char b[32]; std::strftime(b, sizeof b, "%Y%m%d_%H%M%S", &tm);
    return b;
}

bool RenderJob::startStill(const Scene& s, const StillSettings& st, std::string& err) {
    if (!c4dfolder::mayWrite(st.outPath)) { err = c4dfolder::refusal(st.outPath); return false; }
    if (running()) { err = "A render is already running."; return false; }
    still_ = st;
    still_.width = std::clamp(st.width, 16, 16384); still_.height = std::clamp(st.height, 16, 16384);
    if ((double)still_.width * still_.height > 134e6) { err = "Image too large (max ~134 megapixels)."; return false; }
    if (tail_ && (tail_->w != still_.width || tail_->h != still_.height)) { err = "The picture before is still being finished."; return false; }
    target_.create(still_.width, still_.height);
    samplesGoal_ = std::max(1, st.samples);
    frames_ = 1; frame_ = 0; nextRow_ = 0;
    rowsPerTile_ = std::max(16, (int)(1600000 / still_.width));
    savedCam_ = s.camera; savedModel_ = s.model.xform;
    kind_ = Kind::Still;
    t0_ = frameT0_ = std::chrono::steady_clock::now();
    error_.clear(); tWait_ = tGpu_ = 0; steps_ = 0;
    status_ = "Rendering";
    return true;
}

bool RenderJob::startVideo(const Scene& s, const VideoSettings& vs, std::string& err) {
    if (running()) { err = "A render is already running."; return false; }
    video_ = vs;
    video_.width = std::clamp(vs.width & ~1, 16, 8192); video_.height = std::clamp(vs.height & ~1, 16, 8192);
    frames_ = std::max(1, (int)std::lround(vs.seconds * vs.fps));
    if (vs.motion == 2) {
        path_ = s.views;
        if (path_.size() < 2) { err = "A camera path needs at least two saved views (CAMERA > Save view)."; return false; }
    }
    if (video_.outDir.empty()) video_.outDir = defaultRenderFolder();
    for (const std::string& f : {video_.outDir, u8str(u8path(video_.outDir) / u8path(video_.baseName + ".mp4"))}) if (!c4dfolder::mayWrite(f)) { err = c4dfolder::refusal(f); return false; }
    std::error_code ec; fs::create_directories(u8path(video_.outDir), ec);
    if (video_.pngSequence) fs::create_directories(u8path(video_.outDir) / u8path(video_.baseName + "_frames"), ec);
    if (video_.mp4) {
        std::string file = u8str(u8path(video_.outDir) / u8path(video_.baseName + ".mp4"));
        if (!mp4_.open(file, video_.width, video_.height, video_.fps, video_.bitrateMbps, err)) return false;
        lastOutput_ = file;
    }
    target_.create(video_.width, video_.height);
    samplesGoal_ = std::max(1, vs.samplesPerFrame);
    frame_ = 0; nextRow_ = 0; frameStarted_ = false;
    rowsPerTile_ = std::max(16, (int)(1600000 / video_.width));
    savedCam_ = s.camera; savedModel_ = s.model.xform;
    kind_ = Kind::Video;
    t0_ = frameT0_ = std::chrono::steady_clock::now();
    error_.clear();
    status_ = "Rendering frame 1";
    return true;
}

void RenderJob::cancel(Scene& scene) {
    if (kind_ == Kind::None) return;
    if (mp4_.isOpen()) mp4_.close();
    status_ = "Cancelled";
    kind_ = Kind::None;
    restoreScene(scene);
}

double RenderJob::elapsed() const { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0_).count(); }

float RenderJob::progress() const {
    if (kind_ == Kind::None) return 1.f;
    float inFrame = (float)target_.spp / samplesGoal_;
    if (kind_ == Kind::Still && still_.timeLimit > 0) inFrame = std::max(inFrame, (float)(elapsed() / still_.timeLimit));
    return std::min(1.f, (frame_ + std::min(inFrame, 1.f)) / frames_);
}

double RenderJob::eta() const {
    float p = progress();
    if (p <= 0.001f) return -1;
    return elapsed() * (1.0 - p) / p;
}

static float lerpAngle(float a, float b, float t) {
    float d = std::fmod(b - a + 540.f, 360.f) - 180.f;
    return a + d * t;
}

void RenderJob::applyFrameMotion(Scene& scene, int f) {
    float t = frames_ > 1 ? (float)f / frames_ : 0.f;   // loop-friendly: last frame != first
    if (video_.motion == 0) {
        glm::vec3 c = (scene.model.bmin + scene.model.bmax) * 0.5f;
        glm::vec3 pivot = glm::vec3(savedModel_ * glm::vec4(c, 1));
        glm::mat4 r = glm::translate(glm::mat4(1), pivot) * glm::rotate(glm::mat4(1), glm::radians(video_.degrees * t), glm::vec3(0, 1, 0)) *
                      glm::translate(glm::mat4(1), -pivot);
        scene.model.xform = r * savedModel_;
        scene.camera = savedCam_;
    } else if (video_.motion == 1) {
        scene.camera = savedCam_;
        scene.camera.yaw = savedCam_.yaw + video_.degrees * t;
        scene.model.xform = savedModel_;
    } else {
        // smooth path through the saved views (ease in / out per segment)
        float tt = frames_ > 1 ? (float)f / (frames_ - 1) : 0.f;
        float x = tt * (path_.size() - 1);
        int i = std::min((int)x, (int)path_.size() - 2);
        float u = x - i; u = u * u * (3 - 2 * u);
        const Camera& a = path_[i].cam; const Camera& b = path_[i + 1].cam;
        Camera c = a;
        c.target = glm::mix(a.target, b.target, u);
        c.yaw = lerpAngle(a.yaw, b.yaw, u);
        c.pitch = a.pitch + (b.pitch - a.pitch) * u;
        c.dist = a.dist + (b.dist - a.dist) * u;
        c.focalLength = a.focalLength + (b.focalLength - a.focalLength) * u;
        c.focusDist = a.focusDist + (b.focusDist - a.focusDist) * u;
        scene.camera = c;
        scene.model.xform = savedModel_;
    }
}

void RenderJob::restoreScene(Scene& scene) {
    scene.camera = savedCam_;
    scene.model.xform = savedModel_;
    scene.touchCam();
}

bool RenderJob::finishImage(PathTracer& pt, Denoiser& dn, Scene& scene, std::string& file, bool video) {
    bool denoise = video ? video_.denoise : still_.denoise;
    int w = target_.w, h = target_.h;
    std::vector<float> color, albedo, normal;
    auto now = [] { return std::chrono::steady_clock::now(); }; auto sec = [](auto a, auto b) { return std::chrono::duration<double>(b - a).count(); };
    auto c0 = now();
    Denoiser::readTarget(target_, color, albedo, normal);
    auto c1 = now();
    std::vector<float> outF = color;
    if (denoise) {
        status_ = "Denoising";
        if (dn.denoiseNow(w, h, color.data(), albedo.data(), normal.data(), outF.data(), !video)) {
            std::vector<float> rgba((size_t)w * h * 4);
            for (size_t i = 0, n = (size_t)w * h; i < n; ++i) { rgba[i * 4] = outF[i * 3]; rgba[i * 4 + 1] = outF[i * 3 + 1]; rgba[i * 4 + 2] = outF[i * 3 + 2]; rgba[i * 4 + 3] = 1; }
            glTextureSubImage2D(target_.denoised, 0, 0, 0, w, h, GL_RGBA, GL_FLOAT, rgba.data());
            target_.hasDenoised = true; target_.denoiseBlend = 1.f;
        }
    }
    auto c2 = now();
    pt.tonemap(target_, scene.settings, -100);
    std::vector<uint8_t> px((size_t)w * h * 4);
    glGetTextureImage(target_.display, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)px.size(), px.data());
    std::string err;
    if (video) {
        if (video_.pngSequence) {
            char nm[64]; snprintf(nm, sizeof nm, "%05d.png", frame_);
            fs::path p = u8path(video_.outDir) / u8path(video_.baseName + "_frames") / nm;
            if (!stbi_write_png(u8str(p).c_str(), w, h, 4, px.data(), w * 4)) { error_ = "Could not write " + u8str(p) + " (is the disk full?)"; return false; }
        }
        if (mp4_.isOpen() && !mp4_.addFrame(px.data(), err)) { error_ = err; return false; }
        return true;
    }
    // still
    fs::path base = u8path(still_.outPath);
    std::error_code ec; fs::create_directories(base.parent_path(), ec);
    base.replace_extension();
    bool ok = true;
    if (still_.format == 0 || still_.format == 3) { file = u8str(base) + ".png"; ok &= stbi_write_png(file.c_str(), w, h, 4, px.data(), w * 4) != 0; }
    if (still_.format == 1) { file = u8str(base) + ".jpg"; ok &= stbi_write_jpg(file.c_str(), w, h, 4, px.data(), 95) != 0; }
    if (still_.format == 2 || still_.format == 3) {
        std::string hf = u8str(base) + ".hdr";
        ok &= stbi_write_hdr(hf.c_str(), w, h, 3, outF.data()) != 0;
        if (still_.format == 2) file = hf;
    }
    { char b[160]; snprintf(b, sizeof b, "%d slices, scene %.2f draw %.2f of %.2f read %.2f denoise %.2f write %.2f s, tree %.2f", steps_, tWait_, tGpu_, sec(t0_, c0), sec(c0, c1), sec(c1, c2), sec(c2, now()), pt.stats().bvhBuildMs / 1000); timing_ = b; }
    if (!ok) error_ = "Could not write " + file;
    return ok;
}

void RenderJob::startTail(Denoiser& dn, Scene& scene) {
    tail_ = std::make_unique<Tail>(); Tail& t = *tail_; t.w = target_.w; t.h = target_.h; t.rs = scene.settings;
    fs::path base = u8path(still_.outPath); std::error_code ec; fs::create_directories(base.parent_path(), ec); base.replace_extension(); t.file = u8str(base) + ".png";
    const size_t n = (size_t)t.w * t.h; auto c0 = std::chrono::steady_clock::now(); const double traced = elapsed(); GLuint tex[3] = {target_.accum, target_.albedo, target_.normal};
    for (int k = 0; k < 3; ++k) { t.raw[k].resize(n * 4); glGetTextureImage(tex[k], 0, GL_RGBA, GL_FLOAT, (GLsizei)(n * 16), t.raw[k].data()); }
    char b[200]; snprintf(b, sizeof b, "%d slices, scene %.2f draw %.2f of %.2f read %.2f s, tree %.2f", steps_, tWait_, tGpu_, traced, std::chrono::duration<double>(std::chrono::steady_clock::now() - c0).count(), treeSec_); t.timing = b;
    t.th = std::thread([&t, &dn, n] {
        auto a = std::chrono::steady_clock::now(); std::vector<float> f[3], out;
        for (int k = 0; k < 3; ++k) {
            f[k].resize(n * 3);
            for (size_t i = 0; i < n; ++i) {      // the same steps as Denoiser::readTarget
                float w = t.raw[k][i * 4 + 3], inv = w > 0 ? 1.f / w : 0.f, x = t.raw[k][i * 4] * inv, y = t.raw[k][i * 4 + 1] * inv, z = t.raw[k][i * 4 + 2] * inv;
                if (k == 2) { float l = std::sqrt(x * x + y * y + z * z); if (l > 1e-6f) { x /= l; y /= l; z /= l; } }
                f[k][i * 3] = x; f[k][i * 3 + 1] = y; f[k][i * 3 + 2] = z;
            }
            std::vector<float>().swap(t.raw[k]);
        }
        out = f[0]; if (!dn.denoiseNow(t.w, t.h, f[0].data(), f[1].data(), f[2].data(), out.data(), true)) t.error = "the noise filter failed";
        t.rgba.resize(n * 4); for (size_t i = 0; i < n; ++i) { t.rgba[i * 4] = out[i * 3]; t.rgba[i * 4 + 1] = out[i * 3 + 1]; t.rgba[i * 4 + 2] = out[i * 3 + 2]; t.rgba[i * 4 + 3] = 1; }
        t.tDen = std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count(); t.ready = true;
    });
}

void RenderJob::pump(PathTracer& pt, bool wait) {
    while (tail_) {
        Tail& t = *tail_;
        if (!t.ready) { if (!wait) return; std::this_thread::sleep_for(std::chrono::milliseconds(20)); continue; }
        t.th.join(); t.ready = false;
        if (t.stage == 0) {      // tone and lens effects on the graphics card: they only read the filtered picture, so the next picture may already be drawn into the same target
            bool hd = target_.hasDenoised; float bl = target_.denoiseBlend; const size_t n = (size_t)t.w * t.h;
            glTextureSubImage2D(target_.denoised, 0, 0, 0, t.w, t.h, GL_RGBA, GL_FLOAT, t.rgba.data());
            target_.hasDenoised = true; target_.denoiseBlend = 1.f; pt.tonemap(target_, t.rs, -100); target_.hasDenoised = hd; target_.denoiseBlend = bl;
            t.px.resize(n * 4); glGetTextureImage(target_.display, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)t.px.size(), t.px.data()); std::vector<float>().swap(t.rgba);
            t.stage = 1;
            t.th = std::thread([&t] {
                auto a = std::chrono::steady_clock::now(); std::string part = t.file + ".part"; std::error_code ec;
                if (!stbi_write_png(part.c_str(), t.w, t.h, 4, t.px.data(), t.w * 4)) t.error = "Could not write " + t.file;
                else { fs::rename(u8path(part), u8path(t.file), ec); if (ec) t.error = "Could not write " + t.file; }
                char b[80]; snprintf(b, sizeof b, " denoise %.2f write %.2f s", t.tDen, std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count()); t.timing += b; t.ready = true;
            });
        } else { timing_ = t.timing; lastOutput_ = t.file; if (!t.error.empty()) { error_ = t.error; status_ = "Failed: " + t.error; } else if (kind_ == Kind::None) status_ = "Saved " + t.file; tail_.reset(); }
        if (!wait) return;
    }
}

bool RenderJob::step(PathTracer& pt, Denoiser& dn, Scene& scene, double budgetMs) {
    if (kind_ == Kind::None) return false;
    if (pt.busy()) { status_ = "Waiting for the scene"; pt.sync(scene); return true; }      // an empty scene is no reason to wait: the studio is the picture
    auto start = std::chrono::steady_clock::now();
    if (kind_ == Kind::Video && !frameStarted_) {
        applyFrameMotion(scene, frame_);
        target_.reset();
        nextRow_ = 0;
        frameStarted_ = true;
        frameT0_ = std::chrono::steady_clock::now();
    }
    float aspect = (float)target_.w / target_.h;
    CameraParams cam = CameraParams::from(scene.camera, aspect);
    pt.sync(scene); treeSec_ = pt.stats().bvhBuildMs / 1000;
    if (pt.busy()) { status_ = "Waiting for the scene"; return true; }      // this sync started a rebuild: the old model must not be drawn
    if (!pt.failure().empty()) {
        if (mp4_.isOpen()) mp4_.close();
        error_ = pt.failure(); status_ = "Failed: " + error_; restoreScene(scene); kind_ = Kind::None; return false;
    }
    if (steps_++ == 0) tWait_ = elapsed();
    while (true) {
        auto g0 = std::chrono::steady_clock::now();
        int y1 = std::min(nextRow_ + rowsPerTile_, target_.h);
        pt.trace(target_, scene, cam, 1, nextRow_, y1);
        nextRow_ = y1 >= target_.h ? 0 : y1;
        glFinish(); tGpu_ += std::chrono::duration<double>(std::chrono::steady_clock::now() - g0).count();
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        bool frameDone = target_.spp >= samplesGoal_;
        if (kind_ == Kind::Still && still_.timeLimit > 0 && nextRow_ == 0 && elapsed() >= still_.timeLimit && target_.spp > 0) frameDone = true;
        if (frameDone) {
            std::string file;
            static const bool film = getenv("C4DR_FILM") != nullptr;
            pump(pt, true);                                       // the picture before must be on the disk first, and the noise filter free
            if (kind_ == Kind::Still && film && still_.format == 0 && still_.denoise) {
                startTail(dn, scene); restoreScene(scene); status_ = "Finishing " + still_.outPath; kind_ = Kind::None; return false;
            }
            if (kind_ == Kind::Still) {
                bool ok = finishImage(pt, dn, scene, file, false);
                restoreScene(scene);
                lastOutput_ = file;
                status_ = ok ? "Saved " + file : "Failed: " + error_;
                kind_ = Kind::None;
                return false;
            }
            if (!finishImage(pt, dn, scene, file, true)) {
                mp4_.close(); restoreScene(scene); kind_ = Kind::None; status_ = "Failed: " + error_; return false;
            }
            ++frame_;
            frameStarted_ = false;
            if (frame_ >= frames_) {
                mp4_.close();
                restoreScene(scene);
                kind_ = Kind::None;
                status_ = "Saved " + (video_.mp4 ? lastOutput_ : u8str(u8path(video_.outDir) / u8path(video_.baseName + "_frames")));
                if (!video_.mp4) lastOutput_ = u8str(u8path(video_.outDir) / u8path(video_.baseName + "_frames"));
                return false;
            }
            status_ = "Rendering frame " + std::to_string(frame_ + 1) + " / " + std::to_string(frames_);
            return true;
        }
        if (ms > budgetMs) break;
    }
    if (kind_ == Kind::Still) status_ = "Rendering " + std::to_string(target_.spp) + " / " + std::to_string(samplesGoal_) + " samples";
    else pt.tonemap(target_, scene.settings, -100);
    return true;
}

}
