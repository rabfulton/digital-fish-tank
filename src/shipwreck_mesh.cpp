#include "shipwreck_mesh.hpp"

namespace tank::shipwreck {
namespace {

// Approximate the scanned hull outline at half a metre above the sand.
// The beam narrows well before the projecting bow and stern.
float keelDistance(float x, float z) {
    float end = std::abs(x + 0.8f);
    float taper = std::max(end - 5.f, 0.f);
    float beam = std::max(0.24f, 3.34f - 0.032f * taper * taper);
    float side = std::abs(z + 0.014f * x) - beam;
    float tip = end - 15.75f;
    return length(V2{std::max(0.f, side), std::max(0.f, tip)}) + std::min(0.f, std::max(side, tip));
}

float bell(float x) { return std::exp(-x * x); }

float sandSwell(float x, float z) {
    return 0.08f * std::sin(x * 0.14f + 0.6f * std::cos(z * 0.11f)) +
           0.05f * std::cos(z * 0.21f - x * 0.07f);
}

float sandHeight(float x, float z, float edge) {
    float swell = sandSwell(x, z);
    float dune = 0.45f * std::sin(x * 0.032f + 0.5f) * std::cos(z * 0.038f - 0.3f);
    if (edge >= 17.f)
        return swell + dune;

    // A low bank against the plating, interrupted by scour on the exposed
    // flank. Vary both width and depth so the channel breaks up along the hull.
    float drift = std::sin(0.51f * x + 0.62f * z) + 0.42f * std::sin(1.29f * x - 0.47f * z);
    float lee = voyage::smooth01(0.5f + 0.12f * z + 0.25f * drift);
    float bank = (0.29f + 0.21f * lee + 0.065f * drift) *
                 bell(std::max(0.f, edge - 0.12f) / (1.05f + 0.72f * lee));
    float scour = (0.24f - 0.16f * lee + 0.055f * drift) * bell((edge - 2.3f - 0.52f * drift) / 1.18f);
    float ridge = 0.12f * (1.f + 0.54f * drift) * bell((edge - 4.6f + 0.74f * drift) / 2.1f);
    // Sand collects against the two projecting strips on the turn of the
    // bilge. The starboard one sits higher and runs farther aft.
    float pocket = 0.f;
    if (x > -13.f && x < 1.f) {
        bool starboard = z > 0.f;
        float along = starboard ? (x + 6.37f) / 1.91f : (x + 6.93f) / 1.65f;
        float across = (std::abs(z) - (starboard ? 3.16f : 2.97f)) / 0.92f;
        pocket = (starboard ? 0.36f : 0.30f) * bell(along) * bell(across);
    }
    return swell + bank + pocket - scour + ridge + dune * voyage::smooth01((edge - 3.f) / 14.f);
}

struct Stone {
    V2 center, radii;
    float height, angle;
};

// Low outcrops outside the scoured strip, with a few smaller broken pieces.
constexpr Stone outcrops[] = {
    {{-20.6f, -4.8f}, {0.80f, 0.51f}, 0.30f, 0.54f},
    {{-19.7f, -4.3f}, {0.32f, 0.22f}, 0.14f, 0.12f},
    {{-21.4f, -4.6f}, {0.21f, 0.18f}, 0.10f, 1.13f},
    {{-8.4f, -8.6f}, {0.56f, 0.35f}, 0.24f, -0.36f},
    {{-16.2f, 5.9f}, {0.75f, 0.49f}, 0.32f, -0.49f},
    {{-15.1f, 5.7f}, {0.25f, 0.17f}, 0.11f, 0.85f},
    {{2.7f, 9.1f}, {0.47f, 0.29f}, 0.21f, 1.41f},
    {{12.5f, -7.8f}, {0.66f, 0.43f}, 0.29f, 0.23f},
};

// Leave long gaps between pockets of broken stone along the scour line.
// Keep the largest pieces at the bow, with flatter shards amidships.
std::vector<Stone> wreckStones() {
    std::vector<Stone> stones(std::begin(outcrops), std::end(outcrops));
    constexpr Stone rubble[] = {
        {{-18.45f, 0.47f}, {0.47f, 0.36f}, 0.24f, -0.73f},
        {{-17.16f, -1.69f}, {0.31f, 0.17f}, 0.17f, 0.40f},
        {{-15.38f, -2.50f}, {0.42f, 0.26f}, 0.20f, 0.77f},
        {{-11.82f, -4.31f}, {0.38f, 0.31f}, 0.22f, -0.65f},
        {{-10.46f, -4.08f}, {0.24f, 0.15f}, 0.12f, -0.32f},
        {{-4.83f, -4.85f}, {0.49f, 0.22f}, 0.14f, 0.25f},
        {{1.60f, -5.44f}, {0.33f, 0.20f}, 0.17f, 0.97f},
        {{8.34f, -5.76f}, {0.46f, 0.31f}, 0.21f, -0.15f},
        {{14.42f, -3.60f}, {0.34f, 0.20f}, 0.15f, -0.89f},
        {{-16.09f, 2.72f}, {0.30f, 0.23f}, 0.18f, 0.20f},
        {{-13.72f, 3.81f}, {0.44f, 0.25f}, 0.19f, -0.38f},
        {{-7.33f, 4.33f}, {0.36f, 0.26f}, 0.20f, 0.28f},
        {{-6.24f, 5.58f}, {0.30f, 0.15f}, 0.13f, 0.69f},
        {{0.39f, 5.34f}, {0.48f, 0.28f}, 0.21f, -0.42f},
        {{5.50f, 4.28f}, {0.24f, 0.19f}, 0.12f, -0.70f},
        {{11.15f, 4.47f}, {0.38f, 0.27f}, 0.18f, 0.87f},
    };
    uint32_t seed = 783;
    for (const auto &rock : rubble) {
        stones.push_back(rock);
        int count = 2 + int(5.f * random01(seed++));
        for (int j = 0; j < count; ++j) {
            float a = random01(seed++) * 2.f * pi;
            float r = 0.055f + 0.16f * random01(seed++);
            float d = rock.radii.x + r + 0.86f * random01(seed++);
            V2 offset = rotate({d * std::cos(a), 0.71f * d * std::sin(a)}, rock.angle);
            stones.push_back({rock.center + offset, {r, r * (0.43f + 0.45f * random01(seed++))},
                              r * (0.31f + 0.45f * random01(seed++)), a});
        }
    }
    return stones;
}

void addStone(WreckMesh &mesh, const Stone &s, uint32_t seed) {
    const uint32_t base = uint32_t(mesh.vertices.size());
    const size_t first = mesh.indices.size();
    const float bed = seabedHeight(s.center.x, s.center.y);
    const int sides = s.radii.x < 0.22f ? 7 : 13;
    // Broken outline and inclined strata. The bottom ring is buried in sand.
    for (int ring = 0; ring < 4; ++ring) {
        for (int j = 0; j < sides; ++j) {
            float a = 2.f * pi * (j + 0.25f * random01(seed + j)) / sides;
            float fracture = random01(seed + 31 * ring + j);
            constexpr float widths[] = {1.1f, 1.f, 0.76f, 0.35f};
            constexpr float heights[] = {-0.9f, 0.16f, 0.68f, 0.91f};
            float r = widths[ring] * (0.73f + 0.38f * random01(seed + j + 97) + 0.14f * fracture);
            V2 off = rotate({s.radii.x * r * std::cos(a), s.radii.y * r * std::sin(a)}, s.angle);
            float h = heights[ring] - 0.08f + 0.25f * (fracture - 0.5f) + 0.21f * r * std::cos(a);
            V2 p = s.center + off;
            // Bury the foot even on a steep bank. Keep the top irregular.
            float baseY = mix(seabedHeight(p.x, p.y), bed, float(ring) / 3.f);
            mesh.vertices.push_back({{p.x, baseY + s.height * h, p.y}, {}, {}, clamp(0.50f + 0.55f * h), 0, 0, 3});
            uint32_t i = base + ring * sides + j;
            uint32_t next = base + ring * sides + (j + 1) % sides;
            if (ring > 0)
                mesh.indices.insert(mesh.indices.end(), {i - sides, i, next - sides, next - sides, i, next});
        }
    }
    uint32_t top = base + 3 * sides;
    for (int j = 1; j < sides - 1; ++j)
        mesh.indices.insert(mesh.indices.end(), {top, top + j + 1, top + j});
    for (size_t i = first; i < mesh.indices.size(); i += 3) {
        auto &a = mesh.vertices[mesh.indices[i]];
        auto &b = mesh.vertices[mesh.indices[i + 1]];
        auto &c = mesh.vertices[mesh.indices[i + 2]];
        V3 n = voyage::cross(b.position - a.position, c.position - a.position);
        a.normal += n;
        b.normal += n;
        c.normal += n;
    }
    for (size_t i = base; i < mesh.vertices.size(); ++i)
        mesh.vertices[i].normal = norm(mesh.vertices[i].normal);
}

// Partition whole triangles in place. The main pass blends the wire
// edges separately, while the shadow pass uses the unmodified positions.
uint32_t separateRigging(WreckMesh &mesh) {
    auto &indices = mesh.indices;
    uint32_t firstWire = uint32_t(indices.size());
    for (uint32_t i = 0; i < firstWire;) {
        auto &a = mesh.vertices[indices[i]];
        if (a.material != 1.f) {
            i += 3;
            continue;
        }
        // A ring edge has constant longitudinal UV. Its chord is radius
        // times the difference of the radial normals. Wires have no skirt.
        auto &b = mesh.vertices[indices[i + 1]];
        auto &c = mesh.vertices[indices[i + 2]];
        auto &other = a.uv[0] == b.uv[0] ? a : c;
        float chord = length(b.normal - other.normal);
        a.skirt = b.skirt = c.skirt = chord > 0.f ? length(b.position - other.position) / chord : 0.017f;
        firstWire -= 3;
        for (int j = 0; j < 3; ++j)
            std::swap(indices[i + j], indices[firstWire + j]);
    }
    return firstWire;
}

} // namespace

float seabedHeight(float x, float z) {
    return sandHeight(x, z, keelDistance(x, z));
}

WreckRanges prepareGeometry(WreckMesh &mesh) {
    constexpr int nx = 128, nz = 96, stride = 2 * nx + 1;
    const auto stones = wreckStones();
    mesh.vertices.reserve(mesh.vertices.size() + stride * (2 * nz + 1) + 64 * std::size(stones));
    mesh.indices.reserve(mesh.indices.size() + 24 * nx * nz + 300 * std::size(stones));

    // Carry the scan's original rubble relief onto the banks. Sink the
    // flat fringes and vary the burial depth to break up the collar.
    for (auto &v : mesh.vertices) {
        auto &p = v.position;
        if (p.y >= 0.58f) continue;
        float edge = keelDistance(p.x, p.z);
        float mask = voyage::smooth01((edge - 0.06f) / 0.62f) * voyage::smooth01((0.58f - p.y) / 0.24f);
        float burial = 0.046f + 0.042f * std::sin(p.x * 1.47f - p.z * 1.23f) + 0.11f * v.skirt;
        float relief = std::min(0.25f, p.y - sandSwell(p.x, p.z) - burial);
        p.y = mix(p.y, sandHeight(p.x, p.z, edge) + relief, mask);
    }
    for (uint32_t i = 0; i < std::size(stones); ++i)
        addStone(mesh, stones[i], 157u * (i + 1));

    const uint32_t firstWire = separateRigging(mesh);
    // Partition opaque hull triangles by material class so each class uses a
    // specialized pipeline without dead branches or unused register pressure.
    auto &idx = mesh.indices;
    auto classify = [&](uint32_t i) -> int {
        float m0 = mesh.vertices[idx[i]].material;
        float m1 = mesh.vertices[idx[i + 1]].material;
        float m2 = mesh.vertices[idx[i + 2]].material;
        if (m0 == 0.f && m1 == 0.f && m2 == 0.f) return 0; // pure scan
        if (m0 > 2.5f && m1 > 2.5f && m2 > 2.5f) return 3; // stone
        if (m0 > 1.5f && m0 < 2.5f && m1 > 1.5f && m1 < 2.5f && m2 > 1.5f && m2 < 2.5f)
            return 2; // pure reconstructed steel
        return 1;     // scan/steel blend seam
    };
    std::array<std::vector<uint32_t>, 4> buckets;
    for (uint32_t i = 0; i < firstWire; i += 3) {
        auto &b = buckets[size_t(classify(i))];
        b.push_back(idx[i]);
        b.push_back(idx[i + 1]);
        b.push_back(idx[i + 2]);
    }
    uint32_t pos = 0;
    uint32_t starts[4]{};
    for (int k = 0; k < 4; ++k) {
        starts[k] = pos;
        std::copy(buckets[size_t(k)].begin(), buckets[size_t(k)].end(), idx.begin() + pos);
        pos += uint32_t(buckets[size_t(k)].size());
    }
    const uint32_t firstSeam = starts[1], firstSteel = starts[2], firstStone = starts[3];

    // Quarter-metre spacing near the wreck. Stretch the outer cells to
    // cover the fog horizon without increasing the cost of distant sand.
    auto coord = [](int i, int extent) {
        float t = std::max(0.f, 1.f - float(extent - std::abs(i)) / 35.f);
        return 0.25f * i + std::copysign((220.f - 0.25f * extent) * t * t * t, float(i));
    };
    uint32_t firstSand = uint32_t(mesh.indices.size());
    for (int iz = -nz; iz <= nz; ++iz) {
        float z = coord(iz, nz);
        for (int ix = -nx; ix <= nx; ++ix) {
            float x = coord(ix, nx);
            float edge = keelDistance(x, z);
            constexpr float e = 0.16f;
            float dx = seabedHeight(x - e, z) - seabedHeight(x + e, z);
            float dz = seabedHeight(x, z - e) - seabedHeight(x, z + e);
            float contact = 0.f;
            if (edge < 10.f) {
                for (const auto &s : stones) {
                    V2 d = V2{x, z} - s.center;
                    if (dot(d, d) > 4.f) continue;
                    d = rotate(d, -s.angle);
                    float r = length(V2{d.x / (s.radii.x + 0.12f), d.y / (s.radii.y + 0.12f)});
                    float weight = clamp(s.height * 7.f);
                    contact = std::max(contact, weight * voyage::smooth01((1.58f - r) / 0.88f));
                }
            }
            uint32_t i = uint32_t(mesh.vertices.size());
            mesh.vertices.push_back({{x, sandHeight(x, z, edge), z}, norm({dx, 2 * e, dz}),
                                     {edge, contact}, 1, 0, 0, 0});
            if (ix < nx && iz < nz)
                mesh.indices.insert(mesh.indices.end(), {i, i + stride, i + 1, i + 1, i + stride, i + stride + 1});
        }
    }
    return {firstSeam, firstSteel, firstStone, firstWire, firstSand};
}
} // namespace tank::shipwreck
