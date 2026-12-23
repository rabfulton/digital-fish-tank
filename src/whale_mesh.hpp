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
constexpr float whaleScaleAtZ(float z) { return 1.f / (1.f - z / whaleEyeZ); }
constexpr float whaleSwimmerScale(float depth) {
    return whaleScaleAtZ(whaleZ(depth)) * (.54f + .56f * depth);
}
constexpr float whaleShrimpScale(float depth) {
    return whaleScaleAtZ(whaleZ(depth)) * (.72f + .30f * depth);
}
constexpr float whaleSquidScale(float depth) {
    float k = .68f + .38f * depth;
    return whaleScaleAtZ(whaleZ(depth)) * (k < .40f ? .40f : k > 1.12f ? 1.12f : k);
}
float whaleScale(float width);
std::vector<BoneInstance> whaleLayout(float width);
std::vector<V2> whalePlumes(float width, uint32_t seed);
using BoneCoverage = std::array<std::vector<std::array<float, 4>>, 2>;
BoneCoverage whaleCoverage(float width);
struct WhaleBoneHit {
    float frontZ = -1e9f, rearZ = -1e9f;
    bool front() const { return frontZ > -1e8f; }
    bool rear() const { return rearZ > -1e8f; }
    // Matches Scene::build's three Whale Fall draw bands for non-eel creatures.
    float occlusionDepth() const { return front() ? .58f : rear() ? .28f : -1.f; }
};
WhaleBoneHit whaleBoneAt(V2 p, float width);

struct WhaleBonePatch {
    V2 p{};
    float z{}, depth{}, slope{};
    int kind{}; // 0 = eye socket, 1 = skull/jaw, 2 = scapula/flipper, 3 = rib/spine
    uint32_t occupant{};
    float cooldown{};
};
std::vector<WhaleBonePatch> whaleFeedingPatches(float width, uint32_t seed);

// Pre-baked 3D Euclidean distance field of the Whale Fall skeleton in
// (screen X, screen Y, world Z) so 3D swimmers curve around solid ribs,
// skull and vertebrae while still threading genuinely open passages.
struct WhaleBoneField {
    static constexpr int nx = 96, ny = 60, nz = 24;
    static constexpr float yMin = 320.f, yMax = 1020.f;
    static constexpr float zMin = -260.f, zMax = 280.f;
    float width{};
    std::vector<float> dist;
    void build(float habitatWidth);
    void clear() {
        width = 0.f;
        dist.clear();
    }
    bool empty() const { return dist.empty(); }
    float distance(V2 p, float z) const;
    V3 normal(V2 p, float z) const;
};
} // namespace tank
