// 4D CASE — tiny vector / matrix / quaternion math for the viewport (column-major).
#pragma once
#include <cmath>
#include <algorithm>

namespace c4d {

struct V3 {
    double x = 0, y = 0, z = 0;
    V3() {}
    V3(double a, double b, double c) : x(a), y(b), z(c) {}
    V3 operator+(const V3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    V3 operator*(double s) const { return {x * s, y * s, z * s}; }
    V3 operator/(double s) const { return {x / s, y / s, z / s}; }
    V3 operator-() const { return {-x, -y, -z}; }
    V3& operator+=(const V3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    double dot(const V3& o) const { return x * o.x + y * o.y + z * o.z; }
    V3 cross(const V3& o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
    double len() const { return std::sqrt(x * x + y * y + z * z); }
    V3 norm() const { double l = len(); return l > 1e-300 ? *this / l : V3(0, 0, 1); }
};

struct Quat {
    double w = 1, x = 0, y = 0, z = 0;
    static Quat axisAngle(const V3& a, double ang) { V3 n = a.norm(); double s = std::sin(ang / 2); return {std::cos(ang / 2), n.x * s, n.y * s, n.z * s}; }
    Quat operator*(const Quat& q) const {
        return {w * q.w - x * q.x - y * q.y - z * q.z, w * q.x + x * q.w + y * q.z - z * q.y,
                w * q.y - x * q.z + y * q.w + z * q.x, w * q.z + x * q.y - y * q.x + z * q.w};
    }
    V3 rotate(const V3& v) const {
        V3 u(x, y, z); V3 t = u.cross(v) * 2.0; return v + t * w + u.cross(t);
    }
    Quat normalized() const { double l = std::sqrt(w * w + x * x + y * y + z * z); return {w / l, x / l, y / l, z / l}; }
    Quat conj() const { return {w, -x, -y, -z}; }
    static Quat slerp(Quat a, Quat b, double t) {
        double d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
        if (d < 0) { b = {-b.w, -b.x, -b.y, -b.z}; d = -d; }
        if (d > 0.9995) return Quat{a.w + (b.w - a.w) * t, a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}.normalized();
        double th = std::acos(d), s = std::sin(th), fa = std::sin((1 - t) * th) / s, fb = std::sin(t * th) / s;
        return {a.w * fa + b.w * fb, a.x * fa + b.x * fb, a.y * fa + b.y * fb, a.z * fa + b.z * fb};
    }
    // rotation whose local -Z looks along `fwd` with local +Y as close to `up` as possible
    static Quat lookRotation(const V3& fwd, const V3& up) {
        V3 f = fwd.norm(), r = f.cross(up).norm();
        if (r.len() < 1e-9) r = f.cross(std::fabs(f.z) < 0.9 ? V3(0, 0, 1) : V3(1, 0, 0)).norm();
        V3 u = r.cross(f);
        // matrix columns: r, u, -f
        double m00 = r.x, m01 = u.x, m02 = -f.x, m10 = r.y, m11 = u.y, m12 = -f.y, m20 = r.z, m21 = u.z, m22 = -f.z;
        double tr = m00 + m11 + m22; Quat q;
        if (tr > 0) { double s = std::sqrt(tr + 1) * 2; q = {s / 4, (m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s}; }
        else if (m00 > m11 && m00 > m22) { double s = std::sqrt(1 + m00 - m11 - m22) * 2; q = {(m21 - m12) / s, s / 4, (m01 + m10) / s, (m02 + m20) / s}; }
        else if (m11 > m22) { double s = std::sqrt(1 + m11 - m00 - m22) * 2; q = {(m02 - m20) / s, (m01 + m10) / s, s / 4, (m12 + m21) / s}; }
        else { double s = std::sqrt(1 + m22 - m00 - m11) * 2; q = {(m10 - m01) / s, (m02 + m20) / s, (m12 + m21) / s, s / 4}; }
        return q.normalized();
    }
};

struct M4 {
    double m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    double& operator()(int r, int c) { return m[c * 4 + r]; }
    double operator()(int r, int c) const { return m[c * 4 + r]; }
    M4 operator*(const M4& o) const {
        M4 R; for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) { double s = 0; for (int k = 0; k < 4; k++) s += (*this)(r, k) * o(k, c); R(r, c) = s; } return R;
    }
    V3 point(const V3& p) const {
        double X = (*this)(0, 0) * p.x + (*this)(0, 1) * p.y + (*this)(0, 2) * p.z + (*this)(0, 3);
        double Y = (*this)(1, 0) * p.x + (*this)(1, 1) * p.y + (*this)(1, 2) * p.z + (*this)(1, 3);
        double Z = (*this)(2, 0) * p.x + (*this)(2, 1) * p.y + (*this)(2, 2) * p.z + (*this)(2, 3);
        double W = (*this)(3, 0) * p.x + (*this)(3, 1) * p.y + (*this)(3, 2) * p.z + (*this)(3, 3);
        return W != 0 ? V3(X / W, Y / W, Z / W) : V3(X, Y, Z);
    }
    void toFloat(float* f) const { for (int i = 0; i < 16; i++) f[i] = (float)m[i]; }
    static M4 perspective(double fovy, double aspect, double n, double f) {
        M4 R; double t = 1.0 / std::tan(fovy / 2);
        for (double& v : R.m) v = 0;
        R(0, 0) = t / aspect; R(1, 1) = t; R(2, 2) = (f + n) / (n - f); R(2, 3) = 2 * f * n / (n - f); R(3, 2) = -1;
        return R;
    }
    static M4 ortho(double l, double r, double b, double t, double n, double f) {
        M4 R; R(0, 0) = 2 / (r - l); R(1, 1) = 2 / (t - b); R(2, 2) = -2 / (f - n);
        R(0, 3) = -(r + l) / (r - l); R(1, 3) = -(t + b) / (t - b); R(2, 3) = -(f + n) / (f - n); return R;
    }
    M4 inverse() const;
};

inline M4 M4::inverse() const {
    double inv[16]; const double* a = m;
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
    double det = a[0] * inv[0] + a[1] * inv[4] + a[2] * inv[8] + a[3] * inv[12];
    M4 R; if (std::fabs(det) < 1e-300) return R;
    for (int i = 0; i < 16; i++) R.m[i] = inv[i] / det;
    return R;
}

} // namespace c4d
