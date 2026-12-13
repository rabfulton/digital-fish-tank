#include "whale_mesh.hpp"
#include "simulation.hpp"
#include <bit>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>

namespace tank {
namespace {
constexpr const char *names[] = {"skull", "ribcage", "spine", "scapula", "loose_rib", "flipper", "vertebra"};
struct Entry {
    char name[24];
    uint32_t vertices, indices, vertexOffset, indexOffset;
    float min[3], max[3];
};
struct PackedVertex {
    int16_t p[3];
    uint8_t ao, stain;
    int8_t n[3];
    uint8_t pad;
};
static_assert(sizeof(Entry) == 64 && sizeof(PackedVertex) == 12 && sizeof(BoneVertex) == 32);
} // namespace

WhaleMeshBundle WhaleMeshBundle::load(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in || in.tellg() < 464 || in.tellg() > 16 * 1024 * 1024 ||
        std::endian::native != std::endian::little)
        return {};
    size_t size = size_t(in.tellg());
    size_t end = 16 + std::size(names) * sizeof(Entry);
    in.seekg(0);
    char magic[8];
    uint32_t count;
    if (!in.read(magic, 8) || std::memcmp(magic, "DFTMESH1", 8) ||
        !in.read(reinterpret_cast<char *>(&count), 4) || count != std::size(names))
        return {};
    WhaleMeshBundle out;
    for (size_t i = 0; i < count; ++i) {
        Entry e;
        in.seekg(16 + i * sizeof(Entry));
        if (!in.read(reinterpret_cast<char *>(&e), sizeof(e)) || std::strncmp(names[i], e.name, 24) ||
            !e.vertices || e.vertices > 65535 || !e.indices || e.indices % 3 || e.vertexOffset < end ||
            e.vertexOffset + e.vertices * sizeof(PackedVertex) > e.indexOffset ||
            e.indexOffset + e.indices * sizeof(uint16_t) > size)
            return {};
        end = e.indexOffset + e.indices * sizeof(uint16_t);
        for (int j = 0; j < 3; ++j)
            if (!(e.min[j] < e.max[j] && e.min[j] >= -2.f && e.max[j] <= 2.f))
                return {};
        auto &piece = out.pieces[i];
        piece = {uint32_t(out.vertices.size()), e.vertices, uint32_t(out.indices.size()), e.indices};
        in.seekg(e.vertexOffset);
        for (uint32_t k = 0; k < e.vertices; ++k) {
            PackedVertex v;
            if (!in.read(reinterpret_cast<char *>(&v), sizeof(v)))
                return {};
            BoneVertex b{};
            for (int j = 0; j < 3; ++j) {
                b.position[j] = mix(e.min[j], e.max[j], .5f + v.p[j] / 65534.f);
                b.normal[j] = v.n[j] / 127.f;
            }
            b.ao = v.ao / 255.f;
            b.stain = v.stain / 255.f;
            out.vertices.push_back(b);
        }
        in.seekg(e.indexOffset);
        out.indices.resize(out.indices.size() + e.indices);
        auto *indices = out.indices.data() + piece.firstIndex;
        if (!in.read(reinterpret_cast<char *>(indices), e.indices * sizeof(uint16_t)) ||
            *std::max_element(indices, indices + e.indices) >= e.vertices)
            return {};
    }
    return out;
}

const WhaleMeshBundle &WhaleMeshBundle::get() {
    static const auto bundle = [] {
        namespace fs = std::filesystem;
        std::error_code ec;
        auto exe = fs::read_symlink("/proc/self/exe", ec);
        const char *overrideDir = std::getenv("TANK_DATA_DIR");
        std::vector<fs::path> dirs;
        if (overrideDir)
            dirs.emplace_back(overrideDir);
        else {
            if (!ec)
                dirs.push_back(exe.parent_path().parent_path() / "share/digital-fish-tank/data");
            dirs.insert(dirs.end(), {TANK_DATA_DIR, TANK_INSTALL_DATA_DIR, "data"});
        }
        for (const auto &dir : dirs) {
            auto mesh = load(dir / "whale_fall.mesh");
            if (!mesh.vertices.empty())
                return mesh;
        }
        std::cerr << "Missing or invalid whale_fall.mesh. Continuing without the skeleton.\n";
        return WhaleMeshBundle{};
    }();
    return bundle;
}

float whaleScale(float width) {
    return std::min(1.19f, width / 1490.f);
}

std::vector<BoneInstance> whaleLayout(float width) {
    std::vector<BoneInstance> bones;
    float s = whaleScale(width);
    auto place = [&](int piece, float rx, float ry, float rz, float scale, float x, float lift, float z) {
        float a = rx * pi / 180, b = ry * pi / 180, c = rz * pi / 180;
        float ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b);
        float cc = std::cos(c), sc = std::sin(c);
        // Rz * Ry * Rx, reflecting the second row for the downward screen Y axis.
        BoneInstance bone{piece,
                          {{{cc * cb, cc * sb * sa - sc * ca, cc * sb * ca + sc * sa, width * .5f + x * s},
                            {-sc * cb, -sc * sb * sa - cc * ca, cc * sa - sc * sb * ca, whaleBed - lift * s},
                            {-sb, cb * sa, cb * ca, z * s}}}};
        for (auto &row : bone.rows)
            for (int j = 0; j < 3; ++j)
                row[j] *= scale * s;
        bones.push_back(bone);
    };
    place(0, 8, -58, -6, 287, -348, 106, 45);
    place(1, 6, -78, -10, 228, 55, 151, -15);
    place(3, 52, 25, -55, 115, -134, 49, 94);
    place(5, 38, -22, 52, 145, -211, 46, 121);
    place(2, 12, -18, -78, 215, 385, 37, -70);
    place(2, 18, 15, -98, 145, 602, 6, -140);
    place(4, 18, 22, 28, 150, 245, 15, 75);
    place(4, 72, -30, -42, 130, -520, 16, 105);
    float flank = std::max(0.f, width / s * .5f - 755.f);
    place(6, 15, 32, 14, 68, 525 + .59f * flank, 30, 65);
    place(6, -18, -44, -28, 56, -595 - .57f * flank, 20, -20);
    if (flank > 140) {
        place(4, 60, 22, 64, 166, -650 - .25f * flank, 20, -58);
        place(6, 20, -16, 55, 79, 678 + .72f * flank, 23, -20);
    }
    return bones;
}

V2 BoneInstance::project(const BoneVertex &v, float width) const {
    auto at = [&](const auto &r) {
        return r[0] * v.position[0] + r[1] * v.position[1] + r[2] * v.position[2] + r[3];
    };
    V2 eye{width * .5f, whaleEyeY};
    return eye + (V2{at(rows[0]), at(rows[1])} - eye) * (whaleEyeZ / (whaleEyeZ - at(rows[2])));
}

std::vector<V2> whalePlumes(float width, uint32_t seed) {
    const auto &mesh = WhaleMeshBundle::get();
    std::vector<V2> roots;
    if (mesh.vertices.empty())
        return roots;
    // Find actual exposed ridges once per habitat change. The same projection
    // as the mesh bake keeps each colony fixed through pan, zoom and resize.
    float bin = 29.f * whaleScale(width);
    std::vector<V2> ridge(size_t(width / bin) + 1, {0, worldH});
    for (const auto &bone : whaleLayout(width)) {
        if (bone.piece != 1 && bone.piece != 2)
            continue;
        auto piece = mesh.pieces[bone.piece];
        for (uint32_t i = 0; i < piece.vertexCount; ++i) {
            V2 p = bone.project(mesh.vertices[piece.firstVertex + i], width);
            if (p.x < 0 || p.x >= width)
                continue;
            auto &r = ridge[size_t(p.x / bin)];
            if (p.y < r.y)
                r = p;
        }
    }
    for (size_t i = 0; i < ridge.size(); ++i)
        if (ridge[i].y < whaleBed - 30 && random01(seed + 617u * i) < .4f)
            roots.push_back(ridge[i]);
    return roots;
}
// Conservative screen coverage in tank coordinates. The perspective eye is
// fixed, so only an aspect change needs a new set of spans. Mark both layers
// for triangles crossing the split. Do not shade the empty water between ribs.
BoneCoverage whaleCoverage(float width) {
    BoneCoverage spans;
    auto &mesh = WhaleMeshBundle::get();
    if (mesh.vertices.empty())
        return spans;
    constexpr int tile = 14;
    int cols = int(std::ceil(width / tile)), rows = int(std::ceil(worldH / tile));
    std::vector<unsigned char> occupied(cols * rows);
    for (const auto &bone : whaleLayout(width)) {
        auto part = mesh.pieces[bone.piece];
        struct Projected {
            V2 p;
            int layer;
        };
        std::vector<Projected> points(part.vertexCount);
        for (uint32_t i = 0; i < part.vertexCount; ++i) {
            auto &v = mesh.vertices[part.firstVertex + i];
            auto &r = bone.rows[2];
            float z = r[0] * v.position[0] + r[1] * v.position[1] + r[2] * v.position[2] + r[3];
            points[i] = {bone.project(v, width), z < 0 ? 1 : 2};
        }
        for (uint32_t i = 0; i < part.indexCount; i += 3) {
            auto tri = mesh.indices.data() + part.firstIndex + i;
            auto a = points[tri[0]], b = points[tri[1]], c = points[tri[2]];
            int x0 = std::max(0, int((std::min({a.p.x, b.p.x, c.p.x}) - 1) / tile));
            int x1 = std::min(cols - 1, int((std::max({a.p.x, b.p.x, c.p.x}) + 1) / tile));
            int y0 = std::max(0, int((std::min({a.p.y, b.p.y, c.p.y}) - 1) / tile));
            int y1 = std::min(rows - 1, int((std::max({a.p.y, b.p.y, c.p.y}) + 1) / tile));
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x)
                    occupied[y * cols + x] |= a.layer | b.layer | c.layer;
        }
    }
    for (int side = 0; side < 2; ++side)
        for (int y = 0; y < rows; ++y) {
            int x = 0;
            while (x < cols) {
                int start = x;
                while (x < cols && (occupied[y * cols + x] & (1 << side)))
                    ++x;
                if (x == start)
                    ++x;
                else
                    spans[side].push_back(
                        {float(start * tile), float(y * tile), float(x * tile), float((y + 1) * tile)});
            }
        }
    return spans;
}
} // namespace tank
