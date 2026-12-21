#include "voyage_camera.hpp"

namespace tank::voyage {
namespace {
constexpr float deg = pi / 180.f;
// clang-format off
const ShotSpec specs[] = {
    //            offset              aim               fov  dutch  eyeHz zeta  aimS  min  max  orbit weight cut
    /*HighChase*/ {{-1.65f, 1.32f, .69f}, {1.0f, 0, 0},     45, .00f, .22f, .72f, .50f, 14, 24, 0,    3.0f, true},
    /*TopDown  */ {{-.1f, 3.1f, 0},     {.8f, 0, 0},      38, .00f, .18f, .85f, .60f, 10, 18, 0,    2.0f, true},
    /*SideTrack*/ {{.1f, .12f, 2.0f},    {.9f, -.1f, 0},   42, .00f, .25f, .70f, .45f, 12, 22, 0,    3.0f, true},
    /*LowQuart */ {{-1.18f, -.82f, 1.23f},  {0, .2f, 0},      50, .06f, .30f, .65f, .35f,  7, 12, 0,    1.2f, true},
    /*Orbit    */ {{0, .8f, 2.35f},     {.3f, 0, 0},      44, .03f, .20f, .80f, .50f, 15, 25, .12f, 1.5f, false},
    /*FlyBy    */ {{0, .5f, 2.1f},      {.4f, 0, 0},      40, .00f, .00f, 1.0f, .30f,  8, 12, 0,    1.0f, true},
};
// clang-format on
V3 headingFrame(float yaw, V3 local) {
    // Heading frame: +X forward along yaw, +Y world up, +Z right.
    return Quat::axisAngle({0, 1, 0}, yaw).rotate(local);
}
} // namespace

const ShotSpec &shotSpec(Shot s) {
    return specs[int(s)];
}

Director::Director(uint32_t seed) : rng(hash(seed ^ 0x9e3779b9u)) {}

float Director::random() {
    rng = hash(rng + 0x6d2b79f5u);
    return float(rng & 0xffffff) / float(0x1000000);
}

void Director::requestShot(Shot s, bool cut) {
    pendingShot = int(s);
    pendingCut = cut;
}

Shot Director::pickNext() {
    float total = 0;
    for (int i = 0; i < int(Shot::Count); ++i)
        if (i != int(shot))
            total += specs[i].weight;
    float r = random() * total;
    for (int i = 0; i < int(Shot::Count); ++i) {
        if (i == int(shot))
            continue;
        r -= specs[i].weight;
        if (r <= 0)
            return Shot(i);
    }
    return Shot::HighChase;
}

V3 Director::idealEye(const Subject &s, float yaw) const {
    const ShotSpec &spec = shotSpec(shot);
    if (shot == Shot::FlyBy)
        return s.position +
               headingFrame(tuning.orbitOffset, flyAnchor - s.position) * (s.length / flyDistance);
    V3 o = spec.offset * s.length;
    o.z *= side;
    if (shot == Shot::Orbit) {
        float r = std::sqrt(o.x * o.x + o.z * o.z);
        o = {r * std::cos(orbitAngle), o.y, r * std::sin(orbitAngle)};
    }
    return s.position + headingFrame(yaw + tuning.orbitOffset, o);
}

V3 Director::idealAim(const Subject &s, float yaw) const {
    V3 a = shotSpec(shot).aim * s.length;
    // Lead room: aim slightly ahead along actual velocity so the subject sits
    // behind frame centre and "swims into" the picture.
    return s.position + headingFrame(yaw, a) * .31f + s.velocity * .19f;
}

bool Director::beginShot(Shot next, const Subject &subject, bool cut) {
    // A parked tripod can't be reached by drifting; always cut into it.
    cut = cut || next == Shot::FlyBy || shot == Shot::FlyBy;
    shot = next;
    shotTime = 0;
    const ShotSpec &spec = shotSpec(next);
    shotDuration = mix(spec.minDuration, spec.maxDuration, random());
    side = random() < .5f ? -1.f : 1.f;
    orbitAngle = random() * 2 * pi;
    if (next == Shot::FlyBy) {
        // Park the camera ahead of the path, off to one side; the subject passes it
        // around the middle of the shot.
        flyDistance = subject.length;
        float lead = std::max(2.f, length(subject.velocity) * shotDuration * .5f);
        V3 f = headingFrame(subject.yaw, {1, 0, 0});
        V3 r = headingFrame(subject.yaw, {0, 0, side});
        flyAnchor = subject.position + f * lead + r * (spec.offset.z * subject.length) +
                    V3{0, spec.offset.y * subject.length, 0};
    }
    // Cutting across opposing viewpoints avoids flying through the shell.
    if (!cut) {
        V3 from = norm(eye.value - subject.position);
        V3 to = norm(idealEye(subject, subject.yaw) - subject.position);
        cut = dot(from, to) < -.28f;
    }
    if (cut) {
        headingYaw.reset(subject.yaw);
        eye.reset(idealEye(subject, subject.yaw));
        aim.reset(idealAim(subject, subject.yaw));
        // Pre-roll: start moving with the subject so the first frames aren't static.
        if (next != Shot::FlyBy)
            eye.velocity = subject.velocity;
        aim.velocity = subject.velocity;
        fov.reset(spec.fovDeg * deg);
        dutch.reset(spec.dutch * side);
        up.reset(next == Shot::TopDown ? headingFrame(subject.yaw, {1, 0, 0}) : V3{0, 1, 0});
        framingBoost.reset(0);
    }
    return cut;
}

CameraView Director::finish(const Subject &s, float aspect, float dt, bool cut,
                            float (*floorAt)(void *, float, float), void *ctx) {
    const ShotSpec &spec = shotSpec(shot);
    // Lazy heading: the rig swings round well after the animal turns.
    float yawTarget = headingYaw.value + wrapAngle(s.yaw - headingYaw.value);
    float yaw = headingYaw.step(yawTarget, tuning.headingLag, dt);
    if (shot == Shot::Orbit)
        orbitAngle += spec.orbitRate * side * dt;

    // Eye on a bungee (FlyBy: locked-off tripod, i.e. stiff and damped).
    V3 eyeGoal = idealEye(s, yaw);
    if (shot != Shot::FlyBy)
        eyeGoal += s.velocity * .63f;
    float hz = shot == Shot::FlyBy ? 1.5f : spec.eyeHz;
    V3 e = eye.step(eyeGoal, hz, spec.eyeZeta, dt);

    // Framing guard: if the subject drifts toward the edge, tighten the aim.
    V3 toSubject = norm(s.position - e);
    V3 lookDir = norm(aim.value - e);
    float off = std::acos(clamp(dot(toSubject, lookDir), -1.f, 1.f));
    float limit = fov.value * .30f;
    float boost = framingBoost.step(clamp((off - limit) / limit), .25f, dt);
    V3 a = aim.step(idealAim(s, yaw), spec.aimSmooth * (1.f - .8f * boost), dt);

    // Handheld sway: tiny low-frequency translation + aim wobble.
    float hh = tuning.handheld * s.length;
    V3 sway{.05f * drift(time * .31f, 1.f), .04f * drift(time * .27f, 2.f), .05f * drift(time * .23f, 3.f)};
    V3 wobble{.03f * drift(time * .41f, 4.f), .03f * drift(time * .37f, 5.f), .03f * drift(time * .33f, 6.f)};
    e += sway * hh;
    a += wobble * hh;

    // Keep the spring outside the shell on close fly-bys and crossovers.
    // Remove velocity towards the subject so the next step follows the arc.
    V3 radial = e - s.position;
    float range = length(radial);
    constexpr float nearLimit = 1.48f;
    if (range < nearLimit) {
        V3 out = range > .001f ? norm(radial) : V3{0, 1, 0};
        e = s.position + out * nearLimit;
        eye.value = e - sway * hh;
        eye.velocity += out * std::max(0.f, dot(s.velocity - eye.velocity, out));
    }

    // Seabed clearance at the eye and along the sight line (bommies occlude).
    float minY = floorAt(ctx, e.x, e.z) + tuning.clearance;
    for (float t : {.25f, .5f, .75f}) {
        V3 p = lerp(e, s.position, t);
        float lift = floorAt(ctx, p.x, p.z) + .78f - p.y;
        if (lift > 0)
            minY = std::max(minY, e.y + lift / (1 - t));
    }
    if (e.y < minY) {
        e.y = minY;
        eye.value.y = std::max(eye.value.y, minY - sway.y * hh);
        eye.velocity.y = std::max(eye.velocity.y, 0.f);
    }

    // Bound angular lead during a surge, including when zoomed in.
    V3 delta = a - s.position;
    float maxLead = clamp((length(s.position - e) - 1.4f) * .44f, .025f, .31f);
    if (length(delta) > maxLead)
        a = s.position + norm(delta) * maxLead;
    V3 f = norm(a - e);
    float down = smooth01((-f.y - .70f) / .25f);
    V3 upGoal = norm(lerp({0, 1, 0}, headingFrame(yaw, {1, 0, 0}), down));
    V3 u = norm(up.step(upGoal, .8f, dt));
    float roll = dutch.step(spec.dutch * side + .01f * tuning.handheld * drift(time * .19f, 7.f), 1.5f, dt);
    if (std::abs(dot(f, u)) > .999f)
        u = lastUp;
    V3 r = norm(cross(f, u));
    u = norm(cross(r, f) * std::cos(roll) + r * std::sin(roll));
    // Near vertical, a tiny change in the view axis can reverse projected
    // world-up. Transport the previous horizon and ease out any excess roll.
    if (!cut) {
        V3 prior = norm(lastUp - f * dot(lastUp, f));
        float angle = std::atan2(dot(cross(prior, u), f), dot(prior, u));
        float maxRoll = 1.1f * dt;
        if (std::abs(angle) > maxRoll)
            u = Quat::axisAngle(f, clamp(angle, -maxRoll, maxRoll)).rotate(prior);
    }
    lastUp = u;
    float fovY = fov.step(spec.fovDeg * deg * (1.f + .015f * drift(time * .11f, 8.f)), 2.5f, dt);

    // Maintain enough vertical field for the whole animal during a close
    // approach. The aim offset consumes part of the available half-angle.
    float distance = length(s.position - e);
    float fit = 2.f * std::asin(clamp((.61f + length(a - s.position)) / distance));
    fovY = std::max(fovY, fit);

    CameraView v;
    v.eye = e;
    v.aim = a;
    v.up = u;
    v.fovY = fovY;
    v.view = M4::lookAt(e, a, u);
    v.proj = M4::perspective(fovY, aspect, .05f, 400.f);
    v.shot = shot;
    v.cutThisFrame = cut;
    return v;
}
} // namespace tank::voyage
