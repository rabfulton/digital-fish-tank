#include "scene.hpp"

namespace tank {
namespace {
#include "shark_shape.inc"

// Project the actual reef shark, but keep only the light it blocks. A single
// coverage mask prevents overlapping fins and body triangles darkening twice.
void shadow(Mesh &mesh, const Camera &cam, const SharkPass &pass) {
    const float t = pass.time;
    const float visibility = clamp(1.f - t * t / 10.5f);
    if (visibility <= 0.f)
        return;
    const float beat = 4.4f * t;
    const float bank = -.48f + .47f * std::sin(t * .96f - .35f);
    const float scale = .91f;
    constexpr float step = 2.8f;
    const float travel = scale / length(pass.velocity(t));
    std::array<V2, std::size(shape)> screen;
    V2 lo{1e6f, 1e6f}, hi{-1e6f, -1e6f};
    for (size_t i = 0; i < screen.size(); ++i) {
        auto [x, y, z] = shape[i];
        // The head holds course. The bend travels aft and grows towards the
        // caudal fin. Sample the curved track along the spine through the bank.
        float aft = clamp((200.f - x) / 780.f);
        float sweep = 159.f * aft * aft * std::sin(beat - 5.f * aft);
        float u = t + x * scale / length(pass.velocity(t + .5f * x * travel));
        V3 tangent = norm(pass.velocity(u));
        V3 side = norm(V3{-tangent.z, 0, tangent.x});
        V3 down = {-side.z * tangent.y, side.z * tangent.x - side.x * tangent.z, side.x * tangent.y};
        V2 rib = rotate({float(y), float(z)}, bank);
        V3 p = pass.point(u) + (down * rib.x + side * (rib.y + sweep)) * scale;
        V2 q = schoolProjection(p, cam.extent.x) / step;
        screen[i] = q;
        lo = {std::min(lo.x, q.x), std::min(lo.y, q.y)};
        hi = {std::max(hi.x, q.x), std::max(hi.y, q.y)};
    }
    V2 origin = lo - V2{18, 18};
    int w = int(hi.x - lo.x) + 38, h = int(hi.y - lo.y) + 38;
    std::vector<int> mask(w * h);
    for (const auto &[a, b, c] : faces) {
        V2 p = screen[a] - origin, q = screen[b] - origin, r = screen[c] - origin;
        if (p.y > q.y)
            std::swap(p, q);
        if (q.y > r.y)
            std::swap(q, r);
        if (p.y > q.y)
            std::swap(p, q);
        for (int y = int(std::ceil(p.y)); y < r.y; ++y) {
            auto at = [y](V2 l, V2 h) { return mix(l.x, h.x, (y - l.y) / (h.y - l.y)); };
            float x0 = at(p, r), x1 = y < q.y ? at(p, q) : at(q, r);
            if (x0 > x1)
                std::swap(x0, x1);
            for (int x = int(std::ceil(x0)); x < x1; ++x)
                mask[y * w + x] = 1;
        }
    }
    // Filter in water space so the penumbra also scales when zooming.
    // Keep running sums integral. Subtracting rounded averages can leave a
    // negative alpha at the edge, which the world shader treats as a material.
    constexpr int radius = 3, width = 2 * radius + 1;
    constexpr int total = width * width * width * width;
    std::vector<int> tmp(mask.size());
    for (int blur = 0; blur < 2; ++blur) {
        for (int y = radius + 1; y < h - radius; ++y) {
            int sum = 0;
            for (int x = radius + 1; x < w - radius; ++x) {
                sum += mask[y * w + x + radius] - mask[y * w + x - radius - 1];
                tmp[y * w + x] = sum;
            }
        }
        for (int x = radius + 1; x < w - radius; ++x) {
            int sum = 0;
            for (int y = radius + 1; y < h - radius; ++y) {
                sum += tmp[(y + radius) * w + x] - tmp[(y - radius - 1) * w + x];
                mask[y * w + x] = sum;
            }
        }
    }
    Color shade{.0004f, .009f, .027f, .81f * visibility * visibility / total};
    constexpr int stride = 3;
    float delta = step * stride * cam.scale();
    for (int y = 0; y < h - stride; y += stride)
        for (int x = 0; x < w - stride; x += stride) {
            int i = y * w + x;
            int a = mask[i], b = mask[i + stride], c = mask[i + stride * w],
                d = mask[i + stride * w + stride];
            if (std::max({a, b, c, d}) < .002f * total)
                continue;
            V2 p = cam.screen((origin + V2{float(x), float(y)}) * step);
            V2 q = p + V2{delta, 0}, r = p + V2{0, delta}, s = p + V2{delta, delta};
            mesh.triangle(p, q, r, shade.alpha(shade.a * a), shade.alpha(shade.a * b),
                          shade.alpha(shade.a * c));
            mesh.triangle(r, q, s, shade.alpha(shade.a * c), shade.alpha(shade.a * b),
                          shade.alpha(shade.a * d));
        }
}
} // namespace

void Scene::schoolLayers() {
    uint32_t count = uint32_t(mesh.school.size());
    uint32_t start = uint32_t(mesh.vertices.size());
    DeepVisitor visit = sim->shark;
    visit.age += subTickOffset();
    if (visit.passing()) {
        SharkPass pass(visit);
        shadow(mesh, *cam, pass);
        if (mesh.vertices.size() > start) {
            float depth = pass.point(pass.time).z;
            auto split =
                std::lower_bound(mesh.school.begin(), mesh.school.end(), depth,
                                 [](const SardineInstance &fish, float z) { return fish.position.z < z; });
            uint32_t behind = uint32_t(split - mesh.school.begin());
            if (behind < count)
                mesh.draws.insert(mesh.draws.begin(), {behind, count - behind, false, 0, true});
            mesh.draws.insert(mesh.draws.begin(), {start, uint32_t(mesh.vertices.size() - start), false});
            count = behind;
        }
    }
    if (count)
        mesh.draws.insert(mesh.draws.begin(), {0, count, false, 0, true});
}
} // namespace tank
