#include "simulation.hpp"
#include "whale_mesh.hpp"
#include "palette.hpp"
#include "parallel.hpp"
#include <limits>
#include <stdexcept>
namespace tank {
static constexpr float ribbonSegment = 3.5f;
static constexpr float bellReach = 48.f; // Encloses the fully flared, leaning skirt.

static float smooth(float u) {
    u = clamp(u);
    return u * u * (3 - 2 * u);
}
// Sample the same turn curve at the nose, shoulders and trailing fin tips.
float swimmerYaw(const Creature &c, float lag) {
    float u = clamp((c.turnElapsed - lag) / std::max(.05f, c.turnDuration));
    float ease = u * u * u * (10 + u * (-15 + 6 * u));
    return mix(c.turnStartYaw, c.facingLeft ? pi : 0.f, ease);
}

static void updateYaw(Creature &c, float dt) {
    c.turnElapsed = std::min(1.f, c.turnElapsed + dt);
    float duration = std::max(.05f, c.turnDuration);
    float u = clamp(c.turnElapsed / duration);
    float span = (c.facingLeft ? pi : 0) - c.turnStartYaw;
    c.bodyYaw = swimmerYaw(c);
    c.yawVelocity = span * 30 * u * u * (1 - u) * (1 - u) / duration;
}

static void updateShoalPose(Creature &c, float dt) {
    float speed = length(c.v);
    if (speed > 3.f) {
        float desired = std::atan2(c.v.y, c.v.x);
        c.angle += clamp(std::remainder(desired - c.angle, 2 * pi), -dt * 22.f, dt * 22.f);
        // Ignore near-vertical drift and let each turn finish before accepting another.
        bool left = c.v.x < 0;
        if (left != c.facingLeft && c.turnElapsed >= std::max(.38f, c.turnDuration) &&
            std::abs(c.v.x) > std::max(8.f, speed * .28f)) {
            c.facingLeft = left;
            c.turnStartYaw = c.bodyYaw;
            c.turnElapsed = 0;
            c.turnDuration = mix(.38f, .22f, c.swimDrive) + .045f * random01(c.id * 257);
        }
    }
    updateYaw(c, dt);
    // Tilt up/down through the front view without reflecting the pitch in a single frame.
    float pitch = std::atan2(c.v.y, std::abs(c.v.x) + 12.f) * std::cos(c.bodyYaw);
    c.bodyPitch = mix(c.bodyPitch, pitch, 1.f - std::exp(-dt * 10.f));
}

BellStroke medusaStroke(float phase) {
    float u = std::fmod(phase / (2 * pi), 1.f);
    if (u < 0)
        u += 1;
    // Rapid contraction drives the jet; the bell then holds compressed through
    // the thrust follow-through before blooming open slowly on recovery.
    float jet = u < .24f ? 4 * (u / .24f) * (1 - u / .24f) : 0;
    if (u < .2f)
        return {smooth(u / .2f), jet};
    if (u < .38f)
        return {mix(1.f, .94f, smooth((u - .2f) / .18f)), jet};
    return {.94f * (1 - smooth((u - .38f) / .62f)), 0};
}
float physicalScale(const Creature &c) {
    return c.size * mix(.55f, 1.f, smooth(c.age / 60));
}
float creatureScale(const Creature &c) {
    float s = physicalScale(c) * c.projection;
    // Smooth linear perspective scaling when an Octopus moves across Far / Mid / Foreground planes
    // in The Kraken's Lair (strictly 1.0x in all other biomes where depth >= 0.64).
    if (c.species == Species::Octopus && c.depth < .64f) {
        float df = clamp((c.depth - .12f) / .52f);
        s *= mix(.48f, 1.f, df);
    }
    return s;
}
float bodyRadius(const Creature &c) {
    constexpr std::array<float, speciesCount> radii = {8, 36, 18, 6, 15, 22, 15, 22, 19, 9, 5, 24};
    return radii[int(c.species)] * creatureScale(c);
}
float bodyMass(const Creature &c) {
    constexpr std::array<float, speciesCount> density = {1, 2.8f, 1.15f, .8f, 1.2f, 1.55f, 2.3f, 1.5f, 1.35f, 2.5f, 1.f, 1.65f};
    float radius = bodyRadius(c) / c.projection;
    return std::max(1.f, radius * radius * density[int(c.species)]);
}
MedusaBell::MedusaBell(const Creature &c) {
    // The skirt follows the dome a little late. Let slow waves travel around
    // the loose margin, drawing taut again as the bell contracts.
    rimStroke = medusaStroke(c.phase - .42f).contraction * (.25f + .75f * c.swimDrive);
    pitchSin = c.zFacing;
    pitchCos = std::sqrt(1.f - pitchSin * pitchSin);
    float loose = 1.f - .8f * c.stroke;
    float fullness = loose * c.bellDrift.y;
    width = 38.f * (1.f - .44f * c.stroke) * (1.f + .08f * fullness);
    height = 26.f * (1.f + .28f * c.stroke) * (1.f - .14f * fullness);
    lean = 4.f * loose * c.bellDrift.x;
    float wave = c.age * (1.05f + .4f * random01(c.id * 173u)) + c.id * 2.3f;
    ripple = rotate({loose * 2.5f, 0}, wave);
}

V2 MedusaBell::surface(float f, float theta) const {
    // Plump dome that reaches its widest shoulder just above the margin, then
    // rounds and curls gently inward on the underside lip.
    float inv = 1.f - f;
    float lip = clamp(1.f - f / .2f);
    lip = lip * lip * (3.f - 2.f * lip);
    float ang = mix(-.14f - .16f * rimStroke, pi * .5f, f);
    float shoulder = .018f * (1.f - rimStroke) * std::sin(clamp(f / .42f) * pi);
    float inwardCurl = (.062f + .14f * rimStroke) * lip;
    float r = width * (std::pow(std::max(0.f, std::cos(ang)), .86f) + shoulder - inwardCurl);
    float sAng = std::sin(ang);
    float yDome = sAng >= 0.f ? -height * std::pow(sAng, .92f) : height * .26f * (-sAng);
    float cs = std::cos(theta), sn = std::sin(theta);
    float rimDrop = rimStroke * 5.8f * cs * cs;
    float depthY = sn * (3.8f * (1 - .3f * rimStroke)) * inv;
    float wave = ripple.x * cs + ripple.y * sn;
    return {cs * r + lean * inv * inv,
            (yDome + (rimDrop + wave) * inv * inv) * pitchCos + depthY + sn * r * pitchSin};
}

// The top of an inclined dome is the silhouette of the projected volume,
// above the meridian through the apex. Approximate it with the bounding
// ellipse of the tilted bell, retaining the modelled shoulder and lip.
V2 MedusaBell::contour(float f, float theta) const {
    V2 q = surface(f, theta);
    if (pitchSin == 0.f)
        return q;
    float projectedHeight = height * pitchCos;
    float span = width * pitchSin + 3.f;
    // Leave room for the rounded shoulder, which extends slightly beyond
    // the reference ellipsoid as the radial canals roll over the top.
    float lift = std::hypot(projectedHeight, span) - projectedHeight + 2.f * std::abs(pitchSin);
    q.y -= smooth(std::abs(pitchSin) * 10.f) * lift * std::sin(f * pi * .5f);
    return q;
}

V2 MedusaBell::lowerRim(float theta) const {
    V2 edge = surface(0, theta);
    if (pitchSin < 0.f)
        edge.y = std::max(edge.y, surface(0, -theta).y);
    return edge;
}

V2 BellDent::apply(V2 point) const {
    if (depth <= 0)
        return point;
    float gap = edge - dot(normal, point);
    // Flatten near the contact plane and blend back into the untouched dome.
    float weight = clamp(1.f - gap / (3.f + depth * 2.f));
    return point - normal * (depth * weight * weight);
}

// Sample the same pulsing outline as the renderer, including the underside.
// Keep the uncompressed contour for measuring how much tissue is displaced.
static auto bellOutline(const Creature &c) {
    MedusaBell bell(c);
    constexpr int steps = 8;
    std::array<V2, 3 * steps> points;
    float scale = creatureScale(c);
    for (int i = 0; i < steps; ++i) {
        float f = float(i) / steps;
        points[i] = rotate(bell.contour(f, 0) * scale, c.angle);
        points[steps + i] = rotate(bell.contour(1.f - f, pi) * scale, c.angle);
        points[2 * steps + i] = rotate(bell.lowerRim((1.f - f) * pi) * scale, c.angle);
    }
    return points;
}

static void resolveBells(Creature &a, Creature &b, float dt, float section) {
    V2 delta = b.p - a.p;
    float sa = creatureScale(a), sb = creatureScale(b);
    float reach = bellReach * (sa + sb);
    if (dot(delta, delta) > reach * reach)
        return;
    auto pa = bellOutline(a), pb = bellOutline(b);
    // Find the shallowest overlap along either outline's edge normals.
    float overlap = 1e6f, edgeA = 0, edgeB = 0;
    V2 normal;
    auto checkAxes = [&](const auto &outline) {
        V2 prev = outline.back();
        for (V2 point : outline) {
            V2 edge = point - prev;
            prev = point;
            if (dot(edge, edge) < 1e-6f)
                continue;
            V2 n = norm(V2{-edge.y, edge.x});
            float loA = 1e6f, hiA = -1e6f, loB = 1e6f, hiB = -1e6f;
            for (size_t k = 0; k < pa.size(); ++k) {
                float x = dot(n, pa[k]), y = dot(n, pb[k]);
                loA = std::min(loA, x);
                hiA = std::max(hiA, x);
                loB = std::min(loB, y);
                hiB = std::max(hiB, y);
            }
            // Cross-sections shrink smoothly as the two centres separate in Z.
            loA *= section;
            hiA *= section;
            loB *= section;
            hiB *= section;
            float offset = dot(delta, n);
            float forward = hiA - loB - offset, reverse = hiB - loA + offset;
            if (std::min(forward, reverse) <= 0)
                return false;
            if (std::min(forward, reverse) < overlap) {
                overlap = std::min(forward, reverse);
                normal = forward < reverse ? n : -n;
                edgeA = forward < reverse ? hiA : -loA;
                edgeB = forward < reverse ? -loB : hiB;
            }
        }
        return true;
    };
    if (!checkAxes(pa) || !checkAxes(pb))
        return;

    // Share the indentation by size. Only correct positions once the soft
    // tissue runs out of travel, e.g. when two animals spawn together.
    float depth = std::min(5.f, overlap / (sa + sb));
    if (depth > a.bellDent.depth)
        a.bellDent = {rotate(normal, -a.angle), edgeA / sa, depth};
    if (depth > b.bellDent.depth)
        b.bellDent = {rotate(-normal, -b.angle), edgeB / sb, depth};
    float ma = bodyMass(a), mb = bodyMass(b);
    float share = mb / (ma + mb);
    float excess = std::max(0.f, overlap - 5.f * (sa + sb));
    a.p += normal * (-excess * share);
    b.p += normal * (excess * (1.f - share));
    // One damped spring impulse per tick. Preserve tangential motion so
    // grazing contacts slide past, and never pull separating bells together.
    float closing = dot(a.v - b.v, normal);
    float push = dt * (25.f * (overlap - excess) + 7.f * closing) / (1.f + 7.f * dt + 25.f * dt * dt);
    push = std::max(push, excess > 0 ? std::max(0.f, closing) : 0.f);
    a.v += normal * (-push * share);
    b.v += normal * (push * (1.f - share));
}

static bool spatialContact(int biome, Species a, Species b) {
    // Imported Vault species such as octopuses still navigate on a single
    // plane. Keep their existing clearance around bells at every distance.
    if (biome == 1)
        return supportsDepthPreference(biome, a) && supportsDepthPreference(biome, b);
    if (biome == 2) {
        auto spireSpatial = [](Species s) {
            return deepFish(s) || s == Species::Squid || s == Species::Eel;
        };
        return spireSpatial(a) && spireSpatial(b);
    }
    if (biome == 6) {
        auto whaleNative = [](Species s) {
            return deepFish(s) || s == Species::Shrimp || s == Species::Squid || s == Species::Eel;
        };
        return whaleNative(a) && whaleNative(b);
    }
    return biome == 0 && (supportsDepthPreference(biome, a) || supportsDepthPreference(biome, b));
}
static float depthSeparation(const Creature &a, const Creature &b, int biome) {
    if (biome == 1)
        return std::abs(vaultZ(a.depth) - vaultZ(b.depth));
    if (biome == 2)
        return std::abs(spireZ(a.depth) - spireZ(b.depth));
    if (biome == 6)
        return std::abs(whaleZ(a.depth) - whaleZ(b.depth));
    return std::abs(deepZ(a.depth) - deepZ(b.depth));
}
static float contactReach(const Creature &a, const Creature &b) {
    return bodyRadius(a) / a.projection + bodyRadius(b) / b.projection;
}

void resolveBodyContact(Creature &a, Creature &b, float dt, int biome) {
    float section = 1.f;
    if (spatialContact(biome, a.species, b.species)) {
        float dz = depthSeparation(a, b, biome), reach = contactReach(a, b);
        if (dz >= reach)
            return;
        section = std::sqrt(1.f - (dz / reach) * (dz / reach));
    }
    if (a.species == Species::Medusa && b.species == Species::Medusa)
        return resolveBells(a, b, dt, section);
    // Deep-plane octopuses in The Kraken's Lair sit behind foreground rock / background arches
    // and never collide across visual Z-planes.
    if (biome == 3 && (a.species == Species::Octopus || b.species == Species::Octopus) &&
        (a.depth < .46f || b.depth < .46f) &&
        ((a.depth < .46f) != (b.depth < .46f) || (a.depth < .24f) != (b.depth < .24f) ||
         std::abs(a.depth - b.depth) > .16f))
        return;
    V2 delta = bodyCentre(a) - bodyCentre(b);
    float d = length(delta), minimum = (bodyRadius(a) + bodyRadius(b)) * section;
    if (d >= minimum)
        return;
    V2 normal = d > .001f ? delta / d : rotate({1, 0}, random01(a.id * 73 + b.id) * 2 * pi);
    float ia = 1 / bodyMass(a), ib = 1 / bodyMass(b), sum = ia + ib;
    // Frictionless, inelastic contact: preserve tangential velocity and total
    // momentum. A small fish transfers only a small impulse to a medusa.
    float closing = dot(a.v - b.v, normal);
    if (closing < 0) {
        float restitution = (a.species == Species::Medusa || b.species == Species::Medusa) ? .06f : .12f;
        float impulse = -(1 + restitution) * closing / sum;
        a.v += normal * (impulse * ia);
        b.v += normal * (-impulse * ib);
    }
    // Repair penetration independently of the physical velocity impulse.
    float repair = minimum - d + .02f;
    a.p += normal * (repair * ia / sum);
    b.p += normal * (-repair * ib / sum);
}
float medusaRimAngle(const Creature &c, float u) {
    return c.bodyYaw + u * (2 * pi * (10.f / 11.f));
}
V2 medusaRimPoint(const Creature &c, float u) {
    V2 root = MedusaBell(c).surface(0, medusaRimAngle(c, u));
    root.x *= .84f;
    root.y -= 1.6f;
    return c.p + rotate(c.bellDent.apply(root) * creatureScale(c), c.angle);
}
float medusaOralAngle(const Creature &c, int index) {
    return c.bodyYaw + index * (pi * .5f) + .75f;
}
V2 medusaOralRoot(const Creature &c, int index) {
    MedusaBell bell(c);
    float theta = medusaOralAngle(c, index);
    V2 root{std::cos(theta) * bell.width * .3f,
            -bell.height * .16f + std::sin(theta) * (3.f + bell.width * .3f * bell.pitchSin)};
    return c.p + rotate(c.bellDent.apply(root) * creatureScale(c), c.angle);
}
V2 bodyCentre(const Creature &c) {
    return c.species == Species::Medusa ? c.p + rotate({0, -13 * creatureScale(c)}, c.angle) : c.p;
}
static float terrainNoise(float x, uint32_t seed) {
    int cell = int(std::floor(x));
    float u = x - cell;
    u = u * u * (3 - 2 * u);
    return mix(random01(uint32_t(cell) * 977u + seed), random01(uint32_t(cell + 1) * 977u + seed), u) * 2 - 1;
}
static float sminF(float a, float b, float k) {
    float h = clamp(.5f + .5f * (b - a) / k, 0.f, 1.f);
    return mix(b, a, h) - k * h * (1.f - h);
}
static float smaxF(float a, float b, float k) { return -sminF(-a, -b, k); }
static float sdCap2(V2 p, V2 a, V2 b, float r) {
    V2 pa = p - a, ba = b - a;
    float h = clamp(dot(pa, ba) / std::max(1e-4f, dot(ba, ba)), 0.f, 1.f);
    return length(pa - ba * h) - r;
}
static float grottoCrag2D(V2 p) {
    // Shared aperiodic broad macro-crag displacement (identical in C++ and world.frag!).
    // Warped low/mid oblique folds break every straight line into organic jagged rock ledges
    // with zero repeating waffle/coral texture patterns.
    float wx = std::sin(p.y * .0071f + 1.3f) * 34.f + std::cos(p.x * .0053f - .8f) * 26.f;
    float wy = std::cos(p.x * .0067f + 2.1f) * 34.f + std::sin(p.y * .0059f + .5f) * 26.f;
    V2 q1{(p.x + wx) * .0105f + 1.4f, (p.y + wy) * .0105f + 2.7f};
    float c1 = std::abs(std::sin(q1.x * .91f + q1.y * .41f) + std::cos(q1.x * .37f - q1.y * .93f) * .82f);
    V2 q2{(p.x - wy * .5f) * .0195f - 3.1f, (p.y + wx * .5f) * .0195f + 1.9f};
    float c2 = std::abs(std::sin(q2.x * .63f - q2.y * .78f) + std::cos(q2.x * .79f + q2.y * .61f) * .76f);
    return (c1 - .90f) * 22.f + (c2 - .88f) * 9.f;
}
float Simulation::grottoSDF(V2 p) const {
    float W = std::max(1.f, width);
    float u = p.x / W;
    // Craggy undulating seabed (deep open sunlit center, irregular stepped flanks).
    float floorLine = 995.f + 28.f * std::cos((u - .46f) * 6.283185f) - 22.f * std::sin(u * 9.5f + .6f) +
                      12.f * std::cos(u * 19.f);
    float d = floorLine - p.y;
    // Irregular stepping boulders in the sunlit open center floor.
    d = sminF(d, length(p - V2{.40f * W, 1022.f}) - 52.f, 30.f);
    d = sminF(d, length(p - V2{.58f * W, 1006.f}) - 46.f, 26.f);
    d = sminF(d, length(p - V2{.64f * W, 1028.f}) - 42.f, 24.f);

    // Jagged multi-segment sea-cave ceiling overhangs framing the wide sunlit oculus.
    d = sminF(d, sdCap2(p, {-65.f, 280.f}, {.10f * W, 110.f}, 116.f), 58.f);
    d = sminF(d, sdCap2(p, {.06f * W, 95.f}, {.26f * W, -55.f}, 112.f), 56.f);
    d = sminF(d, length(p - V2{.18f * W, 62.f}) - 76.f, 38.f);
    d = sminF(d, sdCap2(p, {1.065f * W, 245.f}, {.91f * W, 85.f}, 114.f), 58.f);
    d = sminF(d, sdCap2(p, {.94f * W, 70.f}, {.74f * W, -65.f}, 110.f), 56.f);
    d = sminF(d, length(p - V2{.83f * W, 55.f}) - 74.f, 38.f);

    // Left Craggy Bluff & Deep Shadowed Octopus Den (stout natural overhang hood, zero thin pinch!).
    float leftBluff = sdCap2(p, {-55.f, 520.f}, {.015f * W, 1025.f}, 115.f);
    leftBluff = sminF(leftBluff, sdCap2(p, {std::min(.02f * W, 40.f), 645.f}, {.155f * W, 705.f}, 76.f), 40.f);
    leftBluff = sminF(leftBluff, sdCap2(p, {.01f * W, 985.f}, {.185f * W, 998.f}, 60.f), 34.f);
    float leftBoulder = sminF(sdCap2(p, {.260f * W, 1025.f}, {.240f * W, 905.f}, 54.f),
                              length(p - V2{.222f * W, 955.f}) - 44.f, 22.f);
    d = sminF(d, leftBluff, 38.f);
    d = sminF(d, leftBoulder, 26.f);

    // Right Tall Craggy Cliff, Overhanging Brow, Shadowy Alcove & Jagged Sea-Stack!
    float rightCliff = sdCap2(p, {1.045f * W, 415.f}, {.98f * W, 1025.f}, 122.f);
    rightCliff = sminF(rightCliff, sdCap2(p, {std::max(.96f * W, W - 74.f), 530.f}, {.855f * W, 610.f}, 76.f), 40.f);
    rightCliff = sminF(rightCliff, sdCap2(p, {.84f * W, 980.f}, {.99f * W, 995.f}, 64.f), 34.f);
    float rightStack = sminF(sdCap2(p, {.745f * W, 1025.f}, {.768f * W, 825.f}, 58.f),
                             length(p - V2{.735f * W, 910.f}) - 48.f, 24.f);
    d = sminF(d, rightCliff, 38.f);
    d = sminF(d, rightStack, 26.f);

    // Carve TWO generous asymmetric grounded hiding crevices (wide enough for Octopus + arms!).
    float leftDen = sdCap2(p, {.075f * W, 858.f}, {.205f * W, 862.f}, 70.f);
    float rightAlcove = sdCap2(p, {.815f * W, 795.f}, {.925f * W, 765.f}, 76.f);
    float carve = std::min(leftDen, rightAlcove);
    d = smaxF(d, -carve, 18.f);

    // Apply shared multi-octave craggy displacement (identical in C++ & GLSL for pixel-exact leg contact!).
    d -= grottoCrag2D(p);
    return d * .74f;
}
V2 Simulation::grottoNormal(V2 p) const {
    constexpr float e = 2.5f;
    return norm(V2{grottoSDF({p.x + e, p.y}) - grottoSDF({p.x - e, p.y}),
                   grottoSDF({p.x, p.y + e}) - grottoSDF({p.x, p.y - e})});
}
V2 Simulation::steerClearDirection(V2 p, V2 desiredDir, float rad, float depth, float probeDist) const {
    V2 want = length(desiredDir) > .001f ? norm(desiredDir) : V2{1.f, 0.f};
    float maxDist = std::max(40.f, probeDist);
    auto rayReach = [&](V2 d) {
        constexpr int steps = 8;
        float stepD = maxDist / float(steps);
        for (int i = 1; i <= steps; i++) {
            float dist = stepD * float(i);
            if (clearanceUpTo(p + d * dist, nullptr, depth, rad + 3.f) < rad + 3.f)
                return stepD * float(i - 1);
        }
        return maxDist;
    };
    float forward = rayReach(want);
    if (forward >= maxDist * .86f)
        return want;
    // Fan around 360 deg to find the clearest open-water escape or detour around rock overhangs/crevices.
    constexpr std::array<float, 13> offsets = {0.f,    .44f,   -.44f,  .88f,   -.88f,  1.35f, -1.35f,
                                               1.85f,  -1.85f, 2.35f,  -2.35f, 2.80f,  -2.80f};
    V2 bestDir = want;
    float bestScore = -1e9f;
    for (float off : offsets) {
        V2 cand = rotate(want, off);
        float reach = off == 0.f ? forward : rayReach(cand);
        float openRatio = reach / maxDist;
        float align = (dot(cand, want) + 1.f) * .5f;
        float clearBonus = reach >= maxDist * .85f ? .28f : 0.f;
        float score = openRatio * (.55f + .45f * align) + clearBonus;
        if (score > bestScore) {
            bestScore = score;
            bestDir = cand;
        }
    }
    return bestDir;
}
std::array<V2, 5> Simulation::grottoNooks() const {
    float W = std::max(1.f, width);
    return {{
        {.118f * W, 862.f}, // 0: Left deep shadowed den behind foreground boulder
        {.878f * W, 785.f}, // 1: Right shadowy cliff alcove
        {.180f * W, 250.f}, // 2: Upper-left craggy cave ceiling overhang
        {.825f * W, 240.f}, // 3: Upper-right craggy cave ceiling overhang
        {.790f * W, 725.f}, // 4: Right sea-stack squeeze canyon
    }};
}
float Simulation::floor(float x) const {
    if (biome == 6)
        return whaleBed;
    if (biome == 7)
        return mangroveBed(x, .82f);
    x *= worldW / width;
    if (biome == 5) {
        float side = std::abs(x / worldW * 2.f - 1.f);
        return 1068.f - 123.f * side * side + 44.f * terrainNoise(x / 182.f, seed + 723) +
               19.f * terrainNoise(x / 63.f, seed + 879) + 5.f * terrainNoise(x / 17.f, seed + 229);
    }
    if (biome == 4)
        return reefFloor(x * (width / worldW));
    if (biome == 1 || biome == 2 || biome == 3)
        return worldH - 4.f;
    // Unequal erosion scales and low, asymmetric scarps form a continuous
    // shelf, rather than a set of rounded boulders under the plant clusters.
    float regional = 38 * terrainNoise(x / 620 + 2.7f, seed ^ 0x9e3779b9u);
    float shelves = 23 * terrainNoise(x / 210 + 7.1f, seed ^ 0x85ebca6bu);
    float broken = 13 * terrainNoise(x / 75 + .8f, seed ^ 0xc2b2ae35u);
    float grit = 2.5f * terrainNoise(x / 23 + 4.3f, seed ^ 0x27d4eb2du);
    float phase = x / 330 + random01(seed) * 11 + .12f * terrainNoise(x / 190, seed + 71);
    float u = phase - std::floor(phase), t = clamp((u - .39f) / .12f);
    float scarp = 13 * (t * t * (3 - 2 * t) - u);
    return std::min(1093.f, 1052 + regional + shelves + broken + scarp) + grit;
}
float Simulation::backgroundFloor(float x) const {
    x *= worldW / width;
    if (biome == 1 || biome == 2 || biome == 3 || biome == 4)
        return worldH - 4.f;
    // A softer, higher distant ridge gives the background planting row its own
    // deeper seabed shelf behind the main rocky foreground floor.
    float regional = 42 * terrainNoise(x / 540 + 6.1f, seed ^ 0x517cc1b7u);
    float shelves = 22 * terrainNoise(x / 195 + 1.9f, seed ^ 0x2545f491u);
    float broken = 9 * terrainNoise(x / 85 + 3.4f, seed ^ 0x94d049bbu);
    return std::min(1060.f, 998 + regional + shelves + broken);
}
// Independent swells of light rather than a flash on every swim stroke.
// A faint resting glow leaves time for movement to carry light along a rib.
static float whaleGlowTarget(const Creature &c, float time, uint32_t seed) {
    uint32_t key = hash(c.id * 919u + seed * 37u);
    float period = 29.f + 22.f * random01(key + 1);
    float phase = std::fmod(time / period + random01(key + 2), 1.f);
    float gate = std::sin(pi * clamp(phase / .24f));
    float swell = gate * gate * (.39f + .28f * random01(key + 3));
    bool squid = c.species == Species::Squid;
    bool eel = c.species == Species::Eel || c.species == Species::Snook;
    float resting = squid ? .31f : eel ? .15f : c.species == Species::Shrimp ? .12f : .085f;
    float response = clamp(c.fear + c.feedingExcitement + c.flashEnergy + .24f * c.activity);
    return resting + swell * (squid ? .56f : eel ? .48f : 1.f) + .14f * response;
}

static DeepVisitor nextVisitor(uint32_t key) {
    return {key, -270.f - 60.f * random01(key), 61.f + 19.f * random01(key + 1)};
}

static DeepVisitor nextSeal(uint32_t key) {
    return {key, -mix(70.f, 130.f, random01(key)), 20.f};
}

static DeepVisitor nextTurtle(uint32_t key) {
    return {key, -60.f * (5.f + 10.f * random01(key)), 56.f};
}

bool Simulation::triggerEasterEgg() {
    auto start = [](DeepVisitor &pass) {
        if (pass.passing())
            return false;
        pass.age = 0;
        return true;
    };
    switch (biome) {
    case 1:
        return start(seal);
    case 5:
        return start(turtle);
    case 6:
        return start(visitor);
    case silverTide:
        return start(shark);
    default:
        return false;
    }
}

// Keep the initial quartet and place most of the extra bells well behind it.
static constexpr float bellHome[] = {.86f, .115f, .44f, .57f, .25f, .38f, .08f, .69f, .21f, .36f};
static unsigned bellRole(const Creature &c) {
    return (c.id - 1u) % std::size(bellHome);
}

static bool hasDepthBand(DepthPreference preference) {
    return preference == DepthPreference::Near || preference == DepthPreference::Mid ||
           preference == DepthPreference::Far;
}

static float bandCentre(DepthPreference preference) {
    return preference == DepthPreference::Near ? .84f : preference == DepthPreference::Far ? .16f : .5f;
}

// Keep the authored home in depthTarget for fish and shrimp. Returning to
// Natural can then restore the same distribution without respawning anyone.
static float preferredDepth(const Creature &c, DepthPreference preference, float time) {
    if (preference == DepthPreference::Natural)
        return c.depthTarget;
    float offset = random01(c.id * 359u) - .5f;
    if (preference == DepthPreference::Roaming) {
        // Schools cross together, while hunters and shrimp travel independently.
        uint32_t key = c.species == Species::Shoal ? c.groupId : c.id;
        float phase = 2.f * pi * random01(key * 431u);
        return .5f + .37f * std::sin(time * .072f + phase) + .05f * offset;
    }
    return bandCentre(preference) + (c.species == Species::Shoal ? .05f : .15f) * offset;
}

static float swimmerProjection(int biome, float depth) {
    // In the vault the seal and shoals share the same camera. Keep a little
    // extra size contrast for small swimmers at a distance.
    if (biome == 1)
        return schoolScale(vaultZ(depth)) * (.66f + .38f * depth);
    if (biome == 2)
        return spireSwimmerScale(depth);
    if (biome == 6)
        return whaleSwimmerScale(depth);
    if (biome == 7)
        return .44f + .72f * depth;
    return deepSwimmerScale(depth);
}

static void startFishDepth(Creature &c, uint32_t seed, int biome) {
    if (biome == 7 && c.species == Species::Snook) {
        // Keep Mangrove Snook out of the foreground root arcades, spread across
        // far hazy root stands, mid-channel, and inner-arcade depths.
        unsigned band = (c.id - 1u) % 3u;
        float u = random01(seed + c.id * 67u + 11u);
        c.depthTarget = band == 0u ? (.10f + .13f * u) : band == 1u ? (.36f + .16f * u) : (.56f + .14f * u);
        c.depth = c.depthTarget;
        c.depthVel = 0;
        return;
    }
    if (biome == 2) {
        // Spread Sulphur Spires schools across the distant broken-chimney plane,
        // the midwater plume corridor, and the foreground in front of the massif.
        constexpr float layers[] = {.74f, .44f, .19f};
        unsigned school = c.species == Species::Hunter ? c.id : (c.id - 1u) / 16u;
        c.depthTarget = layers[school % 3] + .06f * (random01(seed + c.id * 57u) - .5f);
        c.depth = c.depthTarget;
        c.depthVel = 0;
        return;
    }
    if (biome == 6) {
        // Keep the foreground quieter: place most of the school inside the
        // ribcage and behind the skeleton, leaving only a sparse outer group.
        unsigned slot = (c.id - 1u) % 5u;
        float jitter = random01(seed + c.id * 57u) - .5f;
        c.depthTarget = slot < 2u   ? .41f + .11f * jitter
                        : slot < 4u ? .16f + .10f * jitter
                                    : .56f + .12f * jitter;
        c.depth = c.depthTarget;
        c.depthVel = 0;
        return;
    }
    // Small shoals travel together. Bigger populations have several schools
    // at different ranges, with a little spacing along Z within each school.
    constexpr float layers[] = {.79f, .46f, .23f};
    unsigned school = (c.species == Species::Hunter || c.species == Species::Snook) ? c.id : (c.id - 1u) / 16u;
    c.depthTarget = layers[school % 3] + .05f * (random01(seed + c.id * 57u) - .5f);
    c.depth = c.depthTarget;
    c.depthVel = 0;
}

static void startWhaleShrimpDepth(Creature &c, uint32_t seed) {
    // Spread the colony across the foreground apron, chest floor and rear bed
    // instead of crowding all twelve shrimp against the near glass.
    unsigned band = (c.id - 1u) % 3u;
    float u = random01(seed + c.id * 73u + 19u);
    c.depthTarget = band == 0u   ? .63f + .24f * u
                    : band == 1u ? .33f + .20f * u
                                 : .11f + .14f * u;
    c.depth = c.depthTarget;
    c.depthVel = 0;
}

static void startSpireSquidDepth(Creature &c, uint32_t seed) {
    // Start in foreground/mid open water with an unhurried dwell before gliding
    // behind the smoke plume or deeper toward the broken chimney.
    uint32_t key = hash(seed + c.id * 619u + 73u);
    c.depthStage = 0;
    c.depthTarget = .64f + .16f * random01(key + 1);
    c.depth = c.depthTarget;
    c.depthVel = 0.f;
    c.zFacing = 0.f;
    c.depthHold = 12.f + 14.f * random01(key + 2);
}

static void startWhaleSquidDepth(Creature &c, uint32_t seed) {
    // Start the squid on distinct planes (foreground and mid-ribcage) with
    // staggered dwell times so the scene has layered depth right away and
    // each squid wanders independently across all planes.
    uint32_t key = hash(seed + c.id * 619u + 41u);
    bool startMid = (c.id % 2u) == 0u;
    c.depthStage = startMid ? 1 : 0;
    c.depthTarget = startMid ? (.34f + .20f * random01(key + 1)) : (.64f + .20f * random01(key + 1));
    c.depth = c.depthTarget;
    c.depthVel = 0.f;
    c.zFacing = 0.f;
    c.depthHold = (startMid ? 14.f : 24.f) + 20.f * random01(key + 2);
}

static void driftFish(Creature &c, float dt, float time, const Creature *prey, DepthPreference preference,
                      int biome) {
    // Small phase differences let the front of a school lead the dive.
    bool hunter = c.species == Species::Hunter || c.species == Species::Snook;
    float home = preferredDepth(c, preference, time);
    if (biome == 7 && c.species == Species::Snook)
        home = clamp(home, .09f, .70f);
    float phase = .095f * time + c.groupId * 1.7f + 4.f * home + .00065f * c.p.x;
    float amplitude = preference == DepthPreference::Natural
                          ? (biome == 6 ? (hunter ? .11f : .065f) : (hunter ? .16f : .095f))
                          : .065f;
    float target = prey ? prey->depth : home + amplitude * std::sin(phase);
    if (prey && hasDepthBand(preference)) {
        float centre = bandCentre(preference);
        target = clamp(target, centre - .14f, centre + .14f);
    }
    if (biome == 7 && c.species == Species::Snook)
        target = clamp(target, .08f, .72f);
    float rate = prey ? 1.6f : .48f;
    float speed = clamp((target - c.depth) * rate, -.052f, .052f);
    c.depthVel = mix(c.depthVel, speed, 1.f - std::exp(-dt * (prey ? 4.f : 1.5f)));
    float minD = biome == 7 ? .07f : biome == 6 ? .06f : .04f;
    float maxD = biome == 7 ? .72f : biome == 6 ? .94f : .97f;
    c.depth = clamp(c.depth + dt * c.depthVel, minD, maxD);
    c.projection = swimmerProjection(biome, c.depth);
}

static int spireShrimpZoneForPref(uint32_t id, DepthPreference preference, uint32_t salt = 0) {
    uint32_t idx = id > 0 ? (id - 1u) : 0u;
    if (preference == DepthPreference::Near)
        return 0;
    if (preference == DepthPreference::Mid) {
        constexpr std::array<int, 3> midPattern = {1, 1, 3};
        return midPattern[(idx + salt) % midPattern.size()];
    }
    if (preference == DepthPreference::Far) {
        constexpr std::array<int, 4> farPattern = {2, 2, 3, 1};
        return farPattern[(idx + salt) % farPattern.size()];
    }
    if (preference == DepthPreference::Roaming) {
        constexpr std::array<int, 4> roamPattern = {0, 1, 2, 3};
        return roamPattern[(idx + salt) % roamPattern.size()];
    }
    constexpr std::array<int, 7> naturalPattern = {0, 1, 0, 2, 0, 1, 3};
    return naturalPattern[idx % naturalPattern.size()];
}

static float spireShrimpTargetDepth(int zone, uint32_t id, uint32_t seed) {
    float u = random01(hash(id * 359u + seed * 17u + uint32_t(zone) * 97u));
    if (zone == 0)
        return .58f + .16f * u;
    if (zone == 1)
        return .18f + .07f * u;
    if (zone == 2)
        return .04f + .05f * u;
    return .10f + .06f * u;
}

static void startSpireShrimpDepth(Creature &c, uint32_t seed,
                                  DepthPreference preference = DepthPreference::Natural) {
    c.depthStage = spireShrimpZoneForPref(c.id, preference);
    c.depth = c.depthTarget = spireShrimpTargetDepth(c.depthStage, c.id, seed);
    c.depthVel = 0.f;
    c.projection = spireShrimpScale(c.depth);
}

static void driftShrimp(Creature &c, float dt, float time, DepthPreference preference, int biome,
                        const std::vector<WhaleBonePatch> &bonePatches, const WhaleBoneField &whaleBones) {
    if (!c.swimming) {
        c.depthVel = 0;
        return;
    }
    if (biome == 2) {
        float target = clamp(c.depthTarget, .04f, .76f);
        float speed = clamp((target - c.depth) * .95f, -.085f, .085f);
        c.depthVel = mix(c.depthVel, speed, 1.f - std::exp(-dt * 3.5f));
        c.depth = clamp(c.depth + c.depthVel * dt, .04f, .78f);
        c.projection = spireShrimpScale(c.depth);
        return;
    }
    bool toBone = biome == 6 && c.bonePatch >= 0 && c.bonePatch < int(bonePatches.size());
    float target = toBone ? bonePatches[size_t(c.bonePatch)].depth : preferredDepth(c, preference, time);
    if (toBone) {
        const auto &patch = bonePatches[size_t(c.bonePatch)];
        // Approach the eye socket from the open front of the orbit instead of tunneling through the cranium.
        if (patch.kind == 0 && length(patch.p - c.p) > 48.f)
            target = clamp(patch.depth + .08f, .10f, .94f);
    } else if (biome == 6 && preference == DepthPreference::Natural) {
        target = clamp(target + .045f * std::sin(time * .062f + c.id * 1.37f), .08f, .92f);
    }
    float maxSpeed = toBone ? .095f : .065f;
    float speed = clamp((target - c.depth) * (toBone ? 1.25f : .8f), -maxSpeed, maxSpeed);
    if (biome == 6 && !whaleBones.empty()) {
        // Steer cleanly in front of or behind solid skull, jaw, flipper, and rib bones in 3D.
        float cz = whaleZ(c.depth);
        V2 dir = c.destination - c.p;
        float dist = length(dir);
        V2 stepDir = dist > 1.f ? (dir / dist) : (length(c.v) > 1.f ? norm(c.v) : V2{1.f, 0.f});
        float avoidZ = 0.f;
        bool nearPatch = toBone && dist < 42.f &&
                         std::abs(cz - bonePatches[size_t(c.bonePatch)].z) < 34.f;
        if (!nearPatch) {
            for (float look : {0.f, 26.f, 56.f}) {
                if (look > dist + 14.f)
                    continue;
                V2 probe = c.p + stepDir * look;
                float gap = whaleBones.distance(probe, cz) - 24.f;
                if (gap < 0.f) {
                    V3 bn = whaleBones.normal(probe, cz);
                    float w = clamp(-gap / 24.f) * (look == 0.f ? 1.f : .7f);
                    avoidZ += bn.z * w;
                }
            }
        }
        if (std::abs(avoidZ) > .02f) {
            speed = clamp(speed + avoidZ * .16f, -.14f, .14f);
        }
    }
    c.depthVel = mix(c.depthVel, speed, 1.f - std::exp(-dt * 3.5f));
    float oldDepth = c.depth;
    float oldScale = c.projection;
    c.depth = clamp(c.depth + c.depthVel * dt, biome == 6 ? .08f : .04f, biome == 6 ? .96f : .97f);
    if (biome == 1) {
        c.projection = swimmerProjection(biome, c.depth);
    } else if (biome == 6) {
        // Reproject the approach and perch together above the Whale Fall bed.
        c.projection = whaleShrimpScale(c.depth);
        float parallax = whaleScaleAtZ(whaleZ(c.depth)) / whaleScaleAtZ(whaleZ(oldDepth)) - 1.f;
        c.p.y += (c.p.y - whaleEyeY) * parallax;
        if (toBone) {
            const auto &patch = bonePatches[size_t(c.bonePatch)];
            c.destination = {patch.p.x + c.boneShiftOffset, patch.p.y - 7.5f * creatureScale(c)};
        } else {
            c.destination.y += (c.destination.y - whaleEyeY) * parallax;
        }
    } else {
        // Reproject the approach and perch together above the receding bed.
        c.projection = deepScaleAtZ(deepZ(c.depth));
        float change = c.projection / oldScale - 1.f;
        c.p.y += (c.p.y - deepEyeY) * change;
        c.destination.y += (c.destination.y - deepEyeY) * change;
    }
}

static void startBellDepth(Creature &c, uint32_t seed) {
    float offset = .07f * (random01(seed + c.id * 359u) - .5f);
    c.depth = bellHome[bellRole(c)] + offset;
    c.depthTarget = c.depth;
    c.depthHold = bellRole(c) == 2 ? 2.f : 5.f + 12.f * random01(c.id * 71u + seed);
    c.depthVel = c.zFacing = 0;
    c.depthStage = 0;
}

static void placeAtDepth(Creature &c, DepthPreference preference, int biome, float time) {
    if (c.species == Species::Medusa) {
        if (hasDepthBand(preference))
            c.depth = c.depthTarget = preferredDepth(c, preference, time);
    } else if (c.species == Species::Shrimp && biome == 2) {
        c.depthStage = spireShrimpZoneForPref(c.id, preference);
        c.depth = c.depthTarget = spireShrimpTargetDepth(c.depthStage, c.id, c.id * 97u);
    } else if (c.species == Species::Squid && biome == 2) {
        if (hasDepthBand(preference)) {
            float offset = (random01(c.id * 359u) - .5f) * .10f;
            if (preference == DepthPreference::Near) {
                c.depthStage = 0;
                c.depthTarget = clamp(.76f + offset, .64f, .86f);
            } else if (preference == DepthPreference::Mid) {
                c.depthStage = 1;
                c.depthTarget = clamp(.41f + offset, .32f, .50f);
            } else {
                c.depthStage = 2;
                c.depthTarget = clamp(.20f + offset * .8f, .12f, .28f);
            }
            c.depth = c.depthTarget;
        } else {
            c.depth = c.depthTarget;
        }
    } else if (c.species == Species::Squid && biome == 6) {
        if (hasDepthBand(preference)) {
            float offset = (random01(c.id * 359u) - .5f) * .12f;
            if (preference == DepthPreference::Near) {
                c.depthStage = 0;
                c.depthTarget = clamp(.80f + offset, .70f, .88f);
            } else if (preference == DepthPreference::Mid) {
                c.depthStage = 1;
                c.depthTarget = clamp(.38f + offset, .28f, .48f);
            } else {
                c.depthStage = 2;
                c.depthTarget = clamp(-.27f + offset * .6f, -.34f, -.22f);
            }
            c.depth = c.depthTarget;
        } else {
            c.depth = c.depthTarget;
        }
    } else {
        c.depth = preferredDepth(c, preference, time);
        if (biome == 7 && c.species == Species::Snook)
            c.depth = clamp(c.depth, .09f, .72f);
    }
    c.projection = c.species == Species::Shrimp && biome == 0 ? deepScaleAtZ(deepZ(c.depth))
                 : c.species == Species::Shrimp && biome == 2 ? spireShrimpScale(c.depth)
                 : c.species == Species::Shrimp && biome == 6 ? whaleShrimpScale(c.depth)
                 : c.species == Species::Squid && biome == 2  ? spireSquidScale(c.depth)
                 : c.species == Species::Squid && biome == 6  ? whaleSquidScale(c.depth)
                                                              : swimmerProjection(biome, c.depth);
}

static void driftBell(Creature &c, float dt, float width, uint32_t seed, DepthPreference preference, int biome) {
    unsigned role = bellRole(c);
    float gap = c.depthTarget - c.depth;
    if (std::abs(gap) < .032f)
        c.depthHold -= dt;
    if (c.depthHold <= 0.f) {
        uint32_t key = hash(seed + c.id * 97u + uint32_t(c.depthStage++) * 379u);
        if (preference == DepthPreference::Roaming || (preference == DepthPreference::Natural && role == 2))
            c.depthTarget = (c.depth < .5f ? .84f : .12f) + .11f * random01(key);
        else {
            float home = hasDepthBand(preference) ? bandCentre(preference) : bellHome[role];
            c.depthTarget = clamp(home + (random01(key) - .5f) * .20f, .045f, .96f);
        }
        c.depthHold = 6.f + 12.f * random01(key + 1);
        gap = c.depthTarget - c.depth;
    }

    // zFacing stores sin(pitch). Keep the bell oblique even at full thrust,
    // easing back towards vertical between jets.
    constexpr float maxTilt = .70710678f; // sin(45 degrees)
    float bank = .76f + .18f * c.swimDrive + .06f * std::sin(c.phase - .55f);
    float heading = maxTilt * clamp(bank) * clamp(gap * 4.8f, -1.f, 1.f);
    c.zFacing = mix(c.zFacing, heading, 1.f - std::exp(-dt * .85f));
    c.veilPitch = mix(c.veilPitch, c.zFacing, 1.f - std::exp(-dt * .68f));
    // Use the fraction of the turn so a shallower pitch keeps the same travel pace.
    float speed = (c.zFacing / maxTilt) * (.015f + .092f * c.activity);
    c.depthVel = mix(c.depthVel, speed, 1.f - std::exp(-dt * .95f));
    float oldDepth = c.depth;
    c.depth = clamp(c.depth + c.depthVel * dt, .03f, .98f);

    // The rest of the simulation uses projected coordinates. Reproject both
    // Verlet samples so moving towards the glass adds no artificial whip.
    float scale = swimmerProjection(biome, c.depth);
    if (scale == c.projection)
        return;
    float ratio = scale / c.projection;
    c.projection = scale;
    // Translate along the seabed perspective, applying the additional size
    // contrast locally so a dive cannot sweep a bell across the whole tank.
    V2 eye{width * .5f, biome == 1 ? worldH * .5f : deepEyeY};
    float parallax = biome == 1 ? schoolScale(vaultZ(c.depth)) / schoolScale(vaultZ(oldDepth)) - 1.f
                                : deepScaleAtZ(deepZ(c.depth)) / deepScaleAtZ(deepZ(oldDepth)) - 1.f;
    V2 shift = (c.p - eye) * parallax;
    c.v *= ratio;
    for (auto *arms : {&c.filaments, &c.oralArms})
        for (auto &arm : *arms)
            for (size_t i = 0; i < arm.position.size(); ++i) {
                arm.position[i] += shift + (arm.position[i] - c.p) * (ratio - 1.f);
                arm.previous[i] += shift + (arm.previous[i] - c.p) * (ratio - 1.f);
            }
    c.p += shift;
}

void Simulation::setBiome(int newBiome) {
    int oldBiome = biome;
    bool wasTide = biome == silverTide;
    bool was3d = isDirected3dBiome(biome);
    biome = std::clamp(newBiome, 0, int(biomes.size()) - 1);
    sediment.clear();
    sedimentImpulses.clear();
    lastSedimentTime = -100.f;
    resetNursery();
    marineSnow.resize(biome == 6 ? 1700 : biome == 2 ? 1100 : 850);
    for (auto &m : marineSnow) {
        m.illumination = 0.f;
        m.lightR = m.lightG = m.lightB = 0.f;
    }
    rebuildBiomeStructures();
    wakes.assign(flowW * flowH, {});
    buildFlow();
    // Ordinary habitats can keep a custom roster on a live switch. The open
    // sea and 3D shipwreck have their own populations and cannot inherit groups.
    if (biome == openVoyage) {
        journey = voyage::Journey(aiSeed());
        blooms.clear();
        taps.clear();
        stirring = false;
    } else if (biome == shipwreckBiome) {
        wreck = shipwreck::World(aiSeed());
        blooms.clear();
        taps.clear();
        stirring = false;
    }
    if (was3d || isDirected3dBiome(biome) || wasTide != (biome == silverTide)) {
        loadGroups(defaultBiomeGroups(biome));
        return;
    }
    for (auto &group : groups)
        if (!supportsDepthPreference(biome, group.species))
            group.depthPreference = DepthPreference::Natural;
    for (auto &c : creatures) {
        c.siltCooldown = 0;
        c.hideTime = 0;
        c.bonePatch = -1;
        c.bonePickTimer = c.boneShiftOffset = 0.f;
        bool depthChanged = oldBiome != biome && (supportsDepthPreference(oldBiome, c.species) ||
                                                  supportsDepthPreference(biome, c.species));
        if (depthChanged) {
            c.depthVel = c.zFacing = c.veilPitch = 0.f;
            if (c.species == Species::Medusa) {
                c.bellLightAge = 30.f;
                c.flashEnergy = c.bellLightPeak = 0.f;
            }
            if (supportsDepthPreference(biome, c.species)) {
                if (deepFish(c.species))
                    startFishDepth(c, aiSeed(), biome);
                else if (c.species == Species::Medusa)
                    startBellDepth(c, aiSeed());
                else if (biome == 2 && c.species == Species::Shrimp)
                    startSpireShrimpDepth(c, aiSeed(),
                                          findGroup(c.groupId) ? findGroup(c.groupId)->depthPreference
                                                               : DepthPreference::Natural);
                else if (biome == 6 && c.species == Species::Shrimp)
                    startWhaleShrimpDepth(c, aiSeed());
                else if (biome == 2 && c.species == Species::Squid)
                    startSpireSquidDepth(c, aiSeed());
                else if (biome == 6 && c.species == Species::Squid)
                    startWhaleSquidDepth(c, aiSeed());
                else
                    c.depthTarget = c.depth;
                const auto *group = findGroup(c.groupId);
                placeAtDepth(c, group ? group->depthPreference : DepthPreference::Natural, biome, time);
            } else {
                c.depth = c.species == Species::Squid ? (.46f + .38f * random01(c.id * 359u + aiSeed()))
                                                      : (.3f + .7f * random01(c.id * 359u + aiSeed()));
                c.depthTarget = c.depth;
                c.depthStage = 0;
                c.projection = 1.f;
            }
        }
        if (c.species == Species::Eel) {
            setEelDepth(c);
            c.eelMode = EelMode::Cruise;
            c.locomotionClock = 0;
            c.rest = 6.f + 12.f * random01(c.id);
        }
        if (biome == 6)
            c.whaleGlow = whaleGlowTarget(c, time, seed);
        if (c.reefMode != ReefMode::Cruise) {
            c.reefMode = ReefMode::Cruise;
            c.locomotionClock = 0;
            c.swimming = true;
        }
        if (biome != 3 && c.species == Species::Octopus) {
            // Keep 3D depth roaming strictly gated to The Kraken's Lair when switching biomes live.
            c.depth = std::max(c.depth, .64f);
            c.depthTarget = c.depth;
            c.depthVel = 0.f;
            c.zFacing = 0.f;
            c.depthStage = 0;
        }
        if (biome == 3) {
            // Relocate creatures cleanly out of solid cavern rock if switching live into The Kraken's Lair.
            V2 n;
            if (clearance(bodyCentre(c), n, c.depth) < bodyRadius(c) + 4.f) {
                for (int k = 0; k < 10; k++) {
                    float d = clearance(bodyCentre(c), n, c.depth);
                    if (d >= bodyRadius(c) + 8.f)
                        break;
                    c.p += n * (bodyRadius(c) + 12.f - d);
                }
                if (clearance(bodyCentre(c), n, c.depth) < bodyRadius(c) + 4.f) {
                    float rx = (.28f + .44f * random01(c.id * 97u + seed)) * width;
                    float ry = 220.f + 560.f * random01(c.id * 173u + seed);
                    c.p = {rx, ry};
                }
            }
        }
        constrain(c);
        float margin = std::min(120.f, width * .18f);
        c.destination.x = clamp(c.destination.x, margin, width - margin);
        float top = surfaceCeiling(c.destination.x) + bodyRadius(c) + 35.f;
        float bot = surfaceFloor(c.destination.x, c.depth) - bodyRadius(c) - 35.f;
        c.destination.y = bot > top ? clamp(c.destination.y, top, bot) : (top + bot) * .5f;
        if (biome == 3) {
            V2 dn;
            if (clearance(c.destination, dn, c.depth) < bodyRadius(c) + 28.f)
                c.destination = {width * (.30f + .40f * random01(c.id * 41u + seed)),
                                 260.f + 480.f * random01(c.id * 83u + seed)};
        }
        if (c.species == Species::Medusa && depthChanged)
            updateFilaments(c, 1 / 60.f, true);
        if (c.species == Species::Shrimp && !c.swimming)
            c.destination = c.p;
        if (c.species == Species::Octopus || c.species == Species::Squid)
            updateCephalopodArms(c, 1 / 60.f, true);
    }
}
void Simulation::rebuildBiomeStructures() {
    lairSky.clear();
    lairNutrientMask.clear();
    if (biome == 3) {
        // Both field backends sample the same fixed cell centres. Only the
        // strength of the drifting food pockets changes between ticks.
        lairMaskWidth = width;
        lairNutrientMask.resize(fieldW * fieldH);
        parallelFor(fieldH, 4, [&](size_t begin, size_t end) {
            for (int y = int(begin); y < int(end); ++y)
                for (int x = 0; x < fieldW; ++x) {
                    V2 p{(x + .5f) * width / fieldW, (y + .5f) * (worldH / fieldH)};
                    lairNutrientMask[y * fieldW + x] = smooth((grottoSDF(p) - 10.f) / 45.f);
                }
        });
        buildLairLight();
        placeDens();
    } else
        dens = {};
    bonePlumes.clear();
    bonePatches.clear();
    for (auto &c : creatures) {
        c.bonePatch = -1;
        c.bonePickTimer = c.boneShiftOffset = 0.f;
    }
    if (biome == 6) {
        bonePlumes = whalePlumes(width, seed);
        bonePatches = whaleFeedingPatches(width, seed);
        whaleBones.build(width);
    } else {
        whaleBones.clear();
    }
    roots.clear();
    refuges.clear();
    if (biome == 7)
        seedRoots();
    kelp.clear();
    if (biome == 5)
        seedKelp();
    // Deterministic sunlit polynya positions for The Subglacial Vault.
    uint32_t ph = hash(seed * 419u + 911u);
    polynyaX = {
        .18f + random01(ph + 1) * .09f,
        .47f + random01(ph + 2) * .11f,
        .76f + random01(ph + 3) * .09f,
    };
    if (biome == 1)
        buildVaultIce();
    else
        ice.grid.clear();
    // Sprawling 3D volcanic hydrothermal massif anchoring the right side of the screen (extending off the right edge)
    // with 4 smoking vent orifices aligned directly to the 3D fractal spire summits & terraced shoulders.
    chimneys.clear();
    uint32_t h = hash(seed * 313u + 17u);
    // Anchor at ~80% on 16:10 and pull inward toward ~65% on ultrawide so the massif
    // frames the right third instead of being stranded in the far-right corner.
    float wide = clamp((width - worldW) / 1400.f);
    float cxFrac = mix(.80f, .65f, wide);
    float cx = (cxFrac + (random01(h + 1) - .5f) * .025f) * width;
    float baseY = worldH;
    float height = 455.f + random01(h + 2) * 45.f;
    float baseW = 520.f;
    float topW = 120.f;
    float lean = -12.f;
    // Recessed distant broken chimney / ridge record in the left abyss (rendered into rockBg).
    {
        Chimney rear{};
        rear.base = {distantSpireX(width, float(seed % 1024u)), baseY + 20.f};
        rear.height = height * .76f;
        rear.baseWidth = 420.f;
        rear.topWidth = 64.f;
        rear.lean = 18.f;
        rear.depth = .05f;
        rear.seed = hash(h + 911u);
        rear.background = true;
        rear.ventCount = 0;
        chimneys.push_back(rear);
    }
    // Primary foreground 3D massif with 4 active smoke locations aligned to the SDF towers:
    //   0: Central cathedral summit (offset x=-14, yUp=height)
    //   1: Left terraced shoulder spire (offset x=-135, yUp=height*0.76)
    //   2: Right-side ridge pinnacle (offset x=+108, yUp=height*0.86)
    //   3: Lower left-flank intermittent fumarole crag (offset x=-205, yUp=height*0.48)
    {
        Chimney mainCh{};
        mainCh.base = {cx, baseY + 20.f};
        mainCh.height = height;
        mainCh.baseWidth = baseW;
        mainCh.topWidth = topW;
        mainCh.lean = lean;
        mainCh.depth = .74f;
        mainCh.seed = h;
        mainCh.background = false;
        mainCh.vents[0] = {{cx - 14.f, baseY - height + 10.f}, 26.f, 1.05f, false};
        mainCh.vents[1] = {{cx - 135.f, baseY - height * .76f + 10.f}, 22.f, .92f, false};
        mainCh.vents[2] = {{cx + 108.f, baseY - height * .86f + 10.f}, 22.f, .88f, false};
        mainCh.vents[3] = {{cx - 205.f, baseY - height * .48f + 10.f}, 18.f, .76f, true};
        mainCh.ventCount = 4;
        chimneys.push_back(mainCh);
    }
    // Procedural tropical coral colonies anchored onto the terraced reef mounds for Biome 4 (The Sunlit Reef).
    // Split across midground (behind shoals) and foreground (in front of lower fish) for lush reef depth!
    corals.clear();
    const float coralWidthScale = std::max(1.f, width / worldW);
    const int colonyCount = std::clamp(int(std::lround(34.f * std::sqrt(coralWidthScale))), 34, 56);
    const int bgCount = std::max(16, (colonyCount * 47) / 100);
    for (int i = 0; i < colonyCount; i++) {
        uint32_t g = hash(seed * 733u + uint32_t(i) * 1571u + 919u);
        bool fg = (i >= bgCount);
        float slot = fg ? (float(i - bgCount) + .5f) / float(std::max(1, colonyCount - bgCount))
                        : (float(i) + .5f) / float(bgCount);
        float x = clamp((slot + (random01(g + 1) - .5f) * .065f), .03f, .97f) * width;
        float rf = reefFloor(x);
        // Foreground colonies sit lower/closer across the lowered terrace; midground colonies crest the ridge!
        float fgOff = random01(g + 2);
        float y = fg ? (rf + 8.f + fgOff * 82.f) : (rf - 8.f + fgOff * 24.f);
        y = std::min(y, worldH - 18.f);
        float roll = random01(g + 3);
        // Diverse fine reef silhouettes: 44% branching Staghorn, 26% fine Pocillopora bush, 20% Foliose Rosette, 10% Sea Fan
        int type = roll < .44f ? 0 : (roll < .70f ? 1 : (roll < .90f ? 2 : 3));
        float sc = (fg ? (.84f + random01(g + 4) * .52f) : (.66f + random01(g + 4) * .38f)) *
                   (type == 0 ? 1.06f : (type == 2 ? .96f : .94f));
        // Tie perspective depth monotonically to screen-Y so lower (closer) corals ALWAYS draw in front of higher (further) ones!
        float yNorm = clamp((y - 740.f) / (worldH - 740.f));
        float depth = fg ? (.73f + yNorm * .26f) : (.20f + yNorm * .28f);
        int colIdx = int(hash(g + 6) % 7u);
        float lean = (random01(g + 7) - .5f) * .42f;
        corals.push_back({x, y, sc, depth, type, colIdx, g, lean, fg});
    }
}
float Simulation::reefFloor(float x) const {
    return reefFloorY(x, width);
}
float reefFloorY(float x, float width) {
    float u = clamp(x / std::max(1.f, width));
    // Sculpted shallow tropical coral terrace lowered ~8% to leave generous sunlit swimming room
    // beneath the top-20% liquid-mirror ocean surface!
    float flankRise = 84.f * std::pow(std::abs(u * 2.f - 1.), 2.2f);
    float mounds = 32.f * std::sin(u * 11.4f + .6f) + 20.f * std::cos(u * 21.3f - .9f) +
                   11.f * std::sin(u * 37.5f + 1.4f);
    return clamp(945.f - flankRise - mounds, 750.f, 1035.f);
}
float Simulation::massifSurface(float x) const {
    float ground = floor(x);
    if (biome != 2)
        return ground;
    const Chimney *mainCh = nullptr;
    for (const auto &ch : chimneys)
        if (!ch.background) {
            mainCh = &ch;
            break;
        }
    if (!mainCh)
        return ground;
    float qx = x - mainCh->base.x;
    float H = mainCh->height;
    // Continuous right-side volcanic flank on standard widths that steps down into open
    // abyssal water past qx > 430 on ultrawide screens.
    float rx = smooth((qx + 290.f) / 620.f);
    float rightFoot = smooth((820.f - qx) / 390.f);
    float ridgeH = H * (.12f + .64f * rx) * smooth((qx + 320.f) / 140.f) * rightFoot;
    auto peak = [&](float px, float ph, float sigma) {
        float d = (qx - px) / sigma;
        ridgeH = std::max(ridgeH, ph * std::exp(-d * d));
    };
    peak(-205.f, H * .50f, 92.f);
    peak(-135.f, H * .78f, 108.f);
    peak(-14.f, H * 1.02f, 118.f);
    peak(108.f, H * .88f, 118.f);
    peak(215.f, H * .82f, 125.f);
    peak(315.f, H * .94f, 135.f);
    peak(435.f, H * .74f, 120.f);
    peak(555.f, H * .56f, 115.f);
    peak(675.f, H * .36f, 105.f);
    return std::min(ground, worldH - ridgeH);
}
float Simulation::substrate(float x) const {
    float ground = floor(x);
    for (auto &rock : rocks) {
        float q = (x - rock.p.x) / rock.radius;
        if (std::abs(q) < 1)
            ground = std::min(ground, rock.p.y - rock.radius * rock.stretch * std::sqrt(1 - q * q));
    }
    return ground;
}
float Simulation::surfaceFloor(float x, float depth) const {
    if (biome == 0)
        return deepFloorAtZ(deepZ(depth));
    if (biome == 6)
        return whaleFloorAtZ(whaleZ(depth));
    if (biome == 4)
        return reefFloor(x);
    if (biome == 3) {
        float u = clamp(x / std::max(1.f, width));
        float base = 982.f + 22.f * std::cos((u - .5f) * 6.283185f) - 14.f * std::sin(u * 11.5f);
        if (u < .24f)
            base = std::min(base, 645.f);
        else if (u > .75f)
            base = std::min(base, 635.f);
        return base;
    }
    return (biome == 2 && depth < spireForeground) ? massifSurface(x) : substrate(x);
}
float Simulation::surfaceCeiling(float x) const {
    if (biome == 5)
        return 86.f;
    if (biome == 4) {
        float u = clamp(x / std::max(1.f, width));
        return 192.f + 10.f * std::sin(u * 15.f + .7f);
    }
    if (biome == 1)
        return iceCeiling(x);
    if (biome == 3) {
        float u = clamp(x / std::max(1.f, width));
        if (u < .26f)
            return mix(330.f, 45.f, smooth(u / .26f));
        if (u > .74f)
            return mix(45.f, 340.f, smooth((u - .74f) / .26f));
        return 36.f;
    }
    return 30.f;
}
float Simulation::clearance(V2 p, V2 &normal, float depth) const {
    return clearanceUpTo(p, &normal, depth, std::numeric_limits<float>::infinity());
}
float Simulation::clearanceUpTo(V2 p, V2 *normal, float depth, float limit) const {
    float d = p.x - 22;
    V2 closest{1, 0};
    auto test = [&](float gap, V2 n) {
        if (gap < d) {
            d = gap;
            closest = n;
        }
    };
    test(width - 22 - p.x, {-1, 0});
    if (biome == 1) {
        float cSlope = (vaultCeiling(p.x + 3, depth) - vaultCeiling(p.x - 3, depth)) / 6.f;
        V2 iceNormal = norm(V2{-cSlope, 1});
        test((p.y - vaultCeiling(p.x, depth) - 10.f) * iceNormal.y, iceNormal);
    } else if (biome == 4 || biome == 5) {
        // Swimmers stay below the surface and floating canopy.
        test(p.y - surfaceCeiling(p.x), {0, 1});
    } else {
        test(p.y - 30, {0, 1});
    }
    float ground = (biome == 0 || biome == 6) ? surfaceFloor(p.x, depth) : floor(p.x);
    float slope = (biome == 0 || biome == 6) ? 0.f : (floor(p.x + 2) - floor(p.x - 2)) * .25f;
    V2 groundNormal = norm(V2{slope, -1});
    test((ground - p.y) * (-groundNormal.y), groundNormal);
    if (biome == 6 && depth >= .28f && !WhaleMeshBundle::get().vertices.empty()) {
        // Only the braincase is solid. The jaw and rib arches are open passages.
        float s = whaleScale(width);
        V2 q = p - V2{width * .5f - 195.f * s, whaleBed - 105.f * s};
        V2 scaled{q.x * .76f, q.y};
        test(length(scaled) - 65.f * s, length(scaled) > .01f ? norm(V2{q.x * .5776f, q.y}) : V2{0,-1});
    }
    if (biome == 2 && depth < spireForeground) {
        // Mid/rear creatures smoothly glide over the 3D massif slopes with zero lower-right trap,
        // while foreground creatures (depth >= 0.56) swim freely in front of the rock face.
        float ySurf = massifSurface(p.x);
        float mSlope = (massifSurface(p.x + 4.f) - massifSurface(p.x - 4.f)) / 8.f;
        V2 mNormal = norm(V2{mSlope, -1.f});
        test((ySurf - p.y) * (-mNormal.y), mNormal);
    }
    if (biome == 3 && (depth <= 0.f || depth >= .46f)) {
        float gap = std::min(grottoSDF(p), limit);
        if (gap < d) {
            d = gap;
            if (normal && gap < limit)
                closest = grottoNormal(p);
        }
    }
    for (auto &rock : rocks) {
        V2 q = p - rock.p;
        V2 scaled{q.x, q.y / rock.stretch};
        float l = length(scaled);
        test((l - rock.radius) * std::min(1.f, rock.stretch),
             l > .001f ? norm(V2{q.x, q.y / (rock.stretch * rock.stretch)}) : V2{0, -1});
    }
    if (normal)
        *normal = closest;
    return d;
}
SurfaceHit Simulation::nearestSurface(V2 p, float depth) const {
    SurfaceHit best{};
    auto consider = [&](V2 pt, V2 n, SurfaceKind kind, float dist) {
        if (dist < best.dist) {
            best.point = pt;
            best.normal = n;
            best.kind = kind;
            best.dist = dist;
        }
    };
    if (biome == 2) {
        float yMassif = massifSurface(p.x);
        if (yMassif < worldH - 16.f) {
            float mSlope = (massifSurface(p.x + 4.f) - massifSurface(p.x - 4.f)) / 8.f;
            V2 mNorm = norm(V2{mSlope, -1.f});
            float mDist = (yMassif - p.y) * (-mNorm.y);
            consider({p.x, yMassif}, mNorm, std::abs(mSlope) > .35f ? SurfaceKind::RockSlope : SurfaceKind::Seabed,
                     mDist);
        }
    } else if (biome != 3 && biome != 1) {
        float yFloor = surfaceFloor(p.x, depth);
        float fSlope = (surfaceFloor(p.x + 4.f, depth) - surfaceFloor(p.x - 4.f, depth)) / 8.f;
        V2 fNorm = norm(V2{fSlope, -1.f});
        float fDist = (yFloor - p.y) * (-fNorm.y);
        consider({p.x, yFloor}, fNorm, std::abs(fSlope) > .45f ? SurfaceKind::RockSlope : SurfaceKind::Seabed, fDist);
    }
    consider({22.f, p.y}, {1.f, 0.f}, SurfaceKind::LeftGlass, p.x - 22.f);
    consider({width - 22.f, p.y}, {-1.f, 0.f}, SurfaceKind::RightGlass, width - 22.f - p.x);
    if (biome == 1) {
        float yIce = vaultCeiling(p.x, depth) + 10.f;
        float cSlope = (vaultCeiling(p.x + 3.f, depth) - vaultCeiling(p.x - 3.f, depth)) / 6.f;
        V2 cNorm = norm(V2{-cSlope, 1.f});
        float cDist = (p.y - yIce) * cNorm.y;
        consider({p.x, yIce}, cNorm, SurfaceKind::IceCeiling, cDist);
    }
    if (biome == 3) {
        // Project directly onto the exact grottoSDF = 0 rock contour (undoing the 0.74 conservative
        // Lipschitz factor) so clinging bodies and sucker feet sit flush on curved spurs & ledges!
        V2 gpt = p;
        V2 gn;
        for (int iter = 0; iter < 3; iter++) {
            float stepD = grottoSDF(gpt);
            gn = grottoNormal(gpt);
            gpt = gpt - gn * stepD;
            if (std::abs(stepD) < .4f)
                break;
        }
        float trueDist = dot(p - gpt, gn);
        SurfaceKind gKind = gn.y > .55f                      ? SurfaceKind::CaveCeiling
                            : (gn.y < -.78f && gpt.y > 880.f) ? SurfaceKind::Seabed
                                                              : SurfaceKind::RockSlope;
        consider(gpt, gn, gKind, trueDist);
    }
    return best;
}
void Simulation::emitInkCloud(V2 origin, V2 fleeDir, float scale, float depth, uint32_t inkSeed) {
    if (inkClouds.size() >= 6)
        inkClouds.erase(inkClouds.begin());
    InkCloud cloud{};
    cloud.origin = origin;
    cloud.age = 0.f;
    cloud.duration = 8.5f + random01(inkSeed + 1) * 2.5f;
    cloud.depth = depth;
    cloud.seed = inkSeed;
    V2 back = length(fleeDir) > .01f ? norm(fleeDir) * -1.f : V2{0.f, 1.f};
    V2 perp{-back.y, back.x};
    float sz = clamp(scale, .75f, 1.85f);
    for (int i = 0; i < InkCloud::puffCount; i++) {
        uint32_t ph = hash(inkSeed + uint32_t(i) * 97u);
        float spread = (random01(ph + 1) - .5f) * 2.f;
        float jet = .50f + random01(ph + 2) * 1.05f;
        auto &pf = cloud.puffs[size_t(i)];
        pf.p = origin + back * (random01(ph + 3) * 22.f * sz) + perp * (spread * 16.f * sz);
        pf.v = back * (52.f * jet) + perp * (spread * 38.f) + V2{0.f, (random01(ph + 4) - .5f) * 24.f};
        pf.radius = (20.f + random01(ph + 5) * 17.f) * sz;
        pf.density = .78f + random01(ph + 6) * .32f;
        pf.seed = random01(ph + 7) * 100.f;
    }
    inkClouds.push_back(cloud);
}
V2 Simulation::avoidHabitat(const Creature &c) const {
    V2 acceleration{}, centre = bodyCentre(c);
    float radius = bodyRadius(c), speed = length(c.v);
    for (float horizon : {0.f, .7f, 1.5f}) {
        V2 normal;
        float range = 65 + speed * .45f;
        float gap = clearanceUpTo(centre + c.v * horizon, &normal, c.depth, radius + range + 1.f) - radius;
        // Scavengers can stoop to the bed without losing skull avoidance.
        if (biome == 6 && c.species == Species::Eel && c.eelMode != EelMode::Cruise && normal.y == -1.f)
            continue;
        if (biome == 6 && c.species == Species::Shrimp && normal.y == -1.f) {
            if (!c.swimming || c.destination.y > surfaceFloor(c.p.x, c.depth) - bodyRadius(c) - 10.f)
                continue;
            range = 12.f + speed * .25f;
        }
        // In Whale Fall, shrimp use the exact 3D whaleBones SDF rather than the 2D braincase sphere.
        if (biome == 6 && c.species == Species::Shrimp && !whaleBones.empty() &&
            normal.x != 0.f && normal.y != 1.f)
            continue;
        if (gap < range) {
            float danger = clamp(1 - gap / range, 0, 2);
            V2 tangent{-normal.y, normal.x};
            float side = dot(c.v, tangent);
            if (std::abs(side) < 3)
                side = (hash(c.id) & 1) ? 1 : -1;
            tangent *= side < 0 ? -1.f : 1.f;
            float closing = std::max(0.f, -dot(c.v, normal));
            acceleration += (normal * (85 + closing * 1.8f) + tangent * (42 + closing * .7f)) * danger *
                            danger * (horizon == 0 ? 1.f : .6f);
        }
    }
    if (biome == 6 && (c.species == Species::Squid || c.species == Species::Snook) && !whaleBones.empty()) {
        float margin = std::max(bodyRadius(c), 24.f * physicalScale(c)) + 16.f;
        float range = 75.f + speed * .55f;
        for (float horizon : {0.f, .7f, 1.5f}) {
            V2 probe = centre + c.v * horizon;
            float probeZ = whaleZ(c.depth) + c.depthVel * 430.f * horizon;
            float gap = whaleBones.distance(probe, probeZ) - margin;
            if (gap < range) {
                V3 bn = whaleBones.normal(probe, probeZ);
                V2 normal = length(V2{bn.x, bn.y}) > .15f ? norm(V2{bn.x, bn.y}) : V2{0.f, -1.f};
                float danger = clamp(1.f - gap / range, 0.f, 2.f);
                V2 tangent{-normal.y, normal.x};
                float side = dot(c.v, tangent);
                if (std::abs(side) < 3.f)
                    side = (hash(c.id) & 1) ? 1.f : -1.f;
                tangent *= side < 0.f ? -1.f : 1.f;
                float closing = std::max(0.f, -dot(c.v, normal));
                acceleration += (normal * (105.f + closing * 2.0f) + tangent * (48.f + closing * .7f)) * danger *
                                danger * (horizon == 0.f ? 1.f : .65f);
            }
        }
    }
    if (biome == 6 && c.species == Species::Shrimp && !whaleBones.empty() &&
        (c.swimming || c.bonePatch < 0)) {
        float s = creatureScale(c);
        float avoidWeight = 1.f;
        if (c.bonePatch >= 0 && c.bonePatch < int(bonePatches.size())) {
            const auto &patch = bonePatches[size_t(c.bonePatch)];
            float dPatch = length(patch.p - c.p);
            float dzPatch = std::abs(whaleZ(c.depth) - patch.z);
            avoidWeight = clamp((std::max(dPatch, dzPatch) - 22.f) / 48.f);
        }
        if (avoidWeight > .01f) {
            float margin = 12.f * s * avoidWeight;
            float range = mix(12.f, 52.f + speed * .45f, avoidWeight);
            for (float horizon : {0.f, .6f, 1.2f}) {
                V2 probe = centre + c.v * horizon;
                float probeZ = whaleZ(c.depth) + c.depthVel * 430.f * horizon;
                float gap = whaleBones.distance(probe, probeZ) - margin;
                if (gap < range) {
                    V3 bn = whaleBones.normal(probe, probeZ);
                    V2 normal = length(V2{bn.x, bn.y}) > .15f ? norm(V2{bn.x, bn.y}) : V2{0.f, -1.f};
                    float danger = clamp(1.f - gap / range, 0.f, 2.f);
                    V2 tangent{-normal.y, normal.x};
                    float side = dot(c.v, tangent);
                    if (std::abs(side) < 3.f)
                        side = (hash(c.id) & 1) ? 1.f : -1.f;
                    tangent *= side < 0.f ? -1.f : 1.f;
                    float closing = std::max(0.f, -dot(c.v, normal));
                    acceleration += (normal * (95.f + closing * 1.9f) + tangent * (45.f + closing * .7f)) *
                                    danger * danger * avoidWeight * (horizon == 0.f ? 1.f : .65f);
                }
            }
        }
    }
    return limit(acceleration, c.species == Species::Medusa ? 28.f : 260.f);
}
void Simulation::constrain(Creature &c) const {
    // Boneless Octopus compresses softly when squeezing through rocky crevices in The Kraken's Lair!
    float effRad = (biome == 3 && c.species == Species::Octopus) ? bodyRadius(c) * .72f : bodyRadius(c);
    for (int pass = 0; pass < 8; pass++) {
        V2 normal;
        float dist = clearanceUpTo(bodyCentre(c), &normal, c.depth, effRad + 2.f);
        float gap = dist - effRad - 1;
        // Glass shrimp legs extend ~7.5*s below c.p.y, whereas bodyRadius (15*s) is horizontal half-length.
        if (biome == 6 && c.species == Species::Shrimp && normal.x == 0.f && normal.y == -1.f)
            gap = dist - 7.5f * creatureScale(c);
        // In Whale Fall, shrimp use the exact 3D whaleBones SDF below instead of the 2D braincase sphere,
        // while keeping tank walls, ceiling, and seabed clearance enforced here.
        if (biome == 6 && c.species == Species::Shrimp && !whaleBones.empty() &&
            normal.x != 0.f && normal.y != 1.f && c.p.x > 22.f + effRad && c.p.x < width - 22.f - effRad &&
            c.p.y > 30.f + effRad && c.p.y < surfaceFloor(c.p.x, c.depth) - 7.5f * creatureScale(c))
            break;
        if (gap >= 0)
            break;
        c.p += normal * (-gap + .02f);
        float inward = dot(c.v, normal);
        if (inward < 0)
            c.v += normal * (-inward * 1.06f);
    }
    // Keep Whale Fall squid head, mantle and fins strictly clear of solid 3D bones.
    if (biome == 6 && (c.species == Species::Squid || c.species == Species::Snook) && !whaleBones.empty()) {
        float phys = physicalScale(c), s = creatureScale(c);
        float margin = std::max(bodyRadius(c), 24.f * phys) + 16.f;
        float poseY = clamp(-(c.squidBackward ? -1.f : 1.f) * c.zFacing, -.56f, .56f);
        float poseX = std::sqrt(std::max(0.f, 1.f - poseY * poseY));
        for (int pass = 0; pass < 6; ++pass) {
            float worstGap = 1e9f;
            V2 worstPt{};
            float worstZ = 0.f;
            float zBase = whaleZ(c.depth);
            for (float bx : {12.f, -18.f, -44.f}) {
                V2 pt = c.p + rotate({bx * poseX * s, 0.f}, c.angle);
                float ptZ = zBase - bx * poseY * phys;
                float g = whaleBones.distance(pt, ptZ) - margin;
                if (g < worstGap) {
                    worstGap = g;
                    worstPt = pt;
                    worstZ = ptZ;
                }
            }
            if (worstGap >= 0.f)
                break;
            V3 n = whaleBones.normal(worstPt, worstZ);
            float push = -worstGap + .5f;
            c.p += V2{n.x, n.y} * push;
            c.depth = clamp(c.depth + (n.z * push) / 430.f, -.56f, .90f);
            c.projection = whaleSquidScale(c.depth);
            s = creatureScale(c);
            float inward = c.v.x * n.x + c.v.y * n.y + (c.depthVel * 430.f) * n.z;
            if (inward < 0.f) {
                c.v += V2{n.x, n.y} * (-inward * 1.05f);
                c.depthVel -= (n.z * inward * 1.05f) / 430.f;
            }
        }
    }
    if (biome == 6 && c.species == Species::Snook && !whaleBones.empty()) {
        float margin = bodyRadius(c) + 12.f;
        for (int pass = 0; pass < 4; ++pass) {
            float cz = whaleZ(c.depth);
            float g = whaleBones.distance(c.p, cz) - margin;
            if (g >= 0.f)
                break;
            V3 n = whaleBones.normal(c.p, cz);
            float push = -g + .5f;
            c.p += V2{n.x, n.y} * push;
            c.depth = clamp(c.depth + clamp(n.z * push, -1.6f, 1.6f) / 430.f, .06f, .94f);
            c.projection = whaleSwimmerScale(c.depth);
            float inward = c.v.x * n.x + c.v.y * n.y;
            if (inward < 0.f)
                c.v += V2{n.x, n.y} * (-inward * 1.05f);
        }
    }
    // Keep Whale Fall glass shrimp cleanly outside solid 3D skull, jaw, flipper, and rib bones.
    if (biome == 6 && c.species == Species::Shrimp && !whaleBones.empty()) {
        float s = creatureScale(c);
        float margin = 10.f * s;
        if (c.bonePatch >= 0 && c.bonePatch < int(bonePatches.size())) {
            if (!c.swimming) {
                margin = -1.f;
            } else {
                const auto &patch = bonePatches[size_t(c.bonePatch)];
                float dPatch = length(patch.p - c.p);
                float dzPatch = std::abs(whaleZ(c.depth) - patch.z);
                float approach = clamp((std::max(dPatch, dzPatch) - 20.f) / 28.f);
                margin = 10.f * s * approach;
            }
        }
        float totalDz = 0.f;
        for (int pass = 0; pass < 6; ++pass) {
            float cz = whaleZ(c.depth);
            float g = whaleBones.distance(c.p, cz) - margin;
            if (g >= 0.f)
                break;
            V3 n = whaleBones.normal(c.p, cz);
            float push = -g + .4f;
            // Cap single-tick Z correction so depth and perspective scale never visibly pop;
            // redirect any remaining penetration out along the screen-space normal.
            float wantDz = n.z * push;
            float remZ = std::max(0.f, 1.5f - std::abs(totalDz));
            float dz = clamp(wantDz, -remZ, remZ);
            totalDz += dz;
            V2 xyN{n.x, n.y};
            float xyLen = length(xyN);
            float xyPush = xyLen > .08f ? std::max(0.f, push - std::abs(dz) * std::abs(n.z)) : 0.f;
            if (xyLen > .08f)
                c.p += (xyN / xyLen) * (xyPush / xyLen > push * 1.4f ? push * 1.4f : xyPush / xyLen);
            else
                c.p.y -= push;
            c.depth = clamp(c.depth + dz / 430.f, .06f, .96f);
            c.projection = whaleShrimpScale(c.depth);
            float floorY = surfaceFloor(c.p.x, c.depth) - 7.5f * creatureScale(c);
            c.p.x = clamp(c.p.x, 22.f + effRad, width - 22.f - effRad);
            c.p.y = clamp(c.p.y, surfaceCeiling(c.p.x) + effRad, floorY);
            float inward = c.v.x * n.x + c.v.y * n.y + (c.depthVel * 430.f) * n.z;
            if (inward < 0.f) {
                c.v += V2{n.x, n.y} * (-inward * 1.05f);
                c.depthVel -= (n.z * inward * 1.05f) / 430.f;
            }
        }
    }
}
const CreatureGroup *Simulation::findGroup(uint32_t groupId) const {
    for (const auto &g : groups)
        if (g.id == groupId)
            return &g;
    return nullptr;
}
CreatureGroup *Simulation::findGroup(uint32_t groupId) {
    for (auto &g : groups)
        if (g.id == groupId)
            return &g;
    return nullptr;
}
int Simulation::groupMemberCount(uint32_t groupId) const {
    if (biome == silverTide)
        return findGroup(groupId) ? int(sardines.size()) : 0;
    int n = 0;
    for (const auto &c : creatures)
        if (c.groupId == groupId)
            n++;
    return n;
}
uint32_t Simulation::addGroup(Species s, int count, int colorSlot, float sizeGuide, SchoolingProfile schooling) {
    if (isDirected3dBiome(biome) || biome == silverTide || s == Species::Sardine || int(groups.size()) >= maxGroups)
        return 0;
    const auto &spec = speciesSpec(s);
    int headroom = maxCreatures - int(creatures.size());
    if (headroom < spec.minCount)
        return 0;
    int targetCount = count < 0 ? spec.defaultCount : count;
    targetCount = std::clamp(targetCount, spec.minCount, std::min(spec.maxCount, headroom));
    int slot = colorSlot < 0 ? spec.defaultColorSlot : std::clamp(colorSlot, 0, paletteSwatchCount - 1);
    float guide = clamp(sizeGuide, spec.minSize, spec.maxSize);
    SchoolingProfile profile = spec.supportsSchooling ? schooling : SchoolingProfile::Natural;
    CreatureGroup g{nextGroupId++, s, targetCount, slot, guide, profile};
    groups.push_back(g);
    const CreatureGroup &ref = groups.back();
    for (int i = 0; i < ref.count; i++) {
        Creature c;
        spawn(c, s, nextCreatureId++, true, &ref);
        creatures.push_back(std::move(c));
    }
    updateStats();
    return ref.id;
}
bool Simulation::removeGroup(uint32_t groupId) {
    if (biome == silverTide)
        return false;
    auto it = std::find_if(groups.begin(), groups.end(),
                           [&](const CreatureGroup &g) { return g.id == groupId; });
    if (it == groups.end())
        return false;
    groups.erase(it);
    std::erase_if(creatures, [&](const Creature &c) { return c.groupId == groupId; });
    updateStats();
    return true;
}
void Simulation::updateGroupCount(uint32_t groupId, int newCount) {
    auto *g = findGroup(groupId);
    if (!g)
        return;
    const auto &spec = speciesSpec(g->species);
    if (g->species == Species::Sardine) {
        g->count = std::clamp(newCount, spec.minCount, spec.maxCount);
        resizeSchool(g->count);
        updateStats();
        return;
    }
    int current = groupMemberCount(groupId);
    int headroom = maxCreatures - int(creatures.size()) + current;
    int target = std::clamp(newCount, spec.minCount, std::min(spec.maxCount, std::max(spec.minCount, headroom)));
    g->count = target;
    if (target > current) {
        V2 centre{};
        int live = 0;
        for (const auto &c : creatures)
            if (c.groupId == groupId && c.cooldown <= 0) {
                centre += c.p;
                live++;
            }
        if (live > 0)
            centre *= 1.f / live;
        for (int i = current; i < target; i++) {
            Creature c;
            spawn(c, g->species, nextCreatureId++, true, g);
            if (live > 0 && g->species == Species::Shoal) {
                uint32_t h = hash(c.id * 97 + seed);
                c.p = centre + V2{(random01(h) - .5f) * 140, (random01(h + 1) - .5f) * 90};
                constrain(c);
                c.trail.fill(c.p);
            }
            creatures.push_back(std::move(c));
        }
    } else if (target < current) {
        int drop = current - target;
        for (int i = int(creatures.size()) - 1; i >= 0 && drop > 0; i--)
            if (creatures[size_t(i)].groupId == groupId) {
                creatures.erase(creatures.begin() + i);
                drop--;
            }
    }
    updateStats();
}
void Simulation::updateGroupSize(uint32_t groupId, float newSizeGuide) {
    auto *g = findGroup(groupId);
    if (!g)
        return;
    const auto &spec = speciesSpec(g->species);
    g->sizeGuide = clamp(newSizeGuide, spec.minSize, spec.maxSize);
    for (auto &c : creatures) {
        if (c.groupId != groupId)
            continue;
        float oldScale = creatureScale(c);
        c.size = std::max(.25f, c.baseSize * g->sizeGuide);
        float newScale = creatureScale(c);
        if (c.species == Species::Medusa && oldScale > .01f) {
            float ratio = newScale / oldScale;
            for (auto &arm : c.filaments)
                arm.length *= ratio;
            for (auto &arm : c.oralArms)
                arm.length *= ratio;
        }
        if ((c.species == Species::Squid || c.species == Species::Octopus) && oldScale > .01f) {
            float ratio = newScale / oldScale;
            for (auto &arm : c.arms)
                arm.length *= ratio;
        }
        constrain(c);
    }
}
void Simulation::updateGroupColor(uint32_t groupId, int colorSlot) {
    if (auto *g = findGroup(groupId))
        g->colorSlot = std::clamp(colorSlot, 0, paletteSwatchCount - 1);
}
void Simulation::updateGroupFishModel(uint32_t groupId, FishModel model) {
    if (auto *g = findGroup(groupId); g && g->species == Species::Shoal && size_t(model) < fishModelKeys.size())
        g->fishModel = model;
}
void Simulation::updateGroupSchooling(uint32_t groupId, SchoolingProfile schooling) {
    if (auto *g = findGroup(groupId))
        if (speciesSpec(g->species).supportsSchooling)
            g->schooling = schooling;
}
void Simulation::updateGroupDepth(uint32_t groupId, DepthPreference preference) {
    auto *group = findGroup(groupId);
    if (!group || !supportsDepthPreference(biome, group->species) || size_t(preference) >= depthKeys.size() ||
        group->depthPreference == preference)
        return;
    group->depthPreference = preference;
    // Retarget through the existing locomotion, keeping every pose and velocity.
    for (auto &c : creatures) {
        if (c.groupId != groupId)
            continue;
        if (c.species == Species::Medusa || (biome == 6 && c.species == Species::Squid))
            c.depthHold = 0;
        if (c.species == Species::Shrimp) {
            if (biome == 2) {
                uint32_t bSeed = aiSeed();
                uint32_t salt = hash(c.id * 43u + uint32_t(time * 7.f) + bSeed);
                c.depthStage = spireShrimpZoneForPref(c.id, preference, salt);
                c.depthTarget = spireShrimpTargetDepth(c.depthStage, c.id, bSeed ^ salt);
                if (c.swimming)
                    c.locomotionClock = 99.f;
            }
            if (!c.swimming) {
                if (c.bonePatch >= 0 && c.bonePatch < int(bonePatches.size())) {
                    bonePatches[size_t(c.bonePatch)].occupant = 0;
                    c.bonePatch = -1;
                }
                c.rest = std::min(c.rest, 1.5f * random01(c.id * 257u));
            }
        }
    }
}
void Simulation::loadGroups(const std::vector<CreatureGroup> &newGroups) {
    groups.clear();
    creatures.clear();
    for (auto &patch : bonePatches) {
        patch.occupant = 0;
        patch.cooldown = 0.f;
    }
    nextGroupId = 1;
    nextCreatureId = 1;
    previous.clear();
    sardines.clear();
    nextSchool.clear();
    shark = {};
    if (isDirected3dBiome(biome)) {
        stats = {};
        return;
    }
    if (biome == silverTide) {
        auto it = std::find_if(newGroups.begin(), newGroups.end(),
                               [](const auto &g) { return g.species == Species::Sardine; });
        auto g = it == newGroups.end() ? defaultBiomeGroups(biome).front() : *it;
        g.id = nextGroupId++;
        g.fishModel = FishModel::Lantern;
        g.depthPreference = DepthPreference::Natural;
        groups.push_back(g);
        updateGroupSize(g.id, g.sizeGuide);
        updateGroupColor(g.id, g.colorSlot);
        updateGroupCount(g.id, g.count);
        return;
    }
    // Group loading reuses IDs, so a replacement cannot inherit an active reach.
    if (biome == 3) {
        dens = {};
        placeDens();
    }
    for (const auto &src : newGroups) {
        if (src.species == Species::Sardine)
            continue;
        if (int(groups.size()) >= maxGroups)
            break;
        const auto &spec = speciesSpec(src.species);
        int headroom = maxCreatures - int(creatures.size());
        if (headroom < spec.minCount)
            break;
        int count = std::clamp(src.count, spec.minCount, std::min(spec.maxCount, headroom));
        int slot = std::clamp(src.colorSlot, 0, paletteSwatchCount - 1);
        float guide = clamp(src.sizeGuide, spec.minSize, spec.maxSize);
        SchoolingProfile profile = spec.supportsSchooling ? src.schooling : SchoolingProfile::Natural;
        groups.push_back({nextGroupId++, src.species, count, slot, guide, profile});
        updateGroupFishModel(groups.back().id, src.fishModel);
        updateGroupDepth(groups.back().id, src.depthPreference);
        const auto &group = groups.back();
        for (int i = 0; i < group.count; i++) {
            Creature c;
            spawn(c, group.species, nextCreatureId++, false, &group);
            creatures.push_back(std::move(c));
        }
    }
    updateStats();
}
void Simulation::spawn(Creature &c, Species s, uint32_t id, bool hatch, const CreatureGroup *group) {
    c = {};
    c.species = s;
    c.id = id;
    c.groupId = group ? group->id : 0;
    const uint32_t bSeed = aiSeed();
    uint32_t h = hash(id + bSeed * 17 + uint32_t(stats.hatches) * 713);
    auto r = [&]() {
        h = hash(h);
        return random01(h);
    };
    c.p = {width * (.06f + r() * .88f), 180 + r() * 700};
    if (s == Species::Shoal) {
        int school = group ? int((group->id * 2 + id) % 6) : int(id % 6);
        V2 centre{190.f + school * 284.f, 280.f + float(school % 3) * 220};
        c.p = centre + V2{(r() - .5f) * 330, (r() - .5f) * 220};
        c.p.x *= width / worldW;
    }
    c.depth = .3f + r() * .7f;
    if (supportsDepthPreference(biome, s)) {
        if (s == Species::Medusa)
            startBellDepth(c, bSeed);
        if (deepFish(s))
            startFishDepth(c, bSeed, biome);
        if (biome == 2 && s == Species::Shrimp)
            startSpireShrimpDepth(c, bSeed, group ? group->depthPreference : DepthPreference::Natural);
        if (biome == 6 && s == Species::Shrimp)
            startWhaleShrimpDepth(c, bSeed);
        if (biome == 2 && s == Species::Squid)
            startSpireSquidDepth(c, bSeed);
        if (biome == 6 && s == Species::Squid)
            startWhaleSquidDepth(c, bSeed);
    }
    if (biome == 7 && s == Species::Shoal) {
        c.depth = .41f + .38f * r();
        float x = id % 2 ? .32f : .70f;
        c.p = {width * (x + (r() - .5f) * .28f), 375.f + (id % 3) * 155.f + 155.f * r()};
    }
    if (biome == 6 && s == Species::Shoal) {
        // Place the chest school inside the hollow ribcage and the rear school
        // through the gaps behind the skeleton, keeping the foreground sparser.
        unsigned slot = (id - 1u) % 5u;
        float ws = whaleScale(width);
        if (slot < 2u) {
            c.p = {width * .5f + (r() * 310.f - 78.f) * ws, whaleBed - (235.f - 150.f * r()) * ws};
        } else if (slot < 4u) {
            c.p = {width * (.12f + .76f * r()),
                   mix(260.f, surfaceFloor(width * .5f, c.depth) - 65.f, .28f + .64f * r())};
        }
    }
    if (biome == 0 && s == Species::Shrimp) {
        c.depth = .26f + r() * .66f;
        c.p.x = width * (.14f + r() * .72f);
    }
    if (biome == 2 && s == Species::Shrimp) {
        // Disperse vent shrimp across the volcanic formations matching their depth preference.
        DepthPreference pref = group ? group->depthPreference : DepthPreference::Natural;
        c.depthStage = spireShrimpZoneForPref(c.id, pref);
        c.depth = c.depthTarget = spireShrimpTargetDepth(c.depthStage, c.id, bSeed);
        const Chimney *mainCh = nullptr;
        for (const auto &ch : chimneys)
            if (!ch.background) {
                mainCh = &ch;
                break;
            }
        float H = mainCh ? mainCh->height : 460.f;
        if (c.depthStage == 0) {
            float cx = mainCh ? mainCh->base.x : width * .72f;
            float minX = clamp(cx - 265.f, 60.f, width - 160.f);
            float maxX = clamp(cx + 275.f, minX + 80.f, width - 115.f);
            if (mainCh && mainCh->ventCount > 0 && r() < .62f) {
                const auto &v = mainCh->vents[size_t(hash(c.id * 73u + bSeed) % uint32_t(mainCh->ventCount))];
                c.p.x = clamp(v.p.x + (r() - .5f) * 145.f, minX, maxX);
            } else {
                c.p.x = mix(minX, maxX, r());
            }
        } else {
            // Distant spire formations: sit in front of rockBg (< 0.30) and behind lower mist/smoke/massif.
            float seedF = float(seed % 1024u);
            float s0 = std::sin(seedF * .73f + 1.1f);
            float s1 = std::cos(seedF * .51f + 2.4f);
            const float bedY = 1095.f;
            V2 pt3{};
            if (c.depthStage == 1) {
                float bx = width * (.205f + .030f * s0);
                if (r() < .64f) {
                    float h = .18f + .68f * r();
                    pt3 = {bx + 22.f + 22.f * h + (r() - .5f) * mix(88.f, 34.f, h), bedY - H * (.12f + .54f * h)};
                } else {
                    pt3 = {bx + mix(-205.f, -45.f, r()), bedY - H * (.14f + .18f * r())};
                }
            } else if (c.depthStage == 2) {
                float bx = width * (.535f + .035f * s1);
                if (r() < .62f) {
                    float h = .16f + .76f * r();
                    pt3 = {bx - 18.f - 18.f * h + (r() - .5f) * mix(64.f, 24.f, h), bedY - H * (.08f + .33f * h)};
                } else {
                    pt3 = {bx + mix(24.f, 108.f, r()), bedY - H * (.09f + .16f * r())};
                }
            } else {
                float bx = width * (.705f - .020f * s0);
                pt3 = {bx + mix(-155.f, -68.f, r()), bedY - H * (.12f + .16f * r())};
            }
            float sc = spireEyeZ / (spireEyeZ + spireShrimpZ(c));
            c.p = {clamp(width * .5f + (pt3.x - width * .5f) * sc, 60.f, width - 115.f),
                   clamp(worldH * .5f + (pt3.y - worldH * .5f) * sc, 160.f, worldH - 95.f)};
        }
    }
    if (biome == 6 && s == Species::Shrimp) {
        c.siltCooldown = 4.f * random01(c.id * 49u + seed);
        unsigned band = (id - 1u) % 3u;
        if (band == 1u) {
            // Inside the chest and along the lower rib/spine floor, clear of the braincase.
            c.p.x = clamp(width * .5f + (-45.f + r() * 485.f) * whaleScale(width), width * .12f, width * .88f);
        } else {
            c.p.x = width * (.12f + r() * .76f);
        }
    }
    // A broad distribution, with juveniles and occasional large adults.
    float sizeRange = biome == 7 && s == Species::Shoal ? 1.54f : 1.35f;
    c.baseSize = (.5f + std::pow(r(), 1.55f) * sizeRange) * (.8f + .2f * c.depth);
    if (s == Species::Medusa)
        c.baseSize = .85f + r() * 1.05f;
    if (s == Species::Hunter)
        c.baseSize = .8f + r() * .65f;
    if (s == Species::Shrimp)
        c.baseSize = (.48f + std::pow(r(), 1.45f) * .62f) * (.85f + .15f * c.depth);
    if (s == Species::Squid)
        c.baseSize = .82f + r() * .30f;
    if (s == Species::Octopus) {
        // Give the two residents distinct builds, independent of the group
        // size slider and the perspective scaling used during dives.
        c.baseSize = biome == 3 ? (lairExplorer(id) ? .995f : 1.145f) + r() * .04f : .92f + r() * .34f;
    }
    if (s == Species::Angelfish)
        c.baseSize = 1.05f + r() * .30f;
    if (s == Species::Lyretail)
        c.baseSize = 1.02f + r() * .28f;
    if (s == Species::Eel)
        c.baseSize = .77f + .28f * r();
    if (s == Species::Snook)
        c.baseSize = .90f + .24f * r();
    c.size = std::max(.25f, c.baseSize * (group ? group->sizeGuide : 1.f));
    // Apply placement after sampling physical size, before choosing a perch,
    // destination or filament roots. Live edits take the gradual path instead.
    if (supportsDepthPreference(biome, s)) {
        if (s == Species::Shrimp && biome != 6 && biome != 2)
            c.depthTarget = c.depth;
        if (!(s == Species::Shrimp && biome == 2))
            placeAtDepth(c, group ? group->depthPreference : DepthPreference::Natural, biome, time);
    }
    if (biome == 2 && s == Species::Shrimp)
        c.projection = spireShrimpScale(c.depth);
    c.phase = r() * 2 * pi;
    c.angle = r() * 2 * pi;
    c.energy = .6f + r() * .4f;
    c.rest = 3 + r() * 9;
    c.locomotionClock = .3f + r() * 2;
    c.desiredSpeed = 17 + r() * 20;
    c.turnAngle = c.angle;
    c.swimming = s == Species::Shrimp && (biome == 2 ? r() > .68f : r() > .55f);
    if (s == Species::Shrimp) {
        float fl = surfaceFloor(c.p.x, c.depth);
        float cl = surfaceCeiling(c.p.x) + 45.f;
        if (biome == 2) {
            float legH = 7.5f * creatureScale(c);
            float mY = massifSurface(c.p.x);
            if (c.depthStage == 0) {
                float safeBot = std::max(cl, floor(c.p.x) - std::max(bodyRadius(c) + 26.f, 58.f));
                if (!c.swimming) {
                    if (r() < .65f || mY >= safeBot - 16.f)
                        c.p.y = clamp(mY - legH, cl, safeBot);
                    else
                        c.p.y = clamp(mY + 18.f + r() * 72.f, cl, safeBot);
                } else {
                    c.p.y = clamp(mY - 26.f - r() * 82.f, cl, safeBot);
                }
            } else {
                // Distant spire shrimp already projected their Y onto the distant rock formation;
                // keep them clear above massifSurface (if overlapping its skirt) and the bottom edge.
                float safeBot = std::max(cl, std::min(mY, floor(c.p.x)) - std::max(bodyRadius(c) + 24.f, 52.f));
                c.p.y = clamp(c.p.y - (c.swimming ? 18.f + r() * 44.f : 0.f), cl, safeBot);
            }
        } else if (biome == 6 && !c.swimming)
            c.p.y = clamp(fl - 7.5f * creatureScale(c), cl, std::max(cl, fl - 4.f));
        else
            c.p.y = clamp(fl - (c.swimming ? 100 + r() * 240 : 22 + bodyRadius(c)), cl, std::max(cl, fl - 22.f));
        if (biome == 6 && !whaleBones.empty() && whaleBones.distance(c.p, whaleZ(c.depth)) < 14.f * creatureScale(c)) {
            constrain(c);
            c.swimming = true;
        }
        c.locomotionClock = 0;
    }
    {
        float destX = width * (.09f + r() * .82f);
        float top = surfaceCeiling(destX) + 60.f;
        float bot = surfaceFloor(destX, c.depth) - 60.f;
        if (biome == 2 && s == Species::Shrimp) {
            if (c.depthStage == 0) {
                const Chimney *mainCh = nullptr;
                for (const auto &ch : chimneys)
                    if (!ch.background) {
                        mainCh = &ch;
                        break;
                    }
                float cx = mainCh ? mainCh->base.x : width * .72f;
                float minX = clamp(cx - 265.f, 60.f, width - 160.f);
                float maxX = clamp(cx + 270.f, minX + 80.f, width - 115.f);
                destX = mix(minX, maxX, r());
                float safeBot = std::max(top, floor(destX) - std::max(bodyRadius(c) + 26.f, 58.f));
                c.destination = {destX, clamp(massifSurface(destX) - 24.f - r() * 72.f, top, safeBot)};
            } else {
                float dx = clamp(c.p.x + (r() - .5f) * 90.f, 60.f, width - 115.f);
                float safeBot = std::max(top, std::min(massifSurface(dx), floor(dx)) -
                                                  std::max(bodyRadius(c) + 24.f, 52.f));
                c.destination = {dx, clamp(c.p.y + (r() - .5f) * 60.f, top, safeBot)};
            }
        } else {
            c.destination = {destX, bot > top ? clamp(180 + r() * 680, top, bot) : (top + bot) * .5f};
        }
        if (biome == 6 && s == Species::Shrimp && !whaleBones.empty() &&
            whaleBones.distance(c.destination, whaleZ(c.depth)) < 16.f)
            c.destination.y = std::max(top, c.destination.y - 140.f);
    }
    if (s == Species::Shrimp && !c.swimming)
        c.destination = c.p;
    if (s == Species::Shrimp) {
        V2 direction = c.destination - c.p;
        c.angle = c.swimming ? std::atan2(direction.y, direction.x) : (std::cos(c.angle) < 0 ? pi : 0);
    }
    if (s == Species::Medusa) {
        c.angle = (r() - .5f) * 1.3f;
        c.bodyYaw = r() * 2 * pi;
        c.yawVelocity = 0;
    }
    if (s == Species::Snook) {
        float top = surfaceCeiling(c.p.x) + 115.f;
        float bot = surfaceFloor(c.p.x, c.depth) - 125.f;
        if (biome == 7)
            bot = std::min(bot, mangroveBed(c.p.x, c.depth) - 110.f);
        c.p.y = bot > top ? clamp(c.p.y, top, bot) : (top + bot) * .5f;
        c.facingLeft = (id & 1u) != 0u;
        c.angle = c.facingLeft ? pi : 0.f;
        c.bodyYaw = c.turnStartYaw = c.facingLeft ? pi : 0.f;
        c.turnAngle = c.bodyYaw;
        c.turnDuration = 1.18f;
        c.turnElapsed = c.turnDuration;
        c.yawVelocity = 0.f;
        c.bodyPitch = 0.f;
        c.snookBank = 0.f;
        c.swimDrive = .42f;
        c.v = {c.facingLeft ? -46.f : 46.f, 0.f};
        c.destination = {c.facingLeft ? width * .22f : width * .78f, c.p.y};
        if (biome == 6 && !whaleBones.empty())
            constrain(c);
    }
    if (s == Species::Hunter) {
        c.locomotionClock = 0;
        c.turnElapsed = 0;
        c.bodyYaw = 0;
        V2 openDir = c.destination - c.p;
        if (length(openDir) > 20)
            c.angle = std::atan2(openDir.y, openDir.x);
    }
    c.v = rotate({s == Species::Shoal ? 32.f : s == Species::Hunter ? 24.f : 5.f, 0},
                 s == Species::Medusa ? c.angle - pi * .5f : c.angle);
    if (s == Species::Shrimp && !c.swimming)
        c.v = {};
    if (s == Species::Shoal || s == Species::Shrimp) {
        c.facingLeft = std::cos(c.angle) < 0;
        c.bodyYaw = c.turnStartYaw = c.facingLeft ? pi : 0.f;
        c.bodyPitch = std::atan2(c.v.y * (c.facingLeft ? -1.f : 1.f), std::abs(c.v.x) + 12);
        if (s == Species::Shrimp) {
            c.bodyPitch = clamp(c.bodyPitch, -.65f, .65f);
            if (biome == 2 && !c.swimming && c.depthStage == 0) {
                float mY = massifSurface(c.p.x);
                if (std::abs(c.p.y - (mY - 7.5f * creatureScale(c))) < 24.f) {
                    float mSlope = (massifSurface(c.p.x + 4.f) - massifSurface(c.p.x - 4.f)) / 8.f;
                    c.bodyPitch = clamp(std::atan(mSlope), -.52f, .52f);
                    c.angle = c.bodyPitch + (c.facingLeft ? pi : 0.f);
                }
            }
        }
    }
    if (s == Species::Shoal) {
        c.turnDuration = .32f;
        c.swimDrive = .4f;
    }
    if (s == Species::Shrimp) {
        c.turnDuration = .42f + .1f * random01(c.id * 257);
        c.turnElapsed = c.turnDuration;
        c.swimDrive = c.swimming ? .25f : 0.f;
        c.finWavePhase = c.phase;
    }
    if (s == Species::Angelfish || s == Species::Lyretail) {
        c.finWavePhase = c.phase;
        c.swimDrive = .22f;
        c.depth = .44f + r() * .44f;
        // Stratify initial horizontal placement across the full tank width so showcase reef fish
        // immediately grace both wings as well as the centre on wide and ultrawide monitors.
        float px;
        if (group && group->count > 1) {
            int slot = int(id % uint32_t(group->count));
            float u = (float(slot) + .18f + r() * .64f) / float(group->count);
            px = width * clamp(.06f + u * .88f, .06f, .94f);
        } else {
            px = width * (.08f + r() * .84f);
        }
        float top = surfaceCeiling(px) + 65.f;
        float bot = surfaceFloor(px, c.depth) - 70.f;
        c.p = {px, bot > top ? mix(top, bot, .18f + r() * .66f) : (top + bot) * .5f};
        // Start with a nearby patrol or gentle cruise rather than pulling all wing-spawned fish
        // simultaneously into the centre of an ultrawide screen.
        float initSpan = (220.f + r() * 440.f) * std::max(1.f, width / worldW);
        float initDir = px < width * .14f ? 1.f : (px > width * .86f ? -1.f : (r() > .5f ? 1.f : -1.f));
        float dx = clamp(px + initDir * initSpan, width * .05f, width * .95f);
        float dTop = surfaceCeiling(dx) + 72.f;
        float dBot = surfaceFloor(dx, c.depth) - (s == Species::Angelfish ? 78.f : 95.f);
        c.destination = {dx, dBot > dTop ? mix(dTop, dBot, .16f + r() * .68f) : (dTop + dBot) * .5f};
        c.facingLeft = (c.destination.x - c.p.x) < 0.f;
        c.angle = c.facingLeft ? pi : 0.f;
        c.bodyPitch = 0.f;
        c.bodyYaw = c.turnStartYaw = c.facingLeft ? pi : 0.f;
        c.turnDuration = s == Species::Angelfish ? (.64f + .14f * r()) : (.56f + .14f * r());
        c.turnElapsed = c.turnDuration;
        c.swimming = true;
        float initDist = length(c.destination - c.p);
        c.locomotionClock = clamp(initDist / (s == Species::Angelfish ? 32.f : 44.f) + 1.5f, 4.5f, 18.f);
        c.v = {c.facingLeft ? -28.f : 28.f, (r() - .5f) * 6.f};
    }
    c.age = hatch ? 0 : 100;
    if (biome == 6 && !hatch)
        c.whaleGlow = whaleGlowTarget(c, time, seed);
    if (s == Species::Eel)
        spawnEel(c);
    constrain(c);
    c.trail.fill(c.p);
    if (s == Species::Medusa) {
        c.stroke = medusaStroke(c.phase).contraction;
        updateFilaments(c, 1 / 60.f, true);
    }
    if (s == Species::Squid) {
        if (biome != 6 && biome != 2)
            c.depth = .46f + r() * .38f;
        float xSpan = biome == 2 ? .56f : .76f;
        c.p = {width * (.12f + r() * xSpan), 200 + r() * 440};
        c.facingLeft = r() > .5f;
        c.angle = c.facingLeft ? (pi - .24f) : .24f;
        c.mantleAngle = c.angle;
        c.cephMode = r() > .38f ? CephMode::BiDirCruise : CephMode::FinHover;
        c.modeTimer = 3.8f + r() * 4.2f;
        c.wavePhase = r() * 2 * pi;
        c.finWavePhase = r() * 2 * pi;
        c.skinPlayTimer = 6.f + r() * 9.f;
        c.skinPlaySlot = int(hash(id * 59u + bSeed) % 6u);
        c.chromaRippleDir = (id & 1u) ? 1.f : -1.f;
        c.chromaCooldown = 0.f;
        c.partnerId = 0;
        c.jetPuffFired = false;
        c.squidBackward = true;
        c.squidYaw = 0.f;
        c.squidYawVel = 0.f;
        c.squidRoll = (std::cos(c.angle) >= 0.f) ? 0.f : pi;
        c.squidTurnDir = (id & 1u) ? 1.f : -1.f;
        c.squidYawTurning = false;
        c.squidLoopTurn = false;
        c.turnElapsed = c.turnDuration = .92f;
        c.angularVelocity = 0.f;
        c.squidSteerDir = rotate({-1.f, 0.f}, c.angle);
        c.v = rotate({-22.f, 0}, c.angle);
        constrain(c);
        c.trail.fill(c.p);
        updateCephalopodArms(c, 1 / 60.f, true);
    }
    if (s == Species::Octopus) {
        c.depth = .62f + r() * .32f;
        c.depthTarget = c.depth;
        c.depthVel = 0.f;
        c.zFacing = 0.f;
        c.depthStage = 0;
        float ox = width * (.20f + r() * .56f);
        float fl = surfaceFloor(ox, c.depth);
        c.p = {ox, std::max(surfaceCeiling(ox) + 90.f, fl - bodyRadius(c) - 14.f)};
        if (biome == 3) {
            // In The Kraken's Lair, drop each Octopus into an unscripted, organic starting situation
            // (crawling a random boulder, camouflaged on a ledge, peeking from midground, or cruising)
            // on opposite sides of the cavern so every launch feels genuinely alive — never a set piece!
            uint32_t octoHash = hash(c.id * 2654435761u ^ bSeed * 1013904223u);
            bool startRight = ((id + (bSeed & 1u)) % 2u) == 0u;
            int role = int((hash(octoHash + 8) + id * 3u) % 5u);
            // Neighbouring IDs have complementary preferences, with the
            // exploratory individual and starting side varying by seed.
            bool ascend = lairExplorer(id) && random01(octoHash + 46) < .6f;
            if (ascend)
                role = 4;
            else if (!lairExplorer(id) && (role == 2 || role == 4))
                role = random01(octoHash + 47) < .5f ? 1 : 3;
            auto sampleRockPt = [&](uint32_t sh, bool rightSide) -> V2 {
                for (int k = 0; k < 10; k++) {
                    float rx = width * (rightSide ? (.54f + random01(sh + uint32_t(k) * 7u) * .36f)
                                                  : (.10f + random01(sh + uint32_t(k) * 7u) * .36f));
                    float ry = 220.f + random01(sh + uint32_t(k) * 11u + 1u) * 740.f;
                    V2 p{rx, ry};
                    for (int it = 0; it < 3; it++) {
                        float d = grottoSDF(p);
                        p = p - grottoNormal(p) * (d - 28.f);
                        p.x = clamp(p.x, 45.f, width - 45.f);
                        p.y = clamp(p.y, 130.f, worldH - 35.f);
                    }
                    if (grottoSDF(p) >= 18.f && grottoSDF(p) <= 52.f)
                        return p;
                }
                return {width * (rightSide ? .72f : .28f), 860.f};
            };
            if (role == 0) {
                // Already tucked & camouflaged on a random rocky shelf, boulder, or den overhang!
                c.p = sampleRockPt(octoHash + 11u, startRight);
                c.cephMode = CephMode::PerchCamouflage;
                c.modeTimer = 3.5f + std::pow(random01(octoHash + 4), 1.4f) * 18.f;
                c.camoGoal = random01(octoHash + 10) < .72f ? 1.f : 0.f;
                c.camoBlend = c.camoGoal * .85f;
                c.facingLeft = c.p.x > width * .5f;
                c.wallClimbDir = c.facingLeft ? -1 : 1;
                V2 sn = grottoNormal(c.p);
                c.angle = std::atan2(sn.y, sn.x);
                c.mantleAngle = c.angle;
                c.v = {};
            } else if (role == 1) {
                // Deliberately crawling along a random boulder or cliff contour!
                c.p = sampleRockPt(octoHash + 23u, startRight);
                c.facingLeft = random01(octoHash + 3) > .5f;
                c.wallClimbDir = c.facingLeft ? -1 : 1;
                V2 sn = grottoNormal(c.p);
                c.angle = std::atan2(sn.y, sn.x);
                c.mantleAngle = c.angle;
                c.cephMode = CephMode::BenthicWalk;
                c.modeTimer = 3.0f + random01(octoHash + 4) * 10.f;
                c.v = {c.facingLeft ? -14.f : 14.f, 0.f};
            } else if (role == 2) {
                // Already roaming elusively in the midground behind/between the foreground rocks!
                float mx = width * (startRight ? (.56f + random01(octoHash + 1) * .28f)
                                               : (.16f + random01(octoHash + 1) * .28f));
                c.p = {mx, 440.f + random01(octoHash + 2) * 380.f};
                c.depth = .34f;
                c.depthTarget = .34f;
                c.depthStage = 2;
                c.cephMode = CephMode::JetSwim;
                c.destination = {width * (.22f + random01(octoHash + 3) * .56f), 460.f + random01(octoHash + 4) * 380.f};
                c.modeTimer = 5.5f + random01(octoHash + 6) * 11.f;
                V2 d = norm(c.destination - c.p);
                c.angle = std::atan2(d.y, d.x);
                c.mantleAngle = c.angle;
                c.facingLeft = d.x < 0.f;
                c.wallClimbDir = c.facingLeft ? -1 : 1;
                c.v = d * 28.f;
            } else if (role == 3) {
                // Curiously probing out from a rock ledge watching the cavern!
                c.p = sampleRockPt(octoHash + 37u, startRight);
                c.cephMode = CephMode::CuriosityProbe;
                c.modeTimer = 3.0f + random01(octoHash + 4) * 7.f;
                c.facingLeft = c.p.x > width * .5f;
                c.wallClimbDir = c.facingLeft ? -1 : 1;
                V2 sn = grottoNormal(c.p);
                c.angle = std::atan2(sn.y, sn.x);
                c.mantleAngle = c.angle;
                c.v = {};
            } else {
                // Leisurely foreground swim toward a fresh procedural rock perch!
                float sx = startRight ? (.54f + random01(octoHash + 1) * .16f)
                                      : (.30f + random01(octoHash + 1) * .16f);
                c.p = {width * sx, 360.f + random01(octoHash + 2) * 300.f};
                c.destination = ascend ? upperPerch(startRight, bodyRadius(c), octoHash + 41u)
                                       : sampleRockPt(octoHash + 41u, !startRight);
                c.cephMode = CephMode::JetSwim;
                c.modeTimer = 6.f + random01(octoHash + 4) * 6.f;
                V2 d = norm(c.destination - c.p);
                c.angle = std::atan2(d.y, d.x);
                c.mantleAngle = c.angle;
                c.facingLeft = d.x < 0.f;
                c.wallClimbDir = c.facingLeft ? -1 : 1;
                c.v = d * 36.f;
            }
            c.jetPhase = random01(octoHash + 5);
        } else if (biome == 1) {
            // The Subglacial Vault has no seabed: start cruising gracefully through open polar water.
            float minY = vaultCeiling(ox, c.depth) + 120.f;
            float maxY = worldH - 220.f;
            c.p = {ox, mix(minY, maxY, r())};
            c.facingLeft = r() > .5f;
            float dx = clamp(width * (.16f + r() * .68f), 140.f, width - 140.f);
            float dy = mix(vaultCeiling(dx, c.depth) + 120.f, worldH - 220.f, r());
            c.destination = {dx, dy};
            V2 d = norm(c.destination - c.p);
            c.angle = std::atan2(d.y, d.x);
            c.mantleAngle = c.angle;
            c.facingLeft = d.x < 0.f;
            c.cephMode = CephMode::JetSwim;
            c.modeTimer = 6.5f + r() * 5.0f;
            c.jetPhase = r();
            c.v = d * 36.f;
        } else {
            if (biome == 2) {
                float yMassif = massifSurface(ox);
                if (yMassif >= worldH - 24.f)
                    c.p.y = mix(220.f, worldH - 240.f, r());
                else
                    c.p.y = std::max(140.f, yMassif - bodyRadius(c) - 14.f);
            }
            c.facingLeft = r() > .5f;
            c.angle = c.facingLeft ? pi : 0.f;
            c.mantleAngle = -pi * .5f;
            c.cephMode = (biome == 2 && massifSurface(ox) >= worldH - 24.f) ? CephMode::JetSwim
                                                                            : CephMode::BenthicWalk;
            c.modeTimer = 4.0f + r() * 3.0f;
            c.v = {c.facingLeft ? -14.f : 14.f, 0.f};
            if (c.cephMode == CephMode::JetSwim) {
                c.destination = {width * (.18f + r() * .64f), mix(240.f, worldH - 240.f, r())};
                V2 d = norm(c.destination - c.p);
                c.angle = std::atan2(d.y, d.x);
                c.mantleAngle = c.angle;
                c.v = d * 34.f;
            }
        }
        c.camoGoal = r() < .68f ? 1.f : 0.f;
        c.skinPlayTimer = 6.f + r() * 13.f;
        c.skinPlaySlot = int(hash(c.id * 97u + bSeed) % 5u);
        c.gazeTarget = c.p + V2{c.facingLeft ? -140.f : 140.f, -40.f};
        constrain(c);
        c.trail.fill(c.p);
        updateCephalopodArms(c, 1 / 60.f, true);
    }
    if (biome == 3 && s != Species::Octopus) {
        V2 n;
        if (clearance(bodyCentre(c), n, c.depth) < bodyRadius(c) + 18.f) {
            c.p = {width * (.28f + r() * .44f), 220.f + r() * 580.f};
            constrain(c);
            c.trail.fill(c.p);
        }
    }
    if (s == Species::Ribbon || s == Species::Eel) {
        // Start fully extended, with space behind the head for the whole tail.
        float segment = (s == Species::Ribbon ? ribbonSegment : eelSegment) * creatureScale(c);
        V2 back = steerClearDirection(c.p, rotate({-1, 0}, c.angle), bodyRadius(c), c.depth,
                                     segment * (c.trail.size() - 1));
        c.angle = std::atan2(-back.y, -back.x);
        c.v = -back * length(c.v);
        for (size_t i = 1; i < c.trail.size(); ++i)
            c.trail[i] = c.p + back * (segment * i);
    }
}
std::vector<CreatureGroup> Simulation::defaultBiomeGroups(int biomeIndex) {
    int b = std::clamp(biomeIndex, 0, int(biomes.size()) - 1);
    std::vector<std::pair<Species, int>> specList;
    if (isDirected3dBiome(b))
        return {};
    if (b == silverTide)
        specList = {{Species::Sardine, speciesSpec(Species::Sardine).defaultCount}};
    else if (b == 1) {
        // The Subglacial Vault
        specList = {{Species::Shoal, 60}, {Species::Shoal, 60}, {Species::Medusa, 3},
                    {Species::Hunter, 3}, {Species::Shrimp, 14}};
    } else if (b == 2) {
        // The Sulphur Spires: sparse abyssal hydrothermal vents patrolled by a lone Vespera Squid,
        // with small vent shrimp dispersed across both the foreground massif and distant spires.
        specList = {{Species::Shoal, 26}, {Species::Shoal, 22}, {Species::Hunter, 2}, {Species::Squid, 1},
                    {Species::Shrimp, 14}};
    } else if (b == 3) {
        // The Kraken's Lair: Octopus rocky cavern showcase (no jellyfish or shrimp by default).
        specList = {{Species::Shoal, 55}, {Species::Shoal, 55}, {Species::Hunter, 3},
                    {Species::Octopus, 2}};
    } else if (b == 7) {
        specList = {{Species::Shoal, 62}, {Species::Shoal, 42}};
    } else if (b == 6) {
        specList = {{Species::Shoal, 30}, {Species::Shrimp, 12}, {Species::Squid, 2}, {Species::Eel, 2}};
    } else if (b == 5) {
        specList = {{Species::Shoal, 48}, {Species::Shoal, 32}, {Species::Hunter, 2}, {Species::Ribbon, 5}};
    } else if (b == 4) {
        // The Sunlit Reef: lively peaceful tropical fish garden — vibrant shoals plus larger showcase
        // Emperor Angelfish and flowing-tailed Sunburst Lyretails!
        specList = {{Species::Shoal, 55}, {Species::Shoal, 50},
                    {Species::Angelfish, 4}, {Species::Lyretail, 4}};
    } else {
        // Biome 0: The Luminous Deep
        specList = {{Species::Shoal, 48},
                    {Species::Shoal, 32},
                    {Species::Medusa, 9},
                    {Species::Hunter, 3},
                    {Species::Shrimp, 6}};
    }
    std::vector<CreatureGroup> out;
    uint32_t gid = 1;
    int shoalIdx = 0;
    for (auto [sp, cnt] : specList) {
        const auto &spSpec = speciesSpec(sp);
        float sizeGuide = spSpec.defaultSize;
        int slot = spSpec.defaultColorSlot;
        SchoolingProfile profile = SchoolingProfile::Natural;
        if (b == 0) {
            if (sp == Species::Shoal) {
                bool primary = shoalIdx++ == 0;
                slot = primary ? 0 : 4;
                sizeGuide = primary ? .95f : .85f;
                profile = primary ? SchoolingProfile::Ripple : SchoolingProfile::Loose;
            } else if (sp == Species::Medusa) {
                sizeGuide = 1.12f;
            } else if (sp == Species::Hunter) {
                slot = 5;
            } else if (sp == Species::Shrimp) {
                slot = 3;
                sizeGuide = .8f;
            }
        }
        if (b == 1 && sp == Species::Medusa)
            sizeGuide = .82f;
        if (b == 4 && sp == Species::Shoal)
            slot = (shoalIdx++ == 0) ? 0 : 2; // Golden-orange anthias & sunlit yellow-gold reef chromis!
        if (b == 2) {
            if (sp == Species::Shoal) {
                slot = (shoalIdx++ == 0) ? 3 : 0;
                profile = SchoolingProfile::Tight;
            } else if (sp == Species::Squid) {
                slot = 0;
                sizeGuide = 1.20f;
            } else if (sp == Species::Shrimp) {
                slot = 4;
                sizeGuide = .65f;
            }
        }
        if (b == 6) {
            if (sp == Species::Shoal)
                profile = SchoolingProfile::Loose;
            if (sp == Species::Squid)
                sizeGuide = 1.30f;
            if (sp == Species::Eel)
                sizeGuide = .85f;
        }
        if (b == 7) {
            bool silver = shoalIdx++ == 0;
            slot = silver ? 4 : 2;
            sizeGuide = silver ? .91f : .79f;
            profile = silver ? SchoolingProfile::Tight : SchoolingProfile::Natural;
        }
        if (b == 5 && sp == Species::Shoal) {
            bool copper = shoalIdx++ == 0;
            slot = copper ? 0 : 2;
            sizeGuide = copper ? 1.13f : .91f;
            profile = copper ? SchoolingProfile::Tight : SchoolingProfile::Loose;
        }
        out.push_back({gid++, sp, cnt, slot, sizeGuide, profile});
    }
    return out;
}
bool Simulation::isDefaultBiomeRoster(int biomeIndex) const {
    auto def = defaultBiomeGroups(biomeIndex);
    if (groups.size() != def.size())
        return false;
    for (size_t i = 0; i < def.size(); i++) {
        if (groups[i].species != def[i].species || groups[i].count != def[i].count ||
            groups[i].colorSlot != def[i].colorSlot ||
            std::abs(groups[i].sizeGuide - def[i].sizeGuide) > .02f ||
            groups[i].schooling != def[i].schooling || groups[i].fishModel != def[i].fishModel ||
            groups[i].depthPreference != def[i].depthPreference)
            return false;
    }
    return true;
}
void Simulation::reset(uint32_t newSeed) {
    seed = newSeed;
    if (biome == openVoyage)
        journey = voyage::Journey(aiSeed());
    else if (biome == shipwreckBiome)
        wreck = shipwreck::World(aiSeed());
    resetNursery();
    dens = {};
    uint32_t turtleKey = hash(aiSeed() ^ 0x4a91f826u);
    uint32_t sealKey = hash(aiSeed() ^ 0xf2a82227u);
    uint32_t visitorKey = hash(aiSeed() ^ 0x97de2c71u);
    turtle = randomInitialWait(nextTurtle(turtleKey), hash(turtleKey + 17u));
    seal = nextSeal(sealKey);
    seal.age = -mix(15.f, 40.f, random01(sealKey + 17u));
    visitor = randomInitialWait(nextVisitor(visitorKey), hash(visitorKey + 17u));
    time = 0;
    fieldClock = 0;
    stats = {};
    groups.clear();
    creatures.clear();
    previous.clear();
    sardines.clear();
    nextSchool.clear();
    for (auto &patch : bonePatches) {
        patch.occupant = 0;
        patch.cooldown = 0.f;
    }
    nextGroupId = 1;
    nextCreatureId = 1;
    plants.clear();
    backgroundPlants.clear();
    rocks.clear();
    blooms.clear();
    taps.clear();
    inkClouds.clear();
    siphonPuffs.clear();
    sediment.clear();
    sedimentImpulses.clear();
    lastSedimentTime = -100.f;
    stirring = false;
    // Deep-sea benthic garden arranged across the receding 3D seabed:
    // lush gorgonian sea fans, sea pens, tube anemones, and polyp cushions frame
    // the left & right rocky flanks while leaving a wide open central silt basin
    // (ideal for foraging shrimp and future walking benthic crustaceans).
    for (int i = 0; i < 46; i++) {
        uint32_t genome = hash(seed * 137 + i * 931);
        float u = random01(genome + 1);
        float depth = .18f + random01(genome + 4) * .76f;
        bool rightSide = (i & 1) != 0;
        // Flanks widen gently near the back and open into a generous central clearing in front.
        float innerEdge = mix(.34f, .40f, clamp((depth - .18f) / .76f));
        float span = innerEdge - .04f;
        float normX = rightSide ? (1.f - (.04f + random01(genome + 2) * span))
                                : (.04f + random01(genome + 2) * span);
        // A few low polyp cushions & small anemones dot the outer edges of the central basin.
        float tr = random01(genome + 13);
        int type = tr < .30f ? 0 : tr < .60f ? 1 : tr < .80f ? 2 : 3;
        if (i >= 40) {
            type = (i & 1) ? 3 : 2;
            normX = (i & 1) ? (.32f + random01(genome + 2) * .09f) : (.59f + random01(genome + 2) * .09f);
            depth = .24f + random01(genome + 4) * .52f;
        }
        float x = clamp(normX * worldW, 30.f, worldW - 30.f) * (width / worldW);
        float height = type == 0   ? (75.f + u * u * 165.f)
                       : type == 1 ? (60.f + u * 150.f)
                       : type == 2 ? (16.f + u * u * 78.f)
                                   : (24.f + u * u * 72.f);
        plants.push_back({x, height, random01(genome + 3) * 2 * pi, depth, type, genome,
                          .65f + random01(genome + 5) * .80f, (random01(genome + 6) - .5f) * .42f});
    }
    // Misty distant benthic rim along the far rear edge of the receding plain,
    // softly framing the horizon behind the open central clearing.
    for (int i = 0; i < 24; i++) {
        uint32_t genome = hash(seed * 271 + i * 1153 + 7919);
        float u = random01(genome + 1);
        float depth = .02f + random01(genome + 4) * .18f;
        float x = i < 16 ? std::array<float, 4>{140, 520, 1280, 1660}[i % 4] +
                               (random01(genome + 2) - .5f) * 280
                         : 260 + random01(genome + 2) * 1280;
        x = clamp(x, 25.f, worldW - 25.f) * (width / worldW);
        float tr = random01(genome + 13);
        int type = tr < .42f ? 0 : tr < .78f ? 1 : tr < .92f ? 2 : 3;
        float height = type == 0   ? (85.f + u * 140.f)
                       : type == 1 ? (70.f + u * 130.f)
                       : type == 2 ? (28.f + u * 55.f)
                                   : (18.f + u * 30.f);
        backgroundPlants.push_back({x, height, random01(genome + 3) * 2 * pi, depth, type, genome,
                                    .68f + random01(genome + 5) * .68f, (random01(genome + 6) - .5f) * .32f});
    }
    // Spawn against the new roof when reseeding a live vault.
    if (biome == 1)
        rebuildBiomeStructures();
    loadGroups(defaultBiomeGroups(biome));
    for (int y = 0; y < fieldH; y++)
        for (int x = 0; x < fieldW; x++) {
            V2 p{(x + .5f) * width / fieldW, (y + .5f) * 15};
            float depth = (p.y - 800) / 280;
            field[y * fieldW + x] = {
                .12f + .36f * std::exp(-depth * depth) * (.5f + .5f * std::sin(x * .13f)), 0};
        }
    feed({410 * width / worldW, 620}, 1.2f);
    feed({1220 * width / worldW, 450}, .7f);
    if (biome != 1)
        rebuildBiomeStructures();
    resetWater();
    updateStats();
}
namespace {
struct FieldCoordinate {
    int index;
    float fraction;
};

FieldCoordinate fieldCoordinate(float position, float stride, int count) {
    float grid = clamp(position / stride - .5f, 0.f, count - 1.001f);
    return {int(grid), grid - int(grid)};
}

FieldCell interpolateField(const FieldCell *cells, FieldCoordinate x, FieldCoordinate y) {
    const auto *row = cells + y.index * fieldW + x.index;
    auto horizontal = [&](const FieldCell *p) {
        return FieldCell{mix(p[0].food, p[1].food, x.fraction), mix(p[0].scent, p[1].scent, x.fraction)};
    };
    auto a = horizontal(row);
    if (y.fraction == 0.f)
        return a;
    auto b = horizontal(row + fieldW);
    return {mix(a.food, b.food, y.fraction), mix(a.scent, b.scent, y.fraction)};
}
} // namespace

FieldCell Simulation::sample(V2 p) const {
    return interpolateField(field.data(), fieldCoordinate(p.x, width / fieldW, fieldW),
                            fieldCoordinate(p.y, worldH / fieldH, fieldH));
}
V2 Simulation::foodGradient(V2 p) const {
    float scentWeight = (biome >= 1 && biome <= 5) ? .04f : .15f;
    auto value = [&](V2 q) {
        auto c = sample(q);
        return c.food + scentWeight * c.scent;
    };
    return {value(p + V2{18, 0}) - value(p - V2{18, 0}), value(p + V2{0, 18}) - value(p - V2{0, 18})};
}
float Simulation::shelter(V2 p, float depth) const {
    float cover = 0;
    for (const auto &cloud : inkClouds) {
        float fade = smooth(1.f - cloud.age / std::max(1.f, cloud.duration));
        for (const auto &pf : cloud.puffs) {
            float d = length(p - pf.p);
            if (d < pf.radius * 1.45f)
                cover = std::max(cover, (1.f - d / (pf.radius * 1.45f)) * fade * .95f);
        }
    }
    if (biome == 1) {
        float underIce = p.y - vaultCeiling(p.x, depth);
        if (underIce > 0 && underIce < 95)
            cover = std::max(cover, clamp(1 - underIce / 95) * .65f);
        return cover;
    }
    if (biome == 2) {
        for (const auto &ch : chimneys) {
            if (ch.background)
                continue;
            float f = clamp((ch.base.y - p.y) / std::max(1.f, ch.height));
            if (p.y < ch.base.y - ch.height || p.y > ch.base.y)
                continue;
            float cx = ch.base.x + ch.lean * f;
            float halfW = mix(ch.baseWidth, ch.topWidth, f) * .5f;
            float gap = std::max(0.f, std::abs(p.x - cx) - halfW);
            if (gap < 65.f)
                cover = std::max(cover, 1.f - gap / 65.f);
        }
        return cover;
    }
    if (biome == 7) {
        for (auto site : refuges) {
            V2 delta = p - site;
            cover = std::max(cover, .95f * clamp(1.f - dot(delta, delta) / 4900.f));
        }
        return cover;
    }
    if (biome == 5) {
        for (const auto &k : kelp) {
            if (k.depth < .3f || p.y < k.nodes.back().y || p.y > k.nodes.front().y)
                continue;
            float gap = std::abs(k.atHeight(p.y).x - p.x);
            cover = std::max(cover, .85f * clamp(1.f - gap / (72.f * k.scale)));
        }
        return cover;
    }
    if (biome == 4) {
        for (const auto &coral : corals) {
            float dx = std::abs(p.x - coral.x);
            float dy = std::abs(p.y - (coral.y - 45.f * coral.scale));
            float reach = 78.f * coral.scale;
            if (dx < reach && dy < reach) {
                float d = std::hypot(dx, dy);
                if (d < reach)
                    cover = std::max(cover, (1.f - d / reach) * .88f);
            }
        }
        return cover;
    }
    if (biome == 3) {
        // Rocky nooks, overhangs, and crevices in The Kraken's Lair provide genuine shelter cover!
        float gd = grottoSDF(p);
        if (gd < 72.f)
            cover = std::max(cover, clamp(1.f - gd / 72.f) * .85f);
        for (V2 nook : grottoNooks()) {
            float nd = length(p - nook);
            if (nd < 105.f)
                cover = std::max(cover, (1.f - nd / 105.f) * .95f);
        }
        return cover;
    }
    for (const auto &plant : plants) {
        float dx = std::abs(plant.x - p.x);
        float floorY = biome == 0 ? surfaceFloor(plant.x, plant.depth) : substrate(plant.x);
        float h = floorY - p.y;
        if (dx < 48 && h >= 0 && h < plant.height)
            cover = std::max(cover, (1 - dx / 48) * clamp((plant.height - h) / 60));
    }
    return cover;
}
void Simulation::feed(V2 p, float amount) {
    if (isDirected3dBiome(biome))
        return;
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(amount))
        return;
    int cx = int(clamp(p.x / (width / fieldW), 0, fieldW - 1)), cy = int(clamp(p.y / 15, 0, fieldH - 1));
    for (int y = std::max(0, cy - 9); y <= std::min(fieldH - 1, cy + 9); y++)
        for (int x = std::max(0, cx - 9); x <= std::min(fieldW - 1, cx + 9); x++) {
            float d = float((x - cx) * (x - cx) + (y - cy) * (y - cy));
            field[y * fieldW + x].food = clamp(field[y * fieldW + x].food + amount * std::exp(-d / 19), 0, 3);
        }
}
void Simulation::releaseNutrients(V2 p, float amount) {
    if (isDirected3dBiome(biome))
        return;
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(amount) || amount <= 0 || p.x < 0 ||
        p.x > width || p.y < 0 || p.y > worldH)
        return;
    feed(p, amount);
    if (blooms.size() >= 6)
        blooms.erase(blooms.begin());
    blooms.push_back({p, 0});
    uint32_t key = hash(seed + uint32_t(time * 60.f));
    for (auto &grain : blooms.back().grains) {
        V2 dir = rotate({1, 0}, 2 * pi * random01(key++));
        grain.p = p + dir * (random01(key++) * 7.f);
        grain.impulse = dir * (18.f + 82.f * random01(key++));
    }
    for (auto &c : creatures)
        if ((c.species == Species::Shoal || c.species == Species::Angelfish || c.species == Species::Lyretail) &&
            c.cooldown <= 0) {
            float maxDist = c.species == Species::Shoal ? 360.f : 480.f;
            float distance = length(c.p - p);
            if (distance > maxDist)
                continue;
            float strength = 1 - distance / maxDist;
            c.feedingCentre = p;
            c.feedingExcitement = .45f + .55f * strength;
            c.feedingMemory = (c.species == Species::Shoal ? 6.f : 8.5f) + 3.5f * strength;
            if (c.species == Species::Shoal) {
                c.gait = FishGait::Dart;
                c.locomotionClock = .4f + .3f * random01(c.id * 37);
                c.desiredSpeed = 75 + 25 * strength;
                c.turnAngle = std::atan2(p.y - c.p.y, p.x - c.p.x);
            } else {
                c.target = -1;
                c.modeTimer = 0.f;
                c.reefMode = ReefMode::Cruise;
                c.swimming = true;
                c.destination = p;
                c.locomotionClock = std::max(c.locomotionClock, 4.5f);
            }
        }
}
// A disturbance starts a slow swell of light independent of the swim pulse.
// A refractory period and a weaker response at each hop stop feedback loops.
static void exciteBell(Creature &c, float strength) {
    if (c.bellLightAge >= 15.f) {
        c.bellLightAge = 0;
        c.bellLightPeak = strength;
    }
}

static void updateBellLight(Creature &c, const std::vector<Creature> &previous, float dt) {
    c.bellLightAge += dt;
    if (c.bellLightAge >= 15.f) {
        if (c.bellDent.depth > 1.4f)
            exciteBell(c, .7f);
        for (const auto &other : previous) {
            if (other.cooldown > 0 || other.id == c.id)
                continue;
            bool hunter = other.species == Species::Hunter && other.activity > .22f;
            if (!hunter &&
                (other.species != Species::Medusa || other.bellLightAge > 2.f || other.bellLightPeak < .36f))
                continue;
            V2 delta = other.p - c.p;
            float dz = depthSeparation(c, other, 0);
            float distance = std::sqrt(dot(delta, delta) + dz * dz);
            if (hunter && distance < 115.f)
                exciteBell(c, .75f);
            else if (!hunter && distance < 485.f && other.bellLightAge >= .48f + .0028f * distance)
                exciteBell(c, other.bellLightPeak * (.72f - .00045f * distance));
        }
    }
    float t = c.bellLightAge;
    c.flashEnergy = c.bellLightPeak * smooth(t / .72f) * smooth((3.8f - t) / 3.08f);
}

void Simulation::tapGlass(V2 p) {
    if (isDirected3dBiome(biome))
        return;
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || p.x < 0 || p.x > width || p.y < 0 || p.y > worldH)
        return;
    if (taps.size() >= 6)
        taps.erase(taps.begin());
    taps.push_back({p, 0});
    if (biome == 0) {
        // Select a single local source. Its neighbours answer in their own time.
        Creature *source = nullptr;
        float closest = 170.f;
        for (auto &c : creatures) {
            if (c.species != Species::Medusa || c.cooldown > 0)
                continue;
            float gap = length(bodyCentre(c) - p) - bodyRadius(c) * .6f;
            if (gap < closest) {
                source = &c;
                closest = gap;
            }
        }
        if (source)
            exciteBell(*source, 1.f);
    }
    if (biome == 6 && p.y > whaleBed - 220.f) {
        // A glass tap near the whale fall seabed kicks up a soft radial silt bloom on the near apron.
        float bed = whaleFloorAtZ(225.f);
        float nearBed = clamp(1.f - std::abs(p.y - bed) / 190.f);
        if (nearBed > .15f) {
            addSedimentImpulse({p.x - 10.f, bed - 4.f}, 225.f, {-22.f * nearBed, -24.f * nearBed}, -14.f * nearBed,
                               18.f, 2.0f * nearBed, .18f, .55f);
            addSedimentImpulse({p.x + 10.f, bed - 4.f}, 225.f, {22.f * nearBed, -24.f * nearBed}, 14.f * nearBed,
                               18.f, 2.0f * nearBed, .18f, -.55f);
        }
    }
    for (auto &c : creatures) {
        if (c.cooldown > 0)
            continue;
        V2 delta = c.p - p;
        float dist = length(delta);
        V2 away = dist > .001f ? delta / dist : rotate({1, 0}, random01(c.id * 239) * 2 * pi);
        if (c.species == Species::Squid || c.species == Species::Octopus) {
            // Far octopuses behind the background arches and deep-excursion Whale Fall squid
            // do not react to foreground glass taps; midground animals have reduced sensitivity.
            if (biome == 3 && c.species == Species::Octopus &&
                (c.depth < .24f || (c.depth < .46f && grottoSDF(c.p) < -bodyRadius(c))))
                continue;
            if (biome == 6 && c.species == Species::Squid && c.depth < .20f)
                continue;
            float tapReach = (biome == 3 && c.species == Species::Octopus && c.depth < .46f) ? 170.f
                             : (biome == 6 && c.species == Species::Squid && c.depth < .50f) ? 175.f
                                                                                             : 260.f;
            if (dist < tapReach) {
                // Close tap: instant deimatic startle flash + decoy ink cloud + open-water escape!
                // Raycast around rock walls so a startled octopus in a crevice darts OUT the opening
                // into open water instead of slamming into the back rock wall!
                V2 escDir = steerClearDirection(c.p, away, bodyRadius(c), c.depth, 240.f);
                c.flashEnergy = 1.f;
                c.camoBlend = 0.f;
                c.camoGoal = 1.f;
                c.skinPlayEnergy = 0.f;
                c.evasionDirection = escDir;
                c.fear = 1.f;
                c.evasionMemory = 3.2f;
                c.cephMode = c.species == Species::Squid ? CephMode::InkDart : CephMode::InkEscape;
                c.modeTimer = 2.4f + random01(c.id * 113 + uint32_t(time * 10)) * .7f;
                c.jetPhase = .42f;
                c.v = escDir * (c.species == Species::Squid ? 135.f : 115.f);
                if (c.inkCooldown <= 0.f) {
                    float inkScale = creatureScale(c) * (c.species == Species::Octopus ? 1.40f : 1.12f);
                    emitInkCloud(c.p, escDir, inkScale, c.depth,
                                 hash(c.id * 419u + uint32_t(time * 60.f) + seed));
                    c.inkCooldown = 22.f + random01(c.id * 277 + uint32_t(time)) * 12.f;
                }
            } else if (c.species == Species::Octopus && dist < 480.f &&
                       c.cephMode != CephMode::InkEscape && c.cephMode != CephMode::JetSwim) {
                // Mid-range tap: curious investigation — turns eyes & extends spiraling probe arms.
                c.gazeTarget = p;
                c.camoBlend *= .35f;
                c.flashEnergy = std::max(c.flashEnergy, .35f);
                c.cephMode = CephMode::CuriosityProbe;
                c.modeTimer = 3.8f;
            }
            continue;
        }
        if (c.species == Species::Angelfish || c.species == Species::Lyretail) {
            float range = 340.f + 100.f * random01(c.id * 233 + seed);
            float strength = smooth(1.f - dist / range);
            if (strength <= 0.f)
                continue;
            V2 escDir = steerClearDirection(c.p, away, bodyRadius(c), c.depth, 210.f);
            c.evasionDirection = rotate(escDir, (random01(c.id * 241) - .5f) * .45f);
            c.fear = std::max(c.fear, .45f + .55f * std::sqrt(strength));
            c.evasionMemory = 2.4f + 1.4f * random01(c.id * 251);
            c.feedingMemory = 0.f;
            c.feedingExcitement = 0.f;
            c.target = -1;
            c.modeTimer = 0.f;
            c.reefMode = ReefMode::Cruise;
            c.swimming = true;
            c.activity = 1.f;
            // Let the escape stroke accelerate the fish through its turn.
            c.v = c.v * .35f + c.evasionDirection * 24.f;
            continue;
        }
        if (biome == 6 && c.species == Species::Shrimp && c.bonePatch >= 0 && dist < 170.f) {
            c.fear = std::max(c.fear, .55f);
            c.evasionDirection = away;
            c.evasionMemory = 1.6f;
            continue;
        }
        if (c.species != Species::Shoal && c.species != Species::Eel && c.species != Species::Snook)
            continue;
        float range = 220 + 140 * random01(c.id * 233 + seed);
        float strength = smooth(1 - dist / range);
        if (strength <= 0)
            continue;
        c.evasionDirection = rotate(away, (random01(c.id * 241) - .5f) * .8f);
        c.fear = std::max(c.fear, std::sqrt(strength));
        c.alarmAge = 0.f;
        c.alarmStrength = std::sqrt(strength);
        c.evasionMemory = 2 + 2 * random01(c.id * 251);
        c.feedingMemory = 0;
        c.feedingExcitement = 0;
    }
}
namespace {
struct FieldDrivers {
    const float *lairMask{};
    std::array<float, fieldW> ground{};
    std::array<float, fieldW> ceiling{};
    struct Pocket {
        V2 p{};
        float strength{};
        float invRadius2{};
    };
    std::array<Pocket, 7> pockets{};
    int pocketCount{};
};

bool usesDriftingNutrients(int biome) {
    return biome >= 1 && biome <= 5;
}

FieldDrivers buildFieldDrivers(const Simulation &sim, const std::vector<float> &lairMask, float maskWidth) {
    FieldDrivers d{};
    if (!lairMask.empty() && maskWidth == sim.width)
        d.lairMask = lairMask.data();
    const bool drifting = usesDriftingNutrients(sim.biome);
    for (int x = 0; x < fieldW; x++) {
        float px = (x + .5f) * sim.width / fieldW;
        if (drifting)
            d.ceiling[size_t(x)] = sim.surfaceCeiling(px);
        else
            d.ground[size_t(x)] = sim.floor(px);
    }
    if (drifting) {
        // Slowly wandering, out-of-phase open-water upwelling pockets replace the
        // fixed bottom strip so plumes lift with the current and shoals roam
        // through the water column instead of hugging the base.
        auto addPocket = [&](V2 pos, float strength, float radius2) {
            if (d.pocketCount < int(d.pockets.size()) && strength > 0.f)
                d.pockets[size_t(d.pocketCount++)] = {pos, strength, 1.f / radius2};
        };
        if (sim.biome == 2) {
            // Feed gently from the actual active volcanic chimneys so their buoyant
            // plumes carry nutrients up and across the spire clearing, plus two soft
            // drifting mid-water pockets in the open water on the left.
            for (const auto &ch : sim.chimneys) {
                if (ch.background)
                    continue;
                for (int k = 0; k < ch.ventCount; ++k) {
                    const auto &vent = ch.vents[size_t(k)];
                    float wave = .55f + .45f * std::sin(sim.time * (.14f + .03f * k) + ch.seed * .01f + k * 2.1f);
                    addPocket(vent.p - V2{0.f, 22.f}, .034f * vent.strength * wave, 14000.f);
                }
            }
            for (int k = 0; k < 2; k++) {
                uint32_t h = hash(sim.seed * 613u + uint32_t(k) * 977u + 43u);
                float pxPhase = random01(h + 1) * 2.f * pi;
                float pyPhase = random01(h + 2) * 2.f * pi;
                float pulsePhase = float(k) * pi + random01(h + 3) * .8f;
                float u = clamp((k == 0 ? .24f : .48f) + .14f * std::sin(sim.time * (.045f + .012f * k) + pxPhase),
                                .10f, .64f);
                float cx = u * sim.width;
                float cy = mix(270.f, 840.f,
                               .22f + .68f * (.5f + .5f * std::sin(sim.time * (.056f + .014f * k) + pyPhase)));
                float wave = .5f + .5f * std::sin(sim.time * (.115f + .025f * k) + pulsePhase);
                addPocket({cx, cy}, .044f * wave * wave, 22000.f);
            }
        } else {
            constexpr std::array<float, 3> lairU = {.30f, .50f, .70f};
            constexpr std::array<float, 3> openU = {.22f, .50f, .78f};
            for (int k = 0; k < 3; k++) {
                uint32_t h = hash(sim.seed * 613u + uint32_t(k) * 977u + uint32_t(sim.biome) * 31u + 17u);
                float pxPhase = random01(h + 1) * 2.f * pi;
                float pyPhase = random01(h + 2) * 2.f * pi;
                float pulsePhase = float(k) * (2.f * pi / 3.f) + random01(h + 3) * .9f;
                float baseU = sim.biome == 1   ? sim.polynyaX[size_t(k)]
                              : sim.biome == 3 ? lairU[size_t(k)]
                                               : openU[size_t(k)];
                float span = sim.biome == 3 ? .12f : .18f;
                float loU = sim.biome == 3 ? .22f : .10f;
                float hiU = sim.biome == 3 ? .78f : .90f;
                float u = clamp(baseU + span * std::sin(sim.time * (.042f + .011f * k) + pxPhase), loU, hiU);
                float cx = u * sim.width;
                float minY = sim.surfaceCeiling(cx) + (sim.biome == 4 ? 95.f : 125.f);
                float maxY = sim.biome == 3   ? 840.f
                             : sim.biome == 4 ? std::max(minY + 120.f, sim.reefFloor(cx) - 125.f)
                             : sim.biome == 5 ? std::max(minY + 140.f, sim.floor(cx) - 150.f)
                                              : worldH - 185.f;
                float vFrac = .22f + .68f * (.5f + .5f * std::sin(sim.time * (.058f + .013f * k) + pyPhase));
                float wave = .5f + .5f * std::sin(sim.time * (.115f + .023f * k) + pulsePhase);
                float amp = sim.biome == 1 ? .052f : .050f;
                addPocket({cx, mix(minY, maxY, vFrac)}, amp * wave * wave, 22000.f);
            }
        }
    }
    return d;
}

V2 fieldVelocityAt(const Simulation &sim, const FieldDrivers &d, V2 p, int x) {
    V2 flow = sim.current(p);
    if (!usesDriftingNutrients(sim.biome))
        return flow;
    // Carry nutrients more strongly along the current and gently upward through
    // open water, tapering near the upper boundary so plumes curl sideways
    // instead of pooling in a line at the top.
    float ceilY = d.ceiling[size_t(x)] + 55.f;
    float upperFade = smooth((p.y - ceilY) / 210.f);
    float gain = sim.biome == 1 ? 1.65f : sim.biome == 2 ? 1.35f : 1.55f;
    float baseUp = sim.biome == 1 ? 14.f : sim.biome == 2 ? 7.f : 10.f;
    float deepUp = sim.biome == 1 ? 10.f : sim.biome == 2 ? 6.f : 9.f;
    float upwelling = (baseUp + deepUp * smooth((p.y - 480.f) / 480.f)) * upperFade * sim.currentStrength;
    return {flow.x * gain, flow.y * gain - upwelling};
}

float fieldSourceAt(const Simulation &sim, const FieldDrivers &d, V2 p, int x, int y) {
    if (!usesDriftingNutrients(sim.biome)) {
        float depth = (p.y - d.ground[size_t(x)] + 25.f) / 55.f;
        V2 ventA = p - V2{460.f * sim.width / worldW, 900.f};
        V2 ventB = p - V2{1260.f * sim.width / worldW, 900.f};
        return .07f * std::exp(-depth * depth) + .075f * std::exp(-dot(ventA, ventA) / 8000.f) +
               .085f * std::exp(-dot(ventB, ventB) / 8000.f);
    }
    float ceilFade = smooth((p.y - (d.ceiling[size_t(x)] + 15.f)) / 55.f);
    if (ceilFade <= 0.f)
        return 0.f;
    float source = 0.f;
    for (int k = 0; k < d.pocketCount; k++) {
        const auto &pocket = d.pockets[size_t(k)];
        V2 delta = p - pocket.p;
        source += pocket.strength * std::exp(-dot(delta, delta) * pocket.invRadius2);
    }
    if (sim.biome == 3 && source > 1e-5f)
        source *= d.lairMask ? d.lairMask[y * fieldW + x] : smooth((sim.grottoSDF(p) - 10.f) / 45.f);
    return source * ceilFade;
}
} // namespace

void Simulation::prepareFieldCompute(std::array<float, 4> *inputCells, float *sourceRates) const {
    FieldDrivers drivers = buildFieldDrivers(*this, lairNutrientMask, lairMaskWidth);
    for (int y = 0; y < fieldH; ++y) {
        float py = (y + .5f) * (worldH / fieldH);
        for (int x = 0; x < fieldW; ++x) {
            int i = y * fieldW + x;
            V2 p{(x + .5f) * width / fieldW, py};
            V2 v = fieldVelocityAt(*this, drivers, p, x);
            inputCells[i] = {field[i].food, field[i].scent, v.x, v.y};
            sourceRates[i] = fieldSourceAt(*this, drivers, p, x, y);
        }
    }
}

void Simulation::updateField(float dt) {
    if (fieldAccelerator && fieldAccelerator(*this, dt))
        return;
    FieldDrivers drivers = buildFieldDrivers(*this, lairNutrientMask, lairMaskWidth);
    // Diffusion samples the same X locations on every row. Keep their
    // interpolation weights, including the fractional clamp at the far edge.
    constexpr float dy = worldH / fieldH;
    const float dx = width / fieldW;
    struct Column {
        float centre;
        FieldCoordinate right, left, here;
    };
    std::array<Column, fieldW> columns;
    for (int x = 0; x < fieldW; ++x) {
        float px = (x + .5f) * width / fieldW;
        columns[x] = {px, fieldCoordinate(px + dx, dx, fieldW), fieldCoordinate(px - dx, dx, fieldW),
                      fieldCoordinate(px, dx, fieldW)};
    }
    decltype(field) next;
    parallelFor(fieldH, 4, [&](size_t begin, size_t end) {
        for (int y = int(begin); y < int(end); y++) {
            float py = (y + .5f) * dy;
            auto row = fieldCoordinate(py, dy, fieldH);
            auto below = fieldCoordinate(py + dy, dy, fieldH);
            auto above = fieldCoordinate(py - dy, dy, fieldH);
            for (int x = 0; x < fieldW; x++) {
                const auto &col = columns[x];
                V2 p{col.centre, py};
                auto c = sample(p - fieldVelocityAt(*this, drivers, p, x) * dt);
                float sum = 0, sc = 0;
                auto add = [&](FieldCoordinate gx, FieldCoordinate gy) {
                    auto q = interpolateField(field.data(), gx, gy);
                    sum += q.food;
                    sc += q.scent;
                };
                add(col.right, row);
                add(col.left, row);
                add(col.here, below);
                add(col.here, above);
                c.food += dt * ((sum - 4 * c.food) * .6f - .018f * c.food);
                c.scent += dt * ((sc - 4 * c.scent) * .9f - .12f * c.scent);
                c.food = clamp(c.food + dt * fieldSourceAt(*this, drivers, p, x, y), 0, 3);
                c.scent = clamp(c.scent, 0, 2);
                next[y * fieldW + x] = c;
            }
        }
    });
    field = next;
}
void Simulation::resolveBodies(float dt) {
    // Soft steering normally keeps bodies apart. These projections prevent a
    // fast dart, a spawn, or a strong mouse vortex from passing through a bell.
    float range = 0, bellRange = 0;
    for (auto &c : creatures) {
        range = std::max(range, bodyRadius(c) * 2 + 1);
        if (c.species == Species::Medusa) {
            c.bellDent = {};
            bellRange = std::max(bellRange, bellReach * 2 * creatureScale(c) + 1);
        }
    }
    // Only bell pairs need the wider search for a flared skirt.
    bellRange = std::max(range, bellRange);
    int rx = int(std::ceil(range / gridCellWidth())), ry = int(std::ceil(range / gridCellHeight));
    int bx = int(std::ceil(bellRange / gridCellWidth())), by = int(std::ceil(bellRange / gridCellHeight));
    for (int pass = 0; pass < 3; pass++) {
        for (size_t i = 0; i < creatures.size(); i++) {
            auto &a = creatures[i];
            if (a.cooldown > 0)
                continue;
            int reachX = a.species == Species::Medusa ? bx : rx;
            int reachY = a.species == Species::Medusa ? by : ry;
            int gx = int(clamp(a.p.x / gridCellWidth(), 0, gridW - 1)),
                gy = int(clamp(a.p.y / gridCellHeight, 0, gridH - 1));
            for (int y = std::max(0, gy - reachY); y <= std::min(gridH - 1, gy + reachY); y++)
                for (int x = std::max(0, gx - reachX); x <= std::min(gridW - 1, gx + reachX); x++)
                    for (int j : grid[y * gridW + x]) {
                        if (j <= int(i))
                            continue;
                        auto &b = creatures[j];
                        if (b.cooldown > 0)
                            continue;
                        if (biome == 6 && (a.species == Species::Eel || b.species == Species::Eel) &&
                            std::abs(whaleZ(a.depth) - whaleZ(b.depth)) > bodyRadius(a) + bodyRadius(b))
                            continue;
                        resolveBodyContact(a, b, pass == 0 ? dt : 0.f, biome);
                    }
            constrain(a);
        }
    }
}
void Simulation::indexCreatures() {
    previous = creatures;
    cover.resize(previous.size());
    for (auto &bin : grid)
        bin.clear();
    for (size_t i = 0; i < previous.size(); i++) {
        auto &c = previous[i];
        if (c.cooldown > 0)
            continue;
        cover[i] = shelter(c.p, c.depth);
        int x = int(clamp(c.p.x / gridCellWidth(), 0, gridW - 1)),
            y = int(clamp(c.p.y / gridCellHeight, 0, gridH - 1));
        grid[y * gridW + x].push_back(int(i));
    }
}
void Simulation::resizeHabitat(float newWidth) {
    if (!std::isfinite(newWidth) || newWidth < 160)
        throw std::invalid_argument("Habitat width must be finite and at least 160");
    if (std::abs(newWidth - width) < .001f)
        return;
    float ratio = newWidth / width;
    width = newWidth;
    // Remap habitat locations while keeping body size and swimming speeds.
    // The field already uses normalized columns, so its contents stay in place.
    for (auto &plant : plants)
        plant.x *= ratio;
    for (auto &plant : backgroundPlants)
        plant.x *= ratio;
    for (auto &rock : rocks)
        rock.p.x *= ratio;
    for (auto &bloom : blooms) {
        bloom.p.x *= ratio;
        for (auto &grain : bloom.grains)
            grain.p.x *= ratio;
    }
    for (auto &tap : taps)
        tap.p.x *= ratio;
    for (auto &cloud : inkClouds) {
        cloud.origin.x *= ratio;
        for (auto &pf : cloud.puffs)
            pf.p.x *= ratio;
    }
    for (auto &puff : siphonPuffs)
        puff.p.x *= ratio;
    for (auto &puff : sediment)
        for (size_t i = 0; i < puff.count; ++i)
            puff.grains[i].p.x *= ratio;
    for (auto &imp : sedimentImpulses)
        imp.x *= ratio;
    for (auto &m : foodMotes)
        m.p.x *= ratio;
    for (auto &m : marineSnow)
        m.p.x *= ratio;
    stirAt.x *= ratio;
    for (auto &leaf : leaves)
        leaf.p.x *= ratio;
    auto previousKelp = std::move(kelp);
    rebuildBiomeStructures();
    // Keep the current bend when the window changes aspect ratio. The
    // number of distant stands can change, so match by seed, not index.
    for (auto &k : kelp) {
        auto old = std::find_if(previousKelp.begin(), previousKelp.end(),
                                [&](const Kelp &p) { return p.seed == k.seed; });
        if (old == previousKelp.end())
            continue;
        k.bend = old->bend;
        for (int i = 1; i <= Kelp::segments; ++i)
            k.nodes[i] = k.nodes[i - 1] + (old->nodes[i] - old->nodes[i - 1]) * (k.height / old->height);
    }
    buildFlow();
    std::vector<V2> oldPositions;
    oldPositions.reserve(creatures.size());
    for (auto &c : creatures) {
        oldPositions.push_back(c.p);
        c.p.x *= ratio;
        c.destination.x *= ratio;
        c.feedingCentre.x *= ratio;
        c.gazeTarget.x *= ratio;
        if (c.reefMode == ReefMode::ApproachCoral || c.reefMode == ReefMode::Browse) {
            // Resizing regenerates the colonies.
            c.reefMode = ReefMode::Cruise;
            c.locomotionClock = 0;
            c.swimming = true;
        }
        if (ratio > 1.f && (c.species == Species::Angelfish || c.species == Species::Lyretail) && c.swimming)
            c.locomotionClock = std::min(c.locomotionClock * ratio, 24.f);
        constrain(c);
    }
    indexCreatures();
    resolveBodies();
    // Translate each complete appendage, including its Verlet history, to
    // avoid stretching trails or injecting momentum when the window changes.
    for (size_t i = 0; i < creatures.size(); i++) {
        auto &c = creatures[i];
        V2 displacement = c.p - oldPositions[i];
        for (auto &point : c.trail)
            point += displacement;
        for (auto &arm : c.filaments) {
            for (auto &point : arm.position)
                point += displacement;
            for (auto &point : arm.previous)
                point += displacement;
        }
        for (auto &arm : c.oralArms) {
            for (auto &point : arm.position)
                point += displacement;
            for (auto &point : arm.previous)
                point += displacement;
        }
        for (auto &arm : c.arms) {
            for (auto &point : arm.pos)
                point += displacement;
            for (auto &point : arm.prev)
                point += displacement;
            arm.anchorPos += displacement;
            arm.stepStart += displacement;
            if (biome == 3 && c.species == Species::Octopus) {
                // Resizing moves the rocks independently of the old foothold.
                arm.anchored = false;
                arm.stepTarget = {};
            } else
                arm.stepTarget += displacement;
        }
    }
}
void Simulation::chooseReefRoute(Creature &c) {
    bool isAngel = c.species == Species::Angelfish;
    float widthScale = std::max(1.f, width / worldW);
    uint32_t s = hash(c.id * 277u + uint32_t(time * 7.f) + (++c.decisions) * 131u + aiSeed());
    float edgeMargin = std::min(125.f, width * .07f);

    // Pick a nearby crown, slightly favouring those ahead. Leave room for the
    // snout and a short approach stroke. Skip buried colonies and steep drop-offs.
    if (isAngel && biome == 4 && c.reefMode == ReefMode::Cruise && random01(s + 2) < .56f) {
        constexpr float heights[] = {121.f, 42.f, 44.f, 78.f};
        float size = creatureScale(c);
        float best = 1e6f;
        for (const auto &cor : corals) {
            if (cor.x < edgeMargin || cor.x > width - edgeMargin)
                continue;
            V2 crown{cor.x, cor.y - heights[std::clamp(cor.type, 0, 3)] * cor.scale};
            if (!cor.foreground && crown.y > reefFloor(cor.x) - 100.f)
                continue; // The rear shelf conceals shorter colonies.
            float side = crown.x < c.p.x ? -1.f : 1.f;
            V2 perch = crown - V2{side * 34.f, 24.f} * size;
            float bottom = reefFloor(perch.x) - bodyRadius(c) - 60.f;
            if (bottom < perch.y - 22.f)
                continue;
            perch.y = std::min(perch.y, bottom);
            float dx = std::abs(perch.x - c.p.x);
            float score = std::abs(dx - 215.f) + random01(cor.genome ^ s) * 220.f +
                          (side * c.v.x < 0.f ? 95.f : 0.f);
            if (score < best) {
                best = score;
                c.destination = perch;
                c.gazeTarget = crown;
            }
        }
        if (best < 1e6f) {
            c.reefMode = ReefMode::ApproachCoral;
            c.locomotionClock = length(c.destination - c.p) / 28.f + 5.f;
            return;
        }
    }
    c.reefMode = ReefMode::Cruise;
    float x;
    float modeRoll = random01(s + 6);
    if (modeRoll < .42f) {
        // Spend genuine cruising/browsing time in the left & right outer wings on wide screens!
        bool goLeft = c.p.x < width * .30f ? (random01(s + 3) < .65f)
                      : c.p.x > width * .70f ? (random01(s + 3) < .35f)
                                             : (random01(s + 3) < .5f);
        float wing = edgeMargin + random01(s + 4) * std::max(40.f, width * .26f - edgeMargin);
        x = goLeft ? wing : (width - wing);
    } else if (modeRoll < .74f) {
        // Full-panorama cross-reef cruise across the entire tank width.
        x = edgeMargin + random01(s + 4) * std::max(40.f, width - 2.f * edgeMargin);
    } else {
        float preferSide = c.p.x < width * .12f ? 1.f
                           : (c.p.x > width * .88f ? -1.f : (random01(s + 3) > .5f ? 1.f : -1.f));
        float span = ((isAngel ? 380.f : 460.f) + random01(s + 4) * 580.f) * widthScale;
        x = clamp(c.p.x + preferSide * span, edgeMargin, width - edgeMargin);
    }
    float top = surfaceCeiling(x) + 72.f;
    float bot = surfaceFloor(x, c.depth) - (isAngel ? 78.f : 95.f);
    float y = bot > top ? mix(top, bot, .15f + random01(s + 5) * .72f) : (top + bot) * .5f;
    c.destination = {x, y};
    float travel = length(c.destination - c.p) / (isAngel ? 30.f : 40.f);
    c.locomotionClock = clamp(travel + 1.8f, 5.5f, (isAngel ? 16.f : 14.f) * widthScale);
}

V2 Simulation::steerReefFish(Creature &c, float dt, float alarm) {
    float widthScale = std::max(1.f, width / worldW);
    bool isAngel = c.species == Species::Angelfish;
    c.locomotionClock -= dt;
    c.chromaCooldown = std::max(0.f, c.chromaCooldown - dt); // Reused cleanly as territorial bully cooldown
    c.modeTimer = std::max(0.f, c.modeTimer - dt);           // Active bully chase timer

    bool startled = alarm > .08f;
    // A chase lasts across steps. A removed or recycled neighbour ends it cleanly.
    if (c.modeTimer <= 0.f || startled || c.target < 0 || c.target >= int(previous.size()) ||
        previous[c.target].id != c.chaseTargetId || previous[c.target].cooldown > 0 ||
        length(previous[c.target].p - c.p) > 210.f) {
        c.target = -1;
        c.modeTimer = 0.f;
    }

    bool feeding = !startled && c.feedingMemory > 0.f && sample(c.feedingCentre).food > .08f;

    // Reach a food bloom before defending it. A chase en route can pull a fish
    // away for most of the approach.
    bool atBloom = feeding && length(c.feedingCentre - c.p) < 70.f;
    if (!startled && (!feeding || atBloom) && c.reefMode != ReefMode::Browse &&
        c.target < 0 && c.chromaCooldown <= 0.f) {
        float bullyRange = feeding ? 165.f : 120.f;
        int candIdx = -1;
        float bestD = bullyRange;
        for (size_t oi = 0; oi < previous.size(); oi++) {
            const auto &other = previous[oi];
            if (other.species != Species::Shoal || other.cooldown > 0)
                continue;
            float od = length(other.p - c.p);
            if (od < bestD) {
                bestD = od;
                candIdx = int(oi);
            }
        }
        if (candIdx >= 0) {
            uint32_t bh = hash(c.id * 613u + uint32_t(time * 7.f) + uint32_t(candIdx) * 37u + aiSeed());
            float chance = feeding ? .55f : .26f;
            if (random01(bh) < chance) {
                c.target = candIdx;
                c.chaseTargetId = previous[candIdx].id;
                c.modeTimer = 1.35f + random01(bh + 1) * 1.15f;
                c.chromaCooldown = 11.f + random01(bh + 2) * 12.f;
                c.swimming = true;
            } else {
                c.chromaCooldown = 2.8f + random01(bh + 3) * 3.5f;
            }
        }
    }

    bool calm = !startled && !feeding && c.target < 0;
    if (!calm) {
        if (c.reefMode != ReefMode::Cruise)
            c.locomotionClock = 0.f;
        c.reefMode = ReefMode::Cruise;
    }

    // A lyretail can tuck in behind another member of its group for one leg.
    // The lower ID leads, so two fish cannot lock into chasing one another.
    const Creature *leader = nullptr;
    if (!isAngel && calm) {
        c.rest -= dt;
        bool following = c.reefMode == ReefMode::Follow;
        if (following || c.rest <= 0.f) {
            float reach = following ? 355.f : 265.f;
            for (const auto &q : previous) {
                if (q.species != Species::Lyretail || q.groupId != c.groupId || q.id >= c.id ||
                    q.cooldown > 0 || q.target >= 0 || q.fear > .2f || q.reefMode == ReefMode::Follow)
                    continue;
                if (following && (q.id != c.partnerId || c.locomotionClock <= 0.f))
                    continue;
                V2 offset = q.p - c.p;
                float distance = length(offset);
                if (!following && (dot(q.v, c.v) <= 0 || dot(q.v, offset) < 0 || std::abs(q.v.x) < 10.f))
                    continue;
                if (distance < reach) {
                    reach = distance;
                    leader = &q;
                }
            }
            if (!following && leader) {
                c.reefMode = ReefMode::Follow;
                c.partnerId = leader->id;
                c.followAbove = c.p.y < leader->p.y;
                c.locomotionClock = 4.f + 4.f * random01(c.id * 151u + c.decisions);
            } else if (!leader) {
                if (following) {
                    c.reefMode = ReefMode::Cruise;
                    c.locomotionClock = 0.f;
                }
                c.rest = following ? 9.f : 1.3f;
            }
        }
    }
    if (calm && !leader) {
        float distance = length(c.destination - c.p);
        if (c.reefMode == ReefMode::ApproachCoral && distance < 24.f) {
            c.reefMode = ReefMode::Browse;
            c.locomotionClock = 4.f + 2.5f * random01(c.id + c.decisions * 27u);
        } else if (c.locomotionClock <= 0.f || (c.reefMode == ReefMode::Cruise && distance < 68.f)) {
            chooseReefRoute(c);
        }
    }

    bool browsing = c.reefMode == ReefMode::Browse;
    c.swimming = !browsing;
    float rhythm = time * (.9f + .28f * random01(c.id * 83u)) + c.id * 1.73f;
    V2 desired{};
    float response = 2.f, effort = 0.f;
    if (startled) {
        desired = c.evasionDirection * ((isAngel ? 87.f : 113.f) * (.55f + .45f * alarm));
        response = 8.f;
        effort = .98f;
    } else if (c.target >= 0) {
        const auto &prey = previous[c.target];
        V2 lead = prey.p - c.p + limit(prey.v * .2f, 16.f);
        desired = norm(lead) * ((isAngel ? 76.f : 96.f) * clamp(length(lead) / 52.f, .35f, 1.f));
        response = 3.2f;
        effort = .95f;
    } else if (feeding) {
        // Alternate a nip through the bloom with a wider pass. Individuals take
        // different paths so there is space for other mouths at the centre.
        float orbit = random01(c.id * 73u) * 2.f * pi + time * (.55f + .35f * random01(c.id * 19u));
        float radius = 38.f + 23.f * std::sin(rhythm * 2.4f);
        V2 goal = c.feedingCentre + rotate({radius, 0.f}, orbit);
        float margin = std::min(85.f, width * .35f);
        goal.x = clamp(goal.x, margin, width - margin);
        float top = surfaceCeiling(goal.x) + 55.f, bottom = surfaceFloor(goal.x, c.depth) - 60.f;
        goal.y = bottom > top ? clamp(goal.y, top, bottom) : (top + bottom) * .5f;
        desired = limit((goal - c.p) * 1.45f, isAngel ? 56.f : 74.f);
        response = 2.8f;
        effort = .38f + .42f * clamp(length(desired) / 55.f);
    } else if (browsing) {
        // Hold station with the pectorals. Approach nose first, then back away
        // without turning around between nips.
        float nibble = smooth((std::sin(rhythm * 2.35f) - .12f) / .88f);
        c.stroke = mix(c.stroke, nibble, 1.f - std::exp(-dt * 9.f));
        V2 perch = mix(c.destination, c.gazeTarget, .38f * c.stroke);
        desired = limit((perch - c.p) * 3.8f, 26.f);
        if (dot(desired, c.gazeTarget - c.destination) < 0.f)
            desired = limit(desired, 11.f);
        response = 5.f;
        effort = .055f + .12f * c.stroke;
    } else {
        float wideSpeed = 1.f + clamp((widthScale - 1.f) * .16f, 0.f, .24f);
        V2 offset = c.destination - c.p;
        V2 dir = norm(offset);
        V2 normal{-dir.y, dir.x};
        if (isAngel) {
            // Long, slightly curved traverses with a braking approach to coral.
            float ease = smooth(length(offset) / 160.f);
            float speed = mix(20.f, 41.f, ease) * wideSpeed;
            desired = dir * speed + normal * (std::sin(.68f * rhythm) * 9.f * ease);
            effort = .16f + .16f * ease + .09f * std::sin(1.4f * rhythm);
        } else {
            // Two or three quick beats and a longer glide, with a different
            // cadence for each fish. Let the streamers settle after the thrust.
            float wave = .5f + .5f * std::sin(1.55f * rhythm + .64f * std::sin(.53f * rhythm));
            float surge = wave * wave * wave;
            float speed = mix(19.f, 74.f, surge) * wideSpeed;
            desired = dir * speed + normal * (std::sin(rhythm) * 13.f);
            if (leader) {
                V2 forward = norm(leader->v);
                // Use the leader's eased facing for the offset so its velocity
                // crossing zero doesn't whip the follower to the opposite side.
                V2 slot = leader->p - V2{std::cos(leader->bodyYaw) * 102.f, 0.f};
                slot.y += (c.followAbove ? -1.f : 1.f) * (68.f + 14.f * std::sin(rhythm));
                desired = limit(leader->v + limit((slot - c.p) * .65f, 38.f), 68.f);
                desired += forward * (14.f * (surge - .3f));
            }
            effort = .1f + .85f * surge;
            response = 1.3f + 2.1f * surge;
        }
    }
    if (isAngel && !browsing)
        c.stroke *= std::exp(-dt * 6.f);

    // Begin the turn while the fish still carries momentum along the old course.
    // A short curved path keeps the projected body from sliding backwards.
    float intent = browsing ? c.gazeTarget.x - c.destination.x : desired.x;
    bool left = intent < 0.f;
    if (left != c.facingLeft && std::abs(intent) > 7.f && c.turnElapsed >= c.turnDuration + .14f) {
        c.facingLeft = left;
        c.turnStartYaw = c.bodyYaw;
        c.turnElapsed = 0.f;
        c.turnDuration = (startled ? .3f : isAngel ? .74f : .58f) + .09f * random01(c.id * 257u);
    }
    updateYaw(c, dt);
    float turn = std::sin(c.bodyYaw);
    if (!startled && !browsing) {
        float arc = c.p.y < surfaceCeiling(c.p.x) + 115.f ? 1.f
                    : c.p.y > surfaceFloor(c.p.x, c.depth) - 145.f ? -1.f
                    : desired.y >= 0.f ? 1.f : -1.f;
        desired.x *= 1.f - .52f * turn;
        desired.y += arc * turn * (isAngel ? 12.f : 18.f);
    }
    float pitch = browsing ? .16f + .42f * c.stroke
                           : std::atan2(.65f * c.v.y + .35f * desired.y, std::abs(c.v.x) + 16.f);
    float maxPitch = isAngel ? .62f : .68f;
    float target = clamp(pitch, -maxPitch, maxPitch) * std::cos(c.bodyYaw);
    float stiffness = browsing ? 9.f : 6.f;
    // Critically damped pitch, stable even during a long simulation step.
    float error = c.bodyPitch - target;
    float rateError = c.angularVelocity + stiffness * error;
    float decay = std::exp(-stiffness * dt);
    c.angularVelocity = (c.angularVelocity - stiffness * rateError * dt) * decay;
    c.bodyPitch = target + (error + rateError * dt) * decay;
    c.angle = c.bodyPitch + (c.facingLeft ? pi : 0.f);
    c.veilLift = mix(c.veilLift, clamp(c.angularVelocity, -1.f, 1.f), 1.f - std::exp(-dt * 4.f));

    c.activity = std::max(c.activity, clamp(effort + .35f * turn));
    c.swimDrive = mix(c.swimDrive, c.activity, 1.f - std::exp(-dt * (isAngel ? 10.f : 7.f)));
    // Integrate cadence so changes in effort never jump the phase. Four cycles
    // also close the angelfish's 5:4 dorsal fin harmonic.
    float rate = isAngel ? 7.8f + 5.4f * c.swimDrive : 4.2f + 12.f * c.swimDrive;
    c.finWavePhase = std::fmod(c.finWavePhase + dt * rate, 8.f * pi);
    return (desired - c.v) * response;
}

V2 Simulation::steerRibbon(Creature &c, float dt, float wander, V2 habitat) {
    // Swim through a succession of loose foraging areas. Leave room for the
    // trailing body to turn, and abandon a route that runs into a spire.
    c.locomotionClock -= dt;
    V2 goal = c.destination - c.p;
    // Allow the current turn to finish before picking another route.
    if (length(goal) < 85.f || (length(habitat) > 45.f && dot(goal, habitat) < 0))
        c.locomotionClock = std::min(c.locomotionClock, .7f);
    if (c.locomotionClock <= 0) {
        uint32_t key = hash(aiSeed() + c.id * 137u + ++c.decisions * 977u);
        float margin = std::min(width * .15f, 105.f);
        float left = std::max(margin, c.p.x - 660.f), right = std::min(width - margin, c.p.x + 660.f);
        for (int k = 0; k < 6; ++k) {
            float x = mix(left, right, random01(key + 2 * k));
            float top = surfaceCeiling(x) + 80.f, bed = surfaceFloor(x, c.depth) - 75.f;
            float y = mix(top, bed, random01(key + 2 * k + 1));
            V2 candidate{x, y}, normal;
            if (bed > top && length(candidate - c.p) > 220.f &&
                clearance(candidate, normal, c.depth) > bodyRadius(c) + 45.f) {
                c.destination = candidate;
                break;
            }
        }
        goal = c.destination - c.p;
        c.locomotionClock = 8.f + 10.f * random01(key + 12);
        c.desiredSpeed = 29.f + 20.f * random01(key + 13);
    }
    // Bend the path with a lateral force so even a goal behind the head
    // produces a sweeping turn. The faster ripple travels down the body.
    V2 forward = rotate({1, 0}, c.angle), side{-forward.y, forward.x};
    float speed = length(c.v);
    float error = std::atan2(dot(goal, side), dot(goal, forward)) + .46f * wander;
    float bend = clamp(error * .86f, -.83f, .83f);
    c.angularVelocity = mix(c.angularVelocity, bend, 1 - std::exp(-dt * 3.f));
    float effort = clamp(speed / 55.f + .25f * std::abs(bend));
    c.swimDrive = mix(c.swimDrive, effort, 1 - std::exp(-dt * 2.f));
    float thrust = c.desiredSpeed * .52f + .65f * (c.desiredSpeed - speed);
    float sweep = c.angularVelocity * speed + std::sin(c.phase) * (9.f + 10.f * c.swimDrive);
    return forward * thrust + side * sweep;
}

// A long refill, one short contraction and a glide. In a tight turn hold
// the next jet until the mantle is pointing into the exit.
static float octopusJet(Creature &c, float dt, float frequency, float heading) {
    float phase = c.jetPhase;
    float next = phase + dt * frequency;
    if (phase <= .38f && std::abs(std::remainder(heading - c.angle, 2 * pi)) > .72f)
        next = std::min(next, .38f);
    c.jetPhase = std::fmod(next, 1.f);
    float j = clamp((c.jetPhase - .38f) / .28f);
    float inflation = .28f * smooth(c.jetPhase / .38f) - .52f * smooth(j) +
                      .24f * smooth((c.jetPhase - .66f) / .34f);
    c.mantleInflation = mix(c.mantleInflation, inflation, 1.f - std::exp(-dt * 11.f));
    return 4.f * j * (1.f - j);
}

// The mantle can redirect before the water has arrested the old glide.
static void bankLairOctopus(Creature &c, float heading, V2 &force, float dt) {
    float error = std::remainder(heading - c.angle, 2 * pi);
    // Keep the chosen side of a U-turn if the target crosses directly aft.
    if (std::abs(error) > 2.85f && std::abs(c.angularVelocity) > .45f)
        error = std::copysign(std::abs(error), c.angularVelocity);
    float scale = creatureScale(c);
    float glide = smooth((length(c.v) / scale - 32.f) / 90.f);
    float rate = mix(2.95f, 1.12f, glide) * std::tanh(1.24f * error);
    c.angularVelocity = mix(c.angularVelocity, rate, 1.f - std::exp(-dt * 5.4f));
    V2 forward{std::cos(c.angle), std::sin(c.angle)}, side{-forward.y, forward.x};
    float speed = dot(c.v, forward);
    float bend = smooth((std::abs(error) - .42f) / 1.12f);
    float drive = mix(dot(force, forward), (56.f * scale - speed) * 1.7f, bend);
    float lateral = .32f * speed * c.angularVelocity - 2.6f * dot(c.v, side);
    force = forward * drive + side * lateral;

    // Turn the mantle with the crown. A small lead at the bulb lets
    // the flexible arms describe the wake without folding over the head.
    float turn = c.angularVelocity * dt;
    float flex = std::remainder(c.angle + .055f * c.angularVelocity - c.mantleAngle, 2 * pi);
    c.angle = std::remainder(c.angle + turn, 2 * pi);
    c.mantleAngle = std::remainder(c.mantleAngle + turn + flex * (1.f - std::exp(-dt * 10.f)), 2 * pi);
    c.mantleAngVel = c.angularVelocity;
}

void Simulation::step(float dt) {
    if (!(dt > 0) || dt > .1f || !std::isfinite(dt))
        throw std::invalid_argument("Simulation requires a finite timestep in (0, 0.1]");
    time += dt;
    if (biome == openVoyage) {
        journey.update(dt);
        float rush = .38f * clamp((journey.swimmer.speed - .45f) * 1.8f);
        V3 viewPos = journey.camera.view.point(journey.swimmer.position);
        float pan = clamp(viewPos.x / std::max(1.2f, -viewPos.z), -1.f, 1.f);
        stats.schoolRush = {rush * (1.f - .30f * pan), rush * (1.f + .30f * pan)};
        return;
    }
    if (biome == shipwreckBiome) {
        wreck.update(dt);
        // Subtle water-displacement rush when a hero patrol shark sweeps close to the camera!
        float bestRush = 0.f, bestPan = 0.f;
        for (const auto &sh : wreck.sharks) {
            if (sh.distant)
                continue;
            float dist = length(sh.position - wreck.camera.eye);
            float near = voyage::smooth01((9.5f - dist) / 7.f) * clamp(sh.speed * 0.4f);
            if (near > bestRush) {
                bestRush = near;
                V3 vp = wreck.camera.view.point(sh.position);
                bestPan = clamp(vp.x / std::max(1.5f, -vp.z), -1.f, 1.f);
            }
        }
        stats.schoolRush = {bestRush * (1.f - .35f * bestPan), bestRush * (1.f + .35f * bestPan)};
        return;
    }
    // Only time spent in this habitat counts. Do not consume the AI's
    // random stream or add a target for predators and click selection.
    if (biome == 5) {
        turtle.age += dt;
        if (turtle.age >= turtle.duration)
            turtle = nextTurtle(hash(turtle.key + 1));
    }
    if (biome == 1) {
        seal.age += dt;
        if (seal.age >= seal.duration)
            seal = nextSeal(hash(seal.key + 1));
    }
    if (biome == 6) {
        visitor.age += dt;
        if (visitor.age >= visitor.duration) {
            // Count the crossing itself toward the five minutes between starts.
            float elapsed = visitor.age;
            visitor = nextVisitor(hash(visitor.key + 1));
            visitor.age += elapsed;
        }
        for (size_t pi = 0; pi < bonePatches.size(); ++pi) {
            auto &patch = bonePatches[pi];
            patch.cooldown = std::max(0.f, patch.cooldown - dt);
            if (patch.occupant != 0) {
                bool alive = false;
                for (const auto &cr : creatures)
                    if (cr.id == patch.occupant && cr.cooldown <= 0 && cr.bonePatch == int(pi)) {
                        alive = true;
                        break;
                    }
                if (!alive)
                    patch.occupant = 0;
            }
        }
    }
    for (auto &tap : taps)
        tap.age += dt;
    std::erase_if(taps, [](const GlassTap &tap) { return tap.age > .65f; });
    updateWater(dt);
    if (biome == 7)
        updateNursery(dt);
    fieldClock += dt;
    if (fieldClock >= .05f) {
        updateField(fieldClock);
        fieldClock = 0;
    }
    for (auto &bloom : blooms) {
        bloom.age += dt;
        bloom.p += current(bloom.p) * dt;
        // After the initial scatter each grain rides its own part of the current.
        float decay = std::exp(-2.f * dt);
        for (auto &grain : bloom.grains) {
            grain.p += current(grain.p) * dt + grain.impulse * (.5f * (1.f - decay));
            grain.impulse *= decay;
        }
    }
    std::erase_if(blooms, [](const FeedingBloom &bloom) { return bloom.age > 9; });
    for (auto &cloud : inkClouds) {
        cloud.age += dt;
        float spreadRate = mix(17.f, 6.2f, smooth(cloud.age / 3.2f));
        for (auto &pf : cloud.puffs) {
            V2 fl = current(pf.p);
            V2 eddy{std::sin(time * .9f + pf.seed) * 14.f, std::cos(time * .75f + pf.seed * 1.3f) * 9.f};
            pf.v = mix(pf.v, fl * 1.35f + eddy, 1.f - std::exp(-dt * 2.4f));
            pf.p += pf.v * dt;
            pf.radius += spreadRate * dt;
            pf.density *= std::exp(-dt * .14f);
        }
    }
    std::erase_if(inkClouds, [](const InkCloud &cl) { return cl.age >= cl.duration; });
    for (auto &puff : siphonPuffs) {
        puff.age += dt;
        puff.v = mix(puff.v, current(puff.p) * .6f, 1.f - std::exp(-dt * 2.6f));
        puff.p += puff.v * dt;
        puff.radius += dt * mix(20.f, 6.f, smooth(puff.age / puff.duration));
    }
    std::erase_if(siphonPuffs, [](const SiphonPuff &pf) { return pf.age >= pf.duration; });
    if (biome == silverTide) {
        swimSchool(dt);
        updateStats();
        return;
    }
    if (biome == 3)
        assignDens();
    indexCreatures();
    float neighbourExtent = 0;
    for (const auto &c : previous)
        neighbourExtent = std::max(neighbourExtent, bodyRadius(c) + length(bodyCentre(c) - c.p));
    const TurtlePass crossing = biome == 5 && turtle.passing() ? turtlePass() : TurtlePass{};
    std::vector<int> caught;
    const float glowBlend = biome == 6 ? 1.f - std::exp(-dt / .82f) : 0.f;
    for (size_t i = 0; i < creatures.size(); i++) {
        auto &c = creatures[i];
        const auto &old = previous[i];
        if (c.cooldown > 0) {
            c.cooldown -= dt;
            if (c.cooldown <= 0) {
                stats.hatches++;
                spawn(c, c.species, c.id, true, findGroup(c.groupId));
            }
            continue;
        }
        const CreatureGroup *group = findGroup(c.groupId);
        DepthPreference preference = group ? group->depthPreference : DepthPreference::Natural;
        SchoolingProfile schooling =
            (c.species == Species::Shoal && group) ? group->schooling : SchoolingProfile::Natural;
        c.age += dt;
        if (biome == 6) {
            c.whaleGlow = mix(c.whaleGlow, whaleGlowTarget(c, time, seed), glowBlend);
            c.siltCooldown = std::max(0.f, c.siltCooldown - dt);
        }
        c.fear *= std::exp(-dt * (.4f + .35f * random01(c.id * 101)));
        c.evasionMemory = std::max(0.f, c.evasionMemory - dt);
        c.activity *= std::exp(-dt * 4);
        c.density = 0;
        c.feedingMemory = std::max(0.f, c.feedingMemory - dt);
        c.feedingExcitement *= std::exp(-dt * .3f);
        if (c.feedingMemory > 0)
            c.feedingCentre += current(c.feedingCentre) * dt;
        float rate = c.species == Species::Medusa
                         ? (2 * pi / (3.1f + random01(c.id * 17) * 2.4f)) * (.78f + .32f * c.swimDrive)
                     : c.species == Species::Ribbon
                         ? (1.8f + 2.2f * c.swimDrive) * (.86f + .28f * random01(c.id * 83))
                     : c.species == Species::Eel ? .85f + 3.4f * c.swimDrive
                     : c.species == Species::Snook ? 2.f * pi * (.36f + 1.04f * c.swimDrive)
                     : c.species == Species::Shoal
                         ? (2.f + 19.f * c.swimDrive) * (.88f + .24f * random01(c.id * 83))
                         : 4;
        c.phase = std::fmod(c.phase + dt * rate, 200 * pi);
        V2 force{}, separate{}, align{}, cohere{}, escape{};
        V2 sensedEscape{};
        float sensedDanger = 0;
        const uint32_t bSeed = aiSeed();
        float boldness = random01(c.id * 503u + bSeed);
        float sociability = random01(c.id * 709u + bSeed);
        float relay = 0.f;
        V2 relayDirection{};
        float companionDistance = 200.f;
        int companion = -1;
        float detection = 150 + 115 * random01(c.id * 137 + bSeed);
        float centreOffset = length(bodyCentre(old) - old.p);
        float padding = (c.species == Species::Shoal ? 87.f : 65.f) * 1.4f;
        float searchRange = std::max({200.f, detection * 1.3f + centreOffset,
                                      bodyRadius(c) + neighbourExtent + centreOffset + padding});
        int reachX = int(std::ceil(searchRange / gridCellWidth())),
            reachY = int(std::ceil(searchRange / gridCellHeight));
        std::array<std::pair<float, int>, 7> nearest;
        nearest.fill({1e9f, -1});
        int neighbors = 0, prey = -1;
        float preyD = 180 * 180;
        int gx = int(c.p.x / gridCellWidth()), gy = int(c.p.y / gridCellHeight);
        for (int y = std::max(0, gy - reachY); y <= std::min(gridH - 1, gy + reachY); y++)
            for (int x = std::max(0, gx - reachX); x <= std::min(gridW - 1, gx + reachX); x++)
                for (int j : grid[y * gridW + x]) {
                    if (int(i) == j)
                        continue;
                    auto &q = previous[j];
                    bool whaleEelPair = biome == 6 && (c.species == Species::Eel || q.species == Species::Eel);
                    float whaleEelDz = whaleEelPair ? std::abs(whaleZ(c.depth) - whaleZ(q.depth)) : 0.f;
                    if (whaleEelPair && whaleEelDz > 145.f)
                        continue;
                    if (biome == 3 && (c.species == Species::Octopus || q.species == Species::Octopus) &&
                        (c.depth < .46f || q.depth < .46f) &&
                        ((c.depth < .46f) != (q.depth < .46f) || (c.depth < .24f) != (q.depth < .24f) ||
                         std::abs(c.depth - q.depth) > .16f))
                        continue;
                    V2 delta = bodyCentre(old) - bodyCentre(q);
                    bool medusa = c.species == Species::Medusa || q.species == Species::Medusa;
                    bool spatial = spatialContact(biome, c.species, q.species);
                    float zGap = spatial ? depthSeparation(old, q, biome) : 0.f;
                    if (zGap > 0.f && (medusa ? zGap > contactReach(old, q) + 60.f : zGap > 180.f))
                        continue;
                    float d = std::sqrt(dot(delta, delta) + zGap * zGap);
                    if (d < 90)
                        c.density += 1 - d / 90;
                    float personal = bodyRadius(c) + bodyRadius(q);
                    bool hunting = (c.species == Species::Hunter && q.species == Species::Shoal) ||
                                   (q.species == Species::Hunter && c.species == Species::Shoal);
                    float shoalExtra = schooling == SchoolingProfile::Tight    ? 14.f
                                       : schooling == SchoolingProfile::Ripple ? 21.f
                                       : schooling == SchoolingProfile::Loose  ? 46.f
                                                                               : 24.f;
                    float extra = medusa                   ? 42.f
                                  : c.species == q.species ? (c.species == Species::Hunter    ? 65.f
                                                              : c.species == Species::Octopus ? 95.f
                                                              : c.species == Species::Shoal   ? shoalExtra
                                                                                              : 30.f)
                                                           : 18.f;
                    // Personal space varies by individual and encounter, while
                    // the physical body radius remains a firm collision limit.
                    float temperament = .7f + .7f * random01(c.id * 73 + q.id * 31);
                    float safe = personal + extra * temperament;
                    // Anticipate a crossing rather than responding after silhouettes overlap.
                    V2 rel = c.v - q.v;
                    float approach = clamp(-dot(delta, rel) / (dot(rel, rel) + .001f), 0, .9f);
                    V2 predicted = delta + rel * approach;
                    float future = std::sqrt(dot(predicted, predicted) + zGap * zGap);
                    // Two soft bells are free to brush against each other.
                    bool bellPair = c.species == Species::Medusa && q.species == Species::Medusa;
                    bool eelSeparatedPlane = whaleEelPair && whaleEelDz > bodyRadius(c) + bodyRadius(q) + 25.f;
                    if (!hunting && !bellPair && !eelSeparatedPlane && (d < safe || future < safe * .85f)) {
                        V2 n = d > .001f ? delta / d : rotate({1, 0}, random01(c.id * 37 + q.id) * 2 * pi);
                        float pressure = clamp(1 - d / safe) + .65f * clamp(1 - future / (safe * .85f));
                        float responsibility = 2 * bodyMass(q) / (bodyMass(c) + bodyMass(q));
                        separate += n * (pressure * pressure * (medusa ? 165.f : 150.f) * responsibility);
                    }
                    bool sameShoal = (c.groupId == 0 || q.groupId == 0 || c.groupId == q.groupId);
                    float flockRange = schooling == SchoolingProfile::Tight    ? 165.f
                                       : schooling == SchoolingProfile::Ripple ? 190.f
                                       : schooling == SchoolingProfile::Loose  ? 95.f
                                                                               : 125.f;
                    if (c.species == Species::Shoal && q.species == Species::Shoal && sameShoal) {
                        // Read the previous step's startle only. Each hop has latency and loses energy.
                        if (d < 110.f && q.alarmAge < .32f && q.alarmAge >= .055f + .0009f * d &&
                            q.alarmStrength > .24f) {
                            float signal = q.alarmStrength * (.82f - .002f * d - .12f * boldness);
                            if (signal > relay) {
                                relay = signal;
                                relayDirection = q.evasionDirection;
                            }
                        }
                        if (d >= flockRange && d < companionDistance) {
                            companion = j;
                            companionDistance = d;
                        }
                        if (d >= flockRange || dot(norm(q.p - c.p), norm(c.v)) <= -.65f)
                            continue;
                        for (size_t k = 0; k < nearest.size(); k++)
                            if (d < nearest[k].first) {
                                for (size_t z = nearest.size() - 1; z > k; z--)
                                    nearest[z] = nearest[z - 1];
                                nearest[k] = {d, j};
                                break;
                            }
                    }
                    bool predator = q.species == Species::Hunter && c.species != Species::Hunter;
                    bool preySpecies = c.species == Species::Shoal || c.species == Species::Shrimp;
                    bool squidPredator = (q.species == Species::Squid || q.species == Species::Snook) && preySpecies;
                    bool eelPredator = q.species == Species::Eel && preySpecies &&
                                       (biome != 2 || std::abs(c.depth - q.depth) <= .18f);
                    bool bully = c.species == Species::Shoal &&
                                 (q.species == Species::Angelfish || q.species == Species::Lyretail) &&
                                 q.modeTimer > 0.f && q.target >= 0;
                    bool otherSpecies = c.species == Species::Shoal && q.species != Species::Shoal;
                    if (predator || squidPredator || eelPredator || bully || otherSpecies) {
                        // Forward attention and individual sensitivity break up
                        // circular detection fronts. The edge fades smoothly.
                        float attention = .85f + .3f * clamp(dot(norm(c.v), -norm(delta)));
                        float danger = 0.f;
                        if (predator) {
                            float awareness = detection * attention;
                            danger = smooth((awareness - d) / std::max(1.f, awareness - personal));
                        } else if (squidPredator) {
                            float sqScale = clamp(physicalScale(q), .75f, 2.2f);
                            float sqMove = clamp(length(q.v) / 65.f + q.swimDrive * .6f, 0.f, 1.35f);
                            float snookBoost = q.species == Species::Snook ? 1.15f : 1.f;
                            float awareness = (c.species == Species::Shoal
                                                   ? (detection * .88f + 35.f * sqScale)
                                                   : (95.f + 28.f * sqScale)) *
                                              snookBoost * attention * (.88f + .20f * sqMove);
                            danger = smooth((awareness - d) / std::max(1.f, awareness - personal)) *
                                     ((c.species == Species::Shoal ? .72f : .66f) + .26f * clamp(sqMove));
                        } else if (eelPredator) {
                            float qSpeed = length(q.v);
                            float eelMove = clamp(qSpeed / 42.f + q.swimDrive * .55f, 0.f, 1.2f);
                            float closing = qSpeed > 3.f && d > 1.f ? clamp(dot(q.v / qSpeed, delta / d)) : 0.f;
                            float threat = clamp(eelMove + .35f * closing);
                            float awareness =
                                (c.species == Species::Shoal ? (115.f + 55.f * threat) : (78.f + 38.f * threat)) *
                                attention;
                            danger = smooth((awareness - d) / std::max(1.f, awareness - personal)) *
                                     ((c.species == Species::Shoal ? .46f : .50f) + .38f * threat);
                        } else if (bully) {
                            float awareness = 165.f * attention;
                            danger = std::max(smooth((awareness - d) / std::max(1.f, awareness - personal)),
                                              smooth((165.f - d) / 135.f) * .92f);
                        } else {
                            float awareness = safe + 45 * temperament;
                            danger = smooth((awareness - d) / std::max(1.f, awareness - personal)) * .65f;
                        }
                        if (danger > 0) {
                            float turn = (random01(c.id * 43 + q.id * 97) - .5f) * .9f;
                            sensedEscape += rotate(norm(delta), turn) * danger;
                            sensedDanger = std::max(sensedDanger, danger);
                        }
                    }
                    if (c.species == Species::Hunter && q.species == Species::Shoal && d * d < preyD) {
                        float visibility = 1 - .85f * cover[j];
                        if (d < 180 * visibility) {
                            preyD = d * d;
                            prey = j;
                        }
                    }
                }
        if (c.species == Species::Shoal) {
            c.alarmAge += dt;
            // React once per wave. Direct threats take priority over a neighbour's escape heading.
            if (c.alarmAge > 2.f && sensedDanger > .44f && old.fear <= .44f) {
                c.alarmStrength = sensedDanger;
                c.alarmAge = 0.f;
            } else if (c.alarmAge > 2.f && c.fear < .2f && sensedDanger < .08f && relay > .2f) {
                c.alarmStrength = relay;
                c.alarmAge = 0.f;
                sensedDanger = relay;
                sensedEscape = relayDirection;
            }
        }
        if (sensedDanger > .025f && length(sensedEscape) > .001f) {
            V2 direction = norm(sensedEscape);
            if (c.species == Species::Shoal) {
                // Never flee straight into a rock wall or tank glass — curve cleanly along the open-water channel!
                V2 wn;
                float rCheck = bodyRadius(c);
                float gNow = clearance(bodyCentre(c), wn, c.depth) - rCheck;
                float gFwd = clearance(bodyCentre(c) + direction * 85.f, wn, c.depth) - rCheck;
                if (gFwd < 45.f || (gNow < 85.f && dot(direction, wn) < .15f))
                    direction = steerClearDirection(bodyCentre(c), direction, rCheck + 10.f, c.depth, 175.f);
            }
            if (c.evasionMemory <= 0 || length(c.evasionDirection) < .01f)
                c.evasionDirection = direction;
            else
                c.evasionDirection = norm(mix(c.evasionDirection, direction, 1 - std::exp(-dt * 6)));
            c.fear = std::max(c.fear, sensedDanger);
            c.evasionMemory = 1.8f + 2.2f * random01(c.id * 191);
        }
        if (c.species == Species::Shoal && c.evasionMemory > 0.f && length(c.evasionDirection) > .01f) {
            V2 wn;
            float rCheck = bodyRadius(c);
            float gFwd = clearance(bodyCentre(c) + c.evasionDirection * 80.f, wn, c.depth) - rCheck;
            if (gFwd < 35.f)
                c.evasionDirection = steerClearDirection(bodyCentre(c), c.evasionDirection, rCheck + 10.f, c.depth, 175.f);
        }
        // Remember an escape heading after losing sight of the threat. Fade
        // back to foraging gradually instead of turning at a detection radius.
        float alarm = smooth(clamp(c.fear / .55f)) * smooth(c.evasionMemory / 1.2f);
        escape = c.evasionDirection * alarm;
        for (auto [distance, j] : nearest)
            if (j >= 0) {
                align += previous[j].v;
                cohere += previous[j].p;
                neighbors++;
            }
        if (c.species == Species::Hunter)
            c.target = prey;
        if (supportsDepthPreference(biome, c.species) && deepFish(c.species)) {
            float prevDepth = c.depth;
            driftFish(c, dt, time, prey >= 0 ? &previous[prey] : nullptr, preference, biome);
            if (biome == 2 && prevDepth >= spireForeground && c.depth < spireForeground &&
                c.p.y > massifSurface(c.p.x) - bodyRadius(c) - 18.f) {
                // Keep foreground swimmers from popping behind the solid right-side massif face.
                c.depth = spireForeground + .005f;
                c.depthVel = std::max(0.f, c.depthVel);
                c.projection = swimmerProjection(biome, c.depth);
            }
        }
        if (supportsDepthPreference(biome, c.species) && c.species == Species::Shrimp) {
            float prevDepth = c.depth;
            driftShrimp(c, dt, time, preference, biome, bonePatches, whaleBones);
            if (biome == 2 && prevDepth >= spireForeground && c.depth < spireForeground &&
                c.p.y > massifSurface(c.p.x) - bodyRadius(c) - 18.f) {
                // Keep foreground vent shrimp from popping behind the solid right-side massif face.
                c.depth = spireForeground + .005f;
                c.depthVel = std::max(0.f, c.depthVel);
                c.projection = spireShrimpScale(c.depth);
            }
        }
        V2 flow = currentAtDepth(c.p, c.depth), grad = foodGradient(c.p), habitat = avoidHabitat(c);
        float widthScale = std::max(1.f, width / worldW);
        float widthSqrt = std::sqrt(widthScale);
        float wander = std::sin(time * .37f + c.id * 1.17f) + .5f * std::sin(time * .81f + c.id * .7f);
        if (c.species == Species::Shoal) {
            c.locomotionClock -= dt;
            if (c.locomotionClock <= 0) {
                uint32_t decision = hash(c.id * 177 + bSeed * 31 + (++c.decisions) * 977);
                float choice = random01(decision);
                float coastCutoff = schooling == SchoolingProfile::Tight    ? .15f
                                    : schooling == SchoolingProfile::Ripple ? .08f
                                    : schooling == SchoolingProfile::Loose  ? .52f
                                                                            : .36f;
                float forageCutoff = schooling == SchoolingProfile::Tight    ? .9f
                                     : schooling == SchoolingProfile::Ripple ? .97f
                                     : schooling == SchoolingProfile::Loose  ? .88f
                                                                             : .78f;
                bool recovery = c.gait == FishGait::Dart;
                c.gait = recovery || choice < coastCutoff                  ? FishGait::Coast
                         : choice < forageCutoff + (.5f - boldness) * .12f ? FishGait::Forage
                                                                           : FishGait::Dart;
                float wideGlide = mix(1.f, widthScale, .35f);
                c.locomotionClock = recovery ? .48f + random01(decision + 1) * .72f
                                    : c.gait == FishGait::Dart
                                        ? .3f + random01(decision + 1) * .48f
                                        : (1.1f + random01(decision + 1) * 2.7f) * wideGlide;
                float baseForage = schooling == SchoolingProfile::Tight    ? 34 + random01(decision + 2) * 14
                                   : schooling == SchoolingProfile::Ripple ? 48 + random01(decision + 2) * 15
                                   : schooling == SchoolingProfile::Loose  ? 11 + random01(decision + 2) * 13
                                                                           : 14 + random01(decision + 2) * 25;
                c.desiredSpeed = c.gait == FishGait::Dart ? 75 + random01(decision + 2) * 55 : baseForage;
                float turn = (hash(decision + 4) & 1) ? 1.f : -1.f;
                float dartSpread = schooling == SchoolingProfile::Tight ? .45f : .8f;
                c.turnAngle =
                    c.angle + turn * (c.gait == FishGait::Dart ? dartSpread + random01(decision + 3) * 1.4f
                                                               : .2f + random01(decision + 3) * .6f);
            }
            bool startled = alarm > .08f;
            float heading =
                c.gait == FishGait::Dart ? c.turnAngle : c.angle + wander * mix(.22f, .5f, boldness);
            if (alarm > .001f && length(escape) > .001f) {
                float turn = std::remainder(std::atan2(escape.y, escape.x) - heading, 2 * pi);
                heading += turn * alarm;
            }
            float cruise =
                c.gait == FishGait::Coast ? 0 : c.desiredSpeed * (.8f + .2f * std::sin(time * 1.7f + c.id));
            bool feeding = !startled && c.feedingMemory > 0 && sample(c.feedingCentre).food > .12f;
            if (feeding) {
                // Individual moving feeding spots prevent every fish targeting
                // one point. Safety and predator escape still have priority.
                float angle = random01(c.id * 73) * 2 * pi + time * (.35f + .3f * random01(c.id * 19));
                float radius = 24 + 45 * random01(c.id * 41);
                V2 goal = c.feedingCentre + rotate({radius, 0}, angle);
                float margin = std::min(75.f, width * .15f);
                goal.x = clamp(goal.x, margin, width - margin);
                float ceilY = surfaceCeiling(goal.x) + 55.f;
                float floorY = surfaceFloor(goal.x, c.depth) - 60.f;
                goal.y = floorY > ceilY ? clamp(goal.y, ceilY, floorY) : (ceilY + floorY) * .5f;
                V2 direction = goal - c.p;
                float distance = length(direction);
                heading = std::atan2(direction.y, direction.x);
                cruise = (40 + 70 * c.feedingExcitement) * clamp(distance / 110, .22f, 1);
            }
            cruise = mix(cruise, 85 + 40 * random01(c.id * 157), alarm);
            bool avoiding = false;
            V2 avoidNormal{};
            float turnZone = 55 + 40 * random01(c.id * 223) + std::abs(c.v.x) * .35f;
            float radius = bodyRadius(c);
            bool turnRight = c.p.x - 22 - radius < turnZone && (c.v.x < -3 || std::cos(heading) < -.2f);
            bool turnLeft = width - 22 - radius - c.p.x < turnZone && (c.v.x > 3 || std::cos(heading) > .2f);
            bool inKrakenDen = biome == 3 && ((c.p.x < width * .23f && c.p.y > 775.f) ||
                                              (c.p.x > width * .77f && c.p.y > 705.f));
            bool leftDen = c.p.x < width * .5f;
            V2 mouth = leftDen ? V2{width * .245f, 792.f} : V2{width * .765f, 698.f};
            // Curious fish investigate the narrow entrances from open water. Follow the
            // bend of the channel before aiming into a nook, and yield to flight or food.
            float mouthDistance = biome == 3 ? length(mouth - c.p) : 1e6f;
            bool exploring = !inKrakenDen && !startled && !feeding && c.rest > 2.f &&
                             boldness > .58f && mouthDistance < 240.f;
            if (inKrakenDen) {
                c.rest -= dt;
                // Calm down speed inside narrow alcoves so shoals can browse naturally without wall-to-wall pinballing.
                if (alarm < .35f) {
                    cruise = std::min(cruise, 26.f);
                    habitat *= .55f;
                }
            } else if (exploring) {
                // Abandon a blocked approach. Recharge only after returning to open water.
                c.rest -= dt * .45f;
            } else if (mouthDistance >= 240.f) {
                c.rest = std::min(4.5f + 4.5f * random01(c.id * 131u), c.rest + dt * 1.4f);
            }
            if (inKrakenDen && (c.rest <= 0.f || alarm >= .35f)) {
                // After a brief natural visit (or if startled inside a den), glide smoothly out the alcove mouth!
                V2 exitPt = c.p.x < width * .5f ? V2{width * .31f, 745.f} : V2{width * .69f, 660.f};
                V2 outDir = steerClearDirection(bodyCentre(c), norm(exitPt - c.p), radius + 5.f, c.depth, 190.f);
                heading = std::atan2(outDir.y, outDir.x);
                cruise = std::max(alarm >= .35f ? 44.f : 28.f, cruise);
                c.turnAngle = heading;
                c.desiredSpeed = std::max(c.desiredSpeed, 34.f);
                c.gait = FishGait::Dart;
                c.locomotionClock = std::max(c.locomotionClock, .65f);
                avoidNormal = outDir;
                if (alarm > .08f)
                    c.evasionDirection = outDir;
                avoiding = true;
            } else if (exploring) {
                V2 goal = mouthDistance < 54.f ? grottoNooks()[leftDen ? 0 : 1] : mouth;
                V2 dir = norm(goal - c.p);
                if (grottoSDF(c.p + dir * 65.f) < radius + 10.f)
                    dir = steerClearDirection(c.p, dir, radius + 4.f, c.depth, 95.f);
                heading = std::atan2(dir.y, dir.x);
                cruise = 30.f;
                habitat *= .5f;
                avoiding = true;
            } else if (!inKrakenDen && (turnRight || turnLeft)) {
                // Side walls prompt a short inward excursion, rather than a
                // vertical orbit. Lift gently out of bottom/top corners as well.
                float horizontal = std::max(28.f, std::abs(c.v.x));
                float vertical = c.v.y * .3f;
                if (surfaceFloor(c.p.x, c.depth) - c.p.y < 115.f)
                    vertical = std::min(vertical, -18.f);
                else if (c.p.y - surfaceCeiling(c.p.x) < 100.f)
                    vertical = std::max(vertical, 18.f);
                heading = std::atan2(vertical, turnRight ? horizontal : -horizontal);
                cruise = std::max(28.f, cruise);
                c.turnAngle = heading;
                c.gait = FishGait::Dart;
                c.locomotionClock = .65f + .4f * random01(c.id * 227);
                avoidNormal = {turnRight ? 1.f : -1.f, 0.f};
                if (alarm > .08f)
                    c.evasionDirection = rotate({1.f, 0.f}, heading);
                avoiding = true;
            } else {
                V2 hereN, aheadN;
                float gapHere = clearance(bodyCentre(c), hereN, c.depth) - radius;
                float gapAhead = clearance(bodyCentre(c) + c.v * (inKrakenDen ? .55f : .85f), aheadN, c.depth) - radius;
                float hereLim = inKrakenDen ? 20.f : 32.f;
                float aheadLim = inKrakenDen ? 28.f : 55.f;
                bool closeRock = gapHere < hereLim || (length(habitat) > 25.f && gapAhead < aheadLim);
                if (closeRock) {
                    V2 normal = gapHere < gapAhead ? hereN : aheadN;
                    V2 headDir = rotate({1, 0}, heading);
                    bool alreadyEscaping = c.gait == FishGait::Dart && c.locomotionClock > .08f &&
                                           dot(rotate({1, 0}, c.turnAngle), normal) > .25f;
                    if (alreadyEscaping) {
                        // Keep the committed open-water escape heading un-flattened until clear of the rock pocket!
                        heading = c.turnAngle;
                        cruise = inKrakenDen ? clamp(cruise, 20.f, 28.f) : std::max(32.f, cruise);
                        avoidNormal = normal;
                        avoiding = true;
                    } else if (dot(headDir, normal) < -.12f || dot(c.v, normal) < -8.f || gapHere < 18.f) {
                        V2 tangent{-normal.y, normal.x};
                        float side = dot(c.v, tangent);
                        if (std::abs(side) < 3.f)
                            side = (hash(c.id) & 1) ? 1.f : -1.f;
                        if (side < 0)
                            tangent *= -1;
                        V2 rawDir = norm(tangent + normal * (inKrakenDen ? .62f : .45f));
                        float probe = inKrakenDen ? 95.f : 175.f;
                        V2 direction = (biome == 3 || biome == 2 || gapHere < 24.f)
                                           ? steerClearDirection(bodyCentre(c), rawDir, radius + 5.f, c.depth, probe)
                                           : rawDir;
                        heading = std::atan2(direction.y, direction.x);
                        cruise = inKrakenDen ? 22.f : std::max(28.f, cruise);
                        if (biome == 3 || gapHere < 24.f) {
                            c.turnAngle = heading;
                            c.desiredSpeed = inKrakenDen ? 24.f : std::max(c.desiredSpeed, 38.f);
                            c.gait = FishGait::Dart;
                            c.locomotionClock = .75f + .45f * random01(c.id * 229u + (++c.decisions) * 31u);
                        }
                        avoidNormal = normal;
                        avoiding = true;
                    }
                }
            }
            if (!avoiding) {
                // Prefer broad, shallow courses without clamping velocity or
                // body orientation. Feeding and escape can still take fish up
                // and down the water column, and wall steering takes priority.
                float horizontal = std::cos(heading);
                if (std::abs(horizontal) < .2f)
                    horizontal = std::cos(c.angle);
                float axis = horizontal < 0 ? pi : 0;
                float pitch = std::remainder(heading - axis, 2 * pi);
                float incline = feeding ? .95f : .48f + .28f * random01(c.id * 211);
                float preferredPitch = incline * std::tanh(pitch / incline);
                if (schooling == SchoolingProfile::Ripple && neighbors && !feeding && !startled &&
                    c.gait == FishGait::Forage) {
                    // A crest travels along the shoal. Fish power into the rise and
                    // ease over it, with a small individual delay. Steer the stroke
                    // so currents, separation and obstacle avoidance still apply.
                    float groupPhase = 2 * pi * random01(bSeed + c.groupId * 997u);
                    float wave = .94f * time + groupPhase + .48f * std::sin(.37f * time + groupPhase) -
                                 .008f * c.p.x + .22f * (boldness - .5f);
                    float strength = clamp(neighbors * .5f);
                    float tilt = (horizontal < 0 ? .68f : -.68f) * std::sin(wave);
                    preferredPitch = mix(preferredPitch, tilt, strength * .84f);
                    cruise *= 1.f + strength * .38f * std::cos(wave);
                }
                heading -= (pitch - preferredPitch) * (1 - alarm);
            }
            // Bursts have distinct power and recovery strokes. The tail relaxes while momentum carries
            // the fish on, and a feeding turn or startle can interrupt a glide immediately.
            bool powering = startled || c.gait == FishGait::Dart || avoiding || feeding;
            float drive = powering                    ? clamp(.48f + cruise * .005f)
                          : c.gait == FishGait::Coast ? .025f
                                                      : .22f + .007f * cruise;
            c.swimDrive = mix(c.swimDrive, drive, 1.f - std::exp(-dt * (drive > c.swimDrive ? 15.f : 6.f)));
            float response = powering ? 11.f : c.gait == FishGait::Coast ? .12f : 2.f;
            float stroke = 1.f + .14f * c.swimDrive * std::sin(2.f * c.phase);
            force += limit((rotate({cruise * stroke * c.projection, 0}, heading) - c.v) * response,
                           powering ? 520.f : 65.f);
            c.activity = std::max(c.activity, startled                    ? 1.f
                                              : c.gait == FishGait::Dart  ? .9f
                                              : c.gait == FishGait::Coast ? .02f
                                                                          : .3f);
            if (feeding)
                c.activity = std::max(c.activity, c.feedingExcitement);
            if (neighbors) {
                float alignGain =
                    schooling == SchoolingProfile::Tight    ? (c.gait == FishGait::Coast ? .45f : 1.15f)
                    : schooling == SchoolingProfile::Ripple ? 1.35f
                    : schooling == SchoolingProfile::Loose  ? .1f
                                                            : (c.gait == FishGait::Coast ? .08f : .35f);
                float cohereRadius = schooling == SchoolingProfile::Tight    ? 32.f
                                     : schooling == SchoolingProfile::Ripple ? 24.f
                                     : schooling == SchoolingProfile::Loose  ? 115.f
                                                                             : 65.f;
                float cohereGain = schooling == SchoolingProfile::Tight    ? .26f
                                   : schooling == SchoolingProfile::Ripple ? .34f
                                   : schooling == SchoolingProfile::Loose  ? .025f
                                                                           : .08f;
                float targetSpeed = schooling == SchoolingProfile::Tight ? mix(length(c.v), length(align) / neighbors, .35f)
                                                                         : length(c.v);
                alignGain *= mix(.8f, 1.4f, sociability);
                force += (norm(align) * targetSpeed - c.v) * alignGain * (1 - .85f * alarm);
                V2 centre = cohere / float(neighbors) - c.p;
                // Give a ripple room to travel down a long, shallow school.
                if (schooling == SchoolingProfile::Ripple)
                    centre.x *= .36f;
                float centreDist = length(centre);
                if (centreDist > cohereRadius && !avoiding)
                    force += limit(centre, 110) * (cohereGain * (1 - alarm) * mix(.8f, 1.4f, sociability));
            }
            // Stragglers can catch the edge of a passing school after a split. Aim slightly ahead
            // of a single nearby companion so separate schools can still drift apart.
            if (neighbors < 2 && companion >= 0 && !powering && length(habitat) < 5.f) {
                const auto &peer = previous[companion];
                float pull = mix(4.f, 18.f, sociability) * (schooling == SchoolingProfile::Loose ? .35f : 1.f);
                force += norm(peer.p + peer.v * .6f - c.p) * (pull * (1.f - .5f * neighbors));
            }
            V2 safeEscape = escape;
            if (avoiding && length(avoidNormal) > .5f) {
                // Never let predator/octopus alarm pin a shoal fish against a rock wall or inside a nook!
                float intoWall = dot(safeEscape, avoidNormal);
                if (intoWall < 0.f) {
                    safeEscape = rotate({length(escape), 0.f}, heading);
                    c.evasionDirection = norm(safeEscape);
                }
            }
            force += limit(grad * 180, 12) * (.25f + 1 - c.energy) + safeEscape * 160;
            if (biome == 7) {
                force = nurserySteering(c, force, boldness, dt);
            } else if (biome == 5) {
                // Yield to nearby stipes at our own depth. Startled fish tuck
                // into the fringe of a blade further back in the water.
                V2 refuge{};
                float nearest = 220.f;
                for (const auto &k : kelp) {
                    if (k.depth < .3f || c.p.y < k.nodes.back().y || c.p.y > k.nodes.front().y)
                        continue;
                    V2 delta = k.atHeight(c.p.y) - c.p;
                    float dx = std::abs(delta.x);
                    if (std::abs(c.depth - k.depth) < .085f)
                        force.x -= clamp(delta.x / 12.f, -1, 1) * 36.f * clamp(1.f - dx / 56.f);
                    else if (dx < nearest) {
                        nearest = dx;
                        refuge = delta;
                    }
                }
                if (c.fear > .25f)
                    force += limit(refuge, 38.f) * c.fear;
            } else if (c.fear > .25f) {
                const Plant *refuge = nullptr;
                float best = 300 * 300;
                for (const auto &plant : plants) {
                    float flY = biome == 0 ? surfaceFloor(plant.x, plant.depth) : substrate(plant.x);
                    V2 target{plant.x, flY - plant.height * .45f};
                    float d2 = dot(target - c.p, target - c.p);
                    if (d2 < best) {
                        best = d2;
                        refuge = &plant;
                    }
                }
                if (refuge) {
                    float flY = biome == 0 ? surfaceFloor(refuge->x, refuge->depth) : substrate(refuge->x);
                    force += norm(V2{refuge->x, flY - refuge->height * .45f} - c.p) * (35 * c.fear);
                }
            }
            c.energy -= dt * .035f;
        } else if (c.species == Species::Medusa) {
            if (length(c.destination - c.p) < 100 || c.rest <= 0) {
                float margin = std::min(160.f, width * .12f);
                // Deep excursions are followed by a climb into open water.
                float targetHeight = random01(c.id + uint32_t(time) * 317);
                float destinationY =
                    c.p.y > worldH * .6f ? 230 + targetHeight * 330 : 250 + targetHeight * 560;
                float destX = margin + random01(c.id + uint32_t(time) * 71) * (width - 2 * margin);
                float ceilY = surfaceCeiling(destX) + 120.f;
                float floorY = surfaceFloor(destX, c.depth) - 140.f;
                c.destination = {destX, floorY > ceilY ? clamp(destinationY, ceilY, floorY) : (ceilY + floorY) * .5f};
                c.rest = (18 + random01(c.id + uint32_t(time)) * 18) * widthScale;
            }
            c.rest -= dt;
            // A buoyant bell stays above its oral arms, including while settling.
            // Steering tilts the bell; it never flips it toward a lower waypoint.
            float desiredTilt =
                clamp((c.destination.x - c.p.x) * .0015f + flow.x * .009f + habitat.x * .016f, -.55f, .55f);
            c.angularVelocity += (3.2f * (desiredTilt - c.angle) - 3.1f * c.angularVelocity) * dt;
            c.angularVelocity = clamp(c.angularVelocity, -.42f, .42f);
            c.angle = clamp(c.angle + c.angularVelocity * dt, -.65f, .65f);
            // Occasional slow axial rotation lets the bell and trailing veil
            // turn lazily in 3D, pausing and reversing gently with drift.
            float spinWave = std::sin(time * .11f + c.id * 2.3f) * std::sin(time * .27f + c.id * .9f);
            float desiredSpin = clamp(spinWave * .42f + c.angularVelocity * .55f + flow.x * .004f, -.45f, .45f);
            if (std::abs(desiredSpin) < .06f)
                desiredSpin = 0;
            c.yawVelocity = mix(c.yawVelocity, desiredSpin, 1 - std::exp(-dt * .9f));
            c.bodyYaw = std::fmod(c.bodyYaw + c.yawVelocity * dt, 2 * pi);
            if (c.bodyYaw < 0)
                c.bodyYaw += 2 * pi;
            float drive =
                clamp((c.p.y - c.destination.y + 85) / 170, .035f, 1) * clamp((c.p.y - 90) / 120, .025f, 1);
            c.swimDrive = mix(c.swimDrive, drive, 1 - std::exp(-dt * 1.7f));
            auto pulse = medusaStroke(c.phase);
            c.stroke = pulse.contraction * (.25f + .75f * c.swimDrive);
            c.activity = pulse.jet * c.swimDrive;
            // The loose skirt trails the water while the dome alternately
            // opens and cups, even during long glides between swimming jets.
            V2 slip = rotate(flow - c.v, -c.angle);
            float swell = c.age * (.67f + .26f * random01(c.id * 89u)) + c.id * 1.7f;
            V2 drift{clamp(slip.x / 24.f + .35f * std::cos(swell), -1.f, 1.f),
                     clamp(.72f * std::sin(swell) - slip.y / 68.f, -1.f, 1.f)};
            c.bellDrift = mix(c.bellDrift, drift, 1.f - std::exp(-dt * 1.8f));
            // A larger bell produces a stronger jet. Apply acceleration only
            // during contraction, leaving the recovery phase free to coast.
            if (biome == 0)
                updateBellLight(c, previous, dt);
            if (biome == 0 || biome == 1)
                driftBell(c, dt, width, bSeed, preference, biome);
            float thrust =
                172 * std::sqrt(physicalScale(c)) * c.projection * std::sqrt(1.f - c.zFacing * c.zFacing);
            force += rotate({0, -1}, c.angle) * (c.activity * thrust);
            force += V2{0, 11 * c.projection};
            c.energy -= dt * .02f;
        } else if (c.species == Species::Hunter) {
            float pulse = std::pow(std::max(0.f, std::sin(c.phase * .65f)), 8);
            float hunt = clamp((.9f - c.energy) * 3);
            V2 forward = rotate({1, 0}, c.angle);
            c.rest -= dt;
            c.locomotionClock = std::max(0.f, c.locomotionClock - dt);
            auto pickPatrol = [&](V2 bias, bool straightAhead = false) {
                float marginX = std::min(180.f, width * .12f);
                uint32_t s = hash(c.id * 97 + uint32_t(time * 7) + c.decisions * 31);
                c.decisions++;
                float fx = clamp(c.p.x + bias.x * (380.f * widthScale), marginX, width - marginX);
                float fTop = surfaceCeiling(fx) + 95.f;
                float fBot = surfaceFloor(fx, c.depth) - 110.f;
                V2 forwardTarget{fx, fBot > fTop ? clamp(c.p.y + bias.y * 300, fTop, fBot) : (fTop + fBot) * .5f};
                if (straightAhead && length(bias) > .1f) {
                    c.destination = forwardTarget;
                    c.rest = (6 + random01(s + 31) * 6) * widthSqrt;
                    return;
                }
                float cx = marginX + random01(s) * std::max(40.f, width - 2 * marginX);
                float cTop = surfaceCeiling(cx) + 95.f;
                float cBot = surfaceFloor(cx, c.depth) - 110.f;
                V2 candidate{cx, cBot > cTop ? clamp(170 + random01(s + 17) * (worldH - 410), cTop, cBot)
                                             : (cTop + cBot) * .5f};
                if (length(bias) > .1f) {
                    candidate = mix(candidate, forwardTarget, .38f);
                    float mTop = surfaceCeiling(candidate.x) + 95.f;
                    float mBot = surfaceFloor(candidate.x, c.depth) - 110.f;
                    candidate.y = mBot > mTop ? clamp(candidate.y, mTop, mBot) : (mTop + mBot) * .5f;
                }
                c.destination = candidate;
                c.rest = (8 + random01(s + 31) * 8) * widthSqrt;
            };
            if (length(c.destination - c.p) < 130 || c.rest <= 0)
                pickPatrol(forward);
            // Smoothly sum all nearby boundary pressures so corners produce a
            // steady inward escape vector instead of flipping between wall normals.
            V2 boundary{};
            V2 ahead = bodyCentre(c) + forward * (bodyRadius(c) * 2.6f);
            float margin = 125.f + bodyRadius(c);
            boundary.x += clamp(1 - (ahead.x - 22) / margin) * 3.f;
            boundary.x -= clamp(1 - (width - 22 - ahead.x) / margin) * 3.f;
            boundary.y += clamp(1 - (ahead.y - surfaceCeiling(ahead.x)) / margin) * 3.f;
            boundary.y -= clamp(1 - (surfaceFloor(ahead.x, c.depth) - ahead.y) / margin) * 3.f;
            V2 hereNormal;
            float gapHere = clearance(bodyCentre(c), hereNormal, c.depth) - bodyRadius(c);
            float edgePressure = length(boundary);
            V2 inward = edgePressure > .05f ? norm(boundary)
                                            : norm(V2{width * .5f - c.p.x, worldH * .45f - c.p.y});
            bool headingIntoEdge = (edgePressure > .85f || gapHere < 75) && dot(forward, inward) < .25f;
            bool trappedAgainstGlass = gapHere < 20 && dot(forward, hereNormal) < -.3f;
            // Tight-radius C-turn pivot: primarily triggered near screen edges to
            // return smoothly to open water, strictly < 180 deg and cooled down so
            // it never repeats or spins on the spot.
            if (!c.swimming && (c.locomotionClock <= 0 || trappedAgainstGlass) && headingIntoEdge) {
                c.swimming = true;
                V2 openTarget = norm(inward + rotate(inward, ((hash(c.id + c.decisions) & 1) ? .25f : -.25f)) * .3f);
                float targetAngle = std::atan2(openTarget.y, openTarget.x);
                float span = std::remainder(targetAngle - c.angle, 2 * pi);
                if (std::abs(span) > 2.45f)
                    span = std::copysign(2.45f, std::abs(c.angularVelocity) > .12f
                                                    ? c.angularVelocity
                                                    : ((hash(c.id) & 1) ? 1.f : -1.f));
                float priorSpin = (c.bodyYaw * span > 0.f) ? std::min(1.2f, std::abs(c.bodyYaw)) : 0.f;
                c.turnElapsed = priorSpin;
                if (std::abs(span) > 2.45f - priorSpin)
                    span = std::copysign(std::max(.4f, 2.45f - priorSpin), span);
                c.turnAngle = std::remainder(c.angle + span, 2 * pi);
                c.turnStartYaw = span >= 0 ? 1.f : -1.f;
                c.bodyYaw = 0;
            }
            float desiredOmega = 0;
            bool pivoting = c.swimming;
            if (pivoting) {
                float rem = std::remainder(c.turnAngle - c.angle, 2 * pi);
                // Keep turning in the committed direction and guarantee < 180 deg
                // total including angular-inertia coast.
                float signedRem = rem * c.turnStartYaw;
                float budgetLeft = 2.45f - c.turnElapsed;
                if (signedRem <= .2f || budgetLeft <= .05f) {
                    c.swimming = false;
                    c.locomotionClock = 4.8f;
                    c.bodyYaw = 0;
                    c.angularVelocity *= .35f;
                    V2 escapeHeading = rotate({1, 0}, c.angle);
                    pickPatrol(escapeHeading, true);
                    pivoting = false;
                } else {
                    float pivotRate = 2.1f;
                    desiredOmega = c.turnStartYaw * clamp(std::min(signedRem, budgetLeft) * 2.8f, .45f, pivotRate);
                }
            }
            V2 steerVec{};
            if (!pivoting) {
                // In open water, patrol smoothly in wide arcs; never pivot tightly
                // on the spot or chase prey in circles.
                bool recovering = c.locomotionClock > 2.6f;
                V2 patrolDir = norm(c.destination - c.p);
                V2 intent = rotate(patrolDir, wander * .06f);
                bool chasing = false;
                if (prey >= 0 && !recovering) {
                    V2 toPrey = norm(previous[prey].p - c.p);
                    if (dot(forward, toPrey) > -.2f || std::abs(c.bodyYaw) < 1.1f) {
                        intent = toPrey * (1.25f + .75f * hunt);
                        chasing = true;
                    }
                }
                V2 avoid = boundary * 2.f + habitat * .035f + limit(separate, 110.f) * .02f;
                steerVec = intent + avoid;
                float desiredAngle = length(steerVec) > .01f ? std::atan2(steerVec.y, steerVec.x) : c.angle;
                float delta = std::remainder(desiredAngle - c.angle, 2 * pi);
                float maxRate = recovering ? .42f : (chasing ? 1.15f : .85f);
                desiredOmega = clamp(delta * 1.9f, -maxRate, maxRate);
                // Prevent repeated circling in open water: break off well before
                // 180 deg and glide forward cleanly.
                if (std::abs(c.bodyYaw) > 2.0f && desiredOmega * c.bodyYaw > 0) {
                    c.locomotionClock = 3.8f;
                    c.bodyYaw = 0;
                    pickPatrol(forward, true);
                    desiredOmega = 0;
                }
            }
            c.angularVelocity = mix(c.angularVelocity, desiredOmega, 1 - std::exp(-dt * 4.5f));
            float stepAngle = c.angularVelocity * dt;
            c.angle = std::remainder(c.angle + stepAngle, 2 * pi);
            if (pivoting)
                c.turnElapsed += std::abs(stepAngle);
            else if (std::abs(c.angularVelocity) > .18f) {
                if (c.bodyYaw * stepAngle < 0)
                    c.bodyYaw = stepAngle;
                else
                    c.bodyYaw += stepAngle;
            } else
                c.bodyYaw *= std::exp(-dt * 2.5f);
            forward = rotate({1, 0}, c.angle);
            float align = (prey >= 0 && !pivoting) ? clamp(dot(forward, norm(previous[prey].p - c.p))) : 0;
            float turnEffort = clamp(std::abs(c.angularVelocity) / 2.2f);
            float cruiseThrust = (pivoting ? 16.f : 29.f) * (1 - .25f * turnEffort);
            float strike = pivoting ? 0 : pulse * hunt * (align * align) * clamp(1 - edgePressure * .6f);
            force += forward * ((cruiseThrust + 195 * strike) * c.projection);
            c.activity = strike;
            c.energy -= dt * .018f;
            float reach = prey >= 0 ? bodyRadius(c) + bodyRadius(previous[prey]) + 5 : 0;
            if (prey >= 0 && preyD < reach * reach && c.energy < .85f &&
                std::find(caught.begin(), caught.end(), prey) == caught.end()) {
                caught.push_back(prey);
                c.energy = 1;
                stats.captures++;
            }
        } else if (c.species == Species::Eel) {
            force += steerEel(c, dt, habitat, escape);
            if (c.eelMode == EelMode::Explore)
                habitat *= .15f; // The skull's broad 2D avoidance zone overlaps the shoulder opening.
            c.energy -= dt * (.012f + .009f * c.swimDrive);
        } else if (c.species == Species::Snook) {
            // Burst-and-glide ambush cruiser: measured tail beats alternate with
            // smooth coasting glides across open channels, banking gently into turns.
            c.rest -= dt;
            float marginX = std::min(165.f, width * .14f);
            float top = surfaceCeiling(c.p.x) + 105.f;
            float bot = surfaceFloor(c.p.x, c.depth) - 115.f;
            if (biome == 7)
                bot = std::min(bot, mangroveBed(c.p.x, c.depth) - 105.f);
            auto pickSnookDest = [&]() {
                uint32_t k = hash(c.id * 419u + (++c.decisions) * 137u + uint32_t(time * 5.f) + bSeed);
                for (int attempt = 0; attempt < 8; ++attempt) {
                    float dirX = c.p.x < width * .32f   ? 1.f
                                 : c.p.x > width * .68f ? -1.f
                                                        : ((hash(k + uint32_t(attempt) * 11u) & 1u) ? 1.f : -1.f);
                    float dx = dirX * (320.f + random01(k + uint32_t(attempt) * 19u) * (width * .45f));
                    float tx = clamp(c.p.x + dx, marginX, width - marginX);
                    float tTop = surfaceCeiling(tx) + 105.f;
                    float tBot = surfaceFloor(tx, c.depth) - 115.f;
                    if (biome == 7)
                        tBot = std::min(tBot, mangroveBed(tx, c.depth) - 105.f);
                    float ty = tBot > tTop ? mix(tTop, tBot, .18f + .64f * random01(k + uint32_t(attempt) * 31u))
                                           : (tTop + tBot) * .5f;
                    V2 cn;
                    bool clear = clearance({tx, ty}, cn, c.depth) > bodyRadius(c) + 28.f;
                    if (clear && biome == 6 && !whaleBones.empty())
                        clear = whaleBones.distance({tx, ty}, whaleZ(c.depth)) > bodyRadius(c) + 22.f;
                    if (clear) {
                        c.destination = {tx, ty};
                        c.rest = 5.5f + 6.5f * random01(k + 7u);
                        return;
                    }
                }
                c.destination = {width * .5f, bot > top ? (top + bot) * .5f : 420.f};
                c.rest = 4.5f;
            };
            V2 toDest = c.destination - c.p;
            if (length(toDest) < 120.f || c.rest <= 0.f)
                pickSnookDest();
            // Occasionally drift slightly toward a nearby shoal to prowl, without chasing in circles.
            V2 goal = c.destination;
            float prowl = 0.f;
            if (c.fear < .15f) {
                float bestSq = 280.f * 280.f;
                for (const auto &other : previous) {
                    if (other.species != Species::Shoal || other.cooldown > 0)
                        continue;
                    if (spatialContact(biome, c.species, other.species) &&
                        depthSeparation(old, other, biome) > 120.f)
                        continue;
                    V2 d = other.p - c.p;
                    float d2 = dot(d, d);
                    if (d2 < bestSq && d2 > 75.f * 75.f) {
                        bestSq = d2;
                        goal = mix(c.destination, other.p, .38f);
                        prowl = .55f;
                    }
                }
            }
            V2 desiredDir = norm(goal - c.p);
            float burstWave = .5f + .5f * std::sin(time * 1.15f + c.id * 2.1f + .55f * std::sin(time * .52f));
            bool turningNow = c.turnElapsed < c.turnDuration;
            float turnU = turningNow ? clamp(c.turnElapsed / std::max(.05f, c.turnDuration)) : 1.f;
            float turnBrake = turningNow ? std::sin(turnU * pi) : 0.f;
            float exitKick = turningNow ? smooth((turnU - .68f) / .32f) * .45f : 0.f;
            float effort = clamp((.18f + .62f * smooth((burstWave - .18f) * 1.55f)) * (1.f - .42f * turnBrake) +
                                 exitKick + .35f * c.fear + .18f * prowl);
            c.swimDrive = mix(c.swimDrive, effort, 1.f - std::exp(-dt * 3.0f));
            c.activity = mix(c.activity, std::max(prowl, c.swimDrive * .75f), 1.f - std::exp(-dt * 2.5f));
            float targetSpeed = (34.f + 56.f * c.swimDrive + 42.f * c.fear) * (1.f - .32f * turnBrake) *
                                mix(1.f, c.projection, .65f);
            V2 desiredVel = desiredDir * targetSpeed + escape * 115.f;
            if (c.p.y < top)
                desiredVel.y += (top - c.p.y) * 1.4f;
            if (c.p.y > bot)
                desiredVel.y -= (c.p.y - bot) * 1.4f;
            force += limit((desiredVel - c.v) * (turningNow ? 1.85f : 2.4f), 175.f);
            c.energy -= dt * (.014f + .010f * c.swimDrive);
        } else if (c.species == Species::Ribbon) {
            force += steerRibbon(c, dt, wander, habitat) + limit(grad * 100, 18) + escape * 65;
            c.energy -= dt * .025f;
        } else if (c.species == Species::Squid) {
            // Showcase Pelagic Squid: streamlined mantle-first fin-sculling & 3-beat breathing jetting,
            // smooth lookahead obstacle steering, loose paired echelon cruising, curious slow arms-first
            // hover inspection, reactive chromatophore colour ripples, siphon jet vortex rings & ink dart.
            c.inkCooldown = std::max(0.f, c.inkCooldown - dt);
            c.chromaCooldown = std::max(0.f, c.chromaCooldown - dt);
            c.modeTimer -= dt;
            c.flashEnergy *= std::exp(-dt * 1.65f);
            c.skinPlayEnergy = std::max(0.f, c.skinPlayEnergy - dt * .34f);
            c.skinPlayTimer -= dt;
            float scale = creatureScale(c);
            float rad = bodyRadius(c);
            V2 fwd = rotate({1.f, 0.f}, c.angle);
            int ownSlot = group ? group->colorSlot : speciesSpec(Species::Squid).defaultColorSlot;

            auto triggerChromaRipple = [&](float rippleDir, int slot, float flashBoost, float cd = 2.6f) {
                c.skinPlayEnergy = 1.f;
                c.skinPlaySlot = std::clamp(slot, 0, 5);
                c.chromaRippleDir = rippleDir >= 0.f ? 1.f : -1.f;
                c.flashEnergy = std::max(c.flashEnergy, flashBoost);
                c.chromaCooldown = std::max(c.chromaCooldown, cd);
            };
            auto emitSiphonJetWash = [&](float) {};

            // Scan surroundings for partner squid, close creature contacts, and curious hover targets.
            int partnerIdx = -1;
            float partnerDist = 1e9f;
            float nearCreatureDist = 1e9f;
            V2 nearCreaturePos{};
            float curiousDist = 250.f;
            V2 curiousPos{};
            bool hasCurious = false;
            for (const auto &b : blooms) {
                float bd = length(b.p - c.p);
                if (bd < curiousDist) {
                    curiousDist = bd;
                    curiousPos = b.p;
                    hasCurious = true;
                }
            }
            for (size_t oi = 0; oi < previous.size(); oi++) {
                const auto &other = previous[oi];
                if (other.id == c.id || other.cooldown > 0)
                    continue;
                float zDist = (biome == 6 || biome == 2) ? depthSeparation(c, other, biome) : 0.f;
                float od = std::hypot(length(other.p - c.p), zDist);
                if (other.species == Species::Squid) {
                    if (od < partnerDist && (biome != 6 || std::abs(c.depth - other.depth) < .24f)) {
                        partnerDist = od;
                        partnerIdx = int(oi);
                    }
                    // Sympathetic chromatophore ripple & bioluminescence dialogue between nearby squids!
                    if (od < 230.f && other.flashEnergy > .42f) {
                        c.flashEnergy = std::max(c.flashEnergy, other.flashEnergy * .65f);
                        c.gazeTarget = other.p;
                    }
                    if (od < 210.f && other.skinPlayEnergy > .58f && c.chromaCooldown <= 0.f) {
                        V2 toOther = od > 1.f ? (other.p - c.p) / od : fwd;
                        float rDir = dot(toOther, fwd) >= 0.f ? 1.f : -1.f;
                        triggerChromaRipple(rDir, other.skinPlaySlot, .32f, 2.8f);
                        c.gazeTarget = other.p;
                    }
                } else {
                    if (od < nearCreatureDist) {
                        nearCreatureDist = od;
                        nearCreaturePos = other.p;
                    }
                    if ((other.species == Species::Shoal || other.species == Species::Shrimp) &&
                        od < curiousDist * .92f) {
                        curiousDist = od;
                        curiousPos = other.p;
                        hasCurious = true;
                    }
                }
            }

            // Reactive chromatophore ripple when brushing close to a rock, volcanic spire, or another creature!
            V2 rockN{};
            float rockGap = clearance(bodyCentre(c), rockN, c.depth) - rad;
            bool nearSpireFace = biome == 2 && c.p.y > massifSurface(c.p.x) - 46.f;
            if (c.chromaCooldown <= 0.f && (rockGap < 44.f || nearSpireFace)) {
                V2 surfPush = nearSpireFace ? V2{-.45f, -.89f} : rockN;
                float rDir = dot(fwd, surfPush) >= 0.f ? 1.f : -1.f;
                uint32_t ch = hash(c.id * 409u + uint32_t(time * 7.f) + bSeed);
                int slot = (ownSlot + 1 + int(ch % 5u)) % 6;
                triggerChromaRipple(rDir, slot, .12f, 3.8f);
            } else if (c.chromaCooldown <= 0.f && nearCreatureDist < rad + 48.f) {
                V2 toOther = nearCreatureDist > 1.f ? (nearCreaturePos - c.p) / nearCreatureDist : fwd;
                float rDir = dot(fwd, toOther) >= 0.f ? 1.f : -1.f;
                uint32_t ch = hash(c.id * 613u + uint32_t(time * 11.f) + bSeed);
                int slot = (ownSlot + 2 + int(ch % 4u)) % 6;
                triggerChromaRipple(rDir, slot, .14f, 3.6f);
                c.gazeTarget = nearCreaturePos;
            } else if (c.cephMode == CephMode::FinHover && c.skinPlayTimer <= 0.f && c.skinPlayEnergy <= .02f) {
                // Quiet passing-cloud chromatophore mood drift while hovering in the dark.
                uint32_t ch = hash(c.id * 733u + uint32_t(time * 3.f) + bSeed);
                c.skinPlaySlot = (ownSlot + 1 + int(ch % 5u)) % 6;
                c.chromaRippleDir = (ch & 1u) ? 1.f : -1.f;
                c.skinPlayEnergy = .74f;
                c.skinPlayTimer = 8.5f + random01(ch + 1) * 10.5f;
            }

            auto pickSquidDest = [&](bool farJump, bool armsFirst = false) {
                uint32_t s = hash(c.id * 193u + uint32_t(time * 9.f) + (++c.decisions) * 73u + bSeed);
                c.partnerId = 0;
                c.squidLoopTurn = false;
                V2 curTravel = armsFirst ? fwd : (fwd * -1.f);
                // Occasionally adopt a loose parallel echelon cruise alongside a partner moving the same way!
                if (!armsFirst && partnerIdx >= 0 && partnerDist > 110.f && partnerDist < 460.f &&
                    previous[size_t(partnerIdx)].partnerId != c.id &&
                    (previous[size_t(partnerIdx)].cephMode == CephMode::BiDirCruise ||
                     previous[size_t(partnerIdx)].cephMode == CephMode::MantleJet)) {
                    const auto &p = previous[size_t(partnerIdx)];
                    V2 pTravel = length(p.v) > 8.f ? norm(p.v) : rotate({-1.f, 0.f}, p.angle);
                    if (dot(curTravel, pTravel) > .15f && random01(s + 17) < .38f) {
                        c.partnerId = p.id;
                        return;
                    }
                }
                float marginX = std::min(180.f, width * .12f);
                float minDist = (farJump ? 420.f : 290.f) * std::min(widthScale, 2.2f);
                float minClear = rad + 84.f;
                float boneMargin = biome == 6 ? (std::max(rad, 24.f * physicalScale(c)) + 26.f) : 0.f;
                auto pathClear = [&](V2 dest) {
                    V2 cn;
                    if (clearance(dest, cn, c.depth) < minClear)
                        return false;
                    if (biome == 6 && !whaleBones.empty() && whaleBones.distance(dest, whaleZ(c.depth)) < boneMargin + 18.f)
                        return false;
                    for (float f : {.25f, .50f, .75f}) {
                        V2 mid = mix(c.p, dest, f);
                        if (clearance(mid, cn, c.depth) < rad + 48.f)
                            return false;
                        if (biome == 6 && !whaleBones.empty() && whaleBones.distance(mid, whaleZ(c.depth)) < boneMargin)
                            return false;
                    }
                    return true;
                };
                // In Whale Fall, squid on mid or rear planes explore open-water skeleton
                // landmarks — including entering the hollow ribcage through its open eastern
                // mouth and gliding right behind the ribcage on the rear plane.
                if (biome == 6 && !farJump && c.depth >= -.36f && c.depth <= .72f && random01(s + 23) < .58f) {
                    float ws = whaleScale(width), cx = width * .5f;
                    struct Landmark {
                        float x, lift;
                        float minD, maxD;
                    };
                    // If already near the open eastern chest mouth or inside the chest on a mid plane,
                    // prioritize gliding straight into/through the open hollow chest interior!
                    bool atChestSide = c.depth >= .18f && c.depth <= .48f && c.p.y > 540.f &&
                                       c.p.x > cx + 40.f * ws && c.p.x < cx + 420.f * ws;
                    if (atChestSide && random01(s + 29) < .72f) {
                        bool insideChest = c.p.x < cx + 220.f * ws;
                        V2 cand{cx + (insideChest ? 335.f : 95.f) * ws + (random01(s + 31) - .5f) * 65.f * ws,
                                whaleBed - (insideChest ? 165.f : 135.f) * ws + (random01(s + 33) - .5f) * 35.f * ws};
                        cand.y = clamp(cand.y, surfaceCeiling(cand.x) + std::max(105.f, rad + 45.f),
                                       surfaceFloor(cand.x, c.depth) - std::max(95.f, rad + 45.f));
                        if (length(cand - c.p) > 110.f && pathClear(cand)) {
                            c.destination = cand;
                            V2 dir = norm(cand - c.p);
                            c.squidSteerDir = dir;
                            c.squidBackward = dot(dir, fwd) < 0.f;
                            if (!c.squidBackward && c.cephMode == CephMode::MantleJet)
                                c.cephMode = CephMode::BiDirCruise;
                            return;
                        }
                    }
                    static constexpr Landmark sites[] = {
                        {-270.f, 365.f, .24f, .72f},  // Open water directly over skull brow & eye socket
                        {-460.f, 310.f, .16f, .72f},  // Open flank left of the skull
                        {60.f, 435.f, .10f, .72f},    // Open arch above dorsal neural spines
                        {345.f, 175.f, .18f, .48f},   // Open eastern mouth beside the ribcage (chest staging!)
                        {95.f, 135.f, .18f, .46f},    // Hollow chest interior between front and rear ribs
                        {385.f, 290.f, -.34f, .56f},  // Open water over/behind mid spine
                        {70.f, 260.f, -.36f, -.18f},  // Directly behind the ribcage arches (visible through gaps!)
                        {-240.f, 235.f, -.36f, -.18f}, // Directly behind the skull and shoulder gap
                    };
                    unsigned start = hash(s + 37) % std::size(sites);
                    for (size_t k = 0; k < std::size(sites); ++k) {
                        const auto &site = sites[(start + k) % std::size(sites)];
                        if (c.depth < site.minD || c.depth > site.maxD)
                            continue;
                        V2 cand{clamp(cx + (site.x + (random01(s + 41 + uint32_t(k)) - .5f) * 90.f) * ws, marginX,
                                      width - marginX),
                                whaleBed - (site.lift + (random01(s + 53 + uint32_t(k)) - .5f) * 55.f) * ws};
                        cand.y = clamp(cand.y, surfaceCeiling(cand.x) + std::max(105.f, rad + 45.f),
                                       surfaceFloor(cand.x, c.depth) - std::max(95.f, rad + 45.f));
                        if (length(cand - c.p) > 130.f && pathClear(cand)) {
                            c.destination = cand;
                            V2 dir = norm(cand - c.p);
                            c.squidSteerDir = dir;
                            c.squidBackward = dot(dir, fwd) < 0.f;
                            if (!c.squidBackward && c.cephMode == CephMode::MantleJet)
                                c.cephMode = CephMode::BiDirCruise;
                            return;
                        }
                    }
                }
                // Favour long sweeping legs along the chosen travel axis; when blocked by a wall
                // or spire, reverse cleanly into the opposite swimming direction without spinning!
                float baseAng = std::atan2(curTravel.y, curTravel.x);
                float floorPad = (biome == 6 && c.depth < -.18f) ? std::max(95.f, rad + 55.f)
                                                                 : std::max(185.f, rad + 95.f);
                for (int attempt = 0; attempt < 20; attempt++) {
                    uint32_t salt = s + uint32_t(attempt) * 29u;
                    V2 cand{};
                    if (attempt < 12) {
                        float coneHalf = .82f;
                        float ang = baseAng + (random01(salt) - .5f) * 2.f * coneHalf;
                        float span = minDist * .72f + random01(salt + 1) * (farJump ? 480.f : 380.f) * widthScale;
                        float x = clamp(c.p.x + std::cos(ang) * span, marginX, width - marginX);
                        float top = surfaceCeiling(x) + std::max(125.f, rad + 65.f);
                        float bot = surfaceFloor(x, c.depth) - floorPad;
                        float rawY = c.p.y + std::sin(ang) * span * .60f;
                        float y = bot > top ? clamp(rawY, mix(top, bot, .10f), mix(top, bot, .92f)) : (top + bot) * .5f;
                        cand = {x, y};
                    } else {
                        // Wall/spire reversal: pick open water on the opposite side and flip travel
                        // direction (arms-first <-> mantle-first) instead of spinning in place.
                        float preferSide = c.p.x < width * .25f ? 1.f
                                           : (c.p.x > width * .75f ? -1.f : (random01(salt) > .5f ? 1.f : -1.f));
                        float span = minDist + random01(salt + 1) * (farJump ? 480.f : 380.f) * widthScale;
                        float x = clamp(c.p.x + preferSide * span, marginX, width - marginX);
                        float top = surfaceCeiling(x) + std::max(125.f, rad + 65.f);
                        float bot = surfaceFloor(x, c.depth) - floorPad;
                        float y = bot > top ? mix(top, bot, .14f + random01(salt + 2) * .76f) : (top + bot) * .5f;
                        cand = {x, y};
                    }
                    if (length(cand - c.p) >= minDist * .55f && pathClear(cand)) {
                        c.destination = cand;
                        V2 dir = norm(cand - c.p);
                        c.squidSteerDir = dir;
                        // Align travel direction (arms-first vs mantle-first) with destination hemisphere.
                        c.squidBackward = dot(dir, fwd) < 0.f;
                        if (!c.squidBackward && c.cephMode == CephMode::MantleJet)
                            c.cephMode = CephMode::BiDirCruise;
                        return;
                    }
                }
                float fbX = marginX + random01(s + 97) * std::max(40.f, width - 2.f * marginX);
                c.destination = {fbX, worldH * .40f};
                V2 dir = norm(c.destination - c.p);
                c.squidSteerDir = dir;
                c.squidBackward = dot(dir, fwd) < 0.f;
                if (!c.squidBackward && c.cephMode == CephMode::MantleJet)
                    c.cephMode = CephMode::BiDirCruise;
            };

            // Keep paired echelon target dynamically updated alongside our partner squid.
            if (c.partnerId != 0) {
                const Creature *partner = nullptr;
                for (const auto &other : previous)
                    if (other.id == c.partnerId && other.cooldown <= 0) {
                        partner = &other;
                        break;
                    }
                if (!partner || length(partner->p - c.p) > 520.f ||
                    (partner->cephMode != CephMode::BiDirCruise && partner->cephMode != CephMode::MantleJet)) {
                    c.partnerId = 0;
                } else {
                    V2 pTravel = length(partner->v) > 10.f ? norm(partner->v) : rotate({-1.f, 0.f}, partner->angle);
                    V2 pSide{-pTravel.y, pTravel.x};
                    float sideSign = (c.id > partner->id) ? 1.f : -1.f;
                    V2 ech = partner->p + pSide * (sideSign * 108.f) - pTravel * 48.f;
                    V2 cn;
                    if (clearance(ech, cn, c.depth) > rad + 42.f)
                        c.destination = ech;
                    else
                        c.partnerId = 0;
                }
            }

            // Soften raw habitat shove for Squid since smooth lookahead steering curves cleanly around rocks.
            habitat *= .40f;

            // Smooth obstacle-aware direction filter: avoids discrete 25-deg ray-bucket snaps so shallow turns
            // always carve silky, organic arcs instead of jerking!
            auto smoothSteerDir = [&](V2 rawDir, float probeDist) -> V2 {
                float minGap = 1e9f;
                V2 bonePush{};
                float boneMargin = biome == 6 ? (std::max(rad, 24.f * physicalScale(c)) + 20.f) : 0.f;
                for (float d : {65.f, 135.f, probeDist * .90f}) {
                    V2 n;
                    V2 probe = bodyCentre(c) + rawDir * d;
                    minGap = std::min(minGap, clearance(probe, n, c.depth) - rad);
                    if (biome == 6 && !whaleBones.empty()) {
                        float bg = whaleBones.distance(probe, whaleZ(c.depth)) - boneMargin;
                        if (bg < 68.f) {
                            V3 bn = whaleBones.normal(probe, whaleZ(c.depth));
                            float w = smooth(clamp(1.f - bg / 68.f));
                            bonePush += V2{bn.x, bn.y} * w;
                        }
                    }
                }
                V2 targetDir = rawDir;
                if (minGap < 62.f) {
                    V2 avoidDir = steerClearDirection(bodyCentre(c), rawDir, rad + 26.f, c.depth, probeDist);
                    float w = smooth(clamp(1.f - minGap / 62.f));
                    V2 blended = mix(rawDir, avoidDir, w);
                    targetDir = length(blended) > .01f ? norm(blended) : avoidDir;
                }
                if (length(bonePush) > .05f) {
                    V2 blended = targetDir + bonePush * 1.4f;
                    targetDir = length(blended) > .01f ? norm(blended) : norm(bonePush);
                }
                if (length(c.squidSteerDir) < .01f) {
                    c.squidSteerDir = targetDir;
                } else {
                    float curA = std::atan2(c.squidSteerDir.y, c.squidSteerDir.x);
                    float tgtA = std::atan2(targetDir.y, targetDir.x);
                    float dA = std::remainder(tgtA - curA, 2 * pi);
                    float stepA = curA + dA * (1.f - std::exp(-dt * 4.0f));
                    c.squidSteerDir = {std::cos(stepA), std::sin(stepA)};
                }
                return c.squidSteerDir;
            };

            // Smooth, moving-arc squid steering: squids never spin on the spot. Instead,
            // reversals naturally switch between arms-first and mantle-first swimming, while
            // occasional body reorientations happen only along wide, moving hydrodynamic arcs.
            float turnErr = 0.f;
            auto steerSquidHeading = [&](float desiredAng, float maxArcOmega) {
                c.squidYawTurning = false;
                c.squidYaw = 0.f;
                c.squidYawVel = 0.f;
                turnErr = std::remainder(desiredAng - c.angle, 2 * pi);
                if (c.squidLoopTurn && std::abs(turnErr) < .32f)
                    c.squidLoopTurn = false;
                // Scale turn rate by forward motion so the squid never spins while hovering or braking.
                float moveFactor = mix(.16f, 1.f, clamp(length(c.v) / 22.f));
                float effMaxOmega = (c.squidLoopTurn ? maxArcOmega * 1.15f : maxArcOmega) * moveFactor;
                float gain = c.squidLoopTurn ? 1.45f : 1.15f;
                float desiredOmega = clamp(turnErr * gain, -effMaxOmega, effMaxOmega);
                c.angularVelocity = mix(c.angularVelocity, desiredOmega, 1.f - std::exp(-dt * 3.2f));
                c.angle = std::remainder(c.angle + c.angularVelocity * dt, 2 * pi);
                c.facingLeft = std::cos(c.angle) < 0.f;
            };

            // Whale Fall multi-plane wandering, bone exploration, and optional
            // deep abyssal drift. Respects Studio DepthPreference (Natural, Near,
            // Mid, Far, Roaming) and couples Z velocity to actual swimming motion
            // so depth changes always read as unhurried diagonal 3D travel.
            if (biome == 6 && c.cephMode != CephMode::InkDart) {
                uint32_t exKey = hash(c.id * 997u + uint32_t(time * 2.f) + (++c.decisions) * 149u + bSeed);
                float gapNow = std::abs(c.depthTarget - c.depth);
                if (hasDepthBand(preference)) {
                    int wantStage = preference == DepthPreference::Near ? 0
                                    : preference == DepthPreference::Mid ? 1
                                                                         : 2;
                    float bandBase = wantStage == 0 ? .80f : wantStage == 1 ? .38f : -.27f;
                    float indiv = (random01(c.id * 359u) - .5f) * (wantStage == 2 ? .08f : .12f);
                    float sway = .035f * std::sin(time * .065f + c.id * 1.9f);
                    c.depthStage = wantStage;
                    c.depthTarget = clamp(bandBase + indiv + sway, wantStage == 2 ? -.36f : .22f, .88f);
                } else {
                    if (gapNow < .045f)
                        c.depthHold -= dt;
                    if (c.depthHold <= 0.f) {
                        bool roaming = preference == DepthPreference::Roaming;
                        int prevStage = c.depthStage;
                        float roll = random01(exKey + 1);
                        int nextStage = prevStage;
                        if (prevStage == 3) {
                            // Returning from a deep abyssal linger: re-enter onto mid, rear, or foreground
                            // on a new bearing established during the quiet drift.
                            nextStage = roll < .48f ? 1 : (roll < .76f ? 0 : 2);
                        } else if (roaming) {
                            // Roaming cycles freely across all planes with regular deep visits.
                            nextStage = roll < .30f ? 0 : (roll < .62f ? 1 : (roll < .84f ? 2 : 3));
                        } else {
                            // Natural favours foreground, mid-ribcage bone exploration and rear passes,
                            // with occasional unhurried deep abyssal excursions.
                            nextStage = roll < .30f ? 0 : (roll < .66f ? 1 : (roll < .87f ? 2 : 3));
                        }
                        if (nextStage == prevStage)
                            nextStage = (prevStage + 1 + int(hash(exKey + 3) % 2u)) % 3;
                        c.depthStage = nextStage;
                        if (nextStage == 0)
                            c.depthTarget = .65f + .20f * random01(exKey + 5);
                        else if (nextStage == 1)
                            c.depthTarget = .28f + .20f * random01(exKey + 5);
                        else if (nextStage == 2)
                            c.depthTarget = -.34f + .12f * random01(exKey + 5);
                        else
                            c.depthTarget = -.52f + .14f * random01(exKey + 5);
                        c.depthHold = nextStage == 3
                                          ? (roaming ? 9.f : 14.f) + 12.f * random01(exKey + 7)
                                          : (roaming ? 11.f : 18.f) + (roaming ? 11.f : 18.f) * random01(exKey + 7);
                        if (nextStage == 3 || prevStage == 3) {
                            c.partnerId = 0;
                            // Shift lateral bearing when entering or leaving the deep dark so
                            // the squid emerges from a fresh direction.
                            float marginX = std::min(200.f, width * .14f);
                            float curU = clamp(c.p.x / std::max(1.f, width));
                            float newU = nextStage == 3
                                             ? (curU < .5f ? .56f + .28f * random01(exKey + 11)
                                                           : .16f + .28f * random01(exKey + 11))
                                             : clamp(curU + (curU < .5f ? .12f : -.12f), .16f, .84f);
                            float destX = clamp(newU * width, marginX, width - marginX);
                            float top = surfaceCeiling(destX) + std::max(125.f, rad + 65.f);
                            float bot = std::min(460.f, surfaceFloor(destX, c.depthTarget) - std::max(175.f, rad + 85.f));
                            float destY = bot > top ? mix(top, bot, .18f + .66f * random01(exKey + 13)) : top;
                            c.destination = {destX, destY};
                            if (c.cephMode == CephMode::FinHover) {
                                c.cephMode = CephMode::BiDirCruise;
                                c.modeTimer = 10.f;
                            }
                        }
                    }
                }

                float gap = c.depthTarget - c.depth;
                float speedXY = length(c.v);
                // Couple depth speed to actual swimming motion and mantle jet pulses so a
                // hovering squid never slides mysteriously backwards into the dark.
                float swimFactor = c.cephMode == CephMode::FinHover ? .28f : clamp(speedXY / 18.f, .35f, 1.f);
                float jetPulse = c.cephMode == CephMode::MantleJet && c.jetPhase >= .24f && c.jetPhase < .44f
                                     ? std::sin(((c.jetPhase - .24f) / .20f) * pi)
                                     : 0.f;
                float maxRate = (.020f + .018f * jetPulse) * swimFactor;
                if (preference == DepthPreference::Roaming)
                    maxRate *= 1.18f;
                float desiredZVel = clamp(gap * .18f, -maxRate, maxRate);
                if (!whaleBones.empty()) {
                    float bMargin = std::max(rad, 24.f * physicalScale(c)) + 20.f;
                    float bGap = whaleBones.distance(c.p, whaleZ(c.depth)) - bMargin;
                    if (bGap < 44.f) {
                        V3 bn = whaleBones.normal(c.p, whaleZ(c.depth));
                        desiredZVel += bn.z * (.045f * clamp(1.f - bGap / 44.f));
                    }
                }
                c.depthVel = mix(c.depthVel, desiredZVel, 1.f - std::exp(-dt * 1.8f));

                // Derive oblique Z-facing from the true 3D trajectory (vx, vy, vz), capped
                // at ~31 degrees so the silhouette gently turns into depth rather than
                // collapsing sideways.
                float vz = c.depthVel * 430.f;
                float speed3D = std::hypot(speedXY, vz);
                float wantFacing = speed3D > 4.f ? clamp(vz / std::max(18.f, speed3D), -.52f, .52f) : 0.f;
                c.zFacing = mix(c.zFacing, wantFacing, 1.f - std::exp(-dt * 1.6f));

                float oldDepth = c.depth;
                float oldProj = c.projection;
                c.depth = clamp(c.depth + c.depthVel * dt, -.56f, .90f);
                c.projection = whaleSquidScale(c.depth);
                if (c.projection != oldProj && oldProj > .01f) {
                    float ratio = c.projection / oldProj;
                    float parallax = whaleScaleAtZ(whaleZ(c.depth)) / whaleScaleAtZ(whaleZ(oldDepth)) - 1.f;
                    V2 eye{width * .5f, whaleEyeY};
                    V2 shift = (c.p - eye) * parallax;
                    c.v *= ratio;
                    for (auto &arm : c.arms)
                        for (int k = 0; k < ArmChain::nodes; ++k) {
                            arm.pos[size_t(k)] += shift + (arm.pos[size_t(k)] - c.p) * (ratio - 1.f);
                            arm.prev[size_t(k)] += shift + (arm.prev[size_t(k)] - c.p) * (ratio - 1.f);
                        }
                    c.p += shift;
                }
                scale = creatureScale(c);
                rad = bodyRadius(c);
            } else if (biome == 2) {
                // The Sulphur Spires 3D squid patrol: alternate between foreground open water,
                // circling smoothly behind the rising hydrothermal smoke plume, and occasional
                // deep glides toward the distant broken chimney in the left abyss.
                if (hasDepthBand(preference)) {
                    float offset = (random01(c.id * 359u) - .5f) * .08f;
                    if (preference == DepthPreference::Near) {
                        c.depthStage = 0;
                        c.depthTarget = clamp(.76f + offset, .64f, .86f);
                    } else if (preference == DepthPreference::Mid) {
                        c.depthStage = 1;
                        c.depthTarget = clamp(.41f + offset, .32f, .50f);
                    } else {
                        c.depthStage = 2;
                        c.depthTarget = clamp(.20f + offset * .8f, .12f, .28f);
                    }
                } else {
                    float gapNow = std::abs(c.depthTarget - c.depth);
                    if (gapNow < .04f)
                        c.depthHold -= dt;
                    if (c.depthHold <= 0.f) {
                        uint32_t exKey = hash(bSeed + c.id * 829u + uint32_t(++c.decisions) * 419u);
                        bool roaming = preference == DepthPreference::Roaming;
                        int prevStage = c.depthStage;
                        float roll = random01(exKey + 1);
                        int nextStage = roaming
                                            ? (roll < .34f ? 0 : (roll < .70f ? 1 : 2))
                                            : (roll < .44f ? 0 : (roll < .78f ? 1 : 2));
                        if (nextStage == prevStage)
                            nextStage = (prevStage + 1 + int(hash(exKey + 3) % 2u)) % 3;
                        c.depthStage = nextStage;
                        if (nextStage == 0)
                            c.depthTarget = .65f + .17f * random01(exKey + 5);
                        else if (nextStage == 1)
                            c.depthTarget = .30f + .14f * random01(exKey + 5);
                        else
                            c.depthTarget = .14f + .12f * random01(exKey + 5);
                        c.depthHold = nextStage == 2
                                          ? (roaming ? 10.f : 14.f) + 10.f * random01(exKey + 7)
                                          : (roaming ? 12.f : 18.f) + (roaming ? 10.f : 16.f) * random01(exKey + 7);

                        // Guide stage transitions along scenic 3D paths:
                        //   stage 1 -> sweep around behind the rising smoke plume above the massif summits
                        //   stage 2 -> glide deep across the left abyss near the distant broken chimney
                        float marginX = std::min(190.f, width * .12f);
                        float destX = c.destination.x, destY = c.destination.y;
                        if (nextStage == 1) {
                            const Chimney *mainCh = nullptr;
                            for (const auto &ch : chimneys)
                                if (!ch.background) {
                                    mainCh = &ch;
                                    break;
                                }
                            float plumeX = mainCh ? (mainCh->base.x - 110.f + (random01(exKey + 11) - .5f) * 240.f)
                                                  : width * (.62f + .18f * random01(exKey + 11));
                            destX = clamp(plumeX, marginX, width - marginX);
                            float safeBot = std::min(560.f, massifSurface(destX) - std::max(125.f, rad + 70.f));
                            float top = 145.f;
                            destY = safeBot > top ? mix(top, safeBot, .22f + .64f * random01(exKey + 13)) : top;
                        } else if (nextStage == 2) {
                            float bx = distantSpireX(width, float(seed % 1024u));
                            destX = clamp(bx + (random01(exKey + 11) - .35f) * 340.f, marginX, width * .56f);
                            destY = 260.f + 500.f * random01(exKey + 13);
                        } else {
                            destX = clamp(width * (.18f + .62f * random01(exKey + 11)), marginX, width - marginX);
                            destY = 200.f + 540.f * random01(exKey + 13);
                        }
                        c.destination = {destX, destY};
                        if (c.cephMode == CephMode::FinHover) {
                            c.cephMode = CephMode::BiDirCruise;
                            c.modeTimer = 9.f;
                        }
                    }
                }

                float gap = c.depthTarget - c.depth;
                float speedXY = length(c.v);
                float swimFactor = c.cephMode == CephMode::FinHover ? .24f : clamp(speedXY / 18.f, .34f, 1.f);
                float jetPulse = c.cephMode == CephMode::MantleJet && c.jetPhase >= .24f && c.jetPhase < .44f
                                     ? std::sin(((c.jetPhase - .24f) / .20f) * pi)
                                     : 0.f;
                float maxRate = (.020f + .016f * jetPulse) * swimFactor;
                if (preference == DepthPreference::Roaming)
                    maxRate *= 1.18f;
                float desiredZVel = clamp(gap * .20f, -maxRate, maxRate);
                c.depthVel = mix(c.depthVel, desiredZVel, 1.f - std::exp(-dt * 1.8f));

                // Never pop from foreground to behind the solid right-side volcanic massif face:
                // hold just in front of spireForeground until clear above/left of massifSurface.
                float oldDepth = c.depth;
                float nextDepth = clamp(c.depth + c.depthVel * dt, .10f, .88f);
                if (oldDepth >= spireForeground && nextDepth < spireForeground &&
                    c.p.y > massifSurface(c.p.x) - rad - 38.f) {
                    nextDepth = spireForeground + .012f;
                    c.depthVel = std::max(0.f, c.depthVel);
                }

                // Smooth oblique Z-facing from the 3D swim velocity (positive depthVel moves toward camera).
                float vz = c.depthVel * 425.f;
                float speed3D = std::hypot(speedXY, vz);
                float wantFacing = speed3D > 4.f ? clamp(vz / std::max(18.f, speed3D), -.50f, .50f) : 0.f;
                c.zFacing = mix(c.zFacing, wantFacing, 1.f - std::exp(-dt * 1.6f));

                float oldProj = c.projection;
                c.depth = nextDepth;
                c.projection = spireSquidScale(c.depth);
                if (c.projection != oldProj && oldProj > .01f) {
                    float ratio = c.projection / oldProj;
                    float parallax = spireScaleAtZ(spireZ(c.depth)) / spireScaleAtZ(spireZ(oldDepth)) - 1.f;
                    V2 eye{width * .5f, worldH * .5f};
                    V2 shift = (c.p - eye) * parallax;
                    c.v *= ratio;
                    for (auto &arm : c.arms)
                        for (int k = 0; k < ArmChain::nodes; ++k) {
                            arm.pos[size_t(k)] += shift + (arm.pos[size_t(k)] - c.p) * (ratio - 1.f);
                            arm.prev[size_t(k)] += shift + (arm.prev[size_t(k)] - c.p) * (ratio - 1.f);
                        }
                    c.p += shift;
                }
                scale = creatureScale(c);
                rad = bodyRadius(c);
            }

            if (c.cephMode == CephMode::InkDart) {
                // Rapid double-pulse escape jet steered smoothly along a moving arc away from stimulus.
                c.partnerId = 0;
                c.squidLoopTurn = false;
                c.jetPhase = std::fmod(c.jetPhase + dt * 1.55f, 1.f);
                V2 rawFlee = length(c.evasionDirection) > .01f ? norm(c.evasionDirection) : V2{-1.f, -.2f};
                V2 flee = smoothSteerDir(rawFlee, 210.f);
                float wantAngle = std::atan2(-flee.y, -flee.x);
                steerSquidHeading(wantAngle, 2.4f);
                c.squidBackward = true;
                float pulse = c.jetPhase < .45f ? std::sin((c.jetPhase / .45f) * pi) : 0.f;
                if (c.jetPhase < .10f)
                    c.jetPuffFired = false;
                else if (c.jetPhase < .35f && !c.jetPuffFired) {
                    emitSiphonJetWash(1.f);
                    c.jetPuffFired = true;
                }
                float wantInfl = c.jetPhase < .45f ? -.24f * pulse : .18f;
                c.mantleInflation = mix(c.mantleInflation, wantInfl, 1.f - std::exp(-dt * 12.f));
                force += flee * (115.f + 210.f * pulse);
                c.activity = .85f;
                c.wavePhase += dt * 11.f * c.chromaRippleDir;
                c.finWavePhase -= dt * 12.f;
                if (c.modeTimer <= 0.f) {
                    c.cephMode = CephMode::BiDirCruise;
                    c.modeTimer = 7.5f;
                    pickSquidDest(false, false);
                }
            } else {
                V2 toDest = c.destination - c.p;
                float dist = length(toDest);
                if (c.cephMode != CephMode::FinHover && rockGap < 48.f &&
                    dot(dist > 1.f ? toDest / dist : V2{}, rockN) < -.25f) {
                    // Gently reverse travel direction away from wall/rock instead of spinning in place.
                    pickSquidDest(false, c.squidBackward);
                    c.modeTimer = std::max(c.modeTimer, 5.5f);
                    toDest = c.destination - c.p;
                    dist = length(toDest);
                }
                if (c.modeTimer <= 0.f || (c.cephMode != CephMode::FinHover && c.partnerId == 0 && dist < 92.f)) {
                    uint32_t s = hash(c.id * 311u + uint32_t(time * 5.f) + (++c.decisions) * 97u + bSeed);
                    float roll = random01(s);
                    if (c.cephMode == CephMode::FinHover) {
                        bool armsFirst = random01(s + 7) < .50f;
                        bool jet = !armsFirst && roll > .48f;
                        c.cephMode = jet ? CephMode::MantleJet : CephMode::BiDirCruise;
                        c.squidBackward = !armsFirst;
                        c.modeTimer = (jet ? (8.5f + random01(s + 1) * 5.0f) : (9.5f + random01(s + 1) * 5.5f)) *
                                      widthSqrt;
                        c.jetPhase = 0.f;
                        c.jetPuffFired = false;
                        pickSquidDest(jet, armsFirst);
                    } else if (c.cephMode == CephMode::MantleJet) {
                        c.cephMode = roll < .28f ? CephMode::FinHover : CephMode::BiDirCruise;
                        // Naturally alternate into arms-first fin glides ~55% of the time after a mantle jet!
                        bool armsFirst = c.cephMode == CephMode::BiDirCruise && random01(s + 7) < .55f;
                        c.squidBackward = !armsFirst;
                        c.modeTimer = c.cephMode == CephMode::FinHover
                                          ? (4.0f + random01(s + 1) * 4.0f)
                                          : (9.5f + random01(s + 1) * 5.5f) * widthSqrt;
                        if (c.cephMode == CephMode::BiDirCruise)
                            pickSquidDest(false, armsFirst);
                        else
                            c.partnerId = 0;
                    } else {
                        c.cephMode = roll < .26f ? CephMode::FinHover
                                                 : (roll < .68f ? CephMode::BiDirCruise : CephMode::MantleJet);
                        // Roughly equal arms-first and mantle-first swimming!
                        bool armsFirst = c.cephMode == CephMode::BiDirCruise &&
                                         (c.squidBackward ? random01(s + 7) < .62f : random01(s + 7) < .42f);
                        c.squidBackward = c.cephMode == CephMode::MantleJet ? true : !armsFirst;
                        c.modeTimer = c.cephMode == CephMode::FinHover
                                          ? (4.0f + random01(s + 1) * 4.0f)
                                          : (c.cephMode == CephMode::MantleJet ? (8.5f + random01(s + 1) * 5.0f)
                                                                               : (9.5f + random01(s + 1) * 5.5f)) *
                                                widthSqrt;
                        c.jetPhase = 0.f;
                        c.jetPuffFired = false;
                        if (c.cephMode != CephMode::FinHover)
                            pickSquidDest(c.cephMode == CephMode::MantleJet, armsFirst);
                        else
                            c.partnerId = 0;
                    }
                }
                toDest = c.destination - c.p;
                dist = length(toDest);
                if (c.cephMode == CephMode::FinHover) {
                    // Peaceful, weightless mid-water hover: holds its existing orientation with only
                    // a tiny gentle level-out drift (never swinging around on the spot!).
                    c.squidLoopTurn = false;
                    V2 toCur = hasCurious && curiousDist > 1.f ? (curiousPos - c.p) / curiousDist : V2{};
                    if (hasCurious && curiousDist > 48.f && dot(toCur, fwd) > .45f) {
                        float inspectAng = std::atan2(toCur.y, toCur.x);
                        steerSquidHeading(inspectAng, .45f);
                        float approach = clamp((curiousDist - 115.f) / 115.f, -.25f, .85f);
                        V2 hoverVel = toCur * (10.f * approach) +
                                      V2{-toCur.y, toCur.x} * (std::sin(time * .8f + c.id) * 4.f);
                        force += (hoverVel - c.v) * 1.6f;
                        c.gazeTarget = curiousPos;
                        c.finWavePhase += dt * (6.2f + 1.5f * std::abs(approach));
                    } else {
                        float hoverAngle = c.facingLeft ? (pi - .24f + .06f * std::sin(time * .48f + c.id))
                                                        : (.24f + .06f * std::sin(time * .48f + c.id));
                        steerSquidHeading(hoverAngle, .42f);
                        V2 hoverDrift{std::sin(time * .42f + c.id * 1.3f) * 5.0f,
                                      std::cos(time * .58f + c.id * .9f) * 3.2f};
                        force += (hoverDrift - c.v) * 1.6f;
                        c.gazeTarget = c.p + rotate({120.f, 0.f}, c.angle);
                        c.finWavePhase += dt * 5.8f;
                    }
                    c.mantleInflation =
                        mix(c.mantleInflation, .06f * std::sin(time * 1.6f + c.id), 1.f - std::exp(-dt * 4.f));
                    c.wavePhase += dt * 2.2f * c.chromaRippleDir;
                    c.activity = hasCurious ? .22f : .15f;
                } else if (c.cephMode == CephMode::BiDirCruise) {
                    // Authentic bidirectional fin-sculling glide: swims equally gracefully arms-first
                    // and mantle-first, switching travel direction smoothly when reversing!
                    V2 rawDir = dist > 1.f ? toDest / dist : (c.squidBackward ? (fwd * -1.f) : fwd);
                    V2 clearDir = smoothSteerDir(rawDir, 235.f);
                    V2 curLead = c.squidBackward ? (fwd * -1.f) : fwd;
                    if (!c.squidLoopTurn && dot(clearDir, curLead) < -.28f) {
                        uint32_t th = hash(c.id * 521u + uint32_t(time * 3.f) + (++c.decisions) * 197u + bSeed);
                        // Most reversals simply switch swimming direction (arms-first <-> mantle-first);
                        // occasionally in wide open water, carve a broad moving banked arc instead.
                        if (rockGap < 130.f || length(c.v) < 16.f || random01(th) < .80f)
                            c.squidBackward = !c.squidBackward;
                        else
                            c.squidLoopTurn = true;
                    }
                    bool armsFirst = !c.squidBackward;
                    float desiredAng = armsFirst ? std::atan2(clearDir.y, clearDir.x)
                                                 : std::atan2(-clearDir.y, -clearDir.x);
                    steerSquidHeading(desiredAng, armsFirst ? .85f : .95f);
                    V2 leadDir = armsFirst ? rotate({1.f, 0.f}, c.angle) : rotate({-1.f, 0.f}, c.angle);
                    float cruiseSpd = armsFirst ? clamp(dist * .17f, 20.f, 34.f) : clamp(dist * .19f, 22.f, 38.f);
                    if (biome == 6) {
                        float zCos = std::sqrt(std::max(.36f, 1.f - c.zFacing * c.zFacing));
                        cruiseSpd *= mix(.55f, 1.f, clamp(c.projection, .35f, 1.f)) * zCos;
                    }
                    float arcSpeedMul = c.squidLoopTurn ? .86f
                                                        : mix(.78f, 1.f, clamp(dot(leadDir, clearDir), 0.f, 1.f));
                    force += (leadDir * (cruiseSpd * arcSpeedMul) - c.v) * 1.85f;
                    float turnSqueeze = -.05f * clamp(std::abs(c.angularVelocity) * .5f);
                    c.mantleInflation = mix(c.mantleInflation, .06f * std::sin(time * 1.9f + c.id) + turnSqueeze,
                                            1.f - std::exp(-dt * 5.0f));
                    c.finWavePhase += (armsFirst ? 1.f : -1.f) * dt * 8.2f * (1.f + .35f * std::abs(c.bodyYaw));
                    c.wavePhase += dt * 3.5f * c.chromaRippleDir;
                    c.activity = .26f;
                    c.gazeTarget = c.p + rotate({120.f, 0.f}, c.angle);
                } else {
                    // Smooth, serene mantle-first pulse-and-glide (~4.4 s cycle, no visible thrust ring):
                    // calm inhale -> soft fluid impulse -> long effortless coast!
                    V2 rawDir = dist > 1.f ? toDest / dist : (fwd * -1.f);
                    V2 clearDir = smoothSteerDir(rawDir, 240.f);
                    // If destination lies behind the mantle axis, transition smoothly to arms-first glide
                    // instead of braking to spin 180 deg in place!
                    if (dot(clearDir, fwd * -1.f) < -.28f && !c.squidLoopTurn) {
                        c.cephMode = CephMode::BiDirCruise;
                        c.squidBackward = false;
                    }
                    c.squidBackward = (c.cephMode == CephMode::MantleJet);
                    float desiredAng = std::atan2(-clearDir.y, -clearDir.x);
                    steerSquidHeading(desiredAng, .95f);
                    V2 jetDir = rotate({-1.f, 0.f}, c.angle);
                    float alignFwd = clamp(dot(jetDir, clearDir), .45f, 1.f);
                    c.jetPhase = std::fmod(c.jetPhase + dt * .23f, 1.f);
                    float targetInfl = 0.f, jetThrust = 0.f;
                    if (c.jetPhase < .24f) {
                        targetInfl = .22f * smooth(c.jetPhase / .24f);
                        jetThrust = 0.f;
                        c.jetPuffFired = false;
                    } else if (c.jetPhase < .40f) {
                        float j = (c.jetPhase - .24f) / .16f;
                        float burst = 4.f * j * (1.f - j);
                        targetInfl = mix(.20f, -.20f, smooth(j));
                        jetThrust = 175.f * burst * std::sqrt(scale) * alignFwd;
                        if (biome == 6) {
                            float zCos = std::sqrt(std::max(.36f, 1.f - c.zFacing * c.zFacing));
                            jetThrust *= mix(.52f, 1.f, clamp(c.projection, .35f, 1.f)) * zCos;
                        }
                        if (j >= .08f && !c.jetPuffFired) {
                            emitSiphonJetWash(.82f * alignFwd);
                            c.jetPuffFired = true;
                        }
                        if (j < .18f)
                            c.flashEnergy = std::max(c.flashEnergy, .10f);
                    } else {
                        targetInfl = -.20f * (1.f - smooth(clamp((c.jetPhase - .40f) / .24f)));
                        jetThrust = 0.f;
                    }
                    c.mantleInflation = mix(c.mantleInflation, targetInfl, 1.f - std::exp(-dt * 9.f));
                    force += jetDir * jetThrust;
                    c.finWavePhase -= dt * (3.4f + jetThrust * .028f);
                    c.wavePhase += dt * (3.5f + jetThrust * .028f) * c.chromaRippleDir;
                    c.activity = clamp(.22f + jetThrust / 210.f);
                    c.gazeTarget = c.p + rotate({120.f, 0.f}, c.angle);
                }
            }
            float turnEffort = clamp(c.angularVelocity * .72f, -1.f, 1.f);
            // Keep the squid mostly side-on (dorsal UP) on level cruises, but bank gracefully
            // toward a 3/4 or dorsal plan view when changing height or carving sweeping turns,
            // plus occasional gentle plan-view tips during slow glides & hovers.
            if (!c.squidYawTurning) {
                float facingSign = (std::cos(c.angle) >= 0.f) ? 1.f : -1.f;
                float upright = facingSign > 0.f ? 0.f : pi;
                float speed = length(c.v);
                float climbSlope = speed > 5.f ? clamp(std::abs(c.v.y) / std::max(speed, 22.f)) : 0.f;
                float climbIntent =
                    c.cephMode != CephMode::FinHover ? smooth((std::abs(c.destination.y - c.p.y) - 70.f) / 170.f) : 0.f;
                float climbDrive =
                    std::max(smooth((climbSlope - .18f) / .50f) * smooth((speed - 7.f) / 18.f), climbIntent * .65f);
                // Slow per-individual mood wave varies how deeply each climb or dive banks
                // so height changes sometimes show a full dorsal plan view and sometimes a subtle 3/4 roll.
                float bankMood = .5f + .5f * std::sin(time * .19f + float(c.id) * 3.17f);
                float heightBank = climbDrive * mix(.52f, 1.24f, smooth(bankMood));
                float tipPhase = time * .21f + float(c.id) * 2.37f;
                float tipWave = std::sin(tipPhase) * .62f + std::sin(tipPhase * 1.73f + 1.4f) * .38f;
                float occTip = std::copysign(smooth(clamp((std::abs(tipWave) - .42f) / .48f)), tipWave) *
                               (c.cephMode == CephMode::FinHover ? .82f : .68f);
                float bankTip = clamp(c.angularVelocity * .46f, -.58f, .58f) * facingSign;
                float gentleSway = .065f * std::sin(time * .85f + float(c.id) * 1.9f);
                // Positive offset in facingSign direction rolls smoothly toward +pi/2 (dorsal plan view).
                float rollOffset = clamp(facingSign * heightBank + occTip + bankTip + gentleSway,
                                         facingSign > 0.f ? -.85f : -1.42f,
                                         facingSign > 0.f ? 1.42f : .85f);
                float desiredRoll = std::remainder(upright + rollOffset, 2.f * pi);
                float dRoll = std::remainder(desiredRoll - c.squidRoll, 2.f * pi);
                c.squidRoll = std::remainder(c.squidRoll + dRoll * (1.f - std::exp(-dt * 2.1f)), 2.f * pi);
            }
            c.bodyYaw = mix(c.bodyYaw, turnEffort, 1.f - std::exp(-dt * 6.5f));
            c.mantleAngle = c.angle;
            c.energy -= dt * .018f;
        } else if (c.species == Species::Octopus) {
            // Showcase Benthic Octopus: 7 surface- & context-driven gaits (BenthicWalk, RockClimb,
            // GlassClimb on side walls & Antarctic ice ceiling, JetSwim, ParachuteDrift, PerchCamouflage,
            // CuriosityProbe, and InkEscape).
            CephMode previousMode = c.cephMode;
            c.inkCooldown = std::max(0.f, c.inkCooldown - dt);
            c.chromaCooldown = std::max(0.f, c.chromaCooldown - dt);
            c.modeTimer -= dt;
            c.flashEnergy *= std::exp(-dt * 2.2f);
            float scale = creatureScale(c);
            float rad = bodyRadius(c);
            SurfaceHit surf = nearestSurface(c.p, c.depth);
            c.surfaceKind = surf.kind;
            c.surfaceNormal = surf.normal;

            // Count currently planted arms so walking/climbing body motion responds physically to footholds!
            int planted = 0;
            V2 anchorPull{};
            for (const auto &arm : c.arms)
                if (arm.anchored && arm.role == ArmRole::AnchorStep) {
                    planted++;
                    anchorPull += arm.anchorPos - c.p;
                }
            float supportRatio = clamp(planted / 4.f);

            // Sample nearby interesting stimulus (passing shrimp, feeding bloom, or encroaching peer octopus).
            V2 interest = c.gazeTarget;
            float bestInterest = 320.f;
            float peerDist = 1e9f;
            V2 peerPos{};
            uint32_t peerId = 0;
            CephMode peerMode = CephMode::ParachuteDrift;
            bool peerDeep = false, peerHigh = false;
            for (const auto &b : blooms) {
                float d = length(b.p - c.p);
                if (d < bestInterest) {
                    bestInterest = d;
                    interest = b.p;
                }
            }
            for (const auto &other : previous) {
                if (other.cooldown > 0 || other.id == c.id)
                    continue;
                float d = length(other.p - c.p);
                if (other.species == Species::Octopus && d < peerDist) {
                    peerDist = d;
                    peerPos = other.p;
                    peerId = other.id;
                    peerMode = other.cephMode;
                    peerDeep = other.depthStage != 0 || other.depth < .46f;
                    peerHigh = !peerDeep && (other.p.y < 380.f ||
                               (peerMode == CephMode::JetSwim && other.destination.y < 380.f));
                }
                if ((other.species == Species::Shrimp || other.species == Species::Shoal) && d < bestInterest) {
                    bestInterest = d;
                    interest = other.p;
                }
            }
            if (peerDist < 260.f) {
                interest = peerPos;
                bestInterest = std::min(bestInterest, peerDist);
            }
            c.gazeTarget = mix(c.gazeTarget, interest, 1.f - std::exp(-dt * 4.f));

            // Sample environment colour for Predator-style adaptive camouflage (rock vs open water!).
            Color envCol{.07f, .11f, .13f};
            bool waterStealth = c.cephMode == CephMode::InkEscape;
            if (biome == 2) {
                envCol = waterStealth ? Color{.008f, .016f, .026f} : Color{.018f, .024f, .034f};
            } else if (biome == 4) {
                envCol = waterStealth ? Color{.04f, .24f, .38f} : Color{.16f, .10f, .07f};
            } else if (biome == 3) {
                if (waterStealth) {
                    envCol = Color{.015f, .058f, .084f};
                } else {
                    // A hanging octopus sees light in the water below it,
                    // but the underside of the ledge receives little skylight.
                    float contact = smooth(1.f - (surf.dist - rad) / 30.f);
                    float exposure = clamp(lairLight(c.p, c.depth) - .12f);
                    exposure *= 1.f - .84f * contact * clamp(surf.normal.y);
                    envCol = mix(Color{.003f, .008f, .014f}, Color{.057f, .078f, .071f}, exposure);
                }
            } else if (biome == 1) {
                envCol = waterStealth                      ? Color{.022f, .088f, .155f}
                         : surf.kind == SurfaceKind::IceCeiling ? Color{.16f, .42f, .58f}
                                                                : Color{.030f, .082f, .165f};
            } else {
                envCol = waterStealth ? Color{.010f, .028f, .042f} : Color{.038f, .068f, .075f};
                if (!waterStealth) {
                    for (const auto &pl : plants)
                        if (std::abs(pl.x - c.p.x) < 60.f && (substrate(c.p.x) - c.p.y) < pl.height + 40.f) {
                            envCol = mix(envCol, paletteAt(0).plants[pl.type % 4] * .38f, .62f);
                            break;
                        }
                }
            }
            c.camoColor = mix(c.camoColor, envCol, 1.f - std::exp(-dt * (waterStealth ? 5.5f : 2.8f)));

            float wantCamo = 0.f, wantSquash = 0.f, wantWeb = 0.f, wantAngle = c.angle;
            float wantZFace = 0.f;
            bool grippingSurface = false;
            // Strictly gate 3D depth roaming & archway diving to Biome 3 (The Kraken's Lair).
            if (biome != 3) {
                c.depthStage = 0;
                c.depthVel = 0.f;
                c.zFacing = 0.f;
                c.depthTarget = c.depth;
            }
            const bool octoDeep = biome == 3 && (c.depthStage != 0 || c.depth < .46f);
            auto krakenArch = [&](int idx) -> V2 {
                // Open-water centres of the twin background arches in shaders/grotto.glsl.
                return idx == 0 ? V2{.362f * width, 745.f} : V2{.636f * width, 765.f};
            };
            auto farWaypoint = [&](uint32_t key) {
                // Cross a lit opening on each circuit, with occasional
                // excursions above the ridge into the central skylight.
                if (c.p.y > 515.f && random01(key) < .32f)
                    return V2{width * (.46f + .08f * random01(key + 1)), 285.f + 108.f * random01(key + 2)};
                V2 arch = krakenArch(c.p.x < width * .5f ? 1 : 0);
                return arch + V2{(random01(key + 1) - .5f) * 142.f, (random01(key + 2) - .5f) * 196.f};
            };
            auto pickMidHideout = [&](uint32_t s) -> V2 {
                // Free-roaming midground spots across hidden bluffs, boulders, sea-stacks, & sunlit passages!
                if (random01(s + 12) < .45f) {
                    return {width * (.12f + random01(s + 13) * .76f), 320.f + random01(s + 14) * 580.f};
                }
                const std::array<V2, 6> spots = {{
                    {.15f * width, 610.f}, // Behind left bluff
                    {.24f * width, 885.f}, // Behind left boulder
                    {.84f * width, 560.f}, // Behind right overhang spur
                    {.75f * width, 855.f}, // Behind right sea-stack
                    {.38f * width, 690.f}, // Near left arch
                    {.62f * width, 710.f}, // Near right arch
                }};
                int idx = int(hash(s + 13u) % spots.size());
                return spots[size_t(idx)] + V2{(random01(s + 14) - .5f) * 140.f, (random01(s + 15) - .5f) * 140.f};
            };
            auto startDepthDive = [&](uint32_t s) {
                // Dive from Foreground -> Midground from any clear open-water spot (zero layer popping!).
                c.depthStage = 1;
                c.depthTarget = .34f;
                c.cephMode = CephMode::JetSwim;
                c.modeTimer = 14.f * widthSqrt;
                c.jetPhase = random01(s + 20);
                V2 openSpot{width * (.38f + random01(s + 21) * .24f), 420.f + random01(s + 22) * 320.f};
                for (int tries = 0; tries < 8; tries++) {
                    float ox = width * (.24f + random01(s + 21 + uint32_t(tries) * 5u) * .52f);
                    float oy = 270.f + random01(s + 22 + uint32_t(tries) * 7u) * 540.f;
                    if (grottoSDF({ox, oy}) > rad + 52.f) {
                        openSpot = {ox, oy};
                        break;
                    }
                }
                c.destination = openSpot;
            };

            // Per-individual personality, slow resting/exploring mood rhythm, & uncoupled hash helper
            // so octopuses alternate naturally between long calm pauses and deliberate exploration!
            float boldness = random01(c.id * 2654435761u ^ bSeed * 374761393u);
            bool explorer = biome == 3 && lairExplorer(c.id);
            if (biome == 3)
                boldness = (explorer ? .70f : 0.f) + .30f * boldness;
            bool peerResting = biome == 3 && peerMode == CephMode::PerchCamouflage;
            bool canDive = biome == 3 && !peerDeep;
            float moodPhase = random01(c.id * 1597334677u ^ bSeed * 2246822519u) * 2.f * pi;
            float mood = .5f + .5f * std::sin(time * (.052f + .024f * boldness) + moodPhase);
            float restScale = mix(1.45f, .78f, mood * .65f + boldness * .35f);
            auto octoSeed = [&](uint32_t tag) {
                return hash((c.id * 2654435761u) ^ (uint32_t(++c.decisions) * 747796405u) ^
                            (uint32_t(time * 13.f) * 2246822519u) ^ (tag * 3266489917u) ^ bSeed);
            };
            // Bias long crossings into an arc, easing back onto the approach
            // line near the destination or a solid obstacle.
            auto cruiseDirection = [&](V2 dir, float distance, float clearance) {
                float room = smooth((distance - 125.f) / 270.f) * smooth(clearance / 120.f);
                float crossFlow = dot(flow, {-dir.y, dir.x});
                float drift = .18f * std::sin(.72f * time + c.id * 2.4f) + .004f * crossFlow;
                return rotate(dir, room * clamp(drift, -.28f, .28f));
            };
            auto leftDen = [&](V2 p) { return p.x < width * .24f && p.y > 760.f; };
            auto rightDen = [&](V2 p) { return p.x > width * .76f && p.y > 690.f; };
            bool inDen = biome == 3 && (leftDen(c.p) || rightDen(c.p));
            auto blockedOnRock = [&](V2 tangent) {
                // Use the same compressed radius as constrain(). On a flat
                // ledge both directions used to look blocked on every tick.
                V2 n, step = tangent * (rad + 14.f);
                float ahead = clearance(c.p + step, n, c.depth);
                return ahead < rad * .72f + 1.f && clearance(c.p - step, n, c.depth) > ahead + 3.f;
            };
            // Measure clearance from nearby Medusae (bell plus trailing tentacle veil).
            // Returns a large value immediately when no Medusae exist in the habitat.
            auto medusaClearance = [&](V2 pt, V2 &away) -> float {
                float best = 1e9f;
                away = {0.f, -1.f};
                for (const auto &other : previous) {
                    if (other.species != Species::Medusa || other.cooldown > 0)
                        continue;
                    if (spatialContact(biome, c.species, other.species) &&
                        depthSeparation(c, other, biome) > contactReach(c, other) + 45.f)
                        continue;
                    float ms = creatureScale(other);
                    V2 top = bodyCentre(other);
                    V2 tail = other.p + V2{0.f, 108.f * ms};
                    V2 seg = tail - top;
                    float segLen2 = dot(seg, seg);
                    float t = segLen2 > 1e-4f ? clamp(dot(pt - top, seg) / segLen2) : 0.f;
                    V2 closest = top + seg * t;
                    V2 delta = pt - closest;
                    float d = length(delta);
                    float env = mix(bodyRadius(other) + 26.f * ms, bodyRadius(other) * .72f + 22.f * ms, t);
                    float gap = d - env;
                    if (gap < best) {
                        best = gap;
                        away = d > .01f ? delta / d : V2{pt.x >= closest.x ? 1.f : -1.f, -.25f};
                    }
                }
                return best;
            };
            auto steerClearOfMedusae = [&](V2 start, V2 desiredDir, float probeDist) -> V2 {
                V2 tmpAway;
                if (medusaClearance(start, tmpAway) > 1e8f)
                    return desiredDir;
                float safeGap = rad + 42.f;
                auto rayMedusaClear = [&](V2 dir) {
                    float minGap = 1e9f;
                    for (float f : {.25f, .50f, .75f, 1.f}) {
                        V2 a;
                        minGap = std::min(minGap, medusaClearance(start + dir * (probeDist * f), a));
                    }
                    return minGap;
                };
                if (rayMedusaClear(desiredDir) >= safeGap)
                    return desiredDir;
                V2 bestDir = desiredDir;
                float bestScore = -1e9f;
                constexpr std::array<float, 11> angles = {0.f,    .44f,  -.44f, .88f,  -.88f, 1.32f,
                                                          -1.32f, 1.80f, -1.80f, 2.35f, -2.35f};
                for (float off : angles) {
                    V2 cand = rotate(desiredDir, off);
                    float mClr = rayMedusaClear(cand);
                    V2 wn;
                    float wClr = std::min(clearance(start + cand * std::min(probeDist, 120.f), wn, c.depth),
                                          clearance(start + cand * std::min(probeDist * .5f, 60.f), wn, c.depth)) -
                                 rad;
                    float score = std::min(mClr, safeGap * 1.4f) * 2.2f + std::min(wClr, 90.f) * 1.1f +
                                  dot(cand, desiredDir) * 38.f;
                    if (score > bestScore) {
                        bestScore = score;
                        bestDir = cand;
                    }
                }
                return bestDir;
            };
            auto pickOctoDest = [&](uint32_t s) -> V2 {
                if (biome == 3) {
                    float kindRoll = random01(s + 2);
                    float highChance = explorer ? .52f : .15f;
                    if (inDen || peerResting)
                        highChance += .16f;
                    if (c.p.y > 385.f && !peerHigh && random01(s + 103) < highChance) {
                        bool right = c.p.x > width * .5f;
                        if (std::abs(c.p.x - width * .5f) < width * .12f)
                            right = random01(s + 104) > .5f;
                        return upperPerch(right, rad, s + 105);
                    }
                    // On leaving shelter favour the upper faces of exposed
                    // rocks. Keep some trips to overhangs and open water.
                    bool seekShelf = kindRoll < (inDen ? .78f : .46f);
                    if (seekShelf || kindRoll < .62f) {
                        for (int tryI = 0; tryI < 12; tryI++) {
                            float rx = width * (.10f + random01(s + 5 + uint32_t(tryI) * 7u) * .80f);
                            float ry = mix(seekShelf ? 430.f : 170.f, 960.f, random01(s + 6 + uint32_t(tryI) * 11u));
                            V2 cand{rx, ry};
                            for (int it = 0; it < 3; it++) {
                                float gd = grottoSDF(cand);
                                cand = cand - grottoNormal(cand) * (gd - (rad + 10.f));
                                cand.x = clamp(cand.x, 42.f, width - 42.f);
                                cand.y = clamp(cand.y, 125.f, worldH - 32.f);
                            }
                            if (grottoSDF(cand) < rad + 4.f || grottoSDF(cand) > rad + 45.f ||
                                length(cand - c.p) < 160.f)
                                continue;
                            if (seekShelf && (leftDen(cand) || rightDen(cand) || grottoNormal(cand).y > -.35f))
                                continue;
                            bool taken = false;
                            for (const auto &other : previous)
                                if (other.species == Species::Octopus && other.id != c.id && other.cooldown <= 0 &&
                                    (length(other.p - cand) < 260.f || length(other.destination - cand) < 220.f)) {
                                    taken = true;
                                    break;
                                }
                            if (!taken)
                                return cand;
                        }
                    }
                    // Explore a den alcove or overhang.
                    if (kindRoll < .82f) {
                        auto nooks = grottoNooks();
                        int startIdx = int(hash(s + 5) % nooks.size());
                        for (int tryI = 0; tryI < int(nooks.size()); tryI++) {
                            V2 cand = nooks[size_t((startIdx + tryI) % int(nooks.size()))] +
                                      V2{(random01(s + 19 + uint32_t(tryI)) - .5f) * 65.f,
                                         (random01(s + 29 + uint32_t(tryI)) - .5f) * 55.f};
                            if (length(cand - c.p) < 200.f)
                                continue;
                            bool taken = false;
                            for (const auto &other : previous)
                                if (other.species == Species::Octopus && other.id != c.id && other.cooldown <= 0 &&
                                    (length(other.p - cand) < 280.f || length(other.destination - cand) < 230.f)) {
                                    taken = true;
                                    break;
                                }
                            if (!taken)
                                return cand;
                        }
                    }
                    // Free-swimming open-water patrol.
                    for (int tryI = 0; tryI < 8; tryI++) {
                        float rx = width * (.20f + random01(s + 6 + uint32_t(tryI) * 7u) * .60f);
                        float ry = 240.f + random01(s + 7 + uint32_t(tryI) * 11u) * 580.f;
                        V2 cand{rx, ry};
                        if (grottoSDF(cand) < rad + 36.f)
                            continue;
                        bool clearPeer = true;
                        for (const auto &other : previous)
                            if (other.species == Species::Octopus && other.id != c.id && other.cooldown <= 0 &&
                                length(other.p - cand) < 240.f)
                                clearPeer = false;
                        if (clearPeer)
                            return cand;
                    }
                    return {width * (.28f + random01(s + 6) * .44f), 320.f + random01(s + 7) * 480.f};
                }
                // Non-Kraken biomes: pick open-water waypoints or real biome perches
                // (ice ceiling in Subglacial Vault, massif slopes in Sulphur Spires,
                // seabed in floored habitats), keeping clear of Medusae, peers, and walls.
                V2 bestCand{clamp(width * .5f, 140.f, width - 140.f), worldH * .45f};
                float bestScore = -1e9f;
                bool wantPerch = random01(s + 1) < (biome == 1 ? .30f : biome == 2 ? .32f : .38f);
                for (int tryI = 0; tryI < 16; tryI++) {
                    uint32_t ts = hash(s + uint32_t(tryI) * 97u + 13u);
                    float rx = clamp(width * (.12f + random01(ts + 1) * .76f), 110.f, width - 110.f);
                    float ceilY = surfaceCeiling(rx);
                    float floorY = biome == 2 ? massifSurface(rx) : surfaceFloor(rx, c.depth);
                    float ry = 0.f;
                    bool perched = false;
                    if (wantPerch && tryI < 8) {
                        if (biome == 1) {
                            ry = ceilY + rad + 20.f;
                            perched = true;
                        } else if (biome == 2) {
                            if (floorY < worldH - 45.f) {
                                ry = std::max(ceilY + 110.f, floorY - rad - 12.f);
                                perched = true;
                            }
                        } else if (floorY - ceilY > 220.f) {
                            ry = floorY - rad - 12.f;
                            perched = true;
                        }
                    }
                    if (!perched) {
                        float minY = ceilY + (biome == 1 ? 115.f : 95.f);
                        float maxY = biome == 1 ? (worldH - 185.f) : std::max(minY + 80.f, floorY - 125.f);
                        ry = mix(minY, maxY, random01(ts + 2));
                    }
                    V2 cand{rx, ry};
                    V2 wn;
                    float wClr = clearance(cand, wn, c.depth) - rad;
                    if (wClr < (perched ? 4.f : 18.f))
                        continue;
                    float travel = length(cand - c.p);
                    V2 ma, midA;
                    float mClr = medusaClearance(cand, ma);
                    float midClr = medusaClearance((c.p + cand) * .5f, midA);
                    float peerMin = 1e9f;
                    for (const auto &other : previous)
                        if (other.species == Species::Octopus && other.id != c.id && other.cooldown <= 0)
                            peerMin = std::min(peerMin, std::min(length(other.p - cand),
                                                                 length(other.destination - cand)));
                    float score = std::min(mClr, rad + 120.f) * 2.5f + std::min(midClr, rad + 95.f) * 1.4f +
                                  std::min(peerMin, 280.f) * .8f + std::min(wClr, 80.f) * .5f;
                    if (travel < 200.f)
                        score -= (200.f - travel) * 2.f;
                    if (mClr >= rad + 80.f && midClr >= rad + 45.f && travel >= 200.f && peerMin >= 220.f)
                        return cand;
                    if (score > bestScore) {
                        bestScore = score;
                        bestCand = cand;
                    }
                }
                return bestCand;
            };
            auto octoSurfaceAngle = [&](float lookX, bool crawling) {
                // On floors, boulders, and vertical walls, orient naturally off the rock normal.
                // Underneath overhangs and den ceilings (surf.normal.y > 0.15), tuck the mantle
                // sleekly along the stone underside with positive normal clearance rather than
                // dangling vertically downward or jamming upward into the rock roof!
                float overhang = smooth((surf.normal.y - .15f) / .55f);
                float sideSign = lookX >= 0.f ? 1.f : -1.f;
                V2 ceilTang{-surf.normal.y, surf.normal.x};
                // On sloped overhangs, orient the tucked mantle along the uphill/more-horizontal
                // rock contour so the mantle never cancels horizontally into a vertical hang;
                // on nearly flat ceilings, trail gracefully behind lookX.
                V2 tuckTang = ceilTang;
                if (biome == 3 && c.cephMode == CephMode::PerchCamouflage && overhang > .5f) {
                    // Keep the chosen flank against the roof across small
                    // changes in slope, even as the animal turns to look.
                    if (dot(tuckTang, rotate({1, 0}, c.angle)) < 0.f)
                        tuckTang *= -1.f;
                    // On a steep slope the downhill tangent can cancel the
                    // normal's horizontal component. Ease toward the normal
                    // instead of flipping the animal onto its other flank.
                    if (tuckTang.y > 0.f)
                        overhang *= 1.f - smooth((tuckTang.y - .38f) / .42f);
                } else if (std::abs(surf.normal.x) > .14f) {
                    if (tuckTang.y > 0.f)
                        tuckTang *= -1.f;
                } else if (tuckTang.x * sideSign > 0.f) {
                    tuckTang *= -1.f;
                }
                if (ceilTang.x * sideSign < 0.f)
                    ceilTang *= -1.f;
                V2 baseDir = crawling ? norm(surf.normal * .92f - ceilTang * .20f) : surf.normal;
                V2 tuckedDir = norm(surf.normal * .38f + tuckTang * .92f);
                V2 dir = norm(mix(baseDir, tuckedDir, overhang));
                return std::atan2(dir.y, dir.x);
            };

            // Territorial peer awareness: solitary octopuses notice each other and avoid sharing a perch/nook!
            bool peerClose = !octoDeep && peerId != 0 && peerDist < 220.f;
            if (peerClose && c.cephMode != CephMode::InkEscape) {
                V2 awayPeer = peerDist > 1.f ? (c.p - peerPos) / peerDist : V2{1.f, -.2f};
                force += awayPeer * (smooth(1.f - peerDist / 220.f) * 44.f);
                // Yielding rule: the non-perched intruder (or higher id if both share a mode) gives space.
                bool iYield = (c.cephMode != CephMode::PerchCamouflage && peerMode == CephMode::PerchCamouflage) ||
                              ((c.cephMode == CephMode::PerchCamouflage) == (peerMode == CephMode::PerchCamouflage) &&
                               c.id > peerId);
                if (peerDist < 155.f && iYield && c.cephMode != CephMode::JetSwim) {
                    uint32_t ts = octoSeed(79u);
                    c.flashEnergy = std::max(c.flashEnergy, .36f);
                    c.cephMode = CephMode::JetSwim;
                    c.modeTimer = ((biome == 3 ? 9.5f : 6.5f) + random01(ts + 1) * 4.5f) * widthSqrt;
                    c.jetPhase = .32f;
                    c.destination = pickOctoDest(ts);
                    V2 launchDir = norm(awayPeer * .65f + surf.normal * .55f);
                    c.v = launchDir * 58.f;
                } else if (c.cephMode == CephMode::JetSwim && length(peerPos - c.destination) < 220.f) {
                    c.destination = pickOctoDest(octoSeed(83u));
                }
            }
            // Proactive Medusa avoidance: steer clear of jellyfish bells and trailing tentacles,
            // and launch gently away if a Medusa drifts onto a perched/crawling octopus.
            V2 awayMedusa{};
            float medusaGap = !octoDeep ? medusaClearance(c.p, awayMedusa) : 1e9f;
            if (medusaGap < rad + 72.f) {
                float urgency = smooth(1.f - (medusaGap - rad * .5f) / (rad * .5f + 72.f));
                force += awayMedusa * (urgency * 115.f);
                if (medusaGap < rad + 28.f && c.cephMode != CephMode::JetSwim &&
                    c.cephMode != CephMode::InkEscape) {
                    uint32_t ms = octoSeed(87u);
                    c.cephMode = CephMode::JetSwim;
                    c.modeTimer = (6.5f + random01(ms) * 4.5f) * widthSqrt;
                    c.jetPhase = .30f;
                    c.destination = pickOctoDest(ms + 1);
                    V2 launchDir = steerClearOfMedusae(c.p, awayMedusa, 175.f);
                    c.v = launchDir * 54.f;
                }
            }

            // The body may still be out of arm's reach when the swim enters
            // the arrival radius. Check the intended foothold as well.
            bool landing = biome == 3 && !octoDeep && c.cephMode == CephMode::JetSwim &&
                           length(c.destination - c.p) < 100.f && !leftDen(c.destination) &&
                           !rightDen(c.destination) && grottoSDF(c.destination) < rad + 36.f;
            LairDen *home = biome == 3 ? visitDen(c, dt, landing) : nullptr;
            if (home && home->phase == LairDen::Phase::Tending) {
                grippingSurface = true;
                V2 perch = home->floor + home->normal * (rad + 5.f);
                force += (perch - c.p) * 13.f - c.v * 7.f;
                c.gazeTarget = mix(c.gazeTarget, home->shellPosition(home->shell), 1.f - std::exp(-dt * 6.f));
                V2 towards = norm(home->shellPosition(home->shell) - c.p);
                V2 lean = home->normal - towards * .46f;
                wantAngle = std::atan2(lean.y, lean.x);
                wantCamo = .32f;
                wantSquash = .34f;
                c.mantleInflation = mix(c.mantleInflation, .05f * std::sin(octopusBreathPhase(c, time)),
                                        1.f - std::exp(-dt * 4.f));
                c.activity = .09f;
            } else if (octoDeep && c.cephMode != CephMode::InkEscape) {
                // 3D Depth-Roaming Controller (The Kraken's Lair only):
                //   Stage 1: Swim to clear open water -> turn away from viewer -> dive FG -> Mid (cross 0.46 pop-free)
                //   Stage 2: Roam & hide behind foreground rock in Midground -> dive through arch (Stage 3) or emerge (5)
                //   Stage 3: Swim into twin archway -> turn away -> dive Mid -> Far behind background ridge (cross 0.24)
                //   Stage 4: Cruise as a hazy silhouette behind the twin-arch ridge -> return through arch (Stage 5)
                //   Stage 5: Emerge toward viewer through arch (Far->Mid) & open water (Mid->FG) back to Stage 0!
                //   Stages 6-7: Swim down behind the central lip, drift out of sight, then rise into stage 5.
                grippingSurface = true;
                float depthFactor = smooth(clamp((c.depth - .12f) / .50f));
                float perspSpd = mix(.50f, 1.f, depthFactor);
                V2 toDest = c.destination - c.p;
                float dist = length(toDest);
                V2 dir = dist > 1.f ? toDest / dist : V2{c.facingLeft ? -1.f : 1.f, 0.f};
                constexpr float diagonal = .70710678f; // sine of a 45 degree turn into depth
                // Carry the entry direction into the dive and arc upward as
                // the animal recedes. Never brake to a stop at the arch centre.
                auto diveAcross = [&](float progress) {
                    V2 path = norm(V2{c.facingLeft ? -1.f : 1.f, mix(.20f, -.65f, smooth(progress))});
                    if (c.depth >= .46f)
                        path = steerClearDirection(c.p, path, rad + 12.f, c.depth, 140.f);
                    wantAngle = std::atan2(path.y, path.x);
                    wantZFace = -diagonal;
                    force += (path * (57.f * perspSpd) - c.v) * 3.6f;
                    return mix(.22f, 1.f, smooth((-c.zFacing - .15f) / .45f));
                };
                if (c.depthStage == 1) {
                    // Leave the foreground only in open water.
                    if (c.depth >= .46f)
                        dir = steerClearDirection(c.p, dir, rad * .9f, c.depth, std::min(dist, 175.f));
                    bool clearToDive = grottoSDF(c.p) > rad + 42.f && (dist < 170.f || c.depthVel < -.005f);
                    float wantDepthVel = 0.f;
                    if (clearToDive || c.depth < .52f) {
                        float turnReady = diveAcross((.74f - c.depth) / .40f);
                        float rem = std::max(0.f, c.depth - c.depthTarget);
                        wantDepthVel = -.105f * turnReady * mix(.42f, 1.f, smooth(clamp(rem / .07f)));
                    } else {
                        wantAngle = std::atan2(dir.y, dir.x);
                        force += dir * (82.f * perspSpd);
                    }
                    c.depthVel = mix(c.depthVel, wantDepthVel, 1.f - std::exp(-dt * 2.8f));
                    c.depth = std::max(c.depthTarget, c.depth + c.depthVel * dt);
                    c.jetPhase = std::fmod(c.jetPhase + dt * .72f, 1.f);
                    float pulse = c.jetPhase < .45f ? std::sin((c.jetPhase / .45f) * pi) : 0.f;
                    c.mantleInflation = mix(c.mantleInflation, mix(.18f, -.18f, pulse), 1.f - std::exp(-dt * 8.f));
                    wantSquash = -.18f;
                    c.activity = .42f;
                    c.cephMode = CephMode::JetSwim;
                    if (c.depth <= .365f) {
                        uint32_t ds = octoSeed(101u);
                        c.depthStage = 2;
                        c.depthTarget = .34f;
                        c.destination = pickMidHideout(ds);
                        c.modeTimer = (7.f + std::pow(random01(ds + 1), 1.35f) * 17.f) * restScale;
                    }
                } else if (c.depthStage == 2) {
                    // Midground roaming & elusive hiding behind foreground boulders/bluffs!
                    float prevD = c.depth;
                    c.depth = mix(c.depth, .34f, 1.f - std::exp(-dt * 1.6f));
                    c.depthVel = mix(c.depthVel, (c.depth - prevD) / std::max(1e-4f, dt), 1.f - std::exp(-dt * 3.f));
                    wantZFace = 0.f;
                    c.cephMode = CephMode::JetSwim;
                    if (dist < 62.f) {
                        // Gently cruise/drift horizontally behind a foreground rock feature!
                        float sideSign = c.facingLeft ? -1.f : 1.f;
                        V2 lazyDrift{sideSign * (11.f + 5.f * std::sin(time * .65f + c.id)),
                                     std::cos(time * .8f + c.id) * 6.f};
                        force += (lazyDrift - c.v) * 1.9f;
                        wantAngle = std::atan2(lazyDrift.y * .6f, sideSign * 24.f);
                        wantSquash = -.10f;
                        c.activity = .16f;
                    } else {
                        dir = cruiseDirection(dir, dist, 120.f);
                        wantAngle = std::atan2(dir.y, dir.x);
                        float burst = octopusJet(c, dt, .68f, wantAngle);
                        force += dir * ((20.f + 205.f * burst) * perspSpd);
                        wantSquash = -.18f;
                        c.activity = .32f + .35f * burst;
                    }
                    if (c.modeTimer <= 0.f && (dist < 95.f || c.modeTimer < -4.f)) {
                        uint32_t ds = octoSeed(107u);
                        float midRoll = random01(ds);
                        if (midRoll < .30f) {
                            // Enter from the middle plane so the foreground
                            // stones progressively cover mantle, crown and tips.
                            c.depthStage = 6;
                            c.destination = {width * (.462f + .066f * random01(ds + 1)), worldH - 24.f};
                            c.modeTimer = 18.f + length(c.destination - c.p) / 42.f;
                        } else if (midRoll < .88f) {
                            // Dive deeper through one of the sunlit twin archways into the far background!
                            int archIdx = int(hash(ds + 2) & 1u);
                            c.depthStage = 3;
                            c.depthTarget = .14f;
                            c.destination = krakenArch(archIdx);
                            c.modeTimer = 14.f * widthSqrt;
                        } else if (midRoll < .96f) {
                            // Emerge back into the foreground from any clear open-water spot!
                            c.depthStage = 5;
                            c.depthTarget = .72f;
                            V2 emSpot{width * (.36f + random01(ds + 3) * .28f), 420.f + random01(ds + 4) * 300.f};
                            for (int k = 0; k < 6; k++) {
                                V2 cand{width * (.24f + random01(ds + 10 + uint32_t(k) * 5u) * .52f),
                                        290.f + random01(ds + 11 + uint32_t(k) * 7u) * 510.f};
                                if (grottoSDF(cand) > rad + 52.f) {
                                    emSpot = cand;
                                    break;
                                }
                            }
                            c.destination = emSpot;
                            c.modeTimer = 14.f * widthSqrt;
                        } else {
                            // Keep exploring/hiding elsewhere in the midground before switching planes!
                            c.destination = pickMidHideout(ds + 5);
                            c.modeTimer = (4.5f + random01(ds + 6) * 9.5f) * restScale;
                        }
                    }
                } else if (c.depthStage == 6 || c.depthStage == 7) {
                    // Bend the approach over the lip before turning down.
                    // Stay in continuous motion beneath the rock during the
                    // pause, surfacing a little to one side of the entry.
                    bool below = c.depthStage == 7;
                    V2 path = toDest;
                    if (!below)
                        path.y -= 282.f * smooth((std::abs(path.x) - 26.f) / 185.f);
                    c.cephMode = CephMode::JetSwim;
                    c.jetPhase = std::fmod(c.jetPhase + dt * (below ? .33f : .64f), 1.f);
                    float pulse = std::max(0.f, std::sin(c.jetPhase * 2.f * pi));
                    float speed = below ? 9.f : 63.f + 29.f * pulse;
                    V2 glide = limit(path * 1.45f, speed);
                    force += (glide - c.v) * 3.3f;
                    wantAngle = length(glide) > 3.f ? std::atan2(glide.y, glide.x) : c.angle;
                    wantZFace = -diagonal * smooth((c.p.y - 930.f) / 135.f);
                    wantSquash = -.12f;
                    c.activity = below ? .10f : .32f;
                    c.mantleInflation = mix(c.mantleInflation, (.5f - pulse) * c.activity, 1.f - std::exp(-dt * 6.f));
                    if (!below && dist < 15.f && grottoSDF(c.p) < -bodyRadius(c)) {
                        uint32_t ds = octoSeed(141u);
                        c.depthStage = 7;
                        c.modeTimer = 9.f + 19.f * random01(ds);
                        c.destination.x = width * (c.p.x < width * .5f ? .54f : .45f);
                    } else if (c.modeTimer <= 0.f) {
                        uint32_t ds = octoSeed(143u);
                        c.depthStage = 5;
                        c.depthTarget = .72f;
                        c.destination = {width * (.41f + .17f * random01(ds)), 585.f + 128.f * random01(ds + 1)};
                        c.modeTimer = 14.f * widthSqrt;
                    }
                } else if (c.depthStage == 3) {
                    // Cross the opening while moving behind the ridge.
                    c.cephMode = CephMode::JetSwim;
                    float wantDepthVel = 0.f;
                    if (dist < 44.f || c.depthVel < -.005f || c.depth < .30f) {
                        float turnReady = diveAcross((.34f - c.depth) / .20f);
                        float rem = std::max(0.f, c.depth - c.depthTarget);
                        wantDepthVel = -.086f * turnReady * mix(.42f, 1.f, smooth(clamp(rem / .06f)));
                    } else {
                        wantAngle = std::atan2(dir.y, dir.x);
                        force += dir * (66.f * perspSpd);
                    }
                    c.depthVel = mix(c.depthVel, wantDepthVel, 1.f - std::exp(-dt * 2.8f));
                    c.depth = std::max(c.depthTarget, c.depth + c.depthVel * dt);
                    c.jetPhase = std::fmod(c.jetPhase + dt * .66f, 1.f);
                    float pulse = c.jetPhase < .45f ? std::sin((c.jetPhase / .45f) * pi) : 0.f;
                    c.mantleInflation = mix(c.mantleInflation, mix(.18f, -.16f, pulse), 1.f - std::exp(-dt * 8.f));
                    wantSquash = -.18f;
                    c.activity = .38f;
                    if (c.depth <= .162f) {
                        uint32_t ds = octoSeed(113u);
                        c.depthStage = 4;
                        c.depthTarget = .14f;
                        c.destination = farWaypoint(ds);
                        c.modeTimer = (47.f + 44.f * random01(ds + 3)) * mix(1.f, restScale, .35f);
                    }
                } else if (c.depthStage == 4) {
                    // Far abyss behind the background ridge: ghostly, serene silhouette crossing or hiding behind arches!
                    float prevD = c.depth;
                    c.depth = mix(c.depth, .14f, 1.f - std::exp(-dt * 1.4f));
                    c.depthVel = mix(c.depthVel, (c.depth - prevD) / std::max(1e-4f, dt), 1.f - std::exp(-dt * 3.f));
                    wantZFace = 0.f;
                    if (dist < 65.f && c.modeTimer > 3.5f)
                        c.destination = farWaypoint(octoSeed(121u));
                    c.cephMode = CephMode::JetSwim;
                    dir = cruiseDirection(dir, dist, 120.f);
                    wantAngle = std::atan2(dir.y, dir.x);
                    float burst = octopusJet(c, dt, .55f, wantAngle);
                    force += dir * ((14.f + 158.f * burst) * perspSpd);
                    wantSquash = -.16f;
                    c.activity = .26f + .28f * burst;
                    if (c.modeTimer <= 0.f) {
                        uint32_t ds = octoSeed(127u);
                        int archIdx = length(c.p - krakenArch(0)) < length(c.p - krakenArch(1)) ? 0 : 1;
                        if (random01(ds) < .42f)
                            archIdx = 1 - archIdx;
                        c.depthStage = 5;
                        c.depthTarget = random01(ds + 1) < .24f ? .34f : .72f;
                        c.destination = krakenArch(archIdx);
                        c.modeTimer = 18.f * widthSqrt;
                    }
                } else {
                    // Stage 5: carry the approach across the opening as the
                    // animal comes forward. zFacing is the sine of the turn.
                    V2 across = norm(V2{c.facingLeft ? -1.f : 1.f, -.32f});
                    c.cephMode = CephMode::JetSwim;
                    float wantDepthVel = 0.f;
                    if (c.depth < .335f) {
                        if (dist < 44.f || c.depthVel > .005f || c.depth > .21f) {
                            wantZFace = diagonal;
                            float turnReady = mix(.22f, 1.f, smooth((c.zFacing - .15f) / .45f));
                            float rem = std::max(0.f, .355f - c.depth);
                            float ease = c.depthTarget <= .40f ? mix(.42f, 1.f, smooth(clamp(rem / .06f))) : 1.f;
                            wantDepthVel = .092f * turnReady * ease;
                            force += (across * (52.f * perspSpd) - c.v) * 3.8f;
                            wantAngle = std::atan2(across.y, across.x);
                        } else {
                            wantAngle = std::atan2(dir.y, dir.x);
                            force += dir * (62.f * perspSpd);
                        }
                        c.depthVel = mix(c.depthVel, wantDepthVel, 1.f - std::exp(-dt * 2.8f));
                        c.depth = std::min(.355f, c.depth + c.depthVel * dt);
                        if (c.depth >= .335f) {
                            uint32_t ds = octoSeed(131u);
                            if (c.depthTarget <= .40f) {
                                c.depthStage = 2;
                                c.depthTarget = .34f;
                                c.destination = pickMidHideout(ds + 1);
                                c.modeTimer = (5.5f + std::pow(random01(ds + 2), 1.3f) * 12.f) * restScale;
                            } else {
                                c.destination = c.p + across * 280.f;
                            }
                        }
                    } else {
                        // The outward line through an arch can end inside a
                        // side bluff. Bank toward the skylight before the
                        // foreground collision surface cuts off that line.
                        if (dist < 60.f)
                            c.destination = c.p + across * 240.f;
                        if (grottoSDF(c.destination) < rad + 48.f)
                            c.destination = {width * .5f, 450.f};
                        dir = norm(c.destination - c.p);
                        bool clearToSurface = grottoSDF(c.p) > rad + 48.f;
                        if (clearToSurface) {
                            wantZFace = diagonal;
                            float turnReady = mix(.24f, 1.f, smooth((c.zFacing - .15f) / .45f));
                            float rem = std::max(0.f, c.depthTarget - c.depth);
                            wantDepthVel = .105f * turnReady * mix(.45f, 1.f, smooth(clamp(rem / .07f)));
                            force += (dir * (52.f * perspSpd) - c.v) * 3.4f;
                            wantAngle = std::atan2(dir.y, dir.x);
                        } else {
                            wantAngle = std::atan2(dir.y, dir.x);
                            force += dir * (74.f * perspSpd);
                        }
                        c.depthVel = mix(c.depthVel, wantDepthVel, 1.f - std::exp(-dt * 2.8f));
                        c.depth = std::min(c.depthTarget, c.depth + c.depthVel * dt);
                        if (c.depth >= .64f) {
                            uint32_t ds = octoSeed(139u);
                            c.depthStage = 0;
                            c.depthVel = 0.f;
                            c.cephMode = CephMode::JetSwim;
                            c.modeTimer = (6.0f + random01(ds + 1) * 6.0f) * widthSqrt;
                            c.destination = pickOctoDest(ds + 2);
                        }
                    }
                    c.jetPhase = std::fmod(c.jetPhase + dt * .68f, 1.f);
                    float pulse = c.jetPhase < .45f ? std::sin((c.jetPhase / .45f) * pi) : 0.f;
                    c.mantleInflation = mix(c.mantleInflation, mix(.18f, -.16f, pulse), 1.f - std::exp(-dt * 8.f));
                    wantSquash = -.14f;
                    c.activity = .38f;
                }
                if (std::abs(c.v.x) > 5.f)
                    c.facingLeft = c.v.x < 0.f;
            } else if (c.cephMode == CephMode::InkEscape) {
                // Classic octopus "flash -> ink decoy -> vanish into camouflage" escape jet,
                // continuously steering around rock overhangs & out of crevice mouths into open water!
                V2 rawFlee = length(c.evasionDirection) > .01f ? norm(c.evasionDirection) : V2{0.f, -1.f};
                V2 clearFlee = steerClearDirection(c.p, rawFlee, rad, c.depth, 210.f);
                clearFlee = steerClearOfMedusae(c.p, clearFlee, 210.f);
                c.evasionDirection = norm(mix(rawFlee, clearFlee, 1.f - std::exp(-dt * 9.f)));
                V2 flee = c.evasionDirection;
                wantAngle = std::atan2(flee.y, flee.x); // Mantle leads along flee vector!
                c.jetPhase = std::fmod(c.jetPhase + dt * 1.4f, 1.f);
                float pulse = c.jetPhase < .45f ? std::sin((c.jetPhase / .45f) * pi) : 0.f;
                c.mantleInflation = mix(c.mantleInflation, -.22f * pulse, 1.f - std::exp(-dt * 12.f));
                wantSquash = -.25f;
                wantCamo = .92f; // Rapidly shifts into stealth camouflage right behind the ink decoy!
                force += flee * (125.f + 195.f * pulse);
                c.activity = .9f;
                if (biome == 3)
                    grippingSurface = true;
                if (c.modeTimer <= 0.f) {
                    uint32_t es = octoSeed(7u);
                    if (surf.dist < rad + 60.f) {
                        c.cephMode = CephMode::PerchCamouflage;
                        c.modeTimer = (9.0f + random01(es) * 9.0f) * restScale;
                        c.camoGoal = 1.f;
                    } else {
                        c.cephMode = CephMode::JetSwim;
                        c.modeTimer = ((biome == 3 ? 9.f : 6.f) + random01(es) * 4.5f) * widthSqrt;
                        c.destination = pickOctoDest(es + 1);
                        c.camoGoal = 1.f;
                    }
                }
            } else if (c.cephMode == CephMode::PerchCamouflage) {
                if (surf.dist > rad + 125.f) {
                    // Never rubber-band yank an open-water octopus toward a distant floor; swim smoothly instead!
                    uint32_t ps = octoSeed(13u);
                    c.cephMode = CephMode::JetSwim;
                    c.destination = pickOctoDest(ps);
                    c.modeTimer = ((biome == 3 ? 7.0f : 5.5f) + random01(ps + 1) * 5.0f) * widthSqrt;
                } else {
                    grippingSurface = true;
                    // Sometimes engages deep Predator-style rock camouflage, sometimes rests visibly!
                    wantCamo = c.camoGoal;
                    wantSquash = c.camoGoal > .5f ? .42f : .24f;
                    // Press flush onto the rock/seabed contour so the sitting body & curled arms never hover!
                    V2 perchPt = surf.point + surf.normal * (rad + 1.2f);
                    force += (perchPt - c.p) * 8.5f - c.v * 5.5f;
                    float perchLookX = (biome == 3 && (c.p.x < width * .32f || c.p.x > width * .68f))
                                           ? (width * .5f - c.p.x)
                                           : (c.facingLeft ? -1.f : 1.f);
                    if (surf.normal.y > .15f)
                        c.facingLeft = perchLookX < 0.f;
                    wantAngle = octoSurfaceAngle(perchLookX, false);
                    float breath = biome == 3 ? octopusBreathPhase(c, time) : time * 1.25f + c.id;
                    c.mantleInflation = mix(c.mantleInflation, .045f * std::sin(breath), 1.f - std::exp(-dt * 4.f));
                    c.activity = .03f;
                    // World-reactive curiosity: a shoal fish passing right in front of a resting octopus
                    // can organically pique its interest without waiting for a fixed rest timer!
                    if (bestInterest < 145.f && c.chromaCooldown <= 0.f && c.modeTimer > 2.f) {
                        uint32_t cs = octoSeed(17u);
                        c.chromaCooldown = 7.f + random01(cs + 1) * 8.f;
                        float curiosity = biome == 3 ? (explorer ? .31f : .59f) : .42f;
                        if (random01(cs) < curiosity) {
                            c.cephMode = CephMode::CuriosityProbe;
                            c.modeTimer = 2.6f + random01(cs + 2) * 4.2f;
                            c.flashEnergy = std::max(c.flashEnergy, .24f);
                        }
                    }
                    if (c.modeTimer <= 0.f) {
                        uint32_t s = octoSeed(11u);
                        float roll = random01(s);
                        c.flashEnergy = .34f; // Subtle wake-up chromatophore shift from camouflage.
                        float swimChance = inDen ? .72f : biome == 1 ? .78f
                                                      : mix(.24f, .48f, mood * .60f + boldness * .40f);
                        if (biome == 3) {
                            swimChance += explorer ? .16f : -.06f;
                            if (!inDen && peerMode == CephMode::JetSwim)
                                swimChance *= .5f;
                        }
                        if (roll < swimChance) {
                            if (canDive && random01(s + 17) < (inDen ? .17f : .44f)) {
                                startDepthDive(s);
                                c.v = surf.normal * 48.f;
                            } else {
                                c.cephMode = CephMode::JetSwim;
                                c.modeTimer =
                                    ((biome == 3 ? 6.5f : 5.5f) + std::pow(random01(s + 1), 1.3f) * 8.0f) * widthSqrt;
                                c.jetPhase = random01(s + 8) * .35f + .25f;
                                c.destination = pickOctoDest(s);
                                c.v = surf.normal * (52.f + random01(s + 9) * 24.f);
                            }
                        } else if (roll < swimChance + .22f) {
                            // Quiet pause in place: uncurl a probing arm & look out into the cavern!
                            c.cephMode = CephMode::CuriosityProbe;
                            c.modeTimer = (2.8f + std::pow(random01(s + 1), 1.3f) * 6.5f) * restScale;
                        } else if (surf.kind == SurfaceKind::LeftGlass || surf.kind == SurfaceKind::RightGlass ||
                                   surf.kind == SurfaceKind::IceCeiling || surf.kind == SurfaceKind::CaveCeiling) {
                            c.cephMode = CephMode::GlassClimb;
                            c.modeTimer = 3.2f + std::pow(random01(s + 1), 1.3f) * 9.5f;
                            c.wallClimbDir = random01(s + 3) > .5f ? -1 : 1;
                        } else {
                            c.cephMode =
                                surf.kind == SurfaceKind::RockSlope ? CephMode::RockClimb : CephMode::BenthicWalk;
                            c.modeTimer = 2.8f + std::pow(random01(s + 1), 1.3f) * 11.5f;
                            c.facingLeft =
                                c.p.x > width * .74f ? true : (c.p.x < width * .26f ? false : (random01(s + 4) > .5f));
                            c.wallClimbDir = c.facingLeft ? -1 : 1;
                        }
                    }
                }
            } else if (c.cephMode == CephMode::BenthicWalk || c.cephMode == CephMode::RockClimb) {
                grippingSurface = true;
                // Automatically switch between flat BenthicWalk, steep RockClimb, and vertical Glass/Ceiling climb!
                if ((surf.kind == SurfaceKind::LeftGlass || surf.kind == SurfaceKind::RightGlass ||
                     surf.kind == SurfaceKind::CaveCeiling) &&
                    surf.dist < rad + 42.f) {
                    c.cephMode = CephMode::GlassClimb;
                    c.modeTimer = 5.5f + random01(c.id + uint32_t(time)) * 3.5f;
                    if (surf.kind != SurfaceKind::CaveCeiling)
                        c.wallClimbDir = -1; // Climb UP the tank glass!
                } else if (surf.dist > rad + 110.f) {
                    uint32_t ws = octoSeed(19u);
                    c.cephMode = CephMode::JetSwim;
                    c.modeTimer = ((biome == 3 ? 9.f : 6.f) + random01(ws) * 4.5f) * widthSqrt;
                    c.destination = pickOctoDest(ws + 1);
                } else {
                    c.cephMode = surf.kind == SurfaceKind::RockSlope ? CephMode::RockClimb : CephMode::BenthicWalk;
                    bool climbing = c.cephMode == CephMode::RockClimb;
                    float hoverH = (climbing ? 3.5f : 7.f) * scale + 1.8f * std::sin(time * 2.8f + c.id);
                    V2 targetPt = surf.point + surf.normal * (rad + hoverH);
                    // Follow surface contour smoothly using signed wallClimbDir so vertical crags & boulder faces
                    // never stall when tang.x passes through zero!
                    if (c.wallClimbDir == 0)
                        c.wallClimbDir = c.facingLeft ? -1 : 1;
                    V2 tang = V2{-surf.normal.y, surf.normal.x} * float(c.wallClimbDir);
                    // Unstick from tight concave crevice corners by reversing along rock or launching out!
                    if (biome == 3 && blockedOnRock(tang)) {
                        c.wallClimbDir = -c.wallClimbDir;
                        tang *= -1.f;
                    }
                    // Reverse away from an encroaching peer octopus instead of crawling right over it.
                    if (peerClose && peerDist < 200.f && dot(tang, peerPos - c.p) > 0.f) {
                        c.wallClimbDir = -c.wallClimbDir;
                        tang *= -1.f;
                    }
                    if (std::abs(tang.x) > .35f)
                        c.facingLeft = tang.x < 0.f;
                    // Deliberate, unhurried benthic crawl with organic pause-and-step pacing.
                    float paceWave = .52f + .48f * smooth(.5f + .5f * std::sin(time * .65f + c.id * 1.7f));
                    float walkSpd = (climbing ? 22.f : 26.f) * (.55f + .55f * supportRatio) * paceWave;
                    force += (targetPt - c.p) * 7.2f + (tang * walkSpd - c.v) * 2.6f;
                    if (planted > 0)
                        force += limit(anchorPull * .45f, 35.f);
                    wantAngle = octoSurfaceAngle(std::abs(tang.x) > .15f ? tang.x : (c.facingLeft ? -1.f : 1.f), true);
                    wantSquash = climbing ? .12f : .04f;
                    c.mantleInflation =
                        mix(c.mantleInflation, .06f * std::sin(time * 2.0f + c.id), 1.f - std::exp(-dt * 4.f));
                    c.activity = .26f * paceWave;
                    if (bestInterest < 135.f && c.chromaCooldown <= 0.f && c.modeTimer > 1.5f) {
                        uint32_t cs = octoSeed(29u);
                        c.chromaCooldown = 6.5f + random01(cs + 1) * 9.f;
                        if (random01(cs) < .38f) {
                            c.cephMode = CephMode::CuriosityProbe;
                            c.modeTimer = 2.4f + random01(cs + 2) * 4.0f;
                        }
                    }
                    if (c.modeTimer <= 0.f) {
                        uint32_t s = octoSeed(23u);
                        float roll = random01(s);
                        float camoCut = peerResting ? .12f : .32f + (1.f - mood) * .20f;
                        float probeCut = camoCut + .20f;
                        if (roll < camoCut) {
                            c.cephMode = CephMode::PerchCamouflage;
                            c.modeTimer = (4.5f + std::pow(random01(s + 1), 1.35f) * 20.f) * restScale;
                            c.camoGoal = random01(s + 10) < .68f ? 1.f : 0.f;
                        } else if (roll < probeCut) {
                            c.cephMode = CephMode::CuriosityProbe;
                            c.modeTimer = (2.6f + std::pow(random01(s + 1), 1.3f) * 6.5f) * restScale;
                        } else if (roll < probeCut + .18f) {
                            // Reverse walk direction and keep exploring crags along the substrate!
                            c.facingLeft = !c.facingLeft;
                            c.wallClimbDir = -c.wallClimbDir;
                            c.modeTimer = 2.5f + std::pow(random01(s + 1), 1.3f) * 10.5f;
                        } else {
                            // Agile darting swim to a new perch, rocky crevice, overhang, or 3D midground/archway dive!
                            if (canDive && random01(s + 17) < .48f) {
                                startDepthDive(s);
                                c.v += surf.normal * 48.f;
                            } else {
                                c.cephMode = CephMode::JetSwim;
                                c.modeTimer = ((biome == 3 ? 6.5f : 5.5f) + std::pow(random01(s + 1), 1.3f) * 7.5f) * widthSqrt;
                                c.jetPhase = random01(s + 8) * .35f + .25f;
                                c.destination = pickOctoDest(s);
                                c.v += surf.normal * (52.f + random01(s + 9) * 24.f);
                            }
                        }
                    }
                }
            } else if (c.cephMode == CephMode::GlassClimb) {
                grippingSurface = true;
                // Climb vertically up/down left/right tank glass OR crawl upside-down along ice/cave overhangs!
                bool isCeiling = surf.kind == SurfaceKind::IceCeiling || surf.kind == SurfaceKind::CaveCeiling;
                bool onEdge = (surf.kind == SurfaceKind::LeftGlass || surf.kind == SurfaceKind::RightGlass ||
                               isCeiling) &&
                              surf.dist < rad + 75.f;
                if (!onEdge || c.modeTimer <= 0.f || (!isCeiling && c.p.y < 165.f)) {
                    uint32_t s = octoSeed(37u);
                    float roll = random01(s);
                    if (onEdge && isCeiling && roll < .45f) {
                        // Settle calmly right onto the overhang to rest and camouflage!
                        c.cephMode = CephMode::PerchCamouflage;
                        c.modeTimer = (10.f + random01(s + 1) * 11.f) * restScale;
                        c.camoGoal = random01(s + 4) < .72f ? 1.f : 0.f;
                    } else if (canDive && roll < .76f) {
                        startDepthDive(s);
                        c.v = surf.normal * 48.f;
                    } else {
                        c.cephMode = CephMode::JetSwim;
                        c.modeTimer = (7.5f + random01(s + 1) * 4.5f) * widthSqrt;
                        c.jetPhase = .35f;
                        c.destination = pickOctoDest(s);
                        c.v = surf.normal * 60.f;
                    }
                } else {
                    V2 clingPt = surf.point + surf.normal * (rad + 4.f);
                    V2 climbDir;
                    if (isCeiling) {
                        // Follow the true curved ceiling tangent rather than a rigid horizontal vector.
                        V2 ceilTang{-surf.normal.y, surf.normal.x};
                        float wantX = c.facingLeft ? -1.f : 1.f;
                        if (ceilTang.x * wantX < 0.f)
                            ceilTang *= -1.f;
                        if (biome == 3 && blockedOnRock(ceilTang)) {
                            c.facingLeft = !c.facingLeft;
                            ceilTang *= -1.f;
                        }
                        climbDir = ceilTang;
                    } else {
                        climbDir = {0.f, float(c.wallClimbDir)};
                    }
                    float climbSpd = 21.f * (.55f + .55f * supportRatio);
                    force += (clingPt - c.p) * 6.8f + (climbDir * climbSpd - c.v) * 2.6f;
                    wantAngle = octoSurfaceAngle(isCeiling ? climbDir.x : (c.facingLeft ? -1.f : 1.f), true);
                    wantSquash = .14f;
                    c.activity = .28f;
                }
            } else if (c.cephMode == CephMode::CuriosityProbe) {
                grippingSurface = surf.dist < rad + 65.f;
                if (grippingSurface) {
                    V2 holdPt = surf.point + surf.normal * (rad + 4.f);
                    force += (holdPt - c.p) * 6.5f - c.v * 3.8f;
                } else {
                    force += -c.v * 1.8f;
                }
                V2 toGaze = c.gazeTarget - c.p;
                c.facingLeft = toGaze.x < 0.f;
                wantAngle = grippingSurface
                                ? octoSurfaceAngle(std::abs(toGaze.x) > 8.f ? toGaze.x : (c.facingLeft ? -1.f : 1.f),
                                                   false)
                                : -pi * .5f;
                wantSquash = .08f;
                c.activity = .22f;
                if (c.modeTimer <= 0.f) {
                    uint32_t ps = octoSeed(43u);
                    if (grippingSurface && random01(ps) < (peerResting ? .13f : .46f)) {
                        c.cephMode = CephMode::PerchCamouflage;
                        c.modeTimer = (9.5f + random01(ps + 1) * 11.f) * restScale;
                        c.camoGoal = random01(ps + 2) < .65f ? 1.f : 0.f;
                    } else if (grippingSurface) {
                        c.cephMode = CephMode::BenthicWalk;
                        c.modeTimer = 6.5f + random01(ps + 1) * 6.0f;
                    } else {
                        c.cephMode = CephMode::JetSwim;
                        c.modeTimer = (7.5f + random01(ps + 1) * 4.5f) * widthSqrt;
                        c.destination = pickOctoDest(ps + 2);
                    }
                }
            } else if (c.cephMode == CephMode::JetSwim) {
                // Agile mantle-first pulsed siphon darting with bidirectional crevice portals & ray-fan steering!
                V2 navTarget = c.destination;
                if (biome == 3) {
                    bool inLeftDen = leftDen(c.p);
                    bool destLeftDen = c.destination.x < width * .20f && c.destination.y > 760.f;
                    bool inRightAlcove = rightDen(c.p);
                    bool destRightAlcove = c.destination.x > width * .80f && c.destination.y > 690.f;
                    if (inLeftDen && !destLeftDen)
                        navTarget = {width * .30f, 795.f}; // Exit cleanly out Left Den mouth first!
                    else if (inRightAlcove && !destRightAlcove)
                        navTarget = {width * .70f, 735.f}; // Exit cleanly out Right Alcove mouth first!
                    else if (destLeftDen && !inLeftDen)
                        navTarget = {width * .245f, 820.f}; // Enter cleanly past left boulder into Left Den!
                    else if (destRightAlcove && !inRightAlcove)
                        navTarget = {width * .765f, 745.f}; // Enter cleanly past right sea-stack into Right Alcove!
                }
                if (biome != 3) {
                    V2 destAway;
                    if (length(c.destination - c.p) < 240.f && medusaClearance(c.destination, destAway) < rad + 55.f)
                        c.destination = pickOctoDest(octoSeed(91u));
                }
                V2 toDest = navTarget - c.p;
                float dist = length(c.destination - c.p);
                float navDist = length(toDest);
                V2 rawDir = navDist > 1.f ? toDest / navDist : V2{c.facingLeft ? -1.f : 1.f, -.1f};
                rawDir = cruiseDirection(rawDir, navDist, surf.dist - rad);
                float cadence = .84f + .09f * std::sin(1.14f * time + moodPhase);
                if (biome == 3)
                    wantZFace = -.46f * smooth((std::abs(c.angularVelocity) - .45f) / 2.1f);
                V2 dir = steerClearDirection(c.p, rawDir, rad * .9f, c.depth, std::min(navDist, 175.f));
                dir = steerClearOfMedusae(c.p, dir, std::min(navDist, 200.f));
                wantAngle = std::atan2(dir.y, dir.x);
                c.facingLeft = dir.x < 0.f;
                float burst = octopusJet(c, dt, cadence, wantAngle);
                // Feather the stroke at speed to leave room for a coast between jets.
                float effort = mix(315.f, 82.f, smooth((length(c.v) - 86.f) / 48.f));
                float thrust = effort * burst * std::sqrt(scale);
                wantSquash = -.22f;
                if ((home || landing) && dist < 95.f && navDist < 95.f) {
                    // Brake before the lip so the arms can take over.
                    force += dir * (dist * 2.f) - c.v * 3.f;
                } else
                    force += dir * (18.f + thrust);
                c.activity = clamp(.36f + thrust / 170.f);
                // Suppress habitat repulsion when purposefully darting into rocky crevices & upper overhangs,
                // or when landing onto a real perch surface in other biomes.
                if (biome == 3 || (dist < 130.f && surf.dist < rad + 95.f))
                    grippingSurface = true;
                // Steer past the undersides of lower spurs on the way up.
                bool roof = surf.kind == SurfaceKind::CaveCeiling && c.p.y < 380.f && c.destination.y < 380.f;
                // Use the same reach for both landings. A slow approach can
                // otherwise trigger a floor perch just before a ceiling grip.
                bool withinReach = surf.dist < rad + 52.f;
                bool hang = roof && dist < 125.f && withinReach;
                bool climbable = surf.kind == SurfaceKind::LeftGlass || surf.kind == SurfaceKind::RightGlass ||
                                 surf.kind == SurfaceKind::IceCeiling || roof;
                // During a return only the home shelf should end the swim.
                if (!home && !hang && climbable && medusaGap > rad + 45.f &&
                    surf.dist < rad + 46.f && (dot(dir, surf.normal) < -.12f || dist < 120.f)) {
                    c.cephMode = CephMode::GlassClimb;
                    c.modeTimer = 6.0f;
                    c.wallClimbDir = c.p.y > worldH * .5f ? -1 : 1;
                    c.facingLeft = c.p.x > width * .5f;
                } else if (!home && biome == 3 && (hang || (dist < 72.f && withinReach))) {
                    // Arrived right beside a rocky grotto crevice/ledge — tuck flush against the stone & rest quietly!
                    uint32_t ns = octoSeed(53u);
                    c.cephMode = CephMode::PerchCamouflage;
                    c.modeTimer = ((inDen ? 5.5f : 10.f) + std::pow(random01(ns), 1.35f) * 18.f) * restScale;
                    c.camoGoal = random01(ns + 1) < (inDen ? .78f : .22f) ? 1.f : 0.f;
                    if (hang) {
                        c.modeTimer = (13.f + 13.f * random01(ns)) * restScale;
                        c.camoGoal = random01(ns + 1) < .78f ? .82f + .15f * random01(ns + 3)
                                                            : .35f + .20f * random01(ns + 3);
                        c.chromaCooldown = c.modeTimer * .76f;
                    } else if (!inDen && peerResting && !peerHigh && random01(ns + 7) < .77f) {
                        // If the other animal has settled here, explore the
                        // contour on foot before choosing a resting spot.
                        c.cephMode = CephMode::RockClimb;
                        c.modeTimer = 5.f + 8.f * random01(ns + 2);
                        c.wallClimbDir = c.facingLeft ? -1 : 1;
                    } else if (!inDen) {
                        // Let the arms settle before a passing fish can
                        // prompt a probe. Usually retain some skin colour.
                        c.chromaCooldown = std::max(c.chromaCooldown, 6.f + 4.f * random01(ns + 2));
                        if (c.camoGoal == 0.f)
                            c.camoGoal = .22f + .34f * random01(ns + 3);
                    }
                } else if (!home && !landing && biome == 3 && dist < 72.f) {
                    // Arrived at an open-water patrol point (far from any rock) — never yank into PerchCamouflage!
                    // Smoothly dive into midground or continue cruising onward to a fresh spot.
                    uint32_t ns = octoSeed(55u);
                    if (canDive && random01(ns) < .50f) {
                        startDepthDive(ns);
                    } else {
                        c.destination = pickOctoDest(ns + 1);
                        c.modeTimer = (6.5f + random01(ns + 2) * 5.5f) * widthSqrt;
                    }
                } else if (!home && (c.modeTimer <= 0.f || (biome != 3 && dist < 85.f))) {
                    uint32_t js = octoSeed(59u);
                    if (surf.dist < rad + 65.f && medusaGap > rad + 45.f) {
                        c.cephMode = random01(js) < .62f ? CephMode::PerchCamouflage : CephMode::BenthicWalk;
                        c.modeTimer = c.cephMode == CephMode::PerchCamouflage
                                          ? (10.f + random01(js + 1) * 11.f) * restScale
                                          : (6.5f + random01(js + 1) * 6.0f);
                        if (c.cephMode == CephMode::PerchCamouflage)
                            c.camoGoal = random01(js + 2) < .70f ? 1.f : 0.f;
                    } else if (canDive && random01(js) < .50f) {
                        startDepthDive(js);
                    } else {
                        c.destination = pickOctoDest(js + 1);
                        c.modeTimer = ((biome == 3 ? 9.5f : 6.0f) + random01(js + 2) * 4.5f) * widthSqrt;
                    }
                }
            } else {
                // Fallback: immediately transition into a natural streamlined glide or rock perch
                // (never hover vertically in a cartoon parachute-bell pose!).
                uint32_t ds = octoSeed(71u);
                if (surf.dist < rad + 52.f) {
                    c.cephMode = CephMode::PerchCamouflage;
                    c.modeTimer = (9.5f + random01(ds + 1) * 10.f) * restScale;
                    c.camoGoal = random01(ds + 2) < .68f ? 1.f : 0.f;
                } else if (canDive && random01(ds) < .48f) {
                    startDepthDive(ds);
                } else {
                    c.cephMode = CephMode::JetSwim;
                    c.modeTimer = ((biome == 3 ? 9.5f : 5.5f) + random01(ds + 1) * 4.5f) * widthSqrt;
                    c.destination = pickOctoDest(ds + 2);
                }
                wantAngle = std::atan2(c.v.y, std::abs(c.v.x) > 4.f ? c.v.x : (c.facingLeft ? -20.f : 20.f));
                c.activity = .24f;
            }

            // Give each new activity time to develop. Crossing a change of
            // slope is still the same walk, and should never reset its clock.
            if (biome == 3 && !home && !octoDeep && c.cephMode != previousMode) {
                auto walking = [](CephMode m) { return m == CephMode::BenthicWalk || m == CephMode::RockClimb; };
                bool walk = walking(c.cephMode) && !walking(previousMode);
                bool perch = c.cephMode == CephMode::PerchCamouflage;
                if (walk || perch || c.cephMode == CephMode::GlassClimb || c.cephMode == CephMode::CuriosityProbe) {
                    uint32_t key = hash(bSeed ^ c.id * 8713u ^ c.decisions * 917u ^ uint32_t(time * 7.f));
                    float linger = random01(key);
                    c.modeTimer += (perch ? 3.f : 1.6f) + (perch || walk ? 9.f : 4.f) * linger * linger;
                    if (walk || perch) {
                        // A passing fish used to interrupt the very first step.
                        float settle = std::min(c.modeTimer, (perch ? 9.f : 4.f) + 5.f * random01(key + 1));
                        c.chromaCooldown = std::max(c.chromaCooldown, settle);
                    }
                }
            }

            // Keep the crown square to the footholds. Only the soft mantle
            // settles sideways, after the arms have taken the weight.
            bool onShelf = biome == 3 && !octoDeep && !home && c.cephMode == CephMode::PerchCamouflage &&
                           surf.normal.y < -.35f;
            if (!onShelf)
                c.perchLean = 0.f;
            float lean = 0.f;
            // Physical mantle-clearance check: never let the bulbous mantle crown (which extends ~45 px
            // from c.p along angle) poke upward into a low den roof, ice ceiling, or overhanging rock ledge!
            if (!octoDeep && c.cephMode != CephMode::JetSwim && c.cephMode != CephMode::InkEscape) {
                auto mantleClear = [&](float ang) {
                    V2 d{std::cos(ang), std::sin(ang)};
                    V2 n;
                    float g1 = clearance(c.p + d * (24.f * scale), n, c.depth);
                    float g2 = clearance(c.p + d * (38.f * scale), n, c.depth);
                    float g3 = clearance(c.p + d * (48.f * scale), n, c.depth);
                    return std::min({g1, g2, g3});
                };
                float reqClear = 18.f * scale;
                if (mantleClear(wantAngle) < reqClear) {
                    float bestAng = wantAngle;
                    float bestScore = -1e9f;
                    constexpr std::array<float, 14> sweep = {.35f,  -.35f, .70f,  -.70f, 1.05f, -1.05f, 1.40f,
                                                             -1.40f, 1.75f, -1.75f, 2.15f, -2.15f, 2.60f, -2.60f};
                    for (float off : sweep) {
                        float cand = std::remainder(wantAngle + off, 2 * pi);
                        float clr = mantleClear(cand);
                        // Prefer full clearance, minimal deviation from desired posture, and leaning sideways
                        // along the overhang rather than hanging vertically straight down (+pi/2).
                        float horizBonus = std::abs(std::cos(cand)) * 14.f;
                        float downPenalty = std::max(0.f, std::sin(cand) - .55f) * 18.f;
                        float score = std::min(clr, reqClear * 1.6f) * 2.4f - std::abs(off) * 7.5f + horizBonus -
                                      downPenalty;
                        if (score > bestScore) {
                            bestScore = score;
                            bestAng = cand;
                        }
                    }
                    wantAngle = bestAng;
                }
                if (onShelf && previousMode == CephMode::PerchCamouflage && c.restPigment > .01f) {
                    if (c.perchLean == 0.f) {
                        uint32_t key = hash(bSeed ^ c.id * 8713u ^ c.decisions * 917u);
                        // Alert, relaxed and lying low. Prefer the other flank
                        // if the slope would point the mantle straight up.
                        constexpr float tilts[] = {.57f, 1.f, 1.45f};
                        float tilt = tilts[key % 3] * ((key & 8u) ? 1.f : -1.f);
                        if (std::abs(std::cos(wantAngle + tilt)) < .36f ||
                            mantleClear(wantAngle + tilt) < 15.f * scale)
                            tilt = -tilt;
                        c.perchLean = tilt;
                    }
                    // Unfold before a planned departure so the swimming
                    // stroke starts with the mantle aligned with the crown.
                    float settled = smooth(c.restPigment / .85f) * smooth(c.modeTimer / 1.6f);
                    lean = c.perchLean * settled * smooth((-surf.normal.y - .35f) / .35f);
                    // A narrow shelf may not have room for the full fold.
                    // Find the deepest safe angle on the chosen side.
                    if (mantleClear(wantAngle + lean) < 15.f * scale) {
                        float safe = 0.f, blocked = lean;
                        for (int i = 0; i < 5; ++i) {
                            float trial = (safe + blocked) * .5f;
                            if (mantleClear(wantAngle + trial) < 15.f * scale)
                                blocked = trial;
                            else
                                safe = trial;
                        }
                        lean = safe;
                    }
                    wantSquash = mix(wantSquash, .12f, smooth(std::abs(lean) / 1.45f));
                }
            }

            // Smoothly steer body angle, steady non-twitchy 3/4 head yaw, & spring-damped mantle motion!
            // Project gaze/travel onto the head's local lateral axis so 3/4 yaw stays naturally oriented
            // toward open water whether on the floor, on a vertical wall, or tucked under a rock ceiling!
            V2 localRight{-std::sin(c.angle), std::cos(c.angle)};
            V2 lookVec = (c.cephMode == CephMode::ParachuteDrift || c.cephMode == CephMode::CuriosityProbe)
                             ? (c.gazeTarget - c.p)
                         : (length(c.v) > 10.f) ? c.v
                                                : V2{c.facingLeft ? -1.f : 1.f, 0.f};
            if (surf.normal.y > .20f && grippingSurface)
                lookVec = lookVec + surf.normal * (length(lookVec) * .35f + 12.f);
            float yawProj = length(lookVec) > 1.f ? dot(norm(lookVec), localRight) : (c.facingLeft ? -1.f : 1.f);
            float wantYaw = yawProj < 0.f ? -.66f : .66f;
            if (c.perchLean != 0.f)
                wantYaw = -std::copysign(.66f, c.perchLean);
            // Keep the same eye visible while gliding nearly straight. Tiny
            // changes in cross-flow should not roll the head from side to side.
            if (c.cephMode == CephMode::JetSwim && std::abs(yawProj) < .12f)
                wantYaw = std::copysign(.66f, c.bodyYaw);
            c.bodyYaw = mix(c.bodyYaw, wantYaw, 1.f - std::exp(-dt * 1.45f));
            c.zFacing = mix(c.zFacing, wantZFace, 1.f - std::exp(-dt * 1.7f));
            if (c.cephMode == CephMode::JetSwim && previousMode == CephMode::JetSwim) {
                bankLairOctopus(c, wantAngle, force, dt);
            } else {
                c.angularVelocity = 0.f;
                float dAng = std::remainder(wantAngle - c.angle, 2 * pi);
                c.angle = std::remainder(c.angle + clamp(dAng, -dt * 3.6f, dt * 3.6f), 2 * pi);
                float mantleLag = -clamp(dot(c.v, rotate({-1.f, 0.f}, c.angle + pi * .5f)) * .0035f, -.32f, .32f);
                float mErr = std::remainder(c.angle + lean + mantleLag - c.mantleAngle, 2 * pi);
                c.mantleAngVel += (mErr * 28.f - c.mantleAngVel * 6.5f) * dt;
                c.mantleAngle = std::remainder(c.mantleAngle + c.mantleAngVel * dt, 2 * pi);
            }
            // Elongate/compress boneless mantle visually when squeezing through narrow rocky openings!
            if (biome == 3 && surf.dist < rad + 14.f &&
                grottoSDF(c.p + surf.normal * (rad * 2.2f)) < rad * 1.4f) {
                wantSquash = std::min(wantSquash, -.32f);
            }
            c.mantleSquash = mix(c.mantleSquash, wantSquash, 1.f - std::exp(-dt * 5.5f));
            c.webSpread = mix(c.webSpread, wantWeb, 1.f - std::exp(-dt * 4.5f));
            // Keep some of the roof colour while exploring the underside
            // or feeling along it between longer bouts of camouflage.
            if (biome == 3 && !octoDeep && grippingSurface && c.cephMode != CephMode::InkEscape &&
                c.cephMode != CephMode::JetSwim && surf.kind == SurfaceKind::CaveCeiling) {
                float contact = smooth((390.f - c.p.y) / 80.f) * smooth(1.f - (surf.dist - rad) / 30.f);
                wantCamo = std::max(wantCamo, contact * (.55f + .10f * std::sin(time * .38f + c.id)));
            }
            float camoRate = c.cephMode == CephMode::InkEscape ? 3.8f
                             : wantCamo > c.camoBlend          ? .95f
                                                               : 4.2f;
            c.camoBlend = mix(c.camoBlend, wantCamo, 1.f - std::exp(-dt * camoRate));
            // Let the animal settle before the mottling develops. Release it
            // quickly as the arms lift, without changing camouflage behaviour.
            bool resting = biome == 3 && !octoDeep && c.cephMode == CephMode::PerchCamouflage;
            float contact = resting ? smooth(1.f - (surf.dist - rad) / 18.f) * smooth(1.f - length(c.v) / 32.f) : 0.f;
            c.restPigment = mix(c.restPigment, contact, 1.f - std::exp(-dt * (resting ? .92f : 4.8f)));
            // Spontaneous playful chromatophore colour waves when relaxed!
            c.skinPlayTimer -= dt;
            if (c.skinPlayTimer <= 0.f) {
                uint32_t ps = octoSeed(89u);
                if (c.fear < .15f && c.camoBlend < .35f && c.cephMode != CephMode::InkEscape) {
                    c.skinPlayEnergy = 1.f;
                    c.skinPlaySlot = int(hash(ps + 1) % 5u);
                    c.skinPlayTimer = 11.f + random01(ps + 2) * 14.f;
                } else {
                    c.skinPlayTimer = 3.5f + random01(ps + 3) * 4.5f;
                }
            }
            if (c.skinPlayEnergy > 0.f)
                c.skinPlayEnergy = std::max(0.f, c.skinPlayEnergy - dt * .18f);
            c.wavePhase += dt * (2.f + c.flashEnergy * 8.f + c.skinPlayEnergy * 4.8f);
            c.energy -= dt * .016f;
            if (grippingSurface)
                habitat *= .08f;
        } else if (c.species == Species::Angelfish || c.species == Species::Lyretail) {
            force += steerReefFish(c, dt, alarm);
            c.energy -= dt * .018f;
        } else {
            auto pickShrimpDest = [&](V2 escapeBias) {
                if (biome == 2) {
                    const Chimney *mainCh = nullptr;
                    for (const auto &ch : chimneys)
                        if (!ch.background) {
                            mainCh = &ch;
                            break;
                        }
                    float H = mainCh ? mainCh->height : 460.f;
                    float minClear = bodyRadius(c) + 22.f;
                    float legHeight = 7.5f * creatureScale(c);
                    if (c.depthStage >= 1) {
                        // Distant volcanic spire residents graze along their assigned far-Z formation.
                        float seedF = float(seed % 1024u);
                        float s0 = std::sin(seedF * .73f + 1.1f);
                        float s1 = std::cos(seedF * .51f + 2.4f);
                        const float bedY = 1095.f;
                        float sc = spireEyeZ / (spireEyeZ + spireShrimpZ(c));
                        for (int attempt = 0; attempt < 10; attempt++) {
                            uint32_t salt = c.id + uint32_t(time) * 17u + uint32_t(++c.decisions) * 131u;
                            float x, y;
                            if (length(escapeBias) > .1f && attempt < 4) {
                                float side = escapeBias.x >= 0.f ? 1.f : -1.f;
                                x = clamp(c.p.x + side * (55.f + random01(salt + 17) * 90.f), 60.f, width - 115.f);
                                y = c.p.y - 25.f - random01(salt + 31) * 55.f;
                            } else {
                                float u0 = random01(salt + 11), u1 = random01(salt + 19), u2 = random01(salt + 29);
                                V2 pt3{};
                                if (c.depthStage == 1) {
                                    float bx = width * (.205f + .030f * s0);
                                    if (u0 < .64f) {
                                        float h = .16f + .72f * u1;
                                        pt3 = {bx + 22.f + 22.f * h + (u2 - .5f) * mix(96.f, 38.f, h),
                                               bedY - H * (.12f + .56f * h)};
                                    } else {
                                        pt3 = {bx + mix(-215.f, -35.f, u1), bedY - H * (.13f + .20f * u2)};
                                    }
                                } else if (c.depthStage == 2) {
                                    float bx = width * (.535f + .035f * s1);
                                    if (u0 < .62f) {
                                        float h = .14f + .78f * u1;
                                        pt3 = {bx - 18.f - 18.f * h + (u2 - .5f) * mix(70.f, 26.f, h),
                                               bedY - H * (.08f + .35f * h)};
                                    } else {
                                        pt3 = {bx + mix(20.f, 112.f, u1), bedY - H * (.09f + .18f * u2)};
                                    }
                                } else {
                                    float bx = width * (.705f - .020f * s0);
                                    pt3 = {bx + mix(-160.f, -64.f, u1), bedY - H * (.12f + .18f * u2)};
                                }
                                x = clamp(width * .5f + (pt3.x - width * .5f) * sc, 60.f, width - 115.f);
                                y = worldH * .5f + (pt3.y - worldH * .5f) * sc;
                                // Occasional short hover just above the distant ridge crest.
                                if (random01(salt + 43) < .24f)
                                    y -= 24.f + random01(salt + 53) * 48.f;
                            }
                            float ceilY = surfaceCeiling(x) + 45.f;
                            float safeBot = std::max(ceilY, std::min(massifSurface(x), floor(x)) -
                                                                std::max(minClear + 6.f, 52.f));
                            y = clamp(y, ceilY, safeBot);
                            V2 normal;
                            if (clearance({x, y}, normal, c.depth) >= minClear) {
                                c.destination = {x, y};
                                return;
                            }
                        }
                        float safeX = clamp(c.p.x, 60.f, width - 115.f);
                        float ceilY = surfaceCeiling(safeX) + 60.f;
                        float safeBot = std::max(ceilY, std::min(massifSurface(safeX), floor(safeX)) -
                                                            std::max(minClear + 6.f, 58.f));
                        c.destination = {safeX, clamp(c.p.y - 25.f, ceilY, safeBot)};
                        return;
                    }
                    float cx = mainCh ? mainCh->base.x : width * .72f;
                    float minX = clamp(cx - 265.f, 60.f, width - 160.f);
                    float maxX = clamp(cx + 275.f, minX + 80.f, width - 115.f);
                    for (int attempt = 0; attempt < 10; attempt++) {
                        uint32_t salt = c.id + uint32_t(time) * 17u + uint32_t(++c.decisions) * 131u;
                        float x;
                        float y;
                        if (length(escapeBias) > .1f && attempt < 4) {
                            float side = escapeBias.x >= 0.f ? 1.f : -1.f;
                            float hop = 75.f + random01(salt + 17) * 115.f;
                            x = clamp(c.p.x + side * hop, std::max(60.f, minX - 65.f), maxX);
                            float ceilY = surfaceCeiling(x) + 45.f;
                            float safeBot = std::max(ceilY, floor(x) - std::max(minClear + 6.f, 58.f));
                            y = clamp(massifSurface(x) - 35.f - random01(salt + 31) * 95.f, ceilY, safeBot);
                        } else {
                            float pick = random01(salt + 11);
                            bool behindMassif = c.depth < spireForeground;
                            if (behindMassif) {
                                // Still migrating forward from the distant rift: target clear water above the
                                // foreground massif summit/shoulders so the approach never clips into the rock.
                                x = mix(minX, maxX, random01(salt + 19));
                                float ceilY = surfaceCeiling(x) + 45.f;
                                float safeBot = std::max(ceilY, std::min(massifSurface(x), floor(x)) -
                                                                    std::max(minClear + 6.f, 52.f));
                                y = clamp(massifSurface(x) - 34.f - random01(salt + 31) * 78.f, ceilY, safeBot);
                            } else if (pick < .44f && mainCh && mainCh->ventCount > 0) {
                                // Perch and feed along the warm mineral-crusted spire rims near the 4 vents.
                                const auto &v = mainCh->vents[size_t(hash(salt + 7u) % uint32_t(mainCh->ventCount))];
                                x = clamp(v.p.x + (random01(salt + 17) - .5f) * 140.f, minX, maxX);
                                float ceilY = surfaceCeiling(x) + 45.f;
                                float safeBot = std::max(ceilY, floor(x) - std::max(minClear + 6.f, 58.f));
                                y = clamp(massifSurface(x) - legHeight, ceilY, safeBot);
                            } else if (pick < .76f) {
                                // Cling to a front basalt terrace face slightly below the jagged massif ridge.
                                x = mix(minX + 18.f, maxX, random01(salt + 19));
                                float ceilY = surfaceCeiling(x) + 45.f;
                                float safeBot = std::max(ceilY, floor(x) - std::max(minClear + 6.f, 58.f));
                                y = clamp(massifSurface(x) + 16.f + random01(salt + 31) * 84.f, ceilY, safeBot);
                            } else {
                                // Short feeding hover beside the smoking chimneys to catch drifting vent motes.
                                x = mix(minX, maxX, random01(salt + 23));
                                float ceilY = surfaceCeiling(x) + 45.f;
                                float safeBot = std::max(ceilY, floor(x) - std::max(minClear + 6.f, 58.f));
                                y = clamp(massifSurface(x) - 24.f - random01(salt + 37) * 86.f, ceilY, safeBot);
                            }
                        }
                        V2 normal;
                        if (clearance({x, y}, normal, c.depth) >= minClear) {
                            c.destination = {x, y};
                            return;
                        }
                    }
                    uint32_t fb = hash(c.id * 97u + c.decisions * 53u + bSeed);
                    float safeX = mix(minX, maxX, random01(fb));
                    float ceilY = surfaceCeiling(safeX) + 60.f;
                    float safeBot = std::max(ceilY, floor(safeX) - std::max(minClear + 6.f, 65.f));
                    c.destination = {safeX, clamp(massifSurface(safeX) - 42.f, ceilY, safeBot)};
                    return;
                }
                float margin = std::min(115.f, width * .12f);
                float minClear = bodyRadius(c) + 26.f;
                for (int attempt = 0; attempt < 10; attempt++) {
                    uint32_t salt = c.id + uint32_t(time) * 17u + uint32_t(++c.decisions) * 131u;
                    float x;
                    if (length(escapeBias) <= .1f && (attempt % 3 == 2)) {
                        x = margin + random01(salt + 17) * std::max(40.f, width - 2.f * margin);
                    } else {
                        float side = length(escapeBias) > .1f && attempt < 4
                                         ? (escapeBias.x >= 0 ? 1.f : -1.f)
                                         : (c.p.x < width * .12f ? 1.f
                                            : (c.p.x > width * .88f ? -1.f : ((hash(salt) & 1) ? 1.f : -1.f)));
                        float hop = (180.f + random01(salt + 17) * 430.f) * widthSqrt;
                        x = clamp(c.p.x + side * hop, margin, width - margin);
                    }
                    float ceilY = surfaceCeiling(x) + 45.f;
                    float floorY = surfaceFloor(x, c.depth);
                    float legHeight = 7.5f * creatureScale(c);
                    float y = clamp(floorY - (45 + random01(salt + 31) * 250), ceilY, std::max(ceilY, floorY - 35.f));
                    bool seabedPerch = biome == 6 && c.fear < .1f && random01(salt + 57) < .58f;
                    if (seabedPerch)
                        y = floorY - legHeight;
                    if (length(escapeBias) > .1f && escapeBias.y < -.2f && attempt < 4)
                        y = std::max(ceilY, y - 90.f);
                    V2 normal;
                    float cl = clearance({x, y}, normal, c.depth);
                    bool boneClear = true;
                    if (biome == 6 && !whaleBones.empty()) {
                        float cz = whaleZ(c.depth);
                        float bm = 14.f * creatureScale(c);
                        if (whaleBones.distance({x, y}, cz) < bm)
                            boneClear = false;
                        else if (length(escapeBias) <= .1f) {
                            for (float u : {.33f, .66f})
                                if (whaleBones.distance(mix(c.p, V2{x, y}, u), cz) < 6.f) {
                                    boneClear = false;
                                    break;
                                }
                        }
                    }
                    bool floorOnly = seabedPerch && normal.x == 0.f && normal.y == -1.f && cl >= legHeight - 1.f;
                    if (boneClear && (cl >= minClear || floorOnly)) {
                        c.destination = {x, y};
                        return;
                    }
                }
                // Varied full-width fallback instead of piling blocked shrimp into one central X!
                uint32_t fb = hash(c.id * 97u + c.decisions * 53u + bSeed);
                for (int t = 0; t < 8; t++) {
                    float safeX = margin + random01(fb + uint32_t(t) * 19u) * std::max(40.f, width - 2.f * margin);
                    float safeY = std::max(surfaceCeiling(safeX) + 60.f, surfaceFloor(safeX, c.depth) - 120.f);
                    V2 normal;
                    bool boneOk = biome != 6 || whaleBones.empty() ||
                                  whaleBones.distance({safeX, safeY}, whaleZ(c.depth)) >= 14.f;
                    if (boneOk && clearance({safeX, safeY}, normal, c.depth) >= minClear * .75f) {
                        c.destination = {safeX, safeY};
                        return;
                    }
                }
                float safeX = margin + random01(fb) * std::max(40.f, width - 2.f * margin);
                float safeY = std::max(surfaceCeiling(safeX) + 60.f, surfaceFloor(safeX, c.depth) - 120.f);
                c.destination = {safeX, safeY};
            };
            auto releaseBonePatch = [&](float cd) {
                if (c.bonePatch >= 0 && c.bonePatch < int(bonePatches.size())) {
                    auto &patch = bonePatches[size_t(c.bonePatch)];
                    if (patch.occupant == c.id)
                        patch.occupant = 0;
                    patch.cooldown = std::max(patch.cooldown, cd);
                }
                c.bonePatch = -1;
                c.bonePickTimer = 0.f;
                c.boneShiftOffset = 0.f;
            };
            auto reserveBonePatch = [&]() -> bool {
                if (biome != 6 || bonePatches.empty() || c.fear >= .12f)
                    return false;
                int occupied = 0, eyeSocketOccupied = 0;
                for (const auto &p : bonePatches)
                    if (p.occupant != 0) {
                        ++occupied;
                        if (p.kind == 0)
                            ++eyeSocketOccupied;
                    }
                if (occupied >= 4)
                    return false;
                uint32_t salt = hash(c.id * 431u + uint32_t(time * 3.f) + (++c.decisions) * 97u + bSeed);
                int bestIdx = -1;
                float bestScore = -1e9f;
                for (size_t pi = 0; pi < bonePatches.size(); ++pi) {
                    const auto &patch = bonePatches[pi];
                    if (patch.occupant != 0 || patch.cooldown > 0.f)
                        continue;
                    if (patch.kind == 0 && eyeSocketOccupied > 0)
                        continue;
                    if (preference == DepthPreference::Near && patch.depth < .58f)
                        continue;
                    if (preference == DepthPreference::Mid && (patch.depth < .28f || patch.depth >= .66f))
                        continue;
                    if (preference == DepthPreference::Far && patch.depth >= .28f)
                        continue;
                    if (preference == DepthPreference::Natural && std::abs(patch.depth - c.depthTarget) > .38f &&
                        !(patch.kind == 0 && c.depthTarget >= .32f))
                        continue;
                    float d2d = length(patch.p - c.p);
                    float boneBlockPen = 0.f;
                    if (!whaleBones.empty()) {
                        float cz = whaleZ(c.depth);
                        if (whaleBones.distance(mix(c.p, patch.p, .5f), mix(cz, patch.z, .5f)) < 4.f)
                            boneBlockPen = 95.f;
                    }
                    float score = (patch.kind == 0 ? 180.f : 0.f) - d2d * .22f - boneBlockPen -
                                  std::abs(patch.depth - c.depth) * 140.f + random01(salt + uint32_t(pi) * 29u) * 120.f;
                    if (score > bestScore) {
                        bestScore = score;
                        bestIdx = int(pi);
                    }
                }
                if (bestIdx < 0)
                    return false;
                auto &patch = bonePatches[size_t(bestIdx)];
                patch.occupant = c.id;
                c.bonePatch = bestIdx;
                c.boneShiftOffset = 0.f;
                c.destination = {patch.p.x, patch.p.y - 7.5f * creatureScale(c)};
                return true;
            };
            c.rest -= dt;
            bool disturbed = c.fear > .15f || length(escape) > .25f;
            if (c.bonePatch >= 0 && disturbed)
                releaseBonePatch(8.f);
            if (!c.swimming && (c.rest <= 0 || disturbed)) {
                releaseBonePatch(10.f);
                c.swimming = true;
                c.locomotionClock = 0;
                c.finWavePhase = 0;
                uint32_t visitKey = hash(c.id * 577u + uint32_t(time * 5.f) + c.decisions * 41u + bSeed);
                if (biome == 2 && preference == DepthPreference::Roaming && !disturbed &&
                    random01(visitKey + 13u) < .45f) {
                    c.depthStage = (c.depthStage + 1 + int(hash(visitKey + 29u) % 3u)) % 4;
                    c.depthTarget = spireShrimpTargetDepth(c.depthStage, c.id, bSeed ^ visitKey);
                }
                if (biome != 6 || disturbed || random01(visitKey) >= .46f || !reserveBonePatch())
                    pickShrimpDest({});
            }
            if (c.swimming) {
                c.locomotionClock += dt;
                bool targetingBone = biome == 6 && c.bonePatch >= 0 && c.bonePatch < int(bonePatches.size());
                bool blocked = !targetingBone && c.locomotionClock > 1.8f && length(habitat) > 38.f &&
                               dot(c.destination - c.p, habitat) < 0.f;
                if (blocked || c.locomotionClock > (targetingBone ? 15.f : 11.f) * widthSqrt) {
                    if (targetingBone)
                        releaseBonePatch(6.f);
                    V2 away = length(habitat) > 1.f ? norm(habitat)
                                                    : V2{c.p.x > width * .5f ? -1.f : 1.f, -.5f};
                    pickShrimpDest(away);
                    c.locomotionClock = 0;
                }
            }
            V2 d = c.destination - c.p;
            float dist = length(d);
            bool targetingBone = biome == 6 && c.bonePatch >= 0 && c.bonePatch < int(bonePatches.size());
            bool boneAligned = !targetingBone || std::abs(c.depth - bonePatches[size_t(c.bonePatch)].depth) < .007f;
            bool spireDepthAligned = biome != 2 || std::abs(c.depth - c.depthTarget) < .03f;
            if (c.swimming && dist < (targetingBone ? 14.f : 28.f) && boneAligned && spireDepthAligned &&
                c.fear < .15f) {
                c.swimming = false;
                c.depthVel = 0.f;
                c.locomotionClock = 0;
                if (targetingBone) {
                    const auto &patch = bonePatches[size_t(c.bonePatch)];
                    c.depth = patch.depth;
                    c.projection = whaleShrimpScale(c.depth);
                    c.destination = {patch.p.x + c.boneShiftOffset, patch.p.y - 7.5f * creatureScale(c)};
                    c.v *= .35f;
                    c.rest = 8.f + random01(c.id * 71u + uint32_t(time * 3.f)) * 10.f;
                    c.bonePickTimer = 2.2f + random01(c.id * 113u + uint32_t(time * 7.f)) * 2.4f;
                } else {
                    c.destination = c.p;
                    if (biome == 6 && surfaceFloor(c.p.x, c.depth) - c.p.y < bodyRadius(c) + 55.f)
                        c.destination.y = surfaceFloor(c.p.x, c.depth) - 7.5f * creatureScale(c);
                    bool nearSupport = biome != 1 &&
                                       (surfaceFloor(c.p.x, c.depth) - c.p.y <= std::max(28.f, bodyRadius(c) + 16.f) ||
                                        (biome == 2 && c.depthStage == 0 &&
                                         c.p.y >= massifSurface(c.p.x) - std::max(24.f, bodyRadius(c) + 10.f)));
                    float restHash = random01(c.id * 43u + uint32_t(time * 2.f));
                    c.rest = !nearSupport ? (2.2f + restHash * 4.0f)
                           : biome == 2   ? (3.5f + restHash * 6.5f)
                                          : (4.f + restHash * 10.f);
                }
            }
            if (c.swimming) {
                float u = clamp(c.turnElapsed / c.turnDuration);
                float turning = 4 * u * (1 - u);
                // Measure progress along the course so the bob from a kick
                // doesn't itself call for a deeper stroke. Let gravity help
                // on descents and reserve a full curl for urgent swimming.
                V2 course = norm(d);
                float pace = clamp(dot(c.v, course) / 75.f);
                float climb = -course.y;
                float pushOff = (1.f - smooth(c.locomotionClock / .5f)) * clamp(1.f - length(c.v) / 38.f);
                float effort = .16f + .46f * pace + climb * (climb > 0.f ? .24f : .15f) +
                               .3f * pushOff + .38f * c.fear;
                float drive = clamp(effort) * smooth(dist / 105.f);
                c.swimDrive = mix(c.swimDrive, drive, 1.f - std::exp(-dt * 4.f));
                // A brisk curl drives the lift, then the abdomen unfolds during
                // the glide. Vary cadence continuously without skipping a beat.
                float cadence = .82f + .22f * random01(c.id * 317u) + .15f * c.swimDrive +
                                .09f * wander + .23f * c.fear;
                c.finWavePhase = std::fmod(c.finWavePhase + 2 * pi * cadence * dt, 2 * pi);
                float cycle = c.finWavePhase / (2 * pi);
                float kick = clamp(cycle / .24f);
                float pulse = 4.f * kick * (1.f - kick);
                float curl = smooth(kick) * (1 - smooth((cycle - .24f) / .48f));
                c.stroke = c.swimDrive * curl + .14f * turning * (1.f - curl);
                float impulse = std::sqrt(c.swimDrive);
                float flick = pulse * impulse;
                c.activity = std::max(c.activity, std::max(flick, turning * .35f));
                float paceScale = biome == 6 ? mix(1.f, c.projection, .75f) : 1.f;
                float cruise = std::min(41.f, dist * .7f) * (1 - .28f * turning) * paceScale;
                // The pulse averages .16 over a cycle. Balance that lift with
                // a gentle settle to avoid accumulating a vertical drift.
                float lift = std::sqrt(creatureScale(c));
                force += course * (cruise * 2.4f + flick * 145.f * paceScale) - c.v * 2.4f +
                         V2{0, (.16f * impulse - flick) * 205.f * lift} + escape * 160;
            } else {
                c.swimDrive *= std::exp(-dt * 8.f);
                c.stroke *= std::exp(-dt * 6.f);
                bool anchored = targetingBone;
                if (!anchored && biome != 1) {
                    float reach = std::max(28.f, bodyRadius(c) + 16.f);
                    if (surfaceFloor(c.p.x, c.depth) - c.p.y <= reach) {
                        anchored = true;
                    } else if (biome == 2 && c.depthStage == 0 &&
                               c.p.y >= massifSurface(c.p.x) - std::max(24.f, bodyRadius(c) + 10.f)) {
                        anchored = true;
                    } else if (biome == 2 && c.depthStage >= 1) {
                        const Chimney *mainCh = nullptr;
                        for (const auto &ch : chimneys)
                            if (!ch.background) {
                                mainCh = &ch;
                                break;
                            }
                        float H = mainCh ? mainCh->height : 460.f;
                        float topRatio = c.depthStage == 1 ? .66f : c.depthStage == 2 ? .42f : .28f;
                        float sc = spireEyeZ / (spireEyeZ + spireShrimpZ(c));
                        float crestScreenY = worldH * .5f + ((1095.f - H * topRatio) - worldH * .5f) * sc;
                        anchored = c.p.y >= crestScreenY;
                    } else {
                        SurfaceHit hit = nearestSurface(c.p, c.depth);
                        if (hit.dist <= bodyRadius(c) + 14.f && hit.kind != SurfaceKind::LeftGlass &&
                            hit.kind != SurfaceKind::RightGlass)
                            anchored = true;
                    }
                }
                if (targetingBone) {
                    const auto &patch = bonePatches[size_t(c.bonePatch)];
                    c.bonePickTimer -= dt;
                    if (c.bonePickTimer <= 0.f && c.rest > 2.2f) {
                        uint32_t sk = hash(c.id * 311u + uint32_t(time * 11.f) + (++c.decisions) * 53u + bSeed);
                        float span = patch.kind == 0 ? 7.f : 11.f;
                        c.boneShiftOffset = (random01(sk) * 2.f - 1.f) * span;
                        c.bonePickTimer = 2.0f + random01(sk + 1) * 2.8f;
                    }
                    float legH = 7.5f * creatureScale(c);
                    c.destination = {patch.p.x + c.boneShiftOffset,
                                     patch.p.y - legH + c.boneShiftOffset * std::sin(patch.slope)};
                    force += (c.destination - c.p) * 5.5f - c.v * 4.8f;
                    habitat *= .05f;
                    separate *= .25f;
                    // Animated bone grazing yields a gentle capped trickle without draining open-water nutrients.
                    c.energy = std::min(1.f, c.energy + dt * .014f);
                } else if (anchored) {
                    if (biome == 2) {
                        // Vent shrimp graze bacterial mats along the warm volcanic spires with subtle picking motion.
                        force += (c.destination - c.p) * 3.6f - c.v * 3.8f + V2{std::sin(c.phase * .35f) * 2.2f, 0.f};
                        separate *= .45f;
                        c.energy = std::min(1.f, c.energy + dt * .018f);
                    } else {
                        force += (c.destination - c.p) * 2.0f - c.v * 2.8f + V2{std::sin(c.phase * .2f) * 2.5f, 0.f};
                    }
                    habitat *= .08f;
                } else {
                    // Suspended in open water: never pin motionlessly in mid-water—let the local water
                    // current carry the shrimp with gentle passive settling until its next swim stroke.
                    c.destination = c.p;
                    force += (flow - c.v) * 2.4f +
                             V2{std::sin(c.phase * .35f) * 1.4f, 3.2f + std::cos(c.phase * .28f) * 1.1f};
                }
            }
            c.energy -= dt * .023f;
        }
        if (crossing.size && std::abs(c.depth - crossing.depth()) < .1f) {
            // Give the passing shell room without startling the whole school.
            V2 delta = c.p - crossing.p;
            float radius = .65f * crossing.reach() + bodyRadius(c);
            force += norm(delta) * (165.f * smooth(1.f - length(delta) / (1.6f * radius)));
        }
        force += limit(separate, c.species == Species::Medusa ? 12.f : 230.f) + habitat;
        float entrainment = c.species == Species::Medusa ? .17f : c.species == Species::Shrimp ? .2f : .24f;
        force += (flow - c.v) * entrainment;
        c.v += force * dt;
        if (c.species == Species::Hunter) {
            // Anisotropic keel drag resists sideways slip so turns carve smooth arcs.
            V2 forward = rotate({1, 0}, c.angle);
            V2 side{-forward.y, forward.x};
            float axial = dot(c.v, forward), lateral = dot(c.v, side);
            axial *= std::exp(-dt * (axial < 0 ? 2.8f : .65f));
            lateral *= std::exp(-dt * 3.4f);
            c.v = forward * axial + side * lateral;
        } else if (c.species == Species::Squid) {
            if (c.squidYawTurning) {
                // Smooth isotropic water drag during a 3D yaw reversal so the exit glide isn't clipped.
                c.v *= std::exp(-dt * 1.15f);
            } else {
                // Hydrodynamic dart keel drag: low axial drag so each siphon pulse carries a long serene glide,
                // while supporting occasional gentle arms-first fin-glides without excessive resistance!
                V2 forward = rotate({1, 0}, c.angle);
                V2 side{-forward.y, forward.x};
                float axial = dot(c.v, forward), lateral = dot(c.v, side);
                float axialDrag = c.squidBackward ? (axial < 0.f ? .24f : 1.15f)
                                                  : (axial > 0.f ? .42f : 1.15f);
                axial *= std::exp(-dt * axialDrag);
                lateral *= std::exp(-dt * 4.4f);
                c.v = forward * axial + side * lateral;
            }
        } else {
            float drag = c.species == Species::Medusa ? .34f : .25f;
            c.v *= std::exp(-dt * drag);
        }
        c.v = limit(c.v, c.species == Species::Hunter       ? 140.f
                         : c.species == Species::Shoal      ? 145.f
                         : c.species == Species::Squid      ? 132.f
                         : c.species == Species::Octopus    ? 135.f
                         : c.species == Species::Medusa     ? 78.f
                         : c.species == Species::Shrimp     ? 115.f
                         : c.species == Species::Angelfish  ? 88.f
                         : c.species == Species::Lyretail   ? 118.f
                         : c.species == Species::Snook      ? 124.f
                                                            : 90.f);
        c.p += c.v * dt;
        constrain(c);
        if (c.species == Species::Shrimp) {
            float speed = length(c.v);
            if (c.swimming && speed > 6.f) {
                constexpr float maxPitch = .65f;
                bool left = c.facingLeft;
                if (std::abs(c.v.x) > std::max(5.f, speed * .22f))
                    left = c.v.x < 0;
                if (left != c.facingLeft && c.turnElapsed >= c.turnDuration) {
                    c.facingLeft = left;
                    c.turnStartYaw = c.bodyYaw;
                    c.turnElapsed = 0;
                }
                // Stay upright: mirror horizontal reversals smoothly in 3D, and only pitch
                // gently while travelling. Small hovering drift never flips orientation.
                float pitch = std::atan2(c.v.y, std::abs(c.v.x) + 22) * std::cos(c.bodyYaw);
                pitch = clamp(pitch, -maxPitch, maxPitch);
                float rate = std::min(.95f, speed / std::max(25.f, bodyRadius(c) * 2));
                float turn = clamp((pitch - c.bodyPitch) * 2.4f, -rate, rate);
                c.angularVelocity = mix(c.angularVelocity, turn, 1 - std::exp(-dt * 4));
                c.angularVelocity = clamp(c.angularVelocity, -rate, rate);
                c.bodyPitch = clamp(c.bodyPitch + c.angularVelocity * dt, -maxPitch, maxPitch);
            } else {
                c.angularVelocity = 0;
                float targetPitch = (biome == 6 && c.species == Species::Shrimp && c.bonePatch >= 0 &&
                                     c.bonePatch < int(bonePatches.size()))
                                        ? bonePatches[size_t(c.bonePatch)].slope
                                        : clamp(c.v.y * .006f * std::cos(c.bodyYaw), -.18f, .18f);
                if (biome == 2 && c.depthStage == 0) {
                    float mY = massifSurface(c.p.x);
                    if (std::abs(c.p.y - (mY - 7.5f * creatureScale(c))) < 26.f) {
                        float mSlope = (massifSurface(c.p.x + 4.f) - massifSurface(c.p.x - 4.f)) / 8.f;
                        targetPitch = clamp(std::atan(mSlope), -.52f, .52f);
                    }
                }
                c.bodyPitch = mix(c.bodyPitch, targetPitch, 1.f - std::exp(-dt * 2.8f));
            }
            c.angle = c.bodyPitch + (c.facingLeft ? pi : 0);
            updateYaw(c, dt);
        } else if (c.species == Species::Shoal) {
            updateShoalPose(c, dt);
        } else if (c.species == Species::Snook) {
            float speed = length(c.v);
            if (speed > 4.f) {
                bool left = c.facingLeft;
                if (std::abs(c.v.x) > std::max(9.f, speed * .26f))
                    left = c.v.x < 0.f;
                if (left != c.facingLeft && c.turnElapsed >= c.turnDuration * .92f) {
                    c.facingLeft = left;
                    c.turnStartYaw = std::remainder(c.bodyYaw, 2.f * pi);
                    // Turn naturally either towards (+Z) or away (-Z) from the viewer,
                    // following any active depth drift or alternating smoothly per turn.
                    float turnSign = std::abs(c.depthVel) > .012f
                                         ? (c.depthVel > 0.f ? 1.f : -1.f)
                                         : ((hash(c.id * 97u + (++c.decisions) * 31u) & 1u) ? 1.f : -1.f);
                    float goalYaw = left ? (turnSign > 0.f ? pi : -pi) : 0.f;
                    float deltaYaw = std::remainder(goalYaw - c.turnStartYaw, 2.f * pi);
                    if (std::abs(std::abs(deltaYaw) - pi) < .15f)
                        deltaYaw = turnSign * (left ? pi : -pi);
                    c.turnAngle = c.turnStartYaw + deltaYaw;
                    c.turnDuration = clamp(1.05f + .32f * random01(c.id * 131u + c.decisions * 17u) -
                                               .35f * c.fear,
                                           .62f, 1.42f);
                    c.turnElapsed = 0.f;
                }
                float wantPitch = clamp(std::atan2(c.v.y, std::abs(c.v.x) + 22.f), -.40f, .40f);
                c.bodyPitch = mix(c.bodyPitch, wantPitch, 1.f - std::exp(-dt * 3.4f));
                c.angle = std::atan2(c.v.y, c.v.x);
            }
            float prevYaw = c.bodyYaw;
            if (c.turnElapsed < c.turnDuration) {
                c.turnElapsed = std::min(c.turnDuration, c.turnElapsed + dt);
                float u = clamp(c.turnElapsed / std::max(.05f, c.turnDuration));
                // Smooth quintic ease-in-out so the turn accelerates into a muscular C-arc and glides out cleanly.
                float s = u * u * u * (u * (u * 6.f - 15.f) + 10.f);
                c.bodyYaw = mix(c.turnStartYaw, c.turnAngle, s);
            } else {
                float restYaw = c.facingLeft ? pi : 0.f;
                float err = std::remainder(restYaw - c.bodyYaw, 2.f * pi);
                c.bodyYaw = std::remainder(c.bodyYaw + err * (1.f - std::exp(-dt * 4.f)), 2.f * pi);
            }
            float rawRate = dt > 1e-4f ? std::remainder(c.bodyYaw - prevYaw, 2.f * pi) / dt : 0.f;
            c.yawVelocity = mix(c.yawVelocity, clamp(rawRate, -4.2f, 4.2f), 1.f - std::exp(-dt * 7.f));
            c.snookBank = mix(c.snookBank, clamp(c.yawVelocity * .16f, -.32f, .32f), 1.f - std::exp(-dt * 4.5f));
        } else if (c.species == Species::Ribbon && length(c.v) > 3) {
            float desired = std::atan2(c.v.y, c.v.x);
            float delta = std::remainder(desired - c.angle, 2 * pi);
            c.angle += clamp(delta, -dt * 6.f, dt * 6.f);
        }
        if (c.species != Species::Hunter) {
            int fx = int(clamp(c.p.x / (width / fieldW), 0, fieldW - 1)),
                fy = int(clamp(c.p.y / 15, 0, fieldH - 1));
            auto &cell = field[fy * fieldW + fx];
            float eat = std::min(cell.food, dt * .1f * std::max(0.f, 1 - c.energy));
            cell.food -= eat;
            c.energy = clamp(c.energy + eat * 1.8f);
            cell.scent = clamp(cell.scent + dt * .02f, 0, 2);
            if (eat > .0002f) {
                if (c.species != Species::Medusa)
                    c.activity = std::max(c.activity, .15f);
                stats.meals++;
            }
        }
        c.energy = clamp(c.energy);
        if (c.energy < .015f && c.age > 120) {
            c.cooldown = 6 + random01(c.id) * 14;
            feed(c.p, .15f);
        }
    }
    for (int i : caught)
        if (creatures[i].cooldown <= 0) {
            creatures[i].cooldown = 10 + random01(uint32_t(i)) * 12;
            feed(creatures[i].p, .3f);
        }
    resolveBodies(dt);
    for (auto &c : creatures)
        if (c.cooldown <= 0) {
            c.trail[0] = c.p;
            if (c.species == Species::Eel) {
                updateEelBody(c, dt);
                continue;
            }
            float segment = (c.species == Species::Ribbon ? ribbonSegment : 2.f) * creatureScale(c);
            V2 back = c.species == Species::Ribbon ? rotate({-1, 0}, c.angle) : V2{};
            for (size_t k = 1; k < c.trail.size(); k++) {
                V2 d = c.trail[k] - c.trail[k - 1];
                if (c.species == Species::Ribbon) {
                    // Keep the worm extended even when braking. Limit the bend
                    // between links so a tight turn cannot fold it in half.
                    V2 side{-back.y, back.x};
                    float bend = clamp(dot(d, side), -.26f * segment, .26f * segment);
                    back = norm(back * std::max(dot(d, back), segment * .9f) + side * bend);
                    c.trail[k] = c.trail[k - 1] + back * segment;
                } else if (float l = length(d); l > segment)
                    c.trail[k] = c.trail[k - 1] + d * (segment / l);
            }
        }
    std::vector<size_t> medusae;
    std::vector<size_t> cephalopods;
    for (size_t i = 0; i < creatures.size(); i++) {
        if (creatures[i].cooldown > 0)
            continue;
        if (creatures[i].species == Species::Medusa)
            medusae.push_back(i);
        else if (creatures[i].species == Species::Squid || creatures[i].species == Species::Octopus)
            cephalopods.push_back(i);
    }
    parallelFor(medusae.size(), 1, [&](size_t begin, size_t end) {
        for (size_t i = begin; i < end; i++)
            updateFilaments(creatures[medusae[i]], dt);
    });
    parallelFor(cephalopods.size(), 1, [&](size_t begin, size_t end) {
        for (size_t i = begin; i < end; i++)
            updateCephalopodArms(creatures[cephalopods[i]], dt);
    });
    if (biome == 6)
        updateBedDisturbance(dt);
    updateStats();
}
void Simulation::updateCephalopodArms(Creature &c, float dt, bool initialize) {
    const bool isSquid = c.species == Species::Squid;
    const int count = 8;
    const float scale = creatureScale(c);
    if (int(c.arms.size()) != count)
        initialize = true;
    SurfaceHit surf = isSquid ? SurfaceHit{} : nearestSurface(c.p, c.depth);
    float overhangArmBlend = 0.f;
    if (!isSquid && surf.normal.y > .15f && surf.dist < bodyRadius(c) + 58.f &&
        c.cephMode != CephMode::JetSwim && c.cephMode != CephMode::InkEscape &&
        c.cephMode != CephMode::ParachuteDrift) {
        overhangArmBlend = smooth((surf.normal.y - .15f) / .55f);
    }
    const float zFace = (!isSquid && biome == 3) ? clamp(c.zFacing, -1.f, 1.f) : 0.f;
    const float zTurn = std::abs(zFace);
    // Retain a trailing silhouette on an oblique approach. Only the
    // foreshortened fraction of the arm fan opens toward the viewer.
    const float zBlend = 1.f - std::sqrt(1.f - zFace * zFace);
    const float squidPoseY =
        (isSquid && biome == 6) ? clamp(-(c.squidBackward ? -1.f : 1.f) * c.zFacing, -.56f, .56f) : 0.f;
    const float squidPoseX = std::sqrt(std::max(0.f, 1.f - squidPoseY * squidPoseY));
    auto armRoot = [&](int idx) -> V2 {
        float u = count > 1 ? (idx / float(count - 1) - .5f) * 2.f : 0.f;
        if (isSquid) {
            // 3D circular 8-arm buccal crown projected through squidRoll and Whale Fall Z-turn
            // so arms stay locked to the head while turning away or emerging from the dark.
            static constexpr float armLat[8] = {-2.2f, -5.0f, -5.0f, -2.2f, 2.2f, 5.0f, 5.0f, 2.2f};
            static constexpr float armDV[8] = {4.4f, 1.6f, -1.6f, -4.4f, -4.4f, -1.6f, 1.6f, 4.4f};
            float sr = std::sin(c.squidRoll), cr = std::cos(c.squidRoll);
            float lat = armLat[idx], dv = armDV[idx];
            float ly = lat * sr - dv * cr;
            float cz = lat * cr + dv * sr;
            float lx = 13.5f * squidPoseX + cz * squidPoseY;
            return c.p + rotate({lx * scale, ly * scale}, c.angle);
        }
        float crownCenter = c.angle + pi;
        if (overhangArmBlend > .01f) {
            float rockAng = std::atan2(-surf.normal.y, -surf.normal.x);
            crownCenter += std::remainder(rockAng - crownCenter, 2 * pi) * (overhangArmBlend * .65f);
        }
        float baseAng = crownCenter + u * 1.18f;
        V2 profileRoot = c.p + rotate({9.5f * scale, 0.f}, baseAng);
        if (zBlend <= .01f)
            return profileRoot;
        // 360-degree circular oral crown when turned along the Z axis (diving away or emerging toward)!
        float phi = (float(idx) / float(count)) * 2.f * pi + .39f;
        V2 zRoot = c.p + V2{std::cos(phi) * 9.5f * scale, std::sin(phi) * 8.5f * scale + (zFace < 0.f ? 2.5f : 4.5f) * scale};
        return mix(profileRoot, zRoot, zBlend);
    };
    if (!initialize && !c.arms.empty() && length(c.arms[0].pos[0] - armRoot(0)) > 160.f * scale)
        initialize = true;

    if (initialize) {
        c.arms.resize(size_t(count));
        for (int j = 0; j < count; j++) {
            auto &arm = c.arms[size_t(j)];
            arm = {};
            arm.isTentacle = false;
            float u = count > 1 ? (j / float(count - 1) - .5f) * 2.f : 0.f;
            arm.length = isSquid
                             ? (42.f + 14.f * (1.f - std::abs(u))) * scale
                             : (82.f + 20.f * random01(c.id * 41u + uint32_t(j))) * scale;
            arm.curlBias = (j % 2 == 0 ? 1.f : -1.f) * (.65f + .35f * random01(c.id * 83u + uint32_t(j)));
            arm.stepPhase = float(j % 4) * .25f;
            V2 root = armRoot(j);
            V2 dir = isSquid ? rotate({1.f, u * .22f}, c.angle) : rotate({1.f, 0.f}, c.angle + pi + u * 1.1f);
            dir = norm(dir);
            for (int k = 0; k < ArmChain::nodes; k++) {
                float f = k / float(ArmChain::nodes - 1);
                V2 pt = root + dir * (arm.length * f);
                if (!isSquid) {
                    pt.x = clamp(pt.x, 12.f, width - 12.f);
                    float maxY = biome == 0 ? (surfaceFloor(pt.x, c.depth) - 3.f) : (worldH - 6.f);
                    if (pt.y > maxY)
                        pt.y = maxY;
                    if (biome == 1)
                        pt.y = std::max(pt.y, vaultCeiling(pt.x, c.depth) + 4.f);
                    else if (biome == 2)
                        pt.y = std::min(pt.y, massifSurface(pt.x) - 3.f);
                    else if (biome == 3) {
                        float gd = grottoSDF(pt);
                        if (gd < 3.f)
                            pt += grottoNormal(pt) * (3.f - gd);
                    }
                }
                arm.pos[size_t(k)] = pt;
                arm.prev[size_t(k)] = pt;
            }
        }
        return;
    }

    V2 surfTang{-surf.normal.y, surf.normal.x};
    if (!isSquid && surf.kind != SurfaceKind::LeftGlass && surf.kind != SurfaceKind::RightGlass) {
        if (biome == 3 && c.wallClimbDir != 0 && surf.kind != SurfaceKind::CaveCeiling)
            surfTang *= float(c.wallClimbDir);
        else if ((c.facingLeft && surfTang.x > 0.f) || (!c.facingLeft && surfTang.x < 0.f))
            surfTang *= -1.f;
    } else if (!isSquid && (surf.kind == SurfaceKind::LeftGlass || surf.kind == SurfaceKind::RightGlass)) {
        surfTang = {0.f, float(c.wallClimbDir)};
    }

    bool jetSwim = !isSquid && biome == 3 && c.cephMode == CephMode::JetSwim;
    float landingSpread = 0.f;
    if (jetSwim && !c.depthStage && c.depth >= .46f) {
        float gap = surf.dist - bodyRadius(c);
        landingSpread = smooth(1.f - length(c.destination - c.p) / 155.f) *
                        smooth(1.f - gap / std::max(1.f, 110.f * scale));
    }
    int activeSteppers = 0;
    if (!isSquid)
        for (const auto &a : c.arms)
            if (a.role == ArmRole::AnchorStep && !a.anchored && a.stepPhase < 1.f)
                activeSteppers++;

    for (int j = 0; j < count; j++) {
        auto &arm = c.arms[size_t(j)];
        bool wasStepping = arm.role == ArmRole::AnchorStep;
        if (!isSquid) {
            // Foreshorten Verlet arm length in 3D when turned toward/away along Z so arms never stick out side-on!
            float zArmScale = mix(1.f, .44f, zTurn * zTurn);
            float targetLen = (82.f + 20.f * random01(c.id * 41u + uint32_t(j))) * scale * zArmScale;
            arm.length = mix(arm.length, targetLen, 1.f - std::exp(-dt * 12.f));
        } else if (biome == 6) {
            float uArm = count > 1 ? (j / float(count - 1) - .5f) * 2.f : 0.f;
            float zArmScale = mix(1.f, .52f, squidPoseY * squidPoseY);
            float targetLen = (42.f + 14.f * (1.f - std::abs(uArm))) * scale * zArmScale;
            arm.length = mix(arm.length, targetLen, 1.f - std::exp(-dt * 12.f));
        }
        V2 root = armRoot(j);
        float segLen = arm.length / float(ArmChain::nodes - 1);
        float u = count > 1 ? (j / float(count - 1) - .5f) * 2.f : 0.f;

        if (isSquid) {
            bool streamlined = c.cephMode == CephMode::MantleJet || c.cephMode == CephMode::InkDart ||
                               c.cephMode == CephMode::BiDirCruise;
            arm.role = streamlined ? ArmRole::Streamline : ArmRole::CurledProbe;
            arm.anchored = false;
        } else {
            if (c.cephMode == CephMode::JetSwim || c.cephMode == CephMode::InkEscape) {
                arm.role = ArmRole::Streamline;
                arm.anchored = false;
            } else if (c.cephMode == CephMode::ParachuteDrift) {
                arm.role = ArmRole::Streamline;
                arm.anchored = false;
            } else if (c.cephMode == CephMode::PerchCamouflage) {
                arm.role = ArmRole::TuckCamo;
                arm.anchored = false;
            } else if (c.cephMode == CephMode::CuriosityProbe) {
                arm.role = (j == 0 || j == 7) ? ArmRole::CurledProbe
                                              : (surf.dist < bodyRadius(c) + 75.f ? ArmRole::AnchorStep
                                                                                  : ArmRole::Streamline);
                if (arm.role != ArmRole::AnchorStep)
                    arm.anchored = false;
            } else if (c.cephMode == CephMode::GlassClimb) {
                arm.role = (j >= 2 && j <= 5) ? ArmRole::AnchorStep : ArmRole::CurledProbe;
                if (arm.role != ArmRole::AnchorStep)
                    arm.anchored = false;
            } else if (c.cephMode == CephMode::RockClimb) {
                arm.role = (j >= 1 && j <= 6) ? ArmRole::AnchorStep : ArmRole::CurledProbe;
                if (arm.role != ArmRole::AnchorStep)
                    arm.anchored = false;
            } else {
                arm.role = (j >= 1 && j <= 5) ? ArmRole::AnchorStep : ArmRole::CurledProbe;
                if (arm.role != ArmRole::AnchorStep)
                    arm.anchored = false;
            }
        }

        constexpr int contactNode = ArmChain::nodes - 5;
        bool supporting = biome == 3 && arm.role == ArmRole::AnchorStep;
        if (!isSquid && arm.role == ArmRole::AnchorStep) {
            float reach = arm.length * .84f;
            // An arm released for swimming, resting or probing can still
            // remember a foothold on the opposite side of the cavern.
            bool uninitializedTarget = length(arm.stepTarget) < 1.f ||
                                       (biome == 3 && (!wasStepping || length(arm.stepTarget - root) > arm.length));
            float curDist = arm.anchored ? length(arm.anchorPos - root) : length(arm.stepTarget - root);
            bool needStep = uninitializedTarget || (arm.anchored && (curDist > reach * .92f || curDist < 18.f * scale));
            if ((uninitializedTarget || (arm.anchored && activeSteppers < 2)) && needStep) {
                arm.anchored = false;
                arm.stepPhase = uninitializedTarget ? .55f : 0.f;
                arm.stepStart = arm.pos[supporting ? contactNode : ArmChain::nodes - 4];
                if (!uninitializedTarget)
                    activeSteppers++;
                // A turn reverses the stride, not the side of the crown
                // that each arm supports. Keep a foothold on either flank.
                float stride = (.22f + .34f * u + .22f * float(j % 2)) * arm.length;
                V2 offset = surfTang * stride;
                if (biome == 3) {
                    V2 outward = V2{-surf.normal.y, surf.normal.x} * (u < 0.f ? 1.f : -1.f);
                    float lead = c.cephMode == CephMode::CuriosityProbe ? 0.f : .10f;
                    offset = (outward * (.22f + .41f * std::abs(u)) + surfTang * lead) * arm.length;
                }
                V2 probe = surf.point + offset;
                probe.x = clamp(probe.x, 22.f, width - 22.f);
                probe.y = clamp(probe.y, 30.f, worldH - 4.f);
                SurfaceHit nextHit = nearestSurface(probe, c.depth);
                if (length(nextHit.point - root) > arm.length * .86f) {
                    V2 nearProbe = surf.point + offset * .32f;
                    nearProbe.x = clamp(nearProbe.x, 22.f, width - 22.f);
                    nearProbe.y = clamp(nearProbe.y, 30.f, worldH - 4.f);
                    nextHit = nearestSurface(nearProbe, c.depth);
                }
                arm.stepTarget = nextHit.point + nextHit.normal * 2.f;
                arm.anchorNormal = nextHit.normal;
                if (uninitializedTarget)
                    arm.anchorPos = arm.stepTarget;
            }
            if (!arm.anchored) {
                arm.stepPhase = std::min(1.f, arm.stepPhase + dt * 2.4f);
                if (arm.stepPhase >= 1.f) {
                    arm.anchorPos = arm.stepTarget;
                    arm.anchored = true;
                }
            }
        }

        // Precompute smooth organic arch control point for anchored Octopus walking/climbing arms.
        V2 archMid{}, archFoot{};
        if (!isSquid && arm.role == ArmRole::AnchorStep) {
            if (arm.anchored) {
                archFoot = arm.anchorPos;
                float chord = length(archFoot - root);
                float arcLen = arm.length * .68f;
                float slack = std::sqrt(std::max(0.f, arcLen * arcLen - chord * chord));
                archMid = (root + archFoot) * .5f +
                          arm.anchorNormal * std::min(30.f * scale, 7.f * scale + slack * .44f);
            } else {
                float s = smooth(arm.stepPhase);
                float lift = std::sin(arm.stepPhase * pi) * (biome == 3 ? 12.f : 22.f) * scale;
                archFoot = mix(arm.stepStart, arm.stepTarget, s) + surf.normal * lift;
                archMid = (root + archFoot) * .5f + surf.normal * (11.f * scale + lift * .35f);
            }
        }

        // A free arm near a ledge can shorten in projection as it curls
        // around the rock. Forcing full length here folds it behind the head.
        bool ledgeProbe = biome == 3 && !isSquid && arm.role == ArmRole::CurledProbe &&
                          surf.dist < bodyRadius(c) + 65.f;
        float hold = 0.f;
        std::array<V2, ArmChain::nodes> octoCurve{};
        if (!isSquid) {
            octoCurve[0] = root;
            if (arm.role == ArmRole::WebSpread) {
                // Asymmetric staggered billowing parachute curve: natural, organic, never mirror-twin!
                float jitter = (random01(c.id * 67u + uint32_t(j)) - .5f) * .38f;
                float biasYaw = c.bodyYaw * .22f;
                float startAng = c.angle + pi + u * 1.18f + jitter * .45f - biasYaw;
                float sideSign = (u + jitter * .25f) >= 0.f ? 1.f : -1.f;
                float ang = startAng;
                float curlMod = .65f + .65f * random01(c.id * 97u + uint32_t(j));
                for (int k = 1; k < ArmChain::nodes; k++) {
                    float f = k / float(ArmChain::nodes - 1);
                    float curlRate = sideSign * (.025f + .15f * f) * (.3f + .7f * std::abs(u)) * curlMod;
                    float sWave = std::sin(time * (1.7f + .25f * (j % 3)) - f * 4.4f + j * 1.35f) * .11f * f;
                    ang += curlRate + sWave;
                    octoCurve[size_t(k)] = octoCurve[size_t(k - 1)] + rotate({segLen, 0.f}, ang);
                }
            } else if (arm.role == ArmRole::CurledProbe && !ledgeProbe) {
                // Graceful outward sweeping probe arm with a gentle snail-curl at the outer tip.
                // Always emerges cleanly from the oral side (never crossing back over the mantle!).
                float sideSign = u >= 0.f ? 1.f : -1.f;
                float crownAng = c.angle + pi + u * 1.15f;
                float startAng = crownAng;
                if (c.cephMode == CephMode::GlassClimb) {
                    V2 surfSide{-surf.normal.y, surf.normal.x};
                    V2 aim = norm(surf.normal * 1.1f + surfSide * (u * .65f));
                    startAng = std::atan2(aim.y, aim.x);
                } else if (length(c.gazeTarget - c.p) > 20.f) {
                    float gazeAng = std::atan2(c.gazeTarget.y - c.p.y, c.gazeTarget.x - c.p.x);
                    float dAng = std::atan2(std::sin(gazeAng - crownAng), std::cos(gazeAng - crownAng));
                    startAng = crownAng + clamp(dAng, -.45f, .45f);
                }
                float ang = startAng;
                for (int k = 1; k < ArmChain::nodes; k++) {
                    float f = k / float(ArmChain::nodes - 1);
                    // First half reaches gently outward; outer half coils into a relaxed spiral curl.
                    float sway = std::sin(time * 1.85f - f * 3.8f + j * 1.3f) * .11f * f;
                    float tipCoil = -sideSign * (.05f + .28f * f * f);
                    ang += tipCoil + sway;
                    octoCurve[size_t(k)] = octoCurve[size_t(k - 1)] + rotate({segLen, 0.f}, ang);
                }
            } else if (arm.role == ArmRole::TuckCamo || ledgeProbe) {
                // Follow the ledge one link at a time. Independent projection
                // from a straight line could send a tip behind a whole rock.
                V2 normal = surf.normal, onRock = surf.point + normal * 1.5f;
                V2 sideTang{-normal.y, normal.x};
                // Keep each arm on its own side as the head turns.
                float side = (biome == 3 ? -u : dot(root - c.p, sideTang)) > 0.f ? 1.f : -1.f;
                float step = (.30f + .52f * std::abs(u)) * segLen;
                // Fold one arm up beneath the resting mantle. Its opposite
                // reaches a little further over the lip, leaving the inner
                // arms in contact with the rock.
                float cradle = 0.f;
                if (c.perchLean != 0.f && (j == 1 || j == 6)) {
                    float tilt = std::remainder(c.mantleAngle - c.angle, 2 * pi);
                    float weight = c.restPigment * clamp(std::abs(tilt) / 1.45f);
                    if (side * c.perchLean > 0.f) {
                        cradle = weight;
                        step *= 1.f - .26f * weight;
                    } else
                        step *= 1.f + .22f * weight;
                }
                float feel = 0.f;
                if (ledgeProbe) {
                    float cycle = .5f + .5f * std::sin(time * (.86f + .04f * j) + c.id + j * 2.3f);
                    feel = cycle * (c.cephMode == CephMode::CuriosityProbe ? 1.f : .65f);
                    step *= .84f + .20f * feel;
                }
                // While hanging, let a pair of arms trail into the current
                // at different times. The other six keep their purchase.
                float hang = biome == 3 && (j == 1 || j == 6)
                                 ? smooth((390.f - c.p.y) / 80.f) * overhangArmBlend * (ledgeProbe ? 1.f : c.restPigment)
                                 : 0.f;
                // Settle onto any rock face as the crown comes within reach.
                // Leave arms that cradle the mantle or trail in the current free.
                if (biome == 3 && !ledgeProbe && surf.kind != SurfaceKind::LeftGlass &&
                    surf.kind != SurfaceKind::RightGlass)
                    hold = smooth((bodyRadius(c) + 24.f - surf.dist) / 16.f) * (1.f - smooth(cradle + hang));
                float lift = 5.f + 2.5f * std::sin(time * .74f + j * 2.7f);
                // Keep the outer fingertips from lining up in a single point.
                if (biome == 3 && (j == 0 || j == 7))
                    lift += c.restPigment * (5.f + 3.f * std::sin(time * .48f + c.id + j * 1.3f));
                lift *= 1.f - .60f * hold;
                for (int k = 1; k < ArmChain::nodes; k++) {
                    float f = k / float(ArmChain::nodes - 1);
                    onRock += sideTang * (side * step);
                    if (biome == 3) {
                        V2 next = grottoNormal(onRock);
                        normal = norm(mix(normal, next, .65f));
                        sideTang = {-normal.y, normal.x};
                        onRock = onRock - normal * clamp(grottoSDF(onRock) - 1.5f, -step * .6f, step * .6f);
                    }
                    // Delicate tucked curl only at the very outer tip (f > 0.72), keeping body flush on rock.
                    float curl = smooth((f - .68f) / .32f);
                    float tipLift = (curl * lift + std::sin(pi * f) * (2.f + 4.f * std::abs(u))) * scale;
                    if (hold > 0.f)
                        tipLift *= 1.f - hold * smooth(f / .4f) * (1.f - curl);
                    tipLift += cradle * scale * (15.f * std::sin(pi * f) + 6.f * curl);
                    if (ledgeProbe)
                        tipLift += (4.f + 20.f * feel) * scale * smooth(f) * (1.f - .46f * curl);
                    V2 goal = onRock + normal * tipLift - sideTang * (side * curl * curl * lift * scale);
                    if (hang > .001f) {
                        float wave = std::sin(time * (.51f + j * .026f) + j + c.id - f * 1.8f);
                        V2 along{-surf.normal.y, surf.normal.x};
                        V2 droop = root + (surf.normal * (.76f + .10f * wave - .17f * curl) +
                                           along * (side * (.42f - .36f * curl) + .16f * wave)) * (arm.length * f);
                        goal = mix(goal, droop, hang * (.84f + .15f * wave));
                    }
                    octoCurve[size_t(k)] = goal;
                }
            } else if (arm.role == ArmRole::Streamline) {
                V2 trailDir = length(c.v) > 8.f ? norm(c.v) * -1.f : rotate({-1.f, 0.f}, c.angle);
                V2 perp{-trailDir.y, trailDir.x};
                float phi = (float(j) / float(count)) * 2.f * pi + .39f;
                V2 radDir{std::cos(phi), std::sin(phi) * .88f};
                V2 radPerp{-radDir.y, radDir.x};
                // Radial cone flares slightly on intake and tightens into a sleek bouquet on jet thrust!
                float coneSpread = zFace < 0.f ? (.82f + .38f * c.mantleInflation) : (.62f + .28f * c.mantleInflation);
                V2 path = root;
                float open = smooth(1.f - length(c.v) / (110.f * scale));
                float fan = u * (.08f + .23f * open + .20f * c.mantleInflation);
                for (int k = 1; k < ArmChain::nodes; k++) {
                    float f = k / float(ArmChain::nodes - 1);
                    if (jetSwim) {
                        // Build a curve from successive tangents. The base turns
                        // with the crown, the tips sweep through the old wake.
                        float sweep = c.angularVelocity * .69f * f * f;
                        float curl = arm.curlBias * (.38f + open) * smooth((f - .57f) / .43f);
                        float ripple = std::sin(time * 3.7f - f * 5.6f + j * .85f) * (.12f + .26f * f);
                        path += rotate({-segLen, 0.f}, c.angle + fan + ripple + curl - sweep);
                    } else {
                        float wave = std::sin(time * 5.2f - f * 6.5f + j * .85f) * (4.f + 10.f * f) * scale;
                        path = root + trailDir * (arm.length * f) + perp * (u * 8.f * (1.f - .55f * f) * scale + wave);
                    }
                    V2 sidePt = path;
                    if (landingSpread > 0.f) {
                        // Unfurl either side of the crown before touching down.
                        V2 tangent{-surf.normal.y, surf.normal.x};
                        V2 reach = tangent * (-u * .78f) + surf.normal * (.16f * std::sin(f * pi) - .11f);
                        sidePt = mix(sidePt, root + reach * (arm.length * f), landingSpread);
                    }
                    if (zBlend <= .01f) {
                        octoCurve[size_t(k)] = sidePt;
                    } else {
                        // 3D foreshortened radial trailing bouquet along the Z axis!
                        float rWave = std::sin(time * 4.4f - f * 5.4f + j * 1.15f) * (3.2f + 7.5f * f) * scale;
                        V2 zPt = root + radDir * (arm.length * f * coneSpread) + radPerp * rWave;
                        octoCurve[size_t(k)] = mix(sidePt, zPt, zBlend);
                    }
                }
            } else {
                V2 gripTang{-arm.anchorNormal.y, arm.anchorNormal.x};
                // A planted tip must not pivot through the whole arm
                // when the octopus reverses its walking direction.
                if (biome == 3 ? u > 0.f : dot(gripTang, surfTang) < 0.f)
                    gripTang *= -1.f;
                // Flatten the last part of the arch into the rock. A high
                // arch with just one point pinned looks like a hinged leg.
                float span = std::max(0.f, dot(archFoot - root, gripTang));
                V2 approach = archFoot - gripTang * (span * .32f);
                if (supporting)
                    archMid = mix(root, archMid, .55f);
                for (int k = 1; k < ArmChain::nodes; k++) {
                    float f = k / float(ArmChain::nodes - 1);
                    if (supporting && k <= contactNode) {
                        float t = k / float(contactNode), omt = 1.f - t;
                        octoCurve[k] = root * (omt * omt * omt) + archMid * (3.f * omt * omt * t) +
                                       approach * (3.f * omt * t * t) + archFoot * (t * t * t);
                    } else if (supporting) {
                        float tip = (k - contactNode) / float(ArmChain::nodes - 1 - contactNode);
                        octoCurve[k] = archFoot + gripTang * (tip * arm.length * .28f) +
                                       arm.anchorNormal * (tip * tip * 5.f * scale);
                    } else if (f <= .68f) {
                        float t = f / .68f;
                        float omt = 1.f - t;
                        octoCurve[size_t(k)] =
                            root * (omt * omt) + archMid * (2.f * omt * t) + archFoot * (t * t);
                    } else {
                        float tailF = (f - .68f) / .32f;
                        octoCurve[size_t(k)] = archFoot + gripTang * (tailF * arm.length * .30f) +
                                               arm.anchorNormal * (2.5f + tailF * tailF * 7.f * scale);
                    }
                }
            }
        }

        bool tucked = biome == 3 && (arm.role == ArmRole::TuckCamo || ledgeProbe);
        float damping = std::exp(-dt * (tucked ? 10.f : supporting ? 6.f : 3.4f));
        for (int k = 1; k < ArmChain::nodes; k++) {
            float f = k / float(ArmChain::nodes - 1);
            V2 pos = arm.pos[size_t(k)];
            V2 vel = (pos - arm.prev[size_t(k)]) / dt;
            V2 fl = current(pos);
            V2 accel = (fl - vel) * 2.8f;

            if (isSquid) {
                bool escaping = c.cephMode == CephMode::InkDart;
                bool inMantleJet = c.cephMode == CephMode::MantleJet;
                bool hovering = c.cephMode == CephMode::FinHover;
                bool armsFirstGlide = c.cephMode == CephMode::BiDirCruise && !c.squidBackward;
                // Pointed lance focus during mantle jets AND streamlined forward cone during arms-first glides!
                float lanceFocus = escaping ? 1.f
                                   : inMantleJet
                                       ? smooth(clamp(1.f - std::abs(c.jetPhase - .31f) / .18f))
                                       : (armsFirstGlide ? .56f : .40f);
                float relaxAmt = 1.f - lanceFocus;
                float turnMag = std::abs(c.bodyYaw);
                float baseSplay = (hovering        ? (.20f + .10f * c.flashEnergy)
                                   : armsFirstGlide ? .08f
                                                    : mix(.11f, .022f, lanceFocus)) +
                                  turnMag * .18f;
                float tipConverge = mix(1.f - .38f * f, 1.f - .92f * f, lanceFocus);
                float oarSweep = -c.bodyYaw * (.46f * f + .40f * std::sin(f * pi));
                float upSign = c.facingLeft ? 1.f : -1.f;
                float moodSign = std::sin(time * .24f + c.id * 1.9f) >= -.35f ? 1.f : -.72f;
                float jCurlStrength = hovering        ? .38f
                                      : armsFirstGlide ? .10f
                                                       : (.20f * relaxAmt * relaxAmt);
                float jBend = upSign * moodSign * jCurlStrength * (f * f);
                float waveRate = mix(2.4f, 6.0f, lanceFocus);
                float waveAmp = mix(hovering ? 5.8f : 4.8f, 2.0f, lanceFocus);
                float wave = std::sin(time * waveRate - f * 5.2f + j * .85f) * waveAmp * f * scale;
                static constexpr float armLat[8] = {-2.2f, -5.0f, -5.0f, -2.2f, 2.2f, 5.0f, 5.0f, 2.2f};
                static constexpr float armDV[8] = {4.4f, 1.6f, -1.6f, -4.4f, -4.4f, -1.6f, 1.6f, 4.4f};
                float crownU = clamp((armLat[j] * std::sin(c.squidRoll) - armDV[j] * std::cos(c.squidRoll)) / 5.4f, -1.f, 1.f);
                float fanOff = crownU * baseSplay * tipConverge + oarSweep + jBend;
                V2 targetDir = rotate({1.f, 0.f}, c.angle + fanOff);
                V2 perp{-targetDir.y, targetDir.x};
                V2 axisCenter = c.p + rotate({13.5f * squidPoseX * scale, 0.f}, c.angle);
                V2 lanceRoot = mix(root, axisCenter, lanceFocus * f * .88f);
                V2 goal = lanceRoot + targetDir * (arm.length * f) + perp * wave;
                float stiff = mix(hovering ? 46.f : 62.f, 92.f, lanceFocus);
                accel += (goal - pos) * stiff;
            } else {
                float stiff = arm.role == ArmRole::AnchorStep
                                  ? (arm.anchored && f >= .55f ? 115.f : 78.f)
                              : arm.role == ArmRole::TuckCamo ? 85.f
                                                              : 64.f;
                accel += (octoCurve[size_t(k)] - pos) * stiff;
            }

            // Long trailing arms need to fan out as the mantle brakes. With
            // resting damping alone they could stand upright for two seconds.
            float drive = tucked ? 2150.f : (supporting ? 1200.f : 520.f);
            arm.pos[size_t(k)] += limit(vel, 210.f) * dt * damping + limit(accel, drive) * dt * dt;
            arm.prev[size_t(k)] = pos;
        }

        // Reach with a single free tip. A backward length pass complements
        // the forward projection, which retains the existing rock contacts.
        float grip = 0.f;
        V2 target{};
        if (!isSquid && biome == 3)
            for (const auto &den : dens)
                if (den.owner == c.id && den.phase == LairDen::Phase::Tending && j == den.arm) {
                    grip = smooth((den.timer - .6f) / 1.6f) * smooth((LairDen::finish - den.timer) / 1.4f);
                    target = den.shellPosition(den.shell);
                }
        // The projected length shortens when an arm wraps around the rock.
        // Enforcing full 3D length in profile made tucked arms buckle.
        // Let a jet pull the arms out of their folds on departure. Forcing
        // full extension immediately can kick a trailing arm into a zigzag.
        bool nearRock = biome == 3 && c.depth >= .46f && surf.dist < bodyRadius(c) + arm.length;
        bool draped = !isSquid && (jetSwim || arm.role == ArmRole::TuckCamo || arm.role == ArmRole::AnchorStep ||
                                   ledgeProbe || landingSpread > .1f || nearRock);
        for (int iter = 0; iter < 6; iter++) {
            if (grip > 0.f) {
                auto &points = arm.pos;
                points.back() = mix(points.back(), target, grip);
                for (int k = ArmChain::nodes - 2; k > 0; --k)
                    points[k] = points[k + 1] + limit(points[k] - points[k + 1], segLen);
            }
            arm.pos[0] = root;
            if (supporting && arm.anchored) {
                // Seat the contact section as the rest of the arm bends.
                V2 shift = limit(arm.anchorPos - arm.pos[contactNode], 22.f * dt);
                arm.pos[contactNode - 1] += shift * .65f;
                arm.pos[contactNode] += shift;
                arm.pos[contactNode + 1] += shift * .65f;
            }
            if (!isSquid && iter < 3) {
                for (int k = 1; k + 1 < ArmChain::nodes; ++k) {
                    V2 middle = (arm.pos[k - 1] + arm.pos[k + 1]) * .5f;
                    float relax = draped ? .13f : .045f;
                    if ((tucked || supporting) && grip == 0.f) {
                        // Spread a tight turn across several links if a tip
                        // folds back on itself while finding purchase.
                        V2 a = arm.pos[k] - arm.pos[k - 1], b = arm.pos[k + 1] - arm.pos[k];
                        float bend = -2.f * dot(a, b) / std::max(.01f, dot(a, a) + dot(b, b));
                        relax += .38f * smooth((bend + .25f) * 2.f);
                    }
                    arm.pos[k] = mix(arm.pos[k], middle, relax);
                }
            }
            for (int k = 1; k < ArmChain::nodes; k++) {
                V2 delta = arm.pos[size_t(k)] - arm.pos[size_t(k - 1)];
                float d = length(delta);
                if (d < .0001f || (draped && d < segLen))
                    continue;
                V2 corr = delta * ((d - segLen) / d);
                if (k == 1 || ((tucked || supporting) && grip == 0.f)) {
                    arm.pos[size_t(k)] += corr * -1.f;
                } else {
                    arm.pos[size_t(k)] += corr * -.5f;
                    arm.pos[size_t(k - 1)] += corr * .5f;
                }
            }
            // Keep Octopus arms physically outside tank glass, seabed, ice ceiling, and volcanic massif!
            if (isSquid && biome == 6 && !whaleBones.empty()) {
                float phys = physicalScale(c), zBase = whaleZ(c.depth);
                for (int k = 1; k < ArmChain::nodes; k++) {
                    float f = float(k) / float(ArmChain::nodes - 1);
                    float nodeZ = zBase - (13.5f + f * 52.f) * squidPoseY * phys;
                    float bd = whaleBones.distance(arm.pos[size_t(k)], nodeZ);
                    if (bd < 10.f) {
                        V3 bn = whaleBones.normal(arm.pos[size_t(k)], nodeZ);
                        V2 push{bn.x, bn.y};
                        float len = length(push);
                        arm.pos[size_t(k)] += (len > .1f ? push / len : V2{0.f, -1.f}) * (10.f - bd);
                    }
                }
            }
            if (!isSquid) {
                for (int k = 1; k < ArmChain::nodes; k++) {
                    V2 &pt = arm.pos[size_t(k)];
                    pt.x = clamp(pt.x, 12.f, width - 12.f);
                    float maxY = biome == 0 ? (surfaceFloor(pt.x, c.depth) - 3.f) : (worldH - 6.f);
                    if (pt.y > maxY)
                        pt.y = maxY;
                    if (biome == 1) {
                        float minY = vaultCeiling(pt.x, c.depth) + 4.f;
                        if (pt.y < minY)
                            pt.y = minY;
                    } else if (pt.y < 14.f) {
                        pt.y = 14.f;
                    }
                    if (biome == 2) {
                        float mTop = massifSurface(pt.x);
                        if (pt.y > mTop - 3.f)
                            pt.y = mTop - 3.f;
                    } else if (biome == 3 && c.depth >= .46f) {
                        float gd = grottoSDF(pt);
                        // A resting sucker can touch the contour. Keep the
                        // normal swimming clearance elsewhere along the arm.
                        float gripWeight = k >= 5 && k <= contactNode ? hold * (1.f - grip) : 0.f;
                        float gap = mix(1.5f, .1f, gripWeight);
                        if (gd < gap || (gripWeight > 0.f && gd < 8.f)) {
                            pt += grottoNormal(pt) * std::max(gap - gd, -12.f * dt * gripWeight);
                            gd = grottoSDF(pt);
                            if (gd < gap)
                                pt += grottoNormal(pt) * (gap - gd);
                        }
                    }
                }
            }
        }
        arm.pos[0] = root;
        arm.prev[0] = root;
    }
}
void Simulation::updateFilaments(Creature &c, float dt, bool initialize) {
    constexpr int count = 11;
    constexpr int oralCount = 4;
    float s = creatureScale(c);
    // Project the relaxed length as well as the moving roots. Stronger
    // inclinations shorten the visible veil, with the tips free to lag.
    float veilScale = s * std::sqrt(1.f - .92f * c.veilPitch * c.veilPitch);
    bool initFilaments = initialize || c.filaments.size() != count ||
                         length(c.filaments.front().position[0] - medusaRimPoint(c, 0)) > 130 * s;
    if (initFilaments)
        c.filaments.resize(count);
    if (initFilaments || biome == 0 || biome == 1)
        for (int j = 0; j < count; j++)
            c.filaments[j].length = (55 + 85 * random01(c.id * 31 + j)) * veilScale;
    if (initFilaments) {
        for (int j = 0; j < count; j++) {
            auto &arm = c.filaments[j];
            V2 root = medusaRimPoint(c, j / float(count - 1));
            for (size_t k = 0; k < arm.position.size(); k++) {
                float f = k / float(arm.position.size() - 1);
                arm.position[k] = root + V2{std::sin(f * 4 + j) * f * 4 * s, f * arm.length};
                arm.previous[k] = arm.position[k];
            }
        }
    } else {
        for (int j = 0; j < count; j++) {
            auto &arm = c.filaments[j];
            V2 root = medusaRimPoint(c, j / float(count - 1));
            float restLength = arm.length / (arm.position.size() - 1);
            for (size_t k = 1; k < arm.position.size(); k++) {
                V2 position = arm.position[k], velocity = (position - arm.previous[k]) / dt;
                float f = k / float(arm.position.size() - 1);
                V2 fluid = currentAtDepth(position, c.depth) +
                           V2{std::sin(time * 1.25f - j * .8f - f * 10) * (18 + 8 * random01(c.id * 137 + j)),
                              std::cos(time * .7f + j - f * 3) * 2};
                V2 jetWash = rotate({0, c.activity * 42 * (1 - f)}, c.angle);
                V2 acceleration = (fluid - velocity) * 1.2f + jetWash + V2{0, 75};
                arm.position[k] +=
                    limit(velocity, 190) * dt * std::exp(-dt * .35f) + limit(acceleration, 340) * dt * dt;
                arm.previous[k] = position;
            }
            for (int iteration = 0; iteration < 8; iteration++) {
                arm.position[0] = root;
                for (size_t k = 1; k < arm.position.size(); k++) {
                    V2 delta = arm.position[k] - arm.position[k - 1];
                    float d = length(delta);
                    if (d < .0001f)
                        continue;
                    V2 correction = delta * ((d - restLength) / d);
                    if (k == 1)
                        arm.position[k] += correction * -1.f;
                    else {
                        arm.position[k] += correction * -.5f;
                        arm.position[k - 1] += correction * .5f;
                    }
                }
                // Soft marginal attachment: the first joints leave the underside
                // of the bell, while the long free ends remain fluid-driven.
                for (size_t k = 1; k < 4; k++) {
                    V2 hanging = root + rotate({0, restLength * k}, c.angle * .35f);
                    arm.position[k] += (hanging - arm.position[k]) * (.1f * (1 - k / 5.f));
                }
            }
            arm.position[0] = root;
            arm.previous[0] = root;
        }
    }

    bool initOral = initialize || c.oralArms.size() != oralCount ||
                    length(c.oralArms.front().position[0] - medusaOralRoot(c, 0)) > 130 * s;
    if (initOral)
        c.oralArms.resize(oralCount);
    if (initOral || biome == 0 || biome == 1) {
        float maxOuter = 115.f * veilScale;
        for (const auto &fArm : c.filaments)
            maxOuter = std::max(maxOuter, fArm.length);
        for (int j = 0; j < oralCount; j++)
            c.oralArms[j].length = maxOuter * (1.12f + .24f * random01(c.id * 43 + j));
    }
    if (initOral) {
        for (int j = 0; j < oralCount; j++) {
            auto &arm = c.oralArms[j];
            float theta = medusaOralAngle(c, j);
            V2 root = medusaOralRoot(c, j);
            for (size_t k = 0; k < arm.position.size(); k++) {
                float f = k / float(arm.position.size() - 1);
                float spreadX = std::cos(theta) * (7.5f * f * (1.f - .35f * f)) * s;
                float waveX = std::sin(f * 5.2f + j * 1.7f) * (6.5f * f) * s;
                arm.position[k] = root + V2{spreadX + waveX, f * arm.length};
                arm.previous[k] = arm.position[k];
            }
        }
        return;
    }
    for (int j = 0; j < oralCount; j++) {
        auto &arm = c.oralArms[j];
        float theta = medusaOralAngle(c, j);
        V2 root = medusaOralRoot(c, j);
        float restLength = arm.length / (arm.position.size() - 1);
        for (size_t k = 1; k < arm.position.size(); k++) {
            V2 position = arm.position[k], velocity = (position - arm.previous[k]) / dt;
            float f = k / float(arm.position.size() - 1);
            float swayPhase = time * (.84f + .16f * random01(c.id * 197 + j)) - j * 1.68f - f * 6.8f;
            float swayAmp = (14.f + 12.f * random01(c.id * 211 + j)) * (.45f + .95f * f);
            V2 spread = rotate({std::cos(theta) * 20.f * (1.f - .65f * f) * (1.f - .65f * f), 0.f}, c.angle);
            V2 fluid =
                currentAtDepth(position, c.depth) + spread +
                V2{std::sin(swayPhase) * swayAmp + std::cos(swayPhase * .52f + j * 1.2f) * swayAmp * .4f,
                   std::cos(time * .58f + j * 1.4f - f * 3.4f) * 4.f};
            V2 jetWash = rotate({0, c.activity * 54.f * (1.f - .65f * f)}, c.angle);
            V2 acceleration = (fluid - velocity) * 1.45f + jetWash + V2{0, 62.f};
            arm.position[k] +=
                limit(velocity, 175.f) * dt * std::exp(-dt * .46f) + limit(acceleration, 310.f) * dt * dt;
            arm.previous[k] = position;
        }
        for (int iteration = 0; iteration < 8; iteration++) {
            arm.position[0] = root;
            for (size_t k = 1; k < arm.position.size(); k++) {
                V2 delta = arm.position[k] - arm.position[k - 1];
                float d = length(delta);
                if (d < .0001f)
                    continue;
                V2 correction = delta * ((d - restLength) / d);
                if (k == 1)
                    arm.position[k] += correction * -1.f;
                else {
                    arm.position[k] += correction * -.5f;
                    arm.position[k - 1] += correction * .5f;
                }
            }
            for (size_t k = 1; k < 4; k++) {
                V2 hanging = root + rotate({std::cos(theta) * restLength * .18f * k, restLength * k}, c.angle * .42f);
                arm.position[k] += (hanging - arm.position[k]) * (.14f * (1.f - k / 5.f));
            }
        }
        arm.position[0] = root;
        arm.previous[0] = root;
    }
}
void Simulation::updateStats() {
    stats.counts.fill(0);
    stats.counts[int(Species::Sardine)] = int(sardines.size());
    stats.food = 0;
    stats.meanEnergy = 0;
    int n = 0;
    for (auto &c : creatures)
        if (c.cooldown <= 0) {
            stats.counts[int(c.species)]++;
            stats.meanEnergy += c.energy;
            n++;
        }
    stats.schoolRush = {};
    for (const auto &fish : sardines) {
        stats.meanEnergy += fish.energy;
        float nearEye = clamp((fish.p.z + 50.f) / 750.f);
        float pan = clamp(.5f + fish.p.x / 1300.f);
        float rush = nearEye * nearEye * clamp(length(fish.v) / 280.f);
        stats.schoolRush += V2{1 - pan, pan} * rush;
    }
    // Normalise to the school size so adding fish doesn't turn up the sound.
    if (!sardines.empty())
        stats.schoolRush *= 7.f / sardines.size();
    n += int(sardines.size());
    if (n)
        stats.meanEnergy /= n;
    for (auto &c : field)
        stats.food += c.food;
    stats.food /= field.size();
}
} // namespace tank
