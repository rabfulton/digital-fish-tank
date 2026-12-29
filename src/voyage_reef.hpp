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
};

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
    static constexpr int radius = 25; // 22 m fog + 1 m camera travel + 2 m overhang
    static constexpr int capacity = 4 * radius * radius;
    static constexpr int mapWidth = 20; // metres, a fixed 64 texels per metre
    static constexpr int pixels = mapWidth * 64;
    int x{}, z{}, originX{}, originZ{}, quality = -1;
    std::vector<Outcrop> rocks;

    bool update(V3 eye, int ox, int oz, int detail) {
        int cx = 2 * int(std::round(eye.x * .5f)), cz = 2 * int(std::round(eye.z * .5f));
        if (x == cx && z == cz && originX == ox && originZ == oz && quality == detail)
            return false;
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
                if (rock.size >= .03f)
                    rocks.push_back(rock);
            }
        return true;
    }

    // Compact visible instances before expanding them into dense meshes.
    // The conservative box includes slope relief and the outermost lobes.
    uint32_t visibleIndices(uint32_t *out, const M4 &vp) const {
        struct Plane {
            V3 n;
            float offset;
        };
        Plane planes[4];
        for (int i = 0; i < 4; ++i) {
            auto component = [&](int col) { return vp.at(3, col) + (i % 2 ? 1 : -1) * vp.at(i / 2, col); };
            V3 n{component(0), component(1), component(2)};
            planes[i] = {n, component(3) + 1.6f * (std::abs(n.x) + std::abs(n.z)) + 5.f * std::abs(n.y)};
        }
        uint32_t count = 0;
        for (uint32_t idx = 0; idx < uint32_t(rocks.size()); ++idx) {
            const auto &r = rocks[idx];
            bool inside = true;
            for (auto &p : planes)
                inside &= dot(p.n, {r.x, 0, r.z}) + p.offset >= 0;
            if (inside)
                out[count++] = idx;
        }
        return count;
    }

    uint32_t visible(Outcrop *out, const M4 &vp) const {
        struct Plane {
            V3 n;
            float offset;
        };
        Plane planes[4];
        for (int i = 0; i < 4; ++i) {
            auto component = [&](int col) { return vp.at(3, col) + (i % 2 ? 1 : -1) * vp.at(i / 2, col); };
            V3 n{component(0), component(1), component(2)};
            planes[i] = {n, component(3) + 1.6f * (std::abs(n.x) + std::abs(n.z)) + 5.f * std::abs(n.y)};
        }
        uint32_t count = 0;
        for (auto &r : rocks) {
            bool inside = true;
            for (auto &p : planes)
                inside &= dot(p.n, {r.x, 0, r.z}) + p.offset >= 0;
            if (inside)
                out[count++] = r;
        }
        return count;
    }
};
} // namespace tank::voyage
