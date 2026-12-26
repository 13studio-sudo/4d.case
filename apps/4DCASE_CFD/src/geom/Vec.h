// 4D CASE CFD - small vector / matrix math (column-major 4x4, OpenGL convention)
#pragma once
#include <cmath>
#include <algorithm>

struct V3 {
    float x = 0, y = 0, z = 0;
    V3() = default;
    V3(float a, float b, float c) : x(a), y(b), z(c) {}
    float& operator[](int i) { return (&x)[i]; }
    float operator[](int i) const { return (&x)[i]; }
    V3 operator+(const V3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    V3 operator*(float s) const { return {x * s, y * s, z * s}; }
    V3 operator/(float s) const { return {x / s, y / s, z / s}; }
    V3 operator-() const { return {-x, -y, -z}; }
    V3& operator+=(const V3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    V3& operator-=(const V3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    V3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
};
inline float dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(const V3& a, const V3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(const V3& a) { return std::sqrt(dot(a, a)); }
inline V3 normalize(const V3& a) { float l = length(a); return l > 1e-20f ? a / l : V3(0, 0, 1); }
inline V3 vmin(const V3& a, const V3& b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
inline V3 vmax(const V3& a, const V3& b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }

struct Box3 {
    V3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
    bool valid() const { return lo.x <= hi.x; }
    void add(const V3& p) { lo = vmin(lo, p); hi = vmax(hi, p); }
    void add(const Box3& b) { if (b.valid()) { add(b.lo); add(b.hi); } }
    V3 center() const { return (lo + hi) * 0.5f; }
    V3 size() const { return hi - lo; }
};

struct M4 {
    float m[16];  // column-major
    M4() { for (int i = 0; i < 16; ++i) m[i] = (i % 5 == 0) ? 1.f : 0.f; }
    float& operator()(int r, int c) { return m[c * 4 + r]; }
    float operator()(int r, int c) const { return m[c * 4 + r]; }
    M4 operator*(const M4& o) const {
        M4 R;
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c) {
                float s = 0;
                for (int k = 0; k < 4; ++k) s += (*this)(r, k) * o(k, c);
                R(r, c) = s;
            }
        return R;
    }
    V3 point(const V3& p) const {
        float w = (*this)(3, 0) * p.x + (*this)(3, 1) * p.y + (*this)(3, 2) * p.z + (*this)(3, 3);
        V3 r{(*this)(0, 0) * p.x + (*this)(0, 1) * p.y + (*this)(0, 2) * p.z + (*this)(0, 3),
             (*this)(1, 0) * p.x + (*this)(1, 1) * p.y + (*this)(1, 2) * p.z + (*this)(1, 3),
             (*this)(2, 0) * p.x + (*this)(2, 1) * p.y + (*this)(2, 2) * p.z + (*this)(2, 3)};
        return (std::fabs(w) > 1e-20f && w != 1.f) ? r / w : r;
    }
    V3 dir(const V3& p) const {
        return {(*this)(0, 0) * p.x + (*this)(0, 1) * p.y + (*this)(0, 2) * p.z,
                (*this)(1, 0) * p.x + (*this)(1, 1) * p.y + (*this)(1, 2) * p.z,
                (*this)(2, 0) * p.x + (*this)(2, 1) * p.y + (*this)(2, 2) * p.z};
    }
    static M4 translate(const V3& t) { M4 R; R(0, 3) = t.x; R(1, 3) = t.y; R(2, 3) = t.z; return R; }
    static M4 scale(const V3& s) { M4 R; R(0, 0) = s.x; R(1, 1) = s.y; R(2, 2) = s.z; return R; }
    static M4 rotX(float deg) { float a = deg * 0.01745329252f, c = std::cos(a), s = std::sin(a); M4 R; R(1, 1) = c; R(1, 2) = -s; R(2, 1) = s; R(2, 2) = c; return R; }
    static M4 rotY(float deg) { float a = deg * 0.01745329252f, c = std::cos(a), s = std::sin(a); M4 R; R(0, 0) = c; R(0, 2) = s; R(2, 0) = -s; R(2, 2) = c; return R; }
    static M4 rotZ(float deg) { float a = deg * 0.01745329252f, c = std::cos(a), s = std::sin(a); M4 R; R(0, 0) = c; R(0, 1) = -s; R(1, 0) = s; R(1, 1) = c; return R; }
    static M4 perspective(float fovyDeg, float aspect, float n, float f) {
        M4 R; float t = 1.f / std::tan(fovyDeg * 0.5f * 0.01745329252f);
        for (float& v : R.m) v = 0;
        R(0, 0) = t / aspect; R(1, 1) = t; R(2, 2) = (f + n) / (n - f); R(2, 3) = 2 * f * n / (n - f); R(3, 2) = -1;
        return R;
    }
    static M4 ortho(float l, float r, float b, float t, float n, float f) {
        M4 R;
        R(0, 0) = 2 / (r - l); R(1, 1) = 2 / (t - b); R(2, 2) = -2 / (f - n);
        R(0, 3) = -(r + l) / (r - l); R(1, 3) = -(t + b) / (t - b); R(2, 3) = -(f + n) / (f - n);
        return R;
    }
    static M4 lookAt(const V3& eye, const V3& at, const V3& up) {
        V3 f = normalize(at - eye), s = normalize(cross(f, up)), u = cross(s, f);
        M4 R;
        R(0, 0) = s.x; R(0, 1) = s.y; R(0, 2) = s.z; R(0, 3) = -dot(s, eye);
        R(1, 0) = u.x; R(1, 1) = u.y; R(1, 2) = u.z; R(1, 3) = -dot(u, eye);
        R(2, 0) = -f.x; R(2, 1) = -f.y; R(2, 2) = -f.z; R(2, 3) = dot(f, eye);
        return R;
    }
    M4 inverse() const;
};

inline M4 M4::inverse() const {
    const float* a = m; float inv[16];
    inv[0] = a[5] * a[10] * a[15] - a[5] * a[11] * a[14] - a[9] * a[6] * a[15] + a[9] * a[7] * a[14] + a[13] * a[6] * a[11] - a[13] * a[7] * a[10];
    inv[4] = -a[4] * a[10] * a[15] + a[4] * a[11] * a[14] + a[8] * a[6] * a[15] - a[8] * a[7] * a[14] - a[12] * a[6] * a[11] + a[12] * a[7] * a[10];
    inv[8] = a[4] * a[9] * a[15] - a[4] * a[11] * a[13] - a[8] * a[5] * a[15] + a[8] * a[7] * a[13] + a[12] * a[5] * a[11] - a[12] * a[7] * a[9];
    inv[12] = -a[4] * a[9] * a[14] + a[4] * a[10] * a[13] + a[8] * a[5] * a[14] - a[8] * a[6] * a[13] - a[12] * a[5] * a[10] + a[12] * a[6] * a[9];
    inv[1] = -a[1] * a[10] * a[15] + a[1] * a[11] * a[14] + a[9] * a[2] * a[15] - a[9] * a[3] * a[14] - a[13] * a[2] * a[11] + a[13] * a[3] * a[10];
    inv[5] = a[0] * a[10] * a[15] - a[0] * a[11] * a[14] - a[8] * a[2] * a[15] + a[8] * a[3] * a[14] + a[12] * a[2] * a[11] - a[12] * a[3] * a[10];
    inv[9] = -a[0] * a[9] * a[15] + a[0] * a[11] * a[13] + a[8] * a[1] * a[15] - a[8] * a[3] * a[13] - a[12] * a[1] * a[11] + a[12] * a[3] * a[9];
    inv[13] = a[0] * a[9] * a[14] - a[0] * a[10] * a[13] - a[8] * a[1] * a[14] + a[8] * a[2] * a[13] + a[12] * a[1] * a[10] - a[12] * a[2] * a[9];
    inv[2] = a[1] * a[6] * a[15] - a[1] * a[7] * a[14] - a[5] * a[2] * a[15] + a[5] * a[3] * a[14] + a[13] * a[2] * a[7] - a[13] * a[3] * a[6];
    inv[6] = -a[0] * a[6] * a[15] + a[0] * a[7] * a[14] + a[4] * a[2] * a[15] - a[4] * a[3] * a[14] - a[12] * a[2] * a[7] + a[12] * a[3] * a[6];
    inv[10] = a[0] * a[5] * a[15] - a[0] * a[7] * a[13] - a[4] * a[1] * a[15] + a[4] * a[3] * a[13] + a[12] * a[1] * a[7] - a[12] * a[3] * a[5];
    inv[14] = -a[0] * a[5] * a[14] + a[0] * a[6] * a[13] + a[4] * a[1] * a[14] - a[4] * a[2] * a[13] - a[12] * a[1] * a[6] + a[12] * a[2] * a[5];
    inv[3] = -a[1] * a[6] * a[11] + a[1] * a[7] * a[10] + a[5] * a[2] * a[11] - a[5] * a[3] * a[10] - a[9] * a[2] * a[7] + a[9] * a[3] * a[6];
    inv[7] = a[0] * a[6] * a[11] - a[0] * a[7] * a[10] - a[4] * a[2] * a[11] + a[4] * a[3] * a[10] + a[8] * a[2] * a[7] - a[8] * a[3] * a[6];
    inv[11] = -a[0] * a[5] * a[11] + a[0] * a[7] * a[9] + a[4] * a[1] * a[11] - a[4] * a[3] * a[9] - a[8] * a[1] * a[7] + a[8] * a[3] * a[5];
    inv[15] = a[0] * a[5] * a[10] - a[0] * a[6] * a[9] - a[4] * a[1] * a[10] + a[4] * a[2] * a[9] + a[8] * a[1] * a[6] - a[8] * a[2] * a[5];
    float det = a[0] * inv[0] + a[1] * inv[4] + a[2] * inv[8] + a[3] * inv[12];
    M4 R;
    if (std::fabs(det) < 1e-30f) return R;
    det = 1.f / det;
    for (int i = 0; i < 16; ++i) R.m[i] = inv[i] * det;
    return R;
}
