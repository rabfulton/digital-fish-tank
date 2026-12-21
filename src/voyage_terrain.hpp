#pragma once
// Infinite seabed height field for the Open Voyage biome.
// MUST stay numerically in step with shaders/voyage_terrain.glsl: the CPU copy
// keeps the creature and camera above the floor, the GPU copy draws it.
//
// Infinite scroll without float precision loss ("floating origin"):
//   * The field is exactly periodic with period kPeriod metres on X and Z.
//   * The simulation re-bases all positions by multiples of kRebase whenever the
//     creature strays more than kRebase from the local origin, and accumulates the
//     shift in `originCells` (integer). Because kPeriod % kRebase == 0, the shader
//     only needs (originCells * kRebase) mod kPeriod, which is an exact small float.
//   * kPeriod (4 km) is far beyond anything a viewer can recognise as repetition.
#include "math.hpp"
#include <cstdint>

namespace tank::voyage {
constexpr float kPeriod = 4096.f;
constexpr float kRebase = 256.f;
constexpr int kOctaves = 5;
constexpr float kBaseCell = 64.f; // Largest feature size in metres; halves per octave.

inline uint32_t latticeHash(int32_t x, int32_t z, uint32_t octave) {
    uint32_t h = uint32_t(x) * 0x8da6b343u ^ uint32_t(z) * 0xd8163841u ^ (octave + 1u) * 0xcb1ab31fu;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}
inline float latticeValue(int32_t x, int32_t z, uint32_t octave, int32_t period) {
    // Inputs are already in [0, period]; avoid signed % (undefined in GLSL).
    x = x >= period ? x - period : x;
    z = z >= period ? z - period : z;
    return float(latticeHash(x, z, octave) & 0xffffffu) / float(0xffffff) * 2.f - 1.f;
}
// Periodic value noise with quintic fade, range ~[-1, 1].
inline float valueNoise(float x, float z, float cell, uint32_t octave) {
    int32_t period = int32_t(kPeriod / cell);
    float gx = x / cell, gz = z / cell;
    float fx = std::floor(gx), fz = std::floor(gz);
    int32_t ix = int32_t(fx), iz = int32_t(fz);
    float u = gx - fx, v = gz - fz;
    u = u * u * u * (u * (u * 6 - 15) + 10);
    v = v * v * v * (v * (v * 6 - 15) + 10);
    float a = latticeValue(ix, iz, octave, period), b = latticeValue(ix + 1, iz, octave, period);
    float c = latticeValue(ix, iz + 1, octave, period), d = latticeValue(ix + 1, iz + 1, octave, period);
    return mix(mix(a, b, u), mix(c, d, u), v);
}

struct SeabedSample {
    float height;   // metres, world Y of the seabed
    float reefMask; // 0 = sand channel, 1 = coral bommie / rock
};
// `x`, `z` are LOCAL coordinates; `originX`, `originZ` are the wrapped origin
// offsets ((originCells * kRebase) mod kPeriod) that the renderer also receives.
inline SeabedSample seabed(float x, float z, float originX, float originZ) {
    float wx = x + originX, wz = z + originZ;
    wx -= kPeriod * std::floor(wx / kPeriod);
    wz -= kPeriod * std::floor(wz / kPeriod);
    float h = 0, amp = 1, cell = kBaseCell, total = 0;
    for (int o = 0; o < kOctaves; ++o) {
        h += amp * valueNoise(wx, wz, cell, uint32_t(o));
        total += amp;
        amp *= .5f;
        cell *= .5f;
    }
    h /= total;
    // Ridged bommies rise out of a flatter sand plain (see concept.mkv frames 2, 6, 9).
    float ridge = 1.f - std::abs(valueNoise(wx, wz, 32.f, 7u));
    float reef = clamp((ridge - .55f) * 3.f) * clamp(h * 1.5f + .6f);
    return {-1.5f + 2.5f * h + 3.0f * reef * reef, reef};
}
} // namespace tank::voyage
