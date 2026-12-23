#include "scene.hpp"

namespace tank {
// The trail records the path of the head. Bend its tangents to carry a wave
// towards the tail without stretching the animal as the amplitude changes.
std::array<V2, 24> Simulation::eelSpine(const Creature &c) const {
    auto spine = c.trail;
    V2 eye{width * .5f, whaleEyeY};
    float s = creatureScale(c), link = eelSegment * s;
    for (size_t i = 1; i < spine.size(); ++i) {
        float bed = biome == 6 ? whaleFloorAtZ(c.eelZ[i]) : worldH;
        float f = float(i) / (spine.size() - 1);
        float wave = std::sin(c.phase - f * 9.1f);
        float swing = (.07f + 1.13f * c.swimDrive) * (.06f + f);
        // The sand stroke is already in the trail. Recover the wider swimming
        // wave progressively as each section comes clear of the bottom.
        if (biome == 6)
            swing *= clamp(((bed - c.trail[i].y) / s - 17.f) / 32.f);
        V2 back = c.trail[i] - c.trail[i - 1];
        if (biome == 6) {
            // Bend in the plane perpendicular to Z before reprojecting. This
            // preserves the 3D link length even when viewed almost end-on.
            float w = 1.f - c.eelZ[i] / whaleEyeZ;
            float dz = (c.eelZ[i] - c.eelZ[i - 1]) / whaleEyeZ;
            V2 flat = back * w - (c.trail[i - 1] - eye) * dz;
            back = (rotate(flat, swing * wave) + (spine[i - 1] - eye) * dz) / w;
        } else {
            back = rotate(back, swing * wave);
        }
        // The tail sweeps almost horizontally along the bed at touchdown.
        float limitY = bed - (8.f - 7.f * f) * s - spine[i - 1].y;
        if (back.y > limitY) {
            float span = biome == 6 ? length(back) : link;
            back.y = clamp(limitY, -span, span);
            back.x = std::copysign(std::sqrt(std::max(0.f, span * span - back.y * back.y)), back.x);
        }
        spine[i] = spine[i - 1] + back;
    }
    return spine;
}

void Simulation::setEelDepth(Creature &c) const {
    uint32_t key = hash(aiSeed() + c.id * 473u);
    if (biome == 2) {
        // Stagger depths across the far side of the chimneys: half behind the plume, half within it.
        c.depth = (c.id % 2 ? .51f : .35f) + .04f * random01(key + 3);
    } else if (biome == 6) {
        // The flipper phalanges extend to z ≈ +263 in front of the skull. Keep the
        // near-apron home plane strictly in front of the flipper tips so crawling eels
        // never clip through the bone while still diving back into the wreck at its ends.
        c.depth = (c.id % 2 ? 1.072f : 1.055f) + .01f * random01(key + 2);
    }
    c.eelHomeDepth = c.depth;
    c.depthVel = 0;
    c.eelZ.fill(whaleZ(c.depth));
    c.exploreIn = c.id % 2 ? 40.f : 0.f;
}

void Simulation::spawnEel(Creature &c) {
    setEelDepth(c);
    uint32_t key = hash(aiSeed() + c.id * 473u);
    c.rest = 12.f + 15.f * random01(key + 1);
    if (biome == 6) {
        // One starts near the sand, the other above the vertebrae.
        bool near = c.id % 2;
        if (near) {
            float x = width * .5f - whaleScale(width) * (216.f + 48.f * random01(key + 3));
            c.p = {x, surfaceFloor(x, c.depth) - 78.f};
        } else {
            c.depth = .43f + 100.f * whaleScale(width) / 430.f;
            c.eelZ.fill(whaleZ(c.depth));
            c.p = {width * .5f + 440.f * whaleScale(width), surfaceFloor(0, c.depth) - 210.f};
        }
        c.rest = near ? 2.f + random01(key + 4) * 3.f : c.rest;
    } else if (biome == 2) {
        float lane = (c.id % 3 + .5f) / 3.f;
        float x = .13f + .74f * lane + .12f * (random01(key + 2) - .5f);
        float floor = surfaceFloor(x * width, c.depth);
        c.p = {x * width, mix(225.f, floor - 100.f, .3f + .62f * random01(key + 4))};
    }
    float side = c.p.x < width * .5f ? 1.f : -1.f;
    c.angle = side > 0 ? 0 : pi;
    c.v = {side * 28.f, 0};
    c.destination = c.p + V2{side * width * .25f, 0};
    c.locomotionClock = 3.f + random01(key + 5) * 4.f;
    c.desiredSpeed = 30.f;
    c.swimDrive = .55f;
}

namespace {
constexpr float glideDuration = 6.f;

bool nearBed(EelMode mode) {
    return mode == EelMode::Glide || mode == EelMode::Rest || mode == EelMode::Crawl;
}

float ease(float u) {
    u = clamp(u);
    return u * u * (3.f - 2.f * u);
}

// In whaleLayout coordinates, relative to the seabed below the centre of the tank.
// Enter over the loose vertebrae, dip under the dorsal ridge, then bank through
// the shoulder opening between the braincase and the first rib (or reverse).
struct PassagePoint {
    float x, lift, z;
};
constexpr PassagePoint passage[] = {{400, 160, 100},  {314, 168, 55},   {266, 132, -12}, {180, 118, -35},
                                    {79, 164, -15},   {5, 129, 21},     {-52, 153, 76},  {-84, 209, 166},
                                    {-118, 294, 191}, {-199, 291, 191}, {-280, 261, 191}};
constexpr int lastPoint = int(std::size(passage)) - 1;

PassagePoint ribPoint(float progress, float variation) {
    int i = std::min(int(progress), lastPoint - 1);
    auto &a = passage[std::max(i - 1, 0)], &b = passage[i], &c = passage[i + 1],
         &d = passage[std::min(i + 2, lastPoint)];
    float t = progress - i;
    auto curve = [t](float p, float q, float r, float s) {
        return q + .5f * t * ((r - p) + t * ((2 * p - 5 * q + 4 * r - s) + t * (3 * (q - r) + s - p)));
    };
    float room = clamp(std::min(progress - 1.f, 6.f - progress));
    return {curve(a.x, b.x, c.x, d.x), curve(a.lift, b.lift, c.lift, d.lift) + 29.f * variation * room,
            curve(a.z, b.z, c.z, d.z) - 21.f * variation * room};
}
V2 projectRibPoint(PassagePoint p, float width) {
    float s = whaleScale(width);
    return V2{width * .5f, whaleEyeY} +
           V2{p.x * s, whaleBed - whaleEyeY - p.lift * s} / (1.f - p.z * s / whaleEyeZ);
}
} // namespace

V2 Simulation::exploreRibs(Creature &c, float dt) {
    float s = whaleScale(width);
    float variation = 2.f * random01(aiSeed() + 719u * c.id + 31u * c.decisions) - 1.f;
    float u = c.ribProgress;
    PassagePoint point = ribPoint(u, variation);
    V2 target = projectRibPoint(point, width);
    // Slow to investigate the inside of the arch. A tap speeds up the passage
    // without sending the animal sideways through a rib.
    float speed = 43.f + 7.f * std::sin(c.age * .72f) + 21.f * c.fear;
    speed *= 1.f - .49f * std::exp(-3.f * (u - 4.f) * (u - 4.f));
    float ahead = clamp(u + c.ribDirection * .04f, 0.f, float(lastPoint));
    PassagePoint next = ribPoint(ahead, variation);
    V2 delta{next.x - point.x, next.lift - point.lift};
    float dz = next.z - point.z;
    float distance = s * std::sqrt(dot(delta, delta) + dz * dz);
    // If the current pushes us off course, slow the advance of the guide as
    // well as the stroke. Otherwise the eel can overshoot the last rib.
    float lag = std::hypot(length(target - c.p), point.z * s - whaleZ(c.depth));
    float rate = speed * clamp(1.3f - lag / 60.f, .05f, 1.f) / std::max(.01f, distance);
    V2 tangent = (projectRibPoint(next, width) - target) * rate;
    V2 desired = tangent + limit((target - c.p) * 1.7f, 36.f);
    float zSpeed = dz * s * rate + 2.f * (point.z * s - whaleZ(c.depth));
    c.depthVel = mix(c.depthVel, clamp(zSpeed, -55.f, 55.f), 1.f - std::exp(-dt * 4.f));
    c.depth = clamp(c.depth + dt * c.depthVel / 430.f, 0.f, 1.12f);
    float turn = std::remainder(std::atan2(desired.y, desired.x) - c.angle, 2 * pi);
    c.angularVelocity = mix(c.angularVelocity, clamp(3.f * turn, -1.65f, 1.65f), 1.f - std::exp(-dt * 6.f));
    c.angle = std::remainder(c.angle + dt * c.angularVelocity, 2 * pi);
    c.swimDrive = mix(c.swimDrive, clamp(speed / 78.f), 1.f - std::exp(-2.f * dt));
    c.ribProgress = clamp(u + (ahead - u) * rate * dt, 0.f, float(lastPoint));
    if (u == ahead || c.locomotionClock <= 0) {
        c.eelMode = EelMode::Cruise;
        c.locomotionClock = 0;
        c.rest = 12.f + 15.f * random01(c.id + c.decisions);
    }
    return limit((desired - c.v) * 4.5f + desired * .49f, 145.f);
}

V2 Simulation::steerEel(Creature &c, float dt, V2 habitat, V2 escape) {
    c.locomotionClock -= dt;
    c.rest -= dt;
    float bed = surfaceFloor(c.p.x, c.depth);
    float gap = bed - c.p.y - bodyRadius(c);
    float side = std::cos(c.angle) >= 0 ? 1.f : -1.f;
    uint32_t key = hash(aiSeed() + c.id * 137u + c.decisions * 977u);
    bool startled = c.fear > .32f;

    if (biome == 6) {
        if (c.eelMode == EelMode::Cruise && c.exploreIn >= 0 && !startled)
            c.exploreIn = std::max(0.f, c.exploreIn - dt);
        if (c.eelMode == EelMode::Cruise && c.exploreIn == 0 && !startled &&
            !WhaleMeshBundle::get().vertices.empty()) {
            c.ribDirection = c.p.x > width * .5f + 55.f * whaleScale(width) ? 1 : -1;
            c.ribProgress = c.ribDirection == 1 ? 0.f : float(lastPoint);
            c.destination = projectRibPoint(passage[int(c.ribProgress)], width);
            c.eelMode = EelMode::Approach;
            c.exploreIn = -1;
            c.locomotionClock = 29.f;
            ++c.decisions;
        }
        if (c.eelMode == EelMode::Approach) {
            if (length(c.destination - c.p) < 52.f) {
                c.eelMode = EelMode::Explore;
                c.locomotionClock = 44.f;
            } else if (startled || c.locomotionClock <= 0) {
                c.eelMode = EelMode::Cruise;
                c.locomotionClock = 0;
            }
        }
        if (c.eelMode == EelMode::Explore)
            return exploreRibs(c, dt);
        float zGoal = whaleZ(c.eelHomeDepth);
        if (c.eelMode == EelMode::Approach &&
            (c.ribDirection < 0 || c.p.x > width * .5f + 330.f * whaleScale(width)))
            zGoal = passage[int(c.ribProgress)].z * whaleScale(width);
        c.depthVel =
            mix(c.depthVel, clamp((zGoal - whaleZ(c.depth)) * 1.4f, -30.f, 30.f), 1.f - std::exp(-4.f * dt));
        c.depth = clamp(c.depth + c.depthVel * dt / 430.f, 0.f, 1.12f);
        if (c.eelMode == EelMode::Cruise && c.rest <= 0 && !startled && whaleZ(c.depth) > 266.f) {
            c.eelMode = EelMode::Descend;
            c.locomotionClock = 30.f;
        }
        float room = side > 0 ? width - c.p.x : c.p.x;
        if (c.eelMode == EelMode::Descend && gap < 20.f * creatureScale(c) && room > 100.f &&
            std::abs(std::sin(c.angle)) < .4f && !startled) {
            c.eelMode = EelMode::Glide;
            c.desiredSpeed = clamp(side * c.v.x, 12.f, 24.f);
            c.locomotionClock = glideDuration;
        }
        if (c.eelMode == EelMode::Glide && c.locomotionClock <= 0) {
            // Anchor only after coasting to a stop, so the head never springs back.
            c.eelMode = EelMode::Rest;
            c.destination = {c.p.x, bed - bodyRadius(c) - 2.f};
            c.locomotionClock = 8.f + 13.f * random01(key + 1);
        }
        if (c.eelMode == EelMode::Rest && c.locomotionClock <= 0 && !startled && gap < 12.f && room > 100.f) {
            c.eelMode = EelMode::Crawl;
            c.locomotionClock = 4.2f + 2.6f * random01(key + 3);
        }
        bool grounded = nearBed(c.eelMode);
        if ((grounded || c.eelMode == EelMode::Descend) &&
            (startled || c.locomotionClock <= 0 || (grounded && gap > 35.f) ||
             (c.eelMode == EelMode::Crawl && room < 65.f))) {
            c.eelMode = EelMode::Rise;
            c.locomotionClock = 3.5f;
            c.rest = 22.f + random01(key + 2) * 36.f;
            c.exploreIn = 5.f + random01(key + 4) * 11.f;
        }
        if (c.eelMode == EelMode::Rise && c.locomotionClock <= 0)
            c.eelMode = EelMode::Cruise;
    }

    V2 heading;
    float speed;
    if (nearBed(c.eelMode)) {
        bool crawl = c.eelMode == EelMode::Crawl;
        float coast = c.eelMode == EelMode::Glide ? ease(c.locomotionClock / glideDuration) : 0.f;
        float glideSpeed = c.desiredSpeed * coast;
        c.swimDrive = mix(c.swimDrive, crawl ? .68f : glideSpeed / 65.f, 1.f - std::exp(-dt * 1.8f));
        c.angularVelocity *= std::exp(-dt * 4.f);
        float target = (side > 0 ? 0.f : pi) - side * (.08f + (crawl ? .19f : .04f) * std::sin(c.phase));
        target += side * coast * clamp(gap / 60.f, 0.f, .4f);
        c.angle += std::remainder(target - c.angle, 2 * pi) * (1.f - std::exp(-dt * 2.f));
        if (c.eelMode == EelMode::Glide)
            return {3.6f * (side * glideSpeed - c.v.x), 1.4f * (gap - 2.f) - 2.4f * c.v.y};
        if (crawl) {
            // Pulse forward as the bend passes the shoulders, skimming the bed.
            float vx = side * c.swimDrive * (27.f + 9.f * std::sin(c.phase - 1.4f));
            float lift = 2.f + 2.5f * c.swimDrive * (1.f + std::sin(c.phase));
            return {4.f * (vx - c.v.x), 9.f * (gap - lift) - 5.f * c.v.y};
        }
        return (c.destination - c.p) * 2.4f - c.v * 3.6f;
    }
    if (c.eelMode == EelMode::Approach) {
        heading = norm(c.destination - c.p);
        speed = 42.f;
    } else if (c.eelMode == EelMode::Descend) {
        if (c.p.x < 140.f || c.p.x > width - 140.f)
            side = c.p.x < width * .5f ? 1.f : -1.f;
        heading = {side, clamp(gap / 70.f, .18f, 1.4f)};
        speed = 14.f + 19.f * clamp(gap / 100.f);
    } else if (c.eelMode == EelMode::Rise) {
        heading = {side, -1.25f};
        speed = 46.f;
    } else {
        if (c.locomotionClock <= 0 || length(c.destination - c.p) < 65.f) {
            ++c.decisions;
            float margin = std::min(135.f, width * .2f);
            float x = mix(margin, width - margin, random01(key + 5));
            // Alternate open excursions with passes along the warm side of a vent.
            if (biome == 2 && c.decisions % 2)
                for (const auto &ch : chimneys)
                    if (!ch.background && ch.ventCount) {
                        auto &vent = ch.vents[hash(key + 6) % ch.ventCount];
                        x = clamp(vent.p.x + 210.f * (random01(key + 7) - .5f), margin, width - margin);
                        break;
                    }
            float top = surfaceCeiling(x) + 112.f;
            float bottom = surfaceFloor(x, c.depth) - 85.f;
            if (biome == 2)
                bottom = std::min(bottom, massifSurface(x) - 56.f);
            float level = (biome == 6 ? .65f : .32f) + (biome == 6 ? .34f : .65f) * random01(key + 8);
            c.destination = {x, mix(top, std::max(top, bottom), level)};
            c.locomotionClock = 10.f + random01(key + 9) * 14.f;
            c.desiredSpeed = 24.f + random01(key + 10) * 19.f;
        }
        heading = rotate(norm(c.destination - c.p), .26f * std::sin(c.age * .42f + c.id));
        speed = c.desiredSpeed * (.89f + .14f * std::sin(c.age * .68f + c.id));
    }

    // Steer the head through a curve, giving the trunk time to follow it.
    heading = norm(heading) + limit(habitat * .055f, 2.f) + escape * 2.f;
    float turn = std::remainder(std::atan2(heading.y, heading.x) - c.angle, 2 * pi);
    float maxTurn = .72f + .65f * c.fear;
    c.angularVelocity =
        mix(c.angularVelocity, clamp(turn * 1.65f, -maxTurn, maxTurn), 1 - std::exp(-dt * 4.f));
    c.angle = std::remainder(c.angle + dt * c.angularVelocity, 2 * pi);
    speed += 38.f * c.fear;
    float drive = clamp(speed / 65.f + .12f * std::abs(c.angularVelocity));
    c.swimDrive = mix(c.swimDrive, drive, 1.f - std::exp(-dt * 2.5f));
    V2 target = rotate({speed, 0}, c.angle + .065f * std::sin(c.phase));
    return (target - c.v) * 2.6f + target * .49f;
}

void Simulation::updateEelBody(Creature &c, float dt) {
    float s = creatureScale(c), segment = eelSegment * s;
    V2 back = rotate({-1, 0}, c.angle);
    float bed = surfaceFloor(c.p.x, c.depth);
    // Solve the chain in tank space. A bend into the screen uses part of each
    // link's length on Z, so the projected tail foreshortens as it follows.
    bool whale = biome == 6;
    V2 eye{width * .5f, whaleEyeY};
    float backZ = 0;
    if (whale) {
        segment *= 1.f - whaleZ(c.eelHomeDepth) / whaleEyeZ;
        c.eelZ[0] = whaleZ(c.depth);
        V2 velocity = c.v * (1.f - c.eelZ[0] / whaleEyeZ) - (c.p - eye) * (c.depthVel / whaleEyeZ);
        float speed = std::hypot(length(velocity), c.depthVel);
        if (speed > 5.f && std::abs(c.depthVel) > .1f) {
            backZ = -c.depthVel / speed;
            back = mix(back, -norm(velocity), clamp(std::abs(backZ) * 2.f));
            back = norm(back) * (length(velocity) / speed);
        }
    }
    for (size_t i = 1; i < c.trail.size(); ++i) {
        V2 anchor = c.trail[i - 1];
        float z = whale ? c.eelZ[i - 1] : 0;
        float dz = whale ? c.eelZ[i] - z : 0;
        V2 d = (c.trail[i] - anchor) * (1.f - z / whaleEyeZ) - (c.trail[i] - eye) * (dz / whaleEyeZ);
        if (nearBed(c.eelMode)) {
            float f = float(i) / (c.trail.size() - 1);
            float height = 9.f - 6.f * f + 1.5f * std::sin(f * 9.f + c.id);
            float rate = 2.4f - f;
            if (c.eelMode == EelMode::Crawl) {
                float arch = .5f + .5f * std::sin(c.phase - f * 12.f);
                height += c.swimDrive * (5.f + 13.f * std::sin(f * pi)) * arch;
                rate = 10.f;
            } else if (c.eelMode == EelMode::Glide) {
                // Let the shoulders settle first while the last swimming bend runs out to the tip.
                float elapsed = glideDuration - c.locomotionClock;
                rate *= ease((elapsed - f) / (glideDuration - f));
                float crest = 2.f + 3.f * f;
                height += 11.f * std::sin(pi * f) * ease(1.f - std::abs(elapsed - crest));
            }
            float y = bed - s * height;
            float settle = 1 - std::exp(-dt * rate);
            d.y = mix(d.y, (y - anchor.y) * (1.f - z / whaleEyeZ), settle);
            dz = mix(dz, c.eelZ[0] - z, settle);
        }
        float along = dot(d, back) + dz * backZ;
        V2 bend = d - back * along;
        float bendZ = dz - backZ * along;
        float amount = std::min(1.f, .22f * segment / std::max(.001f, std::hypot(length(bend), bendZ)));
        float reach = std::max(along, segment * .92f);
        back = back * reach + bend * amount;
        backZ = backZ * reach + bendZ * amount;
        float inv = 1.f / std::hypot(length(back), backZ);
        back *= inv;
        backZ *= inv;
        float endZ = z + backZ * segment;
        c.eelZ[i] = endZ;
        c.trail[i] =
            anchor + (back * segment + (anchor - eye) * ((endZ - z) / whaleEyeZ)) / (1.f - endZ / whaleEyeZ);
    }
}

void Scene::eel(const Creature &c, Color col) {
    float scale = creatureScale(c);
    float s = .81f * scale; // Cross-section and head details, independent of spine length.
    bool whale = sim->biome == 6;
    auto spine = sim->eelSpine(c);
    auto setDepth = [&](size_t start, float z) {
        if (whale)
            for (size_t k = start; k < mesh.vertices.size(); ++k)
                mesh.vertices[k].v = boneDepthBias + z;
    };
    if (whale) {
        // Keep the shadow under the trailing body as the head lifts away.
        for (size_t i = 0; i < spine.size(); ++i) {
            float bed = whaleFloorAtZ(c.eelZ[i]);
            float shadow = clamp(1.f - (bed - spine[i].y) / (32.f * scale));
            if (shadow > 0) {
                size_t start = mesh.vertices.size();
                disc({spine[i].x, bed}, 14 * scale, 5 * s, Color{0, 0, 0, .36f * shadow}, {0, 0, 0, 0}, 0,
                     12);
                setDepth(start, c.eelZ[i]);
            }
        }
    }
    Color pearl = mix(col, whale ? Color{.35f, .52f, .63f} : Color{.41f, .61f, .72f}, .55f);
    Color blue = mix(col, Color{.14f, .36f, .50f}, .70f);
    Color silver = mix(pearl, whale ? Color{.74f, .84f, .92f} : Color{.88f, .94f, 1}, whale ? .46f : .54f);
    V2 forward = norm(spine[0] - spine[1]);
    float roll = clamp(forward.x * 2.3f, -1.f, 1.f);
    V2 down{-forward.y, forward.x};
    auto head = [&](float x, float y) { return c.p + (forward * x + down * (y * roll)) * s; };
    float angle = std::atan2(forward.y, forward.x);

    // Contiguous strips share a centreline from the blunt muzzle to the
    // translucent tip. Roll the countershading around the body in steep turns.
    float prevZ = c.eelZ[0], z = prevZ;
    auto strip = [&](V2 a, V2 b, V2 d, V2 e, Color first, Color second) {
        size_t start = mesh.vertices.size();
        mesh.triangle(cam->screen(a), cam->screen(b), cam->screen(d), first, second, first);
        mesh.triangle(cam->screen(b), cam->screen(e), cam->screen(d), second, second, first);
        if (whale) {
            auto *v = mesh.vertices.data() + start;
            v[0].v = v[1].v = v[3].v = boneDepthBias + prevZ;
            v[2].v = v[4].v = v[5].v = boneDepthBias + z;
        }
    };
    V2 last{}, lastTop{}, lastBottom{}, lastRidge{}, lastSkirt{};
    for (int i = -3; i < int(spine.size()); ++i) {
        z = c.eelZ[std::max(0, i)];
        float f = float(std::max(0, i)) / (spine.size() - 1);
        V2 p = i < 0 ? head(i == -3 ? 14.f : -i * 5.5f, 0) : spine[i];
        V2 tangent = i <= 0 ? forward : norm(spine[i - 1] - spine[std::min(size_t(i + 1), spine.size() - 1)]);
        V2 normal{-tangent.y, tangent.x};
        float width = i == -3   ? 2.2f
                      : i == -2 ? 6.f
                      : i == -1 ? 8.1f
                                : .55f + (9.1f + 1.9f * std::sin(f * 2 * pi)) * (1 - f);
        V2 top = p - normal * (width * s), bottom = p + normal * (width * s);
        float ripple = .82f + .18f * std::sin(c.phase * 2.f - f * 19.f);
        float fin = s * ripple * clamp((f - .05f) * 6.f) * std::sin(f * pi);
        V2 ridge = top - normal * (fin * (4.f + 2.4f * roll));
        V2 skirt = bottom + normal * (fin * (4.f - 2.4f * roll));
        if (i > -3) {
            if (i > 1) {
                strip(lastTop, lastRidge, top, ridge, blue.alpha(.24f), pearl.alpha(0));
                strip(lastBottom, lastSkirt, bottom, skirt, blue.alpha(.21f), pearl.alpha(0));
            }
            // Feather the flanks into the fin instead of tracing a bright rim.
            Color mid = (pearl * (.52f + .08f * std::sin(c.phase - 7.f * f))).alpha(whale ? .78f : .9f);
            Color upper = (blue * (.45f - .23f * roll)).alpha(whale ? .72f : .79f);
            Color lower = (pearl * (.57f + .16f * roll)).alpha(whale ? .60f : .72f);
            V2 a = mix(last, lastTop, .66f), b = mix(p, top, .66f);
            V2 d = mix(last, lastBottom, .66f), e = mix(p, bottom, .66f);
            strip(lastTop, a, top, b, upper.alpha(.16f), upper);
            strip(a, last, b, p, upper, mid);
            strip(last, d, p, e, mid, lower);
            strip(d, lastBottom, e, bottom, lower, lower.alpha(.16f));
            if (i >= 2) {
                size_t start = mesh.vertices.size();
                float shine = .44f + .24f * std::sin(2.f * c.phase - f * 11.f);
                Color dotCol = whale ? (silver * .85f).alpha(shine * .55f) : (silver * 1.55f).alpha(shine);
                disc(p, 1.1f * s, .85f * s, dotCol, blue.alpha(0), angle, 8);
                if (i % 3 == 0) {
                    if (whale)
                        disc(p, 4.f * s, 4.f * s, blue.alpha(shine * .08f), blue.alpha(0), angle, 8);
                    else
                        glow(p, 6.f * s, blue.alpha(shine * .12f));
                }
                setDepth(start, z);
            }
        }
        prevZ = z;
        last = p;
        lastTop = top;
        lastBottom = bottom;
        lastRidge = ridge;
        lastSkirt = skirt;
    }

    // A round eye, a slightly underslung jaw, and a small fanning pectoral.
    size_t headStart = mesh.vertices.size();
    float breath = std::sin(c.age * 3.1f + c.id);
    V2 eye = head(6.4f, -3.1f);
    disc(eye, 2.65f * s, 2.35f * s, silver.alpha(whale ? .80f : 1.f), blue.alpha(.55f), angle, 16);
    disc(eye, 1.72f * s, 1.65f * s, Color{.006f, .012f, .024f}, Color{.03f, .06f, .12f}, angle, 12);
    Color eyeGlint = whale ? Color{.74f, .84f, .92f} : Color{1, 1, 1};
    disc(eye + V2{-.5f, -.7f} * s, .6f * s, .6f * s, eyeGlint, silver.alpha(.3f), 0, 8);
    auto mark = [&](V2 a, V2 b, float w, Color ink) {
        if (!whale)
            return line(a, b, w, ink);
        // Use solid triangles so the gills share the depth of the cheek.
        V2 d = norm(b - a) * (.5f * w);
        V2 n{-d.y, d.x};
        strip(a - n, a + n, b - n, b + n, ink, ink);
    };
    mark(head(14, 1), head(5, 2.2f + .25f * breath), .95f * s, (blue * .11f).alpha(.95f));
    mark(head(-2, -4), head(-4 - .6f * breath, 1), 1.2f * s, (blue * .15f).alpha(.9f));
    mark(head(-4 - .6f * breath, 1), head(-2, 5), .9f * s, silver.alpha(.48f));
    V2 root = head(-5.f, 2.f), tip = head(-19.f, 5.f);
    for (int j = 1; j <= 7; ++j) {
        float f = j / 7.f;
        V2 q = head(-19.f + 11.f * f * f, 5.f + (8.f + breath * 2.f) * std::sin(f * 2.f));
        mesh.triangle(cam->screen(root), cam->screen(tip), cam->screen(q), blue.alpha(.69f),
                      pearl.alpha(.17f), pearl.alpha(.17f));
        tip = q;
    }
    setDepth(headStart, c.eelZ[0]);
}
} // namespace tank
