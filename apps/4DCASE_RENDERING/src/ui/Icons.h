// Vector icons drawn with ImDrawList (no image files), the same line design in every 4D CASE app.
#pragma once
#include <imgui.h>

namespace cr {
enum class Icon {
    Logo, Import, Open, Save, Undo, Redo, Softbox, Strip, Board, Flag, Camera, SaveView, Focus,
    ViewFront, ViewSide, ViewTop, Studio, Hdri, Floor, Render, Video, Blender, Screenshot, Material,
    Assign, NewMaterial, ImportPbr, Move, Rotate, Select, Fit, Home, Orbit, Pan, Zoom, Eye, EyeOff,
    Light, Part, Folder, Globe, Trash, Duplicate, Denoise, Turntable, Settings, Pause, Play, Clay, Sticker
};
void drawIcon(ImDrawList* dl, Icon icon, ImVec2 c, float s, ImU32 accent, ImU32 light = 0);   // light 0: the text colour
// toolbar button: square, icon in the middle, tooltip; returns true when clicked
bool iconButton(const char* id, Icon icon, const char* tooltip, bool active = false, float size = 30.f);
}
