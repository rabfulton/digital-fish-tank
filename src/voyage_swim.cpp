#include "voyage_swim.hpp"

namespace tank::voyage {

Quat Swimmer::orientation() const {
    // Intrinsic yaw (about +Y), then pitch (about local +Z), then roll (about local +X).
    return Quat::axisAngle({0, 1, 0}, yaw) * Quat::axisAngle({0, 0, 1}, pitch) *
           Quat::axisAngle({1, 0, 0}, bank);
}

static float wrappedOrigin(int64_t cells) {
    constexpr int64_t period = int64_t(kPeriod / kRebase);
    int64_t m = ((cells % period) + period) % period;
    return float(m) * kRebase;
}
float Swimmer::originX() const {
    return wrappedOrigin(originCellsX);
}
float Swimmer::originZ() const {
    return wrappedOrigin(originCellsZ);
}

// Flipper thrust profile over one stroke: a sharp power-downstroke impulse,
// a weak recovery, then coast. Integrates to ~1 per cycle.
static float thrust(float phase) {
    float p = std::fmod(phase, 2 * pi) / (2 * pi);
    float power = std::exp(-std::pow((p - .22f) / .11f, 2.f));
    float recovery = .18f * std::exp(-std::pow((p - .62f) / .1f, 2.f));
    return 3.2f * (power + recovery);
}

void step(Swimmer &s, const SwimTuning &tune, float dt) {
    dt = clamp(dt, 0.f, .1f);
    s.time += dt;
    s.lastRebase = {};

    // Occasionally skip strokes for a long outstretched glide (concept.mkv 0:18).
    float glideWish = clamp(drift(s.time * .045f, s.seed + 11.f) * 2.5f - 1.4f);
    s.glide = mix(s.glide, glideWish, approach(.6f, dt));
    float period = tune.strokePeriod * (1.f + .12f * drift(s.time * .07f, s.seed + 3.f));
    // During a glide, slow the phase near the "flippers back" part of the cycle.
    float hold = s.glide * smooth01(1.f - std::abs(std::fmod(s.phase, 2 * pi) / (2 * pi) - .5f) * 4.f);
    s.phase += 2 * pi / period * dt * (1.f - .92f * hold);

    // Speed: impulse thrust against quadratic drag, normalised so the mean is cruiseSpeed.
    float drag = 1.f / (tune.cruiseSpeed * period * .55f);
    float accel =
        thrust(s.phase) * (1.f - .9f * hold) * tune.cruiseSpeed / period * 2.5f - drag * s.speed * s.speed;
    s.speed = std::max(.15f, s.speed + accel * dt);

    // Heading: slow meander, a little stronger in glides ("lazy banking turns").
    float wishYawRate =
        tune.wanderYawRate * (drift(s.time * .06f, s.seed) + .4f * drift(s.time * .17f, s.seed + 5.f));
    s.yawRate = mix(s.yawRate, wishYawRate, approach(.8f, dt));
    s.yaw = wrapAngle(s.yaw + s.yawRate * dt);

    // Altitude: follow the floor with look-ahead, wandering within the band.
    V3 f = s.forward();
    V3 flat = norm(V3{f.x, 0, f.z});
    float altitude = mix(tune.minAltitude, tune.maxAltitude, .5f + .5f * drift(s.time * .035f, s.seed + 7.f));
    float floorHere = s.floorAt(s.position.x, s.position.z).height;
    V3 ahead = s.position + flat * tune.lookAhead;
    float floorAhead = s.floorAt(ahead.x, ahead.z).height;
    float wishY = std::max(floorHere, floorAhead) + altitude;
    float wishPitch =
        clamp(std::atan2(wishY - s.position.y, tune.lookAhead * 1.5f), -tune.maxPitch, tune.maxPitch);
    float newPitch = mix(s.pitch, wishPitch, approach(.9f, dt));
    s.pitchRate = (newPitch - s.pitch) / std::max(dt, 1e-4f);
    s.pitch = newPitch;

    // Bank into turns (coordinated turn: tan(bank) = v * yawRate / g, exaggerated).
    float wishBank = clamp(-std::atan(s.speed * s.yawRate * 6.f), -tune.maxBank, tune.maxBank);
    s.bank = mix(s.bank, wishBank, approach(1.2f, dt));

    s.position += s.forward() * (s.speed * dt);
    // Hard safety: never clip the floor.
    float floorNow = s.floorAt(s.position.x, s.position.z).height;
    s.position.y = std::max(s.position.y, floorNow + tune.minAltitude * .7f);

    // Floating origin.
    auto rebase = [&](float &coord, int64_t &cells, float &shift) {
        if (std::abs(coord) < kRebase)
            return;
        int64_t n = int64_t(std::trunc(coord / kRebase));
        coord -= float(n) * kRebase;
        cells += n;
        shift = -float(n) * kRebase;
    };
    rebase(s.position.x, s.originCellsX, s.lastRebase.x);
    rebase(s.position.z, s.originCellsZ, s.lastRebase.z);
}

// ---------------------------------------------------------------- turtle rig
namespace {
Quat pitchUp(float a) {
    return Quat::axisAngle({0, 0, 1}, a);
}
Quat yawRight(float a) {
    return Quat::axisAngle({0, 1, 0}, -a);
}
Quat rollRight(float a) {
    return Quat::axisAngle({1, 0, 0}, a);
}
} // namespace

void TurtleRigState::update(const Swimmer &s, float dt) {
    float turn = clamp(-s.yawRate / .25f, -1.f, 1.f);
    headYaw.step(.45f * turn + .12f * drift(s.time * .21f, s.seed + 2.f), .6f, dt);
    headPitch.step(-.06f + .05f * std::sin(s.phase + .6f) - .3f * s.pitchRate, .45f, dt);
    rudderYaw.step(-.3f * turn, .5f, dt);
}

std::array<M4, TurtleJointCount> turtlePose(const Swimmer &s, const TurtleRigState &rig,
                                            std::span<const V3, TurtleJointCount> pivots) {
    std::array<Quat, TurtleJointCount> world{};
    std::array<V3, TurtleJointCount> offset{};
    auto attach = [&](int j, Quat local) {
        int p = turtleParent[size_t(j)];
        world[size_t(j)] = world[size_t(p)] * local;
        // Keep the child's pivot glued to where the parent carries it.
        V3 carried = offset[size_t(p)] + world[size_t(p)].rotate(pivots[size_t(j)]);
        offset[size_t(j)] = carried - world[size_t(j)].rotate(pivots[size_t(j)]);
    };

    float phase = s.phase;
    // Positive yaw rotates +X towards -Z (animal's left), so negate for "right".
    float turn = clamp(-s.yawRate / .25f, -1.f, 1.f); // +1 = hard right
    float glide = s.glide;

    // Shell: tiny pitch rock from the stroke reaction (heave is in the path).
    world[TRoot] = Quat{};
    world[TShell] = pitchUp(.025f * std::cos(phase - .8f) * (1 - glide));
    offset[TShell] = pivots[TShell] - world[TShell].rotate(pivots[TShell]);

    // Head leads into turns and dips with pitch changes; springs give lag.
    float hy = rig.headYaw.value;
    float hp = rig.headPitch.value;
    attach(TNeck, yawRight(hy * .6f) * pitchUp(hp));
    attach(THead, yawRight(hy * .4f) * pitchUp(.04f));

    // Rear flippers act as rudders: yaw against the turn, trim with pitch.
    float rudder = rig.rudderYaw.value;
    for (int side : {-1, 1}) {
        float trim = .06f * std::sin(phase - .9f) * (1 - glide) - .4f * s.pitchRate;
        attach(side < 0 ? TRudderL : TRudderR,
               yawRight(rudder + .08f * side) * rollRight(-side * (.1f + trim)) * pitchUp(trim));
    }

    // Front flippers: three-segment chain, figure-eight stroke, tip lag,
    // fast power stroke (phase warp), feathered recovery, outstretched glide.
    for (int side : {-1, 1}) {
        int first = side < 0 ? TShoulderL : TShoulderR;
        // Outer flipper works harder in a turn.
        float amp = 1.f + .3f * side * -turn;
        for (int j = 0; j < 3; ++j) {
            float ph = phase - j * .31f;
            ph += .55f * std::sin(ph - .5f * pi) + .24f;
            float flap = ((.57f + .075f * j) * std::cos(ph) - .09f) * amp;
            float sweep = -.065f + .38f * std::cos(ph - .36f);
            float feather = -.32f * std::sin(ph);
            // Glide pose: flippers swept back, flat, slightly drooped.
            flap = mix(flap, -.12f, glide);
            sweep = mix(sweep, -.58f, glide);
            feather = mix(feather, .05f, glide);
            if (j) { // child segments rotate relative to parent: only add lag delta
                flap *= .35f;
                sweep *= .25f;
                feather *= .5f;
            }
            Quat local = Quat::axisAngle({0, 1, 0}, side * sweep) * Quat::axisAngle({1, 0, 0}, -side * flap) *
                         pitchUp(feather);
            attach(first + j, local);
        }
    }

    std::array<M4, TurtleJointCount> out;
    for (size_t j = 0; j < out.size(); ++j)
        out[j] = M4::trs(offset[j], world[j], 1.f);
    return out;
}
} // namespace tank::voyage
