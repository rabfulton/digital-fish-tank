#include "simulation.hpp"

namespace tank {
namespace {
float ease(float v) {
    v = clamp(v);
    return v * v * (3.f - 2.f * v);
}
} // namespace

// Sample the last completed step without changing the fixed-rate simulation.
// Keep bodies, angles, phases, trails and soft appendages on the same clock.
Creature Simulation::creaturePose(size_t index, float fraction) const {
    Creature pose = creatures[index];
    if (fraction >= 1.f || index >= previous.size())
        return pose;
    const auto &old = previous[index];
    if (old.id != pose.id || old.species != pose.species || old.cooldown > 0.f ||
        old.arms.size() != pose.arms.size() || old.filaments.size() != pose.filaments.size() ||
        old.oralArms.size() != pose.oralArms.size() || length(pose.p - old.p) > 60.f)
        return pose;
    auto turn = [fraction](float a, float b) { return a + std::remainder(b - a, 2.f * pi) * fraction; };
    pose.p = mix(old.p, pose.p, fraction);
    pose.v = mix(old.v, pose.v, fraction);
    pose.angle = turn(old.angle, pose.angle);
    pose.angularVelocity = mix(old.angularVelocity, pose.angularVelocity, fraction);
    pose.bodyYaw = turn(old.bodyYaw, pose.bodyYaw);
    pose.bodyPitch = mix(old.bodyPitch, pose.bodyPitch, fraction);
    pose.yawVelocity = mix(old.yawVelocity, pose.yawVelocity, fraction);
    pose.zFacing = mix(old.zFacing, pose.zFacing, fraction);
    pose.depth = mix(old.depth, pose.depth, fraction);
    pose.depthVel = mix(old.depthVel, pose.depthVel, fraction);
    pose.projection = mix(old.projection, pose.projection, fraction);
    pose.phase = old.phase + std::remainder(pose.phase - old.phase, 200.f * pi) * fraction;
    pose.locomotionClock = mix(old.locomotionClock, pose.locomotionClock, fraction);
    pose.stroke = mix(old.stroke, pose.stroke, fraction);
    pose.swimDrive = mix(old.swimDrive, pose.swimDrive, fraction);
    pose.snookBank = mix(old.snookBank, pose.snookBank, fraction);
    pose.veilPitch = mix(old.veilPitch, pose.veilPitch, fraction);
    pose.veilLift = mix(old.veilLift, pose.veilLift, fraction);
    pose.bellDrift = mix(old.bellDrift, pose.bellDrift, fraction);
    pose.bellLightAge = mix(old.bellLightAge, pose.bellLightAge, fraction);
    pose.whaleGlow = mix(old.whaleGlow, pose.whaleGlow, fraction);
    pose.energy = mix(old.energy, pose.energy, fraction);
    pose.age = mix(old.age, pose.age, fraction);
    pose.activity = mix(old.activity, pose.activity, fraction);
    pose.fear = mix(old.fear, pose.fear, fraction);
    pose.density = mix(old.density, pose.density, fraction);
    pose.mantleAngle = turn(old.mantleAngle, pose.mantleAngle);
    pose.mantleInflation = mix(old.mantleInflation, pose.mantleInflation, fraction);
    pose.mantleSquash = mix(old.mantleSquash, pose.mantleSquash, fraction);
    pose.finWavePhase = mix(old.finWavePhase, pose.finWavePhase, fraction);
    pose.wavePhase = mix(old.wavePhase, pose.wavePhase, fraction);
    pose.webSpread = mix(old.webSpread, pose.webSpread, fraction);
    pose.flashEnergy = mix(old.flashEnergy, pose.flashEnergy, fraction);
    pose.squidYaw = turn(old.squidYaw, pose.squidYaw);
    pose.squidRoll = mix(old.squidRoll, pose.squidRoll, fraction);
    for (size_t j = 0; j < pose.arms.size(); ++j)
        for (int k = 0; k < ArmChain::nodes; ++k)
            pose.arms[j].pos[k] = mix(old.arms[j].pos[k], pose.arms[j].pos[k], fraction);
    for (size_t j = 0; j < pose.filaments.size(); ++j)
        for (size_t k = 0; k < pose.filaments[j].position.size(); ++k)
            pose.filaments[j].position[k] =
                mix(old.filaments[j].position[k], pose.filaments[j].position[k], fraction);
    for (size_t j = 0; j < pose.oralArms.size(); ++j)
        for (size_t k = 0; k < pose.oralArms[j].position.size(); ++k)
            pose.oralArms[j].position[k] =
                mix(old.oralArms[j].position[k], pose.oralArms[j].position[k], fraction);
    for (size_t k = 0; k < pose.trail.size(); ++k) {
        if (length(pose.trail[k] - old.trail[k]) < 60.f)
            pose.trail[k] = mix(old.trail[k], pose.trail[k], fraction);
        pose.eelZ[k] = mix(old.eelZ[k], pose.eelZ[k], fraction);
    }
    return pose;
}

// Transport light downwards from the skylight. Each row samples the one
// above in the direction of the opening. A small diffusion gives soft
// penumbrae. Compute once in habitat space, independent of camera zoom.
void Simulation::buildLairLight() {
    lairSky.resize(fieldW * fieldH);
    for (int y = 0; y < fieldH; ++y) {
        for (int x = 0; x < fieldW; ++x) {
            float u = float(x) / (fieldW - 1);
            V2 p{width * u, worldH * y / (fieldH - 1)};
            float transmission = ease((grottoSDF(p) + 8.f) / 18.f);
            float light = ease((.30f - std::abs(u - .51f)) / .10f);
            if (y) {
                const float *above = &lairSky[(y - 1) * fieldW];
                float sx = x + (.51f * (fieldW - 1) - x) / (y + 7.f);
                int i = int(sx);
                auto tap = [&](int n) { return above[std::clamp(n, 0, fieldW - 1)]; };
                float a = .12f * tap(i - 1) + .76f * tap(i) + .12f * tap(i + 1);
                float b = .12f * tap(i) + .76f * tap(i + 1) + .12f * tap(i + 2);
                light = mix(a, b, sx - i);
            }
            lairSky[y * fieldW + x] = transmission * light;
        }
    }
}

float Simulation::lairLight(V2 p, float depth) const {
    if (lairSky.empty())
        return 1.f;
    float u = clamp(p.x / width), v = clamp(p.y / worldH);
    float x = u * (fieldW - 1), y = v * (fieldH - 1);
    int i = std::min(int(x), fieldW - 2), j = std::min(int(y), fieldH - 2);
    const float *a = &lairSky[j * fieldW + i];
    float sky = mix(mix(a[0], a[1], x - i), mix(a[fieldW], a[fieldW + 1], x - i), y - j);
    // Same moving fan as background.frag. In the rear planes, scattered
    // water light softens shadows cast by the foreground overhangs.
    float angle = std::atan2(u - .51f, v + .09f);
    float r1 = .5f + .5f * std::sin(angle * 26 + time * .32f + std::sin(angle * 11 - time * .18f) * 1.1f);
    float r2 = .5f + .5f * std::sin(angle * 54 - time * .44f + std::cos(angle * 17 + time * .25f) * .8f);
    float rays = .62f * r1 + .38f * r2;
    float beam = rays * rays * ease(1.f - std::abs(angle) * 1.35f);
    sky = mix(.46f, sky, ease((depth - .2f) / .26f));
    return (.17f + sky * (.61f + .75f * beam)) * (1.f - .29f * v);
}

// Find a short, reasonably level stretch of rock inside each alcove.
// All shell positions are solved against the collision surface, including
// after a resize. Keep the placement order and ownership across resizes.
void Simulation::placeDens() {
    auto nooks = grottoNooks();
    for (int side = 0; side < 2; ++side) {
        auto &den = dens[side];
        den.available = false;
        den.floor = den.normal = {};
        den.sites = {};
        den.phase = LairDen::Phase::Away;
        den.timer = 18.f + 14.f * random01(aiSeed() + 311u * side);
        V2 nook = nooks[side];
        float dir = side ? -1.f : 1.f;
        float best = 1e6f;
        auto floorAt = [&](float x) {
            float lo = nook.y, hi = worldH;
            for (int j = 0; j < 11; ++j) {
                float y = (lo + hi) * .5f;
                if (grottoSDF({x, y}) > 0)
                    lo = y;
                else
                    hi = y;
            }
            return V2{x, lo};
        };
        for (int step = 0; step <= 24; ++step) {
            float x = nook.x + dir * ((step - 10.f) * 6.f + .024f * width);
            if (x < 80 || x > width - 80 || (side ? x < width * .801f : x > width * .199f) ||
                grottoSDF({x, nook.y}) < 20.f)
                continue;
            V2 base = floorAt(x);
            V2 up = grottoNormal(base);
            if (up.y > -.78f || grottoSDF(base + up * 32.f) < 19.f)
                continue;
            std::array<V2, 7> sites{};
            constexpr float offset[] = {22.f, 37.f, 53.f, -11.f, -23.f, -35.f, -45.f};
            float score = 0;
            for (int k = 0; k < 7; ++k) {
                float px = x + dir * offset[k] * clamp(width / 1600.f, .68f, 1.f);
                V2 pt = floorAt(px);
                sites[k] = pt + V2{0, -3.f};
                score = std::max(score, std::abs(pt.y - base.y));
                if (grottoSDF({px, nook.y}) < 6.f || grottoNormal(pt).y > -.56f)
                    score += 100.f;
            }
            if (score < best && score < 35.f) {
                best = score;
                den.available = true;
                den.floor = base;
                den.normal = up;
                den.sites = sites;
            }
        }
    }
}

// Aim just below an actual underside. A fixed point in the opening can
// be well beyond arm's reach, especially on wider displays.
V2 Simulation::upperPerch(bool right, float radius, uint32_t key) const {
    for (int i = 0; i < 8; ++i) {
        float u = .095f + .13f * random01(key + i);
        float x = width * (right ? 1.f - u : u);
        float lo = 68.f, hi = 370.f;
        if (grottoSDF({x, hi}) < radius + 15.f || grottoSDF({x, lo}) > radius)
            continue;
        for (int k = 0; k < 9; ++k) {
            float mid = (lo + hi) * .5f;
            if (grottoSDF({x, mid}) < radius + 9.f)
                lo = mid;
            else
                hi = mid;
        }
        V2 p{x, hi};
        if (grottoNormal(p).y > .68f && hi > 110.f)
            return p;
    }
    return grottoNooks()[right ? 3 : 2];
}

void Simulation::assignDens() {
    // Stable IDs survive live group edits. A third octopus remains a visitor.
    for (auto &den : dens) {
        if (den.owner && std::none_of(creatures.begin(), creatures.end(), [&](const Creature &c) {
                return c.id == den.owner && c.species == Species::Octopus && c.cooldown <= 0;
            })) {
            den.owner = 0;
            den.phase = LairDen::Phase::Away;
            den.timer = 25.f;
        }
    }
    for (const auto &c : creatures) {
        if (c.species != Species::Octopus || c.cooldown > 0 || c.id == dens[0].owner || c.id == dens[1].owner)
            continue;
        int side = c.p.x < width * .5f ? 0 : 1;
        if (dens[side].owner || !dens[side].available)
            side = 1 - side;
        if (!dens[side].owner && dens[side].available) {
            dens[side].owner = c.id;
            if (lairExplorer(c.id) && dens[side].timer > 0.f)
                dens[side].timer += 24.f;
        }
    }
}

V2 LairDen::shellPosition(int i) const {
    V2 start = sites[slots[i]];
    if (phase != Phase::Tending || i != shell)
        return start;
    float t = ease((timer - pickup) / carryDuration);
    // Lift, draw the shell in under the arm crown, then put it down.
    return mix(start, sites[goal], t) + normal * (17.f * 4.f * t * (1.f - t));
}

LairDen *Simulation::visitDen(Creature &c, float dt, bool landing) {
    using Phase = LairDen::Phase;
    for (auto &den : dens) {
        if (!den.available || den.owner != c.id)
            continue;
        if (den.phase == Phase::Away)
            den.timer = std::max(0.f, den.timer - dt);
        if (c.depthStage || c.depth < .46f || c.cephMode == CephMode::InkEscape || c.fear > .28f) {
            // A startled keeper lets go. Retain the nearer resting position.
            if (den.phase == Phase::Tending && den.timer > LairDen::pickup + .5f * LairDen::carryDuration)
                den.slots[den.shell] = den.goal;
            den.phase = Phase::Away;
            if (c.cephMode == CephMode::InkEscape || c.fear > .28f)
                den.timer = std::max(den.timer, 6.f);
            return nullptr;
        }
        V2 perch = den.floor + den.normal * (bodyRadius(c) + 5.f);
        if (den.phase == Phase::Away) {
            // A ledge approach belongs to the ensuing rest. A due visit can
            // take over at the end of that rest or an open-water swim.
            bool arriving = c.cephMode == CephMode::JetSwim && length(c.destination - c.p) < 75.f;
            if (den.timer > 0 || c.feedingExcitement > .35f || landing || (c.modeTimer > .25f && !arriving))
                return nullptr;
            for (const auto &other : dens)
                if (other.phase != Phase::Away) {
                    den.timer = 10.f + 9.f * random01(c.id + den.visits);
                    return nullptr;
                }
            den.phase = Phase::Returning;
            den.timer = 18.f + length(perch - c.p) / 60.f;
        }
        if (den.phase == Phase::Returning) {
            den.timer -= dt;
            if (den.timer <= 0) {
                den.phase = Phase::Away;
                den.timer = 24.f;
                c.modeTimer = 0;
                return nullptr;
            }
            c.cephMode = CephMode::JetSwim;
            c.destination = perch;
            c.modeTimer = den.timer;
            if (length(c.p - perch) > 32.f || length(c.v) > 65.f)
                return &den;
            den.phase = Phase::Tending;
            den.timer = 0.f;
            den.shell = int(den.visits % den.slots.size());
            den.goal = 3;
            while (std::find(den.slots.begin(), den.slots.end(), den.goal) != den.slots.end())
                den.goal++;
            den.arm = den.floor.x < width * .5f ? 0 : 7;
        }
        // Wait until the tip can actually reach the shell. A small juvenile
        // may have to grow a little before it can lift the furthest one.
        if (den.timer < LairDen::pickup && den.timer + dt >= LairDen::pickup &&
            (c.arms.size() != 8 || length(c.arms[den.arm].pos.back() - den.shellPosition(den.shell)) > 5.f)) {
            den.phase = Phase::Away;
            den.timer = 22.f;
            return nullptr;
        }
        den.timer += dt;
        c.cephMode = CephMode::PerchCamouflage;
        c.modeTimer = 8.f;
        if (den.timer < LairDen::finish)
            return &den;
        den.slots[den.shell] = den.goal;
        ++den.visits;
        den.phase = Phase::Away;
        uint32_t key = aiSeed() ^ (c.id * 991u + den.visits * 31u);
        den.timer = 48.f + 77.f * random01(key);
        c.camoGoal = .86f;
        c.modeTimer = 5.f + 11.f * random01(key + 1);
    }
    return nullptr;
}
} // namespace tank
