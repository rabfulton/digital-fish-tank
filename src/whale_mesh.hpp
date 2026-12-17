#pragma once
#include "math.hpp"
#include <array>
#include <filesystem>
#include <vector>

namespace tank {
struct BoneVertex {
    std::array<float, 3> position, normal;
    float ao, stain;
};
struct WhaleMeshBundle {
    struct Piece {
        uint32_t firstVertex, vertexCount, firstIndex, indexCount;
    };
    std::array<Piece, 7> pieces{};
    std::vector<BoneVertex> vertices;
    std::vector<uint16_t> indices;
    static WhaleMeshBundle load(const std::filesystem::path &path);
    static const WhaleMeshBundle &get();
};

// Three affine rows map Y-up mesh coordinates into the tank. Positive Z faces the viewer.
struct BoneInstance {
    int piece;
    std::array<std::array<float, 4>, 3> rows;
    V2 project(const BoneVertex &vertex, float width) const;
};
// Off-axis perspective keeps the plane at Z=0 aligned with 2D tank coordinates.
// The higher eye exposes the seabed between and beyond the ribs.
constexpr float whaleEyeY = -70.f, whaleEyeZ = 1650.f, whaleBed = 824.f;
constexpr float whaleSedimentHeight = 130.f;
constexpr float whaleSedimentZMin = -200.f, whaleSedimentZMax = 320.f;
constexpr float whaleZ(float depth) { return (depth - .43f) * 430.f; }
constexpr float whaleFloorAtZ(float z) { return whaleEyeY + (whaleBed - whaleEyeY) / (1.f - z / whaleEyeZ); }
float whaleScale(float width);
std::vector<BoneInstance> whaleLayout(float width);
std::vector<V2> whalePlumes(float width, uint32_t seed);
using BoneCoverage = std::array<std::vector<std::array<float, 4>>, 2>;
BoneCoverage whaleCoverage(float width);
} // namespace tank
