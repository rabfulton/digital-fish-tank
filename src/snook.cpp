#include "scene.hpp"

namespace tank {
namespace {
// Local fish coordinates: distance aft from the snout, down, towards the camera.
struct Point {
    float x, y, z;
    Point operator+(Point b) const { return {x + b.x, y + b.y, z + b.z}; }
    Point operator-(Point b) const { return {x - b.x, y - b.y, z - b.z}; }
    Point operator*(float k) const { return {x * k, y * k, z * k}; }
};
struct Section {
    float s, top, belly, halfWidth;
};
// A snook's projecting mandible, sloping forehead, deep shoulder and long,
// narrow caudal peduncle. Interpolate in arc length along the spine.
constexpr Section shape[] = {
    {0, 1, 1, 0},        {2, -.5f, 6, 3},   {6, -3, 10, 6},    {14, -6, 14, 8},      {23, -10, 18, 10},
    {36, -16, 22, 12},   {51, -22, 25, 14}, {70, -27, 27, 16}, {92, -30, 27, 16.5f}, {116, -28, 25, 15},
    {146, -23, 19, 12},  {173, -18, 13, 9}, {196, -12, 8, 6},  {213, -9, 6, 4},      {227, -9, 7, 3},
    {235, -10, 8, 1.2f}, {239, -6, 4, 0}};
Section section(float s) {
    auto next = std::lower_bound(std::begin(shape) + 1, std::end(shape) - 1, s,
                                 [](Section a, float x) { return a.s < x; });
    const auto &a = next[-1], &b = *next;
    float u = clamp((s - a.s) / (b.s - a.s));
    return {s, mix(a.top, b.top, u), mix(a.belly, b.belly, u), mix(a.halfWidth, b.halfWidth, u)};
}
struct Frame {
    Point p, down, nearSide;
    Point offset(float y, float z) const { return p + down * y + nearSide * z; }
};
struct Spine {
    static constexpr int step = NurseryVisitor::spineStep;
    std::array<Frame, 104> frames{};
    explicit Spine(const NurseryVisitor &fish) {
        // Integrate unit tangents. The muscles send a lateral wave aft and
        // the tail follows through after the trunk straightens on each kick.
        Point centre{};
        for (size_t i = 0; i < frames.size(); ++i) {
            float s = float(i * step), u = s / 240.f;
            float bend = fish.bend(s);
            float yaw = fish.yaw + bend - fish.bank * .93f * u;
            float pitch = fish.pitch * (1.f - .21f * u) + bend * (.085f + fish.bank);
            float roll = fish.bank + .105f * fish.wave(s) * (.34f + fish.drive);
            float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
            Point forward{cp * cy, sp, cp * sy}, down{-sp * cy, cp, -sp * sy}, lateral{-sy, 0, cy};
            frames[i] = {centre, down * std::cos(roll) + lateral * std::sin(roll),
                         lateral * std::cos(roll) - down * std::sin(roll)};
            centre = centre - forward * step;
        }
        Point pivot = frames[NurseryVisitor::pivot / step].p;
        for (auto &frame : frames)
            frame.p = frame.p - pivot;
    }
    Point at(float s, float y, float z = 0) const {
        float i = clamp(s / step, 0.f, float(frames.size() - 1) - .001f);
        float t = i - int(i);
        return frames[int(i)].offset(y, z) * (1 - t) + frames[int(i) + 1].offset(y, z) * t;
    }
    Point skin(float s, float y) const {
        auto r = section(s);
        float h = (2 * y - r.top - r.belly) / std::max(1.f, r.belly - r.top);
        return at(s, y, r.halfWidth * std::sqrt(clamp(1 - h * h)));
    }
};
} // namespace

void Scene::nurseryFish() {
    const auto &fish = sim->nurseryVisitor;
    Spine spine(fish);
    V2 centre = sim->nurseryVisitorPosition();
    float face = fish.facing(), scale = fish.scale();
    auto project = [&](Point p) {
        float k = scale / (1.f - p.z / 1580.f);
        return centre + V2{face * p.x, p.y} * k;
    };
    auto screen = [&](Point p) { return cam->screen(project(p)); };
    auto skin = [&](float s, float y) { return project(spine.skin(s, y)); };
    float path = mangroveSunPath(centre, sim->width, sim->polynyaX[1], sim->time);
    float light = (.28f + .79f * std::exp(-34.f * path * path)) * (.56f + .55f * fish.depth);
    Color black{.0006f, .0013f, .0008f}, bronze = Color{.15f, .115f, .038f} * light;
    Color silver = Color{.31f, .34f, .22f} * light;
    // Each fin is a set of flexible rays carrying a continuous, thinner
    // membrane at the trailing edge. The paired fins flare to brake.
    auto fin = [&](int rays, Color tint, auto base, auto edge) {
        V2 a{}, b{};
        for (int i = 0; i <= rays; ++i) {
            float u = float(i) / rays;
            Point root = base(u), tip = edge(u);
            V2 c = screen(root), d = screen(tip);
            Color rim = tint.alpha(.24f + .22f * std::sin(pi * u));
            if (i) {
                mesh.triangle(a, b, c, tint, rim, tint);
                mesh.triangle(c, b, d, tint, rim, rim);
            }
            line(project(root), project(tip), .70f * scale, black.alpha(.40f));
            a = c;
            b = d;
        }
    };
    Color olive = Color{.033f, .034f, .007f, .95f} * light;
    float spread = .78f + .22f * fish.drive;
    // Upper and lower tail lobes share the base and sweep in depth together.
    for (float side : {-1.f, 1.f}) {
        fin(
            21, olive, [&](float u) { return spine.at(228 + 4 * u, -1 + side * u * 8); },
            [&](float u) {
                float lobe = std::pow(u, 1.35f);
                float s = 269 + 29 * lobe - 10 * std::pow(u, 16.f);
                float z = 4.f * lobe * fish.drive * fish.wave(s + 21.f);
                return spine.at(s, -1 + side * spread * 34 * u, z);
            });
    }
    // Two separated dorsal fins and a swept anal fin.
    auto medianFin = [&](float start, float length, float height, float sweep, int rays) {
        float sign = height < 0 ? -1.f : 1.f;
        auto base = [&](float s) {
            auto r = section(s);
            return height < 0 ? r.top : r.belly;
        };
        fin(
            rays, olive,
            [&](float u) {
                float s = start + u * length;
                return spine.at(s, base(s) - sign * 4);
            },
            [&](float u) {
                float open = .64f + .32f * (1 - fish.drive);
                float h = height * open * std::pow(std::max(0.f, std::sin(pi * std::pow(u, .45f))), 1.25f);
                float s = start + u * length;
                return spine.at(s + sweep * std::sqrt(u), base(s + sweep * std::sqrt(u)) + h - sign,
                                1.7f * u * fish.wave(s + sweep * std::sqrt(u)));
            });
    };
    medianFin(75, 44, -23, 16, 12);
    medianFin(135, 35, -20, 22, 14);
    medianFin(147, 29, 18, 20, 11);
    fin(
        9, olive, [&](float u) { return spine.at(76 + 11 * u, 19, -2); },
        [&](float u) { return spine.at(111 + 13 * u, 39 - 14 * u, -6); });

    // Sweep elliptical sections about the articulated centreline. Cull
    // backfacing triangles after projection, including on the turning snout.
    constexpr int sides = 32;
    std::array<Vertex, sides + 1> prev{}, ring{};
    auto triangle = [&](Vertex a, Vertex b, Vertex c) {
        float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (area * face < 0)
            mesh.vertices.insert(mesh.vertices.end(), {a, b, c});
    };
    for (int i = 0; i <= 80; ++i) {
        float s = std::min(float(i * Spine::step), 239.f);
        auto r = section(s);
        const auto &frame = spine.frames[i];
        for (int j = 0; j <= sides; ++j) {
            float a = 2 * pi * j / sides, h = std::sin(a), z = std::cos(a);
            float y = mix(r.top, r.belly, .5f + .5f * h);
            Point pos = spine.at(s, y, z * r.halfWidth);
            V2 p = screen(pos);
            Point normal = frame.nearSide * z + frame.down * (h * .68f);
            float sheen = std::exp(-55.f * (normal.y + .12f) * (normal.y + .12f));
            float highlight = std::pow(clamp(.85f * normal.z - .53f * normal.y), 12.f);
            Color c = mix(Color{.004f, .011f, .007f}, Color{.079f, .10f, .068f}, clamp((h + .78f) * 1.68f));
            c = mix(c, Color{.18f, .20f, .15f}, clamp((h - .04f) * 1.9f));
            c = c * ((.19f + .81f * clamp(normal.z)) * (.66f + .83f * sheen + .92f * highlight) * light);
            ring[j] = {p.x, p.y, 1.6f + .8f * s / 239.f, 48.f + y / 40.f, c.r, c.g, c.b, 1};
            if (i && j) {
                triangle(prev[j - 1], ring[j - 1], ring[j]);
                triangle(prev[j - 1], ring[j], prev[j]);
            }
        }
        prev = ring;
    }
    // The near pectoral opens away from the body and feathers on recovery.
    float fan = (1 - fish.drive) * (.56f + .44f * fish.wave(65.f));
    fin(
        16, olive, [&](float u) { return spine.skin(65 + 4 * u, 4 + 9 * u); },
        [&](float u) {
            return spine.at(113 - 21 * u - 14 * fan, 7 + 11 * fan + 12 * std::sin(u * pi * .66f),
                            17 + 12 * fan);
        });
    // The jaw, cheek and breathing gill cover are shaded in skin coordinates.
    V2 eye = skin(33, -5);
    float size = .90f * scale * (1.f + .12f * std::sin(fish.yaw));
    disc(eye, 8 * size, 7.5f * size, black, black.alpha(0), 0, 20);
    disc(eye, 5.3f * size, 5.4f * size, bronze, black, 0, 24);
    disc(eye, 4.5f * size, 4.6f * size, black, bronze * 1.25f, 0, 24);
    disc(eye + V2{face * .6f, 0}, 3.3f * size, 3.5f * size, black, black, 0, 20);
    disc(eye + V2{face * 1.7f, -1.7f} * size, 1.4f * size, 1.1f * size, silver * 2.2f, black.alpha(0), 0, 10);
    disc(skin(17, -2), 1.3f * size, .85f * size, black, black.alpha(.18f), 0, 8);
}
} // namespace tank
