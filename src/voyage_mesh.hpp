#pragma once
#include "paths.hpp"
#include "voyage_swim.hpp"
#include <fstream>
#include <stdexcept>
#include <vector>

namespace tank::voyage {
struct SkinVertex {
    V3 position, normal;
    float tangent[4], uv[2];
    uint8_t joints[4], weights[4];
};
static_assert(sizeof(SkinVertex) == 56 && sizeof(V3) == 12);

// Little-endian VMSH v1. Two tightly packed RGBA8 mip chains follow the skin.
struct TurtleMesh {
    std::array<V3, TurtleJointCount> pivots;
    std::vector<SkinVertex> vertices;
    std::vector<uint32_t> indices;
    uint32_t size;
    std::vector<uint8_t> maps;

    TurtleMesh() {
        std::ifstream file;
        for (auto &dir : dataDirectories()) {
            file.open(dir / "voyage_turtle.vmesh", std::ios::binary);
            if (file)
                break;
        }
        if (!file)
            throw std::runtime_error("Cannot find data/voyage_turtle.vmesh");
        auto read = [&](auto &dst) {
            if (!file.read(reinterpret_cast<char *>(dst.data()), dst.size() * sizeof(dst[0])))
                throw std::runtime_error("Truncated voyage_turtle.vmesh");
        };
        std::array<uint32_t, 6> header;
        read(header);
        auto [magic, version, nv, ni, nj, width] = header;
        if (magic != 0x48534d56 || version != 1 || !nv || nv > 100000 || !ni || ni > 600000 || ni % 3 ||
            nj != pivots.size() || (width != 2048 && width != 4096))
            throw std::runtime_error("Invalid voyage_turtle.vmesh header");
        size = width;
        vertices.resize(nv);
        indices.resize(ni);
        read(pivots);
        read(vertices);
        read(indices);
        for (auto i : indices)
            if (i >= nv)
                throw std::runtime_error("Invalid Voyage triangle");
        for (const auto &v : vertices)
            for (auto j : v.joints)
                if (j >= nj)
                    throw std::runtime_error("Invalid Voyage skin joint");
        size_t bytes = 0;
        for (auto dim : {width, width / 2})
            for (; dim; dim /= 2)
                bytes += dim * dim * 4;
        maps.resize(bytes);
        read(maps);
    }
};
} // namespace tank::voyage
