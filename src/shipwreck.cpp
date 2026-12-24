#include "shipwreck.hpp"
#include <algorithm>
#include <cmath>

namespace tank::shipwreck {
namespace {
constexpr float deg = pi / 180.f;

Quat pitchUp(float a) { return Quat::axisAngle({0, 0, 1}, a); }
Quat yawLeft(float a) { return Quat::axisAngle({0, 1, 0}, a); }
Quat rollRight(float a) { return Quat::axisAngle({1, 0, 0}, a); }

float hash01(uint32_t s) { return float(hash(s) & 0xffffffu) / float(0x1000000u); }

// 8 shelter pockets anchored directly to MV Hebat Allah's measured geometry:
//   Bow = -X (-18.5m), Foremast = (-14.2m, y=14.3m),
//   Fwd Cargo Hold = (-8m..-4m), Aft Cargo Hold = (-1m..+5m),
//   Bridge & Aft Mast = (+9m..+15m, y=8.5..13m), Stern = +X (+18.5m).
std::array<ShelterPocket, kShelterCount> makePockets() {
    return {{
        // 0: Forward cargo hold interior -> sunlit hatch rim
        {{-7.2f, 2.75f, 0.1f}, {-7.2f, 5.45f, 0.2f}, 1.35f, 2.4f},
        // 1: Aft cargo hold interior -> sunlit midships above coaming
        {{1.4f, 3.05f, 0.0f}, {1.2f, 5.85f, -0.3f}, 1.45f, 2.5f},
        // 2: Port bridge / wheelhouse eaves
        {{11.2f, 6.2f, -2.8f}, {10.8f, 7.8f, -5.2f}, 1.25f, 2.3f},
        // 3: Starboard bridge lee & rails
        {{11.8f, 5.5f, 3.6f}, {12.5f, 7.1f, 6.0f}, 1.30f, 2.3f},
        // 4: Bow forecastle flare shadow
        {{-17.0f, 4.1f, -2.7f}, {-19.0f, 5.8f, -4.6f}, 1.35f, 2.5f},
        // 5: Stern counter & rudder overhang
        {{18.1f, 2.9f, 0.2f}, {20.4f, 4.6f, 0.9f}, 1.30f, 2.4f},
        // 6: Port midships hull overhang & bilge lee
        {{-3.0f, 2.4f, -4.6f}, {-3.0f, 4.3f, -6.8f}, 1.35f, 2.4f},
        // 7: Foremast cross-tree anthias cloud (high in sun shafts)
        {{-14.2f, 10.2f, 0.1f}, {-14.6f, 11.7f, -2.1f}, 1.20f, 2.2f},
    }};
}

// Keep a 3D point outside the wreck steel and above the seabed smoothly.
V3 pushClearOfWreck(V3 p, const WreckSdf &sdf, float minSteel, float minFloor) {
    float floorY = seabedHeight(p.x, p.z) + minFloor;
    if (p.y < floorY)
        p.y = floorY;
    for (int it = 0; it < 3; ++it) {
        float d = sdf.sample(p);
        if (d < minSteel) {
            V3 g = sdf.gradient(p);
            p += g * (minSteel - d);
        } else {
            break;
        }
    }
    floorY = seabedHeight(p.x, p.z) + minFloor;
    if (p.y < floorY)
        p.y = floorY;
    return p;
}

// Keep the camera wide of the hull AND comfortably clear of close bow/stern zones.
V3 keepWideOfWreck(V3 p, const WreckSdf &sdf, float minSteel, float minFloor, float endStandoff = 14.5f) {
    p = pushClearOfWreck(p, sdf, minSteel, minFloor);
    // Smooth horizontal standoff spheres around the bow (-18.5, 5.5, 0) and stern (+18.5, 5.5, 0).
    for (float endX : {-18.5f, 18.5f}) {
        V3 diff{p.x - endX, (p.y - 5.5f) * 0.65f, p.z};
        float d = length(diff);
        if (d < endStandoff) {
            V3 dir = d > 1e-3f ? diff * (1.f / d) : V3{std::copysign(0.5f, endX), 0.1f, 0.86f};
            p.x += dir.x * (endStandoff - d);
            p.z += dir.z * (endStandoff - d);
        }
    }
    return pushClearOfWreck(p, sdf, minSteel, minFloor);
}

uint8_t resolveFishSpecies(uint8_t naturalSpecies, FishSpeciesMix mix) {
    switch (mix) {
    case FishSpeciesMix::Anthias:
        return 0;
    case FishSpeciesMix::Sweepers:
        return 1;
    case FishSpeciesMix::Chromis:
        return 2;
    case FishSpeciesMix::Mixed:
    default:
        return naturalSpecies;
    }
}

Shark makeShark(int i, uint32_t seed, float sizeScale, const WreckSdf &sdf) {
    struct PatrolSpec {
        V3 center;
        float rx, rz, y, dir, len, speed;
    };
    static const PatrolSpec heroSpecs[12] = {
        {{-2.0f, 0.f, 0.f}, 18.5f, 8.8f, 6.4f, +1.f, 2.45f, 1.55f},   // 0: Grand hull cruiser
        {{-12.5f, 0.f, 0.f}, 8.8f, 7.2f, 8.4f, -1.f, 2.25f, 1.48f},   // 1: Bow & foremast sentinel
        {{9.5f, 0.f, 0.f}, 9.5f, 7.8f, 9.2f, +1.f, 2.35f, 1.42f},     // 2: Wheelhouse & aft mast sweeper
        {{0.0f, 0.f, 0.f}, 15.5f, 6.8f, 8.0f, -1.f, 2.05f, 1.50f},    // 3: Cargo-hold overflyer
        {{-5.5f, 0.f, -2.0f}, 14.0f, 8.5f, 4.4f, +1.f, 1.95f, 1.38f}, // 4: Low port-flank stalker
        {{4.0f, 0.f, 2.2f}, 14.5f, 8.2f, 4.7f, -1.f, 2.15f, 1.44f},   // 5: Low starboard-flank stalker
        {{-1.5f, 0.f, 0.f}, 21.5f, 11.5f, 7.6f, +1.f, 2.60f, 1.62f},  // 6: Big alpha perimeter cruiser
        {{2.0f, 0.f, 0.f}, 12.8f, 7.4f, 11.2f, -1.f, 1.90f, 1.36f},   // 7: Upper mast-level glider
        {{-9.0f, 0.f, 2.8f}, 13.5f, 7.6f, 5.8f, +1.f, 2.10f, 1.46f},  // 8: Extra starboard bow patroller
        {{7.5f, 0.f, -2.5f}, 12.2f, 8.0f, 7.2f, -1.f, 2.20f, 1.44f},  // 9: Extra port stern patroller
        {{-1.0f, 0.f, 0.f}, 17.0f, 9.8f, 10.0f, +1.f, 2.30f, 1.52f},  // 10: Extra mid-deck prowler
        {{3.5f, 0.f, -1.0f}, 19.5f, 9.2f, 5.5f, -1.f, 2.00f, 1.40f},  // 11: Extra wide flank sweeper
    };

    Shark s{};
    uint32_t h = seed * 1664525u + uint32_t(i) * 2654435761u + 17u;
    s.seed = hash01(h) * 32.f;
    s.phase = hash01(h ^ 0x1357u) * 2.f * pi;
    s.tint = hash01(h ^ 0x2468u);

    // Keep indices 0..21 identical to the default 8 hero + 14 distant pack;
    // indices 22..31 add 4 extra hero patrollers + 6 extra high-water silhouettes.
    int heroIdx = -1;
    if (i < kHeroSharks)
        heroIdx = i;
    else if (i >= kTotalSharks && (i - kTotalSharks) % 2 == 0 && (i - kTotalSharks) / 2 < 4)
        heroIdx = kHeroSharks + (i - kTotalSharks) / 2;
    s.distant = heroIdx < 0;

    if (!s.distant) {
        const auto &ps = heroSpecs[heroIdx];
        s.orbitCenter = ps.center;
        s.orbitRadius = ps.rz;
        s.orbitAspect = ps.rx / ps.rz;
        s.cruiseY = ps.y + (hash01(h ^ 0x369cu) - 0.5f) * 1.0f;
        s.orbitDir = ps.dir;
        s.baseLength = ps.len * (0.94f + 0.12f * hash01(h ^ 0x48bdu));
        s.length = s.baseLength * sizeScale;
        s.speed = ps.speed;
        s.orbitSpeed = s.speed / (0.5f * (ps.rx + ps.rz));
        s.orbitAngle = float(heroIdx) * (2.f * pi / float(kHeroSharks)) + 0.35f * (hash01(h ^ 0x5acfu) - 0.5f);
    } else {
        int di = i < kTotalSharks ? (i - kHeroSharks) : (kDistantSharks + (i - kTotalSharks));
        float ring = hash01(h ^ 0x7111u);
        s.orbitCenter = {(hash01(h ^ 0x8222u) - 0.5f) * 10.f, 0.f, (hash01(h ^ 0x9333u) - 0.5f) * 5.f};
        s.orbitRadius = 11.5f + 16.5f * ring;
        s.orbitAspect = 1.25f + 0.45f * hash01(h ^ 0xa444u);
        s.cruiseY = 11.5f + 9.2f * hash01(h ^ 0xb555u);
        s.orbitDir = (di % 2 == 0) ? 1.f : -1.f;
        s.baseLength = 1.70f + 0.78f * hash01(h ^ 0xc666u);
        s.length = s.baseLength * sizeScale;
        s.speed = 1.25f + 0.48f * hash01(h ^ 0xd777u);
        s.orbitSpeed = s.speed / (0.5f * (s.orbitRadius * (1.f + s.orbitAspect)));
        s.orbitAngle = float(di) * (2.f * pi / float(kDistantSharks)) + 0.4f * hash01(h ^ 0xe888u);
    }

    float rx = s.orbitRadius * s.orbitAspect, rz = s.orbitRadius;
    s.position = {s.orbitCenter.x + rx * std::cos(s.orbitAngle), s.cruiseY,
                  s.orbitCenter.z + rz * std::sin(s.orbitAngle)};
    s.position = pushClearOfWreck(s.position, sdf, 1.9f, 1.5f);
    V3 tanDir{-rx * std::sin(s.orbitAngle) * s.orbitDir, 0.f, rz * std::cos(s.orbitAngle) * s.orbitDir};
    s.yaw = std::atan2(-tanDir.z, tanDir.x);
    return s;
}

ReefFish makeFish(int pocket, int localIdx, uint32_t seed, float sizeScale, FishSpeciesMix mix,
                  const ShelterPocket &pk, const WreckSdf &sdf) {
    constexpr uint8_t pocketSpecies[kShelterCount] = {1, 1, 2, 0, 0, 2, 1, 0};
    constexpr int perPocketDefault = kFishCount / kShelterCount;
    int id = pocket * perPocketDefault + localIdx;
    uint32_t h = seed * 2246822519u + uint32_t(id) * 3266489917u + 97u;
    if (localIdx >= perPocketDefault)
        h ^= uint32_t(pocket + 1) * 0x9e3779b9u ^ uint32_t(localIdx) * 0x85ebca6bu;

    ReefFish f{};
    f.pocket = uint8_t(pocket);
    f.naturalSpecies =
        hash01(h ^ 0x1111u) < 0.78f ? pocketSpecies[pocket] : uint8_t((pocketSpecies[pocket] + 1) % 3);
    f.species = resolveFishSpecies(f.naturalSpecies, mix);
    f.seed = hash01(h ^ 0x2222u) * 64.f;
    f.phase = hash01(h ^ 0x3333u) * 2.f * pi;
    f.baseSize = 0.088f + 0.064f * hash01(h ^ 0x4444u);
    f.size = f.baseSize * sizeScale;
    float a = hash01(h ^ 0x5555u) * 2.f * pi;
    float r = pk.feedRadius * 0.72f * std::sqrt(hash01(h ^ 0x6666u));
    float yOff = (hash01(h ^ 0x7777u) - 0.5f) * 1.1f;
    V3 base = voyage::lerp(pk.feedPos, pk.hidePos, 0.35f);
    f.position = base + V3{r * std::cos(a), yOff, r * std::sin(a)};
    f.position = pushClearOfWreck(f.position, sdf, 0.45f, 0.45f);
    float initYaw = float(pocket) * 0.9f + (hash01(h ^ 0x8888u) - 0.5f) * 0.4f;
    f.heading = {std::cos(initYaw), 0.f, std::sin(initYaw)};
    f.speed = 0.55f;
    f.velocity = f.heading * f.speed;
    return f;
}
} // namespace

Quat Shark::orientation() const {
    return Quat::axisAngle({0, 1, 0}, yaw) * Quat::axisAngle({0, 0, 1}, pitch) *
           Quat::axisAngle({1, 0, 0}, bank);
}

// 11-bone carangiform reef shark rig:
//   - Head stays steady in the water (counter-yaws subtle trunk recoil + anticipates turns).
//   - Traveling lateral wave sweeps aft from spine01 -> tail, peaking sharply at peduncle & tail.
//   - Pectorals droop gracefully and hydroplane-trim with pitch and banking turns.
std::array<M4, SharkJointCount> sharkPose(const Shark &s, std::span<const V3, SharkJointCount> pivots) {
    std::array<Quat, SharkJointCount> world{};
    std::array<V3, SharkJointCount> offset{};
    auto attach = [&](int j, Quat local) {
        int p = sharkParent[size_t(j)];
        world[size_t(j)] = world[size_t(p)] * local;
        V3 carried = offset[size_t(p)] + world[size_t(p)].rotate(pivots[size_t(j)]);
        offset[size_t(j)] = carried - world[size_t(j)].rotate(pivots[size_t(j)]);
    };

    float turn = clamp(s.tailTurn, -1.f, 1.f); // +1 = turning left (+yaw)
    float speedFactor = clamp(s.speed / 1.45f, 0.55f, 1.65f);
    float ph = s.phase;

    world[SRoot] = Quat{};
    // Chest has minimal yaw recoil; head counter-rotates so snout tracks razor-straight.
    float chestYaw = 0.032f * speedFactor * std::sin(ph) + 0.04f * turn;
    world[SChest] = yawLeft(chestYaw);
    offset[SChest] = pivots[SChest] - world[SChest].rotate(pivots[SChest]);

    attach(SHead, yawLeft(-0.026f * speedFactor * std::sin(ph) + 0.075f * turn) *
                      pitchUp(-0.18f * clamp(s.pitchRate, -0.5f, 0.5f)));

    // Pectoral fins: gentle natural anhedral droop + asymmetric roll/pitch trim in turns.
    float pitchTrim = clamp(s.pitch * 0.45f + s.pitchRate * 0.25f, -0.25f, 0.25f);
    for (int side : {-1, 1}) {
        int idx = side < 0 ? SPecL : SPecR;
        float droop = 0.05f + 0.035f * std::sin(ph - 0.6f);
        float bankTrim = 0.14f * turn * float(side);
        Quat local = rollRight(float(side) * (droop + bankTrim)) * pitchUp(pitchTrim - 0.06f * float(side) * turn);
        attach(idx, local);
    }

    // Rear-peaking traveling carangiform wave along spine01 -> tail.
    constexpr float amp[6] = {0.035f, 0.068f, 0.115f, 0.168f, 0.235f, 0.310f};
    constexpr float lag[6] = {0.45f, 1.05f, 1.68f, 2.32f, 2.96f, 3.60f};
    constexpr float turnW[6] = {0.06f, 0.08f, 0.10f, 0.11f, 0.10f, 0.08f};
    for (int i = 0; i < 6; ++i) {
        float wave = amp[i] * speedFactor * std::sin(ph - lag[i]);
        float bend = turnW[i] * turn;
        attach(SSpine01 + i, yawLeft(wave + bend));
    }

    std::array<M4, SharkJointCount> out{};
    for (size_t j = 0; j < out.size(); ++j)
        out[j] = M4::trs(offset[j], world[j], 1.f);
    return out;
}

// ------------------------------------------------------------------ Director
Director::Director(uint32_t seed) : rng(hash(seed ^ 0x51a7c0deu)) {}

float Director::random() {
    rng = hash(rng + 0x6d2b79f5u);
    return float(rng & 0xffffffu) / float(0x1000000u);
}

float Director::duration() const {
    if (shot == Shot::FlyBy)
        return shotDuration;
    float delta = float(tuning.shotSeconds - voyage::defaultShotSeconds) / voyage::defaultShotSeconds;
    float scale = 1.f + delta * (shot == Shot::LowQuarter ? 0.55f : 1.05f);
    return std::max(shotDuration * scale, blendDuration + 2.f);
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

Shot Director::pickNext() {
    constexpr float weights[int(Shot::Count)] = {2.6f, 1.5f, 2.8f, 2.4f, 2.1f, 1.6f};
    float total = 0;
    for (int i = 0; i < int(Shot::Count); ++i) {
        Shot s = Shot(i);
        if (s == shot || s == prevShot || !tuning.viewEnabled(s))
            continue;
        total += weights[i];
    }
    if (total > 0) {
        float r = random() * total;
        for (int i = 0; i < int(Shot::Count); ++i) {
            Shot s = Shot(i);
            if (s == shot || s == prevShot || !tuning.viewEnabled(s))
                continue;
            if (r < weights[i])
                return s;
            r -= weights[i];
        }
    }
    for (int i = 0; i < int(Shot::Count); ++i)
        if (Shot(i) != shot && tuning.viewEnabled(Shot(i)))
            return Shot(i);
    return shot;
}

void Director::computeGoals(Shot s, std::span<const Shark> sharks,
                            const std::array<ShelterPocket, kShelterCount> &pockets, float dt,
                            V3 &outEye, V3 &outAim, float &outFov) {
    float zoom = clamp(distance, 0.80f, 1.85f);
    const bool hasShark = !sharks.empty();
    const Shark *heroPtr = hasShark ? &sharks[size_t(focusShark) % sharks.size()] : nullptr;

    switch (s) {
    case Shot::HighChase: {
        // WRECK ORBIT: serene wide establishing sweep of the full 37m sunken freighter, masts & circling sharks.
        orbitAngle += 0.024f * side * dt;
        float a = orbitAngle + orbit;
        float rx = 36.5f * zoom, rz = 27.5f * zoom;
        float elev = 10.8f + 1.8f * std::sin(a * 0.7f + 0.4f);
        outEye = {rx * std::cos(a), elev, rz * std::sin(a)};
        outAim = {-0.8f + 1.2f * std::cos(a * 0.5f), 5.6f, 0.f};
        outFov = 46.f * deg;
        break;
    }
    case Shot::TopDown: {
        // OVERHEAD: calm high oblique aerial glide framing the entire sunken ship, seabed & wheeling sharks.
        orbitAngle += 0.022f * side * dt;
        float a = orbitAngle + orbit;
        outEye = {29.5f * std::cos(a) * zoom, 21.2f * zoom, 23.5f * std::sin(a) * zoom};
        outAim = {0.2f * std::cos(a), 3.8f, 0.f};
        outFov = 45.f * deg;
        break;
    }
    case Shot::SideTrack: {
        // SHARK TRACK: calm broadside open-water tracking locked to `broadside` and centered along midships
        // so the full wreck silhouette looms behind the patrolling shark without bow/stern crops or sudden pans.
        if (heroPtr) {
            const auto &hero = *heroPtr;
            V3 hf = norm({hero.forward().x, 0.f, hero.forward().z});
            trackFwd = norm(voyage::lerp(trackFwd, hf, voyage::approach(0.55f, dt)));
            V3 outFlank{0.f, 0.f, broadside};
            V3 rot = Quat::axisAngle({0, 1, 0}, orbit).rotate(outFlank * (10.5f * zoom) - trackFwd * (3.2f * zoom));
            float eyeX = clamp(hero.position.x + rot.x, -10.5f, 10.5f);
            float eyeZ = broadside * std::max(21.0f * zoom, std::abs(hero.position.z + rot.z));
            outEye = {eyeX, clamp(hero.position.y + 1.1f * zoom, 5.8f, 15.5f), eyeZ};
            V3 midShip{clamp(hero.position.x * 0.30f, -6.f, 6.f), 5.6f, 0.f};
            outAim = voyage::lerp(hero.position + trackFwd * 0.8f, midShip, 0.55f);
        } else {
            // When sharks are disabled, glide gently past the sunlit cargo holds & sheltering fish.
            orbitAngle += 0.022f * side * dt;
            float a = orbitAngle + orbit;
            const auto &pk = pockets[size_t(focusPocket % kShelterCount)];
            outEye = {clamp(pk.feedPos.x + 8.f * std::sin(a), -10.5f, 10.5f), 7.8f + 1.2f * std::cos(a),
                      broadside * 22.5f * zoom};
            outAim = voyage::lerp(pk.feedPos, V3{0.f, 5.6f, 0.f}, 0.55f);
        }
        outFov = 46.f * deg;
        break;
    }
    case Shot::LowQuarter: {
        // BROADSIDE FLANK VISTA: wide low seabed glide strictly parallel to port or starboard midships
        // (never approaching bow or stern!), framing the whole 37m hull profile, fish clouds & sharks overhead.
        orbitAngle += 0.020f * side * dt;
        float a = orbitAngle + orbit;
        float along = 11.5f * std::sin(a);
        float flankZ = broadside * (25.0f * zoom + 2.5f * std::cos(a * 0.8f));
        outEye = {along, 5.6f + 1.1f * std::sin(a * 1.1f), flankZ};
        outAim = {along * 0.35f, 6.2f, 0.f};
        outFov = 47.f * deg;
        break;
    }
    case Shot::Orbit: {
        // QUARTER SWEEP: wide dramatic mid-water 3/4 broadside glide (kept away from dead-on bow/stern!)
        // looking slightly upward across the full ship, masts, rigging, sharks & sun shafts.
        orbitAngle += 0.022f * side * dt;
        // Oscillate smoothly across a 3/4 broadside arc on `broadside` (angle in [0.65, 2.49] * broadside)
        // so it frames sweeping 3/4 vistas and never closes in on the bow or stern.
        float halfPi = 0.5f * pi;
        float a = broadside * (halfPi + 0.68f * std::sin(orbitAngle)) + orbit;
        float rx = 33.0f * zoom, rz = 25.5f * zoom;
        outEye = {rx * std::cos(a), 7.2f + 1.3f * std::sin(orbitAngle * 1.1f), rz * std::sin(a)};
        outAim = {-1.0f, 6.6f, 0.f};
        outFov = 47.f * deg;
        break;
    }
    case Shot::FlyBy:
    default: {
        // SHARK FLY-BY: serene wide open-water broadside vantage watching a shark glide past against the wreck.
        V3 base = flyByBase + Quat::axisAngle({0, 1, 0}, orbit).rotate({0.f, 0.25f * std::sin(time * 0.28f), 0.f});
        outEye = base;
        if (heroPtr) {
            const auto &hero = *heroPtr;
            V3 midShip{clamp(hero.position.x * 0.25f, -5.f, 5.f), 6.0f, 0.f};
            outAim = voyage::lerp(hero.position + hero.forward() * 0.6f, midShip, 0.50f);
        } else {
            outAim = {0.f, 6.0f, 0.f};
        }
        outFov = 46.f * deg;
        break;
    }
    }
}

void Director::beginShot(Shot next, std::span<const Shark> sharks,
                         const std::array<ShelterPocket, kShelterCount> &pockets, const WreckSdf &sdf, bool cut) {
    manualOverride = false;
    prevShot = shot;
    shot = next;
    shotTime = blendTime = blendDuration = 0.f;
    // Preserve current broadside flank so transitions NEVER whip 180 deg across the ship!
    if (cut) {
        broadside = -1.f;
        side = 1.f;
    } else {
        broadside = eye.value.z >= 0.f ? 1.f : -1.f;
        side = random() < 0.5f ? -1.f : 1.f;
    }
    // Pick the hero shark closest to the camera's current broadside & midships (avoids far-side whips!).
    int bestShark = 0;
    float bestScore = 1e9f;
    bool hasHero = false;
    for (const auto &sh : sharks)
        if (!sh.distant) {
            hasHero = true;
            break;
        }
    for (size_t i = 0; i < sharks.size(); ++i) {
        const auto &sh = sharks[i];
        if (hasHero && sh.distant)
            continue;
        float dEye = cut ? length(sh.position - V3{-8.f, 10.f, -24.f}) : length(sh.position - eye.value);
        float endPenalty = std::max(0.f, std::abs(sh.position.x) - 14.f) * 3.0f;
        float sidePenalty = (sh.position.z * broadside < 0.f) ? 14.f : 0.f;
        float score = dEye + endPenalty + sidePenalty;
        if (score < bestScore) {
            bestScore = score;
            bestShark = int(i);
        }
    }
    focusShark = bestShark;
    if (!sharks.empty())
        trackFwd = norm({sharks[size_t(focusShark)].forward().x, 0.f, sharks[size_t(focusShark)].forward().z});
    else
        trackFwd = {1.f, 0.f, 0.f};
    focusPocket = int(random() * float(kShelterCount)) % kShelterCount;

    if (next == Shot::HighChase) {
        // Iconic wide 3/4 bow-port opening angle framing full ship, masts, rigging, open holds & sharks!
        orbitAngle = cut ? -1.82f : std::atan2(eye.value.z, eye.value.x);
        shotDuration = 18.f + 8.f * random();
    } else if (next == Shot::TopDown) {
        orbitAngle = cut ? -1.25f : std::atan2(eye.value.z, eye.value.x);
        shotDuration = 14.f + 7.f * random();
    } else if (next == Shot::SideTrack) {
        shotDuration = 14.f + 8.f * random();
    } else if (next == Shot::LowQuarter) {
        // Start right near the camera's current X along the broadside!
        orbitAngle = cut ? -0.35f : std::asin(clamp(eye.value.x / 11.5f, -0.9f, 0.9f));
        shotDuration = 14.f + 7.f * random();
    } else if (next == Shot::Orbit) {
        float curAng = cut ? -1.85f : std::atan2(eye.value.z, eye.value.x);
        float rel = clamp((std::abs(curAng) - 0.5f * pi) / 0.68f, -0.9f, 0.9f);
        orbitAngle = std::asin(rel);
        shotDuration = 15.f + 7.f * random();
    } else { // FlyBy
        V3 candidate{0.f, 8.2f, broadside * 23.0f};
        if (!sharks.empty()) {
            const auto &hero = sharks[size_t(focusShark)];
            V3 fwd = norm({hero.forward().x, 0.f, hero.forward().z});
            candidate = {clamp(hero.position.x + fwd.x * 8.5f, -10.5f, 10.5f),
                         clamp(hero.position.y - 0.3f, 5.8f, 14.f),
                         broadside * std::max(22.0f, std::abs(hero.position.z) + 8.5f)};
        }
        flyByBase = keepWideOfWreck(candidate, sdf, 7.5f, 2.0f, 16.5f);
        shotDuration = 11.5f + 3.0f * random();
    }

    V3 gEye{}, gAim{};
    float gFov = 0.8f;
    computeGoals(shot, sharks, pockets, 0.f, gEye, gAim, gFov);
    gEye = keepWideOfWreck(gEye, sdf, 6.5f, 1.8f, 14.5f);

    if (cut) {
        startEye = curEyeGoal = gEye;
        startAim = curAimGoal = gAim;
        startFov = targetFov = gFov;
        eye.reset(gEye);
        aim.reset(gAim);
        fov.reset(gFov);
        dutch.reset(0.f);
        camFwd = norm(gAim - gEye);
    } else {
        startEye = curEyeGoal;
        startAim = curAimGoal;
        startFov = fov.value;
        float a0 = std::atan2(startEye.z, startEye.x);
        float a1 = std::atan2(gEye.z, gEye.x);
        float da = std::abs(voyage::wrapAngle(a1 - a0));
        float avgR = 0.5f * (std::hypot(startEye.x, startEye.z) + std::hypot(gEye.x, gEye.z));
        float arcDist = std::max(length(gEye - startEye), da * avgR);
        // Serene submersible pace: <= ~3 m/s transit and <= ~8 deg/s average arc swing!
        blendDuration = clamp(std::max(arcDist / 3.0f, da / 0.13f), 6.5f, 14.0f);
    }
}

CameraView Director::update(std::span<const Shark> sharks,
                            const std::array<ShelterPocket, kShelterCount> &pockets,
                            const WreckSdf &sdf, float aspect, float dt) {
    time += dt;
    shotTime += dt;
    bool cut = !initialised;
    if (pendingShot >= 0 || !initialised) {
        cut = cut || pendingCut;
        beginShot(pendingShot >= 0 ? Shot(pendingShot) : shot, sharks, pockets, sdf, cut);
        manualOverride = pendingShot >= 0 && !tuning.viewEnabled(shot);
        initialised = true;
        pendingShot = -1;
    } else if (!tuning.autoDirect && shot != tuning.forced) {
        beginShot(tuning.forced, sharks, pockets, sdf, false);
    } else if ((tuning.autoDirect || shot == Shot::FlyBy) &&
               (shotTime >= duration() || (tuning.autoDirect && !tuning.viewEnabled(shot) && !manualOverride))) {
        Shot next = tuning.autoDirect ? pickNext() : Shot::FlyBy;
        if (next == shot && shot != Shot::FlyBy)
            shotTime = 0.f;
        else
            beginShot(next, sharks, pockets, sdf, false);
    }

    V3 gEye{}, gAim{};
    float gFov = 0.8f;
    computeGoals(shot, sharks, pockets, dt, gEye, gAim, gFov);
    gEye = keepWideOfWreck(gEye, sdf, 6.5f, 1.8f, 14.5f);
    curEyeGoal = gEye;
    curAimGoal = gAim;
    targetFov = gFov;

    V3 eyeTarget = gEye, aimTarget = gAim;
    float fovTarget = gFov;
    if (blendTime < blendDuration) {
        blendTime += dt;
        float u = clamp(blendTime / blendDuration);
        float t = u * u * u * (u * (u * 6.f - 15.f) + 10.f);
        // Cylindrical polar arc wide around the wreck so transitions glide smoothly in open water.
        float a0 = std::atan2(startEye.z, startEye.x);
        float a1 = std::atan2(gEye.z, gEye.x);
        float da = voyage::wrapAngle(a1 - a0);
        float r0 = std::hypot(startEye.x, startEye.z);
        float r1 = std::hypot(gEye.x, gEye.z);
        float ang = a0 + da * t;
        float rad = mix(r0, r1, t);
        float y = mix(startEye.y, gEye.y, t);
        float hullBand = voyage::smooth01((17.0f - y) / 4.5f);
        float ca = std::cos(ang), sa = std::sin(ang);
        float ellipR = 1.f / std::sqrt((ca * ca) / (30.5f * 30.5f) + (sa * sa) / (16.5f * 16.5f));
        float minR = rad;
        if (std::abs(da) > 0.30f && hullBand > 0.05f)
            minR = std::max(rad, ellipR * hullBand * std::sin(pi * t) + rad * (1.f - std::sin(pi * t)));
        V3 arcPos{minR * ca, y, minR * sa};
        eyeTarget = keepWideOfWreck(arcPos, sdf, 6.5f, 1.8f, 14.5f);
        aimTarget = voyage::lerp(startAim, gAim, t);
        fovTarget = mix(startFov, gFov, t);
    }

    // Smooth tangential SDF deflection directly on the camera spring so it glides wide of steel without snagging!
    {
        float dEye = sdf.sample(eye.value);
        if (dEye < 6.8f) {
            V3 g = sdf.gradient(eye.value);
            float inward = dot(eye.velocity, g);
            if (inward < 0.f)
                eye.velocity = eye.velocity - g * (inward * 1.15f);
            float w = voyage::smooth01((6.8f - dEye) / 2.2f);
            eye.velocity += g * (3.0f * w * dt);
        }
    }
    // Calm, heavily damped ROV eye & aim springs.
    V3 e = eye.step(eyeTarget, 0.18f, 0.96f, dt);
    // Hard-cap linear eye speed to <= 5.5 m/s so camera never whips during any transition.
    float eSpd = length(eye.velocity);
    if (eSpd > 5.5f)
        eye.velocity = eye.velocity * (5.5f / eSpd);
    V3 eClear = keepWideOfWreck(e, sdf, 5.8f, 1.6f, 13.8f);
    if (length(eClear - e) > 1e-4f) {
        V3 pushDir = norm(eClear - e);
        float inward = dot(eye.velocity, pushDir);
        if (inward < 0.f)
            eye.velocity = eye.velocity - pushDir * inward;
        eye.value = eClear;
        e = eClear;
    }
    V3 a = aim.step(aimTarget, 1.15f, dt);

    // Subtle underwater diver-buoyancy sway.
    float hh = tuning.handheld;
    e += V3{0.06f * voyage::drift(time * 0.20f, 1.f), 0.05f * voyage::drift(time * 0.17f, 2.f),
            0.06f * voyage::drift(time * 0.15f, 3.f)} * hh;
    a += V3{0.03f * voyage::drift(time * 0.24f, 4.f), 0.025f * voyage::drift(time * 0.20f, 5.f),
            0.03f * voyage::drift(time * 0.18f, 6.f)} * hh;
    e = keepWideOfWreck(e, sdf, 5.6f, 1.5f, 13.5f);

    // Calm, always-upright horizon with explicit pan-rate cap (<= 14 deg/s) so jerky high-speed pans cannot occur!
    V3 rawF = a - e;
    float distAE = length(rawF);
    V3 desiredF = distAE > 1e-3f ? rawF * (1.f / distAE) : V3{1.f, 0.f, 0.f};
    constexpr float maxSinPitch = 0.68f;
    if (std::abs(desiredF.y) > maxSinPitch) {
        float sy = std::copysign(maxSinPitch, desiredF.y);
        float cosP = std::sqrt(1.f - sy * sy);
        V3 horiz{desiredF.x, 0.f, desiredF.z};
        float hl = length(horiz);
        horiz = hl > 1e-4f ? horiz * (cosP / hl) : V3{cosP, 0.f, 0.f};
        desiredF = {horiz.x, sy, horiz.z};
    }
    if (cut || dt <= 0.f) {
        camFwd = desiredF;
    } else {
        float cDot = clamp(dot(camFwd, desiredF), -1.f, 1.f);
        float ang = std::acos(cDot);
        float maxStep = (14.f * deg) * dt;
        if (ang > 1e-5f) {
            float stepAng = std::min(ang, maxStep);
            // Smooth exponential approach when small, clamped cleanly at 14 deg/s when large!
            float frac = std::min(stepAng / ang, voyage::approach(2.6f, dt));
            V3 axis = voyage::cross(camFwd, desiredF);
            float al = length(axis);
            if (al > 1e-5f)
                camFwd = norm(Quat::axisAngle(axis * (1.f / al), ang * frac).rotate(camFwd));
        }
    }
    V3 f = camFwd;
    a = e + f * std::max(distAE, 1.f);
    V3 right = norm(voyage::cross(f, V3{0, 1, 0}));
    float roll = dutch.step(0.010f * hh * voyage::drift(time * 0.14f, 7.f), 2.2f, dt);
    V3 u = norm(voyage::cross(right, f) * std::cos(roll) + right * std::sin(roll));
    float fovY = fov.step(fovTarget * (1.f + 0.008f * voyage::drift(time * 0.10f, 8.f)), 2.2f, dt);

    CameraView view{};
    view.eye = e;
    view.aim = a;
    view.up = u;
    view.fovY = fovY;
    view.view = M4::lookAt(e, a, u);
    view.proj = M4::perspective(fovY, aspect, 0.10f, 300.f);
    view.shot = shot;
    view.cutThisFrame = cut;
    return view;
}

// ------------------------------------------------------------------ World
World::World(uint32_t seed) : worldSeed(seed), pockets(makePockets()), director(seed) {
    applyPopulation(PopulationConfig{});
    update(0.f);
}

int World::heroSharkCount() const {
    int n = 0;
    for (const auto &s : sharks)
        if (!s.distant)
            ++n;
    return n;
}

int World::distantSharkCount() const {
    return int(sharks.size()) - heroSharkCount();
}

void World::applyPopulation(PopulationConfig next) {
    next.sharkCount = std::clamp(next.sharkCount, 0, kMaxSharks);
    next.sharkSize = clamp(next.sharkSize, 0.65f, 1.45f);
    next.fishCount = std::clamp(next.fishCount, 0, kMaxFishCount);
    next.fishSize = clamp(next.fishSize, 0.70f, 1.50f);
    const auto &sdf = sharedSdf();

    const bool sharkCountChanged = int(sharks.size()) != next.sharkCount;
    if (int(sharks.size()) > next.sharkCount) {
        sharks.resize(size_t(next.sharkCount));
    } else if (int(sharks.size()) < next.sharkCount) {
        sharks.reserve(size_t(next.sharkCount));
        for (int i = int(sharks.size()); i < next.sharkCount; ++i)
            sharks.push_back(makeShark(i, worldSeed, next.sharkSize, sdf));
    }
    for (auto &s : sharks)
        s.length = s.baseLength * next.sharkSize;

    const bool fishCountChanged = int(fish.size()) != next.fishCount;
    if (fishCountChanged) {
        std::vector<ReefFish> rebuilt;
        rebuilt.reserve(size_t(next.fishCount));
        std::array<int, kShelterCount + 1> nextOffsets{};
        int base = next.fishCount / kShelterCount;
        int rem = next.fishCount % kShelterCount;
        for (int p = 0; p < kShelterCount; ++p) {
            nextOffsets[size_t(p)] = int(rebuilt.size());
            int want = base + (p < rem ? 1 : 0);
            int oldStart = pocketOffsets[size_t(p)];
            int oldEnd = pocketOffsets[size_t(p + 1)];
            int oldCount = std::max(0, oldEnd - oldStart);
            int keep = std::min(want, oldCount);
            for (int k = 0; k < keep; ++k) {
                ReefFish f = fish[size_t(oldStart + k)];
                f.size = f.baseSize * next.fishSize;
                f.species = resolveFishSpecies(f.naturalSpecies, next.fishMix);
                rebuilt.push_back(f);
            }
            for (int k = keep; k < want; ++k)
                rebuilt.push_back(makeFish(p, k, worldSeed, next.fishSize, next.fishMix, pockets[size_t(p)], sdf));
        }
        nextOffsets[kShelterCount] = int(rebuilt.size());
        fish = std::move(rebuilt);
        pocketOffsets = nextOffsets;
    } else {
        for (auto &f : fish) {
            f.size = f.baseSize * next.fishSize;
            f.species = resolveFishSpecies(f.naturalSpecies, next.fishMix);
        }
    }

    if (sharkCountChanged || fishCountChanged)
        hasPrevious = false;
    population = next;
}

void World::update(float dt) {
    dt = clamp(dt, 0.f, 0.1f);
    const auto &sdf = sharedSdf();
    if (dt > 0.f) {
        previous = {sharks, fish, camera, time};
        hasPrevious = true;
        time += dt;

        // 1) Step all active sharks with smooth elliptical patrol, 3D SDF hull avoidance & shark separation.
        const int sharkTotal = int(sharks.size());
        for (int i = 0; i < sharkTotal; ++i) {
            auto &s = sharks[size_t(i)];
            s.orbitAngle += s.orbitSpeed * s.orbitDir * dt;
            float rx = s.orbitRadius * s.orbitAspect;
            float rz = s.orbitRadius;
            float yWave = (s.distant ? 1.6f : 1.15f) * voyage::drift(time * 0.085f, s.seed + 3.f);
            // Look slightly ahead on the ellipse so the shark steers smoothly around the track.
            float lead = s.orbitAngle + s.orbitDir * 0.24f;
            V3 goal{s.orbitCenter.x + rx * std::cos(lead),
                    clamp(s.cruiseY + yWave, 1.85f, 22.8f),
                    s.orbitCenter.z + rz * std::sin(lead)};
            V3 desired = goal - s.position;
            float distGoal = length(desired);
            if (distGoal > 1e-3f)
                desired = desired * (1.f / distGoal);

            // 3D SDF hull avoidance (both current position and 4.0m look-ahead).
            V3 fwd = s.forward();
            float clearMargin = s.distant ? 3.2f : 2.35f;
            V3 probe = s.position + fwd * 3.8f;
            float dNow = sdf.sample(s.position);
            float dAhead = sdf.sample(probe);
            if (dAhead < clearMargin + 1.5f) {
                V3 g = sdf.gradient(probe);
                float w = voyage::smooth01((clearMargin + 1.5f - dAhead) / 2.6f);
                desired += g * (2.6f * w);
            }
            if (dNow < clearMargin) {
                V3 g = sdf.gradient(s.position);
                float w = voyage::smooth01((clearMargin - dNow) / clearMargin);
                desired += g * (3.8f * w);
            }
            // Keep sharks out of the interior bilge envelope below deck.
            if (sdf.insideHullEnvelope(probe)) {
                desired.y += 1.4f;
                desired.z += (s.position.z >= 0.f ? 1.2f : -1.2f);
            }

            // Gentle shark-to-shark separation (with slight vertical preference so crossing sharks glide smoothly).
            for (int j = 0; j < sharkTotal; ++j) {
                if (j == i) continue;
                V3 diff = s.position - sharks[size_t(j)].position;
                float d2 = dot(diff, diff);
                float minSep = 1.6f * (s.length + sharks[size_t(j)].length);
                if (d2 > 1e-5f && d2 < minSep * minSep) {
                    float d = std::sqrt(d2);
                    float push = (minSep - d) / minSep;
                    desired += (diff * (1.f / d)) * (1.7f * push);
                }
            }

            // Seabed & water-surface clearance.
            float bedY = seabedHeight(s.position.x, s.position.z);
            if (s.position.y < bedY + 2.2f)
                desired.y += 1.8f * voyage::smooth01((bedY + 2.2f - s.position.y) / 1.4f);
            if (s.position.y > 23.0f)
                desired.y -= 1.6f * voyage::smooth01((s.position.y - 23.0f) / 2.2f);

            desired = norm(desired);
            float targetYaw = std::atan2(-desired.z, desired.x);
            float dyaw = voyage::wrapAngle(targetYaw - s.yaw);
            float wishYawRate = clamp(dyaw * 1.15f, -0.58f, 0.58f);
            s.yawRate = mix(s.yawRate, wishYawRate, voyage::approach(2.4f, dt));
            s.yaw = voyage::wrapAngle(s.yaw + s.yawRate * dt);

            float targetPitch = clamp(std::asin(clamp(desired.y, -0.6f, 0.6f)), -0.34f, 0.34f);
            float newPitch = mix(s.pitch, targetPitch, voyage::approach(2.0f, dt));
            s.pitchRate = (newPitch - s.pitch) / std::max(dt, 1e-4f);
            s.pitch = newPitch;

            // Coordinated banking turn: positive yawRate (turning left) rolls left (-bank about +X).
            float wishBank = clamp(-s.yawRate * 0.85f, -0.44f, 0.44f);
            s.bank = mix(s.bank, wishBank, voyage::approach(2.2f, dt));
            s.tailTurn = mix(s.tailTurn, clamp(s.yawRate / 0.42f, -1.f, 1.f), voyage::approach(3.0f, dt));

            // Gentle natural cruise speed surge coupled to tail beat.
            float beatRate = (4.8f + 1.4f * std::abs(s.yawRate)) * (2.15f / std::max(s.length, 1.2f));
            s.phase += beatRate * dt;
            if (s.phase > 1000.f) s.phase -= 2.f * pi * 150.f;
            float baseCruise = (s.distant ? 1.38f : 1.48f) * (0.92f + 0.16f * voyage::drift(time * 0.12f, s.seed));
            float surge = 1.f + 0.07f * std::sin(2.f * s.phase);
            s.speed = mix(s.speed, baseCruise * surge, voyage::approach(2.5f, dt));

            s.position += s.forward() * (s.speed * dt);
            s.position = pushClearOfWreck(s.position, sdf, s.distant ? 2.2f : 1.35f, 1.35f);
            s.position.y = std::min(s.position.y, 24.0f);
        }

        // 2) Update shelter-pocket threat levels from passing sharks.
        const bool boldFish = population.fishBehavior == FishBehavior::Bold;
        const bool shyFish = population.fishBehavior == FishBehavior::Sheltered;
        const float triggerScale = boldFish ? 0.72f : (shyFish ? 1.32f : 1.f);
        const float recoverRate = boldFish ? 0.48f : (shyFish ? 0.13f : 0.24f);
        for (int p = 0; p < kShelterCount; ++p) {
            auto &pk = pockets[size_t(p)];
            float maxFear = 0.f;
            V3 nearestShark = pk.feedPos + V3{0, 10, 0};
            for (int sIdx = 0; sIdx < sharkTotal; ++sIdx) {
                const auto &s = sharks[size_t(sIdx)];
                float dFeed = length(s.position - pk.feedPos);
                float dHide = length(s.position - pk.hidePos);
                float d = std::min(dFeed, dHide);
                float trigger = (s.distant ? 9.0f : 10.5f) * triggerScale;
                if (d < trigger) {
                    float f = voyage::smooth01((trigger - d) / (trigger * 0.65f));
                    if (f > maxFear) {
                        maxFear = f;
                        nearestShark = s.position;
                    }
                }
            }
            if (maxFear > pk.threat) {
                pk.threat = mix(pk.threat, maxFear, voyage::approach(4.5f, dt));
                pk.lastThreatPos = nearestShark;
            } else {
                // Cautious recovery: stay huddled in shadow for a few seconds before spilling back out!
                pk.threat = std::max(0.f, pk.threat - recoverRate * dt);
            }
        }

        // 3) True 3D Reynolds/Couzin Boids per shelter pocket (zero teleports, smooth alignment & wave startle!).
        const auto &prevFish = previous.fish;
        // Slow Red Sea underwater surge direction that calm reef schools naturally face into.
        V3 currentDir = norm({std::cos(time * 0.055f), 0.f, 0.35f * std::sin(time * 0.042f)});
        const float roamScale = boldFish ? 1.35f : (shyFish ? 0.78f : 1.f);
        const float evadeRadius = boldFish ? 5.2f : (shyFish ? 9.0f : 7.0f);
        const float evadeRadius2 = evadeRadius * evadeRadius;
        for (int p = 0; p < kShelterCount; ++p) {
            const auto &pk = pockets[size_t(p)];
            int start = pocketOffsets[size_t(p)];
            int end = pocketOffsets[size_t(p + 1)];
            if (start >= end)
                continue;
            float rawShelter = pk.threat * pk.threat * (3.f - 2.f * pk.threat);
            float shelterBlend = boldFish ? rawShelter * 0.68f : (shyFish ? mix(0.38f, 1.f, rawShelter) : rawShelter);
            V3 schoolAnchor = voyage::lerp(pk.feedPos, pk.hidePos, shelterBlend);
            // Gentle collective drift so calm schools wheel organically around their sunlit feeding zone.
            float wanderAng = time * 0.22f + float(p) * 1.37f;
            V3 anchorDrift = V3{std::cos(wanderAng), 0.25f * std::sin(wanderAng * 1.4f), std::sin(wanderAng)} *
                             (0.75f * roamScale * (1.f - shelterBlend));
            V3 homeGoal = schoolAnchor + anchorDrift;
            float roamRad = mix(pk.feedRadius * roamScale, pk.hideRadius * 0.58f, shelterBlend);
            float sepRad = mix(0.46f, 0.28f, shelterBlend); // compress tighter when hiding in dark steel!
            float sepRad2 = sepRad * sepRad;
            constexpr float alignRad2 = 1.95f * 1.95f;
            constexpr float cohRad2 = 2.75f * 2.75f;

            for (int i = start; i < end; ++i) {
                const auto &me = prevFish[size_t(i)];
                auto &f = fish[size_t(i)];

                V3 sepSum{}, alignSum{}, cohSum{};
                int alignN = 0, cohN = 0;
                float neighborPanic = 0.f;

                for (int j = start; j < end; ++j) {
                    if (j == i) continue;
                    const auto &o = prevFish[size_t(j)];
                    V3 diff = me.position - o.position;
                    float d2 = dot(diff, diff);
                    if (d2 > cohRad2 || d2 < 1e-6f) continue;
                    cohSum += o.position;
                    ++cohN;
                    if (d2 < alignRad2) {
                        alignSum += o.heading;
                        ++alignN;
                        if (o.panic > neighborPanic)
                            neighborPanic = o.panic;
                    }
                    if (d2 < sepRad2) {
                        float d = std::sqrt(d2);
                        float push = (sepRad - d) / sepRad;
                        sepSum += diff * (push * push / d);
                    }
                }

                // Spatial wave-propagated startle from nearby sharks + startled schoolmates.
                float targetPanic = shelterBlend * 0.72f + neighborPanic * 0.45f;
                V3 sharkEvade{};
                for (int sIdx = 0; sIdx < sharkTotal; ++sIdx) {
                    if (sharks[size_t(sIdx)].distant)
                        continue;
                    V3 away = me.position - sharks[size_t(sIdx)].position;
                    float d2 = dot(away, away);
                    if (d2 < evadeRadius2 && d2 > 1e-4f) {
                        float d = std::sqrt(d2);
                        float w = voyage::smooth01((evadeRadius - d) / std::max(evadeRadius - 2.0f, 1.5f));
                        sharkEvade += (away * (1.f / d)) * (4.2f * w);
                        targetPanic = std::max(targetPanic, w);
                    }
                }
                f.panic = mix(me.panic, clamp(targetPanic), voyage::approach(targetPanic > me.panic ? 5.5f : 1.1f, dt));

                // Combine smooth Boids steering forces.
                V3 steer = sepSum * 3.2f;
                if (alignN > 0)
                    steer += (norm(alignSum) - me.heading) * (2.4f + 1.4f * f.panic);
                if (cohN > 0) {
                    V3 toCenter = cohSum * (1.f / float(cohN)) - me.position;
                    steer += toCenter * (0.65f + 0.55f * f.panic);
                }

                // Soft leash to the pocket's calm feeding cloud or shadowed hull shelter.
                V3 toHome = homeGoal - me.position;
                float distHome = length(toHome);
                float leash = voyage::smooth01((distHome - roamRad * 0.45f) / std::max(roamRad, 0.8f));
                steer += toHome * (0.55f + (1.8f + 3.2f * shelterBlend) * leash);
                // Gentle current alignment & individual curiosity drift when calm.
                steer += currentDir * (0.45f * (1.f - shelterBlend));
                steer += sharkEvade;

                // Soft look-ahead SDF wall steering (smooth tangential avoidance — ZERO teleports!).
                V3 probe = me.position + me.heading * 0.55f;
                float dNow = sdf.sample(me.position);
                float dAhead = sdf.sample(probe);
                if (dAhead < 0.72f) {
                    V3 g = sdf.gradient(probe);
                    float w = voyage::smooth01((0.72f - dAhead) / 0.50f);
                    steer += g * (5.5f * w);
                }
                if (dNow < 0.42f) {
                    V3 g = sdf.gradient(me.position);
                    float w = voyage::smooth01((0.42f - dNow) / 0.30f);
                    steer += g * (7.5f * w);
                }
                float floorY = seabedHeight(me.position.x, me.position.z) + 0.45f;
                if (me.position.y < floorY + 0.4f)
                    steer.y += 4.5f * voyage::smooth01((floorY + 0.4f - me.position.y) / 0.4f);

                // Smoothly turn persistent heading toward desired velocity with bounded pitch (|hy| <= 0.56).
                V3 desiredVel = me.velocity + steer * dt;
                if (dNow < 0.30f) {
                    // Tangential wall slide: remove inward velocity component cleanly without popping position!
                    V3 g = sdf.gradient(me.position);
                    float vn = dot(desiredVel, g);
                    if (vn < 0.f)
                        desiredVel = desiredVel - g * (vn * 1.15f);
                    desiredVel += g * (0.35f * (0.30f - dNow) / 0.30f);
                }
                float desiredSpd = length(desiredVel);
                V3 desiredDir = desiredSpd > 0.05f ? desiredVel * (1.f / desiredSpd) : me.heading;
                // Smoothly clamp pitch so fish never pitch vertical and flip roll!
                if (std::abs(desiredDir.y) > 0.56f) {
                    float sy = std::copysign(0.56f, desiredDir.y);
                    float ch = std::sqrt(1.f - sy * sy);
                    V3 hz{desiredDir.x, 0.f, desiredDir.z};
                    float hl = length(hz);
                    hz = hl > 1e-4f ? hz * (ch / hl) : V3{ch, 0.f, 0.f};
                    desiredDir = {hz.x, sy, hz.z};
                }
                float turnRate = 4.2f + 5.5f * f.panic;
                f.heading = norm(voyage::lerp(me.heading, desiredDir, voyage::approach(turnRate, dt)));
                if (std::abs(f.heading.y) > 0.58f) {
                    float sy = std::copysign(0.58f, f.heading.y);
                    float ch = std::sqrt(1.f - sy * sy);
                    V3 hz{f.heading.x, 0.f, f.heading.z};
                    float hl = length(hz);
                    hz = hl > 1e-4f ? hz * (ch / hl) : V3{ch, 0.f, 0.f};
                    f.heading = {hz.x, sy, hz.z};
                }

                float targetSpd = mix(0.54f + 0.14f * std::sin(f.seed + time * 0.4f), 1.85f, f.panic);
                f.speed = mix(me.speed, clamp(desiredSpd, 0.36f, targetSpd), voyage::approach(4.5f, dt));
                f.velocity = f.heading * f.speed;
                f.position = me.position + f.velocity * dt;
                if (f.position.y < floorY)
                    f.position.y = mix(f.position.y, floorY, voyage::approach(12.f, dt));

                // Smooth tail phase (only wrap by exact 2*pi multiples so shader sin(phase) is C-infinity!).
                f.phase = me.phase + (9.5f + 13.f * f.panic + 5.f * f.speed) * dt;
                if (f.phase > 628.31853f)
                    f.phase -= 628.31853f;
            }
        }
    }

    if (!dragging)
        orbit *= std::exp(-dt * 1.6f);
    director.distance = distance;
    director.orbit = orbit;
    camera = director.update(sharks, pockets, sdf, 1.f, dt);
    if (dt <= 0.f && camera.cutThisFrame)
        hasPrevious = false;
}

World World::interpolated(float fraction) const {
    fraction = clamp(fraction);
    if (!hasPrevious || fraction >= 1.f)
        return *this;
    World out = *this;
    out.time = mix(previous.time, time, fraction);
    size_t ns = std::min(previous.sharks.size(), sharks.size());
    for (size_t i = 0; i < ns; ++i) {
        const auto &a = previous.sharks[i];
        const auto &b = sharks[i];
        auto &d = out.sharks[i];
        d.position = voyage::lerp(a.position, b.position, fraction);
        d.yaw = voyage::wrapAngle(a.yaw + voyage::wrapAngle(b.yaw - a.yaw) * fraction);
        d.pitch = mix(a.pitch, b.pitch, fraction);
        d.bank = mix(a.bank, b.bank, fraction);
        d.speed = mix(a.speed, b.speed, fraction);
        d.yawRate = mix(a.yawRate, b.yawRate, fraction);
        d.pitchRate = mix(a.pitchRate, b.pitchRate, fraction);
        d.tailTurn = mix(a.tailTurn, b.tailTurn, fraction);
        float dp = b.phase - a.phase;
        if (std::abs(dp) < 50.f)
            d.phase = a.phase + dp * fraction;
    }
    if (previous.fish.size() == fish.size()) {
        for (size_t i = 0; i < fish.size(); ++i) {
            const auto &a = previous.fish[i];
            const auto &b = fish[i];
            auto &d = out.fish[i];
            d.position = voyage::lerp(a.position, b.position, fraction);
            d.velocity = voyage::lerp(a.velocity, b.velocity, fraction);
            d.heading = norm(voyage::lerp(a.heading, b.heading, fraction));
            d.speed = mix(a.speed, b.speed, fraction);
            d.panic = mix(a.panic, b.panic, fraction);
            float dp = b.phase - a.phase;
            if (dp < -100.f) dp += 628.31853f;
            d.phase = a.phase + dp * fraction;
        }
    }
    if (!camera.cutThisFrame) {
        const auto &pc = previous.camera;
        out.camera.eye = voyage::lerp(pc.eye, camera.eye, fraction);
        out.camera.aim = voyage::lerp(pc.aim, camera.aim, fraction);
        out.camera.up = norm(voyage::lerp(pc.up, camera.up, fraction));
        out.camera.fovY = mix(pc.fovY, camera.fovY, fraction);
        out.camera.view = M4::lookAt(out.camera.eye, out.camera.aim, out.camera.up);
        out.camera.proj = M4::perspective(out.camera.fovY, 1.f, 0.10f, 300.f);
    }
    return out;
}

void World::select(Shot shot, bool cut) {
    director.tuning.forced = shot;
    director.requestShot(shot, cut);
    update(0.f);
}

void World::cinematic(bool enabled, bool paused) {
    if (enabled) {
        director.resume();
    } else {
        director.tuning.autoDirect = false;
        select(Shot::HighChase, paused);
    }
}

void World::buildFishInstances(std::vector<FishInstance> &out) const {
    out.resize(fish.size());
    for (size_t i = 0; i < fish.size(); ++i) {
        const auto &f = fish[i];
        float ph = std::fmod(std::max(0.f, f.phase), 2.f * pi);
        float pn = std::floor(clamp(f.panic, 0.f, 0.99f) * 63.f);
        out[i] = {f.position.x, f.position.y, f.position.z, f.size,
                  f.heading.x, f.heading.y, f.heading.z,
                  float(f.species) * 4096.f + pn * 32.f + ph};
    }
}
} // namespace tank::shipwreck
