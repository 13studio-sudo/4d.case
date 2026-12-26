// 4D CASE CFD - line icons drawn with ImDrawList (orange / white, 4D CASE toolbar style)
#pragma once
#include <imgui.h>

enum class Icon {
    Import, OpenCase, Sample, Save, Undo, Redo, Move, Rotate, Ground, Center, Tunnel, Boundary, Area, Mesh, Box, FitBox,
    Quick, Paper, Run, Stop, WriteNow, Resume, Pressure, Velocity, Qcrit, Chart, Export, Camera, ParaView, Settings,
    Home, FitView, Perspective, Grid, Axes, Eye, EyeOff, Cube, Folder, Plus, Close, Check, Warn, Logo, Bench, Plane, Wind
};

void drawIcon(ImDrawList* dl, Icon id, ImVec2 pos, float size, ImU32 col, ImU32 col2);
// toolbar-style button: icon + optional label underneath handled by caller. Returns clicked.
bool iconButton(const char* id, Icon icon, float size, bool active = false, const char* tooltip = nullptr, bool enabled = true);
