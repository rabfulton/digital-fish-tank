#include "whale_mesh.hpp"
#include "paths.hpp"
#include "simulation.hpp"
#include <bit>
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
        for (const auto &dir : dataDirectories()) {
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
    place(3, -78, -68, 4, 114, -108, 12, 108);
    place(5, -83, -76, 3, 142, -268, 10, 152);
    place(2, 12, -18, -78, 215, 385, 37, -70);
    place(2, 18, 15, -98, 145, 602, 6, -140);
    place(4, 16, 68, -82, 126, -565, 14, -78);
    float flank = std::max(0.f, width / s * .5f - 755.f);
    place(6, -64, 34, 16, 62, 548 + .59f * flank, 12, 74);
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

WhaleBoneHit whaleBoneAt(V2 p, float width) {
    WhaleBoneHit hit;
    const auto &mesh = WhaleMeshBundle::get();
    if (mesh.vertices.empty())
        return hit;
    auto cross = [](V2 a, V2 b, V2 c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); };
    for (const auto &bone : whaleLayout(width)) {
        auto part = mesh.pieces[bone.piece];
        struct Projected {
            V2 q;
            float z;
        };
        std::vector<Projected> points(part.vertexCount);
        float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
        for (uint32_t i = 0; i < part.vertexCount; ++i) {
            const auto &v = mesh.vertices[part.firstVertex + i];
            const auto &r = bone.rows[2];
            float z = r[0] * v.position[0] + r[1] * v.position[1] + r[2] * v.position[2] + r[3];
            V2 q = bone.project(v, width);
            points[i] = {q, z};
            minX = std::min(minX, q.x);
            maxX = std::max(maxX, q.x);
            minY = std::min(minY, q.y);
            maxY = std::max(maxY, q.y);
        }
        if (p.x < minX || p.x > maxX || p.y < minY || p.y > maxY)
            continue;
        for (uint32_t i = 0; i < part.indexCount; i += 3) {
            const auto *tri = mesh.indices.data() + part.firstIndex + i;
            const auto &a = points[tri[0]], &b = points[tri[1]], &c = points[tri[2]];
            if (p.x < std::min({a.q.x, b.q.x, c.q.x}) || p.x > std::max({a.q.x, b.q.x, c.q.x}) ||
                p.y < std::min({a.q.y, b.q.y, c.q.y}) || p.y > std::max({a.q.y, b.q.y, c.q.y}))
                continue;
            float area = cross(a.q, b.q, c.q);
            if (std::abs(area) < 1e-4f)
                continue;
            float w0 = cross(b.q, c.q, p) / area;
            float w1 = cross(c.q, a.q, p) / area;
            float w2 = 1.f - w0 - w1;
            if (w0 < 0.f || w1 < 0.f || w2 < 0.f)
                continue;
            float z = w0 * a.z + w1 * b.z + w2 * c.z;
            if (z >= 0.f)
                hit.frontZ = std::max(hit.frontZ, z);
            else
                hit.rearZ = std::max(hit.rearZ, z);
        }
    }
    return hit;
}

std::vector<WhaleBonePatch> whaleFeedingPatches(float width, uint32_t seed) {
    std::vector<WhaleBonePatch> patches;
    const auto &mesh = WhaleMeshBundle::get();
    if (mesh.vertices.empty())
        return patches;
    float ws = whaleScale(width), cx = width * .5f;
    struct Candidate {
        V2 p;
        float z, depth, slope;
        int kind;
        float score;
    };
    auto layout = whaleLayout(width);
    // Helper to pick the cleanest exposed upward-facing surface vertex inside a
    // bone-piece region so every perch sits directly on the rendered bone mesh.
    auto addBestFrom = [&](size_t boneIndex, int kind, float minX, float maxX, float minY, float maxY,
                           float minZ, float maxZ, bool preferTop) {
        if (boneIndex >= layout.size())
            return;
        const auto &bone = layout[boneIndex];
        auto part = mesh.pieces[bone.piece];
        // Undo uniform scale on rotation rows to extract unit surface normals.
        float invS = 1.f / std::max(1e-4f, std::sqrt(bone.rows[0][0] * bone.rows[0][0] +
                                                     bone.rows[0][1] * bone.rows[0][1] +
                                                     bone.rows[0][2] * bone.rows[0][2]));
        bool found = false;
        Candidate best{};
        for (uint32_t i = 0; i < part.vertexCount; ++i) {
            const auto &v = mesh.vertices[part.firstVertex + i];
            const auto &r0 = bone.rows[0], &r1 = bone.rows[1], &r2 = bone.rows[2];
            float nx = (r0[0] * v.normal[0] + r0[1] * v.normal[1] + r0[2] * v.normal[2]) * invS;
            // Row 1 reflects Y for downward screen space; negate for upward world normal.
            float nyUp = -(r1[0] * v.normal[0] + r1[1] * v.normal[1] + r1[2] * v.normal[2]) * invS;
            float nz = (r2[0] * v.normal[0] + r2[1] * v.normal[1] + r2[2] * v.normal[2]) * invS;
            if (nyUp < .84f)
                continue;
            float z = r2[0] * v.position[0] + r2[1] * v.position[1] + r2[2] * v.position[2] + r2[3];
            if (z < minZ || z > maxZ)
                continue;
            V2 q = bone.project(v, width);
            if (q.x < minX || q.x > maxX || q.y < minY || q.y > maxY)
                continue;
            // Keep patches spaced apart so grazing shrimp never stack on top of each other.
            bool crowded = false;
            for (const auto &existing : patches)
                if (length(existing.p - q) < 42.f * ws) {
                    crowded = true;
                    break;
                }
            if (crowded)
                continue;
            float depth = .43f + z / 430.f;
            // For eye-socket and front shelves, favour near-horizontal front-facing ledges;
            // for crests, favour the topmost exposed ridge so the shrimp sits cleanly above bone.
            float score = preferTop ? (-q.y + 45.f * nyUp)
                                    : (nyUp * 60.f + nz * 25.f + 4.f * random01(seed + i * 31u + uint32_t(kind)));
            if (!found || score > best.score) {
                found = true;
                float slope = clamp(std::atan2(nx, nyUp), -.26f, .26f);
                best = {q, z, depth, slope, kind, score};
            }
        }
        if (found)
            patches.push_back({best.p, best.z, best.depth, best.slope, best.kind, 0u, 0.f});
    };

    // 1. Whale's eye socket orbital floor (2 prime ledges perched right inside the socket!).
    addBestFrom(0, 0, cx - 250.f * ws, cx - 205.f * ws, whaleBed - 135.f * ws, whaleBed - 95.f * ws, 85.f, 125.f,
                false);
    addBestFrom(0, 0, cx - 205.f * ws, cx - 165.f * ws, whaleBed - 135.f * ws, whaleBed - 95.f * ws, 80.f, 125.f,
                false);
    // 2. Skull upper rostrum / jaw ridges (front-exposed & top ridge).
    addBestFrom(0, 1, cx - 540.f * ws, cx - 350.f * ws, whaleBed - 220.f * ws, whaleBed - 60.f * ws, 70.f, 220.f,
                true);
    addBestFrom(0, 1, cx - 340.f * ws, cx - 220.f * ws, whaleBed - 270.f * ws, whaleBed - 175.f * ws, -40.f, 150.f,
                true);
    // 3. Scapula and flipper foreground top ledges.
    addBestFrom(2, 2, cx - 200.f * ws, cx - 20.f * ws, whaleBed - 40.f * ws, whaleBed + 75.f * ws, 85.f, 185.f,
                true);
    addBestFrom(3, 2, cx - 420.f * ws, cx - 200.f * ws, whaleBed + 25.f * ws, whaleBed + 145.f * ws, 130.f, 255.f,
                true);
    // 4. Ribcage dorsal neural-spine crests (sit cleanly atop the dorsal silhouette).
    addBestFrom(1, 3, cx - 80.f * ws, cx + 60.f * ws, whaleBed - 380.f * ws, whaleBed - 260.f * ws, -80.f, 80.f,
                true);
    addBestFrom(1, 3, cx + 80.f * ws, cx + 230.f * ws, whaleBed - 360.f * ws, whaleBed - 230.f * ws, -120.f, 60.f,
                true);
    // 5. Mid spine, rear spine (for Far shrimp!), and isolated foreground right vertebra.
    addBestFrom(4, 3, cx + 220.f * ws, cx + 480.f * ws, whaleBed - 175.f * ws, whaleBed - 20.f * ws, -120.f, 55.f,
                true);
    addBestFrom(5, 3, cx + 450.f * ws, cx + 680.f * ws, whaleBed - 155.f * ws, whaleBed - 10.f * ws, -220.f, -68.f,
                true);
    addBestFrom(7, 3, cx + 510.f * ws, cx + 640.f * ws, whaleBed - 30.f * ws, whaleBed + 80.f * ws, 70.f, 160.f,
                true);
    return patches;
}

namespace {
// Exact O(N) 1D squared Euclidean distance transform (Felzenszwalb & Huttenlocher).
void edt1d(const float *f, float *d, int n, float step, std::vector<int> &v, std::vector<float> &z) {
    float step2 = step * step;
    int k = 0;
    v[0] = 0;
    z[0] = -1e30f;
    z[1] = 1e30f;
    for (int q = 1; q < n; ++q) {
        float s = 0.f;
        while (true) {
            int r = v[size_t(k)];
            s = ((f[q] + float(q * q) * step2) - (f[r] + float(r * r) * step2)) /
                (2.f * float(q - r) * step2);
            if (s > z[size_t(k)] || k == 0) {
                if (s <= z[size_t(k)]) {
                    v[0] = q;
                    z[1] = 1e30f;
                    goto next_q;
                }
                break;
            }
            --k;
        }
        ++k;
        v[size_t(k)] = q;
        z[size_t(k)] = s;
        z[size_t(k + 1)] = 1e30f;
    next_q:;
    }
    k = 0;
    for (int q = 0; q < n; ++q) {
        while (z[size_t(k + 1)] < float(q))
            ++k;
        int r = v[size_t(k)];
        float delta = float(q - r) * step;
        d[q] = delta * delta + f[r];
    }
}
} // namespace

void WhaleBoneField::build(float habitatWidth) {
    width = habitatWidth;
    const auto &mesh = WhaleMeshBundle::get();
    if (mesh.vertices.empty() || width <= 1.f) {
        dist.clear();
        return;
    }
    constexpr size_t total = size_t(nx) * ny * nz;
    dist.assign(total, 1e12f);
    float dx = width / float(nx - 1);
    float dy = (yMax - yMin) / float(ny - 1);
    float dz = (zMax - zMin) / float(nz - 1);
    auto idx = [](int x, int y, int z) -> size_t { return (size_t(z) * ny + size_t(y)) * nx + size_t(x); };
    auto mark = [&](V2 q, float z) {
        int ix = std::clamp(int(std::lround(q.x / dx)), 0, nx - 1);
        int iy = std::clamp(int(std::lround((q.y - yMin) / dy)), 0, ny - 1);
        int iz = std::clamp(int(std::lround((z - zMin) / dz)), 0, nz - 1);
        dist[idx(ix, iy, iz)] = 0.f;
    };
    for (const auto &bone : whaleLayout(width)) {
        auto part = mesh.pieces[bone.piece];
        struct Pt {
            V2 q;
            float z;
        };
        std::vector<Pt> pts(part.vertexCount);
        for (uint32_t i = 0; i < part.vertexCount; ++i) {
            const auto &v = mesh.vertices[part.firstVertex + i];
            const auto &r = bone.rows[2];
            float z = r[0] * v.position[0] + r[1] * v.position[1] + r[2] * v.position[2] + r[3];
            V2 q = bone.project(v, width);
            pts[i] = {q, z};
            mark(q, z);
        }
        // Sample triangle interiors so larger bone faces leave no hollow gaps in the grid.
        for (uint32_t i = 0; i < part.indexCount; i += 3) {
            const auto *tri = mesh.indices.data() + part.firstIndex + i;
            const auto &a = pts[tri[0]], &b = pts[tri[1]], &c = pts[tri[2]];
            float span = std::max({std::abs(a.q.x - b.q.x), std::abs(b.q.x - c.q.x), std::abs(c.q.x - a.q.x),
                                   std::abs(a.q.y - b.q.y), std::abs(b.q.y - c.q.y), std::abs(c.q.y - a.q.y),
                                   std::abs(a.z - b.z), std::abs(b.z - c.z), std::abs(c.z - a.z)});
            int steps = std::clamp(int(std::ceil(span / 11.f)), 1, 8);
            for (int u = 0; u <= steps; ++u) {
                for (int w = 0; w <= steps - u; ++w) {
                    float fu = float(u) / float(steps), fw = float(w) / float(steps), fv = 1.f - fu - fw;
                    mark(a.q * fu + b.q * fw + c.q * fv, a.z * fu + b.z * fw + c.z * fv);
                }
            }
        }
    }

    size_t maxDim = size_t(std::max({nx, ny, nz}));
    std::vector<float> lineIn(maxDim), lineOut(maxDim), zBuf(maxDim + 1);
    std::vector<int> vBuf(maxDim);
    // Pass 1: X
    for (int z = 0; z < nz; ++z)
        for (int y = 0; y < ny; ++y) {
            float *row = dist.data() + idx(0, y, z);
            edt1d(row, lineOut.data(), nx, dx, vBuf, zBuf);
            std::memcpy(row, lineOut.data(), size_t(nx) * sizeof(float));
        }
    // Pass 2: Y
    for (int z = 0; z < nz; ++z)
        for (int x = 0; x < nx; ++x) {
            for (int y = 0; y < ny; ++y)
                lineIn[size_t(y)] = dist[idx(x, y, z)];
            edt1d(lineIn.data(), lineOut.data(), ny, dy, vBuf, zBuf);
            for (int y = 0; y < ny; ++y)
                dist[idx(x, y, z)] = lineOut[size_t(y)];
        }
    // Pass 3: Z
    for (int y = 0; y < ny; ++y)
        for (int x = 0; x < nx; ++x) {
            for (int z = 0; z < nz; ++z)
                lineIn[size_t(z)] = dist[idx(x, y, z)];
            edt1d(lineIn.data(), lineOut.data(), nz, dz, vBuf, zBuf);
            for (int z = 0; z < nz; ++z)
                dist[idx(x, y, z)] = std::sqrt(std::max(0.f, lineOut[size_t(z)]));
        }
}

float WhaleBoneField::distance(V2 p, float z) const {
    if (dist.empty() || width <= 1.f)
        return 1e6f;
    float cx = clamp(p.x, 0.f, width);
    float cy = clamp(p.y, yMin, yMax);
    float cz = clamp(z, zMin, zMax);
    float fx = cx / width * float(nx - 1);
    float fy = (cy - yMin) / (yMax - yMin) * float(ny - 1);
    float fz = (cz - zMin) / (zMax - zMin) * float(nz - 1);
    int x0 = std::min(int(fx), nx - 2), y0 = std::min(int(fy), ny - 2), z0 = std::min(int(fz), nz - 2);
    float tx = fx - x0, ty = fy - y0, tz = fz - z0;
    auto at = [&](int x, int y, int z) { return dist[(size_t(z) * ny + size_t(y)) * nx + size_t(x)]; };
    float c00 = mix(at(x0, y0, z0), at(x0 + 1, y0, z0), tx);
    float c10 = mix(at(x0, y0 + 1, z0), at(x0 + 1, y0 + 1, z0), tx);
    float c01 = mix(at(x0, y0, z0 + 1), at(x0 + 1, y0, z0 + 1), tx);
    float c11 = mix(at(x0, y0 + 1, z0 + 1), at(x0 + 1, y0 + 1, z0 + 1), tx);
    float dBox = mix(mix(c00, c10, ty), mix(c01, c11, ty), tz);
    float ox = p.x - cx, oy = p.y - cy, oz = z - cz;
    return std::sqrt(dBox * dBox + ox * ox + oy * oy + oz * oz);
}

V3 WhaleBoneField::normal(V2 p, float z) const {
    constexpr float eps = 8.f;
    V3 g{distance({p.x + eps, p.y}, z) - distance({p.x - eps, p.y}, z),
         distance({p.x, p.y + eps}, z) - distance({p.x, p.y - eps}, z),
         distance(p, z + eps) - distance(p, z - eps)};
    float len = std::sqrt(g.x * g.x + g.y * g.y + g.z * g.z);
    return len > 1e-4f ? V3{g.x / len, g.y / len, g.z / len} : V3{0.f, -1.f, 0.f};
}
} // namespace tank
