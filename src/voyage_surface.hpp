#pragma once
#include "math.hpp"
#include <array>
#include <cstdint>
#include <vector>

namespace tank::voyage {
// A band of wind waves. Each texel stores the two components of slope,
// elevation and crest curvature. The shader combines rotated copies at
// different scales and phase speeds. Integer frequencies tile seamlessly.
constexpr unsigned surfaceSize = 256;
inline std::vector<uint8_t> surfaceMap() {
    constexpr unsigned n = surfaceSize, modes = 96;
    std::array<float, n> sine{};
    for (unsigned i = 0; i < n; ++i)
        sine[i] = std::sin(2 * pi * float(i) / n);

    using Texel = std::array<float, 4>;
    std::vector<Texel> field(n * n);
    for (unsigned i = 0; i < modes; ++i) {
        int kx = 9 + int(hash(3 * i + 1) % 26);
        int kz = int(hash(3 * i + 2) % 21) - 10;
        float k = std::sqrt(float(kx * kx + kz * kz));
        for (unsigned y = 0; y < n; ++y) {
            unsigned phase = hash(3 * i + 3) + y * kz;
            for (unsigned x = 0; x < n; ++x, phase += kx) {
                float h = sine[phase % n], slope = sine[(phase + n / 4) % n];
                auto &v = field[y * n + x];
                v[0] += slope * kx / k;
                v[1] += slope * kz / k;
                v[2] += h * 18.f / k;
                v[3] += h * k / 24.f;
            }
        }
    }
    // Filter the signed field before quantizing each mip. At grazing angles
    // the texture footprint can span dozens of centimetres in one direction.
    std::vector<uint8_t> data;
    data.reserve((4 * n * n - 1) / 3 * 4);
    float scale = 127.f / (3.5f * std::sqrt(.5f * modes));
    for (unsigned d = n; d; d /= 2) {
        for (unsigned i = 0; i < d * d; ++i)
            for (float value : field[i])
                data.push_back(uint8_t(clamp(128.f + scale * value + .5f, 0.f, 255.f)));
        for (unsigned y = 0; y < d / 2; ++y)
            for (unsigned x = 0; x < d / 2; ++x) {
                unsigned j = 2 * (y * d + x);
                for (unsigned c = 0; c < 4; ++c)
                    field[y * (d / 2) + x][c] =
                        .25f * (field[j][c] + field[j + 1][c] + field[j + d][c] + field[j + d + 1][c]);
            }
    }
    return data;
}
} // namespace tank::voyage
