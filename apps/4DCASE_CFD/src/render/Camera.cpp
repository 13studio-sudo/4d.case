#include "Camera.h"

static const float D2R = 0.01745329252f;

V3 Camera::forward() const {
    float cy = std::cos(yaw * D2R), sy = std::sin(yaw * D2R), cp = std::cos(pitch * D2R), sp = std::sin(pitch * D2R);
    // yaw 0: looking along +Y; positive pitch: looking down
    return normalize(V3(sy * cp, cy * cp, -sp));
}
V3 Camera::up() const {
    V3 f = forward();
    V3 r = normalize(cross(f, V3(0, 0, 1)));
    if (length(cross(f, V3(0, 0, 1))) < 1e-4f) r = V3(std::cos(yaw * D2R), -std::sin(yaw * D2R), 0);
    return normalize(cross(r, f));
}
M4 Camera::proj(float aspect) const {
    float n = std::max(0.001f, distance * 0.002f), f = distance * 50 + 200;
    if (ortho) {
        float h = orthoHalfHeight();
        // keep the depth range tight: precision matters for the thin and duplicated surfaces of CAD models
        float fo = distance + 60.f;
        return M4::ortho(-h * aspect, h * aspect, -h, h, -fo, fo);
    }
    return M4::perspective(fovy, aspect, n, f);
}
void Camera::orbit(float dx, float dy) {
    yaw += dx;
    pitch = std::max(-89.9f, std::min(89.9f, pitch + dy));
    while (yaw > 180) yaw -= 360;
    while (yaw < -180) yaw += 360;
}
void Camera::pan(float dx, float dy, float vh) {
    float worldPerPix = 2 * orthoHalfHeight() / std::max(1.f, vh);
    target = target - right() * (dx * worldPerPix) + up() * (dy * worldPerPix);
}
void Camera::zoomAt(float factor, float nx, float ny, float aspect) {
    // move target toward the cursor point on the target plane
    float h = orthoHalfHeight();
    V3 p = target + right() * (nx * h * aspect) + up() * (ny * h);
    float nd = std::max(0.01f, std::min(5000.f, distance * factor));
    float k = 1 - nd / distance;
    target = target + (p - target) * k;
    distance = nd;
}
void Camera::fit(const Box3& b, float aspect) {
    if (!b.valid()) return;
    target = b.center();
    float r = 0.5f * length(b.size());
    float h = std::tan(fovy * 0.5f * D2R);
    float need = r / h;
    if (aspect < 1) need /= aspect;
    distance = std::max(0.05f, need * 1.05f);
}
void Camera::ray(float nx, float ny, float aspect, V3& o, V3& d) const {
    float h = orthoHalfHeight();
    if (ortho) {
        o = target + right() * (nx * h * aspect) + up() * (ny * h) - forward() * (distance * 20);
        d = forward();
    } else {
        o = eye();
        d = normalize(forward() * distance + right() * (nx * h * aspect) + up() * (ny * h));
    }
}
