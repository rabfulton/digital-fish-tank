#include "swimmer.hpp"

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
using Skin = swimmer::Skin<JointCount, 1>;
using swimmer::Frame;
using swimmer::turn;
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
    bool left = sim.seal.key & 1;
    float span = std::min(1.5f, sim.width / worldW) * (left ? 1.f : -1.f);
    p.x *= span;
    // Line the descent up with this seed's opening, then blend back into
    // the bank. The same curve drives pose, speed and bubble release.
    if (t < 5.f) {
        float opening = (sim.polynyaX[left ? 0 : 2] - .5f) * sim.width;
        float offset = opening / schoolScale(-485.f) + 540.f * span;
        p.x += clamp(offset, -285.f, 285.f) * (1.f - smooth((t - 1.8f) / 3.2f));
    }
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
        // A slightly quicker first push settles into a longer final sweep.
        beat += .24f * std::sin(pi * clamp(beat / b.beats));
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
    stroke.brake = smooth(1 - std::abs(t - 7.85f) / 1.18f) + smooth(1 - std::abs(t - 14.1f) / 1.34f);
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
constexpr int samplesPerUnit = 16;
constexpr float step = 1.f / samplesPerUnit;
using RouteDistances = std::array<float, 19 * samplesPerUnit + 1>;
RouteDistances routeDistances(const Simulation &sim) {
    // Stop a unit before the end of the spline, out of view above the ice.
    RouteDistances arc{};
    V3 last = track(sim, 0);
    for (size_t i = 1; i < arc.size(); ++i) {
        V3 p = track(sim, i * step);
        arc[i] = arc[i - 1] + length(p - last);
        last = p;
    }
    return arc;
}
float parameterAtDistance(const RouteDistances &arc, float target) {
    target = clamp(target, 0.f, arc.back());
    auto end = std::lower_bound(arc.begin() + 1, arc.end(), target);
    int i = int(end - arc.begin()) - 1;
    return step * (i + (target - arc[i]) / (arc[i + 1] - arc[i]));
}

float routeParameter(const RouteDistances &arc, float age) {
    return parameterAtDistance(arc, arc.back() * distanceAt(age));
}

std::array<Frame, JointCount> pose(const Simulation &sim, const Skin &skin, float size,
                                   const RouteDistances &arc, float sealAge) {
    float t = sealAge;
    float distance = arc.back() * distanceAt(t);
    float route = parameterAtDistance(arc, distance);
    auto sample = [&](float d) { return track(sim, parameterAtDistance(arc, d)); };
    float mirror = sim.seal.key & 1 ? 1.f : -1.f;
    auto stroke = strokeAt(t);
    float bank = smooth(1 - std::abs(route - 7.95f) / 2.65f) + smooth(1 - std::abs(route - 13.8f) / 2.4f);
    float lean = mix(.73f, 1.03f, random01(sim.seal.key + 81));
    float drift = mix(-.72f, .27f, random01(sim.seal.key + 82));
    auto axial = [&](float x) {
        // Measure along the curve in body lengths. Let the nose lead, but
        // smooth the tightest bends over the width of the shoulders.
        // Keep a nonzero chord even before the tail has entered the route.
        float along = clamp(distance + (.72f * x + .09f * stroke.brake) * size, 0.f, arc.back());
        V3 f = norm(sample(along + .28f * size) - sample(along - .28f * size));
        // During a steep plunge the horizontal heading is poorly defined.
        V3 side{-f.z, 0, f.x + mirror * smooth(1.f - route / 4.f)};
        side = norm(side - f * dot(side, f));
        V3 up{f.y * side.z - f.z * side.y, f.z * side.x - f.x * side.z, f.x * side.y - f.y * side.x};
        float roll = .13f * std::sin(route * 1.25f + x) + lean * bank +
                     drift * smooth(1 - std::abs(t + .42f * x - 11.55f) / 2.25f);
        turn(up, side, roll * mirror);
        float aft = clamp(-x / .49f);
        // Propagate the push down the spine, including its decay into glide.
        auto hip = strokeAt(t - .23f * aft);
        float wave = std::cos(hip.phase + .97f);
        turn(f, side, -.64f * aft * hip.effort * wave);
        return Frame{f, up, side, {}};
    };
    std::array<Frame, JointCount> bones;
    // The bind pose lifts the nose by 6.5% of a body length. Lower the
    // neck into line with the chest and let the seal look into slow turns.
    float tuck = 1.f - .28f * stroke.brake;
    Frame chest = axial(0), neck = axial(.22f), head = axial(.4f);
    turn(chest.x, chest.y, -.06f * tuck);
    turn(neck.x, neck.y, -.32f * tuck);
    turn(head.x, head.y, -.12f * tuck);
    bones[Root] = bones[Chest] = chest;
    swimmer::attach(bones, skin, Neck, Chest, neck);
    swimmer::attach(bones, skin, Head, Neck, head);
    for (int j = Spine1; j <= Hips; ++j)
        swimmer::attach(bones, skin, j, j == Spine1 ? Chest : j - 1, axial(skin.pivot[j].x - .04f));
    auto ankle = strokeAt(t - .24f);
    auto tip = strokeAt(t - .35f);
    float sweep = std::sin(ankle.phase + 1.1f) * ankle.effort;
    float trail = std::sin(tip.phase + 1.1f) * tip.effort;
    for (int s : {-1, 1}) {
        int fore = s < 0 ? ForeL : ForeR, hind = s < 0 ? HindL : HindR;
        float spread =
            clamp(.43f * strokeAt(t - .14f * s * mirror).brake + (.36f + .28f * s * mirror) * bank);
        Frame arm = chest;
        turn(arm.x, arm.z, s * (1.14f - 1.04f * spread));
        turn(arm.y, arm.z, s * (-.16f + .28f * spread));
        swimmer::attach(bones, skin, fore, Chest, arm);
        turn(arm.x, arm.z, s * (.19f - .32f * spread));
        turn(arm.y, arm.z, s * .25f * spread);
        swimmer::attach(bones, skin, fore + 1, fore, arm);
        Frame foot = axial(-.43f);
        float fan = .33f - .24f * std::max(0.f, s * sweep);
        turn(foot.x, foot.z, s * fan - .18f * sweep);
        turn(foot.y, foot.z, .37f * s + .54f * sweep);
        swimmer::attach(bones, skin, hind, Hips, foot);
        turn(foot.x, foot.z, -.36f * trail);
        turn(foot.y, foot.z, .23f * trail);
        swimmer::attach(bones, skin, hind + 1, hind, foot);
    }
    return bones;
}
} // namespace

float Scene::sealDepth() const {
    float age = std::max(0.f, sim->seal.age + subTickOffset());
    return clamp(.5f + track(*sim, routeParameter(routeDistances(*sim), age)).z / 1100.f);
}

void Scene::seal() {
    static const Skin skin = Skin::load("seal.mesh", 0x314c4553);
    if (skin.points.empty())
        return;
    float sealAge = std::max(0.f, sim->seal.age + subTickOffset());
    auto arc = routeDistances(*sim);
    float route = routeParameter(arc, sealAge);
    V3 centre = track(*sim, route);
    float size = 162.5f * std::min(1.f, sim->width / 1400.f);
    if (schoolProjection(centre, sim->width).y < -size)
        return;
    // Reconstruct each release along the actual dive. The bubbles inherit
    // a little momentum, then separate and rise even as the seal turns.
    if (sealAge < 8.f) {
        constexpr uint32_t particles = 1050;
        for (uint32_t i = 0; i < particles; ++i) {
            uint32_t key = hash(sim->seal.key + i * 6571u);
            float born = 1.5f + 2.35f * (i + random01(key)) / particles;
            float age = sealAge - born;
            float lifetime = 1.6f + 2.6f * random01(key + 1);
            if (age < 0 || age > lifetime)
                continue;
            V3 origin = track(*sim, routeParameter(arc, born));
            V2 p = schoolProjection(origin, sim->width);
            float release = 1.f - smooth((p.y - 250.f) / 215.f);
            if (p.y < 0 || release < random01(key + 2))
                continue;
            V3 next = track(*sim, routeParameter(arc, born + .02f));
            V2 velocity = (schoolProjection(next, sim->width) - p) * 50.f;
            float kick = 1.f - std::exp(-age * 4.f);
            float spread = (random01(key + 3) + random01(key + 4) - 1.f) * size;
            p += velocity * (.1f * kick) - norm(velocity) * (.24f * size);
            float r = random01(key + 5);
            p.x += spread * (.16f + .15f * kick) + (3.f + 6.f * age) * std::sin(4.f * age + i);
            p.y -= (age - .25f * kick) * (25.f + 59.f * r);
            float alpha = smooth(age * 10.f) * smooth((lifetime - age) * 1.7f) *
                          smooth((p.y - sim->vaultCeiling(p.x, .5f + origin.z / 1100.f)) / 40.f);
            float radius = .65f + 1.75f * r * r;
            if (alpha > .01f) {
                Color glint{.38f, .9f, 1.25f};
                disc(p, radius, radius * .86f, glint.alpha(.81f * alpha), glint.alpha(0), 0, 6);
                if (r > .7f)
                    glow(p, radius * 3.8f, glint.alpha(.085f * alpha));
            }
        }
    }
    auto bones = pose(*sim, skin, size, arc, sealAge);
    swimmer::draw(mesh, *cam, skin, bones, centre, size, Head);
}
} // namespace tank
