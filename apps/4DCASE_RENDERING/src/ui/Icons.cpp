#include "ui/Icons.h"
#include "ui/Theme.h"
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <utility>

namespace cr {

// Every outline is one path with mitred corners, so lines that meet are joined; lines that end on another line end on
// its centre. Arrows have a filled, pointed head and the shaft stops at its base. Straight lines sit on whole pixels.
void drawIcon(ImDrawList* dl, Icon ic, ImVec2 mid, float s, ImU32 c, ImU32 c2) {
    if (!c2) c2 = theme::kText;
    s = std::round(s);
    const ImVec2 o(std::round(mid.x - s * 0.5f), std::round(mid.y - s * 0.5f));   // c: accent, c2: light lines
    const float t = std::max(1.f, std::round(std::round(s * 0.07f) * 0.72f));   // stroke, whole pixels: crisp at every size
    const bool odd = ((int)t & 1) != 0;
    auto snap = [&](float v) { return odd ? std::floor(v) + 0.5f : std::round(v); };
    auto P = [&](float x, float y) { return ImVec2(o.x + x * s, o.y + y * s); };
    auto S = [&](float x, float y) { return ImVec2(snap(o.x + x * s), snap(o.y + y * s)); };
    struct V { float x, y; };
    auto path = [&](std::initializer_list<V> v, ImU32 col, bool closed) {
        ImVec2 p[16];
        int n = 0;
        for (auto& q : v) if (n < 16) p[n++] = S(q.x, q.y);
        dl->AddPolyline(p, n, col, closed ? ImDrawFlags_Closed : 0, t);
    };
    auto open = [&](std::initializer_list<V> v, ImU32 col) { path(v, col, false); };
    auto shape = [&](std::initializer_list<V> v, ImU32 col) { path(v, col, true); };
    auto L = [&](float x0, float y0, float x1, float y1, ImU32 col) { path({{x0, y0}, {x1, y1}}, col, false); };
    auto R = [&](float x0, float y0, float x1, float y1, ImU32 col) { path({{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}, col, true); };
    auto RF = [&](float x0, float y0, float x1, float y1, ImU32 col) { dl->AddRectFilled(S(x0, y0), S(x1, y1), col); };
    auto C = [&](float x, float y, float r, ImU32 col) { dl->AddCircle(S(x, y), r * s, col, 48, t); };
    auto CF = [&](float x, float y, float r, ImU32 col) { dl->AddCircleFilled(S(x, y), r * s, col, 32); };
    auto tri = [&](ImVec2 a, ImVec2 b, ImVec2 d, ImU32 col) {   // smooth edges need a clockwise triangle
        if ((b.x - a.x) * (d.y - a.y) - (b.y - a.y) * (d.x - a.x) < 0) std::swap(b, d);
        dl->AddTriangleFilled(a, b, d, col);
    };
    auto T = [&](float x0, float y0, float x1, float y1, float x2, float y2, ImU32 col) { tri(P(x0, y0), P(x1, y1), P(x2, y2), col); };
    float hl = 0.24f, hw = 0.125f;   // arrow head: length and half width
    auto headAt = [&](ImVec2 tip, float dx, float dy, ImU32 col) {   // dx, dy: unit direction
        ImVec2 b(tip.x - dx * hl * s, tip.y - dy * hl * s);
        tri(tip, ImVec2(b.x - dy * hw * s, b.y + dx * hw * s), ImVec2(b.x + dy * hw * s, b.y - dx * hw * s), col);
    };
    auto arrow = [&](float x0, float y0, float x1, float y1, ImU32 col) {   // pointed at x1, y1
        ImVec2 a = S(x0, y0), b = S(x1, y1);
        float dx = b.x - a.x, dy = b.y - a.y, l = std::max(1e-3f, std::sqrt(dx * dx + dy * dy));
        dx /= l; dy /= l;
        ImVec2 line[2] = {a, ImVec2(b.x - dx * hl * 0.9f * s, b.y - dy * hl * 0.9f * s)};
        dl->AddPolyline(line, 2, col, 0, t);
        headAt(b, dx, dy, col);
    };
    auto arcArrow = [&](float x, float y, float r, float a0, float a1, ImU32 col) {   // arc from a0 to a1, pointed at a1
        float sg = a1 > a0 ? 1.f : -1.f, back = a1 - sg * hl / r, mid = a1 - sg * hl * 0.5f / r;
        dl->PathArcTo(P(x, y), r * s, a0, back + sg * 0.12f, 32);
        dl->PathStroke(col, 0, t);
        headAt(P(x + std::cos(a1) * r, y + std::sin(a1) * r), -std::sin(mid) * sg, std::cos(mid) * sg, col);
    };
    auto box3 = [&](float x0, float y0, float w, float h, float d, ImU32 col) {   // isometric box: outline, then the three inner edges
        shape({{x0, y0 + d}, {x0 + d, y0}, {x0 + w + d, y0}, {x0 + w + d, y0 + h}, {x0 + w, y0 + d + h}, {x0, y0 + d + h}}, col);
        open({{x0, y0 + d}, {x0 + w, y0 + d}, {x0 + w + d, y0}}, col);
        L(x0 + w, y0 + d, x0 + w, y0 + d + h, col);
    };
    auto eye = [&](ImU32 col) {   // two arcs in one closed path: pointed, joined corners
        const float r = 0.52f, a = 0.876f;   // half width 0.4
        dl->PathArcTo(P(0.5f, 0.5f + r * std::cos(a)), r * s, -1.5708f - a, -1.5708f + a, 24);
        dl->PathArcTo(P(0.5f, 0.5f - r * std::cos(a)), r * s, 1.5708f - a + 0.02f, 1.5708f + a - 0.02f, 24);
        dl->PathStroke(col, ImDrawFlags_Closed, t);
    };
    const bool tiny = s < 22;
    const ImU32 glow = (c & 0x00FFFFFF) | 0x5A000000;   // soft fill, always behind the lines
    auto fill = [&](std::initializer_list<V> v, ImU32 col) {
        ImVec2 p[8]; int n = 0;
        for (auto& q : v) if (n < 8) p[n++] = S(q.x, q.y);
        dl->AddConvexPolyFilled(p, n, col);
    };
    auto ring = [&](float x, float y, float rx, float ry, ImU32 col) { dl->AddEllipse(S(x, y), ImVec2(rx * s, ry * s), col, 0, 48, t); };
    auto cube = [&](int face) {   // view icons: the face you look at is filled
        if (face == 0) fill({{0.1f, 0.37f}, {0.65f, 0.37f}, {0.65f, 0.89f}, {0.1f, 0.89f}}, c);
        if (face == 1) fill({{0.65f, 0.37f}, {0.9f, 0.12f}, {0.9f, 0.64f}, {0.65f, 0.89f}}, c);
        if (face == 2) fill({{0.1f, 0.37f}, {0.35f, 0.12f}, {0.9f, 0.12f}, {0.65f, 0.37f}}, c);
        box3(0.1f, 0.12f, 0.55f, 0.52f, 0.25f, c2);
    };
    auto film = [&]() { shape({{0.04f, 0.24f}, {0.66f, 0.24f}, {0.66f, 0.76f}, {0.04f, 0.76f}}, c2); };   // camera body
    auto lens = [&]() { shape({{0.66f, 0.42f}, {0.96f, 0.24f}, {0.96f, 0.76f}, {0.66f, 0.58f}}, c2); };
    auto folder = [&]() {
        open({{0.08f, 0.84f}, {0.08f, 0.2f}, {0.36f, 0.2f}, {0.46f, 0.32f}, {0.82f, 0.32f}, {0.82f, 0.47f}}, c2);
        shape({{0.08f, 0.84f}, {0.25f, 0.47f}, {0.98f, 0.47f}, {0.81f, 0.84f}}, c);
    };
    switch (ic) {
    case Icon::Logo: // the 4D CASE cube mark
        shape({{0.5f, 0.05f}, {0.9f, 0.27f}, {0.9f, 0.73f}, {0.5f, 0.95f}, {0.1f, 0.73f}, {0.1f, 0.27f}}, c);
        open({{0.1f, 0.27f}, {0.5f, 0.49f}, {0.9f, 0.27f}}, c); L(0.5f, 0.49f, 0.5f, 0.95f, c); break;
    case Icon::Import: open({{0.3f, 0.42f}, {0.12f, 0.42f}, {0.12f, 0.9f}, {0.88f, 0.9f}, {0.88f, 0.42f}, {0.7f, 0.42f}}, c2); arrow(0.5f, 0.06f, 0.5f, 0.7f, c); break;
    case Icon::Open: case Icon::Folder: folder(); break;
    case Icon::Save:
        open({{0.28f, 0.88f}, {0.28f, 0.56f}, {0.72f, 0.56f}, {0.72f, 0.88f}}, c); RF(0.3f, 0.12f, 0.62f, 0.36f, c2);
        shape({{0.12f, 0.12f}, {0.72f, 0.12f}, {0.88f, 0.28f}, {0.88f, 0.88f}, {0.12f, 0.88f}}, c2); break;
    case Icon::Undo: arcArrow(0.52f, 0.56f, 0.34f, 7.1f, 3.35f, c2); break;
    case Icon::Redo: arcArrow(0.48f, 0.56f, 0.34f, 2.32f, 6.07f, c2); break;
    case Icon::Softbox: // lit panel on a stand
        L(0.5f, 0.66f, 0.5f, 0.94f, c2); L(0.3f, 0.94f, 0.7f, 0.94f, c2);
        RF(0.1f, 0.12f, 0.9f, 0.66f, glow); R(0.1f, 0.12f, 0.9f, 0.66f, c); break;
    case Icon::Strip: // tall lit panel with rays
        RF(0.16f, 0.06f, 0.42f, 0.94f, glow); R(0.16f, 0.06f, 0.42f, 0.94f, c);
        for (int i = 0; i < 3; ++i) L(0.56f, 0.26f + i * 0.24f, i == 1 ? 0.94f : 0.84f, 0.26f + i * 0.24f, c2);
        break;
    case Icon::Board: // white card on two feet
        L(0.28f, 0.8f, 0.16f, 0.96f, c); L(0.72f, 0.8f, 0.84f, 0.96f, c);
        RF(0.14f, 0.08f, 0.86f, 0.8f, (c2 & 0x00FFFFFF) | 0x5A000000); R(0.14f, 0.08f, 0.86f, 0.8f, c2); break;
    case Icon::Flag: // the same card, black
        L(0.28f, 0.8f, 0.16f, 0.96f, c); L(0.72f, 0.8f, 0.84f, 0.96f, c);
        RF(0.14f, 0.08f, 0.86f, 0.8f, IM_COL32(8, 8, 9, 255)); R(0.14f, 0.08f, 0.86f, 0.8f, c2); break;
    case Icon::Camera: lens(); film(); C(0.35f, 0.5f, 0.12f, c); break;
    case Icon::SaveView: lens(); film(); L(0.35f, 0.34f, 0.35f, 0.66f, c); L(0.19f, 0.5f, 0.51f, 0.5f, c); break;
    case Icon::Focus:
        open({{0.08f, 0.32f}, {0.08f, 0.08f}, {0.32f, 0.08f}}, c2); open({{0.68f, 0.08f}, {0.92f, 0.08f}, {0.92f, 0.32f}}, c2);
        open({{0.92f, 0.68f}, {0.92f, 0.92f}, {0.68f, 0.92f}}, c2); open({{0.32f, 0.92f}, {0.08f, 0.92f}, {0.08f, 0.68f}}, c2); C(0.5f, 0.5f, 0.2f, c); break;
    case Icon::ViewFront: cube(0); break;
    case Icon::ViewSide: cube(1); break;
    case Icon::ViewTop: cube(2); break;
    case Icon::Studio: // cyclorama: the wall sweeps into the floor, a ball stands on it
        dl->PathLineTo(S(0.1f, 0.08f)); dl->PathArcTo(ImVec2(S(0.1f, 0).x + 0.32f * s, S(0, 0.88f).y - 0.32f * s), 0.32f * s, 3.14159f, 1.5708f, 20); dl->PathLineTo(S(0.96f, 0.88f));
        dl->PathStroke(c2, 0, t);
        C(0.66f, 0.57f, 0.2f, c); break;
    case Icon::Hdri: // globe with the horizon
        dl->PathEllipticalArcTo(S(0.5f, 0.5f), ImVec2(0.4f * s, 0.16f * s), 0, 3.14159f, 0.f, 24); dl->PathStroke(c, 0, t);
        if (!tiny) { dl->PathEllipticalArcTo(S(0.5f, 0.5f), ImVec2(0.18f * s, 0.4f * s), 0, 1.5708f, 4.7124f, 24); dl->PathStroke(c, 0, t); }
        C(0.5f, 0.5f, 0.42f, c2); break;
    case Icon::Globe:
        L(0.08f, 0.5f, 0.92f, 0.5f, c); ring(0.5f, 0.5f, 0.2f, 0.42f, c); C(0.5f, 0.5f, 0.42f, c2); break;
    case Icon::Floor: // plane with one tile line each way
        L(0.385f, 0.3f, 0.385f - 0.22f + 0.05f, 0.76f, c); L(0.66f, 0.3f, 0.66f - 0.22f + 0.05f + 0.1f, 0.76f, c);
        shape({{0.26f, 0.28f}, {0.98f, 0.28f}, {0.74f, 0.78f}, {0.02f, 0.78f}}, c2); break;
    case Icon::Render: { // aperture: six blades, each ends on the ring
        if (tiny) CF(0.5f, 0.5f, 0.17f, c);
        for (int i = 0; i < 6 && !tiny; ++i) {
            float a = i * 1.0472f, b = a + 2.0944f;
            ImVec2 p0 = P(0.5f + 0.42f * std::cos(a), 0.5f + 0.42f * std::sin(a)), p1 = P(0.5f + 0.42f * std::cos(b), 0.5f + 0.42f * std::sin(b));
            ImVec2 q[2] = {p0, ImVec2(p0.x + (p1.x - p0.x) * 0.667f, p0.y + (p1.y - p0.y) * 0.667f)};
            dl->AddPolyline(q, 2, c, 0, t);
        }
        dl->AddCircle(P(0.5f, 0.5f), 0.42f * s, c2, 48, t); break;
    }
    case Icon::Video: lens(); film(); T(0.26f, 0.36f, 0.26f, 0.64f, 0.5f, 0.5f, c); break;
    case Icon::Blender: { // three arms touch the ring as tangents, the ring lies on top
        const float q = 0.28f * 0.7071f;
        auto arm = [&](float x0, float y0, float x1, float y1) { ImVec2 p[2] = {P(x0, y0), P(x1, y1)}; dl->AddPolyline(p, 2, c2, 0, t); };
        const float x = 0.64f, y = 0.62f;
        arm(x - q, y - q, x - q - 0.32f, y - q + 0.32f); arm(0.02f, y - 0.28f, x, y - 0.28f); arm(x + q - 0.36f, y - q - 0.36f, x + q, y - q);
        dl->AddCircle(P(x, y), 0.28f * s, c, 48, t); dl->AddCircleFilled(P(x, y), (tiny ? 0.09f : 0.1f) * s, c2, 24); break;
    }
    case Icon::Screenshot: shape({{0.06f, 0.3f}, {0.3f, 0.3f}, {0.38f, 0.16f}, {0.62f, 0.16f}, {0.7f, 0.3f}, {0.94f, 0.3f}, {0.94f, 0.86f}, {0.06f, 0.86f}}, c2); C(0.5f, 0.57f, 0.17f, c); break;
    case Icon::Material: CF(0.37f, 0.37f, 0.11f, c); C(0.5f, 0.5f, 0.4f, c2); break;
    case Icon::Assign: C(0.38f, 0.62f, 0.32f, c2); arrow(0.96f, 0.04f, 0.42f, 0.58f, c); break;
    case Icon::NewMaterial: CF(0.3f, 0.5f, 0.08f, c2); C(0.4f, 0.62f, 0.32f, c2); L(0.82f, 0.04f, 0.82f, 0.4f, c); L(0.64f, 0.22f, 1.0f, 0.22f, c); break;
    case Icon::ImportPbr: RF(0.1f, 0.1f, 0.5f, 0.5f, c); RF(0.5f, 0.5f, 0.9f, 0.9f, c); L(0.5f, 0.1f, 0.5f, 0.9f, c2); L(0.1f, 0.5f, 0.9f, 0.5f, c2); R(0.1f, 0.1f, 0.9f, 0.9f, c2); break;
    case Icon::Move: arrow(0.5f, 0.5f, 0.5f, 0.02f, c); arrow(0.5f, 0.5f, 0.5f, 0.98f, c); arrow(0.5f, 0.5f, 0.02f, 0.5f, c); arrow(0.5f, 0.5f, 0.98f, 0.5f, c); break;
    case Icon::Pan: // hand-less pan: the same cross, light, around a dot
        arrow(0.5f, 0.5f, 0.5f, 0.02f, c2); arrow(0.5f, 0.5f, 0.5f, 0.98f, c2); arrow(0.5f, 0.5f, 0.02f, 0.5f, c2); arrow(0.5f, 0.5f, 0.98f, 0.5f, c2); CF(0.5f, 0.5f, 0.12f, c); break;
    case Icon::Rotate: arcArrow(0.5f, 0.5f, 0.36f, 0.9f, 6.2f, c); CF(0.5f, 0.5f, 0.08f, c2); break;
    case Icon::Select:
        if (tiny) { ImVec2 p[4] = {P(0.22f, 0.04f), P(0.84f, 0.62f), P(0.46f, 0.64f), P(0.22f, 0.92f)}; dl->AddConcavePolyFilled(p, 4, c2); break; }   // solid: an outline would close up
        shape({{0.22f, 0.08f}, {0.22f, 0.8f}, {0.42f, 0.62f}, {0.56f, 0.92f}, {0.68f, 0.86f}, {0.54f, 0.57f}, {0.8f, 0.55f}}, c2); break;
    case Icon::Fit:
        open({{0.08f, 0.32f}, {0.08f, 0.08f}, {0.32f, 0.08f}}, c2); open({{0.68f, 0.08f}, {0.92f, 0.08f}, {0.92f, 0.32f}}, c2);
        open({{0.92f, 0.68f}, {0.92f, 0.92f}, {0.68f, 0.92f}}, c2); open({{0.32f, 0.92f}, {0.08f, 0.92f}, {0.08f, 0.68f}}, c2); R(0.33f, 0.33f, 0.67f, 0.67f, c); break;
    case Icon::Home: shape({{0.2f, 0.46f}, {0.2f, 0.9f}, {0.8f, 0.9f}, {0.8f, 0.46f}}, c2); open({{0.04f, 0.56f}, {0.5f, 0.12f}, {0.96f, 0.56f}}, c2); break;
    case Icon::Orbit: { // the far half of the orbit passes behind the ball
        dl->PathEllipticalArcTo(P(0.5f, 0.5f), ImVec2(0.46f * s, 0.18f * s), 0, 3.14159f, 6.28318f, 24); dl->PathStroke(c, 0, t);
        dl->AddCircleFilled(P(0.5f, 0.5f), 0.24f * s, c2, 40);
        dl->PathEllipticalArcTo(P(0.5f, 0.5f), ImVec2(0.46f * s, 0.18f * s), 0, 0.f, 3.14159f, 24); dl->PathStroke(c, 0, t); break;
    }
    case Icon::Zoom: { ImVec2 q[2] = {P(0.64f, 0.64f), P(0.94f, 0.94f)}; dl->AddPolyline(q, 2, c, 0, t * 1.6f); dl->AddCircle(P(0.4f, 0.4f), 0.32f * s, c2, 48, t); break; }
    case Icon::Eye: eye(c); CF(0.5f, 0.5f, 0.12f, c); break;
    case Icon::EyeOff: eye(c); L(0.14f, 0.86f, 0.86f, 0.14f, c); break;
    case Icon::Light: { // bulb: one closed outline, socket lines below
        dl->PathArcTo(P(0.5f, 0.38f), 0.3f * s, 2.2f, 7.225f, 32); dl->PathLineTo(P(0.66f, 0.74f)); dl->PathLineTo(P(0.34f, 0.74f)); dl->PathStroke(c, ImDrawFlags_Closed, t);
        L(0.38f, 0.88f, 0.62f, 0.88f, c2); break;
    }
    case Icon::Part:
        shape({{0.5f, 0.05f}, {0.9f, 0.27f}, {0.9f, 0.73f}, {0.5f, 0.95f}, {0.1f, 0.73f}, {0.1f, 0.27f}}, c2);
        open({{0.1f, 0.27f}, {0.5f, 0.49f}, {0.9f, 0.27f}}, c2); L(0.5f, 0.49f, 0.5f, 0.95f, c2); break;
    case Icon::Trash:
        if (!tiny) { L(0.42f, 0.42f, 0.42f, 0.76f, c); L(0.58f, 0.42f, 0.58f, 0.76f, c); } else L(0.5f, 0.42f, 0.5f, 0.76f, c);
        open({{0.36f, 0.24f}, {0.36f, 0.08f}, {0.64f, 0.08f}, {0.64f, 0.24f}}, c2); open({{0.2f, 0.24f}, {0.26f, 0.92f}, {0.74f, 0.92f}, {0.8f, 0.24f}}, c2); L(0.08f, 0.24f, 0.92f, 0.24f, c2); break;
    case Icon::Duplicate: // the back sheet stops where the front sheet covers it
        open({{0.34f, 0.66f}, {0.08f, 0.66f}, {0.08f, 0.08f}, {0.66f, 0.08f}, {0.66f, 0.34f}}, c2); R(0.34f, 0.34f, 0.92f, 0.92f, c); break;
    case Icon::Denoise: { // noise on the left, a clean half on the right; the grains sit on whole pixels
        const ImVec2 a = S(0.1f, 0.1f), b = S(0.9f, 0.9f);
        const float x0 = a.x + t * 0.5f, y0 = a.y + t * 0.5f, x1 = std::round(o.x + 0.5f * s), y1 = b.y - t * 0.5f;
        const float g = tiny ? 1.f : std::max(1.f, std::round(0.065f * s));
        const int nx = std::max(2, (int)((x1 - x0 - g) / (2 * g))), ny = std::max(2, (int)((y1 - y0 - g) / (2 * g)));
        const float gx = std::floor((x1 - x0 - (2 * nx - 1) * g) * 0.5f), gy = std::floor((y1 - y0 - (2 * ny - 1) * g) * 0.5f);
        for (int i = 0; i < nx; ++i) for (int j = 0; j < ny; ++j) if ((i + j) % 2 == 0) {
            ImVec2 p(x0 + gx + i * 2 * g, y0 + gy + j * 2 * g); dl->AddRectFilled(p, ImVec2(p.x + g, p.y + g), c2);
        }
        dl->AddRectFilled(ImVec2(x1, y0), ImVec2(b.x, y1), c); R(0.1f, 0.1f, 0.9f, 0.9f, c2); break;
    }
    case Icon::Turntable: { // box on a disc, the arrow follows the front edge
        dl->PathEllipticalArcTo(P(0.5f, 0.72f), ImVec2(0.46f * s, 0.2f * s), 0, 2.75f, 6.28318f + 1.25f, 40); dl->PathStroke(c, 0, t);
        hl = 0.22f; hw = 0.12f; headAt(P(0.42f, 0.91f), -1, 0, c);
        RF(0.32f, 0.12f, 0.68f, 0.72f, theme::kPanelBg); R(0.32f, 0.12f, 0.68f, 0.72f, c2); break;
    }
    case Icon::Settings:
        for (int i = 0; i < 8; ++i) {
            float a = i * 0.785398f, ca = std::cos(a), sa = std::sin(a);
            ImVec2 q[2] = {P(0.5f + ca * 0.28f, 0.5f + sa * 0.28f), P(0.5f + ca * 0.46f, 0.5f + sa * 0.46f)};
            dl->AddPolyline(q, 2, c2, 0, t * 1.8f);
        }
        dl->AddCircle(P(0.5f, 0.5f), 0.29f * s, c2, 48, t); dl->AddCircleFilled(P(0.5f, 0.5f), 0.1f * s, c, 32); break;
    case Icon::Pause: RF(0.2f, 0.14f, 0.42f, 0.86f, c); RF(0.58f, 0.14f, 0.8f, 0.86f, c); break;
    case Icon::Play: T(0.22f, 0.1f, 0.22f, 0.9f, 0.9f, 0.5f, c); break;
    case Icon::Sticker: // sheet with a folded corner
        if (tiny) CF(0.4f, 0.4f, 0.14f, c); else C(0.4f, 0.4f, 0.14f, c);
        open({{0.9f, 0.6f}, {0.6f, 0.6f}, {0.6f, 0.9f}}, c);
        shape({{0.1f, 0.1f}, {0.9f, 0.1f}, {0.9f, 0.6f}, {0.6f, 0.9f}, {0.1f, 0.9f}}, c2); break;
    case Icon::Clay: CF(0.5f, 0.5f, 0.4f, IM_COL32(150, 148, 142, 255)); C(0.5f, 0.5f, 0.4f, c); break;
    }
}

bool iconButton(const char* id, Icon icon, const char* tip, bool active, float size) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton(id, ImVec2(size, size));
    bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (active) dl->AddRectFilled(p, ImVec2(p.x + size, p.y + size), IM_COL32(240, 125, 31, 55));
    else if (hov) dl->AddRectFilled(p, ImVec2(p.x + size, p.y + size), IM_COL32(255, 255, 255, 22));
    drawIcon(dl, icon, ImVec2(p.x + size * 0.5f, p.y + size * 0.5f), size * 0.68f, theme::kOrange, theme::kText);
    if (hov && tip && *tip) ImGui::SetTooltip("%s", tip);
    return clicked;
}

}
