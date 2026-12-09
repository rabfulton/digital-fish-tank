#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace tank {
constexpr float pi = 3.14159265358979323846f;
struct V2 {
    float x{}, y{};
    V2 operator+(V2 b) const { return {x + b.x, y + b.y}; }
    V2 operator-(V2 b) const { return {x - b.x, y - b.y}; }
    V2 operator*(float b) const { return {x * b, y * b}; }
    V2 operator/(float b) const { return {x / b, y / b}; }
    V2 operator-() const { return {-x, -y}; }
    V2 &operator+=(V2 b) {
        x += b.x;
        y += b.y;
        return *this;
    }
    V2 &operator*=(float b) {
        x *= b;
        y *= b;
        return *this;
    }
};
inline float dot(V2 a, V2 b) {
    return a.x * b.x + a.y * b.y;
}
inline float length(V2 a) {
    return std::sqrt(dot(a, a));
}
inline V2 norm(V2 a) {
    float l = length(a);
    return l > 1e-6f ? a / l : V2{};
}
inline V2 limit(V2 a, float m) {
    float l = length(a);
    return l > m ? a * (m / l) : a;
}
inline V2 rotate(V2 p, float a) {
    return {p.x * std::cos(a) - p.y * std::sin(a), p.x * std::sin(a) + p.y * std::cos(a)};
}
inline V2 mix(V2 a, V2 b, float t) {
    return a * (1 - t) + b * t;
}
inline float clamp(float v, float a = 0, float b = 1) {
    return std::clamp(v, a, b);
}
inline float mix(float a, float b, float t) {
    return a + (b - a) * t;
}
inline uint32_t hash(uint32_t n) {
    n ^= n >> 16;
    n *= 0x7feb352dU;
    n ^= n >> 15;
    n *= 0x846ca68bU;
    n ^= n >> 16;
    return n;
}
inline float random01(uint32_t n) {
    return float(hash(n) & 0xffffff) / float(0x1000000);
}
struct Color {
    float r{}, g{}, b{}, a{1};
    Color alpha(float v) const { return {r, g, b, v}; }
    Color operator*(float v) const { return {r * v, g * v, b * v, a}; }
};
inline Color mix(Color a, Color b, float t) {
    return {mix(a.r, b.r, t), mix(a.g, b.g, t), mix(a.b, b.b, t), mix(a.a, b.a, t)};
}
} // namespace tank
