#pragma once
// 3D math for the Open Voyage biome (biome 9). The rest of the engine is a 2D
// painter's renderer; Voyage is the first true perspective path, so it needs
// quaternions, 4x4 matrices and critically damped springs.
//
// Conventions (match glTF exports in research/creatures/*/export/rest.glb):
//   world: right-handed, +Y up, metres. Seabed baseline near y = 0.
//   creature local: +X forward (nose), +Y dorsal, +Z animal's right.
//   matrices: column-major float[16] (GLSL layout), M * v.
//   clip: Vulkan (y down, depth 0..1). perspective() bakes the Y flip in.
#include "math.hpp"
#include <array>

namespace tank::voyage {

inline V3 operator-(V3 a) {
    return {-a.x, -a.y, -a.z};
}
inline V3 cross(V3 a, V3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline V3 lerp(V3 a, V3 b, float t) {
    return a + (b - a) * t;
}
inline float smooth01(float t) {
    t = clamp(t);
    return t * t * (3 - 2 * t);
}
// Frame-rate independent exponential approach factor.
inline float approach(float rate, float dt) {
    return 1.f - std::exp(-rate * dt);
}
inline float wrapAngle(float a) {
    a = std::fmod(a + pi, 2 * pi);
    return (a < 0 ? a + 2 * pi : a) - pi;
}

struct Quat {
    float w = 1, x = 0, y = 0, z = 0;
    static Quat axisAngle(V3 axis, float angle) {
        V3 n = norm(axis) * std::sin(angle * .5f);
        return {std::cos(angle * .5f), n.x, n.y, n.z};
    }
    Quat operator*(Quat b) const {
        return {w * b.w - x * b.x - y * b.y - z * b.z, w * b.x + x * b.w + y * b.z - z * b.y,
                w * b.y - x * b.z + y * b.w + z * b.x, w * b.z + x * b.y - y * b.x + z * b.w};
    }
    Quat conj() const { return {w, -x, -y, -z}; }
    V3 rotate(V3 v) const {
        V3 u{x, y, z};
        V3 t = cross(u, v) * 2.f;
        return v + t * w + cross(u, t);
    }
    V3 forward() const { return rotate({1, 0, 0}); }
    V3 up() const { return rotate({0, 1, 0}); }
    V3 right() const { return rotate({0, 0, 1}); }
};
inline float dot(Quat a, Quat b) {
    return a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
}
inline Quat normalize(Quat q) {
    float l = std::sqrt(dot(q, q));
    return l > 1e-8f ? Quat{q.w / l, q.x / l, q.y / l, q.z / l} : Quat{};
}
// Shortest-arc normalised lerp; adequate for per-frame smoothing.
inline Quat nlerp(Quat a, Quat b, float t) {
    if (dot(a, b) < 0)
        b = {-b.w, -b.x, -b.y, -b.z};
    return normalize({mix(a.w, b.w, t), mix(a.x, b.x, t), mix(a.y, b.y, t), mix(a.z, b.z, t)});
}
// Orthonormal basis (forward = +X, up = +Y, right = +Z) to quaternion.
inline Quat fromBasis(V3 f, V3 upHint) {
    f = norm(f);
    V3 r = norm(cross(f, upHint));
    V3 u = cross(r, f);
    // Columns: f, u, r.
    float m00 = f.x, m11 = u.y, m22 = r.z, trace = m00 + m11 + m22;
    Quat q;
    if (trace > 0) {
        float s = std::sqrt(trace + 1) * 2;
        q = {.25f * s, (u.z - r.y) / s, (r.x - f.z) / s, (f.y - u.x) / s};
    } else if (m00 > m11 && m00 > m22) {
        float s = std::sqrt(1 + m00 - m11 - m22) * 2;
        q = {(u.z - r.y) / s, .25f * s, (u.x + f.y) / s, (r.x + f.z) / s};
    } else if (m11 > m22) {
        float s = std::sqrt(1 + m11 - m00 - m22) * 2;
        q = {(r.x - f.z) / s, (u.x + f.y) / s, .25f * s, (r.y + u.z) / s};
    } else {
        float s = std::sqrt(1 + m22 - m00 - m11) * 2;
        q = {(f.y - u.x) / s, (r.x + f.z) / s, (r.y + u.z) / s, .25f * s};
    }
    return normalize(q);
}

struct M4 {
    std::array<float, 16> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    float &at(int row, int col) { return m[size_t(col * 4 + row)]; }
    float at(int row, int col) const { return m[size_t(col * 4 + row)]; }
    M4 operator*(const M4 &b) const {
        M4 r;
        for (int c = 0; c < 4; ++c)
            for (int row = 0; row < 4; ++row) {
                float s = 0;
                for (int k = 0; k < 4; ++k)
                    s += at(row, k) * b.at(k, c);
                r.at(row, c) = s;
            }
        return r;
    }
    V3 point(V3 p) const {
        float w = at(3, 0) * p.x + at(3, 1) * p.y + at(3, 2) * p.z + at(3, 3);
        V3 v{at(0, 0) * p.x + at(0, 1) * p.y + at(0, 2) * p.z + at(0, 3),
             at(1, 0) * p.x + at(1, 1) * p.y + at(1, 2) * p.z + at(1, 3),
             at(2, 0) * p.x + at(2, 1) * p.y + at(2, 2) * p.z + at(2, 3)};
        return v * (1.f / w);
    }
    static M4 trs(V3 t, Quat q, float s) {
        M4 r;
        V3 cols[3] = {q.rotate({s, 0, 0}), q.rotate({0, s, 0}), q.rotate({0, 0, s})};
        for (int c = 0; c < 3; ++c) {
            r.at(0, c) = cols[c].x;
            r.at(1, c) = cols[c].y;
            r.at(2, c) = cols[c].z;
        }
        r.at(0, 3) = t.x, r.at(1, 3) = t.y, r.at(2, 3) = t.z;
        return r;
    }
    // View matrix: camera looks down -Z in view space (OpenGL style).
    static M4 lookAt(V3 eye, V3 target, V3 up) {
        V3 f = norm(target - eye), s = norm(cross(f, up)), u = cross(s, f);
        M4 r;
        r.at(0, 0) = s.x, r.at(0, 1) = s.y, r.at(0, 2) = s.z, r.at(0, 3) = -dot(s, eye);
        r.at(1, 0) = u.x, r.at(1, 1) = u.y, r.at(1, 2) = u.z, r.at(1, 3) = -dot(u, eye);
        r.at(2, 0) = -f.x, r.at(2, 1) = -f.y, r.at(2, 2) = -f.z, r.at(2, 3) = dot(f, eye);
        return r;
    }
    // Vulkan clip space: Y flipped, depth 0 (near) .. 1 (far).
    static M4 perspective(float fovY, float aspect, float nearZ, float farZ) {
        float t = 1.f / std::tan(fovY * .5f);
        M4 r;
        r.m.fill(0);
        r.at(0, 0) = t / aspect;
        r.at(1, 1) = -t;
        r.at(2, 2) = farZ / (nearZ - farZ);
        r.at(2, 3) = nearZ * farZ / (nearZ - farZ);
        r.at(3, 2) = -1;
        return r;
    }
    M4 inverse() const {
        double a[4][8]{};
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c)
                a[r][c] = double(at(r, c));
            a[r][4 + r] = 1.0;
        }
        for (int col = 0; col < 4; ++col) {
            int piv = col;
            double best = std::abs(a[col][col]);
            for (int r = col + 1; r < 4; ++r) {
                double v = std::abs(a[r][col]);
                if (v > best) {
                    best = v;
                    piv = r;
                }
            }
            if (best < 1e-18)
                return M4{};
            if (piv != col)
                for (int k = 0; k < 8; ++k)
                    std::swap(a[col][k], a[piv][k]);
            double invDiag = 1.0 / a[col][col];
            for (int k = col; k < 8; ++k)
                a[col][k] *= invDiag;
            for (int r = 0; r < 4; ++r) {
                if (r == col)
                    continue;
                double f = a[r][col];
                if (f == 0.0)
                    continue;
                for (int k = col; k < 8; ++k)
                    a[r][k] -= f * a[col][k];
            }
        }
        M4 out;
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                out.at(r, c) = float(a[r][4 + c]);
        return out;
    }
};

// Critically damped spring (Kirmse, Game Programming Gems 4 "SmoothDamp").
// `halfLife`-style tuning via omega = 2 / smoothTime. Unconditionally stable.
template <typename T> struct Spring {
    T value{}, velocity{};
    void reset(T v) {
        value = v;
        velocity = T{};
    }
    T step(T target, float smoothTime, float dt) {
        float omega = 2.f / std::max(1e-4f, smoothTime);
        float x = omega * dt;
        float e = 1.f / (1.f + x + .48f * x * x + .235f * x * x * x);
        T change = value - target;
        T temp = (velocity + change * omega) * dt;
        velocity = (velocity - temp * omega) * e;
        value = target + (change + temp) * e;
        return value;
    }
};

// Under-damped spring for deliberate overshoot ("camera on a bungee").
// zeta < 1 overshoots; integrated semi-implicitly with substeps for stability.
template <typename T> struct Bungee {
    T value{}, velocity{};
    void reset(T v) {
        value = v;
        velocity = T{};
    }
    T step(T target, float frequencyHz, float zeta, float dt) {
        float w = 2 * pi * frequencyHz;
        int n = std::max(1, int(std::ceil(dt * w * 4)));
        float h = dt / n;
        for (int i = 0; i < n; ++i) {
            velocity = velocity + ((target - value) * (w * w) - velocity * (2 * zeta * w)) * h;
            value = value + velocity * h;
        }
        return value;
    }
};

// Cheap smooth 1D noise in [-1, 1] from layered incommensurate sines.
// Deterministic, continuous in t, never repeats in practice.
inline float drift(float t, float seed) {
    return .5f * std::sin(t * 1.000f + seed * 1.7f) + .3f * std::sin(t * 2.317f + seed * 4.1f) +
           .2f * std::sin(t * 4.093f + seed * 2.3f);
}
} // namespace tank::voyage
