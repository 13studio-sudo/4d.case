// STICKER GRABBER: load a reference photo, draw boxes around its stickers / logos, cut them out (paint removed,
// edges cleaned), save them as transparent PNGs, and place them on the vehicle where they are in the photo.
#include "App.h"
#include "ui/Theme.h"
#include "ui/Icons.h"
#include "util/Utf8.h"
#include <GL/glew.h>
#include <glm/gtc/type_ptr.hpp>
#include <filesystem>
#include <algorithm>

namespace fs = std::filesystem;
namespace cr {

static ImTextureRef gtex(unsigned int t) { return ImTextureRef((ImTextureID)(intptr_t)t); }

static unsigned int uploadImage(const Image& im, unsigned int tex) {
    if (im.empty()) return tex;
    if (tex) glDeleteTextures(1, &tex);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, im.w, im.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, im.px.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return tex;
}

bool App::loadReference(const std::string& path) {
    Image im; std::string err;
    if (!loadImage(path, im, err)) { log(err, 2); return false; }
    for (auto& it : grab.items) if (it.tex) glDeleteTextures(1, &it.tex);
    grab.items.clear();
    grab.ref = std::move(im);
    grab.refPath = path;
    grab.refTex = uploadImage(grab.ref, grab.refTex);
    grab.hasVehicleBox = false;
    grab.zoom = 0; grab.pan = ImVec2(0, 0); grab.selected = -1;
    showGrabber = true;
    log("Reference photo: " + path + " (" + std::to_string(grab.ref.w) + " x " + std::to_string(grab.ref.h) + ")");
    return true;
}

void App::processGrabItem(GrabItem& it) {
    if (grab.ref.empty()) return;
    it.cut = cutout(grab.ref, it.box, it.opt, &it.removed, &it.trimmed);
    it.tex = uploadImage(it.cut, it.tex);
    it.dirty = false;
}

std::string App::saveGrabItem(GrabItem& it) {
    if (it.dirty) processGrabItem(it);
    std::string ref = grab.refPath.empty() ? "reference" : u8str(u8path(grab.refPath).stem());
    fs::path dir = u8path(dataDir("stickers")) / u8path(ref);
    std::error_code ec; fs::create_directories(dir, ec);
    std::string nm = it.name;
    for (auto& c : nm) if (strchr("\\/:*?\"<>|", c)) c = '_';
    std::string path = u8str(dir / u8path(nm + ".png"));
    if (!savePng(path, it.cut)) { log("Could not write " + path, 2); return {}; }
    it.png = path;
    return path;
}

// photo pixel -> a ray that shoots at the vehicle from the photographed side
bool App::refToVehicleRay(glm::vec2 q, int side, bool flip, glm::vec3& origin, glm::vec3& dir, glm::vec3& up, float& unitsPerPx) {
    if (!grab.hasVehicleBox) return false;
    glm::vec4 b = glm::vec4(grab.vehicleBox);
    float bw = std::max(1.f, std::abs(b.z - b.x)), bh = std::max(1.f, std::abs(b.w - b.y));
    float u = (q.x - std::min(b.x, b.z)) / bw;
    // heights use the same scale as lengths, measured up from the ground line (the box's bottom): the photo's vehicle
    // may be taller or lower than the model (rider, screen, stands) without moving the stickers
    float abovePx = std::max(b.y, b.w) - q.y;
    if (flip) u = 1.f - u;
    glm::vec3 lo = glm::vec3(scene.model.xform * glm::vec4(scene.model.bmin, 1)), hi = glm::vec3(scene.model.xform * glm::vec4(scene.model.bmax, 1));
    glm::vec3 mn = glm::min(lo, hi), mx = glm::max(lo, hi);
    float pad = glm::length(mx - mn) + 1.f;
    up = glm::vec3(0, 1, 0);
    float lenPx = (side == 2 || side == 3) ? (mx.z - mn.z) : (mx.x - mn.x);
    float y = mn.y + abovePx * lenPx / bw;
    float v = (std::max(b.y, b.w) - q.y) / bh; (void)v;
    switch (side) {
        case 0: origin = {mn.x + u * (mx.x - mn.x), y, mx.z + pad}; dir = {0, 0, -1}; unitsPerPx = (mx.x - mn.x) / bw; break;
        case 1: origin = {mx.x - u * (mx.x - mn.x), y, mn.z - pad}; dir = {0, 0, 1}; unitsPerPx = (mx.x - mn.x) / bw; break;
        case 2: origin = {mx.x + pad, y, mx.z - u * (mx.z - mn.z)}; dir = {-1, 0, 0}; unitsPerPx = (mx.z - mn.z) / bw; break;
        case 3: origin = {mn.x - pad, y, mn.z + u * (mx.z - mn.z)}; dir = {1, 0, 0}; unitsPerPx = (mx.z - mn.z) / bw; break;
        default: origin = {mn.x + u * (mx.x - mn.x), mx.y + pad, mn.z + (q.y - std::min(b.y, b.w)) / bh * (mx.z - mn.z)}; dir = {0, -1, 0}; up = {0, 0, -1}; unitsPerPx = (mx.x - mn.x) / bw; break;
    }
    return true;
}

int App::placeGrabbed(const std::vector<int>& which, std::string& report) {
    if (!grab.hasVehicleBox) { report = "Mark the vehicle's extent in the photo first (Vehicle box)."; return 0; }
    pushUndo();
    int placed = 0;
    glm::mat3 inv = glm::inverse(glm::mat3(scene.model.xform));
    glm::mat4 invM = glm::inverse(scene.model.xform);
    std::vector<int> list = which;
    if (list.empty()) for (size_t i = 0; i < grab.items.size(); ++i) list.push_back((int)i);
    for (int idx : list) {
        if (idx < 0 || idx >= (int)grab.items.size()) continue;
        auto& it = grab.items[idx];
        if (it.png.empty() || it.dirty) saveGrabItem(it);
        if (it.png.empty()) continue;
        glm::vec2 c((it.trimmed.x + it.trimmed.z) * 0.5f, (it.trimmed.y + it.trimmed.w) * 0.5f);
        int sides = grab.mirror && grab.side < 4 ? 2 : 1;
        for (int sIdx = 0; sIdx < sides; ++sIdx) {
            int side = sIdx == 0 ? grab.side : (grab.side ^ 1);   // +Z <-> -Z, +X <-> -X
            bool flip = sIdx == 0 ? grab.flip : !grab.flip;
            glm::vec3 o, d, up; float k;
            if (!refToVehicleRay(c, side, flip, o, d, up, k)) continue;
            PickResult r;
            if (!pickRay(o, d, r) || r.kind != 1) {
                char buf[200];
                snprintf(buf, sizeof buf, ": nothing there on the vehicle (hit %d, from %.2f %.2f %.2f)\n", r.kind, o.x, o.y, o.z);
                report += it.name + buf;
                continue;
            }
            int partIdx = r.id;
            if (!it.part.empty()) {
                // asked for a specific part: keep shooting through what is in front of it
                for (int tries = 0; tries < 6 && partIdx >= 0 && partIdx < (int)scene.model.parts.size() && scene.model.parts[partIdx].name != it.part; ++tries) {
                    PickResult r2;
                    if (!pickRay(r.worldPos + d * 0.002f, d, r2) || r2.kind != 1) break;
                    r = r2; partIdx = r.id;
                }
            }
            Decal dc;
            dc.image = it.png;
            dc.name = it.name + (sIdx ? " (other side)" : "");
            dc.part = partIdx;
            dc.pos = r.modelPos;
            dc.normal = glm::normalize(r.modelNormal);
            glm::vec3 upm = inv * up;
            if (std::abs(glm::dot(glm::normalize(upm), dc.normal)) > 0.9f) upm = inv * glm::vec3(1, 0, 0);
            dc.up = glm::normalize(upm);
            dc.aspect = (float)it.cut.w / std::max(it.cut.h, 1);
            dc.width = std::max(0.005f, (it.trimmed.z - it.trimmed.x) * k);
            dc.height = dc.width / std::max(dc.aspect, 0.01f);
            dc.depth = std::max(0.01f, 0.25f * std::max(dc.width, dc.height));
            dc.roughness = 0.12f;
            (void)invM;
            scene.decals.push_back(dc);
            ++placed;
        }
    }
    scene.touchDecals();
    markDirty();
    if (placed) sel = {Selection::Decal, (int)scene.decals.size() - 1};
    report += std::to_string(placed) + " stickers placed";
    log(report);
    return placed;
}

void App::drawGrabber() {
    ImGui::SetNextWindowSize(ImVec2(std::min(theme::px(1200), ImGui::GetMainViewport()->WorkSize.x * 0.9f), std::min(theme::px(760), ImGui::GetMainViewport()->WorkSize.y * 0.9f)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("STICKER GRABBER", &showGrabber, ImGuiWindowFlags_NoDocking)) { ImGui::End(); return; }
    // ---- toolbar
    if (ImGui::Button("Open photo...")) {
        auto p = openFileDialog("Images|*.png;*.jpg;*.jpeg;*.bmp;*.tga", "Reference photo");
        if (!p.empty()) loadReference(p);
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", grab.refPath.empty() ? "(drop a photo of the livery here, or Open photo)" : u8str(u8path(grab.refPath).filename()).c_str());
    ImGui::SameLine(0, 20);
    ImGui::RadioButton("Draw sticker boxes", &grab.tool, 0); ImGui::SameLine();
    ImGui::RadioButton("Vehicle box", &grab.tool, 1); ImGui::SameLine();
    ImGui::RadioButton("Pick paint color", &grab.tool, 2);
    ImGui::SameLine(0, 20);
    ImGui::SetNextItemWidth(theme::px(120));
    float zoomPct = grab.zoom <= 0 ? 0 : grab.zoom * 100;
    if (ImGui::SliderFloat("##zoom", &zoomPct, 0, 400, zoomPct <= 0 ? "Fit" : "%.0f%%")) grab.zoom = zoomPct / 100.f;
    ImGui::Separator();

    float sideW = theme::px(385);
    ImVec2 avail = ImGui::GetContentRegionAvail();
    // ---- the photo
    ImGui::BeginChild("photo", ImVec2(avail.x - sideW - 8, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImVec2 cp = ImGui::GetCursorScreenPos(), cs = ImGui::GetContentRegionAvail();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(cp, ImVec2(cp.x + cs.x, cp.y + cs.y), theme::kInput);
    if (!grab.ref.empty()) {
        float fit = std::min(cs.x / grab.ref.w, cs.y / grab.ref.h);
        float z = grab.zoom <= 0 ? fit : grab.zoom;
        ImVec2 isz(grab.ref.w * z, grab.ref.h * z);
        ImVec2 o(cp.x + (cs.x - isz.x) * 0.5f + grab.pan.x, cp.y + (cs.y - isz.y) * 0.5f + grab.pan.y);
        dl->AddImage(gtex(grab.refTex), o, ImVec2(o.x + isz.x, o.y + isz.y));
        ImGui::InvisibleButton("canvas", cs, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonRight);
        bool hov = ImGui::IsItemHovered();
        ImGuiIO& io = ImGui::GetIO();
        auto toImg = [&](ImVec2 m) { return glm::vec2((m.x - o.x) / z, (m.y - o.y) / z); };
        auto toScr = [&](glm::vec2 q) { return ImVec2(o.x + q.x * z, o.y + q.y * z); };
        // pan with middle / right drag, zoom with the wheel
        if (hov && (ImGui::IsMouseDragging(2) || ImGui::IsMouseDragging(1))) { grab.pan.x += io.MouseDelta.x; grab.pan.y += io.MouseDelta.y; }
        if (hov && io.MouseWheel != 0) {
            glm::vec2 before = toImg(io.MousePos);
            grab.zoom = std::clamp((grab.zoom <= 0 ? fit : grab.zoom) * std::pow(1.15f, io.MouseWheel), fit * 0.5f, 8.f);
            float z2 = grab.zoom;
            ImVec2 o2(cp.x + (cs.x - grab.ref.w * z2) * 0.5f + grab.pan.x, cp.y + (cs.y - grab.ref.h * z2) * 0.5f + grab.pan.y);
            ImVec2 after(o2.x + before.x * z2, o2.y + before.y * z2);
            grab.pan.x += io.MousePos.x - after.x; grab.pan.y += io.MousePos.y - after.y;
        }
        // boxes
        for (size_t i = 0; i < grab.items.size(); ++i) {
            auto& it = grab.items[i];
            ImU32 col = (int)i == grab.selected ? theme::kOrange : IM_COL32(255, 220, 0, 200);
            ImVec2 a = toScr(glm::vec2(it.box.x, it.box.y)), b = toScr(glm::vec2(it.box.z, it.box.w));
            dl->AddRect(a, b, col, 0, 0, (int)i == grab.selected ? 2.5f : 1.5f);
            dl->AddText(ImVec2(a.x + 2, a.y - ImGui::GetTextLineHeight()), col, (std::to_string(i) + " " + it.name).c_str());
        }
        if (grab.hasVehicleBox) {
            ImVec2 a = toScr(glm::vec2(grab.vehicleBox.x, grab.vehicleBox.y)), b = toScr(glm::vec2(grab.vehicleBox.z, grab.vehicleBox.w));
            dl->AddRect(a, b, IM_COL32(60, 200, 255, 230), 0, 0, 2.f);
            dl->AddText(ImVec2(a.x + 4, b.y + 2), IM_COL32(60, 200, 255, 230), "vehicle");
        }
        // drawing
        if (hov && ImGui::IsMouseClicked(0)) {
            if (grab.tool == 2) {
                glm::vec2 q = toImg(io.MousePos);
                if (q.x >= 0 && q.y >= 0 && q.x < grab.ref.w && q.y < grab.ref.h && grab.selected >= 0 && grab.selected < (int)grab.items.size()) {
                    const uint8_t* p = grab.ref.at((int)q.x, (int)q.y);
                    auto& it = grab.items[grab.selected];
                    it.opt.background = 1; it.opt.bgColor = glm::vec3(p[0], p[1], p[2]) / 255.f; it.dirty = true;
                }
            } else { grab.dragging = true; grab.dragStart = io.MousePos; }
        }
        if (grab.dragging) {
            ImVec2 a = grab.dragStart, b = io.MousePos;
            dl->AddRect(ImVec2(std::min(a.x, b.x), std::min(a.y, b.y)), ImVec2(std::max(a.x, b.x), std::max(a.y, b.y)),
                        grab.tool == 1 ? IM_COL32(60, 200, 255, 255) : theme::kOrange, 0, 0, 1.5f);
            if (!ImGui::IsMouseDown(0)) {
                grab.dragging = false;
                glm::vec2 qa = toImg(a), qb = toImg(b);
                glm::ivec4 box((int)std::min(qa.x, qb.x), (int)std::min(qa.y, qb.y), (int)std::max(qa.x, qb.x), (int)std::max(qa.y, qb.y));
                box = glm::clamp(box, glm::ivec4(0), glm::ivec4(grab.ref.w, grab.ref.h, grab.ref.w, grab.ref.h));
                if (box.z - box.x > 3 && box.w - box.y > 3) {
                    if (grab.tool == 1) { grab.vehicleBox = box; grab.hasVehicleBox = true; grab.tool = 0; }
                    else {
                        GrabItem it;
                        it.name = "Sticker " + std::to_string(grab.items.size() + 1);
                        it.box = box;
                        processGrabItem(it);
                        grab.items.push_back(std::move(it));
                        grab.selected = (int)grab.items.size() - 1;
                    }
                } else {
                    // a click: select the box under the mouse
                    glm::vec2 q = toImg(io.MousePos);
                    for (size_t i = 0; i < grab.items.size(); ++i) {
                        auto& bx = grab.items[i].box;
                        if (q.x >= bx.x && q.x <= bx.z && q.y >= bx.y && q.y <= bx.w) grab.selected = (int)i;
                    }
                }
            }
        }
        if (hov) {
            glm::vec2 q = toImg(io.MousePos);
            ImGui::SetTooltip("%s\n%d, %d", grab.tool == 0 ? "Drag a box around a sticker / logo" : grab.tool == 1 ? "Drag a box from the front to the back of the vehicle, ground to top"
                                                                                                   : "Click the paint behind the selected sticker", (int)q.x, (int)q.y);
        }
    } else {
        ImGui::InvisibleButton("canvas", cs);
        const char* t = "Drop a photo of the livery here (or Open photo).\nThen drag boxes around the stickers.";
        ImVec2 ts = ImGui::CalcTextSize(t);
        dl->AddText(ImVec2(cp.x + (cs.x - ts.x) * 0.5f, cp.y + (cs.y - ts.y) * 0.5f), theme::kTextDim, t);
    }
    ImGui::EndChild();
    ImGui::SameLine();
    // ---- side panel: the selected cut-out and placement
    ImGui::BeginChild("side", ImVec2(sideW, 0));
    theme::sectionLabel("STICKERS");
    for (size_t i = 0; i < grab.items.size(); ++i) {
        auto& it = grab.items[i];
        if (it.dirty) processGrabItem(it);
        ImGui::PushID((int)i);
        if (ImGui::Selectable("##row", grab.selected == (int)i, 0, ImVec2(0, 34))) grab.selected = (int)i;
        ImVec2 r0 = ImGui::GetItemRectMin();
        ImDrawList* sdl = ImGui::GetWindowDrawList();
        // checkerboard behind the thumbnail
        for (int yy = 0; yy < 4; ++yy) for (int xx = 0; xx < 8; ++xx)
            sdl->AddRectFilled(ImVec2(r0.x + 2 + xx * 8, r0.y + 1 + yy * 8), ImVec2(r0.x + 10 + xx * 8, r0.y + 9 + yy * 8), ((xx + yy) & 1) ? IM_COL32(200, 200, 200, 255) : IM_COL32(235, 235, 235, 255));
        if (it.tex) {
            float k = std::min(64.f / std::max(it.cut.w, 1), 32.f / std::max(it.cut.h, 1));
            sdl->AddImage(gtex(it.tex), ImVec2(r0.x + 2, r0.y + 1), ImVec2(r0.x + 2 + it.cut.w * k, r0.y + 1 + it.cut.h * k));
        }
        sdl->AddText(ImVec2(r0.x + 74, r0.y + 9), theme::kText, (std::to_string(i) + "  " + it.name).c_str());
        ImGui::PopID();
    }
    if (grab.items.empty()) ImGui::TextDisabled("No stickers yet: drag boxes on the photo.");
    if (grab.selected >= 0 && grab.selected < (int)grab.items.size()) {
        auto& it = grab.items[grab.selected];
        theme::sectionLabel("SELECTED");
        char nm[96]; snprintf(nm, sizeof nm, "%s", it.name.c_str());
        if (ImGui::InputText("Name", nm, sizeof nm)) { it.name = nm; it.png.clear(); }
        const char* bgm[] = {"Auto (paint around it)", "Picked color", "None (keep the rectangle)"};
        if (ImGui::Combo("Remove", &it.opt.background, bgm, 3)) it.dirty = true;
        if (it.opt.background == 1) {
            if (ImGui::ColorEdit3("Paint color", glm::value_ptr(it.opt.bgColor), ImGuiColorEditFlags_NoInputs)) it.dirty = true;
            ImGui::SameLine(); ImGui::TextDisabled("(or Pick paint color)");
        }
        if (ImGui::SliderFloat("Tolerance", &it.opt.tolerance, 0.02f, 0.6f)) it.dirty = true;
        if (ImGui::SliderFloat("Edge softness", &it.opt.softness, 0.05f, 2.f)) it.dirty = true;
        if (ImGui::Checkbox("Clean edges (despill)", &it.opt.despill)) it.dirty = true;
        ImGui::SameLine();
        if (ImGui::Checkbox("Trim", &it.opt.trim)) it.dirty = true;
        // large preview on a checkerboard
        ImVec2 p0 = ImGui::GetCursorScreenPos();
        float pw = ImGui::GetContentRegionAvail().x, ph = 150;
        ImDrawList* sdl = ImGui::GetWindowDrawList();
        for (float yy = 0; yy < ph; yy += 10) for (float xx = 0; xx < pw; xx += 10)
            sdl->AddRectFilled(ImVec2(p0.x + xx, p0.y + yy), ImVec2(p0.x + std::min(xx + 10, pw), p0.y + std::min(yy + 10, ph)),
                               (((int)(xx / 10) + (int)(yy / 10)) & 1) ? IM_COL32(190, 190, 190, 255) : IM_COL32(240, 240, 240, 255));
        if (it.tex) {
            float k = std::min(pw / std::max(it.cut.w, 1), ph / std::max(it.cut.h, 1));
            float w = it.cut.w * k, h = it.cut.h * k;
            sdl->AddImage(gtex(it.tex), ImVec2(p0.x + (pw - w) * 0.5f, p0.y + (ph - h) * 0.5f), ImVec2(p0.x + (pw + w) * 0.5f, p0.y + (ph + h) * 0.5f));
        }
        ImGui::Dummy(ImVec2(pw, ph));
        ImGui::TextDisabled("%d x %d px", it.cut.w, it.cut.h);
        if (ImGui::Button("Save PNG")) { auto p = saveGrabItem(it); if (!p.empty()) log("Saved " + p); }
        ImGui::SameLine();
        if (ImGui::Button("Place by clicking...")) { auto p = saveGrabItem(it); if (!p.empty()) beginStickerPlacement(p); }
        ImGui::SameLine();
        if (ImGui::Button("Delete")) {
            if (it.tex) glDeleteTextures(1, &it.tex);
            grab.items.erase(grab.items.begin() + grab.selected);
            grab.selected = -1;
        }
    }
    theme::sectionLabel("PLACE WHERE THEY ARE IN THE PHOTO");
    ImGui::TextWrapped("For a side / top view photo: mark the vehicle box (front to back, ground to top) and the side the photo shows.");
    const char* sides[] = {"Side seen from +Z", "Side seen from -Z", "Side seen from +X", "Side seen from -X", "Top"};
    ImGui::Combo("Photo shows", &grab.side, sides, 5);
    ImGui::Checkbox("Vehicle faces the other way (mirror)", &grab.flip);
    ImGui::Checkbox("Also on the other side", &grab.mirror);
    ImGui::BeginDisabled(!grab.hasVehicleBox || grab.items.empty());
    if (theme::accentButton("Place all on the vehicle")) { std::string rep; placeGrabbed({}, rep); }
    ImGui::SameLine();
    if (ImGui::Button("Place selected") && grab.selected >= 0) { std::string rep; placeGrabbed({grab.selected}, rep); }
    ImGui::EndDisabled();
    if (!grab.hasVehicleBox) ImGui::TextDisabled("Vehicle box: not set (tool above).");
    ImGui::TextDisabled("Tip: set the camera to the same side first to check (side view).");
    ImGui::EndChild();
    ImGui::End();
}

}
