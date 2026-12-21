#include "voyage_camera.hpp"

namespace tank::voyage {
namespace {
constexpr float deg = pi / 180.f;
// clang-format off
const ShotSpec specs[] = {
    //            offset              aim               fov  dutch  eyeHz zeta  aimS  min  max  orbit weight
    /*HighChase*/ {{-1.65f, 1.32f, .69f}, {1.0f, 0, 0},     45, .00f, .22f, .72f, .50f, 14, 24, 0,    3.0f},
    /*TopDown  */ {{-.1f, 3.1f, 0},     {.8f, 0, 0},      38, .00f, .18f, .85f, .60f, 10, 18, 0,    2.0f},
    /*SideTrack*/ {{.1f, .12f, 2.0f},    {.9f, -.1f, 0},   42, .00f, .25f, .70f, .45f, 12, 22, 0,    3.0f},
    /*LowQuart */ {{-1.18f, -.82f, 1.23f},  {0, .2f, 0},      50, .06f, .30f, .65f, .35f,  7, 12, 0,    1.2f},
    /*Orbit    */ {{0, .8f, 2.35f},     {.3f, 0, 0},      44, .03f, .20f, .80f, .50f, 15, 25, .12f, 1.5f},
    /*FlyBy    */ {{0, .5f, 2.1f},      {.4f, 0, 0},      40, .00f, .42f, 1.0f, .30f,  8, 12, 0,    1.0f},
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

float Director::duration() const {
    // The pass is timed to the swimming speed, independent of the hold time.
    if (shot == Shot::FlyBy)
        return shotDuration;
    // Let the tracking shots absorb most of the pacing change. Low angles
    // serve as short transitions. Keep time to settle after a long glide.
    float delta = float(tuning.shotSeconds - defaultShotSeconds) / defaultShotSeconds;
    float scale = 1.f + delta * (shot == Shot::LowQuarter ? .35f : 1.15f);
    return std::max(shotDuration * scale, blendDuration + 1.f);
}

void Director::resume() {
    if (!tuning.autoDirect && shot != Shot::FlyBy)
        shotTime = 0;
    manualOverride = false;
    tuning.autoDirect = true;
}

void Director::requestShot(Shot s, bool cut) {
    pendingShot = int(s);
    pendingCut = cut;
}

Shot Director::pickNext(const Subject &s) {
    // Approach overhead from behind so lining up the turtle with the top of
    // the frame never requires turning the horizon upside down. Establish a
    // side view before a pass to leave time for the turtle to overtake us.
    float weights[int(Shot::Count)]{};
    float total = 0;
    for (int i = 0; i < int(Shot::Count); ++i) {
        Shot next = Shot(i);
        if (next == shot || next == prevShot || !tuning.viewEnabled(next))
            continue;
        if (next == Shot::TopDown && rig.offset.x > -.85f)
            continue;
        if (shot == Shot::TopDown && next == Shot::SideTrack)
            continue;
        if (next == Shot::FlyBy && shot != Shot::SideTrack && shot != Shot::Orbit)
            continue;
        float w = specs[i].weight;
        if (next == Shot::FlyBy)
            w = rig.offset.x < -.55f ? 0.f : w * 2.5f * clamp(length(s.velocity) / .65f);
        if (next == Shot::Orbit)
            w *= 1.f + s.glide + clamp(std::abs(s.yawRate) / .14f);
        if (next == Shot::SideTrack)
            w *= 1.f + .6f * clamp((length(s.velocity) - .6f) / .35f);
        weights[i] = w;
        total += w;
    }
    float r = random() * total;
    for (int i = 0; i < int(Shot::Count); ++i) {
        if (r < weights[i])
            return Shot(i);
        r -= weights[i];
    }
    // The enabled views are all excluded by the pacing rules: take any other enabled one, else stay.
    for (int i = 0; i < int(Shot::Count); ++i)
        if (Shot(i) != shot && tuning.viewEnabled(Shot(i)))
            return Shot(i);
    return shot;
}

Director::Rig Director::targetRig() const {
    const ShotSpec &spec = shotSpec(shot);
    V3 o = spec.offset;
    o.z *= side;
    if (shot == Shot::Orbit) {
        o = {spec.offset.z * std::cos(orbitAngle), o.y, spec.offset.z * std::sin(orbitAngle)};
    } else if (shot == Shot::FlyBy) {
        // Glide ahead first. The cosine slows the camera to approximately
        // stationary at mid-pass, then eases back into tracking. Staying in
        // the heading frame also keeps a turning swimmer safely in view.
        float entry = clamp(.45f * shotDuration, .75f * blendDuration, blendDuration);
        float u = clamp((shotTime - entry) / (shotDuration - entry));
        o.x = passReach * std::cos(pi * u);
    }
    return {o, spec.aim, spec.fovDeg * deg, spec.dutch * side, spec.eyeHz, spec.eyeZeta,
            spec.aimSmooth, shot == Shot::TopDown ? 1.f : 0.f};
}

void Director::beginShot(Shot next, const Subject &subject, bool cut) {
    manualOverride = false;
    prevShot = shot;
    start = rig;
    shot = next;
    shotTime = blendTime = blendDuration = 0;
    const ShotSpec &spec = shotSpec(next);
    shotDuration = mix(spec.minDuration, spec.maxDuration, random());

    // Keep the visible side, including when leaving an orbit or a pass.
    // The direction is free to change when coming down from overhead.
    side = std::abs(start.offset.z) > .05f ? std::copysign(1.f, start.offset.z)
                                          : (random() < .5f ? -1.f : 1.f);
    if (next == Shot::Orbit) {
        orbitAngle = cut ? random() * 2 * pi : std::atan2(start.offset.z, start.offset.x);
        // From a lateral shot, favour the arc toward the tail.
        if (start.offset.x < -.8f || cut)
            side = random() < .5f ? -1.f : 1.f;
    }
    if (next == Shot::FlyBy) {
        // A single power stroke can briefly double the cruising speed.
        // Limit its influence on the length of the entire pass.
        float speed = clamp(length(subject.velocity), .60f, .80f);
        float passTime = cut ? shotDuration : shotDuration - std::min(4.5f, .45f * shotDuration);
        passReach = clamp(speed * passTime / pi, 1.1f, 2.35f);
    }
    Rig target = targetRig();
    if (!cut) {
        // Estimate the actual 3-D arc. Smootherstep peaks at 1.875x its
        // mean rate. Allow extra time for a change of horizon overhead.
        float arc = std::acos(clamp(dot(norm(start.offset), norm(target.offset)), -1.f, 1.f));
        blendDuration = clamp(arc / .22f, 4.5f, 10.f);
        if (start.overhead != target.overhead)
            blendDuration = std::max(blendDuration, 6.5f);
        if (next == Shot::FlyBy) {
            // A manual pass can begin well behind the turtle. Get most of
            // the way around before slowing, then leave time to be passed.
            shotDuration = std::max(shotDuration, .75f * blendDuration + 4.5f);
            passReach = std::min(passReach, .8f * (shotDuration - .75f * blendDuration) / pi);
        }
        return;
    }
    rig = target;
    headingYaw.reset(subject.yaw);
    eye.reset(subject.position + headingFrame(subject.yaw + tuning.orbitOffset, rig.offset * subject.length));
    aim.reset(subject.position + headingFrame(subject.yaw, rig.aim * (.31f * subject.length)) +
              subject.velocity * .19f);
    eye.velocity = aim.velocity = subject.velocity;
    fov.reset(rig.fov);
    dutch.reset(rig.dutch);
    rollRate = 0;
    framingBoost.reset(0);
    shellPush.reset({});
}

CameraView Director::finish(const Subject &s, float aspect, float dt, bool cut,
                            float (*floorAt)(void *, float, float), void *ctx) {
    const ShotSpec &spec = shotSpec(shot);
    // Lazy heading: the rig swings round well after the animal turns.
    float yawTarget = headingYaw.value + wrapAngle(s.yaw - headingYaw.value);
    float yaw = headingYaw.step(yawTarget, tuning.headingLag, dt);
    if (shot == Shot::Orbit)
        orbitAngle += spec.orbitRate * side * dt;

    rig = targetRig();
    if (blendTime < blendDuration) {
        blendTime += dt;
        float u = clamp(blendTime / blendDuration);
        float t = u * u * u * (u * (u * 6 - 15) + 10);
        // Great-circle arc about the animal. Interpolate the radius
        // separately to keep the camera outside the shell.
        V3 a = norm(start.offset), b = norm(rig.offset);
        V3 axis = cross(a, b);
        float angle = std::atan2(length(axis), dot(a, b));
        V3 dir = Quat::axisAngle(axis, angle * t).rotate(a);
        rig.offset = dir * mix(length(start.offset), length(rig.offset), t);
        rig.aim = lerp(start.aim, rig.aim, t);
        rig.eyeHz = mix(start.eyeHz, rig.eyeHz, t);
        rig.zeta = mix(mix(start.zeta, rig.zeta, t), .95f, std::sin(pi * t));
        rig.aimSmooth = mix(start.aimSmooth, rig.aimSmooth, t);
        // Level early on the descent, before the horizon comes back into frame.
        float level = rig.overhead < start.overhead ? smooth01(u / .60f) : smooth01(u);
        rig.overhead = mix(start.overhead, rig.overhead, level);
        float lens = smooth01((u - .25f) / .6f);
        rig.fov = mix(start.fov, rig.fov, lens);
        rig.dutch = mix(start.dutch, rig.dutch, lens);
    }
    // Compensate for tracking lag less on a stiffer rig, especially mid-pass.
    V3 eyeGoal = s.position + headingFrame(yaw + tuning.orbitOffset, rig.offset * s.length) +
                 s.velocity * (.15f / rig.eyeHz);
    V3 aimIdeal = s.position + headingFrame(yaw, rig.aim * (.31f * s.length)) + s.velocity * .19f;
    // Soft shell around the subject: ease the eye's inward relative velocity to
    // zero before it reaches the hard limit below (no snap, just a brake).
    {
        V3 radial = eye.value - s.position;
        float range = length(radial);
        float p = clamp((2.4f * s.length / 1.1f - range) / (.9f * s.length / 1.1f));
        if (p > 0 && range > .001f) {
            V3 out = radial * (1.f / range);
            float inward = std::max(0.f, -dot(eye.velocity - s.velocity, out));
            eye.velocity += out * ((inward * 8.f + 1.5f) * p * p * dt);
        }
    }
    V3 e = eye.step(eyeGoal, rig.eyeHz, rig.zeta, dt);

    // Framing guard: if the subject drifts toward the edge, tighten the aim.
    V3 toSubject = norm(s.position - e);
    V3 lookDir = norm(aim.value - e);
    float off = std::acos(clamp(dot(toSubject, lookDir), -1.f, 1.f));
    float limit = fov.value * .30f;
    float boost = framingBoost.step(clamp((off - limit) / limit), .25f, dt);
    V3 a = aim.step(aimIdeal, rig.aimSmooth * (1.f - .8f * boost), dt);

    // Handheld sway: tiny low-frequency translation + aim wobble.
    float hh = tuning.handheld * s.length;
    V3 sway{.05f * drift(time * .31f, 1.f), .04f * drift(time * .27f, 2.f), .05f * drift(time * .23f, 3.f)};
    V3 wobble{.03f * drift(time * .41f, 4.f), .03f * drift(time * .37f, 5.f), .03f * drift(time * .33f, 6.f)};
    e += sway * hh;
    a += wobble * hh;

    // Keep the spring outside the shell on close fly-bys and crossovers.
    V3 radial = e - s.position;
    float range = length(radial);
    constexpr float nearLimit = 1.56f;
    // Applied as a smoothed offset (never edits the sprung state) so crossings,
    // especially as the animal swims past, don't snap the picture.
    V3 push{};
    if (range < nearLimit) {
        V3 out = range > .001f ? norm(radial) : V3{0, 1, 0};
        push = out * (nearLimit - range);
    }
    shellPush.step(push, .1f, dt);
    e += shellPush.value;
    if (length(e - s.position) < nearLimit - .1f) // safety net only
        e = s.position + norm(e - s.position) * (nearLimit - .1f);

    // Seabed clearance at the eye and along the sight line (bommies occlude).
    float floorY = floorAt(ctx, e.x, e.z);
    float minY = floorY + tuning.clearance;
    for (float t : {.25f, .5f, .75f}) {
        V3 p = lerp(e, s.position, t);
        float rise = floorAt(ctx, p.x, p.z) + .78f - p.y;
        if (rise > 0)
            minY = std::max(minY, e.y + rise / (1 - t));
    }
    // Soft clearance: the lift eases in/out instead of snapping; a hard floor stays as a safety net.
    float need = std::max(0.f, minY - e.y);
    if (cut)
        lift.reset(need);
    lift.step(need, need > lift.value ? .25f : .7f, dt);
    e.y += std::max(0.f, lift.value);
    e.y = std::max(e.y, floorY + .55f);

    // Bound angular lead during a surge, including when zoomed in.
    V3 delta = a - s.position;
    float maxLead = clamp((length(s.position - e) - 1.4f) * .44f, .025f, .31f);
    if (length(delta) > maxLead)
        a = s.position + norm(delta) * maxLead;
    V3 f = norm(a - e);
    // Rotate the horizon throughout a move to/from overhead. Deriving it
    // solely from the look direction leaves all the roll to the last moment.
    // Keep the reef level while the horizon is still in the picture.
    float overhead = std::min(rig.overhead, smooth01((-f.y - .52f) / .44f));
    V3 hint = lerp({0, 1, 0}, headingFrame(yaw, {1, 0, 0}), overhead);
    V3 right = norm(cross(f, hint));
    float roll = dutch.step(rig.dutch + .01f * tuning.handheld * drift(time * .19f, 7.f), 1.5f, dt);
    V3 u = cross(right, f) * std::cos(roll) + right * std::sin(roll);
    if (!cut) {
        V3 prior = norm(lastUp - f * dot(lastUp, f));
        float error = std::atan2(dot(cross(prior, u), f), dot(prior, u));
        float wanted = clamp(2.f * error, -15 * deg, 15 * deg);
        rollRate = mix(rollRate, wanted, approach(4.f, dt));
        u = Quat::axisAngle(f, rollRate * dt).rotate(prior);
    }
    lastUp = u;
    float fovY = fov.step(rig.fov * (1.f + .015f * drift(time * .11f, 8.f)), 2.5f, dt);

    // Maintain enough vertical field for the whole animal during a close
    // approach. The aim offset consumes part of the available half-angle.
    float distance = length(s.position - e);
    float fit = 2.f * std::asin(clamp((.61f + length(a - s.position)) / distance));
    if (cut)
        fitFov.reset(fit);
    fitFov.step(fit, fit > fitFov.value ? .2f : 1.2f, dt);
    fovY = std::max(fovY, fitFov.value);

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
