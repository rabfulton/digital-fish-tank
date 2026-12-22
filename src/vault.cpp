#include "scene.hpp"

namespace tank {
namespace {
float ease(float x) {
    x = clamp(x);
    return x * x * (3.f - 2.f * x);
}

// Seeded, continuous relief across both horizontal dimensions of the ice.
float relief(float x, float z, uint32_t key) {
    int i = int(std::floor(x)), j = int(std::floor(z));
    auto sample = [&](int a, int b) {
        return random01(key + uint32_t(a) * 1597334677u + uint32_t(b) * 3812015801u);
    };
    float u = ease(x - i), v = ease(z - j);
    return 2.f * mix(mix(sample(i, j), sample(i + 1, j), u), mix(sample(i, j + 1), sample(i + 1, j + 1), u),
                     v) -
           1.f;
}

float column(float x, float width) {
    return clamp(x * VaultIce::columns / width, 0.f, float(VaultIce::columns) - .001f);
}
} // namespace

void Simulation::buildVaultIce() {
    constexpr int n = VaultIce::columns, m = VaultIce::bands;
    ice.grid.resize((n + 1) * (m + 1));
    ice.roof.fill(worldH);
    auto at = [&](int i, int j) -> VaultIce::Point & {
        return ice.grid[std::clamp(j, 0, m) * (n + 1) + std::clamp(i, 0, n)];
    };
    for (int j = 0; j <= m; ++j) {
        float z = vaultZ(VaultIce::depthAt(j));
        float scale = schoolScale(z);
        for (int i = 0; i <= n; ++i) {
            auto &v = at(i, j);
            float u = float(i) / n;
            float x = (u - .5f) * width / scale;
            float sx = x * worldW / width;
            auto noise = [&](float span, uint32_t salt) {
                return relief((sx + .24f * z) / span, (z - .18f * sx) / span, seed + salt);
            };
            // Sunlit channels separate pressure ridges. Their stagger along Z
            // gives the viewer glimpses of the back of the next shelf.
            float warp = .031f * noise(180, 5) + .011f * noise(48, 47);
            float a = .5f * (polynyaX[0] + polynyaX[1]);
            float b = .5f * (polynyaX[1] + polynyaX[2]);
            auto ridge = [&](float centre, float span, float axis, float reach, float tilt) {
                float along = (z - axis) / reach;
                float across = (u + warp - centre - tilt * along) / span;
                return ease(1.f - .72f * std::abs(across) - along * along);
            };
            float keel =
                225.f * ridge(a, .064f, 0, 172, -.086f) + 96.f * ridge(a + .046f, .024f, 33, 125, -.047f) +
                108.f * ridge(b, .1f, -182, 224, .086f) + 188.f * ridge(-.009f, .17f, 350, 282, -.106f) +
                241.f * ridge(.989f, .15f, 340, 213, -.022f) + 153.f * ridge(.907f, .034f, 226, 90, .028f) +
                156.f * ridge(b + .072f, .17f, 341, 151, -.085f);
            float light = 0;
            for (int k = 0; k < 3; ++k) {
                float drift = .00019f * z * (k == 1 ? -1.f : .65f);
                float gap = (u + warp + drift - polynyaX[k]) / (k == 1 ? .085f : .065f);
                light = std::max(light, std::exp(-gap * gap));
            }
            float ridges = .54f * noise(115, 991) + .29f * noise(48, 83) + .17f * noise(22, 711);
            float reliefY = 51.f * noise(252, 311) + (66.f + .34f * keel) * ridges;
            float height = 102.f + keel + reliefY + 14.f * noise(16, 39);
            height = mix(height, 14.f + 17.f * noise(100, 53), .94f * light);
            v.position = {x, height - .5f * worldH, z};
            v.projectedY = .5f * worldH + v.position.y * scale;
            v.light = light;
            if (j >= VaultIce::farRow && j <= VaultIce::nearRow)
                ice.roof[i] = std::min(ice.roof[i], v.projectedY);
        }
    }

    // Bake the surface normals, occlusion in folds and transmitted light once
    // per habitat. Geometry stays in the same coordinates as the diving seal.
    for (int j = 0; j <= m; ++j) {
        for (int i = 0; i <= n; ++i) {
            auto &p = at(i, j);
            V3 dx = at(i + 1, j).position - at(i - 1, j).position;
            V3 dz = at(i, j + 1).position - at(i, j - 1).position;
            V3 normal = norm(V3{-dx.y * dz.z, dx.x * dz.z, dx.y * dz.x - dx.x * dz.y});
            float pocket = 0;
            for (int r : {3, 9}) {
                float surrounding = (at(i - r, j).position.y + at(i + r, j).position.y +
                                     at(i, j - r).position.y + at(i, j + r).position.y) *
                                    .25f;
                pocket += clamp((surrounding - p.position.y) / (9.f * r));
            }
            float shade = std::exp(-.88f * pocket);
            float sky = clamp(.5f - .35f * normal.x + .55f * normal.z);
            float thickness = std::max(0.f, p.position.y + .5f * worldH);
            float through = std::exp(-thickness / 69.f) * (.24f + 1.95f * p.light);
            Color bounce{.006f, .041f, .082f};
            Color sun{.34f, .94f, 1.28f};
            p.colour = mix(bounce * (.32f + 1.54f * sky), sun, clamp(through)) * shade;
        }
    }
}

float Simulation::iceCeiling(float x) const {
    float u = column(x, width);
    int i = int(u);
    return std::max(30.f, mix(ice.roof[i], ice.roof[i + 1], u - i));
}

float Simulation::vaultCeiling(float x, float depth) const {
    if (ice.grid.empty())
        return 30.f;
    float u = column(x, width), v = VaultIce::rowAt(clamp(depth));
    int i = int(u), j = int(v);
    float a = u - i, b = v - j;
    // Interpolate on the same diagonal as the two rendered triangles.
    auto y = [&](int x, int z) { return ice.at(x, z).projectedY; };
    float height = a + b <= 1.f
                       ? y(i, j) * (1.f - a - b) + y(i + 1, j) * a + y(i, j + 1) * b
                       : y(i + 1, j + 1) * (a + b - 1.f) + y(i + 1, j) * (1.f - b) + y(i, j + 1) * (1.f - a);
    return std::max(30.f, height);
}

float Simulation::iceOcclusionDepth(V2 p) const {
    if (ice.grid.empty())
        return -1.f;
    float u = column(p.x, width);
    int i = int(u);
    // Test both triangles along this ray, nearest band first. A peak can
    // occur on the diagonal between rows. Match the renderer's sort key.
    auto y = [&](int j) { return mix(ice.at(i, j).projectedY, ice.at(i + 1, j).projectedY, u - i); };
    float front = y(VaultIce::bands);
    for (int j = VaultIce::bands - 1; j >= 0; --j) {
        float back = y(j);
        float diagonal = mix(ice.at(i, j + 1).projectedY, ice.at(i + 1, j).projectedY, u - i);
        if ((front <= p.y && p.y <= diagonal) || (diagonal <= p.y && p.y <= back))
            return .5f * (VaultIce::depthAt(j) + VaultIce::depthAt(j + 1));
        front = back;
    }
    return -1.f;
}

void Scene::iceCeiling(int band) {
    // Far-to-near bands interleave with the animals. Only the water-facing
    // triangles are visible from below. UV carries view Z and local skylight.
    auto point = [&](int i, int j) {
        const auto &p = sim->ice.at(i, j);
        V2 q = cam->screen(schoolProjection(p.position, sim->width));
        return Vertex{q.x, q.y, p.position.z, p.light, p.colour.r, p.colour.g, p.colour.b, -100.f};
    };
    Vertex a = point(0, band), c = point(0, band + 1);
    for (int i = 1; i <= VaultIce::columns; ++i) {
        Vertex b = point(i, band), d = point(i, band + 1);
        if (a.y > c.y && std::max(a.y, b.y) >= 0)
            mesh.vertices.insert(mesh.vertices.end(), {a, b, c});
        if (b.y > d.y && std::max(b.y, c.y) >= 0)
            mesh.vertices.insert(mesh.vertices.end(), {b, d, c});
        a = b;
        c = d;
    }
}
} // namespace tank
