#pragma once
#include "voyage_math.hpp"
#include "voyage_terrain.hpp"
#include <vector>

namespace tank::voyage {

// One candidate per square metre. Generate only when the window moves.
// The wrapped tile key keeps the shape and location stable across rebases.
struct Outcrop {
    float x, y, z, size;
    float seedX, seedZ;
    uint32_t slot = UINT32_MAX; // Cached geometry slot, independent of draw order.
};

struct RockDetail {
    int level;
    float morph;
};

inline RockDetail rockDetail(float distance, float size, int quality) {
    if (quality >= 2)
        return {0, 0.f};
    // Finish collapsing the fine grid before switching indices. Keep the
    // contact-lit portion of each rock at full resolution.
    float start = 8.f + (quality == 1 ? 6.f : 2.f) * size;
    float far = 16.f + 3.f * size;
    constexpr float width = 2.f;
    if (distance < start + width)
        return {0, smooth01((distance - start) / width)};
    if (distance < far)
        return {1, smooth01((distance - (far - width)) / width)};
    return {2, 0.f};
}

inline int rockGridStep(int layer, int level) {
    int step = layer == 0 ? 1 : layer < 10 ? 2 : 4;
    return std::min(8, step << level);
}

// Each fine vertex either survives or bisects one edge of the coarser
// triangle. The fan's diagonal runs from the next ring to the next sector.
inline std::array<int, 2> rockMorphEdge(int raw, int level) {
    int layer = raw / (17 * 32), ring = raw / 32 % 17, sector = raw % 32;
    int step = rockGridStep(layer, level);
    if (step >= 8 || ring == 16 || ring % step || sector % step)
        return {raw, raw};
    int dr = (ring / step % 2) * step;
    int ds = (sector / step % 2) * step;
    int row = raw - sector;
    return {row + dr * 32 + sector - ds, row - dr * 32 + (sector + ds) % 32};
}

inline Outcrop reefTile(int x, int z, int originX, int originZ) {
    constexpr int mask = int(kPeriod) - 1;
    int tx = (x + originX) & mask, tz = (z + originZ) & mask;
    uint32_t h = latticeHash(tx, tz, 11);
    float u = (h & 1023u) / 1024.f, v = ((h >> 10) & 1023u) / 1024.f;
    auto floor = seabed(tx + u, tz + v, 0, 0);
    float cover = smooth01((floor.reefMask + .45f * valueNoise(tx + u, tz + v, 2, 12) - .08f) / .7f);
    float size = (.29f + .47f * (((h >> 20) & 1023u) / 1024.f)) * cover;
    return {x + u, floor.height, z + v, size, u, v};
}

struct Reef {
    static constexpr float fogEnd = 22.f; // Matches voyage_water.glsl.
    static constexpr int radius = 25; // 22 m fog + 1 m camera travel + 2 m overhang
    static constexpr int capacity = 4 * radius * radius;
    static constexpr int mapWidth = 20; // metres, a fixed 64 texels per metre
    static constexpr int pixels = mapWidth * 64;
    int x{}, z{}, originX{}, originZ{}, quality = -1;
    std::vector<Outcrop> rocks, dirty;

    bool update(V3 eye, int ox, int oz, int detail) {
        int cx = 2 * int(std::round(eye.x * .5f)), cz = 2 * int(std::round(eye.z * .5f));
        if (x == cx && z == cz && originX == ox && originZ == oz && quality == detail)
            return false;
        // A lattice cell owns at most one rock. Keep overlapping cells in
        // their old GPU slots. A rebase changes the baked local positions.
        std::array<uint32_t, capacity> previous;
        previous.fill(UINT32_MAX);
        if (originX == ox && originZ == oz && quality == detail) {
            for (const auto &rock : rocks) {
                int i = int(std::floor(rock.x)) - cx + radius;
                int j = int(std::floor(rock.z)) - cz + radius;
                if (i >= 0 && i < 2 * radius && j >= 0 && j < 2 * radius)
                    previous[j * 2 * radius + i] = rock.slot;
            }
        }
        x = cx;
        z = cz;
        originX = ox;
        originZ = oz;
        quality = detail;
        rocks.clear();
        rocks.reserve(capacity);
        for (int j = -radius; j < radius; ++j)
            for (int i = -radius; i < radius; ++i) {
                auto rock = reefTile(x + i, z + j, ox, oz);
                if (rock.size >= .03f) {
                    rock.slot = previous[(j + radius) * 2 * radius + i + radius];
                    rocks.push_back(rock);
                }
            }
        // Reuse holes before growing. Relocate the few slots beyond the new
        // end so storage never needs more slots than the current rock count.
        std::array<bool, capacity> used{};
        for (const auto &rock : rocks)
            if (rock.slot < rocks.size())
                used[rock.slot] = true;
        dirty.clear();
        uint32_t next = 0;
        for (auto &rock : rocks) {
            if (rock.slot < rocks.size())
                continue;
            while (used[next])
                ++next;
            rock.slot = next++;
            dirty.push_back(rock);
        }
        return true;
    }

    // Compact visible instances before submitting their cached meshes.
    // The conservative box includes slope relief and the outermost lobes.
    uint32_t visibleIndices(uint32_t *out, const M4 &vp, V3 eye) const {
        struct Plane {
            V3 n;
            float offset;
        };
        Plane planes[5];
        for (int i = 0; i < 4; ++i) {
            auto component = [&](int col) { return vp.at(3, col) + (i % 2 ? 1 : -1) * vp.at(i / 2, col); };
            V3 n{component(0), component(1), component(2)};
            planes[i] = {n, component(3) + 1.6f * (std::abs(n.x) + std::abs(n.z)) + 5.f * std::abs(n.y)};
        }
        // Vulkan clips the near plane at z = 0 in clip space.
        V3 nearNormal{vp.at(2, 0), vp.at(2, 1), vp.at(2, 2)};
        planes[4] = {nearNormal, vp.at(2, 3) + 1.6f * (std::abs(nearNormal.x) + std::abs(nearNormal.z)) +
                                     5.f * std::abs(nearNormal.y)};
        uint32_t count = 0;
        for (uint32_t idx = 0; idx < uint32_t(rocks.size()); ++idx) {
            const auto &r = rocks[idx];
            // Keep the entire outcrop until its nearest lobe is fully fogged.
            // Include the outer chips and the widest plate in voyage_coral_bake.comp.
            float dx = r.x - eye.x, dz = r.z - eye.z;
            float limit = fogEnd + 2.1f * r.size;
            if (quality < 2 && dx * dx + dz * dz > limit * limit)
                continue;
            bool inside = true;
            for (int i = 0; i < (quality < 2 ? 5 : 4); ++i)
                inside &= dot(planes[i].n, {r.x, 0, r.z}) + planes[i].offset >= 0;
            if (inside)
                out[count++] = idx;
        }
        return count;
    }
};
} // namespace tank::voyage
