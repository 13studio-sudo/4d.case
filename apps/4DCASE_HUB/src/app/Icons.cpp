#include "Icons.h"
#include "Theme.h"
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <utility>

// The LMP-012 as a small toy car, nose left, without mirrors, rims and tail wing: the same humps (front wheel, canopy,
// rear wheel) as the CAD side view, but short and tall with big wheels. x along the car, y above the ground, in car lengths.
static const ImVec2 kCar[] = {
    {0.000f, 0.135f}, {0.030f, 0.185f}, {0.085f, 0.240f}, {0.150f, 0.285f}, {0.215f, 0.300f}, {0.275f, 0.292f}, {0.325f, 0.320f}, {0.385f, 0.372f}, {0.450f, 0.402f},
    {0.515f, 0.405f}, {0.590f, 0.382f}, {0.665f, 0.342f}, {0.725f, 0.320f}, {0.800f, 0.325f}, {0.875f, 0.315f}, {0.940f, 0.288f}, {0.990f, 0.245f}};
static const ImVec2 kTail[] = {{0.965f, 0.160f}, {0.965f, 0.090f}};
static const float kCarFloor = 0.090f;
static const float kWheel[2][2] = {{0.215f, 0.105f}, {0.800f, 0.105f}};   // centre along the car, radius (= centre height)

// Every outline is one path with mitred corners, so lines that meet are joined; lines that end on another line end on
// its centre. Arrows have a filled, pointed head and the shaft stops at its base. Straight lines sit on whole pixels.
void drawIcon(ImDrawList* dl, Icon id, ImVec2 o, float s, ImU32 c, ImU32 c2) {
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
    // the car standing on yg, w long: one path from wheel to wheel over the roof, the sill, two rings as wheels
    auto car = [&](float x, float yg, float w, ImU32 col) {
        const float k = w * s, ct = std::max(1.f, std::round(t * 0.85f)), half = ((int)ct & 1) ? 0.5f : 0.f;
        const float px = std::round(o.x + x * s), gy = std::round(o.y + yg * s) - ct * 0.5f;
        auto Q = [&](float u, float v) { return ImVec2(px + u * k, gy - v * k); };
        const float yf = std::floor(Q(0, kCarFloor).y) + half;   // the floor line on whole pixels
        float r = std::max(k * kWheel[0][1], ct * 1.5f + 0.5f);
        ImVec2 m[2];
        for (int i = 0; i < 2; ++i) m[i] = ImVec2(std::floor(px + kWheel[i][0] * k) + 0.5f, std::round((gy - r) * 2) * 0.5f);
        const float h = m[0].y - yf, reach = std::sqrt(std::max(0.f, r * r - h * h));
        dl->PathLineTo(ImVec2(m[0].x - reach, yf));
        dl->PathLineTo(ImVec2(Q(0.02f, 0).x, yf));
        const int n = IM_ARRAYSIZE(kCar), steps = k > 60 ? 6 : k > 24 ? 3 : 1;
        for (int i = 0; i + 1 < n; ++i) {   // smooth curve through the points
            ImVec2 p0 = kCar[i ? i - 1 : 0], p1 = kCar[i], p2 = kCar[i + 1], p3 = kCar[i + 2 < n ? i + 2 : n - 1];
            for (int j = 0; j < steps; ++j) {
                float u = (float)j / steps, u2 = u * u, u3 = u2 * u;
                auto f = [&](float a, float b, float d, float e) { return 0.5f * (2 * b + (d - a) * u + (2 * a - 5 * b + 4 * d - e) * u2 + (3 * b - a - 3 * d + e) * u3); };
                dl->PathLineTo(Q(f(p0.x, p1.x, p2.x, p3.x), f(p0.y, p1.y, p2.y, p3.y)));
            }
        }
        dl->PathLineTo(Q(kCar[n - 1].x, kCar[n - 1].y));
        dl->PathLineTo(Q(kTail[0].x, kTail[0].y));
        dl->PathLineTo(ImVec2(Q(kTail[1].x, 0).x, yf));
        dl->PathLineTo(ImVec2(m[1].x + reach, yf));
        dl->PathStroke(col, 0, ct);
        ImVec2 sill[2] = {ImVec2(m[0].x + reach, yf), ImVec2(m[1].x - reach, yf)};
        dl->AddPolyline(sill, 2, col, 0, ct);
        for (auto& q : m) dl->AddCircle(q, r, col, 40, ct);
    };
    // n x n cells, all the same whole number of pixels
    auto grid = [&](int n, float w, ImU32 in, ImU32 edge) {
        const float cell = std::max(2.f, std::round(w * s / n)), x0 = snap(o.x + (s - cell * n) * 0.5f), y0 = snap(o.y + (s - cell * n) * 0.5f), e = cell * n;
        for (int i = 1; i < n; ++i) {
            ImVec2 v[2] = {{x0 + i * cell, y0}, {x0 + i * cell, y0 + e}}, u[2] = {{x0, y0 + i * cell}, {x0 + e, y0 + i * cell}};
            dl->AddPolyline(v, 2, in, 0, t); dl->AddPolyline(u, 2, in, 0, t);
        }
        ImVec2 q[4] = {{x0, y0}, {x0 + e, y0}, {x0 + e, y0 + e}, {x0, y0 + e}};
        dl->AddPolyline(q, 4, edge, ImDrawFlags_Closed, t);
    };
    const bool tiny = s < 22, small = s < 40;
    auto eye = [&](ImU32 col) {   // two arcs in one closed path: pointed, joined corners
        const float r = 0.52f, a = 0.876f;   // half width 0.4
        dl->PathArcTo(P(0.5f, 0.5f + r * std::cos(a)), r * s, -1.5708f - a, -1.5708f + a, 24);
        dl->PathArcTo(P(0.5f, 0.5f - r * std::cos(a)), r * s, 1.5708f - a + 0.02f, 1.5708f + a - 0.02f, 24);
        dl->PathStroke(col, ImDrawFlags_Closed, t);
    };
    switch (id) {
        case Icon::Import: open({{0.3f, 0.42f}, {0.12f, 0.42f}, {0.12f, 0.9f}, {0.88f, 0.9f}, {0.88f, 0.42f}, {0.7f, 0.42f}}, c2); arrow(0.5f, 0.06f, 0.5f, 0.7f, c); break;
        case Icon::Export: open({{0.3f, 0.42f}, {0.12f, 0.42f}, {0.12f, 0.9f}, {0.88f, 0.9f}, {0.88f, 0.42f}, {0.7f, 0.42f}}, c2); arrow(0.5f, 0.7f, 0.5f, 0.04f, c); break;
        case Icon::OpenCase: case Icon::Folder:
            open({{0.08f, 0.84f}, {0.08f, 0.2f}, {0.36f, 0.2f}, {0.46f, 0.32f}, {0.82f, 0.32f}, {0.82f, 0.47f}}, c2);
            shape({{0.08f, 0.84f}, {0.25f, 0.47f}, {0.98f, 0.47f}, {0.81f, 0.84f}}, c); break;
        case Icon::Sample: case Icon::Bench: car(0.0f, 0.76f, 1.0f, c); L(0.0f, 0.88f, 1.0f, 0.88f, c2); break;
        case Icon::Save:   // label at the back, its ends behind the border
            open({{0.28f, 0.88f}, {0.28f, 0.56f}, {0.72f, 0.56f}, {0.72f, 0.88f}}, c); RF(0.3f, 0.12f, 0.62f, 0.36f, c2);
            shape({{0.12f, 0.12f}, {0.72f, 0.12f}, {0.88f, 0.28f}, {0.88f, 0.88f}, {0.12f, 0.88f}}, c2); break;
        case Icon::Undo: arcArrow(0.52f, 0.56f, 0.34f, 7.1f, 3.35f, c2); break;
        case Icon::Redo: arcArrow(0.48f, 0.56f, 0.34f, 2.32f, 6.07f, c2); break;
        case Icon::Move: arrow(0.5f, 0.5f, 0.5f, 0.02f, c); arrow(0.5f, 0.5f, 0.5f, 0.98f, c); arrow(0.5f, 0.5f, 0.02f, 0.5f, c); arrow(0.5f, 0.5f, 0.98f, 0.5f, c); break;
        case Icon::Rotate: arcArrow(0.5f, 0.5f, 0.36f, 0.9f, 6.2f, c); CF(0.5f, 0.5f, 0.08f, c2); break;
        case Icon::Ground: {
            car(0.0f, 0.62f, 1.0f, c2);
            const int n = small ? 4 : 5;
            for (int i = 0; i < n; ++i) { float x = 0.16f + i * 0.8f / (n - 1); L(x, 0.7f, x - 0.14f, 0.9f, c); }
            L(0.0f, 0.7f, 1.0f, 0.7f, c); break;
        }
        case Icon::Center: R(0.1f, 0.18f, 0.9f, 0.82f, c2); L(0.5f, 0.3f, 0.5f, 0.7f, c); L(0.3f, 0.5f, 0.7f, 0.5f, c); break;
        case Icon::Tunnel: case Icon::Wind:
            box3(0.16f, 0.12f, 0.58f, 0.52f, 0.22f, c2);
            if (tiny) { hl = 0.26f; hw = 0.17f; arrow(0.0f, 0.6f, 0.62f, 0.6f, c); break; }   // one clear arrow
            hl = 0.2f; hw = 0.09f;   // two arrows share the front face
            arrow(0.0f, 0.48f, 0.6f, 0.48f, c); arrow(0.0f, 0.72f, 0.6f, 0.72f, c); break;
        case Icon::Boundary: RF(0.08f, 0.36f, 0.2f, 0.9f, IM_COL32(80, 150, 255, 220)); RF(0.56f, 0.36f, 0.68f, 0.9f, c); box3(0.08f, 0.12f, 0.6f, 0.54f, 0.24f, c2); break;
        case Icon::Area: RF(0.2f, 0.12f, 0.8f, 0.72f, IM_COL32(255, 122, 24, 90)); R(0.2f, 0.12f, 0.8f, 0.72f, c); L(0.08f, 0.9f, 0.92f, 0.9f, c2); L(0.08f, 0.82f, 0.08f, 0.98f, c2); L(0.92f, 0.82f, 0.92f, 0.98f, c2); break;
        case Icon::Mesh: grid(4, 0.8f, c, c2); break;
        case Icon::Box: box3(0.1f, 0.12f, 0.55f, 0.52f, 0.25f, c); break;
        case Icon::FitBox: car(0.07f, 0.79f, 0.7f, c2); box3(0.02f, 0.12f, 0.8f, 0.6f, 0.16f, c); break;
        case Icon::Quick: C(0.5f, 0.56f, 0.36f, c2); L(0.5f, 0.08f, 0.5f, 0.2f, c2); L(0.38f, 0.08f, 0.62f, 0.08f, c2); L(0.5f, 0.56f, 0.68f, 0.38f, c); CF(0.5f, 0.56f, 0.06f, c); break;
        case Icon::Paper: R(0.2f, 0.08f, 0.8f, 0.92f, c2); for (int i = 0; i < 4; ++i) L(0.32f, 0.26f + i * 0.16f, 0.68f, 0.26f + i * 0.16f, i == 0 ? c : c2); break;
        case Icon::Run: T(0.22f, 0.1f, 0.22f, 0.9f, 0.9f, 0.5f, c); break;
        case Icon::Stop: RF(0.2f, 0.2f, 0.8f, 0.8f, c); break;
        case Icon::WriteNow: R(0.15f, 0.15f, 0.85f, 0.85f, c2); RF(0.34f, 0.34f, 0.66f, 0.66f, c); break;
        case Icon::Resume: { ImVec2 b[2] = {ImVec2(std::round(o.x + 0.195f * s), P(0, 0.14f).y), ImVec2(std::round(o.x + 0.195f * s), P(0, 0.86f).y)}; dl->AddPolyline(b, 2, c2, 0, t * 2); } T(0.4f, 0.14f, 0.4f, 0.86f, 0.96f, 0.5f, c); break;
        case Icon::Pressure: {
            car(0.0f, 0.62f, 1.0f, c2);
            RF(0.0f, 0.74f, 0.33f, 0.86f, IM_COL32(59, 76, 192, 255)); RF(0.33f, 0.74f, 0.67f, 0.86f, IM_COL32(220, 220, 220, 255)); RF(0.67f, 0.74f, 1.0f, 0.86f, IM_COL32(180, 4, 38, 255)); break;
        }
        case Icon::Velocity: for (int i = 0; i < 3; ++i) { float y = 0.2f + i * 0.3f; arrow(0.06f, y, 0.96f, y, i == 1 ? c : c2); } break;
        case Icon::Qcrit: C(0.34f, 0.5f, 0.25f, c); C(0.34f, 0.5f, 0.1f, c2); C(0.77f, 0.5f, 0.17f, c2); break;
        case Icon::Chart: open({{0.1f, 0.08f}, {0.1f, 0.9f}, {0.94f, 0.9f}}, c2); open({{0.22f, 0.72f}, {0.42f, 0.4f}, {0.58f, 0.58f}, {0.88f, 0.16f}}, c); break;
        case Icon::Camera: shape({{0.06f, 0.3f}, {0.3f, 0.3f}, {0.38f, 0.16f}, {0.62f, 0.16f}, {0.7f, 0.3f}, {0.94f, 0.3f}, {0.94f, 0.86f}, {0.06f, 0.86f}}, c2); C(0.5f, 0.57f, 0.17f, c); break;
        case Icon::ParaView: C(0.5f, 0.5f, 0.42f, c2); open({{0.24f, 0.64f}, {0.4f, 0.38f}, {0.56f, 0.6f}, {0.76f, 0.32f}}, c); break;
        case Icon::Settings:
            for (int i = 0; i < 8; ++i) {
                float a = i * 0.785398f, ca = std::cos(a), sa = std::sin(a);
                ImVec2 q[2] = {P(0.5f + ca * 0.28f, 0.5f + sa * 0.28f), P(0.5f + ca * 0.46f, 0.5f + sa * 0.46f)};
                dl->AddPolyline(q, 2, c2, 0, t * 1.8f);
            }
            dl->AddCircle(P(0.5f, 0.5f), 0.29f * s, c2, 48, t); dl->AddCircleFilled(P(0.5f, 0.5f), 0.1f * s, c, 32); break;
        case Icon::Home: shape({{0.2f, 0.46f}, {0.2f, 0.9f}, {0.8f, 0.9f}, {0.8f, 0.46f}}, c2); open({{0.04f, 0.56f}, {0.5f, 0.12f}, {0.96f, 0.56f}}, c2); break;
        case Icon::FitView:
            open({{0.08f, 0.32f}, {0.08f, 0.08f}, {0.32f, 0.08f}}, c2); open({{0.68f, 0.08f}, {0.92f, 0.08f}, {0.92f, 0.32f}}, c2);
            open({{0.92f, 0.68f}, {0.92f, 0.92f}, {0.68f, 0.92f}}, c2); open({{0.32f, 0.92f}, {0.08f, 0.92f}, {0.08f, 0.68f}}, c2); R(0.33f, 0.33f, 0.67f, 0.67f, c); break;
        case Icon::Perspective: shape({{0.3f, 0.18f}, {0.7f, 0.18f}, {0.94f, 0.84f}, {0.06f, 0.84f}}, c2); break;
        case Icon::Grid: grid(3, 0.76f, c2, c2); break;
        case Icon::Axes: {   // green at the back, then blue, then red: red closes the corner
            const ImVec2 q = S(0.18f, 0.82f), up = S(0.18f, 0.04f), rt = S(0.96f, 0.82f);
            arrow(0.18f, 0.82f, 0.66f, 0.38f, IM_COL32(90, 200, 90, 255));
            ImVec2 bl[2] = {q, ImVec2(up.x, up.y + hl * 0.9f * s)}, rd[2] = {ImVec2(q.x - t * 0.5f, q.y), ImVec2(rt.x - hl * 0.9f * s, rt.y)};
            dl->AddPolyline(bl, 2, IM_COL32(70, 140, 255, 255), 0, t); headAt(up, 0, -1, IM_COL32(70, 140, 255, 255));
            dl->AddPolyline(rd, 2, IM_COL32(230, 70, 70, 255), 0, t); headAt(rt, 1, 0, IM_COL32(230, 70, 70, 255)); break;
        }
        case Icon::Eye: eye(c); CF(0.5f, 0.5f, 0.12f, c); break;
        case Icon::EyeOff: eye(c); L(0.14f, 0.86f, 0.86f, 0.14f, c); break;
        case Icon::Cube: box3(0.1f, 0.12f, 0.55f, 0.52f, 0.25f, c); break;
        case Icon::Plus: L(0.5f, 0.12f, 0.5f, 0.88f, c); L(0.12f, 0.5f, 0.88f, 0.5f, c); break;
        case Icon::Close: L(0.2f, 0.2f, 0.8f, 0.8f, c); L(0.8f, 0.2f, 0.2f, 0.8f, c); break;
        case Icon::Check: open({{0.12f, 0.54f}, {0.4f, 0.82f}, {0.9f, 0.2f}}, c); break;
        case Icon::Warn: {   // everything measured from one centre line, so the mark stands in the middle at every size
            const float cx = snap(o.x + 0.5f * s), w = std::round(0.44f * s), y0 = snap(o.y + 0.1f * s), y1 = snap(o.y + 0.88f * s);
            ImVec2 tr[3] = {{cx, y0}, {cx + w, y1}, {cx - w, y1}};
            dl->AddPolyline(tr, 3, c, ImDrawFlags_Closed, t);
            const float m = std::max(1.f, std::round(t)), x = cx - m * 0.5f, yb = std::round(y1 - t * 0.5f - 0.1f * s);   // foot of the dot
            const float yd = yb - m, yt = std::round(o.y + 0.42f * s);
            dl->AddRectFilled(ImVec2(x, yd), ImVec2(x + m, yb), c);
            dl->AddRectFilled(ImVec2(x, yt), ImVec2(x + m, yd - std::max(1.f, std::round(0.05f * s))), c); break;
        }
        case Icon::Logo:   // the 4D CASE cube mark
            shape({{0.5f, 0.05f}, {0.9f, 0.27f}, {0.9f, 0.73f}, {0.5f, 0.95f}, {0.1f, 0.73f}, {0.1f, 0.27f}}, c);
            open({{0.1f, 0.27f}, {0.5f, 0.49f}, {0.9f, 0.27f}}, c); L(0.5f, 0.49f, 0.5f, 0.95f, c); break;
        case Icon::Plane: RF(0.1f, 0.3f, 0.9f, 0.7f, IM_COL32(80, 150, 255, 120)); R(0.1f, 0.3f, 0.9f, 0.7f, c); break;
    }
}

bool iconButton(const char* id, Icon icon, float size, bool active, const char* tip, bool enabled) {
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float pad = size * 0.18f;
    ImVec2 sz(size + 2 * pad, size + 2 * pad);
    ImGui::BeginDisabled(!enabled);
    bool clicked = ImGui::InvisibleButton(id, sz);
    ImGui::EndDisabled();
    bool hov = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (active) dl->AddRectFilled(pos, ImVec2(pos.x + sz.x, pos.y + sz.y), theme::kActiveBg);
    else if (hov && enabled) dl->AddRectFilled(pos, ImVec2(pos.x + sz.x, pos.y + sz.y), IM_COL32(255, 255, 255, 22));
    ImU32 c = enabled ? theme::kIcon : IM_COL32(110, 100, 95, 255), c2 = enabled ? theme::kIconLight : IM_COL32(100, 100, 104, 255);
    drawIcon(dl, icon, ImVec2(pos.x + pad, pos.y + pad), size, c, c2);
    if (hov && tip) ImGui::SetTooltip("%s", tip);
    return clicked && enabled;
}
