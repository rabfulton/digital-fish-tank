#include "paths.hpp"
#include "scene.hpp"
#include <bit>
#include <fstream>

namespace tank {
namespace {
// Joint order and bind-space axes (+X nose, +Y up, +Z right) from pack_seal.py.
enum Joint {
    Root,
    Chest,
    ForeL,
    ForeTipL,
    ForeR,
    ForeTipR,
    Neck,
    Head,
    Spine1,
    Spine2,
    Spine3,
    Spine4,
    Hips,
    HindL,
    HindTipL,
    HindR,
    HindTipR,
    JointCount
};
struct SkinPoint {
    int16_t p[3];
    int8_t n[3];
    uint8_t grey, joint[4], weight[4];
};
static_assert(sizeof(SkinPoint) == 18 && sizeof(V3) == 12);
struct Skin {
    std::array<V3, JointCount> pivot;
    std::vector<SkinPoint> points;
    std::vector<uint16_t> indices;
};

Skin loadSkin() {
    for (const auto &dir : dataDirectories()) {
        std::ifstream in(dir / "seal.mesh", std::ios::binary);
        uint32_t header[3];
        if (!in.read(reinterpret_cast<char *>(header), sizeof(header)) ||
            std::endian::native != std::endian::little || header[0] != 0x314c4553 || !header[1] ||
            header[1] > 65535 || !header[2] || header[2] > 200000 || header[2] % 3)
            continue;
        Skin skin;
        skin.points.resize(header[1]);
        skin.indices.resize(header[2]);
        auto read = [&](auto &a) {
            return bool(in.read(reinterpret_cast<char *>(a.data()), a.size() * sizeof(a[0])));
        };
        if (!read(skin.pivot) || !read(skin.points) || !read(skin.indices) ||
            *std::max_element(skin.indices.begin(), skin.indices.end()) >= skin.points.size())
            continue;
        bool valid = true;
        for (auto p : skin.pivot)
            valid &= length(p) < 1.f;
        for (const auto &p : skin.points)
            for (auto j : p.joint)
                valid &= j < JointCount;
        if (valid)
            return skin;
    }
    return {};
}

float smooth(float x) {
    x = clamp(x);
    return x * x * (3.f - 2.f * x);
}

// Stay in the far half of the vault. Leave room behind the midplane
// (Z = 0) for the flippers and bank in a broad arc through the light.
V3 track(const Simulation &sim, float t) {
    static const V3 route[] = {
        {-680, -1620, -520}, {-610, -1050, -510}, {-510, -420, -485}, {-255, 20, -465}, {315, 150, -415},
        {715, 5, -232},      {380, -136, -65},    {-200, 108, -52},   {-630, -8, -175}, {-320, -380, -336},
        {80, -895, -428},    {330, -1440, -475},  {580, -1985, -510}};
    float s = clamp(t * .5f, 0.f, 9.9999f);
    int i = int(s);
    float u = s - i, v = 1 - u;
    V3 p = (route[i] * (v * v * v) + route[i + 1] * (4 - 6 * u * u + 3 * u * u * u) +
            route[i + 2] * (4 - 6 * v * v + 3 * v * v * v) + route[i + 3] * (u * u * u)) *
           (1.f / 6);
    p.x *= std::min(1.5f, sim.width / worldW) * (sim.seal.key & 1 ? 1.f : -1.f);
    return p;
}

struct Stroke {
    float effort{}, phase{}, brake{};
};

// Each beat is one lateral sweep. Gather the hind flippers before the
// first push, then let them trail after the last one.
Stroke strokeAt(float t) {
    struct Bout {
        float start, beats, frequency, strength;
    };
    constexpr Bout bouts[] = {{1.9f, 5, 2.15f, 1.f}, {8.2f, 5, 2.28f, .95f}, {14.7f, 6, 2.25f, .88f}};
    Stroke stroke;
    for (auto b : bouts) {
        float beat = (t - b.start) * b.frequency;
        float envelope = smooth(1 + beat) * smooth(1 + b.beats - beat);
        if (envelope > 0) {
            stroke.effort = b.strength * envelope;
            // Ease the angular velocity over the first and last half-beat.
            // Clamping phase abruptly leaves a kink at the flipper tips.
            auto ramp = [](float x) {
                float f = clamp(x + .5f);
                return .5f * f * f + std::max(0.f, x - .5f);
            };
            stroke.phase = pi * (ramp(beat) - ramp(beat - b.beats));
        }
    }
    stroke.brake = smooth(1 - std::abs(t - 7.7f)) + smooth(1 - std::abs(t - 14.3f));
    return stroke;
}

// Integrate once so drawing a frame at any age (including after a pause)
// always gives the same speed and position. Thrust peaks at mid-sweep.
// Water resistance and opening the foreflippers slow the glide.
float distanceAt(float t) {
    constexpr int hz = 120;
    static const auto distance = [] {
        std::array<float, 20 * hz + 1> d{};
        float speed = 1.35f;
        for (size_t i = 1; i < d.size(); ++i) {
            auto stroke = strokeAt((i - .5f) / hz);
            float sweep = std::sin(stroke.phase);
            float thrust = 1.8f * stroke.effort * sweep * sweep;
            float drag = (.34f + .24f * stroke.brake) * speed;
            speed += (thrust - drag) / hz;
            d[i] = d[i - 1] + speed / hz;
        }
        return d;
    }();
    float frame = clamp(t * hz, 0.f, float(distance.size() - 1));
    int i = std::min(int(frame), int(distance.size()) - 2);
    return mix(distance[i], distance[i + 1], frame - i) / distance.back();
}

// Convert distance to a spline parameter. Otherwise the spacing of the
// control points accelerates the animal independently of the kicks.
float routeParameter(const Simulation &sim) {
    // Stop a unit before the end of the spline, out of view above the ice.
    constexpr int samplesPerUnit = 16;
    constexpr float step = 1.f / samplesPerUnit;
    std::array<float, 19 * samplesPerUnit + 1> arc{};
    V3 last = track(sim, 0);
    for (size_t i = 1; i < arc.size(); ++i) {
        V3 p = track(sim, i * step);
        arc[i] = arc[i - 1] + length(p - last);
        last = p;
    }
    float target = arc.back() * distanceAt(sim.seal.age);
    auto end = std::lower_bound(arc.begin() + 1, arc.end(), target);
    int i = int(end - arc.begin()) - 1;
    return step * (i + (target - arc[i]) / (arc[i + 1] - arc[i]));
}

struct Frame {
    V3 x, y, z, offset;
    V3 direction(V3 v) const { return x * v.x + y * v.y + z * v.z; }
    V3 point(V3 v) const { return offset + direction(v); }
};
void turn(V3 &a, V3 &b, float angle) {
    float c = std::cos(angle), s = std::sin(angle);
    V3 first = a;
    a = first * c + b * s;
    b = b * c - first * s;
}

std::array<Frame, JointCount> pose(const Simulation &sim, const Skin &skin, float size, float route) {
    float t = sim.seal.age;
    auto velocity = [&](float u) { return (track(sim, u + .04f) - track(sim, u - .04f)) * 12.5f; };
    float lag = .85f * size / std::max(1.f, length(velocity(route)));
    float mirror = sim.seal.key & 1 ? 1.f : -1.f;
    auto stroke = strokeAt(t);
    float sweep = std::sin(stroke.phase) * stroke.effort;
    float bank = smooth(1 - std::abs(route - 7.95f) / 2.65f) - smooth(1 - std::abs(route - 13.8f) / 2.4f);
    auto axial = [&](float x) {
        float u = clamp(route + x * lag, 0.f, sim.seal.duration);
        V3 f = norm(velocity(u));
        V3 side = norm(V3{-f.z, 0, f.x});
        V3 up{f.y * side.z, f.z * side.x - f.x * side.z, -f.y * side.x};
        float roll =
            .23f * std::sin(u * 1.25f) + 1.12f * bank - 2 * pi * smooth((t + .45f * x - 10.f) / 4.35f);
        turn(up, side, roll * mirror);
        float aft = clamp(-x / .49f);
        // The bend starts at the waist, reaching the feet as they change tack.
        float wave = std::cos(stroke.phase + 2.8f * (.68f - aft));
        turn(f, side, -.72f * aft * stroke.effort * wave);
        return Frame{f, up, side, {}};
    };
    std::array<Frame, JointCount> bones;
    auto attach = [&](int joint, int parent, Frame frame) {
        V3 pivot = skin.pivot[joint];
        frame.offset = bones[parent].point(pivot) - frame.direction(pivot);
        bones[joint] = frame;
    };
    // The bind pose lifts the nose by 6.5% of a body length. Lower the
    // neck into line with the chest and let the seal look into slow turns.
    float tuck = 1.f - .28f * stroke.brake;
    Frame chest = axial(0), neck = axial(.22f), head = axial(.34f);
    turn(chest.x, chest.y, -.06f * tuck);
    turn(neck.x, neck.y, -.32f * tuck);
    turn(head.x, head.y, -.12f * tuck);
    bones[Root] = bones[Chest] = chest;
    attach(Neck, Chest, neck);
    attach(Head, Neck, head);
    for (int j = Spine1; j <= Hips; ++j)
        attach(j, j == Spine1 ? Chest : j - 1, axial(skin.pivot[j].x - .04f));
    for (int s : {-1, 1}) {
        int fore = s < 0 ? ForeL : ForeR, hind = s < 0 ? HindL : HindR;
        float spread = clamp(.54f * stroke.brake + .4f * std::abs(bank) + .32f * s * mirror * bank);
        Frame arm = chest;
        turn(arm.x, arm.z, s * (1.14f - 1.04f * spread));
        turn(arm.y, arm.z, s * (-.16f + .28f * spread));
        attach(fore, Chest, arm);
        turn(arm.x, arm.z, s * .19f);
        attach(fore + 1, fore, arm);
        Frame foot = axial(-.43f);
        turn(foot.x, foot.z, s * (.31f - .1f * stroke.effort) - .29f * sweep);
        turn(foot.y, foot.z, .43f * s + .64f * sweep);
        attach(hind, Hips, foot);
        turn(foot.x, foot.z, -.38f * sweep);
        attach(hind + 1, hind, foot);
    }
    return bones;
}
} // namespace

float Scene::sealDepth() const {
    return clamp(.5f + track(*sim, routeParameter(*sim)).z / 1100.f);
}

void Scene::seal() {
    static const Skin skin = loadSkin();
    if (skin.points.empty())
        return;
    float route = routeParameter(*sim);
    V3 centre = track(*sim, route);
    float size = 162.5f * std::min(1.f, sim->width / 1400.f);
    if (schoolProjection(centre, sim->width).y < -size)
        return;
    auto bones = pose(*sim, skin, size, route);
    std::vector<Vertex> samples;
    samples.reserve(skin.points.size());
    for (const auto &v : skin.points) {
        V3 p{float(v.p[0]), float(v.p[1]), float(v.p[2])};
        V3 n{float(v.n[0]), float(v.n[1]), float(v.n[2])};
        V3 point{}, normal{};
        for (int k = 0; k < 4; ++k) {
            if (!v.weight[k])
                continue;
            auto &b = bones[v.joint[k]];
            point += b.point(p * (1.f / 32767)) * (v.weight[k] / 255.f);
            normal += b.direction(n) * v.weight[k];
        }
        point = centre + point * size;
        normal = norm(normal);
        V2 q = cam->screen(schoolProjection(point, sim->width));
        float albedo = v.grey / 255.f;
        float diffuse = .16f + .84f * clamp(.38f - .62f * normal.y + .16f * normal.z);
        float rim = 1.f - clamp(dot(normal, norm(V3{0, 0, 1580} - point)));
        float sheen = rim * rim * clamp(-normal.y + .25f);
        float coat = albedo * albedo * diffuse;
        float highlight = clamp(dot(normal, norm(V3{-.15f, -.77f, .62f})));
        sheen += .38f * std::pow(highlight, 18.f);
        // V carries view depth for the vault's water and light shafts in world.frag.
        samples.push_back({q.x, q.y, 2.f, 1024.f + point.z, .63f * coat + .13f * sheen,
                           .74f * coat + .23f * sheen, .8f * coat + .28f * sheen, 1.f});
    }
    // The vault uses painter's order. Cull the far side before sorting the
    // visible triangles so nearer flippers overlap the body through a roll.
    struct Face {
        uint16_t a, b, c;
        float z;
    };
    std::vector<Face> faces;
    faces.reserve(skin.indices.size() / 6);
    for (size_t i = 0; i < skin.indices.size(); i += 3) {
        auto a = skin.indices[i], b = skin.indices[i + 1], c = skin.indices[i + 2];
        auto pos = [&](int j) { return V2{samples[j].x, samples[j].y}; };
        V2 u = pos(b) - pos(a), v = pos(c) - pos(a);
        // The muzzle has overlapping double-sided patches around the jaw.
        if (u.x * v.y < u.y * v.x || skin.points[a].joint[0] == Head)
            faces.push_back({a, b, c, samples[a].v + samples[b].v + samples[c].v});
    }
    std::sort(faces.begin(), faces.end(), [](Face a, Face b) { return a.z < b.z; });
    mesh.vertices.reserve(faces.size() * 3);
    for (auto face : faces)
        mesh.vertices.insert(mesh.vertices.end(), {samples[face.a], samples[face.b], samples[face.c]});
}
} // namespace tank
