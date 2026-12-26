// BROWSER, PROPERTIES, LIBRARY, Viewport, LOG, import dialog, About.
#include "App.h"
#include "ui/Theme.h"
#include "ui/Icons.h"
#include "util/Utf8.h"
#include "scene/Layers.h"
#include <imgui_internal.h>
#include <ImGuizmo.h>
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/component_wise.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <glm/gtx/euler_angles.hpp>
#include <filesystem>
#include <algorithm>
#include <cmath>

namespace fs = std::filesystem;
namespace cr {

static ImTextureRef tex(GLuint t) { return ImTextureRef((ImTextureID)(intptr_t)t); }

// edit helpers: push an undo step when a widget starts editing, mark dirty when it changes
#define UNDO_ON_ACTIVATE() do { if (ImGui::IsItemActivated()) pushUndo(); } while (0)

// ------------------------------------------------------------------ BROWSER
void App::drawBrowser() {
    if (!ImGui::Begin("BROWSER", &showBrowser)) { ImGui::End(); return; }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto eye = [&](const char* id, bool& v) {
        float s = ImGui::GetTextLineHeight();
        ImVec2 p = ImGui::GetCursorScreenPos();
        bool c = ImGui::InvisibleButton(id, ImVec2(s, s));
        drawIcon(dl, v ? Icon::Eye : Icon::EyeOff, ImVec2(p.x + s * 0.5f, p.y + s * 0.5f), s * 0.8f, v ? theme::kText : theme::kTextDim);
        if (c) v = !v;
        ImGui::SameLine(0, 4);
        return c;
    };
    auto icon = [&](Icon ic) {
        float s = ImGui::GetTextLineHeight();
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(s, s));
        drawIcon(dl, ic, ImVec2(p.x + s * 0.5f, p.y + s * 0.5f), s * 0.85f, theme::kOrange);
        ImGui::SameLine(0, 5);
    };
    auto row = [](const std::string& name, bool on) { ImGui::Selectable((name + "###row").c_str(), on); };   // as in 4D CASE
    if (ImGui::TreeNodeEx(("##root"), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth, "%s", scene.name.c_str())) {
        icon(Icon::Globe);
        ImGui::PushID("env"); row("Environment", sel.is(Selection::Environment)); ImGui::PopID();
        if (ImGui::IsItemClicked()) sel = {Selection::Environment, 0};
        icon(Icon::Floor);
        ImGui::PushID("Floor"); row("Floor", sel.is(Selection::Floor)); ImGui::PopID();
        if (ImGui::IsItemClicked()) sel = {Selection::Floor, 0};
        icon(Icon::Camera);
        ImGui::PushID("Camera"); row("Camera", sel.is(Selection::Camera)); ImGui::PopID();
        if (ImGui::IsItemClicked()) sel = {Selection::Camera, 0};

        if (ImGui::TreeNodeEx("Lights & boards", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
            auto lightRow = [&](size_t i) {
                auto& l = scene.lights[i];
                ImGui::PushID((int)i);
                if (eye("eye", l.enabled)) { scene.touchLights(); markDirty(); }
                icon(l.type == LightType::Softbox ? Icon::Softbox : l.type == LightType::Strip ? Icon::Strip : l.type == LightType::Flag ? Icon::Flag : Icon::Board);
                row(l.name, sel.is(Selection::Light, (int)i));
                if (ImGui::IsItemClicked()) sel = {Selection::Light, (int)i};
                if (ImGui::BeginPopupContextItem()) {
                    if (ImGui::MenuItem("Duplicate")) { sel = {Selection::Light, (int)i}; duplicateSelection(); }
                    if (ImGui::MenuItem("Delete")) { sel = {Selection::Light, (int)i}; deleteSelection(); }
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            };
            std::vector<std::string> groups;
            for (size_t i = 0; i < scene.lights.size(); ++i) {
                const auto& g = scene.lights[i].group;
                if (g.empty()) lightRow(i);
                else if (std::find(groups.begin(), groups.end(), g) == groups.end()) groups.push_back(g);
            }
            for (auto& g : groups) {
                ImGui::PushID(g.c_str());
                bool allOn = true;
                for (auto& l : scene.lights) if (l.group == g && !l.enabled) allOn = false;
                bool v = allOn;
                if (eye("geye", v)) { for (auto& l : scene.lights) if (l.group == g) l.enabled = v; scene.touchLights(); markDirty(); }
                icon(Icon::Folder);
                if (ImGui::TreeNodeEx("grp", ImGuiTreeNodeFlags_SpanAvailWidth, "%s", g.c_str())) {
                    for (size_t i = 0; i < scene.lights.size(); ++i) if (scene.lights[i].group == g) lightRow(i);
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
        std::string modelLabel = "Model: " + scene.model.name;
        bool modelOpen = ImGui::TreeNodeEx("##model", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth |
                                                          (sel.is(Selection::Model) ? ImGuiTreeNodeFlags_Selected : 0), "%s", modelLabel.c_str());
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) sel = {Selection::Model, 0};
        if (modelOpen) {
            for (size_t i = 0; i < scene.model.parts.size(); ++i) {
                auto& p = scene.model.parts[i];
                ImGui::PushID((int)i + 10000);
                if (eye("eye", p.visible)) { scene.touchXform(); markDirty(); }
                icon(Icon::Part);
                row(p.name, sel.is(Selection::Part, (int)i));
                if (ImGui::IsItemClicked()) sel = {Selection::Part, (int)i};
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload("CR_MAT")) {
                        int li = *(const int*)pl->Data;
                        if (li >= 0 && li < (int)library.items.size()) assignMaterial((int)i, *library.items[li]);
                    }
                    ImGui::EndDragDropTarget();
                }
                if (ImGui::IsItemHovered() && p.material >= 0 && p.material < (int)scene.materials.size())
                    ImGui::SetTooltip("%s\n%zu triangles\nmaterial: %s", p.name.c_str(), p.triCount(), scene.materials[p.material]->name.c_str());
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
        if (!scene.decals.empty() && ImGui::TreeNodeEx("Stickers", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
            for (size_t i = 0; i < scene.decals.size(); ++i) {
                auto& d = scene.decals[i];
                ImGui::PushID((int)i + 40000);
                if (eye("eye", d.visible)) { scene.touchDecals(); markDirty(); }
                icon(Icon::Sticker);
                row(d.name, sel.is(Selection::Decal, (int)i));
                if (ImGui::IsItemClicked()) sel = {Selection::Decal, (int)i};
                if (ImGui::BeginPopupContextItem()) {
                    if (ImGui::MenuItem("Duplicate")) duplicateSticker((int)i);
                    if (ImGui::MenuItem("Delete")) { deleteSticker((int)i); ImGui::EndPopup(); ImGui::PopID(); break; }
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
        if (ImGui::TreeNodeEx("Materials in use", ImGuiTreeNodeFlags_SpanAvailWidth)) {
            for (size_t i = 0; i < scene.materials.size(); ++i) {
                auto& m = scene.materials[i];
                ImGui::PushID((int)i + 20000);
                float s = ImGui::GetTextLineHeight();
                if (m->previewTex) { ImGui::Image(tex(m->previewTex), ImVec2(s, s)); ImGui::SameLine(0, 5); }
                row(m->name, sel.is(Selection::Material, (int)i));
                if (ImGui::IsItemClicked()) sel = {Selection::Material, (int)i};
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
        if (!scene.views.empty() && ImGui::TreeNodeEx("Saved views", ImGuiTreeNodeFlags_SpanAvailWidth)) {
            for (size_t i = 0; i < scene.views.size(); ++i) {
                ImGui::PushID((int)i + 30000);
                icon(Icon::Camera);
                row(scene.views[i].name, false);
                if (ImGui::IsItemClicked()) { pushUndo(); scene.camera = scene.views[i].cam; scene.touchCam(); }
                if (ImGui::BeginPopupContextItem()) {
                    if (ImGui::MenuItem("Update from the current camera")) { pushUndo(); scene.views[i].cam = scene.camera; markDirty(); }
                    if (ImGui::MenuItem("Delete")) { pushUndo(); scene.views.erase(scene.views.begin() + i); markDirty(); ImGui::EndPopup(); ImGui::PopID(); break; }
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
        ImGui::TreePop();
    }
    ImGui::End();
}

// ------------------------------------------------------------------ PROPERTIES
static bool colorEdit(const char* label, glm::vec3& linear) {
    // edit in sRGB like other DCC tools, store linear
    glm::vec3 s = glm::pow(glm::clamp(linear, 0.f, 1000.f), glm::vec3(1.f / 2.2f));
    bool r = ImGui::ColorEdit3(label, glm::value_ptr(s), ImGuiColorEditFlags_Float | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_PickerHueWheel);
    if (r) linear = glm::pow(s, glm::vec3(2.2f));
    return r;
}

void App::setCondition(int id, float strength, bool floorToo) {
    pushUndo();
    applyCondition(scene, id, strength, floorToo);
    markDirty();
}

// the stack of layers on a material or on the floor; true when something changed
bool App::drawLayers(std::vector<MaterialLayer>& v) {
    bool ch = false;
    auto done = [&](bool c) { UNDO_ON_ACTIVATE(); ch |= c; };
    ImGui::PushID("layers");
    if (ImGui::Button("Add layer")) ImGui::OpenPopup("AddLayer");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Dust, mud, scratches, drops ... stack as many as you like");
    ImGui::SameLine();
    ImGui::BeginDisabled(v.empty());
    if (ImGui::Button("Copy all")) copiedLayers_ = v;
    ImGui::SameLine();
    if (ImGui::Button("Clear")) { pushUndo(); v.clear(); ch = true; }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(copiedLayers_.empty());
    if (ImGui::Button("Paste")) { pushUndo(); v.insert(v.end(), copiedLayers_.begin(), copiedLayers_.end()); ch = true; }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add the copied layers to this material");
    ImGui::EndDisabled();
    if (ImGui::BeginPopup("AddLayer")) {
        for (size_t i = 0; i < layerNames().size(); ++i) {
            if (ImGui::Selectable(layerNames()[i].c_str())) {
                pushUndo();
                MaterialLayer l = makeLayer((LayerKind)i); l.seed = (int)v.size() * 7 + 3;
                v.push_back(l); ch = true;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", layerAbout()[i].c_str());
        }
        ImGui::EndPopup();
    }
    if (v.empty()) ImGui::TextDisabled("No layers: a perfect, clean surface.");
    int move = 0, at = -1, drop = -1, dup = -1;
    for (int i = (int)v.size() - 1; i >= 0; --i) {      // the outermost layer on top, like the real thing
        MaterialLayer& l = v[i];
        ImGui::PushID(i);
        done(ImGui::Checkbox("##on", &l.enabled));
        ImGui::SameLine();
        const float bw = ImGui::GetFrameHeight(), sp = ImGui::GetStyle().ItemInnerSpacing.x;
        bool open = ImGui::TreeNodeEx("##layer", ImGuiTreeNodeFlags_AllowOverlap | ImGuiTreeNodeFlags_FramePadding | ImGuiTreeNodeFlags_SpanAvailWidth, "%s", layerNames()[(int)l.kind].c_str());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", layerAbout()[(int)l.kind].c_str());
        ImGui::SameLine(ImGui::GetContentRegionMax().x - bw * 4 - sp * 3);
        ImGui::BeginDisabled(i == (int)v.size() - 1);
        if (ImGui::ArrowButton("up", ImGuiDir_Up)) { move = 1; at = i; }
        ImGui::EndDisabled();
        ImGui::SameLine(0, sp);
        ImGui::BeginDisabled(i == 0);
        if (ImGui::ArrowButton("down", ImGuiDir_Down)) { move = -1; at = i; }
        ImGui::EndDisabled();
        ImGui::SameLine(0, sp);
        if (ImGui::Button("+", ImVec2(bw, 0))) dup = i;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Duplicate");
        ImGui::SameLine(0, sp);
        if (ImGui::Button("x", ImVec2(bw, 0))) drop = i;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Delete this layer");
        if (open) {
            const LayerKind k = l.kind;
            const bool deposit = k == LayerKind::Dust || k == LayerKind::Mud || k == LayerKind::Scratches || k == LayerKind::Chips || k == LayerKind::EdgeWear ||
                                 k == LayerKind::Streaks || k == LayerKind::Paint || k == LayerKind::Texture;
            done(ImGui::SliderFloat("Amount", &l.amount, 0, 1));
            if (k != LayerKind::Dust && k != LayerKind::OrangePeel) done(ImGui::SliderFloat("Coverage", &l.coverage, 0, 1));
            done(ImGui::SliderFloat("Size", &l.scale, 0.1f, 10, "x %.2f", ImGuiSliderFlags_Logarithmic));
            if (k != LayerKind::Dust && k != LayerKind::OrangePeel && k != LayerKind::Swirl && k != LayerKind::Smudges && k != LayerKind::Wet && k != LayerKind::Streaks)
                done(ImGui::SliderFloat("Relief", &l.height, 0, 2));
            if (deposit) {
                done(colorEdit("Color", l.color));
                if (k != LayerKind::Scratches) done(ImGui::SliderFloat("Roughness", &l.roughness, 0, 1));
            }
            if (k == LayerKind::EdgeWear || k == LayerKind::Paint || k == LayerKind::Texture) done(ImGui::SliderFloat("Metallic", &l.metallic, 0, 1));
            if (k == LayerKind::Texture) {
                auto row = [&](const char* label, std::string& path) {
                    ImGui::PushID(label);
                    std::string shown = path.empty() ? "(none)" : u8str(u8path(path).filename());
                    if (ImGui::Button(shown.c_str(), ImVec2(ImGui::CalcItemWidth(), 0))) { auto p = openFileDialog("Images|*.png;*.jpg;*.jpeg;*.tga;*.bmp", label); if (!p.empty()) { pushUndo(); path = p; ch = true; } }
                    ImGui::SameLine(0, sp); ImGui::TextUnformatted(label);
                    ImGui::PopID();
                };
                row("Color map", l.texBase); row("Roughness map", l.texRough); row("Normal map", l.texNormal);
                done(ImGui::SliderFloat("Tiles per metre", &l.texScale, 0.05f, 100, "%.2f", ImGuiSliderFlags_Logarithmic));
            }
            if (k == LayerKind::Streaks || k == LayerKind::Mud || k == LayerKind::Scratches || k == LayerKind::Smudges)
                done(ImGui::SliderFloat("Direction", &l.direction, -180, 180, "%.0f deg"));
            done(ImGui::SliderFloat("Patchiness", &l.breakup, 0, 1));
            ImGui::TextDisabled("Where (all 0 = everywhere)");
            done(ImGui::SliderFloat("Facing up", &l.up, 0, 1));
            done(ImGui::SliderFloat("Low down", &l.low, 0, 1));
            if (l.low > 0.f) done(ImGui::SliderFloat("Up to", &l.lowHeight, 0.05f, 5, "%.2f m", ImGuiSliderFlags_Logarithmic));
            done(ImGui::SliderFloat("Crevices", &l.crevice, 0, 1));
            done(ImGui::SliderFloat("Edges", &l.edge, 0, 1));
            if (ImGui::Button("Another pattern")) { pushUndo(); l.seed = (l.seed * 31 + 17) % 997; ch = true; }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    if (at >= 0) { pushUndo(); std::swap(v[at], v[at + move]); ch = true; }
    if (dup >= 0) { pushUndo(); MaterialLayer l = v[dup]; l.seed += 5; l.group.clear(); v.insert(v.begin() + dup + 1, l); ch = true; }
    if (drop >= 0) { pushUndo(); v.erase(v.begin() + drop); ch = true; }
    ImGui::PopID();
    return ch;
}

void App::drawMaterialEditor(Material& m, bool sceneMaterial) {
    bool ch = false;
    auto done = [&](bool c) { UNDO_ON_ACTIVATE(); ch |= c; };
    if (m.previewTex) { ImGui::Image(tex(m.previewTex), ImVec2(theme::px(103), theme::px(103))); ImGui::SameLine(); }
    ImGui::BeginGroup();
    char name[128]; snprintf(name, sizeof name, "%s", m.name.c_str());
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputText("##name", name, sizeof name, ImGuiInputTextFlags_EnterReturnsTrue)) { pushUndo(); m.name = name; ch = true; }
    const char* kinds[] = {"Standard", "Car paint", "Metal", "Glass", "Ghost", "Rubber", "Plastic", "Carbon", "Emissive", "Leather", "Fabric",
                           "Wood", "Concrete", "Grid", "Turntable", "Garage tiles", "Rough concrete",
                           "Cast metal", "Tyre rubber (worn)", "Hot exhaust metal", "Nylon", "Nylon honeycomb", "Machined metal", "Carbon plate", "Foam", "Flake paint", "Studio sweep"};
    int k = (int)m.kind;
    ImGui::SetNextItemWidth(-1);
    if (ImGui::Combo("##kind", &k, kinds, IM_ARRAYSIZE(kinds))) { pushUndo(); m.kind = (MatKind)k; ch = true; }
    if (ImGui::Button("Save to library")) {
        Material c = m; if (c.category.empty() || c.builtin) c.category = "My Materials";
        std::string err;
        if (library.saveUser(c, &err)) log("Saved " + c.name + " to the library"); else log(err, 2);
    }
    ImGui::EndGroup();
    ImGui::PushItemWidth(-theme::px(118));
    theme::sectionLabel("LAYERS");
    ch |= drawLayers(m.layers);
    theme::sectionLabel("BASE");
    done(colorEdit("Color", m.baseColor));
    done(ImGui::SliderFloat("Metallic", &m.metallic, 0, 1));
    done(ImGui::SliderFloat("Roughness", &m.roughness, 0, 1));
    done(ImGui::SliderFloat("Specular", &m.specular, 0, 2));
    done(ImGui::SliderFloat("IOR", &m.ior, 1.0f, 2.5f));
    theme::sectionLabel("CLEAR COAT");
    done(ImGui::SliderFloat("Coat", &m.clearcoat, 0, 1));
    done(ImGui::SliderFloat("Coat roughness", &m.clearcoatRoughness, 0, 1));
    theme::sectionLabel("METALLIC FLAKES");
    done(ImGui::SliderFloat("Flakes", &m.flakeAmount, 0, 1));
    done(colorEdit("Flake color", m.flakeColor));
    done(ImGui::SliderFloat("Flake size", &m.flakeScale, 500, 20000, "%.0f /m", ImGuiSliderFlags_Logarithmic));
    done(ImGui::SliderFloat("Flake roughness", &m.flakeRoughness, 0.02f, 1));
    done(ImGui::SliderFloat("Flake spread", &m.flakeSpread, 0, 1));
    theme::sectionLabel("TRANSMISSION");
    done(ImGui::SliderFloat("Transmission", &m.transmission, 0, 1));
    done(colorEdit("Tint", m.transColor));
    done(ImGui::Checkbox("Thin shell (no refraction)", &m.thinWalled));
    done(ImGui::SliderFloat("Opacity", &m.opacity, 0, 1));
    theme::sectionLabel("EMISSION");
    done(colorEdit("Emission color", m.emission));
    done(ImGui::SliderFloat("Strength", &m.emissionStrength, 0, 200, "%.1f", ImGuiSliderFlags_Logarithmic));
    theme::sectionLabel("PATTERN / TEXTURES");
    done(ImGui::SliderFloat("Pattern", &m.pattern, 0, 1));
    done(colorEdit("Pattern color", m.patternColor));
    done(ImGui::SliderFloat("Scale", &m.texScale, 0.01f, 5000, "%.2f", ImGuiSliderFlags_Logarithmic));
    const char* maps[] = {"UV", "Box (triplanar)"};
    done(ImGui::Combo("Mapping", &m.mapping, maps, 2));
    done(ImGui::SliderFloat("Normal strength", &m.normalStrength, 0, 3));
    auto texRow = [&](const char* label, std::string& path) {
        ImGui::PushID(label);
        ImGui::TextUnformatted(label);
        ImGui::SameLine(theme::px(118));
        std::string shown = path.empty() ? "(none)" : u8str(u8path(path).filename());
        if (ImGui::Button(shown.c_str(), ImVec2(-ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x, 0))) {
            auto p = openFileDialog("Images|*.png;*.jpg;*.jpeg;*.tga;*.bmp", label);
            if (!p.empty()) { pushUndo(); path = p; ch = true; }
        }
        ImGui::SameLine();
        if (ImGui::Button("x")) { pushUndo(); path.clear(); ch = true; }
        ImGui::PopID();
    };
    texRow("Base color", m.texBase);
    texRow("Roughness", m.texRough);
    texRow("Normal", m.texNormal);
    texRow("Metalness", m.texMetal);
    ImGui::PopItemWidth();
    if (ch) {
        m.previewDirty = true;
        if (sceneMaterial) { scene.touchMat(); markDirty(); }
    }
}

void App::drawProperties() {
    if (!ImGui::Begin("PROPERTIES", &showProperties)) { ImGui::End(); return; }
    auto mark = [&](bool c, int what) {
        UNDO_ON_ACTIVATE();
        if (!c) return;
        markDirty();
        if (what == 0) scene.touchLights();
        else if (what == 1) { scene.touchMat(); scene.touchLights(); }
        else if (what == 2) scene.touchEnv();
        else if (what == 3) scene.touchCam();
    };
    ImGui::PushItemWidth(-theme::px(128));
    switch (sel.kind) {
    case Selection::Light: {
        if (sel.index < 0 || sel.index >= (int)scene.lights.size()) break;
        auto& l = scene.lights[sel.index];
        char name[128]; snprintf(name, sizeof name, "%s", l.name.c_str());
        if (ImGui::InputText("Name", name, sizeof name)) { l.name = name; markDirty(); }
        const char* types[] = {"Softbox", "Strip light", "Reflection board", "Black flag", "Wall / panel"};
        int t = (int)l.type;
        if (ImGui::Combo("Type", &t, types, 5)) { pushUndo(); l.type = (LightType)t; scene.touchLights(); scene.touchMat(); markDirty(); }
        mark(ImGui::Checkbox("On", &l.enabled), 0);
        theme::sectionLabel("PLACEMENT");
        bool place = false;
        if (ImGui::Checkbox("Aimed at the vehicle", &l.aimed)) { pushUndo(); place = true; }
        if (l.aimed) {
            place |= ImGui::SliderFloat("Around", &l.azimuth, -180, 180, "%.0f deg"); UNDO_ON_ACTIVATE();
            place |= ImGui::SliderFloat("Height", &l.elevation, -10, 90, "%.0f deg"); UNDO_ON_ACTIVATE();
            place |= ImGui::SliderFloat("Distance", &l.distance, 0.3f, 30, "%.2f m", ImGuiSliderFlags_Logarithmic); UNDO_ON_ACTIVATE();
            place |= ImGui::SliderFloat("Roll", &l.roll, -180, 180, "%.0f deg"); UNDO_ON_ACTIVATE();
            if (ImGui::Button("Aim at the vehicle center")) {
                pushUndo();
                glm::vec3 c = glm::vec3(scene.model.xform * glm::vec4((scene.model.bmin + scene.model.bmax) * 0.5f, 1));
                l.target = c; place = true;
            }
        } else ImGui::TextDisabled("Free placement: use the gizmo in the viewport.");
        if (place) { l.updateXform(); scene.touchLights(); markDirty(); }
        theme::sectionLabel("SIZE");
        mark(ImGui::SliderFloat("Width", &l.width, 0.02f, 20, "%.2f m", ImGuiSliderFlags_Logarithmic), 0);
        mark(ImGui::SliderFloat("Height##h", &l.height, 0.02f, 20, "%.2f m", ImGuiSliderFlags_Logarithmic), 0);
        if (l.type == LightType::Softbox || l.type == LightType::Strip) {
            theme::sectionLabel("LIGHT");
            mark(ImGui::SliderFloat("Intensity", &l.intensity, 0, 200, "%.2f", ImGuiSliderFlags_Logarithmic), 0);
            mark(ImGui::SliderFloat("Temperature", &l.temperature, 1800, 12000, "%.0f K"), 0);
            mark(colorEdit("Tint", l.color), 0);
            mark(ImGui::SliderFloat("Soft edges", &l.edgeSoftness, 0, 1), 0);
            if (l.edgeSoftness > 0) mark(ImGui::SliderFloat("Edge brightness", &l.edgeLevel, 0, 1), 0);
            mark(ImGui::SliderFloat("Beam angle", &l.spread, 5, 180, "%.0f deg"), 0);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("180 = open softbox. Smaller = honeycomb grid / spotlight:\nthe light stays in a cone and draws a pool on the floor or a beam on a wall.");
            mark(ImGui::Checkbox("Visible to the camera", &l.visibleToCamera), 0);
            mark(ImGui::Checkbox("Two-sided", &l.twoSided), 0);
        } else {
            theme::sectionLabel("SURFACE");
            mark(colorEdit("Color", l.color), 1);
            if (l.type == LightType::Wall) mark(ImGui::SliderFloat("Roughness", &l.roughness, 0.02f, 1), 1);
        }
        break;
    }
    case Selection::Part: {
        if (sel.index < 0 || sel.index >= (int)scene.model.parts.size()) break;
        auto& p = scene.model.parts[sel.index];
        ImGui::TextUnformatted(p.name.c_str());
        ImGui::TextDisabled("%zu triangles%s", p.triCount(), p.group.empty() ? "" : ("  |  " + p.group).c_str());
        if (ImGui::Checkbox("Visible", &p.visible)) { pushUndo(); scene.touchXform(); markDirty(); }
        theme::sectionLabel("MATERIAL");
        std::vector<const char*> names;
        for (auto& m : scene.materials) names.push_back(m->name.c_str());
        int mi = p.material;
        if (ImGui::Combo("Material", &mi, names.data(), (int)names.size())) { pushUndo(); p.material = mi; scene.touchGeom(); markDirty(); }
        if (ImGui::Button("Use a copy (edit this part only)")) {
            pushUndo();
            Material c = *scene.materials[p.material];
            c.name = p.name + " " + c.name; c.previewTex = 0;
            p.material = scene.addMaterial(c);
            scene.touchGeom(); markDirty();
        }
        ImGui::Separator();
        if (p.material >= 0 && p.material < (int)scene.materials.size()) drawMaterialEditor(*scene.materials[p.material], true);
        theme::sectionLabel("PLACEMENT");
        glm::vec3 pos = glm::vec3(p.xform[3]);
        if (ImGui::DragFloat3("Offset (m)", glm::value_ptr(pos), 0.002f)) { p.xform[3] = glm::vec4(pos, 1); scene.touchXform(); markDirty(); }
        UNDO_ON_ACTIVATE();
        if (ImGui::Button("Reset placement")) { pushUndo(); p.xform = glm::mat4(1); scene.touchXform(); markDirty(); }
        break;
    }
    case Selection::Model: {
        ImGui::TextUnformatted(scene.model.name.c_str());
        ImGui::TextDisabled("%zu parts, %zu triangles", scene.model.parts.size(), scene.model.triCount());
        glm::vec3 ext = scene.model.bmax - scene.model.bmin;
        ImGui::TextDisabled("%.3f x %.3f x %.3f m", ext.x, ext.y, ext.z);
        if (!scene.model.sourcePath.empty()) ImGui::TextWrapped("%s", scene.model.sourcePath.c_str());
        theme::sectionLabel("CONDITION");
        {
            static float strength = 1.f; static bool withFloor = true; static int last = -1;
            ImGui::TextDisabled("Puts a stack of layers on every material.");
            for (int i = 0; i < (int)conditionNames().size(); ++i) {
                if (ImGui::Selectable(conditionNames()[i].c_str(), last == i)) { last = i; setCondition(i, strength, withFloor); }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", conditionAbout()[i].c_str());
            }
            ImGui::SliderFloat("Strength", &strength, 0.1f, 2.f, "x %.2f");
            if (ImGui::IsItemDeactivatedAfterEdit() && last > 0) setCondition(last, strength, withFloor);
            ImGui::Checkbox("The floor too", &withFloor);
        }
        theme::sectionLabel("PLACEMENT IN THE STUDIO");
        glm::vec3 pos = glm::vec3(scene.model.xform[3]);
        if (ImGui::DragFloat3("Position (m)", glm::value_ptr(pos), 0.005f)) { scene.model.xform[3] = glm::vec4(pos, 1); markDirty(); }
        UNDO_ON_ACTIVATE();
        float yaw = glm::degrees(std::atan2(scene.model.xform[0][2], scene.model.xform[0][0]));
        float y2 = -yaw;
        if (ImGui::SliderFloat("Turn", &y2, -180, 180, "%.0f deg")) {
            glm::vec3 c = (scene.model.bmin + scene.model.bmax) * 0.5f; c.y = 0;
            glm::mat4 r = glm::translate(glm::mat4(1), glm::vec3(pos.x + c.x, pos.y, pos.z + c.z)) * glm::rotate(glm::mat4(1), glm::radians(y2), glm::vec3(0, 1, 0)) *
                          glm::translate(glm::mat4(1), -c);
            scene.model.xform = r; markDirty();
        }
        UNDO_ON_ACTIVATE();
        auto rot = [&](glm::vec3 axis) {
            pushUndo();
            glm::vec3 c = (scene.model.bmin + scene.model.bmax) * 0.5f;
            for (auto& part : scene.model.parts) {
                glm::mat4 r = glm::translate(glm::mat4(1), c) * glm::rotate(glm::mat4(1), glm::radians(90.f), axis) * glm::translate(glm::mat4(1), -c);
                for (auto& v : part.pos) v = glm::vec3(r * glm::vec4(v, 1));
                for (auto& n : part.nrm) n = glm::normalize(glm::mat3(r) * n);
                part.computeBounds();
            }
            scene.model.computeBounds();
            float dy = -scene.model.bmin.y;
            for (auto& part : scene.model.parts) { for (auto& v : part.pos) v.y += dy; part.computeBounds(); }
            scene.model.computeBounds();
            scene.touchGeom(); markDirty(); fitView();
        };
        ImGui::TextDisabled("Wrong up axis? Turn the model 90 degrees:");
        if (ImGui::Button("X +90")) rot({1, 0, 0}); ImGui::SameLine();
        if (ImGui::Button("Y +90")) rot({0, 1, 0}); ImGui::SameLine();
        if (ImGui::Button("Z +90")) rot({0, 0, 1});
        if (ImGui::Button("Reset placement")) { pushUndo(); scene.model.xform = glm::mat4(1); markDirty(); }
        break;
    }
    case Selection::Floor: {
        auto& f = scene.floor;
        mark(ImGui::Checkbox("Floor", &f.enabled), 1);
        mark(colorEdit("Color", f.color), 1);
        mark(ImGui::SliderFloat("Reflection", &f.reflectivity, 0, 1), 1);
        mark(ImGui::SliderFloat("Blur", &f.roughness, 0, 0.6f), 1);
        mark(ImGui::SliderFloat("Fade radius", &f.fadeRadius, 0.5f, 1000, "%.1f m", ImGuiSliderFlags_Logarithmic), 1);
        const char* pats[] = {"Plain", "Wood planks", "Concrete", "Grid lines", "Turntable", "Garage tiles", "Rough concrete"};
        mark(ImGui::Combo("Pattern", &f.pattern, pats, IM_ARRAYSIZE(pats)), 1);
        if (f.pattern > 0) {
            mark(colorEdit("Pattern color", f.patternColor), 1);
            mark(ImGui::SliderFloat("Pattern scale", &f.patternScale, 0.1f, 20, "%.2f /m", ImGuiSliderFlags_Logarithmic), 1);
        }
        if (f.pattern == 5) {
            glm::vec2 full = f.platform * 2.f;
            bool area = ImGui::DragFloat2("Tile area", &full.x, 0.05f, 0.f, 100.f, "%.1f m");
            if (area) f.platform = glm::max(full, glm::vec2(0.f)) * 0.5f;
            mark(area, 1);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Size of the tiled platform (x, z); polished concrete lies around it.\n0 = tiles everywhere.");
        }
        theme::sectionLabel("LAYERS");
        if (drawLayers(f.layers)) { scene.touchMat(); markDirty(); }
        ImGui::TextDisabled("Beyond the fade radius the floor melts into the background\n(infinity cove look).");
        break;
    }
    case Selection::Environment: {
        auto& e = scene.env;
        theme::sectionLabel("PHOTO STUDIO");
        for (size_t i = 0; i < studioNames().size(); ++i) {
            if (ImGui::Selectable(studioNames()[i].c_str(), scene.studioName == studioNames()[i])) applyStudioPreset((int)i);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", studioDescriptions()[i].c_str());
        }
        if (!userStudios().empty()) {
            theme::sectionLabel("MY STUDIOS");
            for (auto& f : userStudios()) {
                std::string nm = u8str(u8path(f).stem());
                if (ImGui::Selectable((nm + "##my").c_str(), scene.studioName == nm)) loadStudioFile(f);
            }
        }
        if (ImGui::Button("Save studio...")) {
            ImGui::OpenPopup("SaveStudio");
            snprintf(studioNameBuf, sizeof studioNameBuf, "%s", scene.studioName.c_str());
        }
        ImGui::SameLine();
        if (ImGui::Button("Import...")) {
            auto p = openFileDialog("4D CASE RENDERING studio (*.4dcrstudio)|*.4dcrstudio;*.3dcrstudio", "Import studio");
            if (!p.empty()) loadStudioFile(p);
        }
        ImGui::SameLine();
        if (ImGui::Button("Export...")) {
            auto p = saveFileDialog("4D CASE RENDERING studio (*.4dcrstudio)|*.4dcrstudio", scene.studioName + ".4dcrstudio", "4dcrstudio");
            if (!p.empty()) saveStudioFile(p);
        }
        if (ImGui::BeginPopup("SaveStudio")) {
            ImGui::TextUnformatted("Save the lights, walls, floor and background as");
            ImGui::SetNextItemWidth(theme::px(260));
            bool enter = ImGui::InputText("##sname", studioNameBuf, sizeof studioNameBuf, ImGuiInputTextFlags_EnterReturnsTrue);
            if ((ImGui::Button("Save to My studios") || enter) && studioNameBuf[0]) {
                std::string nm = studioNameBuf;
                for (auto& ch : nm) if (strchr("\\/:*?\"<>|", ch)) ch = '_';
                if (saveStudioFile(u8str(u8path(dataDir("studios")) / u8path(nm + ".4dcrstudio")))) scene.studioName = studioNameBuf;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        theme::sectionLabel("WHOLE STUDIO");
        mark(ImGui::SliderFloat("Brightness", &e.lightScale, 0.05f, 8, "x %.2f", ImGuiSliderFlags_Logarithmic), 0);
        mark(ImGui::SliderFloat("Warmth", &e.warmth, -3000, 3000, "%+.0f K"), 0);
        {
            static float turn = 0;
            float before = turn;
            ImGui::SliderFloat("Turn studio", &turn, -180, 180, "%.0f deg");
            if (ImGui::IsItemActivated()) { pushUndo(); turn = 0; before = 0; }
            if (turn != before) rotateStudio(turn - before);
            if (ImGui::IsItemDeactivated()) turn = 0;
        }
        if (ImGui::Button("-15 deg")) { pushUndo(); rotateStudio(-15); }
        ImGui::SameLine();
        if (ImGui::Button("+15 deg")) { pushUndo(); rotateStudio(15); }
        ImGui::SameLine();
        if (ImGui::Button("Lights off / on")) { pushUndo(); bool any = false; for (auto& l : scene.lights) any |= l.emits() && l.enabled; for (auto& l : scene.lights) if (l.emits()) l.enabled = !any; scene.touchLights(); markDirty(); }
        theme::sectionLabel("AIR");
        mark(ImGui::SliderFloat("Haze", &e.haze, 0, 40, "%.1f", ImGuiSliderFlags_Logarithmic), 2);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Thin smoke in the studio: light beams become visible and distance turns soft.\n1 = hardly there, 5 = stage haze, 20 = fog");
        if (e.haze > 0.f) mark(ImGui::SliderFloat("Drifting smoke", &e.hazeVariation, 0, 1), 2);
        mark(ImGui::SliderFloat("Floating dust", &e.motes, 0, 1), 2);
        if (e.motes > 0.f) mark(ImGui::SliderFloat("Grain size", &e.moteSize, 0.1f, 3, "%.2f mm", ImGuiSliderFlags_Logarithmic), 2);
        theme::sectionLabel("CAMERA BACKGROUND");
        const char* bgm[] = {"Gradient", "Solid color", "HDRI"};
        mark(ImGui::Combo("Background", &e.bgMode, bgm, 3), 2);
        if (e.bgMode == 1) mark(colorEdit("Background color", e.bgColor), 2);
        theme::sectionLabel("BACKGROUND GRADIENT");
        mark(colorEdit("Top", e.topColor), 2);
        mark(colorEdit("Horizon", e.horizonColor), 2);
        mark(colorEdit("Bottom", e.bottomColor), 2);
        mark(ImGui::SliderFloat("Brightness", &e.intensity, 0, 10, "%.2f", ImGuiSliderFlags_Logarithmic), 2);
        theme::sectionLabel("HDRI");
        ImGui::TextWrapped("%s", e.hdriPath.empty() ? "(none)" : e.hdriPath.c_str());
        if (ImGui::Button("Load .hdr...")) { auto p = openFileDialog("HDR images|*.hdr;*.png;*.jpg", "Environment image"); if (!p.empty()) { pushUndo(); e.hdriPath = p; scene.touchEnv(); markDirty(); } }
        ImGui::SameLine();
        if (ImGui::Button("Clear")) { pushUndo(); e.hdriPath.clear(); scene.touchEnv(); markDirty(); }
        mark(ImGui::SliderFloat("Rotation", &e.hdriRotation, -180, 180, "%.0f deg"), 2);
        mark(ImGui::SliderFloat("HDRI brightness", &e.hdriIntensity, 0, 10, "%.2f", ImGuiSliderFlags_Logarithmic), 2);
        mark(ImGui::Checkbox("Show the HDRI as background", &e.hdriVisible), 2);
        break;
    }
    case Selection::Decal: {
        if (sel.index < 0 || sel.index >= (int)scene.decals.size()) break;
        auto& d = scene.decals[sel.index];
        auto dmark = [&](bool c) { UNDO_ON_ACTIVATE(); if (c) { scene.touchDecals(); markDirty(); } };
        char name[128]; snprintf(name, sizeof name, "%s", d.name.c_str());
        if (ImGui::InputText("Name", name, sizeof name)) { d.name = name; markDirty(); }
        ImGui::TextWrapped("%s", d.image.c_str());
        if (ImGui::Button("Change image...")) {
            auto p = openFileDialog("Images|*.png;*.jpg;*.jpeg;*.tga;*.bmp", "Sticker image");
            if (!p.empty()) { pushUndo(); d.image = p; d.aspect = tracer.imageAspect(p); if (d.keepAspect) d.height = d.width / d.aspect; scene.touchDecals(); markDirty(); }
        }
        ImGui::SameLine();
        if (ImGui::Button("Delete sticker")) { deleteSticker(sel.index); break; }
        dmark(ImGui::Checkbox("Visible", &d.visible));
        std::string partName = d.part >= 0 && d.part < (int)scene.model.parts.size() ? scene.model.parts[d.part].name : "";
        bool only = d.part >= 0;
        if (ImGui::Checkbox(("Only on " + (partName.empty() ? std::string("its part") : partName)).c_str(), &only)) {
            pushUndo();
            if (!only) { lastStickerPart_ = d.part; d.part = -1; }
            else d.part = lastStickerPart_ >= 0 ? lastStickerPart_ : 0;
            d.anchored = false;
            scene.touchDecals(); markDirty();
        }
        theme::sectionLabel("SIZE AND PLACEMENT");
        ImGui::TextDisabled("Drag the sticker in the viewport to slide it over the surface.\nCtrl + wheel: size,  Shift + wheel: rotate.");
        float w = d.width;
        if (ImGui::SliderFloat("Width", &w, 0.005f, 5.f, "%.3f m", ImGuiSliderFlags_Logarithmic)) {
            if (d.keepAspect) d.height = w / std::max(d.aspect, 0.01f);
            d.width = w; scene.touchDecals(); markDirty();
        }
        UNDO_ON_ACTIVATE();
        float h = d.height;
        if (ImGui::SliderFloat("Height", &h, 0.005f, 5.f, "%.3f m", ImGuiSliderFlags_Logarithmic)) {
            if (d.keepAspect) d.width = h * d.aspect;
            d.height = h; scene.touchDecals(); markDirty();
        }
        UNDO_ON_ACTIVATE();
        if (ImGui::Checkbox("Keep the image proportions", &d.keepAspect)) { pushUndo(); if (d.keepAspect) { d.height = d.width / std::max(d.aspect, 0.01f); scene.touchDecals(); } markDirty(); }
        dmark(ImGui::SliderFloat("Rotation", &d.rotation, -180, 180, "%.0f deg"));
        dmark(ImGui::Checkbox("Mirror", &d.flipX));
        ImGui::SameLine();
        dmark(ImGui::Checkbox("Upside down", &d.flipY));
        dmark(ImGui::SliderFloat("Projection depth", &d.depth, 0.002f, 1.f, "%.3f m", ImGuiSliderFlags_Logarithmic));
        ImGui::TextDisabled("Depth: how far the sticker reaches over curved / stepped surfaces.");
        theme::sectionLabel("LOOK");
        float tr = 1.f - d.opacity;
        if (ImGui::SliderFloat("Transparency", &tr, 0, 1, "%.2f")) { d.opacity = 1.f - tr; scene.touchDecals(); markDirty(); }
        UNDO_ON_ACTIVATE();
        const char* fin[] = {"Gloss vinyl", "Satin", "Matte", "Metallic foil", "Chrome foil", "Custom"};
        int fi = 5;
        if (std::abs(d.metallic) < 0.01f) fi = d.roughness < 0.15f ? 0 : (d.roughness < 0.5f ? 1 : 2);
        else fi = d.roughness < 0.08f ? 4 : 3;
        if (ImGui::Combo("Finish", &fi, fin, 6) && fi < 5) {
            pushUndo();
            const float rr[] = {0.08f, 0.35f, 0.75f, 0.2f, 0.03f}, mm[] = {0, 0, 0, 1, 1};
            d.roughness = rr[fi]; d.metallic = mm[fi]; scene.touchDecals(); markDirty();
        }
        dmark(ImGui::SliderFloat("Roughness", &d.roughness, 0.02f, 1));
        dmark(ImGui::SliderFloat("Metallic", &d.metallic, 0, 1));
        dmark(colorEdit("Tint", d.tint));
        break;
    }
    case Selection::Material: {
        if (sel.index >= 0 && sel.index < (int)scene.materials.size()) drawMaterialEditor(*scene.materials[sel.index], true);
        break;
    }
    case Selection::Camera:
    default: {
        auto& c = scene.camera;
        theme::sectionLabel("CAMERA");
        mark(ImGui::SliderFloat("Focal length", &c.focalLength, 12, 300, "%.0f mm", ImGuiSliderFlags_Logarithmic), 3);
        mark(ImGui::SliderFloat("Distance", &c.dist, 0.2f, 100, "%.2f m", ImGuiSliderFlags_Logarithmic), 3);
        mark(ImGui::SliderFloat("Orbit", &c.yaw, -360, 360, "%.1f deg"), 3);
        mark(ImGui::SliderFloat("Height angle", &c.pitch, -89, 89.9f, "%.1f deg"), 3);
        mark(ImGui::Checkbox("Depth of field", &c.dof), 3);
        if (c.dof) {
            mark(ImGui::SliderFloat("f-stop", &c.fStop, 0.7f, 32, "f/%.1f", ImGuiSliderFlags_Logarithmic), 3);
            mark(ImGui::SliderFloat("Focus distance", &c.focusDist, 0.1f, 100, "%.2f m", ImGuiSliderFlags_Logarithmic), 3);
            if (ImGui::Button("Focus on the target")) { pushUndo(); c.focusDist = c.dist; scene.touchCam(); }
        }
        auto& r = scene.settings;
        theme::sectionLabel("IMAGE");
        const char* tm[] = {"Linear", "ACES filmic", "AgX", "Soft"};
        mark(ImGui::Combo("Tone curve", &r.tonemap, tm, 4), -1);
        mark(ImGui::SliderFloat("Exposure", &r.exposure, -5, 5, "%.2f EV"), -1);
        mark(ImGui::SliderFloat("Contrast", &r.contrast, 0.5f, 1.8f), -1);
        mark(ImGui::SliderFloat("Saturation", &r.saturation, 0, 2), -1);
        theme::sectionLabel("PHOTOGRAPH");
        for (int i = 0; i < (int)lookNames().size(); ++i) {
            if (i) ImGui::SameLine();
            if (ImGui::Button(lookNames()[i].c_str())) { pushUndo(); applyLook(r, i); markDirty(); }
        }
        mark(ImGui::SliderFloat("Glow", &r.glow, 0, 1), -1);
        mark(ImGui::SliderFloat("Dark corners", &r.vignette, 0, 1), -1);
        mark(ImGui::SliderFloat("Film grain", &r.grain, 0, 1), -1);
        mark(ImGui::SliderFloat("Color fringes", &r.fringe, 0, 1), -1);
        mark(ImGui::SliderFloat("White balance", &r.whiteBalance, -1, 1, "%+.2f"), -1);
        theme::sectionLabel("REAL-TIME RENDERING");
        if (ImGui::SliderInt("Bounces", &r.maxBounces, 2, 32)) { scene.touchCam(); markDirty(); }
        UNDO_ON_ACTIVATE();
        if (ImGui::SliderFloat("Firefly clamp", &r.clampIndirect, 1, 100, "%.0f", ImGuiSliderFlags_Logarithmic)) { scene.touchCam(); markDirty(); }
        UNDO_ON_ACTIVATE();
        ImGui::SliderInt("Viewport samples", &r.viewportMaxSamples, 16, 16384, "%d", ImGuiSliderFlags_Logarithmic);
        ImGui::Checkbox("Denoise (Open Image Denoise)", &r.denoise);
        break;
    }
    }
    ImGui::PopItemWidth();
    ImGui::End();
}

// ------------------------------------------------------------------ LIBRARY
void App::drawLibrary() {
    if (!ImGui::Begin("LIBRARY", &showLibrary)) { ImGui::End(); return; }
    // one tool row: category drop-down, search, import, ball size
    std::vector<std::string> cats = {"All"};
    for (auto& c : library.categories) cats.push_back(c);
    if (libraryCategory >= (int)cats.size()) libraryCategory = 0;
    const ImGuiStyle& st = ImGui::GetStyle();
    float fs = ImGui::GetFontSize();
    float helpW = ImGui::CalcTextSize("(?)").x;
    float importW = ImGui::CalcTextSize("Import PBR...").x + st.FramePadding.x * 2;
    const float all = ImGui::GetContentRegionAvail().x;
    const bool narrow = all < importW + helpW + st.ItemSpacing.x * 4 + fs * 13.f;     // then the ball size gets its own line
    float rest = all - importW - (narrow ? st.ItemSpacing.x * 2 : helpW + st.ItemSpacing.x * 4);
    float catW = std::clamp(rest * (narrow ? 0.5f : 0.28f), fs * 4.f, fs * 9.f);
    float searchW = std::max(fs * 3.f, narrow ? rest - catW : rest * 0.36f);
    float sizeW = narrow ? all - helpW - st.ItemSpacing.x : std::max(fs * 4.f, rest - catW - searchW);
    ImGui::SetNextItemWidth(catW);
    if (ImGui::BeginCombo("##cat", cats[libraryCategory].c_str(), ImGuiComboFlags_HeightLarge)) {
        for (size_t i = 0; i < cats.size(); ++i) {
            bool on = (int)i == libraryCategory;
            if (ImGui::Selectable(cats[i].c_str(), on)) libraryCategory = (int)i;
            if (on) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Material category");
    ImGui::SameLine();
    char filt[64]; snprintf(filt, sizeof filt, "%s", libraryFilter.c_str());
    ImGui::SetNextItemWidth(searchW);
    if (ImGui::InputTextWithHint("##search", "Search", filt, sizeof filt)) libraryFilter = filt;
    ImGui::SameLine();
    if (ImGui::Button("Import PBR...")) {
        auto d = pickFolderDialog("Folder with BaseColor / Roughness / Normal / Metalness maps");
        if (!d.empty()) { Material m; std::string err; if (importPbrFolder(d, m, &err)) { library.saveUser(m, &err); log("Added material " + m.name); } else log(err, 2); }
    }
    if (!narrow) ImGui::SameLine();
    ImGui::SetNextItemWidth(sizeW);
    ImGui::SliderFloat("##ballsize", &ballSize, 40, 220, "Ball size %.0f");
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Drag a ball onto a part in the viewport or the BROWSER to assign it.\n"
                          "Double-click a ball to edit its parameters and save it as a new material.\n"
                          "Download free PBR sets (ambientCG.com, polyhaven.com), unzip, then Import PBR folder\n"
                          "or drop the folder on the window. Materials are JSON files in %%APPDATA%%\\13STUDIO\\4DCASE_RENDERING\\materials.");
    ImGui::BeginChild("balls", ImVec2(0, 0), 0);
    // the slider sets the ball size; the balls then stretch so the columns fill the panel (no gap on the right)
    float cell = theme::px(ballSize);
    float availW = ImGui::GetContentRegionAvail().x;
    int cols = std::max(1, (int)((availW + 8) / (cell + 8)));
    cell = std::max(16.f, std::floor((availW - 8.f * (cols - 1)) / cols) - 0.5f);
    int n = 0;
    std::string f = libraryFilter;
    for (auto& c : f) c = (char)std::tolower((unsigned char)c);
    for (size_t i = 0; i < library.items.size(); ++i) {
        auto& m = library.items[i];
        if (libraryCategory > 0 && m->category != cats[libraryCategory]) continue;
        if (!f.empty()) { std::string nm = m->name; for (auto& c : nm) c = (char)std::tolower((unsigned char)c); if (nm.find(f) == std::string::npos) continue; }
        if (n % cols) ImGui::SameLine(0, 8);
        ImGui::PushID((int)i);
        ImGui::BeginGroup();
        ImVec2 p = ImGui::GetCursorScreenPos();
        if (m->previewTex) ImGui::Image(tex(m->previewTex), ImVec2(cell, cell));
        else { ImGui::Dummy(ImVec2(cell, cell)); ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + cell, p.y + cell), theme::kInput); }
        bool hovered = ImGui::IsItemHovered();
        if (hovered) ImGui::GetWindowDrawList()->AddRect(p, ImVec2(p.x + cell, p.y + cell), theme::kOrange, 0, 0, 1.5f);
        if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
            int idx = (int)i;
            ImGui::SetDragDropPayload("CR_MAT", &idx, sizeof idx);
            if (m->previewTex) ImGui::Image(tex(m->previewTex), ImVec2(theme::px(48), theme::px(48)));
            ImGui::TextUnformatted(m->name.c_str());
            ImGui::EndDragDropSource();
        }
        if (hovered && ImGui::IsMouseDoubleClicked(0)) openMaterialEditor(*m);
        if (ImGui::BeginPopupContextItem("ctx")) {
            if (ImGui::MenuItem("Assign to the selection")) assignMaterialToSelection(*m);
            if (ImGui::MenuItem("Edit...")) openMaterialEditor(*m);
            if (ImGui::MenuItem("Add to the scene materials")) { if (scene.findMaterial(m->name) < 0) { Material c = *m; c.previewTex = 0; scene.addMaterial(c); markDirty(); } }
            if (!m->builtin && ImGui::MenuItem("Delete from the library")) { library.removeUser(m->name); ImGui::EndPopup(); ImGui::EndGroup(); ImGui::PopID(); break; }
            ImGui::EndPopup();
        }
        std::string label = m->name;
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + cell);
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.87f);
        ImGui::TextUnformatted(label.c_str());
        ImGui::PopFont();
        ImGui::PopTextWrapPos();
        ImGui::EndGroup();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\n%s%s", m->name.c_str(), m->category.c_str(), m->builtin ? "" : "  (yours)");
        ImGui::PopID();
        ++n;
    }
    ImGui::EndChild();
    ImGui::End();
}

// ------------------------------------------------------------------ LOG
void App::drawStatusLog() {
    if (!ImGui::Begin("LOG", &showLog)) { ImGui::End(); return; }
    if (ImGui::Button("Clear")) logLines.clear();
    ImGui::SameLine();
    if (ImGui::Button("Copy all")) {
        std::string all;
        for (auto& l : logLines) all += l.text + "\n";
        ImGui::SetClipboardText(all.c_str());
    }
    ImGui::BeginChild("lines");
    ImGui::PushFont(fontMono, 0.f);
    for (auto& l : logLines) {
        int s = (int)l.t;
        ImVec4 c = l.level == 2 ? theme::v4(theme::kError) : l.level == 1 ? theme::v4(theme::kOrange) : theme::v4(theme::kText);
        ImGui::TextColored(theme::v4(theme::kTextDim), "%02d:%02d", s / 60 % 60, s % 60);
        ImGui::SameLine();
        ImGui::TextColored(c, "%s", l.text.c_str());
    }
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 5) ImGui::SetScrollHereY(1.0f);
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::End();
}

// ------------------------------------------------------------------ import dialog
void App::drawImportDialog() {
    ImGui::SetNextWindowSize(ImVec2(theme::px(490), 0), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("IMPORT MODEL", &showImport, ImGuiWindowFlags_NoDocking)) { ImGui::End(); return; }
    ImGui::TextWrapped("%s", importPath.c_str());
    if (ImGui::Button("Browse...")) {
        auto p = openFileDialog("3D models|*.step;*.stp;*.iges;*.igs;*.gltf;*.glb;*.obj;*.stl;*.brep|All files|*.*", "Import model");
        if (!p.empty()) importPath = p;
    }
    ImGui::Separator();
    const char* units[] = {"Auto", "Millimeters", "Centimeters", "Metres", "Inches"};
    ImGui::Combo("Units", &importOpt.units, units, 5);
    const char* ups[] = {"Auto", "Z up (most CAD)", "Y up (Fusion, glTF, OBJ)"};
    ImGui::Combo("Up axis", &importOpt.upAxis, ups, 3);
    const char* q[] = {"Draft (fast)", "Fine", "Ultra (smoothest reflections)"};
    ImGui::Combo("Tessellation", &importOpt.quality, q, 3);
    ImGui::Checkbox("Replace the current model", &importReplace);
    ImGui::TextDisabled("STEP / IGES are tessellated here; materials are guessed from the part names.");
    if (importRunning) {
        ImGui::ProgressBar(importProg ? importProg->fraction.load() : 0.f, ImVec2(-1, 0), importProg ? importProg->stage().c_str() : "");
        if (ImGui::Button("Cancel") && importProg) importProg->cancel = true;
    } else {
        ImGui::BeginDisabled(importPath.empty());
        if (theme::accentButton("Import", ImVec2(theme::px(120), 0))) importModelAsync(importPath, importOpt, importReplace);
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Close")) showImport = false;
    }
    ImGui::End();
    if (!importRunning && importDone && importError.empty() && showImport && !importPath.empty() && scene.model.sourcePath == importPath) showImport = false;
}

// ------------------------------------------------------------------ Viewport
bool App::pickLight(const ImVec2& m, const ImVec2& imgMin, const ImVec2& imgSize, int& lightIndex) {
    float aspect = imgSize.x / imgSize.y;
    glm::mat4 vp = projMatrix(aspect) * viewMatrix();
    float best = 1e30f;
    lightIndex = -1;
    for (size_t i = 0; i < scene.lights.size(); ++i) {
        auto& l = scene.lights[i];
        ImVec2 q[4]; bool ok = true;
        glm::vec3 cs[4] = {{-0.5f, -0.5f, 0}, {0.5f, -0.5f, 0}, {0.5f, 0.5f, 0}, {-0.5f, 0.5f, 0}};
        glm::vec4 cc = vp * l.xform * glm::vec4(0, 0, 0, 1);
        for (int k = 0; k < 4; ++k) {
            glm::vec4 c = vp * l.xform * glm::vec4(cs[k].x * l.width, cs[k].y * l.height, 0, 1);
            if (c.w <= 0.15f) { ok = false; break; }
            q[k] = ImVec2(imgMin.x + (c.x / c.w * 0.5f + 0.5f) * imgSize.x, imgMin.y + (0.5f - c.y / c.w * 0.5f) * imgSize.y);
        }
        if (!ok) continue;
        // inside the projected quad?
        bool in = true; float sgn = 0;
        for (int k = 0; k < 4; ++k) {
            ImVec2 a = q[k], b = q[(k + 1) % 4];
            float cr = (b.x - a.x) * (m.y - a.y) - (b.y - a.y) * (m.x - a.x);
            if (sgn == 0) sgn = cr > 0 ? 1.f : -1.f;
            else if ((cr > 0 ? 1.f : -1.f) != sgn) { in = false; break; }
        }
        if (in && cc.w < best) { best = cc.w; lightIndex = (int)i; }
    }
    return lightIndex >= 0;
}

void App::drawViewportOverlays(const ImVec2& imgMin, const ImVec2& imgSize) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float aspect = imgSize.x / imgSize.y;
    glm::mat4 vp = projMatrix(aspect) * viewMatrix();
    auto proj = [&](glm::vec3 w, ImVec2& out) {
        glm::vec4 c = vp * glm::vec4(w, 1);
        if (c.w <= 0.15f) return false;
        out = ImVec2(imgMin.x + (c.x / c.w * 0.5f + 0.5f) * imgSize.x, imgMin.y + (0.5f - c.y / c.w * 0.5f) * imgSize.y);
        return true;
    };
    if (showLightFrames) {
        for (size_t i = 0; i < scene.lights.size(); ++i) {
            auto& l = scene.lights[i];
            bool selected = sel.is(Selection::Light, (int)i);
            bool emitter = l.type == LightType::Softbox || l.type == LightType::Strip;
            ImU32 col = selected ? theme::kOrange : (l.enabled ? (emitter ? IM_COL32(255, 220, 160, 150) : IM_COL32(200, 200, 205, 120)) : IM_COL32(120, 120, 120, 80));
            ImVec2 q[4]; bool ok = true;
            glm::vec2 cs[4] = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}};
            for (int k = 0; k < 4; ++k) ok &= proj(glm::vec3(l.xform * glm::vec4(cs[k].x * l.width, cs[k].y * l.height, 0, 1)), q[k]);
            if (!ok) continue;
            if (selected) dl->AddConvexPolyFilled(q, 4, (theme::kOrange & 0x00FFFFFF) | 0x1E000000);
            dl->AddPolyline(q, 4, col, ImDrawFlags_Closed, selected ? 2.f : 1.f);
            ImVec2 c, d;
            glm::vec3 cen = glm::vec3(l.xform[3]);
            glm::vec3 dir = -glm::normalize(glm::vec3(l.xform[2])) * std::min(l.width, l.height) * 0.6f;
            if (proj(cen, c) && proj(cen + dir, d)) dl->AddLine(c, d, col, 1.f);
            if (proj(cen, c)) dl->AddText(ImVec2(c.x + 4, c.y + 2), col, l.name.c_str());
        }
    }
    // the selected sticker's outline
    if (sel.kind == Selection::Decal && sel.index >= 0 && sel.index < (int)scene.decals.size()) {
        const auto& d = scene.decals[sel.index];
        glm::vec3 u, v, n; d.axes(u, v, n);
        ImVec2 q[4]; bool ok = true;
        glm::vec2 cs[4] = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}};
        for (int k = 0; k < 4; ++k) {
            glm::vec3 pm = d.pos + u * (cs[k].x * d.width) + v * (cs[k].y * d.height) + n * 0.002f;
            ok &= proj(glm::vec3(scene.model.xform * glm::vec4(pm, 1)), q[k]);
        }
        if (ok) {
            dl->AddPolyline(q, 4, theme::kOrange, ImDrawFlags_Closed, 1.5f);
            if (!job.running()) drawStickerGizmo(q, imgMin, imgSize);
        } else { stickerHandle_ = stickerHandleHover_ = -1; stickerBarHover_ = false; }
    } else { stickerHandle_ = stickerHandleHover_ = -1; stickerBarHover_ = false; }
    // gizmo for the selection
    if (showGizmo && !job.running()) {
        glm::mat4 view = viewMatrix(), projM = projMatrix(aspect);
        ImGuizmo::SetOrthographic(false);
        ImGuizmo::SetDrawlist(dl);
        ImGuizmo::SetRect(imgMin.x, imgMin.y, imgSize.x, imgSize.y);
        ImGuizmo::OPERATION op = gizmoOp == 0 ? ImGuizmo::TRANSLATE : ImGuizmo::ROTATE;
        float snap[3] = {ui.moveSnap, ui.moveSnap, ui.moveSnap};
        if (gizmoOp == 1) snap[0] = snap[1] = snap[2] = ui.rotateSnap;
        bool doSnap = ImGui::GetIO().KeyShift;
        glm::mat4 m;
        bool have = true;
        if (sel.kind == Selection::Light && sel.index >= 0 && sel.index < (int)scene.lights.size()) m = scene.lights[sel.index].xform;
        else if (sel.kind == Selection::Part && sel.index >= 0 && sel.index < (int)scene.model.parts.size()) {
            auto& p = scene.model.parts[sel.index];
            glm::vec3 c = (p.bmin + p.bmax) * 0.5f;
            m = scene.model.xform * p.xform * glm::translate(glm::mat4(1), c);
        } else if (sel.kind == Selection::Model) {
            glm::vec3 c = (scene.model.bmin + scene.model.bmax) * 0.5f; c.y = scene.model.bmin.y;
            m = scene.model.xform * glm::translate(glm::mat4(1), c);
        } else have = false;
        if (have) {
            glm::mat4 before = m;
            bool used = ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(projM), op, ImGuizmo::WORLD, glm::value_ptr(m), nullptr, doSnap ? snap : nullptr);
            bool using_ = ImGuizmo::IsUsing();
            if (using_ && !gizmoWasUsing_) pushUndo();
            if (used && m != before) {
                interacting = true; lastInteract = glfwGetTime();
                if (sel.kind == Selection::Light) {
                    auto& l = scene.lights[sel.index];
                    l.xform = m; l.aimed = false; scene.touchLights();
                } else if (sel.kind == Selection::Part) {
                    auto& p = scene.model.parts[sel.index];
                    glm::vec3 c = (p.bmin + p.bmax) * 0.5f;
                    p.xform = glm::inverse(scene.model.xform) * m * glm::translate(glm::mat4(1), -c);
                    scene.touchXform();
                } else {
                    glm::vec3 c = (scene.model.bmin + scene.model.bmax) * 0.5f; c.y = scene.model.bmin.y;
                    scene.model.xform = m * glm::translate(glm::mat4(1), -c);
                }
                markDirty();
            }
            gizmoWasUsing_ = using_;
        }
    }
}

// Sticker gizmo: corner squares scale (keeps the proportions), edge dots stretch width / height,
// the round handle above the top edge rotates (Shift snaps 15 deg), dragging inside slides the sticker
// over the surface. A small bar under the sticker gives opacity, flip, duplicate and delete.
void App::drawStickerGizmo(const ImVec2 q[4], const ImVec2& imgMin, const ImVec2& imgSize) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGuiIO& io = ImGui::GetIO();
    auto& d = scene.decals[sel.index];
    const float fs = ImGui::GetFontSize();
    const float hs = theme::px(5);      // handle half size
    ImVec2 c((q[0].x + q[1].x + q[2].x + q[3].x) * 0.25f, (q[0].y + q[1].y + q[2].y + q[3].y) * 0.25f);
    auto mid = [](ImVec2 a, ImVec2 b) { return ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f); };
    ImVec2 eR = mid(q[1], q[2]), eL = mid(q[0], q[3]), eT = mid(q[2], q[3]), eB = mid(q[0], q[1]);
    glm::vec2 up(eT.x - c.x, eT.y - c.y);
    up = glm::length(up) > 1e-3f ? glm::normalize(up) : glm::vec2(0, -1);
    float rotOff = theme::px(26);
    ImVec2 rot(eT.x + up.x * rotOff, eT.y + up.y * rotOff);
    ImVec2 hp[9] = {q[0], q[1], q[2], q[3], eR, eT, eL, eB, rot};

    // hover / grab
    if (stickerHandle_ < 0) {
        stickerHandleHover_ = -1;
        if (viewportHovered && !stickerBarHover_) {
            float best = (hs + 4) * (hs + 4);
            for (int k = 0; k < 9; ++k) {
                float dx = io.MousePos.x - hp[k].x, dy = io.MousePos.y - hp[k].y;
                if (dx * dx + dy * dy <= best) { best = dx * dx + dy * dy; stickerHandleHover_ = k; }
            }
        }
        if (stickerHandleHover_ >= 0 && ImGui::IsMouseClicked(0)) {
            pushUndo();
            stickerHandle_ = stickerHandleHover_;
            shCenter_ = c; shStart_ = io.MousePos;
            shW0_ = d.width; shH0_ = d.height; shRot0_ = d.rotation;
            shAng0_ = std::atan2(-(io.MousePos.y - c.y), io.MousePos.x - c.x);
            glm::vec2 su(eR.x - c.x, eR.y - c.y), sv(eT.x - c.x, eT.y - c.y);   // screen, y down
            // counter-clockwise on screen (y up) when u x v > 0 in y-up coordinates
            float crossUp = su.x * (-sv.y) - (-su.y) * sv.x;
            shSign_ = crossUp >= 0 ? 1.f : -1.f;
            shAxis_[0] = glm::length(su) > 1e-3f ? glm::normalize(su) : glm::vec2(1, 0);
            shAxis_[1] = glm::length(sv) > 1e-3f ? glm::normalize(sv) : glm::vec2(0, -1);
        }
    }
    // drag
    if (stickerHandle_ >= 0) {
        if (!ImGui::IsMouseDown(0)) { stickerHandle_ = -1; markDirty(); }
        else {
            int h = stickerHandle_;
            glm::vec2 m0(shStart_.x - shCenter_.x, shStart_.y - shCenter_.y), m1(io.MousePos.x - shCenter_.x, io.MousePos.y - shCenter_.y);
            if (h <= 3) {                                   // uniform scale about the centre
                float k = std::clamp(glm::length(m1) / std::max(glm::length(m0), 1.f), 0.02f, 50.f);
                d.width = std::max(shW0_ * k, 0.002f); d.height = std::max(shH0_ * k, 0.002f);
                ImGui::SetMouseCursor((h == 0 || h == 2) ? ImGuiMouseCursor_ResizeNESW : ImGuiMouseCursor_ResizeNWSE);
            } else if (h <= 7) {                            // one side: width (right / left) or height (top / bottom)
                bool horiz = (h == 4 || h == 6);
                glm::vec2 ax = shAxis_[horiz ? 0 : 1];
                float a0 = glm::dot(m0, ax), a1 = glm::dot(m1, ax);
                float k = std::abs(a0) > 1.f ? std::clamp(a1 / a0, 0.02f, 50.f) : 1.f;
                if (horiz) d.width = std::max(shW0_ * k, 0.002f); else d.height = std::max(shH0_ * k, 0.002f);
                d.keepAspect = false;
                ImGui::SetMouseCursor(horiz ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS);
            } else {                                        // rotate about the surface normal
                float a = std::atan2(-(io.MousePos.y - shCenter_.y), io.MousePos.x - shCenter_.x);
                float r = shRot0_ + glm::degrees(a - shAng0_) * shSign_;
                if (io.KeyShift) r = std::round(r / 15.f) * 15.f;
                d.rotation = std::fmod(std::fmod(r + 180.f, 360.f) + 360.f, 360.f) - 180.f;
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            }
            scene.touchDecals();
            interacting = true; lastInteract = glfwGetTime();
        }
    } else if (stickerHandleHover_ >= 0) {
        ImGui::SetMouseCursor(stickerHandleHover_ == 8 ? ImGuiMouseCursor_Hand : ImGuiMouseCursor_ResizeAll);
    }

    // draw the handles
    const ImU32 fill = theme::kOverlay, orange = theme::kOrange;
    dl->AddLine(eT, rot, orange, 1.5f);
    for (int k = 0; k < 9; ++k) {
        bool hot = stickerHandle_ == k || (stickerHandle_ < 0 && stickerHandleHover_ == k);
        ImU32 f = hot ? orange : fill;
        if (k <= 3) {
            ImVec2 a(hp[k].x - hs, hp[k].y - hs), b(hp[k].x + hs, hp[k].y + hs);
            dl->AddRectFilled(a, b, f);
            dl->AddRect(a, b, orange, 0, 0, 1.5f);
        } else if (k <= 7) {
            dl->AddCircleFilled(hp[k], hs * 0.85f, f);
            dl->AddCircle(hp[k], hs * 0.85f, orange, 0, 1.5f);
        } else {
            dl->AddCircleFilled(hp[k], hs * 1.5f, f);
            dl->AddCircle(hp[k], hs * 1.5f, orange, 0, 1.5f);
            dl->PathArcTo(hp[k], hs * 0.8f, 0.4f, 5.2f, 14);
            dl->PathStroke(hot ? IM_COL32(25, 25, 25, 255) : orange, 0, 1.4f);
        }
    }
    // value read-out while dragging
    if (stickerHandle_ >= 0) {
        char buf[96];
        if (stickerHandle_ == 8) snprintf(buf, sizeof buf, "%.0f deg", d.rotation);
        else snprintf(buf, sizeof buf, "%.0f x %.0f mm", d.width * 1000.f, d.height * 1000.f);
        ImVec2 tp(io.MousePos.x + 16, io.MousePos.y + 12), ts = ImGui::CalcTextSize(buf);
        dl->AddRectFilled(ImVec2(tp.x - 4, tp.y - 2), ImVec2(tp.x + ts.x + 4, tp.y + ts.y + 2), theme::kOverlay);
        dl->AddText(tp, theme::kText, buf);
    }

    // mini bar under the sticker
    float maxY = std::max(std::max(q[0].y, q[1].y), std::max(q[2].y, q[3].y));
    float minX = std::min(std::min(q[0].x, q[1].x), std::min(q[2].x, q[3].x));
    float maxX = std::max(std::max(q[0].x, q[1].x), std::max(q[2].x, q[3].x));
    ImGuiStyle& st = ImGui::GetStyle();
    float bw = [&] {
        float w = fs * 8.f;
        for (const char* t : {"Flip H", "Flip V", "Copy", "Delete"}) w += ImGui::CalcTextSize(t).x + st.FramePadding.x * 2 + 4;
        return w + 12;
    }();
    float bh = ImGui::GetFrameHeight() + 8;
    ImVec2 bp((minX + maxX) * 0.5f - bw * 0.5f, maxY + hs + 10);
    bp.x = std::clamp(bp.x, imgMin.x + 4, std::max(imgMin.x + 4, imgMin.x + imgSize.x - bw - 4));
    bp.y = std::clamp(bp.y, imgMin.y + 4, std::max(imgMin.y + 4, imgMin.y + imgSize.y - bh - fs * 3.5f));
    ImVec2 bq(bp.x + bw, bp.y + bh);
    dl->AddRectFilled(bp, bq, theme::kOverlay);
    ImVec2 saved = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(bp.x + 6, bp.y + 4));
    ImGui::PushID("stickerbar");
    ImGui::SetNextItemWidth(fs * 8.f);
    float op = d.opacity;
    if (ImGui::SliderFloat("##op", &op, 0.f, 1.f, "Opacity %.2f")) { d.opacity = op; scene.touchDecals(); interacting = true; lastInteract = glfwGetTime(); }
    if (ImGui::IsItemActivated()) pushUndo();
    if (ImGui::IsItemDeactivatedAfterEdit()) markDirty();
    bool sliderActive = ImGui::IsItemActive();
    ImGui::SameLine(0, 4);
    if (ImGui::Button("Flip H")) { pushUndo(); d.flipX = !d.flipX; scene.touchDecals(); markDirty(); }
    ImGui::SameLine(0, 4);
    if (ImGui::Button("Flip V")) { pushUndo(); d.flipY = !d.flipY; scene.touchDecals(); markDirty(); }
    ImGui::SameLine(0, 4);
    bool dup = ImGui::Button("Copy");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Duplicate the sticker");
    ImGui::SameLine(0, 4);
    bool del = ImGui::Button("Delete");
    ImGui::PopID();
    ImGui::SetCursorScreenPos(saved);
    stickerBarHover_ = ImGui::IsMouseHoveringRect(bp, bq) || sliderActive;
    int idx = sel.index;
    if (dup) duplicateSticker(idx);
    else if (del) { deleteSticker(idx); stickerHandle_ = stickerHandleHover_ = -1; stickerBarHover_ = false; }
}

void App::handleViewportInput(const ImVec2& imgMin, const ImVec2& imgSize) {
    ImGuiIO& io = ImGui::GetIO();
    bool overGizmo = (showGizmo && (ImGuizmo::IsOver() || ImGuizmo::IsUsing())) || stickerHandle_ >= 0 || stickerHandleHover_ >= 0 || stickerBarHover_ || overOverlay_;
    if (stickerHandle_ >= 0) return;   // the sticker gizmo owns the mouse
    // ---- stickers take the left button: placing, sliding over the surface, wheel size / rotation
    if (!stickerPlacing.empty()) {
        if (viewportHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (viewportHovered && !overOverlay_ && ImGui::IsMouseClicked(0)) { std::string img = stickerPlacing; stickerPlacing.clear(); placeSticker(img, io.MousePos); return; }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsMouseClicked(1)) stickerPlacing.clear();
    }
    if (sel.kind == Selection::Decal && sel.index >= 0 && sel.index < (int)scene.decals.size()) {
        auto& d = scene.decals[sel.index];
        if (viewportHovered && !overGizmo && ImGui::IsMouseClicked(0)) {
            PickResult r;
            if (pickAt(io.MousePos, r) && r.kind == 1) {
                glm::vec3 u, v, n; d.axes(u, v, n);
                glm::vec3 q = r.modelPos - d.pos;
                if (std::abs(glm::dot(q, u)) <= d.width * 0.5f && std::abs(glm::dot(q, v)) <= d.height * 0.5f && std::abs(glm::dot(q, n)) <= d.depth) {
                    stickerDrag = true;
                    dragOffset_ = q - n * glm::dot(q, n);
                    pushUndo();
                    return;
                }
            }
        }
        if (stickerDrag) {
            if (!ImGui::IsMouseDown(0)) { stickerDrag = false; markDirty(); return; }
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0) {
                PickResult r;
                if (pickAt(io.MousePos, r) && r.kind == 1 && (d.part < 0 || r.id == d.part)) {
                    d.normal = glm::normalize(r.modelNormal);
                    d.pos = r.modelPos - (dragOffset_ - d.normal * glm::dot(dragOffset_, d.normal));
                    scene.touchDecals();
                    interacting = true; lastInteract = glfwGetTime();
                }
            }
            return;
        }
        if (viewportHovered && io.MouseWheel != 0 && (io.KeyCtrl || io.KeyShift)) {
            if (!wheelUndo_) { pushUndo(); wheelUndo_ = true; }
            if (io.KeyCtrl) { float k = std::pow(1.08f, io.MouseWheel); d.width *= k; d.height *= k; }
            else d.rotation = std::fmod(d.rotation + io.MouseWheel * 5.f + 540.f, 360.f) - 180.f;
            scene.touchDecals(); markDirty();
            interacting = true; lastInteract = glfwGetTime();
            return;
        }
        if (io.MouseWheel == 0) wheelUndo_ = false;
    }
    auto& cam = scene.camera;
    bool changed = false;
    if (viewportHovered && !overGizmo && !overOverlay_) {
        if (ImGui::IsMouseClicked(0) || ImGui::IsMouseClicked(1) || ImGui::IsMouseClicked(2)) pressPos_ = io.MousePos;
        bool shiftMid = io.KeyShift && ImGui::IsMouseDown(2);
        if (ImGui::IsMouseClicked(0)) dragOrbit_ = true;
        if (ImGui::IsMouseClicked(2) || ImGui::IsMouseClicked(1)) dragPan_ = true;
        if (io.MouseWheel != 0) {
            cam.dist *= std::pow(0.88f, (ui.invertZoom ? -io.MouseWheel : io.MouseWheel) * ui.wheelZoomSpeed);
            cam.dist = std::clamp(cam.dist, 0.05f, 500.f);
            changed = true;
        }
        (void)shiftMid;
    }
    if (dragOrbit_ && !ImGui::IsMouseDown(0)) {
        // click without drag: select
        ImVec2 d(io.MousePos.x - pressPos_.x, io.MousePos.y - pressPos_.y);
        if (d.x * d.x + d.y * d.y < 9 && viewportHovered && !overGizmo) {
            RenderTarget& t = vpFull.spp > 0 ? vpFull : vpFast;
            int px = (int)((io.MousePos.x - imgMin.x) / imgSize.x * t.w), py = (int)((io.MousePos.y - imgMin.y) / imgSize.y * t.h);
            int id = tracer.readId(t, px, py);
            int li;
            if (id >= 0 && id < 0x10000 && id < (int)scene.model.parts.size()) sel = {Selection::Part, id};
            else if (showLightFrames && pickLight(io.MousePos, imgMin, imgSize, li)) sel = {Selection::Light, li};
            else if (id >= 0x10000) { int l = tracer.lightIndexFromBuffer(id - 0x10000); if (l >= 0) sel = {Selection::Light, l}; }
            else if (id == -2) sel = {Selection::Floor, 0};
            else sel = {};
            if (sel.kind == Selection::Part && io.KeyCtrl) sel = {Selection::Model, 0};
        }
        dragOrbit_ = false;
    }
    if (dragPan_ && !ImGui::IsMouseDown(1) && !ImGui::IsMouseDown(2)) {
        ImVec2 d(io.MousePos.x - pressPos_.x, io.MousePos.y - pressPos_.y);
        if (d.x * d.x + d.y * d.y < 9 && viewportHovered && ImGui::IsMouseReleased(1)) ImGui::OpenPopup("vpctx");
        dragPan_ = false;
    }
    bool orbitNow = (dragOrbit_ && ImGui::IsMouseDragging(0, 3)) || (dragPan_ && io.KeyShift && ImGui::IsMouseDragging(2, 2));
    bool panNow = dragPan_ && !io.KeyShift && (ImGui::IsMouseDragging(2, 2) || ImGui::IsMouseDragging(1, 3));
    if (orbitNow && !overGizmo) {
        cam.yaw -= io.MouseDelta.x * 0.3f;
        cam.pitch = std::clamp(cam.pitch + io.MouseDelta.y * 0.3f, -89.f, 89.9f);
        changed = true;
    } else if (panNow) {
        CameraParams cp = CameraParams::from(cam, imgSize.x / imgSize.y);
        float k = 2.f * cam.dist * cp.tanH / imgSize.y;
        cam.target -= cp.right * (io.MouseDelta.x * k);
        cam.target += cp.up * (io.MouseDelta.y * k);
        changed = true;
    }
    if (changed) {
        scene.touchCam();
        interacting = true;
        lastInteract = glfwGetTime();
    }
    if (ImGui::BeginPopup("vpctx")) {
        if (sel.kind == Selection::Part) {
            if (ImGui::MenuItem("Hide part")) deleteSelection();
            if (ImGui::MenuItem("Select the whole model")) sel = {Selection::Model, 0};
            if (ImGui::BeginMenu("Material")) {
                for (auto& c : library.categories) {
                    if (ImGui::BeginMenu(c.c_str())) {
                        for (auto& m : library.items) if (m->category == c && ImGui::MenuItem(m->name.c_str())) assignMaterialToSelection(*m);
                        ImGui::EndMenu();
                    }
                }
                ImGui::EndMenu();
            }
        }
        if (ImGui::MenuItem("Zoom to Fit", keyLabel("cam.fit").c_str())) fitView();
        if (ImGui::MenuItem("Show all parts")) { pushUndo(); for (auto& p : scene.model.parts) p.visible = true; scene.touchXform(); }
        ImGui::Separator();
        if (ImGui::MenuItem("Add sticker here...")) {
            auto p = openFileDialog("Images|*.png;*.jpg;*.jpeg;*.tga;*.bmp", "Sticker image");
            if (!p.empty() && !placeSticker(p, pressPos_)) beginStickerPlacement(p);
        }
        if (ImGui::MenuItem("Add softbox")) addLight(LightType::Softbox);
        if (ImGui::MenuItem("Add strip light")) addLight(LightType::Strip);
        if (ImGui::MenuItem("Add reflection board")) addLight(LightType::Board);
        ImGui::EndPopup();
    }
}

void App::drawViewport() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("Viewport", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImVec2 avail = ImGui::GetContentRegionAvail();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    vpW = std::max(8, (int)avail.x);
    vpH = std::max(8, (int)avail.y);
    vpPos = pos; vpSize = avail;
    updateViewportRender();

    RenderTarget* show = &vpFull;
    if (job.running()) show = &job.target();
    else if (interacting && vpFast.display) show = &vpFast;
    else if (vpFull.spp == 0 && vpFast.display) show = &vpFast;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x + avail.x, pos.y + avail.y), theme::kViewportBg);
    ImVec2 imgMin = pos, imgSize = avail;
    if (show->display) {
        if (job.running()) {   // fit the render's aspect
            float a = (float)show->w / show->h, b = avail.x / avail.y;
            imgSize = a > b ? ImVec2(avail.x, avail.x / a) : ImVec2(avail.y * a, avail.y);
            imgMin = ImVec2(pos.x + (avail.x - imgSize.x) * 0.5f, pos.y + (avail.y - imgSize.y) * 0.5f);
        }
        ImGui::SetCursorScreenPos(imgMin);
        ImGui::Image(tex(show->display), imgSize);
    } else ImGui::Dummy(avail);
    viewportHovered = ImGui::IsItemHovered();
    // drop a material ball on a part
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload("CR_MAT")) {
            int li = *(const int*)pl->Data;
            ImVec2 mp = ImGui::GetIO().MousePos;
            RenderTarget& t = vpFull.spp > 0 ? vpFull : vpFast;
            int id = tracer.readId(t, (int)((mp.x - imgMin.x) / imgSize.x * t.w), (int)((mp.y - imgMin.y) / imgSize.y * t.h));
            if (li >= 0 && li < (int)library.items.size()) {
                if (id >= 0 && id < (int)scene.model.parts.size()) { assignMaterial(id, *library.items[li]); sel = {Selection::Part, id}; }
                else log("Drop the material onto a part of the vehicle.", 1);
            }
        }
        ImGui::EndDragDropTarget();
    }
    // images dropped on the window: a sticker where they landed (or the next click when outside the viewport)
    if (!pendingStickerDrops.empty()) {
        auto drops = pendingStickerDrops;
        pendingStickerDrops.clear();
        for (auto& [img, at] : drops) {
            bool inside = at.x >= imgMin.x && at.y >= imgMin.y && at.x < imgMin.x + imgSize.x && at.y < imgMin.y + imgSize.y;
            if (!inside || !placeSticker(img, at)) beginStickerPlacement(img);
        }
    }
    if (!stickerPlacing.empty()) {
        std::string hint = "Click on the vehicle to place " + u8str(u8path(stickerPlacing).filename()) + "   (Esc / right-click cancels)";
        ImVec2 ts = ImGui::CalcTextSize(hint.c_str());
        ImVec2 c(pos.x + avail.x * 0.5f, pos.y + 30);
        dl->AddRectFilled(ImVec2(c.x - ts.x * 0.5f - 12, c.y - 14), ImVec2(c.x + ts.x * 0.5f + 12, c.y + 14), theme::kOverlay);
        dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), theme::kOrange, hint.c_str());
    }
    if (!job.running()) {
        ImGuizmo::BeginFrame();
        drawViewportOverlays(imgMin, imgSize);
        handleViewportInput(imgMin, imgSize);
        drawViewCube(ImVec2(pos.x + avail.x, pos.y));
        drawNavBar(ImVec2(pos.x + avail.x * 0.5f, pos.y + avail.y));
        drawAxes(ImVec2(pos.x, pos.y + avail.y));
    }
    // statistics
    if (showStats) {
        char buf[256];
        const auto& st = tracer.stats();
        if (job.running())
            snprintf(buf, sizeof buf, "RENDERING  %s  %.0f%%", job.status().c_str(), job.progress() * 100.f);
        else
            snprintf(buf, sizeof buf, "%s%d / %d samples   %.1f s   %.2fM tris   %s%s", interacting ? "PREVIEW  " : "", vpFull.spp, scene.settings.viewportMaxSamples,
                     lastSampleTime, st.triangles / 1e6, vpFull.hasDenoised ? "denoised" : (scene.settings.denoise ? "denoise pending" : "raw"),
                     tracer.busy() ? "   building BVH..." : (paused ? "   PAUSED" : ""));
        ImVec2 tp(pos.x + 12, pos.y + 10);          // top left, where 4D CASE writes its sketch line
        dl->AddText(ImVec2(tp.x + 1, tp.y + 1), IM_COL32(0, 0, 0, 200), buf);
        dl->AddText(tp, theme::kTextDim, buf);
        // progress hairline
        float f = std::min(1.f, (float)vpFull.spp / std::max(1, scene.settings.viewportMaxSamples));
        dl->AddRectFilled(ImVec2(pos.x, pos.y + avail.y - 2), ImVec2(pos.x + avail.x * f, pos.y + avail.y), theme::kOrangeDim);
    }
    if (importRunning && importProg) {
        ImVec2 c(pos.x + avail.x * 0.5f, pos.y + avail.y * 0.5f);
        std::string s = importProg->stage() + "  " + std::to_string((int)(importProg->fraction * 100)) + "%";
        ImVec2 ts = ImGui::CalcTextSize(s.c_str());
        dl->AddRectFilled(ImVec2(c.x - ts.x * 0.5f - 14, c.y - 18), ImVec2(c.x + ts.x * 0.5f + 14, c.y + 18), theme::kOverlay);
        dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), theme::kText, s.c_str());
    }
    ImGui::End();
}


// ------------------------------------------------------------------ studio gallery popup
void App::drawStudioPicker() {
    if (!ImGui::BeginPopup("StudioPicker")) return;
    ImGui::PushFont(fontBold, 0.f);
    ImGui::TextUnformatted("PHOTO STUDIOS");
    ImGui::PopFont();
    ImGui::Separator();
    float lh = ImGui::GetTextLineHeight();
    for (size_t i = 0; i < studioNames().size(); ++i) {
        ImGui::PushID((int)i);
        bool cur = scene.studioName == studioNames()[i];
        float w = std::max(ImGui::CalcTextSize(studioDescriptions()[i].c_str()).x + theme::px(44), theme::px(420));
        if (ImGui::Selectable("##st", cur, 0, ImVec2(w, lh * 2.2f))) applyStudioPreset((int)i);
        ImVec2 p = ImGui::GetItemRectMin();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        drawIcon(dl, Icon::Studio, ImVec2(p.x + theme::px(16), p.y + lh * 1.1f), theme::px(18), theme::kOrange);
        dl->AddText(ImVec2(p.x + theme::px(36), p.y + 1), cur ? theme::kOrange : theme::kText, studioNames()[i].c_str());
        dl->AddText(ImVec2(p.x + theme::px(36), p.y + lh + 2), theme::kTextDim, studioDescriptions()[i].c_str());
        ImGui::PopID();
    }
    auto mine = userStudios();
    if (!mine.empty()) {
        ImGui::Separator();
        ImGui::TextDisabled("MY STUDIOS");
        for (auto& f : mine) if (ImGui::Selectable(u8str(u8path(f).stem()).c_str())) loadStudioFile(f);
    }
    ImGui::Separator();
    if (ImGui::Selectable("Import a studio file...")) {
        auto p = openFileDialog("4D CASE RENDERING studio (*.4dcrstudio)|*.4dcrstudio;*.3dcrstudio", "Import studio");
        if (!p.empty()) loadStudioFile(p);
    }
    ImGui::TextDisabled("The vehicle, camera and materials stay; lights, walls, floor and background change.");
    ImGui::EndPopup();
}

// ------------------------------------------------------------------ MATERIAL EDITOR (double-click a ball)
void App::openMaterialEditor(const Material& m) {
    if (editMat.previewTex) { glDeleteTextures(1, &editMat.previewTex); editMat.previewTex = 0; }
    editMat = m;
    editMat.previewTex = 0;
    editMat.previewDirty = true;
    editSourceName = m.name;
    editSourceBuiltin = m.builtin;
    std::string nm = m.builtin ? m.name + " (my version)" : m.name;
    snprintf(saveAsName, sizeof saveAsName, "%s", nm.c_str());
    showMatEditor = true;
    ImGui::SetWindowFocus("MATERIAL EDITOR");
}

void App::drawMaterialEditorWindow() {
    ImGui::SetNextWindowSize(ImVec2(theme::px(560), std::min(theme::px(820), ImGui::GetMainViewport()->WorkSize.y * 0.9f)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("MATERIAL EDITOR", &showMatEditor, ImGuiWindowFlags_NoDocking)) { ImGui::End(); return; }
    float bw = std::min(ImGui::GetContentRegionAvail().x * 0.5f, theme::px(224));
    if (editMat.previewTex) ImGui::Image(tex(editMat.previewTex), ImVec2(bw, bw));
    else ImGui::Dummy(ImVec2(bw, bw));
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::TextDisabled("Editing a copy of");
    ImGui::TextWrapped("%s", editSourceName.c_str());
    ImGui::TextDisabled("%s", editSourceBuiltin ? "(built-in material)" : "(your material)");
    ImGui::Spacing();
    ImGui::TextDisabled("Library category");
    const char* cats[] = {"My Materials", "Paint", "Metal", "Glass", "Plastic", "Rubber", "Carbon", "Interior", "Clay", "Wood", "Prototype", "Photo", "RC Car", "Real", "Light"};
    int ci = 0;
    for (int i = 0; i < IM_ARRAYSIZE(cats); ++i) if (editMat.category == cats[i]) ci = i;
    ImGui::SetNextItemWidth(-1);
    if (ImGui::Combo("##cat", &ci, cats, IM_ARRAYSIZE(cats))) editMat.category = cats[ci];
    ImGui::EndGroup();
    ImGui::Separator();
    ImGui::BeginChild("params", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * 2.4f));
    drawMaterialEditor(editMat, false);
    ImGui::EndChild();
    ImGui::Separator();
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##saveas", "Name of the new material", saveAsName, sizeof saveAsName);
    if (theme::accentButton("Save as new material")) {
        Material c = editMat;
        c.name = saveAsName[0] ? std::string(saveAsName) : editMat.name + " copy";
        auto existing = library.find(c.name);
        if (existing && existing->builtin) c.name += " (mine)";
        if (c.category.empty()) c.category = "My Materials";
        c.builtin = false; c.previewTex = 0;
        std::string err;
        if (library.saveUser(c, &err)) { log("Saved " + c.name + " to the library"); editSourceName = c.name; editSourceBuiltin = false; }
        else log(err, 2);
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(editSourceBuiltin);
    if (ImGui::Button("Save")) {
        Material c = editMat; c.name = editSourceName; c.builtin = false; c.previewTex = 0;
        std::string err;
        if (library.saveUser(c, &err)) log("Updated " + c.name); else log(err, 2);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Assign to selection")) {
        Material c = editMat; c.previewTex = 0;
        if (saveAsName[0]) c.name = saveAsName;
        assignMaterialToSelection(c);
    }
    ImGui::SameLine();
    if (ImGui::Button("Close")) showMatEditor = false;
    ImGui::End();
}

} // namespace cr
