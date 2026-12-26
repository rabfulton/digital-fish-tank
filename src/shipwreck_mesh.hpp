#pragma once
#include "paths.hpp"
#include "voyage_math.hpp"
#include "voyage_mesh.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace tank::shipwreck {

constexpr int SharkJointCount = 11;

struct WreckVertex {
    V3 position;
    V3 normal;
    float uv[2];
    float ao;
    float skirt;
    float growth;
    float material; // <= 0 = scan (negative steel blend), 1 = wire rope, 2 = reconstructed steel
};
static_assert(sizeof(WreckVertex) == 48);

// Smooth procedural Red Sea sand bed around the wreck (matches shaders/shipwreck_seabed.vert).
inline float seabedHeight(float x, float z) {
    // Gentle swell & scour trough hugging the hull footprint so the keel settles naturally into sand.
    float ripple = 0.08f * std::sin(x * 0.14f + 0.6f * std::cos(z * 0.11f)) +
                   0.05f * std::cos(z * 0.21f - x * 0.07f);
    float dx = std::max(0.f, std::abs(x) - 18.5f);
    float dz = std::max(0.f, std::abs(z) - 4.2f);
    float edge = std::sqrt(dx * dx + dz * dz);
    float mound = 0.18f * std::exp(-edge * edge * 0.045f) * std::min(1.f, edge * 0.35f);
    float farDune = 0.45f * std::sin(x * 0.032f + 0.5f) * std::cos(z * 0.038f - 0.3f) *
                    std::clamp((edge - 3.f) / 14.f, 0.f, 1.f);
    return ripple + mound + farDune;
}

// Trilinear 3D Euclidean distance field to the MV Hebat Allah hull steel (metres).
struct WreckSdf {
    uint32_t sx{}, sy{}, sz{};
    float minX{-24.f}, maxX{24.f}, minY{-1.f}, maxY{21.f}, minZ{-12.f}, maxZ{12.f};
    std::vector<uint16_t> mm;

    float sample(V3 p) const {
        if (mm.empty())
            return 10.f;
        // Analytical outside-box continuation so far sharks/camera get smooth gradients.
        V3 clamped{clamp(p.x, minX, maxX), clamp(p.y, minY, maxY),
                   clamp(p.z, minZ, maxZ)};
        float extra = length(p - clamped);
        float fx = (clamped.x - minX) / (maxX - minX) * float(sx - 1);
        float fy = (clamped.y - minY) / (maxY - minY) * float(sy - 1);
        float fz = (clamped.z - minZ) / (maxZ - minZ) * float(sz - 1);
        int x0 = std::clamp(int(std::floor(fx)), 0, int(sx) - 2);
        int y0 = std::clamp(int(std::floor(fy)), 0, int(sy) - 2);
        int z0 = std::clamp(int(std::floor(fz)), 0, int(sz) - 2);
        float tx = fx - x0, ty = fy - y0, tz = fz - z0;
        auto at = [&](int x, int y, int z) -> float {
            return mm[(size_t(y) * sz + size_t(z)) * sx + size_t(x)] * 0.001f;
        };
        float c00 = mix(at(x0, y0, z0), at(x0 + 1, y0, z0), tx);
        float c10 = mix(at(x0, y0, z0 + 1), at(x0 + 1, y0, z0 + 1), tx);
        float c01 = mix(at(x0, y0 + 1, z0), at(x0 + 1, y0 + 1, z0), tx);
        float c11 = mix(at(x0, y0 + 1, z0 + 1), at(x0 + 1, y0 + 1, z0 + 1), tx);
        float c0 = mix(c00, c10, tz);
        float c1 = mix(c01, c11, tz);
        return mix(c0, c1, ty) + extra;
    }

    V3 gradient(V3 p) const {
        constexpr float e = 0.35f;
        V3 g{sample({p.x + e, p.y, p.z}) - sample({p.x - e, p.y, p.z}),
             sample({p.x, p.y + e, p.z}) - sample({p.x, p.y - e, p.z}),
             sample({p.x, p.y, p.z + e}) - sample({p.x, p.y, p.z - e})};
        float l = length(g);
        return l > 1e-5f ? g * (1.f / l) : V3{0, 1, 0};
    }

    // Approximate interior closed-hull check (below deck inside hull beam) so sharks never enter the keel.
    bool insideHullEnvelope(V3 p) const {
        return p.x > -17.5f && p.x < 17.5f && std::abs(p.z) < 3.8f && p.y < 3.6f;
    }
};

struct WreckMesh {
    std::vector<WreckVertex> vertices;
    std::vector<uint32_t> indices;
    WreckSdf sdf;
    uint32_t texSize{};
    std::vector<uint8_t> maps;

    explicit WreckMesh(bool sdfOnly = false) {
        std::ifstream file;
        for (auto &dir : dataDirectories()) {
            file.open(dir / "shipwreck.smesh", std::ios::binary);
            if (file)
                break;
        }
        if (!file)
            throw std::runtime_error("Cannot find data/shipwreck.smesh");
        auto readRaw = [&](void *dst, size_t bytes) {
            if (!file.read(reinterpret_cast<char *>(dst), std::streamsize(bytes)))
                throw std::runtime_error("Truncated shipwreck.smesh");
        };
        std::array<uint32_t, 8> header{};
        std::array<float, 6> bounds{};
        readRaw(header.data(), sizeof(header));
        readRaw(bounds.data(), sizeof(bounds));
        auto [magic, version, nv, ni, width, sx, sy, sz] = header;
        if (magic != 0x57504853u || version != 3 || !nv || nv > 600000 || !ni || ni > 1500000 || ni % 3 ||
            (width != 2048 && width != 4096) || !sx || !sy || !sz || sx > 256 || sy > 256 || sz > 256)
            throw std::runtime_error("Invalid shipwreck.smesh header");
        texSize = width;
        sdf.sx = sx;
        sdf.sy = sy;
        sdf.sz = sz;
        sdf.minX = bounds[0];
        sdf.maxX = bounds[1];
        sdf.minY = bounds[2];
        sdf.maxY = bounds[3];
        sdf.minZ = bounds[4];
        sdf.maxZ = bounds[5];
        size_t vertBytes = size_t(nv) * sizeof(WreckVertex);
        size_t idxBytes = size_t(ni) * sizeof(uint32_t);
        size_t sdfCount = size_t(sx) * sy * sz;
        if (sdfOnly) {
            file.seekg(std::streamoff(vertBytes + idxBytes), std::ios::cur);
            sdf.mm.resize(sdfCount);
            readRaw(sdf.mm.data(), sdfCount * sizeof(uint16_t));
            return;
        }
        vertices.resize(nv);
        indices.resize(ni);
        sdf.mm.resize(sdfCount);
        readRaw(vertices.data(), vertBytes);
        readRaw(indices.data(), idxBytes);
        readRaw(sdf.mm.data(), sdfCount * sizeof(uint16_t));
        for (auto i : indices)
            if (i >= nv)
                throw std::runtime_error("Invalid Shipwreck triangle");
        // BC1 sRGB albedo mip chain (width..1, 8 bytes/4x4 block) + BC3 UNORM material (width/2..1, 16 bytes/4x4 block).
        size_t mapBytes = 0;
        for (uint32_t d = width; d; d /= 2) {
            size_t b = std::max<size_t>(1, (d + 3) / 4);
            mapBytes += b * b * 8;
        }
        for (uint32_t d = width / 2; d; d /= 2) {
            size_t b = std::max<size_t>(1, (d + 3) / 4);
            mapBytes += b * b * 16;
        }
        maps.resize(mapBytes);
        readRaw(maps.data(), mapBytes);
    }
};

inline const WreckSdf &sharedSdf() {
    static const WreckSdf instance = []() {
        try {
            WreckMesh m(true);
            return m.sdf;
        } catch (...) {
            return WreckSdf{};
        }
    }();
    return instance;
}

// Little-endian VMSH v1 for the 11-joint Blacktip Reef Shark.
struct SharkMesh {
    std::array<V3, SharkJointCount> pivots{};
    std::vector<voyage::SkinVertex> vertices;
    std::vector<uint32_t> indices;
    uint32_t size{};
    std::vector<uint8_t> maps;

    SharkMesh() {
        std::ifstream file;
        for (auto &dir : dataDirectories()) {
            file.open(dir / "voyage_shark.vmesh", std::ios::binary);
            if (file)
                break;
        }
        if (!file)
            throw std::runtime_error("Cannot find data/voyage_shark.vmesh");
        auto read = [&](auto &dst) {
            if (!file.read(reinterpret_cast<char *>(dst.data()),
                           std::streamsize(dst.size() * sizeof(dst[0]))))
                throw std::runtime_error("Truncated voyage_shark.vmesh");
        };
        std::array<uint32_t, 6> header{};
        read(header);
        auto [magic, version, nv, ni, nj, width] = header;
        if (magic != 0x48534d56u || version != 1 || !nv || nv > 100000 || !ni || ni > 600000 || ni % 3 ||
            nj != pivots.size() || (width != 1024 && width != 2048 && width != 4096))
            throw std::runtime_error("Invalid voyage_shark.vmesh header");
        size = width;
        vertices.resize(nv);
        indices.resize(ni);
        read(pivots);
        read(vertices);
        read(indices);
        for (auto i : indices)
            if (i >= nv)
                throw std::runtime_error("Invalid Shark triangle");
        for (const auto &v : vertices)
            for (auto j : v.joints)
                if (j >= nj)
                    throw std::runtime_error("Invalid Shark skin joint");
        size_t bytes = 0;
        for (auto dim : {width, width / 2})
            for (; dim; dim /= 2)
                bytes += size_t(dim) * dim * 4;
        maps.resize(bytes);
        read(maps);
    }
};
} // namespace tank::shipwreck
