#include "render/Camera.h"
#include <algorithm>

namespace c4d {

M4 Camera::view() const {
    Quat q = rot.conj();
    M4 R;
    V3 c0 = q.rotate(V3(1, 0, 0)), c1 = q.rotate(V3(0, 1, 0)), c2 = q.rotate(V3(0, 0, 1));
    R(0, 0) = c0.x; R(1, 0) = c0.y; R(2, 0) = c0.z;
    R(0, 1) = c1.x; R(1, 1) = c1.y; R(2, 1) = c1.z;
    R(0, 2) = c2.x; R(1, 2) = c2.y; R(2, 2) = c2.z;
    V3 e = eye(); V3 t = q.rotate(-e);
    R(0, 3) = t.x; R(1, 3) = t.y; R(2, 3) = t.z;
    return R;
}

M4 Camera::proj() const {
    double n = std::max(dist * 0.02, 1e-3), f = dist * 50 + 1e5;   // near at 2 % of the orbit distance: 24-bit depth keeps 3 mm panels apart on a 15 m model
    if (persp) return M4::perspective(fovy, aspect, n, f);
    double h = dist * std::tan(fovy / 2), w = h * aspect;
    return M4::ortho(-w, w, -h, h, -f, f);
}

double Camera::pixelSize(const V3& at) const {
    double d = persp ? std::max(1e-6, (at - eye()).dot(forward())) : dist;
    return 2.0 * d * std::tan(fovy / 2) / std::max(1, vpH);
}

void Camera::orbit(double dx, double dy, const V3& worldUp, bool constrained, const V3* pivot) {
    animating = false;
    double k = 0.008;
    Quat q;
    if (constrained) {
        Quat yaw = Quat::axisAngle(worldUp, -dx * k);
        Quat pitch = Quat::axisAngle(right(), -dy * k);
        q = yaw * pitch;
        // keep away from the poles
        V3 f = (q * rot).rotate(V3(0, 0, -1));
        if (std::fabs(f.dot(worldUp.norm())) > 0.998) q = yaw;
    } else {
        q = Quat::axisAngle(up(), -dx * k) * Quat::axisAngle(right(), -dy * k);
    }
    if (pivot) {
        V3 e = eye();
        V3 off = e - *pivot; off = q.rotate(off);
        V3 to = target - *pivot; to = q.rotate(to);
        target = *pivot + to;
        (void)off;
    }
    rot = (q * rot).normalized();
}

void Camera::pan(double dx, double dy) {
    animating = false;
    double s = pixelSize(target);
    target = target - right() * (dx * s) + up() * (dy * s);
}

void Camera::zoom(double steps, double px, double py) {
    animating = false;
    double f = std::pow(0.88, steps);
    // keep the point under the cursor fixed (on the target-depth plane)
    V3 o, d; ray(px, py, o, d);
    double t = persp ? (target - o).dot(forward()) / std::max(1e-9, d.dot(forward())) : 0;
    V3 hit = persp ? o + d * t : o + forward() * (target - o).dot(forward());
    double nd = std::max(1e-3, std::min(1e7, dist * f));
    double ratio = nd / dist;
    target = hit + (target - hit) * ratio;
    dist = nd;
}

void Camera::fit(const V3& a, const V3& b, bool animate, double shiftPx, double freeW) {
    V3 c = (a + b) * 0.5; double r = std::max(0.05, (b - a).len() * 0.5);
    double nd = r / std::sin(fovy / 2) * 1.05;
    if (freeW > 0 && vpH > 0 && freeW < vpH) nd *= vpH / freeW;   // a panel leaves less width than height: fit that width
    if (shiftPx != 0 && vpH > 0) {   // a panel covers part of the view: centre the box in what stays visible
        Quat q = animating ? aTo : rot;
        double px = 2 * nd * std::tan(fovy / 2) / vpH;
        c += q.rotate(V3(1, 0, 0)) * (shiftPx * px);
    }
    if (animate) { Quat r = animating ? aTo : rot; animating = true; aT = 0; aFrom = rot; aTo = r; tFrom = target; tTo = c; dFrom = dist; dTo = nd; }
    else { target = c; dist = nd; }
}

void Camera::setView(const V3& fwd, const V3& upv, bool animate) {
    Quat q = Quat::lookRotation(fwd, upv);
    if (animate) { V3 tt = animating ? tTo : target; double dd = animating ? dTo : dist; animating = true; aT = 0; aFrom = rot; aTo = q; tFrom = target; tTo = tt; dFrom = dist; dTo = dd; }
    else rot = q;
}

void Camera::home(const V3& up, bool animate) {
    // home: looking down from front-right
    V3 f = up.z > 0.5 ? V3(-1, 1, -0.8) : V3(-1, -0.8, -1);
    setView(f, up, animate);
}

void Camera::update(double dt) {
    if (!animating) return;
    aT = std::min(1.0, aT + dt / 0.35);
    double s = aT * aT * (3 - 2 * aT);
    rot = Quat::slerp(aFrom, aTo, s);
    target = tFrom + (tTo - tFrom) * s;
    dist = dFrom + (dTo - dFrom) * s;
    if (aT >= 1) animating = false;
}

void Camera::ray(double px, double py, V3& o, V3& d) const {
    double nx = 2.0 * px / std::max(1, vpW) - 1.0, ny = 1.0 - 2.0 * py / std::max(1, vpH);
    double th = std::tan(fovy / 2);
    if (persp) {
        o = eye();
        d = (forward() + right() * (nx * th * aspect) + up() * (ny * th)).norm();
    } else {
        double h = dist * th, w = h * aspect;
        o = target + right() * (nx * w) + up() * (ny * h) - forward() * (dist * 20);
        d = forward();
    }
}

bool Camera::project(const V3& p, double& sx, double& sy) const {
    M4 vp = viewProj();
    double X = vp(0, 0) * p.x + vp(0, 1) * p.y + vp(0, 2) * p.z + vp(0, 3);
    double Y = vp(1, 0) * p.x + vp(1, 1) * p.y + vp(1, 2) * p.z + vp(1, 3);
    double W = vp(3, 0) * p.x + vp(3, 1) * p.y + vp(3, 2) * p.z + vp(3, 3);
    if (W <= 1e-9) return false;
    sx = (X / W * 0.5 + 0.5) * vpW; sy = (1 - (Y / W * 0.5 + 0.5)) * vpH;
    return true;
}

} // namespace c4d
