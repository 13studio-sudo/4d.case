// 4D CASE CFD - orbit camera, Z up (same navigation as 4D CASE)
#pragma once
#include "../geom/Vec.h"

struct Camera {
    V3 target{1, 0, 0.6f};
    float distance = 8;
    float yaw = -50;      // degrees, around Z (0 = looking along +Y)
    float pitch = 22;     // degrees above the horizon
    bool ortho = true;
    float fovy = 35;

    V3 forward() const;   // from eye to target
    V3 eye() const { return target - forward() * distance; }
    V3 up() const;
    V3 right() const { return normalize(cross(forward(), up())); }
    M4 view() const { return M4::lookAt(eye(), target, up()); }
    M4 proj(float aspect) const;
    float orthoHalfHeight() const { return distance * std::tan(fovy * 0.5f * 0.01745329252f); }

    void orbit(float dxDeg, float dyDeg);
    void pan(float dxPix, float dyPix, float viewportH);
    // zoom keeping the world point under the cursor fixed (ndc in -1..1)
    void zoomAt(float factor, float ndcX, float ndcY, float aspect);
    void fit(const Box3& b, float aspect);
    void setView(float yawDeg, float pitchDeg) { yaw = yawDeg; pitch = pitchDeg; }
    // ray through a viewport point (ndc -1..1)
    void ray(float ndcX, float ndcY, float aspect, V3& origin, V3& dir) const;
};
