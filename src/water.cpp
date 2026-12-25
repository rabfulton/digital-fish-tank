#include "simulation.hpp"
#include "whale_mesh.hpp"

namespace tank {
namespace {
void seedDrifter(Drifter &m, uint32_t id, float width) {
    uint32_t key = hash(id + m.generation * 7331u);
    m.p = {random01(key) * width, random01(key + 1) * worldH};
    m.prevP = m.p;
    m.hasPrev = false;
    m.lifetime = 26.f + 30.f * random01(key + 2);
    m.age = m.generation == 0 ? random01(key + 3) * m.lifetime : 0.f;
    m.depth = random01(key + 4);
    m.illumination = 0.f;
    m.lightR = m.lightG = m.lightB = 0.f;
}
} // namespace

void Simulation::resetWater() {
    wakes.assign(flowW * flowH, {});
    flowGrid.resize(flowW * flowH);
    buildFlow();
    marineSnow.assign(biome == 6 ? 1700 : biome == 2 ? 1100 : 850, {});
    foodMotes.assign(1700, {});
    for (size_t i = 0; i < marineSnow.size(); ++i)
        seedDrifter(marineSnow[i], seed * 997u + i, width);
    for (size_t i = 0; i < foodMotes.size(); ++i)
        seedDrifter(foodMotes[i], seed * 997u + 4096u + i, width);
}

V2 Simulation::current(V2 p) const {
    float x = clamp(p.x * ((flowW - 1) / width), 0, flowW - 1.f);
    float y = clamp(p.y * ((flowH - 1) / worldH), 0, flowH - 1.f);
    int ix = std::min(int(x), flowW - 2), iy = std::min(int(y), flowH - 2);
    const V2 *row = flowGrid.data() + iy * flowW + ix;
    V2 v = mix(mix(row[0], row[1], x - ix), mix(row[flowW], row[flowW + 1], x - ix), y - iy);
    if (stirring) {
        V2 d = p - stirAt;
        v += V2{-d.y, d.x} * (2.2f * std::exp(-dot(d, d) / 35000));
    }
    return v * currentStrength;
}

// A slow countercurrent on either side of the middle layer, shared by
// animals, their loose appendages and the suspended particles around them.
V2 Simulation::currentAtDepth(V2 p, float depth) const {
    V2 flow = current(p);
    if (biome == 0) {
        float shear = (depth - .5f) * currentStrength;
        flow.x += shear * (20.f * std::cos(.048f * time + .0018f * p.y) + 9.f * std::sin(.085f * time));
        flow.y += shear * 7.f * std::sin(.061f * time - .002f * p.x);
    } else if (biome == 2) {
        // Subtle depth shear so far ash near the distant ridge and foreground ash
        // drifting past the massif separate cleanly in parallax.
        float shear = (depth - .5f) * currentStrength;
        flow.x += shear * (11.f * std::cos(.036f * time + .0016f * p.y) + 4.5f * std::sin(.058f * time));
        flow.y += shear * 3.f * std::sin(.044f * time - .0018f * p.x);
    } else if (biome == 6) {
        // Slow abyssal counterdrift so near, rib-plane, and far snow separate in depth.
        float shear = (depth - .45f) * currentStrength;
        flow.x += shear * (9.5f * std::cos(.031f * time + .0014f * p.y) + 4.f * std::sin(.053f * time));
        flow.y += shear * 2.5f * std::sin(.041f * time - .0016f * p.x);
    }
    return flow;
}

// Sample the expensive ambient eddies once per node. The two cross-swells
// travel through the tank at different speeds. Each velocity is perpendicular
// to its wave vector so the surge doesn't sweep all the snow into bands.
void Simulation::buildFlow() {
    float t = time * .08f;
    std::array<V2, 3> centres;
    for (int i = 0; i < 3; i++)
        centres[i] = {(400.f + i * 520 + 80 * std::sin(t * .5f + i)) * width / worldW,
                      400.f + 120 * std::cos(t * .7f + i * 2)};
    constexpr float surge[] = {7.f, 4.5f, 5.f, 6.f, 11.f, 2.4f, 3.f, 4.f, 9.f, 0.f, 0.f};
    static_assert(std::size(surge) == biomes.size());
    float phase = 2 * pi * random01(seed + 617u);
    // The whole forest sits within one long swell. Limit the delay across
    // the view to about a third of a second, even on a wide desktop.
    float forestPhase = phase - .54f * time + .26f * std::sin(.12f * time + phase);
    for (int y = 0; y < flowH; ++y) {
        float py = y * worldH / (flowH - 1);
        float tide = 12 * std::sin(py * .006f + t);
        for (int x = 0; x < flowW; ++x) {
            V2 p{x * width / (flowW - 1), py};
            float roll = std::cos(p.x * .004f - py * .003f - t * .8f);
            V2 v{tide + 6 * roll, -8 * std::cos(p.x * .004f + t * .7f) + 8 * roll};
            for (int i = 0; i < 3; i++) {
                V2 d = p - centres[i];
                v += V2{-d.y, d.x} * ((i % 2 ? -.075f : .09f) * std::exp(-dot(d, d) / 95000));
            }
            v += V2{1, -.35f} * (surge[biome] * std::sin(.0035f * p.x + .01f * py - .52f * time + phase));
            v += V2{1, .45f} * (.52f * surge[biome] * std::sin(.009f * p.x - .02f * py + .83f * time));
            if (biome == 5) {
                float swell = forestPhase + .18f * (float(x) / (flowW - 1) - .5f);
                v.x += (9.f + 18.f * (1.f - py / worldH)) * std::sin(swell);
                v.y += 6.f * std::cos(swell) * std::sin(pi * py / worldH);
            }
            if (biome == 7)
                v *= .62f;
            if (biome == 6)
                v *= .36f;
            if (biome == 2) {
                // Crossflow above the smokers fans the buoyant plumes out to the left.
                v.x -= 14.f * (1.f - py / worldH);
                for (const auto &ch : chimneys) {
                    if (ch.background)
                        continue;
                    for (int k = 0; k < ch.ventCount; ++k) {
                        const auto &vent = ch.vents[k];
                        float dy = vent.p.y - py;
                        if (dy < -25.f || dy > 680.f)
                            continue;
                        float h = std::max(0.f, dy), spread = 32.f + h * .22f;
                        float dx = p.x - vent.p.x;
                        if (std::abs(dx) > 4 * spread)
                            continue;
                        dx -= std::sin(time * .7f + dy * .014f + ch.seed * .01f) * (8.f + dy * .03f);
                        float a = clamp((dy + 25.f) / 45.f);
                        float env = std::exp(-dx * dx / (spread * spread) - h / 560.f) * a * a * (3 - 2 * a);
                        v += V2{-7.f * dx / spread, -34.f} * (vent.strength * env);
                    }
                }
            }
            for (const auto &tap : taps) {
                V2 d = p - tap.p;
                float r = length(d);
                float band = (r - tap.radius()) / 37.f;
                float fade = 1.f - tap.age / .65f;
                v += d * (92.f * fade * std::exp(-band * band) / std::max(24.f, r));
            }
            int i = y * flowW + x;
            flowGrid[i] = v + wakes[i];
        }
    }
}

// Curl of a compact stream function. Water moves down the centre of the
// jet and rolls back on both sides. Only touch nodes inside its footprint.
void Simulation::addWake(V2 centre, V2 axis, float radius, float impulse) {
    V2 side{-axis.y, axis.x};
    float dx = width / (flowW - 1), dy = worldH / (flowH - 1);
    int x0 = std::max(0, int((centre.x - radius) / dx));
    int x1 = std::min(flowW - 1, int((centre.x + radius) / dx));
    int y0 = std::max(0, int((centre.y - radius) / dy));
    int y1 = std::min(flowH - 1, int((centre.y + radius) / dy));
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            V2 d = (V2{x * dx, y * dy} - centre) / radius;
            float f = 1.f - dot(d, d);
            if (f <= 0.f)
                continue;
            V2 curl = axis * f + V2{-d.y, d.x} * (6.f * dot(d, side));
            wakes[y * flowW + x] += curl * (impulse * f * f);
        }
}

void Simulation::addSedimentImpulse(V2 projectedOrigin, float z, V2 projectedVel, float vz, float radius,
                                    float density, float duration, float swirl, float startOffset) {
    if (biome != 6 || density <= .001f || radius <= 1.f || duration <= 0.f)
        return;
    float clampedZ = clamp(z, whaleSedimentZMin + 6.f, whaleSedimentZMax - 6.f);
    float w = 1.f - clampedZ / whaleEyeZ;
    float x3d = clamp(width * .5f + (projectedOrigin.x - width * .5f) * w, 0.f, width);
    float y3d = clamp(whaleEyeY + (projectedOrigin.y - whaleEyeY) * w, whaleBed - whaleSedimentHeight + 8.f,
                      whaleBed - 3.f);
    if (sedimentImpulses.size() >= 2048)
        sedimentImpulses.erase(sedimentImpulses.begin());
    float tStart = std::max(0.f, time + startOffset);
    float tEnd = tStart + duration;
    sedimentImpulses.push_back({x3d, y3d, clampedZ, projectedVel.x * w, projectedVel.y * w, vz, radius,
                                density, swirl, tStart, tEnd});
    lastSedimentTime = std::max(lastSedimentTime, tEnd);
}

// Unified seafloor contact & motion-driven sediment disturbance:
// every moving creature segment or appendage near the seabed stirs dust directly at
// its current contact point in proportion to ground proximity, shear speed, and |Δv|.
void Simulation::updateBedDisturbance(float dt) {
    if (biome != 6 || dt <= 0.f)
        return;

    // Expected displaced water mass relative to one adult eelpout spine segment (~1.0),
    // scaling silt volume, puff radius, lift, and grain count proportionally to creature bulk.
    auto displacedMass = [](const Creature &c) {
        float s = creatureScale(c);
        float s2 = s * s;
        switch (c.species) {
            case Species::Eel:
                return 6.0f * s2;
            case Species::Snook:
                return 1.8f * s2;
            case Species::Squid:
                return 2.2f * s2;
            case Species::Octopus:
                return 2.6f * s2;
            case Species::Shrimp:
                return .24f * s2;
            case Species::Shoal:
            case Species::Ribbon:
                return .18f * s2;
            default:
                return .85f * s2;
        }
    };

    auto emitGrains = [&](const Creature &c, V2 origin, float z, V2 siltVel, float strength, float massScale,
                          float grainScale, float spreadW, uint32_t salt) {
        if (sediment.size() >= 48)
            sediment.erase(sediment.begin());
        float bed = whaleFloorAtZ(z);
        uint32_t key = hash(seed + c.id * 211u + uint32_t(time * 24.f) + salt);
        auto &puff = sediment.emplace_back();
        puff.depth = c.depth;
        puff.grainScale = grainScale;
        float sizeScale = clamp(std::sqrt(massScale), .30f, 1.25f);
        puff.duration = (1.35f + .45f * sizeScale) + .6f * random01(key + 1) + .30f * strength * sizeScale;
        size_t maxCount = size_t(3.5f + (8.f + 16.f * strength) * sizeScale);
        puff.count = std::min(puff.grains.size(), maxCount);
        float baseLift = std::max(15.5f, -siltVel.y * 1.15f);
        for (size_t i = 0; i < puff.count; ++i) {
            uint32_t k = key + 5u * uint32_t(i) + 2u;
            auto &g = puff.grains[i];
            g.weight = random01(k);
            float spread = 2.f * random01(k + 1) - 1.f;
            g.p = {origin.x + spread * (i == 0 ? spreadW * .35f : spreadW), bed - 1.f};
            float boost = mix(.82f, 1.38f, g.weight);
            float lift = baseLift * boost * (.58f + .80f * random01(k + 2));
            float sx = siltVel.x * boost + spread * (spreadW * 2.2f + 4.f * sizeScale) +
                       (spreadW * 2.0f + 4.f * sizeScale) * (random01(k + 3) - .5f);
            g.v = {sx, -lift};
            g.z = z + (random01(k + 4) - .5f) * (spreadW * 2.6f);
        }
    };

    const size_t n = std::min(creatures.size(), previous.size());
    for (size_t ci = 0; ci < n; ++ci) {
        auto &c = creatures[ci];
        const auto &old = previous[ci];
        if (c.cooldown > 0 || old.cooldown > 0 || c.id != old.id)
            continue;
        if (length(c.p - old.p) > 65.f)
            continue;

        float s = creatureScale(c);
        float cMass = displacedMass(c);
        float bodyAccel = length(c.v - old.v) / dt;
        float bestScore = 0.f, bestStrength = 0.f, bestZ = whaleZ(c.depth);
        V2 bestOrigin{}, bestSiltVel{};
        uint32_t bestSalt = 0;

        auto disturbSegment = [&](V2 pos, V2 prevPos, float z, float prevZ, float segRad, float reach,
                                  float accel, float extraSpeed, float segMass, float grainWeight,
                                  uint32_t segKey) {
            float bed = whaleFloorAtZ(z);
            float gap = std::max(0.f, bed - (pos.y + segRad));
            if (gap >= reach)
                return;
            float prox = clamp(1.f - gap / reach);
            float proxWeight = prox * (.45f + .55f * prox);

            V2 vel = (pos - prevPos) / dt;
            float vz = (z - prevZ) / dt;
            float speed = std::hypot(vel.x, vel.y, vz) + extraSpeed;

            // Critical Shields bed-shear threshold + impulsive acceleration (Δv/dt).
            float shear = std::max(0.f, speed - 9.f);
            float impulse = std::max(0.f, accel - 32.f) * .20f;
            float energy = (shear + impulse) * proxWeight;
            if (energy < 1.25f)
                return;

            float strength = clamp(energy / 38.f, 0.f, 1.35f);
            float sizeFactor = std::cbrt(std::max(.01f, segMass));

            // Entrained silt tracks the segment's actual motion, scaled by displaced mass/size.
            float liftScale = clamp(.28f + .72f * sizeFactor, .45f, 1.15f);
            float lift = (13.f + 22.f * strength + std::max(0.f, -vel.y) * .26f +
                          std::max(0.f, vel.y) * .22f) * (.55f + .45f * prox) * liftScale;
            V2 siltVel{vel.x * .42f * liftScale, -lift};
            float siltVz = vz * .48f * liftScale;
            if (vel.y > 4.f)
                siltVz += ((segKey & 1u) ? 1.f : -1.f) * std::min(15.f, vel.y * .42f) * liftScale;

            float rad = clamp((segRad * 1.15f + 4.8f + 4.2f * strength) * clamp(sizeFactor, .45f, 1.25f),
                              4.5f, 16.5f);
            float densRate = (4.2f + 10.5f * strength) * clamp(segMass, 0.f, 1.35f);
            float swirl = (.35f + .85f * strength) * clamp(sizeFactor, .35f, 1.2f) *
                          (vel.x >= 0.f ? 1.f : -1.f);

            // Single-step impulse over [time - dt, time] directly beneath this moving segment.
            if (densRate > .15f)
                addSedimentImpulse({pos.x, bed - clamp(segRad * .95f * liftScale, 4.f, 9.5f)}, z, siltVel,
                                   siltVz, rad, densRate, dt, swirl, -dt);

            float gScore = energy * grainWeight;
            if (gScore > bestScore) {
                bestScore = gScore;
                bestStrength = strength;
                bestOrigin = {pos.x, bed};
                bestSiltVel = siltVel;
                bestZ = z;
                bestSalt = segKey;
            }
        };

        if (c.species == Species::Eel) {
            auto spine = eelSpine(c);
            auto oldSpine = eelSpine(old);
            // Sample evenly along the full articulated body from shoulders to tail.
            constexpr std::array<size_t, 6> nodes = {2, 6, 10, 14, 17, 20};
            float segMass = cMass / float(nodes.size());
            for (size_t idx : nodes) {
                float f = float(idx) / 23.f;
                float segRad = (8.f - 4.5f * f) * s;
                float reach = 28.f * s;
                float segAccel = bodyAccel * (.55f + .65f * f);
                // Ballistic grain propulsion peaks on the muscular rear tail paddle (f ≈ 0.74);
                // all 6 segments stir volumetric silt directly wherever they contact the bed.
                float paddle = std::exp(-std::pow((f - .74f) / .09f, 2.f));
                disturbSegment(spine[idx], oldSpine[idx], c.eelZ[idx], old.eelZ[idx], segRad, reach,
                               segAccel, 0.f, segMass, .08f + .92f * paddle, uint32_t(idx * 37u));
            }
            bool strongKick = bodyAccel > 34.f && bestStrength > .12f;
            if (bestScore > 1.8f && (c.siltCooldown <= 0.f || strongKick)) {
                emitGrains(c, bestOrigin, bestZ, bestSiltVel, bestStrength, segMass,
                           .58f * (.75f + .30f * s), 7.5f * s, bestSalt);
                c.siltCooldown = .22f + .16f * random01(hash(seed + c.id * 97u + uint32_t(time * 16.f)));
            }
        } else if (c.species == Species::Shrimp) {
            // Disturb silt strictly on seabed sediment contact, never while perched on bone.
            if (c.bonePatch >= 0)
                continue;
            float z = whaleZ(c.depth);
            float prevZ = whaleZ(old.depth);
            float facing = std::cos(c.bodyYaw);
            float oldFacing = std::cos(old.bodyYaw);
            float legRad = 7.5f * s;
            float reach = 34.f;
            // Only add subtle feeding-leg picking motion when the shrimp is actually resting on the sand.
            float bed = whaleFloorAtZ(z);
            bool touchingSand = (bed - (c.p.y + legRad)) < 4.5f;
            float pickMotion = (!c.swimming && touchingSand && std::sin(c.phase * .65f) > .94f) ? 14.f : 0.f;

            // Divide the shrimp's small displaced mass across its front feeding legs and rear tail fan.
            disturbSegment(c.p + V2{facing * 6.5f * s, 0}, old.p + V2{oldFacing * 6.5f * s, 0}, z, prevZ,
                           legRad, reach, bodyAccel * .55f, pickMotion, cMass * .35f, .8f, 11u);
            disturbSegment(c.p + V2{-facing * 8.5f * s, 0}, old.p + V2{-oldFacing * 8.5f * s, 0}, z, prevZ,
                           legRad, reach, bodyAccel * 1.0f, 0.f, cMass * .65f, 1.f, 37u);

            if (bestScore > 1.25f && c.siltCooldown <= 0.f) {
                emitGrains(c, bestOrigin, bestZ, bestSiltVel, bestStrength, cMass * .65f,
                           .35f * (.72f + .38f * s), 2.8f * s, bestSalt);
                c.siltCooldown = (c.swimming ? 1.5f : 3.2f) +
                                 1.6f * random01(hash(seed + c.id * 173u + uint32_t(time * 8.f)));
            }
        } else if (c.species == Species::Squid) {
            float z = whaleZ(c.depth);
            float prevZ = whaleZ(old.depth);
            disturbSegment(c.p, old.p, z, prevZ, bodyRadius(c), 96.f, bodyAccel * 1.2f, 0.f,
                           cMass * .55f, 1.f, 51u);
            // Trailing arm tips brushing the seafloor.
            for (size_t ai = 0; ai < c.arms.size(); ai += 2) {
                const auto &arm = c.arms[ai];
                constexpr size_t tip = ArmChain::nodes - 1;
                disturbSegment(arm.pos[tip], arm.prev[tip], z, prevZ, 3.5f * s, 18.f, 0.f, 0.f,
                               cMass * .11f, .8f, uint32_t(71u + ai * 13u));
            }
            if (bestScore > 2.2f && c.siltCooldown <= 0.f) {
                emitGrains(c, bestOrigin, bestZ, bestSiltVel, bestStrength, cMass * .55f, .68f, 8.f * s,
                           bestSalt);
                c.siltCooldown = 1.4f + 1.2f * random01(hash(seed + c.id * 131u + uint32_t(time * 8.f)));
            }
        } else {
            float z = whaleZ(c.depth);
            float prevZ = whaleZ(old.depth);
            disturbSegment(c.p, old.p, z, prevZ, bodyRadius(c), 22.f * s, bodyAccel, 0.f, cMass, 0.f, 91u);
        }
    }
}

void Simulation::updateWater(float dt) {
    // Deposit from the last completed step, in stable creature order. A
    // passing animal leaves a short-lived trail, even after it turns away.
    float decay = std::exp(-dt * 1.65f);
    for (auto &v : wakes)
        v *= decay;
    for (const auto &c : creatures) {
        if (c.cooldown > 0)
            continue;
        float r = bodyRadius(c);
        if (c.species == Species::Medusa) {
            V2 down = rotate({0, 1}, c.angle);
            addWake(c.p + down * (1.55f * r), down, 62.f + r, c.activity * 94.f * dt);
        } else if (c.species != Species::Ribbon && c.species != Species::Shrimp) {
            V2 slip = c.v - current(c.p);
            float speed = length(slip);
            float power = clamp((speed - 35.f) / 95.f);
            if (power > 0.f) {
                V2 jet = -slip / speed;
                addWake(c.p + jet * (2.1f * r), jet, 38.f + 1.8f * r, power * r * 4.f * dt);
            }
        }
    }
    if (biome == 7 && nurseryVisitor.passing()) {
        const auto &f = nurseryVisitor;
        V2 aft = -V2{f.facing() * std::cos(f.yaw) * std::cos(f.pitch), std::sin(f.pitch)};
        V2 tail = nurseryVisitorPosition() + aft * ((f.tail - f.pivot) * f.scale());
        addWake(tail, norm(aft), 70.f, f.thrust * dt);
    }
    for (auto &v : wakes)
        if (dot(v, v) > 35.f * 35.f)
            v = limit(v, 35.f);
    buildFlow();

    // Each grain samples the local water. Coarse heavy grains follow fast
    // ballistic arcs (gravity minus buoyancy) and rain back down within ~1 s,
    // while finer silt lingers into the swirling volumetric plume.
    for (auto &puff : sediment) {
        puff.age += dt;
        size_t live = 0;
        for (size_t i = 0; i < puff.count; ++i) {
            auto &g = puff.grains[i];
            float w2 = g.weight * g.weight;
            float drag = 1.f - std::exp(-dt * mix(1.28f, 2.35f, g.weight));
            V2 flow = current(g.p);
            float terminal = 2.2f + 18.f * w2;
            V2 drift{flow.x * mix(1.f, .42f, g.weight), flow.y * .4f + terminal};
            g.v = mix(g.v, drift, drag);
            g.v.y += 28.f * w2 * dt;
            g.p += g.v * dt;
            if (g.p.y < surfaceFloor(g.p.x, puff.depth))
                puff.grains[live++] = g;
        }
        puff.count = live;
    }
    std::erase_if(sediment, [](const SiltPuff &p) { return !p.count || p.age >= p.duration; });
    std::erase_if(sedimentImpulses, [&](const SiltImpulse &imp) { return imp.endTime < time - 5.5f; });

    // A jet carries and lights particles near the bell in all three dimensions.
    // Work bell-first so the normal case visits only nine lights per particle.
    if (biome == 0) {
        for (auto &m : marineSnow)
            m.illumination = 0.f;
        for (const auto &c : creatures) {
            if (c.species != Species::Medusa || c.cooldown > 0)
                continue;
            V2 down = rotate({0, 1}, c.angle);
            float radius = 125.f * physicalScale(c);
            float brightness = (.48f + .52f * c.activity + 1.8f * c.flashEnergy) * clamp(c.age * .5f);
            for (auto &m : marineSnow) {
                float dz = deepZ(m.depth) - deepZ(c.depth);
                if (std::abs(dz) >= radius)
                    continue;
                V2 d = (m.p - c.p) / c.projection;
                float falloff = 1.f - (dot(d, d) + dz * dz) / (radius * radius);
                if (falloff <= 0.f)
                    continue;
                m.illumination += brightness * falloff * falloff;
                // The centre jet and its two curling edges are local to this
                // depth, superimposed on the broad wake in the flow grid.
                float along = dot(d, down);
                if (along > 0 && c.activity > .01f) {
                    V2 lateral = d - down * along;
                    float core = clamp(1.f - (dot(lateral, lateral) + dz * dz) / (.14f * radius * radius));
                    float jet = c.activity * currentStrength * falloff * clamp(along / (radius * .35f));
                    m.p += (down * (42.f * core - 8.f) + lateral * (.32f * core)) * (jet * dt * c.projection);
                }
            }
        }
    } else if (biome == 2) {
        // Drifting volcanic ash stays near-invisible in dark intervals and catches brief
        // 3D bioluminescent flashes (plus faint ember glow right over active vent lips).
        for (auto &m : marineSnow) {
            m.illumination = 0.f;
            m.lightR = m.lightG = m.lightB = 0.f;
        }
        for (const auto &c : creatures) {
            if (c.cooldown > 0)
                continue;
            float lum = hadalLuminescence(c, time, seed);
            if (lum < .10f)
                continue;
            float cz = spireZ(c.depth);
            float phys = physicalScale(c);
            float proj = std::max(.35f, c.projection);
            float radius = (c.species == Species::Squid    ? 168.f
                            : c.species == Species::Medusa ? 140.f
                            : c.species == Species::Hunter ? 105.f
                            : c.species == Species::Eel    ? 96.f
                                                           : 82.f) *
                           phys;
            float brightness = lum * lum * (c.species == Species::Squid    ? 1.55f
                                            : c.species == Species::Medusa ? 1.35f
                                            : c.species == Species::Hunter ? 1.10f
                                                                           : 1.00f) *
                               clamp(c.age * .5f);
            float lr = .48f, lg = .84f, lb = .92f;
            if (c.species == Species::Squid) {
                lr = .74f;
                lg = .68f;
                lb = .98f;
            } else if (c.species == Species::Hunter) {
                lr = .86f;
                lg = .66f;
                lb = .44f;
            } else if (c.species == Species::Eel) {
                lr = .54f;
                lg = .76f;
                lb = .88f;
            }
            float screenRad = radius * proj;
            float invProj = 1.f / proj;
            float invR2 = 1.f / (radius * radius);
            bool squidJet = c.species == Species::Squid && c.swimDrive > .12f;
            V2 wakeDir = squidJet ? rotate({-1.f, 0.f}, c.angle) : V2{};
            for (auto &m : marineSnow) {
                float dz = spireZ(m.depth) - cz;
                if (std::abs(dz) >= radius)
                    continue;
                float dx = m.p.x - c.p.x;
                if (std::abs(dx) >= screenRad)
                    continue;
                float dy = m.p.y - c.p.y;
                if (std::abs(dy) >= screenRad)
                    continue;
                V2 d{dx * invProj, dy * invProj};
                float falloff = 1.f - (dot(d, d) + dz * dz) * invR2;
                if (falloff <= 0.f)
                    continue;
                float contrib = brightness * falloff * falloff;
                m.illumination += contrib;
                m.lightR += lr * contrib;
                m.lightG += lg * contrib;
                m.lightB += lb * contrib;
                if (squidJet) {
                    float wake = c.swimDrive * currentStrength * falloff * falloff;
                    m.p += wakeDir * (14.f * wake * dt * proj);
                }
            }
        }
        for (const auto &b : blooms) {
            float fade = clamp(1.f - b.age / 7.f);
            if (fade <= .05f)
                continue;
            constexpr float radius = 175.f;
            constexpr float invR2 = 1.f / (radius * radius);
            for (auto &m : marineSnow) {
                float dz = spireZ(m.depth) - (-45.f);
                if (std::abs(dz) >= radius)
                    continue;
                float dx = m.p.x - b.p.x;
                if (std::abs(dx) >= radius)
                    continue;
                float dy = m.p.y - b.p.y;
                if (std::abs(dy) >= radius)
                    continue;
                float falloff = 1.f - (dx * dx + dy * dy + dz * dz) * invR2;
                if (falloff <= 0.f)
                    continue;
                float contrib = fade * 1.05f * falloff * falloff;
                m.illumination += contrib;
                m.lightR += .56f * contrib;
                m.lightG += .88f * contrib;
                m.lightB += .78f * contrib;
            }
        }
        // Keep ash lit purely by bioluminescent swimmers and blooms (no warm vent glow on ash).
    } else if (biome == 6) {
        // Bioluminescent residents and nutrient blooms illuminate nearby snow in 3D,
        // so flakes only catch light when a glowing animal passes at their own depth.
        for (auto &m : marineSnow) {
            m.illumination = 0.f;
            m.lightR = m.lightG = m.lightB = 0.f;
        }
        for (const auto &c : creatures) {
            if (c.cooldown > 0 || c.whaleGlow < .04f)
                continue;
            float cz = whaleZ(c.depth);
            float phys = physicalScale(c);
            float proj = std::max(.35f, c.projection);
            float radius = (c.species == Species::Squid    ? 140.f
                            : c.species == Species::Snook  ? 110.f
                            : c.species == Species::Eel    ? 100.f
                            : c.species == Species::Shrimp ? 82.f
                                                           : 72.f) *
                           phys;
            float brightness = c.whaleGlow * (c.species == Species::Squid    ? 1.45f
                                              : c.species == Species::Shrimp ? 1.15f
                                              : c.species == Species::Snook  ? .90f
                                              : c.species == Species::Eel    ? .85f
                                                                             : .95f) *
                               clamp(c.age * .5f);
            float lr = .44f, lg = .88f, lb = .96f;
            if (c.species == Species::Squid) {
                lr = .68f;
                lg = .64f;
                lb = 1.f;
            } else if (c.species == Species::Shrimp) {
                lr = .70f;
                lg = .92f;
                lb = .86f;
            } else if (c.species == Species::Eel) {
                lr = .50f;
                lg = .76f;
                lb = .92f;
            } else if (c.species == Species::Snook) {
                lr = .62f;
                lg = .84f;
                lb = .76f;
            }
            float screenRad = radius * proj;
            float invProj = 1.f / proj;
            float invR2 = 1.f / (radius * radius);
            bool squidJet = c.species == Species::Squid && c.swimDrive > .12f;
            V2 wakeDir = squidJet ? rotate({-1.f, 0.f}, c.angle) : V2{};
            for (auto &m : marineSnow) {
                float dz = whaleZ(m.depth) - cz;
                if (std::abs(dz) >= radius)
                    continue;
                float dx = m.p.x - c.p.x;
                if (std::abs(dx) >= screenRad)
                    continue;
                float dy = m.p.y - c.p.y;
                if (std::abs(dy) >= screenRad)
                    continue;
                V2 d{dx * invProj, dy * invProj};
                float falloff = 1.f - (dot(d, d) + dz * dz) * invR2;
                if (falloff <= 0.f)
                    continue;
                float contrib = brightness * falloff * falloff;
                m.illumination += contrib;
                m.lightR += lr * contrib;
                m.lightG += lg * contrib;
                m.lightB += lb * contrib;
                if (squidJet) {
                    float wake = c.swimDrive * currentStrength * falloff * falloff;
                    m.p += wakeDir * (14.f * wake * dt * proj);
                }
            }
        }
        for (const auto &b : blooms) {
            float fade = clamp(1.f - b.age / 7.f);
            if (fade <= .05f)
                continue;
            constexpr float radius = 165.f;
            constexpr float invR2 = 1.f / (radius * radius);
            for (auto &m : marineSnow) {
                float dz = whaleZ(m.depth) + 20.f;
                if (std::abs(dz) >= radius)
                    continue;
                float dx = m.p.x - b.p.x;
                if (std::abs(dx) >= radius)
                    continue;
                float dy = m.p.y - b.p.y;
                if (std::abs(dy) >= radius)
                    continue;
                float falloff = 1.f - (dx * dx + dy * dy + dz * dz) * invR2;
                if (falloff <= 0.f)
                    continue;
                float contrib = fade * 1.1f * falloff * falloff;
                m.illumination += contrib;
                m.lightR += .55f * contrib;
                m.lightG += .92f * contrib;
                m.lightB += .80f * contrib;
            }
        }
    }

    auto carry = [&](std::vector<Drifter> &motes, uint32_t offset, float settling) {
        for (size_t i = 0; i < motes.size(); ++i) {
            auto &m = motes[i];
            m.prevP = m.p;
            m.hasPrev = true;
            m.age += dt;
            if (m.age >= m.lifetime) {
                ++m.generation;
                seedDrifter(m, seed * 997u + offset + i, width);
            }
            m.p += (settling ? currentAtDepth(m.p, m.depth) : current(m.p)) * dt;
            m.p.y += (2.f + m.depth * 5.f) * settling * dt;
            if (m.p.x < 0 || m.p.x >= width) {
                m.p.x -= width * std::floor(m.p.x / width);
                m.prevP.x = m.p.x;
            }
            if (m.p.y < 0 || m.p.y >= worldH) {
                m.p.y -= worldH * std::floor(m.p.y / worldH);
                m.prevP.y = m.p.y;
            }
        }
    };
    carry(foodMotes, 4096u, 0.f);
    carry(marineSnow, 0u, biome == 1 ? -.65f : biome == 2 ? -1.1f : 1.f);

    // Rooted fronds load up in a passing surge. The tips follow the stem
    // with a second, slower response, then relax after the water has turned.
    auto flex = [&](Sway &s, V2 root, float height) {
        float load = current(root - V2{0, .55f * height}).x;
        float tip = current(root - V2{0, height}).x;
        float delay = .24f + height * .0016f;
        s.stem = mix(s.stem, clamp(load / 100.f, -.36f, .36f), 1.f - std::exp(-dt / delay));
        s.tip = mix(s.tip, .58f * s.stem + .42f * clamp(tip / 100.f, -.36f, .36f),
                    1.f - std::exp(-dt / (1.35f * delay)));
    };
    if (biome == 0) {
        for (auto &p : plants)
            flex(p.sway, {p.x, surfaceFloor(p.x, p.depth)}, p.height);
        for (auto &p : backgroundPlants)
            flex(p.sway, {p.x, surfaceFloor(p.x, p.depth)}, .88f * p.height);
    } else if (biome == 5) {
        updateKelp(dt);
    } else if (biome == 4) {
        for (auto &c : corals)
            if (c.type == 3)
                flex(c.sway, {c.x, c.y}, 78.f * c.scale);
    }
}
} // namespace tank
