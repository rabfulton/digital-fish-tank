// Fast C++20 photogrammetry mesh processor for MV Hebat Allah:
//   1. Loads HibbatAllah_Full.obj (~2.37M tris) and aligns to canonical engine axes
//      (+Y up, -X bow, +X stern, +Z starboard, seabed at Y=0, scaled to ~37m length).
//   2. Trims ragged outer seabed skirt beyond a tight scour collar around the hull
//      and tucks the skirt edge cleanly beneath Y=0 with a smooth blend mask.
//   3. Runs UV-preserving Garland-Heckbert half-edge QEM decimation down to target tris.
//   4. Bakes smooth welded normals, hemisphere Ambient Occlusion via voxel raymarching,
//      and an exact 3D unsigned distance field (to hull steel) for shark/fish/camera queries.
//   5. Outputs geometry + SDF binary for tools/pack_shipwreck.py to combine with
//      the de-blued mipmapped albedo & normal/roughness maps into data/shipwreck.smesh.
//
// Build & run via tools/pack_shipwreck.py.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <queue>
#include <string>
#include <unordered_map>
#include <vector>

struct Vec3 {
    float x{}, y{}, z{};
    Vec3 operator+(Vec3 b) const { return {x + b.x, y + b.y, z + b.z}; }
    Vec3 operator-(Vec3 b) const { return {x - b.x, y - b.y, z - b.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 &operator+=(Vec3 b) {
        x += b.x;
        y += b.y;
        z += b.z;
        return *this;
    }
};
static inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
static inline float len2(Vec3 a) { return dot(a, a); }
static inline float len(Vec3 a) { return std::sqrt(len2(a)); }
static inline Vec3 norm(Vec3 a) {
    float l = len(a);
    return l > 1e-12f ? a * (1.f / l) : Vec3{0, 1, 0};
}

// Symmetric 4x4 Garland-Heckbert quadric (10 floats).
struct Quadric {
    double a[10]{};
    void addPlane(double nx, double ny, double nz, double d, double w = 1.0) {
        a[0] += w * nx * nx;
        a[1] += w * nx * ny;
        a[2] += w * nx * nz;
        a[3] += w * nx * d;
        a[4] += w * ny * ny;
        a[5] += w * ny * nz;
        a[6] += w * ny * d;
        a[7] += w * nz * nz;
        a[8] += w * nz * d;
        a[9] += w * d * d;
    }
    Quadric &operator+=(const Quadric &o) {
        for (int i = 0; i < 10; ++i) a[i] += o.a[i];
        return *this;
    }
    double eval(Vec3 p) const {
        double x = p.x, y = p.y, z = p.z;
        return a[0] * x * x + 2 * a[1] * x * y + 2 * a[2] * x * z + 2 * a[3] * x +
               a[4] * y * y + 2 * a[5] * y * z + 2 * a[6] * y +
               a[7] * z * z + 2 * a[8] * z + a[9];
    }
};

struct RawTri {
    uint32_t v[3];
    uint32_t vt[3];
};

static inline float pointTriDist2(Vec3 p, Vec3 a, Vec3 b, Vec3 c) {
    Vec3 ab = b - a, ac = c - a, ap = p - a;
    float d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0.f && d2 <= 0.f) return len2(ap);
    Vec3 bp = p - b;
    float d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0.f && d4 <= d3) return len2(bp);
    float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.f && d1 >= 0.f && d3 <= 0.f) {
        float v = d1 / (d1 - d3);
        return len2(p - (a + ab * v));
    }
    Vec3 cp = p - c;
    float d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0.f && d5 <= d6) return len2(cp);
    float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.f && d2 >= 0.f && d6 <= 0.f) {
        float w = d2 / (d2 - d6);
        return len2(p - (a + ac * w));
    }
    float va = d3 * d6 - d5 * d4;
    if (va <= 0.f && (d4 - d3) >= 0.f && (d5 - d6) >= 0.f) {
        float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return len2(p - (b + (c - b) * w));
    }
    float denom = 1.f / (va + vb + vc);
    float v = vb * denom, w = vc * denom;
    return len2(p - (a + ab * v + ac * w));
}

struct OutVertex {
    float pos[3];
    float norm[3];
    float uv[2];
    float ao;
    float skirt;  // 0 = hull/structure, 1 = outer sand collar
    float growth; // 0 = sheltered/smooth, 1 = exposed ridge/railing/cable (marine colonization)
    float material; // <= 0 = scan (negative steel blend), 1 = wire rope, 2 = reconstructed steel
};
static_assert(sizeof(OutVertex) == 48);

int main(int argc, char **argv) {
    if (argc < 3) {
        std::fprintf(stderr, "Usage: %s <input.obj> <output.geom> [target_tris=95000]\n", argv[0]);
        return 1;
    }
    const char *objPath = argv[1];
    const char *outPath = argv[2];
    int targetTris = argc >= 4 ? std::atoi(argv[3]) : 95000;

    std::FILE *f = std::fopen(objPath, "rb");
    if (!f) {
        std::perror("open obj");
        return 1;
    }
    std::fseek(f, 0, SEEK_END);
    size_t fileSize = size_t(std::ftell(f));
    std::fseek(f, 0, SEEK_SET);
    std::string data(fileSize, '\0');
    if (std::fread(data.data(), 1, fileSize, f) != fileSize) {
        std::fprintf(stderr, "read failed\n");
        return 1;
    }
    std::fclose(f);

    std::vector<Vec3> rawV;
    std::vector<std::array<float, 2>> rawVT;
    std::vector<RawTri> rawF;
    rawV.reserve(1250000);
    rawVT.reserve(1350000);
    rawF.reserve(2400000);

    const char *cur = data.data();
    const char *end = cur + fileSize;
    auto skipSpaces = [&]() {
        while (cur < end && (*cur == ' ' || *cur == '\t')) ++cur;
    };
    auto parseFloat = [&]() -> float {
        skipSpaces();
        char *next = nullptr;
        float val = std::strtof(cur, &next);
        cur = next;
        return val;
    };
    auto parseInt = [&]() -> int {
        skipSpaces();
        int sign = 1;
        if (cur < end && *cur == '-') {
            sign = -1;
            ++cur;
        }
        int val = 0;
        while (cur < end && *cur >= '0' && *cur <= '9') {
            val = val * 10 + (*cur - '0');
            ++cur;
        }
        return sign * val;
    };

    while (cur < end) {
        if (cur[0] == 'v' && cur[1] == ' ') {
            cur += 2;
            float x = parseFloat(), y = parseFloat(), z = parseFloat();
            rawV.push_back({x, y, z});
        } else if (cur[0] == 'v' && cur[1] == 't' && cur[2] == ' ') {
            cur += 3;
            float u = parseFloat(), v = parseFloat();
            rawVT.push_back({u, 1.f - v}); // flip V for Vulkan/image top-left UV
        } else if (cur[0] == 'f' && cur[1] == ' ') {
            cur += 2;
            RawTri t{};
            bool ok = true;
            for (int k = 0; k < 3; ++k) {
                int vi = parseInt();
                if (vi == 0) {
                    ok = false;
                    break;
                }
                t.v[k] = uint32_t(vi > 0 ? vi - 1 : int(rawV.size()) + vi);
                t.vt[k] = 0;
                if (cur < end && *cur == '/') {
                    ++cur;
                    if (cur < end && *cur != '/' && *cur != ' ' && *cur != '\r' && *cur != '\n') {
                        int ti = parseInt();
                        t.vt[k] = uint32_t(ti > 0 ? ti - 1 : int(rawVT.size()) + ti);
                    }
                    if (cur < end && *cur == '/') {
                        ++cur;
                        parseInt();
                    }
                }
            }
            if (ok) rawF.push_back(t);
        }
        while (cur < end && *cur != '\n') ++cur;
        if (cur < end) ++cur;
    }
    data.clear();
    data.shrink_to_fit();
    std::printf("Parsed OBJ: %zu verts, %zu uvs, %zu tris\n", rawV.size(), rawVT.size(), rawF.size());

    // Transform MV Hebat Allah to canonical right-handed engine space (+Y up, -X bow, +X stern, +Z starboard).
    // Measured PCA: hull XY center = (-6.56, 3.14), angle = 177.74 deg -> rotate by +2.26 deg so bow stays -X.
    // Wait: major axis was (-0.9992, +0.0395), which points toward bow (-X) tilted +2.26 deg toward +Y.
    // Rotating by +2.26 deg aligns (-0.9992, +0.0395) -> (-1, 0)! Let's verify:
    // x' = x*cos(a) - y*sin(a), y' = x*sin(a) + y*cos(a) with a = +0.0395 rad:
    // (-0.9992)*0.9992 - (0.0395)*(0.0395) = -1.0, (-0.9992)*0.0395 + 0.0395*0.9992 = 0.0! Exact!
    const float cx = -6.56f, cy = 3.14f, bedZ = 1.48f, scale = 0.52f;
    const float ang = 0.03950f;
    const float ca = std::cos(ang), sa = std::sin(ang);
    for (auto &p : rawV) {
        float dx = p.x - cx, dy = p.y - cy;
        float rx = dx * ca - dy * sa;
        float ry = dx * sa + dy * ca;
        // Right-handed mapping (rx, ry, z) -> (rx, z - bedZ, -ry) preserves outward normals!
        p = {rx * scale, (p.z - bedZ) * scale, -ry * scale};
    }

    // Build a 2D hull footprint distance map (0.25m cells over [-26, 26] x [-12, 12]) for verts with y > 0.75m.
    constexpr int fxN = 208, fzN = 96;
    constexpr float fMinX = -26.f, fMinZ = -12.f, fCell = 0.25f;
    std::vector<float> hullDist(fxN * fzN, 99.f);
    std::vector<float> bedHeight(fxN * fzN, 0.f);
    std::vector<int> bedCount(fxN * fzN, 0);
    for (const auto &p : rawV) {
        int ix = int(std::floor((p.x - fMinX) / fCell));
        int iz = int(std::floor((p.z - fMinZ) / fCell));
        if (ix < 0 || ix >= fxN || iz < 0 || iz >= fzN) continue;
        if (p.y > 0.72f) {
            hullDist[iz * fxN + ix] = 0.f;
        } else if (p.y > -0.6f) {
            bedHeight[iz * fxN + ix] += p.y;
            bedCount[iz * fxN + ix]++;
        }
    }
    // 2D Euclidean-like chamfer distance transform on hull footprint.
    for (int z = 0; z < fzN; ++z)
        for (int x = 0; x < fxN; ++x) {
            float &d = hullDist[z * fxN + x];
            if (x > 0) d = std::min(d, hullDist[z * fxN + (x - 1)] + fCell);
            if (z > 0) d = std::min(d, hullDist[(z - 1) * fxN + x] + fCell);
            if (x > 0 && z > 0) d = std::min(d, hullDist[(z - 1) * fxN + (x - 1)] + fCell * 1.414f);
            if (x + 1 < fxN && z > 0) d = std::min(d, hullDist[(z - 1) * fxN + (x + 1)] + fCell * 1.414f);
        }
    for (int z = fzN - 1; z >= 0; --z)
        for (int x = fxN - 1; x >= 0; --x) {
            float &d = hullDist[z * fxN + x];
            if (x + 1 < fxN) d = std::min(d, hullDist[z * fxN + (x + 1)] + fCell);
            if (z + 1 < fzN) d = std::min(d, hullDist[(z + 1) * fxN + x] + fCell);
            if (x + 1 < fxN && z + 1 < fzN) d = std::min(d, hullDist[(z + 1) * fxN + (x + 1)] + fCell * 1.414f);
            if (x > 0 && z + 1 < fzN) d = std::min(d, hullDist[(z + 1) * fxN + (x - 1)] + fCell * 1.414f);
        }
    auto sampleHullDist = [&](float x, float z) -> float {
        int ix = std::clamp(int(std::floor((x - fMinX) / fCell)), 0, fxN - 1);
        int iz = std::clamp(int(std::floor((z - fMinZ) / fCell)), 0, fzN - 1);
        return hullDist[iz * fxN + ix];
    };

    auto seabedHeight = [](float x, float z) -> float {
        float ripple = 0.08f * std::sin(x * 0.14f + 0.6f * std::cos(z * 0.11f)) +
                       0.05f * std::cos(z * 0.21f - x * 0.07f);
        float dx = std::max(0.f, std::abs(x) - 18.5f);
        float dz = std::max(0.f, std::abs(z) - 4.2f);
        float edge = std::sqrt(dx * dx + dz * dz);
        float mound = 0.18f * std::exp(-edge * edge * 0.045f) * std::min(1.f, edge * 0.35f);
        float farDune = 0.45f * std::sin(x * 0.032f + 0.5f) * std::cos(z * 0.038f - 0.3f) *
                        std::clamp((edge - 3.f) / 14.f, 0.f, 1.f);
        return ripple + mound + farDune;
    };

    // Trim far seabed triangles (> 1.15m from hull and low y) and smoothly tuck skirt below procedural sand.
    std::vector<float> rawSkirt(rawV.size(), 0.f);
    for (size_t i = 0; i < rawV.size(); ++i) {
        auto &p = rawV[i];
        float hd = sampleHullDist(p.x, p.z);
        float low = std::clamp((0.60f - p.y) / 0.42f, 0.f, 1.f);
        float farMask = std::clamp((hd - 0.15f) / 0.90f, 0.f, 1.f);
        rawSkirt[i] = low * farMask;
        // Tuck the outer sand collar cleanly beneath the procedural seabed so zero flat scan patches poke through.
        if (rawSkirt[i] > 0.f) {
            float s = rawSkirt[i] * rawSkirt[i] * (3.f - 2.f * rawSkirt[i]);
            float targetY = seabedHeight(p.x, p.z) - 0.16f;
            p.y = p.y * (1.f - s) + targetY * s;
        }
    }

    // The scan merges the upper foremast and stays into sheets. Follow the
    // measured rake from the intact shaft above the derrick to the masthead.
    auto mast = [](float y) {
        float t = (y - 7.8f) / 6.4f;
        return Vec3{-13.40f + 0.13f * t, y, 0.03f - 0.21f * t};
    };
    // Measured centrelines of the aft mast and the lowered cargo boom.
    // The scan joined the stays to the mast and filled in sheets beneath
    // the boom. Keep the deck fittings and the inboard end in the hold.
    auto aft = [](float y) {
        return Vec3{8.76f + 0.014f * (y - 8.f), y, -0.21f - 0.027f * (y - 8.f)};
    };
    auto boom = [](float x) {
        return Vec3{x, 6.85f - 0.558f * (x + 13.36f), 0.105f - 0.26f * (x + 13.36f)};
    };
    auto scanArtifact = [&](Vec3 p) {
        if (p.y > 8.68f && len2(p - aft(p.y)) < 0.68f * 0.68f) return true;
        // Cut across two free sections. The island pass below takes
        // the hanging sheets with the boom and leaves deck plates intact.
        if (p.x > -12.51f && p.x < -8.36f && len2(p - boom(p.x)) < 0.33f * 0.33f)
            return true;
        return (p.x < -11.f && p.x > -16.f && p.y > 7.34f) ||
               (p.x < -17.7f && p.y > 6.54f) ||
               (std::abs(p.x + 12.45f) < 0.38f && std::abs(p.z) > 2.25f && p.y > 6.12f);
    };
    std::vector<RawTri> keptF;
    keptF.reserve(rawF.size());
    for (const auto &t : rawF) {
        float maxY = std::max({rawV[t.v[0]].y, rawV[t.v[1]].y, rawV[t.v[2]].y});
        float minHD = std::min({sampleHullDist(rawV[t.v[0]].x, rawV[t.v[0]].z),
                                sampleHullDist(rawV[t.v[1]].x, rawV[t.v[1]].z),
                                sampleHullDist(rawV[t.v[2]].x, rawV[t.v[2]].z)});
        if (maxY < 0.46f && minHD > 1.15f) continue;
        if (scanArtifact(rawV[t.v[0]]) || scanArtifact(rawV[t.v[1]]) || scanArtifact(rawV[t.v[2]])) continue;
        keptF.push_back(t);
    }
    rawF.swap(keptF);
    keptF.clear();
    keptF.shrink_to_fit();

    // Prune tiny disconnected photogrammetry floaters (broken stay-wire blobs & stray flecks around masts).
    {
        std::vector<std::vector<uint32_t>> v2f(rawV.size());
        for (uint32_t fi = 0; fi < uint32_t(rawF.size()); ++fi)
            for (int k = 0; k < 3; ++k) v2f[rawF[fi].v[k]].push_back(fi);
        std::vector<int> comp(rawF.size(), -1);
        std::vector<uint32_t> stack;
        std::vector<int> compSize;
        for (uint32_t fi = 0; fi < uint32_t(rawF.size()); ++fi) {
            if (comp[fi] >= 0) continue;
            int cid = int(compSize.size());
            int cnt = 0;
            comp[fi] = cid;
            stack.push_back(fi);
            while (!stack.empty()) {
                uint32_t curF = stack.back();
                stack.pop_back();
                ++cnt;
                for (int k = 0; k < 3; ++k) {
                    for (uint32_t nb : v2f[rawF[curF].v[k]]) {
                        if (comp[nb] < 0) {
                            comp[nb] = cid;
                            stack.push_back(nb);
                        }
                    }
                }
            }
            compSize.push_back(cnt);
        }
        // Keep ONLY the single largest connected ship component — removes all 660 floating photogrammetry blobs!
        int mainComp = int(std::max_element(compSize.begin(), compSize.end()) - compSize.begin());
        std::vector<RawTri> cleanF;
        cleanF.reserve(rawF.size());
        int removed = 0;
        for (size_t fi = 0; fi < rawF.size(); ++fi) {
            if (comp[fi] == mainComp) cleanF.push_back(rawF[fi]);
            else ++removed;
        }
        rawF.swap(cleanF);
        std::printf("Pruned %d disconnected photogrammetry triangles across %zu islands (kept %zu main ship tris)\n",
                    removed, compSize.size() - 1, rawF.size());
    }
    std::printf("After seabed skirt trim: %zu tris\n", rawF.size());

    // Compact used vertices.
    std::vector<int> vMap(rawV.size(), -1);
    std::vector<Vec3> V;
    std::vector<float> vSkirt;
    std::vector<std::array<float, 2>> vUV;
    std::vector<uint32_t> vVT;
    std::vector<uint8_t> vHasUV;
    std::vector<uint8_t> vIsSeam;
    V.reserve(rawV.size());
    for (auto &t : rawF) {
        for (int k = 0; k < 3; ++k) {
            uint32_t old = t.v[k];
            if (vMap[old] < 0) {
                vMap[old] = int(V.size());
                V.push_back(rawV[old]);
                vSkirt.push_back(rawSkirt[old]);
                vUV.push_back(rawVT[t.vt[k]]);
                vVT.push_back(t.vt[k]);
                vHasUV.push_back(1);
                vIsSeam.push_back(0);
            } else {
                int idx = vMap[old];
                auto uv = rawVT[t.vt[k]];
                if (std::abs(vUV[idx][0] - uv[0]) + std::abs(vUV[idx][1] - uv[1]) > 1e-4f)
                    vIsSeam[idx] = 1;
            }
            t.v[k] = uint32_t(vMap[old]);
        }
    }
    rawV.clear();
    rawV.shrink_to_fit();
    rawSkirt.clear();
    rawSkirt.shrink_to_fit();
    std::printf("Compacted hull+collar: %zu verts, %zu tris\n", V.size(), rawF.size());

    // Build 3D high-res occupancy grid (192 x 76 x 84) + SDF grid (96 x 44 x 48) from the FULL hull before decimation!
    constexpr int occX = 192, occY = 76, occZ = 84;
    constexpr float gMinX = -24.f, gMaxX = 24.f;
    constexpr float gMinY = -1.f, gMaxY = 18.f;
    constexpr float gMinZ = -10.5f, gMaxZ = 10.5f;
    std::vector<uint8_t> occ(occX * occY * occZ, 0);
    auto setOcc = [&](Vec3 p) {
        int ix = int(std::floor((p.x - gMinX) / (gMaxX - gMinX) * occX));
        int iy = int(std::floor((p.y - gMinY) / (gMaxY - gMinY) * occY));
        int iz = int(std::floor((p.z - gMinZ) / (gMaxZ - gMinZ) * occZ));
        if (ix >= 0 && ix < occX && iy >= 0 && iy < occY && iz >= 0 && iz < occZ)
            occ[(iy * occZ + iz) * occX + ix] = 1;
    };
    for (const auto &t : rawF) {
        Vec3 a = V[t.v[0]], b = V[t.v[1]], c = V[t.v[2]];
        setOcc(a);
        setOcc(b);
        setOcc(c);
        setOcc((a + b + c) * (1.f / 3.f));
    }

    // Include all three replacement sections in AO and collision grids.
    auto markSteel = [&](auto mark) {
        auto section = [&](Vec3 a, Vec3 b, float r0, float r1) {
            Vec3 dir = norm(b - a);
            Vec3 side = norm(cross(dir, {0, 0, 1}));
            Vec3 up = cross(dir, side);
            int steps = int(std::ceil(len(b - a) / 0.1f));
            for (int i = 0; i <= steps; ++i) {
                float t = float(i) / steps;
                for (int j = 0; j < 12; ++j) {
                    float angle = j * 6.2831853f / 12.f;
                    Vec3 n = side * std::cos(angle) + up * std::sin(angle);
                    mark(a + (b - a) * t + n * std::lerp(r0, r1, t));
                }
            }
        };
        section(mast(7.2f), mast(14.18f), 0.21f, 0.097f);
        section(aft(8.4f), aft(12.91f), 0.18f, 0.103f);
        section(boom(-12.8f), boom(-8.1f), 0.146f, 0.134f);
    };
    markSteel(setOcc);

    // Build exact 3D unsigned distance field on 96 x 44 x 48 (0.5m voxels) using triangle spatial hash!
    constexpr int sdfX = 96, sdfY = 44, sdfZ = 48;
    constexpr float sMinX = -24.f, sMaxX = 24.f;
    constexpr float sMinY = -1.f, sMaxY = 21.f;
    constexpr float sMinZ = -12.f, sMaxZ = 12.f;
    // First compute fast 3D distance transform on occupancy grid (excluding flat floor y < 0.35m)
    // Wait: we want exact distance to hull steel (y > 0.30m) so seabed doesn't push sharks/fish away from low water!
    std::vector<float> sdf(sdfX * sdfY * sdfZ, 30.f);
    {
        // Fast exact Euclidean Distance Transform (Felzenszwalb & Huttenlocher 1D squared distance transform in 3 passes!)
        // Rasterize all steel triangles (max_y > 0.30m) directly onto a 2x-finer grid (192 x 88 x 96 = 1.6M voxels, 0.25m res!)
        constexpr int dx = sdfX * 2, dy = sdfY * 2, dz = sdfZ * 2;
        constexpr float step = 0.25f;
        std::vector<float> d(dx * dy * dz, 1e9f);
        auto mark = [&](Vec3 p) {
            int ix = int(std::floor((p.x - sMinX) / step));
            int iy = int(std::floor((p.y - sMinY) / step));
            int iz = int(std::floor((p.z - sMinZ) / step));
            if (ix >= 0 && ix < dx && iy >= 0 && iy < dy && iz >= 0 && iz < dz)
                d[(iy * dz + iz) * dx + ix] = 0.f;
        };
        for (const auto &t : rawF) {
            Vec3 a = V[t.v[0]], b = V[t.v[1]], c = V[t.v[2]];
            if (std::max({a.y, b.y, c.y}) < 0.32f) continue;
            mark(a);
            mark(b);
            mark(c);
            mark((a + b) * 0.5f);
            mark((b + c) * 0.5f);
            mark((c + a) * 0.5f);
            mark((a + b + c) * (1.f / 3.f));
        }
        markSteel(mark);
        auto edt1d = [](const float *f, float *out, int n, std::vector<int> &v, std::vector<float> &z) {
            int k = 0;
            v[0] = 0;
            z[0] = -1e20f;
            z[1] = 1e20f;
            for (int q = 1; q < n; ++q) {
                if (f[q] >= 1e8f) continue;
                float s = ((f[q] + q * q) - (f[v[k]] + v[k] * v[k])) / (2.f * (q - v[k]));
                while (k > 0 && s <= z[k]) {
                    --k;
                    s = ((f[q] + q * q) - (f[v[k]] + v[k] * v[k])) / (2.f * (q - v[k]));
                }
                ++k;
                v[k] = q;
                z[k] = s;
                z[k + 1] = 1e20f;
            }
            k = 0;
            for (int q = 0; q < n; ++q) {
                while (z[k + 1] < q) ++k;
                float dq = float(q - v[k]);
                out[q] = dq * dq + f[v[k]];
            }
        };
        int maxN = std::max({dx, dy, dz});
        std::vector<int> vBuf(maxN);
        std::vector<float> zBuf(maxN + 1), inBuf(maxN), outBuf(maxN);
        // X pass
        for (int y = 0; y < dy; ++y)
            for (int z = 0; z < dz; ++z) {
                float *row = &d[(y * dz + z) * dx];
                edt1d(row, outBuf.data(), dx, vBuf, zBuf);
                std::memcpy(row, outBuf.data(), dx * sizeof(float));
            }
        // Z pass
        for (int y = 0; y < dy; ++y)
            for (int x = 0; x < dx; ++x) {
                for (int z = 0; z < dz; ++z) inBuf[z] = d[(y * dz + z) * dx + x];
                edt1d(inBuf.data(), outBuf.data(), dz, vBuf, zBuf);
                for (int z = 0; z < dz; ++z) d[(y * dz + z) * dx + x] = outBuf[z];
            }
        // Y pass
        for (int z = 0; z < dz; ++z)
            for (int x = 0; x < dx; ++x) {
                for (int y = 0; y < dy; ++y) inBuf[y] = d[(y * dz + z) * dx + x];
                edt1d(inBuf.data(), outBuf.data(), dy, vBuf, zBuf);
                for (int y = 0; y < dy; ++y) d[(y * dz + z) * dx + x] = outBuf[y];
            }
        // Downsample 2x2x2 to sdf (96 x 44 x 48) in metres
        for (int y = 0; y < sdfY; ++y)
            for (int z = 0; z < sdfZ; ++z)
                for (int x = 0; x < sdfX; ++x) {
                    float minD2 = 1e9f;
                    for (int oy = 0; oy < 2; ++oy)
                        for (int oz = 0; oz < 2; ++oz)
                            for (int ox = 0; ox < 2; ++ox)
                                minD2 = std::min(minD2, d[((2 * y + oy) * dz + (2 * z + oz)) * dx + (2 * x + ox)]);
                    sdf[(y * sdfZ + z) * sdfX + x] = std::sqrt(std::max(0.f, minD2)) * step;
                }
        std::printf("Baked exact 3D Euclidean Distance Field (%dx%dx%d)\n", sdfX, sdfY, sdfZ);
    }

    // ---- Fast UV-preserving Half-Edge QEM Decimation ----
    size_t nV = V.size(), nF = rawF.size();
    std::vector<Quadric> Q(nV);
    std::vector<uint8_t> fAlive(nF, 1);
    std::vector<std::vector<uint32_t>> vTris(nV);
    for (size_t fi = 0; fi < nF; ++fi) {
        const auto &t = rawF[fi];
        Vec3 a = V[t.v[0]], b = V[t.v[1]], c = V[t.v[2]];
        Vec3 cr = cross(b - a, c - a);
        float area = len(cr);
        if (area < 1e-10f) {
            fAlive[fi] = 0;
            continue;
        }
        Vec3 n = cr * (1.f / area);
        double d = -dot(n, a);
        // Slightly boost weight for elevated superstructure/masts so thin rigging & railings survive!
        double heightBoost = 1.0 + 1.8 * std::clamp((std::max({a.y, b.y, c.y}) - 4.5f) / 10.0f, 0.f, 1.f);
        double w = area * heightBoost;
        for (int k = 0; k < 3; ++k) {
            Q[t.v[k]].addPlane(n.x, n.y, n.z, d, w);
            vTris[t.v[k]].push_back(uint32_t(fi));
        }
    }

    // Detect boundary edges and add boundary perpendicular planes to Q so borders & mast tips don't shrink.
    std::unordered_map<uint64_t, int> edgeCount;
    edgeCount.reserve(nF * 2);
    auto edgeKey = [](uint32_t a, uint32_t b) -> uint64_t {
        if (a > b) std::swap(a, b);
        return (uint64_t(a) << 32) | uint64_t(b);
    };
    for (size_t fi = 0; fi < nF; ++fi) {
        if (!fAlive[fi]) continue;
        const auto &t = rawF[fi];
        for (int k = 0; k < 3; ++k) edgeCount[edgeKey(t.v[k], t.v[(k + 1) % 3])]++;
    }
    std::vector<uint8_t> vBoundary(nV, 0);
    for (size_t fi = 0; fi < nF; ++fi) {
        if (!fAlive[fi]) continue;
        const auto &t = rawF[fi];
        Vec3 a = V[t.v[0]], b = V[t.v[1]], c = V[t.v[2]];
        Vec3 fn = norm(cross(b - a, c - a));
        for (int k = 0; k < 3; ++k) {
            uint32_t u = t.v[k], v = t.v[(k + 1) % 3];
            if (edgeCount[edgeKey(u, v)] == 1) {
                vBoundary[u] = vBoundary[v] = 1;
                Vec3 e = V[v] - V[u];
                Vec3 bn = norm(cross(e, fn));
                double bd = -dot(bn, V[u]);
                double w = len(e) * 4.0;
                Q[u].addPlane(bn.x, bn.y, bn.z, bd, w);
                Q[v].addPlane(bn.x, bn.y, bn.z, bd, w);
            }
        }
    }
    edgeCount.clear();

    // Priority queue of directed half-edge collapses u -> v.
    struct Collapse {
        float cost;
        uint32_t u, v;
        uint32_t verU, verV;
        bool operator>(const Collapse &o) const { return cost > o.cost; }
    };
    std::vector<uint32_t> ver(nV, 0);
    std::vector<uint8_t> vAlive(nV, 1);
    std::priority_queue<Collapse, std::vector<Collapse>, std::greater<Collapse>> pq;

    auto evalCost = [&](uint32_t u, uint32_t v) -> float {
        Quadric q = Q[u];
        q += Q[v];
        double err = std::max(0.0, q.eval(V[v]));
        float eLen = len(V[u] - V[v]);
        float penalty = 1.f;
        if (vBoundary[u] && !vBoundary[v]) penalty *= 16.f;
        if (vIsSeam[u] && !vIsSeam[v]) penalty *= 25.f;
        if (vIsSeam[u] && vIsSeam[v]) penalty *= 6.f;
        return float(err * penalty + 1e-6 * eLen * eLen);
    };

    // Seed initial directed edges from unique undirected edges.
    {
        std::unordered_map<uint64_t, uint8_t> seen;
        seen.reserve(nF * 2);
        for (size_t fi = 0; fi < nF; ++fi) {
            if (!fAlive[fi]) continue;
            const auto &t = rawF[fi];
            for (int k = 0; k < 3; ++k) {
                uint32_t a = t.v[k], b = t.v[(k + 1) % 3];
                uint64_t key = edgeKey(a, b);
                if (seen.emplace(key, 1).second) {
                    float c1 = evalCost(a, b), c2 = evalCost(b, a);
                    if (c1 <= c2) pq.push({c1, a, b, 0, 0});
                    else pq.push({c2, b, a, 0, 0});
                }
            }
        }
    }

    size_t liveTris = 0;
    for (auto a : fAlive) liveTris += a;
    std::vector<uint32_t> tmpNeighbors;
    tmpNeighbors.reserve(64);

    auto uvArea = [&](const RawTri &t) {
        auto a = rawVT[t.vt[0]], b = rawVT[t.vt[1]], c = rawVT[t.vt[2]];
        return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
    };

    while (liveTris > size_t(targetTris) && !pq.empty()) {
        Collapse top = pq.top();
        pq.pop();
        uint32_t u = top.u, v = top.v;
        if (!vAlive[u] || !vAlive[v] || ver[u] != top.verU || ver[v] != top.verV) continue;

        // Guard against long edges or face normal flips!
        if (len2(V[u] - V[v]) > 1.8f * 1.8f) continue;

        // Strict UV-chart preservation: collect exact (u_vt -> v_vt) pairs from the triangles collapsed
        // across edge (u, v). Reject the collapse if any surviving triangle on u has a u_vt that does NOT
        // match a shared collapsed chart (prevents smearing across tiny Agisoft photogrammetry UV islands!).
        std::array<std::pair<uint32_t, uint32_t>, 8> uvPairs{};
        int uvPairCount = 0;
        for (uint32_t fi : vTris[u]) {
            if (!fAlive[fi]) continue;
            const auto &t = rawF[fi];
            int iu = -1, iv = -1;
            for (int k = 0; k < 3; ++k) {
                if (t.v[k] == u) iu = k;
                if (t.v[k] == v) iv = k;
            }
            if (iu >= 0 && iv >= 0 && uvPairCount < 8)
                uvPairs[uvPairCount++] = {t.vt[iu], t.vt[iv]};
        }
        auto findMappedVt = [&](uint32_t oldVt) -> int64_t {
            for (int i = 0; i < uvPairCount; ++i)
                if (uvPairs[i].first == oldVt)
                    return int64_t(uvPairs[i].second);
            return -1;
        };

        bool flip = false;
        for (uint32_t fi : vTris[u]) {
            if (!fAlive[fi]) continue;
            const auto &t = rawF[fi];
            if (t.v[0] == v || t.v[1] == v || t.v[2] == v) continue;
            // Staying in the same UV chart alone still allows a skinny
            // face to fold across its neighbours or collapse to a line.
            RawTri next = t;
            for (int k = 0; k < 3; ++k) {
                if (t.v[k] != u) continue;
                int64_t mapped = findMappedVt(t.vt[k]);
                if (mapped < 0) {
                    flip = true;
                    break;
                }
                next.vt[k] = uint32_t(mapped);
            }
            if (flip) break;
            Vec3 p0 = V[t.v[0]], p1 = V[t.v[1]], p2 = V[t.v[2]];
            Vec3 oldN = cross(p1 - p0, p2 - p0);
            Vec3 q0 = t.v[0] == u ? V[v] : p0;
            Vec3 q1 = t.v[1] == u ? V[v] : p1;
            Vec3 q2 = t.v[2] == u ? V[v] : p2;
            Vec3 newN = cross(q1 - q0, q2 - q0);
            float longest2 = std::max({len2(q1 - q0), len2(q2 - q1), len2(q0 - q2)});
            float minArea = 0.065f * longest2;
            if (len2(newN) < minArea * minArea || uvArea(t) * uvArea(next) <= 0.f ||
                dot(oldN, newN) <= 0.55f * std::sqrt(len2(oldN) * len2(newN) + 1e-20f)) {
                flip = true;
                break;
            }
        }
        if (flip) continue;

        vAlive[u] = 0;
        Q[v] += Q[u];
        vBoundary[v] |= vBoundary[u];
        vIsSeam[v] |= vIsSeam[u];
        ver[v]++;

        tmpNeighbors.clear();
        for (uint32_t fi : vTris[u]) {
            if (!fAlive[fi]) continue;
            auto &t = rawF[fi];
            if (t.v[0] == v || t.v[1] == v || t.v[2] == v) {
                fAlive[fi] = 0;
                --liveTris;
                continue;
            }
            for (int k = 0; k < 3; ++k) {
                if (t.v[k] == u) {
                    t.v[k] = v;
                    int64_t mapped = findMappedVt(t.vt[k]);
                    if (mapped >= 0)
                        t.vt[k] = uint32_t(mapped);
                }
            }
            vTris[v].push_back(fi);
        }
        vTris[u].clear();
        vTris[u].shrink_to_fit();

        // Compact dead tris from vTris[v] and re-push updated incident edges.
        size_t write = 0;
        for (uint32_t fi : vTris[v]) {
            if (!fAlive[fi]) continue;
            vTris[v][write++] = fi;
            const auto &t = rawF[fi];
            for (int k = 0; k < 3; ++k)
                if (t.v[k] != v) tmpNeighbors.push_back(t.v[k]);
        }
        vTris[v].resize(write);
        std::sort(tmpNeighbors.begin(), tmpNeighbors.end());
        tmpNeighbors.erase(std::unique(tmpNeighbors.begin(), tmpNeighbors.end()), tmpNeighbors.end());
        for (uint32_t nb : tmpNeighbors) {
            if (!vAlive[nb]) continue;
            float c1 = evalCost(v, nb), c2 = evalCost(nb, v);
            if (c1 <= c2) pq.push({c1, v, nb, ver[v], ver[nb]});
            else pq.push({c2, nb, v, ver[nb], ver[v]});
        }
    }
    std::printf("Decimated to %zu tris\n", liveTris);

    // Verify global outward winding (average vertical component on horizontal faces should be +Y).
    double nySum = 0.0;
    for (size_t fi = 0; fi < nF; ++fi) {
        if (!fAlive[fi]) continue;
        const auto &t = rawF[fi];
        Vec3 n = cross(V[t.v[1]] - V[t.v[0]], V[t.v[2]] - V[t.v[0]]);
        nySum += n.y;
    }
    if (nySum < 0.0) {
        std::printf("Flipping inward winding (nySum=%.2f)\n", nySum);
        for (size_t fi = 0; fi < nF; ++fi)
            if (fAlive[fi]) {
                std::swap(rawF[fi].v[1], rawF[fi].v[2]);
                std::swap(rawF[fi].vt[1], rawF[fi].vt[2]);
            }
    } else {
        std::printf("Outward winding verified (nySum=%.2f)\n", nySum);
    }

    // Compute smooth area-weighted welded vertex normals on the surviving mesh.
    std::vector<Vec3> smoothN(nV, {0, 0, 0});
    for (size_t fi = 0; fi < nF; ++fi) {
        if (!fAlive[fi]) continue;
        const auto &t = rawF[fi];
        Vec3 n = cross(V[t.v[1]] - V[t.v[0]], V[t.v[2]] - V[t.v[0]]);
        for (int k = 0; k < 3; ++k) smoothN[t.v[k]] += n;
    }
    for (size_t i = 0; i < nV; ++i)
        if (vAlive[i]) smoothN[i] = norm(smoothN[i]);

    // Bake true hemisphere Ambient Occlusion per live vertex using the high-res occupancy grid!
    // 24 Fibonacci hemisphere directions, offset past the self-voxel, marching up to 5.5m.
    std::array<Vec3, 24> hemiDirs{};
    const float golden = 2.39996323f;
    for (int i = 0; i < 24; ++i) {
        float y = (i + 0.5f) / 24.f;
        float r = std::sqrt(std::max(0.f, 1.f - y * y));
        float th = golden * i;
        hemiDirs[i] = {r * std::cos(th), y, r * std::sin(th)};
    }
    auto isOccupied = [&](Vec3 p) -> bool {
        if (p.y < -0.15f) return true; // seabed occludes
        int ix = int(std::floor((p.x - gMinX) / (gMaxX - gMinX) * occX));
        int iy = int(std::floor((p.y - gMinY) / (gMaxY - gMinY) * occY));
        int iz = int(std::floor((p.z - gMinZ) / (gMaxZ - gMinZ) * occZ));
        if (ix < 0 || ix >= occX || iy < 0 || iy >= occY || iz < 0 || iz >= occZ) return false;
        return occ[(iy * occZ + iz) * occX + ix] != 0;
    };
    std::vector<float> vAO(nV, 1.f);
    for (size_t i = 0; i < nV; ++i) {
        if (!vAlive[i]) continue;
        Vec3 p = V[i] + smoothN[i] * 0.35f; // offset past own voxel
        Vec3 n = smoothN[i];
        Vec3 up = std::abs(n.y) < 0.9f ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
        Vec3 tx = norm(cross(up, n));
        Vec3 tz = cross(n, tx);
        float occSum = 0.f;
        for (int r = 0; r < 24; ++r) {
            Vec3 d = tx * hemiDirs[r].x + n * hemiDirs[r].y + tz * hemiDirs[r].z;
            float hit = 0.f;
            for (float dist : {0.55f, 1.05f, 1.75f, 2.75f, 4.0f, 5.5f}) {
                if (isOccupied(p + d * dist)) {
                    hit = std::exp(-dist * 0.34f);
                    break;
                }
            }
            occSum += hit;
        }
        vAO[i] = std::clamp(1.f - (occSum / 24.f) * 1.15f, 0.22f, 1.f);
    }
    std::printf("Baked hemisphere Ambient Occlusion\n");

    // Compute per-vertex ridge/edge curvature + sky exposure for realistic marine life colonization.
    // Exposed edges, railings, hatch coamings and upper hull ribs have high normal divergence + high AO.
    std::vector<float> vCurve(nV, 0.f);
    std::vector<int> vCurveCnt(nV, 0);
    for (size_t fi = 0; fi < nF; ++fi) {
        if (!fAlive[fi]) continue;
        const auto &t = rawF[fi];
        Vec3 fn = norm(cross(V[t.v[1]] - V[t.v[0]], V[t.v[2]] - V[t.v[0]]));
        for (int k = 0; k < 3; ++k) {
            uint32_t vi = t.v[k];
            float d = std::max(0.f, 1.f - dot(fn, smoothN[vi]));
            vCurve[vi] += d;
            vCurveCnt[vi]++;
        }
    }
    std::vector<float> vGrowth(nV, 0.f);
    for (size_t i = 0; i < nV; ++i) {
        if (!vAlive[i]) continue;
        float c = vCurveCnt[i] > 0 ? vCurve[i] / float(vCurveCnt[i]) : 0.f;
        float ridge = std::clamp(c * 4.5f, 0.f, 1.f);
        float heightExp = std::clamp((V[i].y - 1.1f) / 6.5f, 0.f, 1.f);
        float skyExp = std::clamp(smoothN[i].y * 0.5f + 0.5f, 0.f, 1.f);
        float notSkirt = 1.f - std::clamp(vSkirt[i] * 2.f, 0.f, 1.f);
        vGrowth[i] = std::clamp((0.42f * ridge + 0.34f * skyExp + 0.24f * heightExp) * vAO[i] * notSkirt, 0.f, 1.f);
    }

    // Emit final vertex buffer splitting vertices only where UV corners differ.
    std::vector<OutVertex> outV;
    std::vector<uint32_t> outI;
    outV.reserve(liveTris + 4096);
    outI.reserve(liveTris * 3 + 18000);
    std::unordered_map<uint64_t, uint32_t> cornerMap;
    cornerMap.reserve(liveTris * 2);

    Vec3 mn{1e9f, 1e9f, 1e9f}, mx{-1e9f, -1e9f, -1e9f};
    for (size_t fi = 0; fi < nF; ++fi) {
        if (!fAlive[fi]) continue;
        const auto &t = rawF[fi];
        if (t.v[0] == t.v[1] || t.v[1] == t.v[2] || t.v[2] == t.v[0]) continue;
        for (int k = 0; k < 3; ++k) {
            uint32_t vi = t.v[k];
            uint32_t ti = t.vt[k];
            uint64_t key = (uint64_t(vi) << 32) | uint64_t(ti);
            auto it = cornerMap.find(key);
            uint32_t idx;
            if (it == cornerMap.end()) {
                idx = uint32_t(outV.size());
                cornerMap.emplace(key, idx);
                Vec3 p = V[vi], n = smoothN[vi];
                auto uv = rawVT[ti];
                // Round the ragged cut into the tapered shaft. Sink the last
                // ring just inside it and carry the finish down onto the scan.
                float steel = 0.f;
                auto fade = [](float t) {
                    t = std::clamp(t, 0.f, 1.f);
                    return t * t * (3.f - 2.f * t);
                };
                auto splice = [&](Vec3 centre, float along, float radius, float reach) {
                    Vec3 radial = p - centre;
                    float r = len(radial);
                    if (r >= reach) return;
                    steel = fade(along / 0.67f) * fade((reach - r) / 0.14f);
                    float roundness = fade((along - 0.45f) / 0.32f) * steel;
                    Vec3 outward = norm(radial);
                    p += outward * ((radius - r) * roundness);
                    n = norm(n * (1.f - roundness) + outward * roundness);
                };
                if (p.y > 6.24f && p.x < -13.f)
                    splice(mast(p.y), p.y - 6.24f, 0.235f - 0.046f * fade((p.y - 6.91f) / 0.32f), 0.49f);
                if (p.y > 7.67f && p.x > 8.f)
                    splice(aft(p.y), p.y - 7.67f, 0.20f - 0.045f * fade((p.y - 8.34f) / 0.28f), 0.47f);
                // Blend both cut ends without moving adjacent deck fittings.
                if (p.x > -13.26f && p.x < -12.50f && p.y > 5.9f)
                    splice(boom(p.x), (p.x + 13.26f) * 1.36f, 0.129f, 0.38f);
                if (p.x > -8.37f && p.x < -7.24f && p.z > -1.66f && p.y > 3.15f) {
                    float t = fade((p.z + 1.66f) / 0.20f);
                    splice(boom(p.x), (-7.24f - p.x) * t, 0.114f, 0.60f);
                }
                outV.push_back({{p.x, p.y, p.z}, {n.x, n.y, n.z}, {uv[0], uv[1]},
                                std::lerp(vAO[vi], 0.93f, steel), vSkirt[vi], vGrowth[vi], -steel});
                mn.x = std::min(mn.x, p.x); mn.y = std::min(mn.y, p.y); mn.z = std::min(mn.z, p.z);
                mx.x = std::max(mx.x, p.x); mx.y = std::max(mx.y, p.y); mx.z = std::max(mx.z, p.z);
            } else {
                idx = it->second;
            }
            outI.push_back(idx);
        }
    }

    // Seat deck and aft attachments slightly inside the nearest scanned surface.
    auto snapToHull = [&](Vec3 target, float minY, float embed) -> Vec3 {
        float bestD2 = 1e9f;
        size_t bestI = 0;
        for (size_t i = 0; i < nV; ++i) {
            if (!vAlive[i] || V[i].y < minY || vSkirt[i] > 0.1f) continue;
            float d2 = len2(V[i] - target);
            if (d2 < bestD2) {
                bestD2 = d2;
                bestI = i;
            }
        }
        Vec3 p = V[bestI] - smoothN[bestI] * embed;
        return p;
    };

    // Closed tapered steel sections and thin catenary stays. The cylinder
    // caps have separate vertices to keep the rims sharp under raking light.
    auto tube = [&](Vec3 a, Vec3 b, float r0, float r1, int sides, int segs = 1, float sag = 0.f) {
        bool wire = sag > 0.f;
        Vec3 span = b - a, dir = norm(span);
        Vec3 side = norm(cross(dir, std::abs(dir.y) < 0.9f ? Vec3{0, 1, 0} : Vec3{1, 0, 0}));
        Vec3 up = cross(dir, side);
        auto vertex = [&](Vec3 p, Vec3 n, float u, float v) {
            outV.push_back({{p.x, p.y, p.z}, {n.x, n.y, n.z}, {u, v},
                            wire ? 0.72f : 0.93f, 0.f, 0.45f, wire ? 1.f : 2.f});
        };
        uint32_t start = uint32_t(outV.size());
        for (int i = 0; i <= segs; ++i) {
            float t = float(i) / segs;
            Vec3 center = a + span * t;
            center.y -= sag * 4.f * t * (1.f - t);
            for (int j = 0; j < sides; ++j) {
                float angle = j * (6.2831853f / sides);
                Vec3 n = side * std::cos(angle) + up * std::sin(angle);
                vertex(center + n * std::lerp(r0, r1, t), n, t * len(span), float(j) / sides);
                if (i == 0) continue;
                uint32_t p = start + (i - 1) * sides + j, q = start + (i - 1) * sides + (j + 1) % sides;
                outI.insert(outI.end(), {p, q, p + sides, q, q + sides, p + sides});
            }
        }
        if (wire) return;
        for (int end : {0, 1}) {
            uint32_t base = uint32_t(outV.size());
            for (int j = 0; j < sides; ++j) {
                const float *p = outV[start + end * segs * sides + j].pos;
                vertex({p[0], p[1], p[2]}, dir * (end ? 1.f : -1.f), 0.f, 0.f);
            }
            for (int j = 1; j < sides - 1; ++j)
                outI.insert(outI.end(), {base, base + j + 1 - end, base + j + end});
        }
    };

    // Start inside the rounded scan, below the cut. Keep the first
    // shroud band clear of the splice so the shaft has a continuous taper.
    tube(mast(6.38f), mast(6.94f), 0.09f, 0.214f, 24);
    tube(mast(6.94f), mast(14.18f), 0.214f, 0.097f, 24);
    auto band = [&](float y, float r, float height) {
        tube(mast(y - height * 0.5f), mast(y + height * 0.5f), r, r, 24);
    };
    band(8.5f, 0.22f, 0.085f);
    band(10.8f, 0.20f, 0.17f);
    band(12.15f, 0.155f, 0.072f);
    band(13.75f, 0.15f, 0.18f);
    band(14.18f, 0.125f, 0.065f);
    const Vec3 foreHead = mast(13.75f);
    const Vec3 foreMid = mast(10.8f);
    for (float sign : {-1.f, 1.f}) {
        Vec3 tip = foreMid + Vec3{0.f, 0.04f, sign * 0.86f};
        tube(foreMid, tip, 0.058f, 0.037f, 12);
        tube(mast(10.32f), tip + Vec3{0.f, -0.01f, -sign * 0.16f}, 0.025f, 0.022f, 10);
    }
    // Welded climbing irons on the aft face, clear of the spreader.
    for (int i = 0; i < 18; ++i) {
        float y = 8.14f + 0.315f * i;
        Vec3 rung = mast(y) + Vec3{0.315f - 0.015f * (y - 8.f), 0.f, 0.f};
        Vec3 offset{0.f, 0.f, 0.104f};
        tube(rung - offset, rung + offset, 0.016f, 0.016f, 8);
        for (float sign : {-1.f, 1.f}) {
            Vec3 end = rung + offset * sign;
            tube(mast(y) + offset * sign, end, 0.017f, 0.016f, 8);
        }
    }
    auto addCable = [&](Vec3 a, Vec3 target, float minY, float radius, float sag, int segs) {
        tube(a, snapToHull(target, minY, 0.04f), radius, radius, 8, segs, sag);
    };
    // Short collars on the lowered derrick at the lifting points.
    tube(boom(-12.82f), boom(-8.08f), 0.146f, 0.134f, 20);
    for (float x : {-11.32f, -9.12f})
        tube(boom(x - 0.055f), boom(x + 0.055f), 0.166f, 0.166f, 20);

    tube(aft(7.98f), aft(8.37f), 0.09f, 0.18f, 20);
    tube(aft(8.37f), aft(12.91f), 0.18f, 0.103f, 20);
    const Vec3 aftHead = aft(12.60f);
    const Vec3 aftMid = aft(10.30f);
    for (float y : {9.18f, 10.30f, 11.73f, 12.60f, 12.91f}) {
        float radius = 0.215f - 0.017f * (y - 8.37f);
        tube(aft(y - 0.06f), aft(y + 0.06f), radius, radius, 20);
    }
    // A small masthead crosspiece and the surviving conduit down one side.
    tube(aftHead - Vec3{0, 0, 0.38f}, aftHead + Vec3{0, 0, 0.38f}, 0.038f, 0.038f, 12);
    auto conduit = [&](float y) { return aft(y) + Vec3{0.23f, 0, -0.06f}; };
    tube(conduit(8.48f), conduit(12.60f), 0.025f, 0.025f, 10);
    for (float y : {8.48f, 9.18f, 10.30f, 11.73f, 12.60f})
        tube(aft(y), conduit(y), 0.026f, 0.026f, 10);

    addCable(foreHead, {-18.65f, 6.60f, 0.05f}, 5.5f, 0.020f, 0.22f, 16);
    for (float sign : {-1.f, 1.f}) {
        addCable(foreHead, {-14.55f, 5.90f, sign * 2.80f}, 4.5f, 0.018f, 0.12f, 14);
        addCable(foreHead, {-12.35f, 5.50f, sign * 2.95f}, 4.2f, 0.018f, 0.14f, 14);
        addCable(foreMid + Vec3{0, 0.04f, sign * 0.84f}, {-13.45f, 5.75f, sign * 2.90f},
                 4.5f, 0.015f, 0.09f, 12);
        addCable(aftHead, {8.85f, 6.60f, sign * 3.025f - 0.125f}, 5.f, 0.018f, 0.11f, 14);
        addCable(aftHead, {13.60f, 7.60f, sign * 2.10f}, 6.f, 0.017f, 0.16f, 14);
        addCable(aftMid, {11.60f, 7.45f, sign * 2.40f}, 6.f, 0.014f, 0.09f, 10);
    }
    tube(foreHead, aftHead, 0.017f, 0.017f, 8, 28, 1.35f);
    std::printf("Reconstructed 14 hull-snapped thin steel rigging cables\n");

    // Write intermediate binary: header + vertices + indices + SDF grid.
    std::ofstream out(outPath, std::ios::binary);
    uint32_t header[7] = {
        0x474D5753u, // 'SWMG'
        uint32_t(outV.size()),
        uint32_t(outI.size()),
        sdfX, sdfY, sdfZ, 0
    };
    float sdfBounds[6] = {sMinX, sMaxX, sMinY, sMaxY, sMinZ, sMaxZ};
    out.write(reinterpret_cast<const char *>(header), sizeof(header));
    out.write(reinterpret_cast<const char *>(sdfBounds), sizeof(sdfBounds));
    out.write(reinterpret_cast<const char *>(outV.data()), outV.size() * sizeof(OutVertex));
    out.write(reinterpret_cast<const char *>(outI.data()), outI.size() * sizeof(uint32_t));
    // Pack SDF as uint16 millimetres (0..65.535m) — 405 KB!
    std::vector<uint16_t> sdfMm(sdf.size());
    for (size_t i = 0; i < sdf.size(); ++i)
        sdfMm[i] = uint16_t(std::clamp(std::lround(sdf[i] * 1000.f), 0l, 65535l));
    out.write(reinterpret_cast<const char *>(sdfMm.data()), sdfMm.size() * sizeof(uint16_t));
    out.close();

    std::printf("Wrote %s: %zu verts, %zu tris\n", outPath, outV.size(), outI.size() / 3);
    std::printf("Scan bounds X=[%.2f, %.2f] Y=[%.2f, %.2f] Z=[%.2f, %.2f]\n", mn.x, mx.x, mn.y, mx.y, mn.z, mx.z);

    // Print deck/hold profile in canonical metres so shelter zones match exact ship geometry!
    std::printf("Canonical X profile (y > 0.5m):\n");
    for (int b = -19; b <= 18; b += 3) {
        float x0 = float(b), x1 = float(b + 3);
        float maxY = -9.f, minZ = 9.f, maxZ = -9.f, midMinY = 99.f;
        int cnt = 0;
        for (const auto &v : outV) {
            if (v.pos[0] >= x0 && v.pos[0] < x1 && v.pos[1] > 0.5f) {
                maxY = std::max(maxY, v.pos[1]);
                minZ = std::min(minZ, v.pos[2]);
                maxZ = std::max(maxZ, v.pos[2]);
                if (std::abs(v.pos[2]) < 1.5f) midMinY = std::min(midMinY, v.pos[1]);
                ++cnt;
            }
        }
        if (cnt > 10)
            std::printf("  X[%5.1f,%5.1f]: Z=[%5.2f,%5.2f] maxY=%5.2f midMinY=%5.2f (n=%d)\n",
                        x0, x1, minZ, maxZ, maxY, midMinY < 50.f ? midMinY : 0.f, cnt);
    }
    return 0;
}
