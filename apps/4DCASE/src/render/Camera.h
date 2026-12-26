// 4D CASE — viewport camera: orbit / pan / zoom-to-cursor, named
// views with smooth transitions, perspective or orthographic.
#pragma once
#include "render/Math.h"

namespace c4d {

struct Camera {
    V3 target{0, 0, 0};
    double dist = 300;
    Quat rot;                    // camera orientation (local -Z = view direction)
    bool persp = false;
    double fovy = 0.6;           // radians
    double aspect = 1.0;
    int vpW = 1, vpH = 1;

    // animation
    bool animating = false;
    Quat aFrom, aTo; V3 tFrom, tTo; double dFrom = 0, dTo = 0, aT = 0;

    V3 forward() const { return rot.rotate(V3(0, 0, -1)); }
    V3 up() const { return rot.rotate(V3(0, 1, 0)); }
    V3 right() const { return rot.rotate(V3(1, 0, 0)); }
    V3 eye() const { return target - forward() * dist; }
    M4 view() const;
    M4 proj() const;
    M4 viewProj() const { return proj() * view(); }
    double pixelSize(const V3& at) const;           // world units per pixel at a point

    void orbit(double dxPx, double dyPx, const V3& worldUp, bool constrained, const V3* pivot = nullptr);
    void pan(double dxPx, double dyPx);
    void zoom(double steps, double px, double py);  // towards cursor
    void fit(const V3& bmin, const V3& bmax, bool animate = true, double shiftPx = 0, double freeW = 0);   // shiftPx: show the box that many pixels left of centre; freeW: visible width (px) when a panel covers part
    void setView(const V3& fwd, const V3& upv, bool animate = true);
    void home(const V3& worldUp, bool animate = true);
    void update(double dt);
    // screen <-> world
    void ray(double px, double py, V3& o, V3& d) const;
    bool project(const V3& p, double& sx, double& sy) const;
};

} // namespace c4d
