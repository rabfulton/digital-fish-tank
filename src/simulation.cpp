#include "simulation.hpp"
#include "palette.hpp"
#include "parallel.hpp"
#include <stdexcept>
namespace tank {
static float smooth(float u) {
    u = clamp(u);
    return u * u * (3 - 2 * u);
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
float creatureScale(const Creature &c) {
    return c.size * mix(.55f, 1.f, smooth(c.age / 60));
}
float bodyRadius(const Creature &c) {
    constexpr std::array<float, 5> radii = {8, 36, 18, 6, 15};
    return radii[int(c.species)] * creatureScale(c);
}
float bodyMass(const Creature &c) {
    constexpr std::array<float, 5> density = {1, 2.8f, 1.15f, .8f, 1.2f};
    float radius = bodyRadius(c);
    return std::max(1.f, radius * radius * density[int(c.species)]);
}
void resolveBodyContact(Creature &a, Creature &b) {
    V2 delta = bodyCentre(a) - bodyCentre(b);
    float d = length(delta), minimum = bodyRadius(a) + bodyRadius(b);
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
    float scale = creatureScale(c);
    // The lower bell margin narrows and curls inward during contraction.
    float w = 34 * (1 - .38f * c.stroke) * (1 - .14f * c.stroke);
    float theta = medusaRimAngle(c, u);
    float cs = std::cos(theta), sn = std::sin(theta);
    float x = cs * w * .86f;
    float y = sn * (3.6f * (1 - .3f * c.stroke)) + c.stroke * 6.5f * (cs * cs);
    return c.p + rotate({x * scale, y * scale}, c.angle);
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
float Simulation::floor(float x) const {
    x *= worldW / width;
    if (biome == 1 || biome == 2)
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
    if (biome == 1 || biome == 2)
        return worldH - 4.f;
    // A softer, higher distant ridge gives the background planting row its own
    // deeper seabed shelf behind the main rocky foreground floor.
    float regional = 42 * terrainNoise(x / 540 + 6.1f, seed ^ 0x517cc1b7u);
    float shelves = 22 * terrainNoise(x / 195 + 1.9f, seed ^ 0x2545f491u);
    float broken = 9 * terrainNoise(x / 85 + 3.4f, seed ^ 0x94d049bbu);
    return std::min(1060.f, 998 + regional + shelves + broken);
}
float Simulation::iceCeiling(float x) const {
    float nx = clamp(x / std::max(1.f, width));
    float sx = nx * worldW;
    // Dramatic sculpted Antarctic pressure keels & hanging ridges carved open at sunlit polynyas.
    float broad = 42 * terrainNoise(sx / 390 + 1.7f, seed ^ 0x61c88647u);
    float floes = 28 * terrainNoise(sx / 145 + 4.3f, seed ^ 0x3c6ef372u);
    float jagged = 16 * terrainNoise(sx / 52 + 8.1f, seed ^ 0xbb67ae85u);
    float icicles = 7 * terrainNoise(sx / 21 + 2.9f, seed ^ 0xa54ff53au);
    float thick = 128 + broad + floes + jagged + icicles;
    // Carve sunlit translucent fissures/polynyas where ice thins dramatically toward the surface.
    float opening = 0;
    for (int i = 0; i < 3; i++) {
        float dx = (nx - polynyaX[size_t(i)]) / (i == 1 ? .115f : .085f);
        opening = std::max(opening, std::exp(-dx * dx));
    }
    float y = mix(thick, 26.f + jagged * .35f, opening * .86f);
    // Slightly thicker cathedral framing near left and right edges.
    float edgeFrame = std::pow(std::abs(nx * 2.f - 1.f), 3.f) * 46.f;
    return clamp(y + edgeFrame, 18.f, 255.f);
}
float Simulation::backgroundIceCeiling(float x) const {
    float nx = clamp(x / std::max(1.f, width));
    float sx = nx * worldW;
    float broad = 48 * terrainNoise(sx / 460 + 5.9f, seed ^ 0x510e527fu);
    float floes = 24 * terrainNoise(sx / 170 + 2.2f, seed ^ 0x9b05688cu);
    float ridges = 12 * terrainNoise(sx / 68 + 6.4f, seed ^ 0x1f83d9abu);
    float opening = 0;
    for (int i = 0; i < 3; i++) {
        float dx = (nx - polynyaX[size_t(i)] - .025f) / (i == 1 ? .14f : .10f);
        opening = std::max(opening, std::exp(-dx * dx));
    }
    float thick = 162 + broad + floes + ridges;
    float y = mix(thick, 54.f + ridges * .4f, opening * .82f);
    return clamp(y, 38.f, 275.f);
}
void Simulation::setBiome(int newBiome) {
    biome = std::clamp(newBiome, 0, int(biomes.size()) - 1);
    rebuildBiomeStructures();
    for (auto &c : creatures) {
        constrain(c);
        float margin = std::min(120.f, width * .18f);
        c.destination.x = clamp(c.destination.x, margin, width - margin);
        float top = surfaceCeiling(c.destination.x) + bodyRadius(c) + 35.f;
        float bot = surfaceFloor(c.destination.x, c.depth) - bodyRadius(c) - 35.f;
        c.destination.y = bot > top ? clamp(c.destination.y, top, bot) : (top + bot) * .5f;
        if (c.species == Species::Shrimp && !c.swimming)
            c.destination = c.p;
    }
}
void Simulation::rebuildBiomeStructures() {
    // Deterministic sunlit polynya positions for The Subglacial Vault.
    uint32_t ph = hash(seed * 419u + 911u);
    polynyaX = {
        .18f + random01(ph + 1) * .09f,
        .47f + random01(ph + 2) * .11f,
        .76f + random01(ph + 3) * .09f,
    };
    // Sprawling 3D volcanic hydrothermal massif anchoring the right side of the screen (extending off the right edge)
    // with 4 smoking vent orifices aligned directly to the 3D fractal spire summits & terraced shoulders.
    chimneys.clear();
    uint32_t h = hash(seed * 313u + 17u);
    float cx = (.80f + (random01(h + 1) - .5f) * .025f) * width;
    float baseY = worldH;
    float height = 455.f + random01(h + 2) * 45.f;
    float baseW = 520.f;
    float topW = 120.f;
    float lean = -12.f;
    // Recessed rear massif record (kept for habitat bounds & tests; 3D raymarcher renders full 3D depth).
    {
        Chimney rear{};
        rear.base = {cx + 70.f, baseY + 20.f};
        rear.height = height * 1.04f;
        rear.baseWidth = baseW;
        rear.topWidth = topW;
        rear.lean = 10.f;
        rear.depth = .20f;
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
    // Continuous right-side volcanic mountain flank extending all the way to the right wall
    // so there is never a narrow dead-end pocket in the lower-right corner.
    float rx = smooth((qx + 290.f) / 620.f);
    float ridgeH = H * (.12f + .68f * rx) * smooth((qx + 320.f) / 140.f);
    auto peak = [&](float px, float ph, float sigma) {
        float d = (qx - px) / sigma;
        ridgeH = std::max(ridgeH, ph * std::exp(-d * d));
    };
    peak(-205.f, H * .50f, 92.f);
    peak(-135.f, H * .78f, 108.f);
    peak(-14.f, H * 1.02f, 118.f);
    peak(108.f, H * .88f, 118.f);
    peak(215.f, H * .82f, 125.f);
    peak(330.f, H * .94f, 150.f);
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
    return (biome == 2 && depth < .56f) ? massifSurface(x) : substrate(x);
}
float Simulation::surfaceCeiling(float x) const {
    return biome == 1 ? iceCeiling(x) : 30.f;
}
float Simulation::clearance(V2 p, V2 &normal, float depth) const {
    float d = p.x - 22;
    normal = {1, 0};
    auto test = [&](float gap, V2 n) {
        if (gap < d) {
            d = gap;
            normal = n;
        }
    };
    test(width - 22 - p.x, {-1, 0});
    if (biome == 1) {
        float cSlope = (iceCeiling(p.x + 3) - iceCeiling(p.x - 3)) / 6.f;
        V2 iceNormal = norm(V2{-cSlope, 1});
        test((p.y - iceCeiling(p.x) - 10.f) * iceNormal.y, iceNormal);
    } else {
        test(p.y - 30, {0, 1});
    }
    float slope = (floor(p.x + 2) - floor(p.x - 2)) * .25f;
    V2 groundNormal = norm(V2{slope, -1});
    test((floor(p.x) - p.y) * (-groundNormal.y), groundNormal);
    if (biome == 2 && depth < .56f) {
        // Mid/rear creatures smoothly glide over the 3D massif slopes with zero lower-right trap,
        // while foreground creatures (depth >= 0.56) swim freely in front of the rock face.
        float ySurf = massifSurface(p.x);
        float mSlope = (massifSurface(p.x + 4.f) - massifSurface(p.x - 4.f)) / 8.f;
        V2 mNormal = norm(V2{mSlope, -1.f});
        test((ySurf - p.y) * (-mNormal.y), mNormal);
    }
    for (auto &rock : rocks) {
        V2 q = p - rock.p;
        V2 scaled{q.x, q.y / rock.stretch};
        float l = length(scaled);
        test((l - rock.radius) * std::min(1.f, rock.stretch),
             l > .001f ? norm(V2{q.x, q.y / (rock.stretch * rock.stretch)}) : V2{0, -1});
    }
    return d;
}
V2 Simulation::avoidHabitat(const Creature &c) const {
    V2 acceleration{}, centre = bodyCentre(c);
    float radius = bodyRadius(c), speed = length(c.v);
    for (float horizon : {0.f, .7f, 1.5f}) {
        V2 normal;
        float gap = clearance(centre + c.v * horizon, normal, c.depth) - radius;
        float range = 65 + speed * .45f;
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
    return limit(acceleration, c.species == Species::Medusa ? 28.f : 260.f);
}
void Simulation::constrain(Creature &c) const {
    for (int pass = 0; pass < 8; pass++) {
        V2 normal;
        float gap = clearance(bodyCentre(c), normal, c.depth) - bodyRadius(c) - 1;
        if (gap >= 0)
            break;
        c.p += normal * (-gap + .02f);
        float inward = dot(c.v, normal);
        if (inward < 0)
            c.v += normal * (-inward * 1.06f);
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
    int n = 0;
    for (const auto &c : creatures)
        if (c.groupId == groupId)
            n++;
    return n;
}
uint32_t Simulation::addGroup(Species s, int count, int colorSlot, float sizeGuide, SchoolingProfile schooling) {
    if (int(groups.size()) >= maxGroups)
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
        }
        constrain(c);
    }
}
void Simulation::updateGroupColor(uint32_t groupId, int colorSlot) {
    if (auto *g = findGroup(groupId))
        g->colorSlot = std::clamp(colorSlot, 0, paletteSwatchCount - 1);
}
void Simulation::updateGroupSchooling(uint32_t groupId, SchoolingProfile schooling) {
    if (auto *g = findGroup(groupId))
        if (speciesSpec(g->species).supportsSchooling)
            g->schooling = schooling;
}
void Simulation::loadGroups(const std::vector<CreatureGroup> &newGroups) {
    groups.clear();
    creatures.clear();
    nextGroupId = 1;
    nextCreatureId = 1;
    for (const auto &src : newGroups) {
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
    uint32_t h = hash(id + seed * 17 + uint32_t(stats.hatches) * 713);
    auto r = [&]() {
        h = hash(h);
        return random01(h);
    };
    c.p = {width * (.06f + r() * .88f), 180 + r() * 700};
    if (s == Species::Shoal) {
        int school = group ? int((group->id * 2 + (id % 3)) % 6) : int(id % 6);
        V2 centre{210.f + school * 275.f, 280.f + float(school % 3) * 220};
        c.p = centre + V2{(r() - .5f) * 330, (r() - .5f) * 220};
        c.p.x *= width / worldW;
    }
    c.depth = .3f + r() * .7f;
    // A broad distribution, with juveniles and occasional large adults.
    c.baseSize = (.5f + std::pow(r(), 1.55f) * 1.35f) * (.8f + .2f * c.depth);
    if (s == Species::Medusa)
        c.baseSize = .85f + r() * 1.05f;
    if (s == Species::Hunter)
        c.baseSize = .8f + r() * .65f;
    c.size = std::max(.25f, c.baseSize * (group ? group->sizeGuide : 1.f));
    c.phase = r() * 2 * pi;
    c.angle = r() * 2 * pi;
    c.energy = .6f + r() * .4f;
    c.rest = 3 + r() * 9;
    c.locomotionClock = .3f + r() * 2;
    c.desiredSpeed = 17 + r() * 20;
    c.turnAngle = c.angle;
    c.swimming = s == Species::Shrimp && r() > .55f;
    if (s == Species::Shrimp) {
        float fl = surfaceFloor(c.p.x, c.depth);
        float cl = surfaceCeiling(c.p.x) + 45.f;
        c.p.y = clamp(fl - (c.swimming ? 100 + r() * 240 : 22 + bodyRadius(c)), cl, std::max(cl, fl - 22.f));
        c.locomotionClock = 0;
    }
    {
        float destX = width * (.09f + r() * .82f);
        float top = surfaceCeiling(destX) + 60.f;
        float bot = surfaceFloor(destX, c.depth) - 60.f;
        c.destination = {destX, bot > top ? clamp(180 + r() * 680, top, bot) : (top + bot) * .5f};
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
        c.bodyPitch = std::atan2(c.v.y * (c.facingLeft ? -1.f : 1.f), std::abs(c.v.x) + 12);
        if (s == Species::Shrimp)
            c.bodyPitch = clamp(c.bodyPitch, -.65f, .65f);
    }
    if (s == Species::Shrimp) {
        c.bodyYaw = c.turnStartYaw = c.facingLeft ? pi : 0;
        c.turnDuration = .42f + .1f * random01(c.id * 257);
        c.turnElapsed = c.turnDuration;
    }
    c.age = hatch ? 0 : 100;
    constrain(c);
    c.trail.fill(c.p);
    if (s == Species::Medusa) {
        c.stroke = medusaStroke(c.phase).contraction;
        updateFilaments(c, 1 / 60.f, true);
    }
}
void Simulation::reset(uint32_t newSeed) {
    seed = newSeed;
    time = 0;
    fieldClock = 0;
    stats = {};
    groups.clear();
    creatures.clear();
    nextGroupId = 1;
    nextCreatureId = 1;
    plants.clear();
    backgroundPlants.clear();
    rocks.clear();
    blooms.clear();
    taps.clear();
    stirring = false;
    // The terrain heightfield supplies the foundation; no ellipse outcrops.
    for (int i = 0; i < 52; i++) {
        uint32_t genome = hash(seed * 137 + i * 931);
        float u = random01(genome + 1);
        float x = i < 48 ? std::array<float, 3>{270, 890, 1470}[i % 3] + (random01(genome + 2) - .5f) * 280
                         : 50 + random01(genome + 2) * 1700;
        x *= width / worldW;
        float height = u < .4f ? 15 + u * 100 : u < .88f ? 55 + (u - .4f) * 240 : 210 + (u - .88f) * 1050;
        plants.push_back({x, height, random01(genome + 3) * 2 * pi, .3f + random01(genome + 4) * .7f,
                          int(hash(genome) % 4), genome, .55f + random01(genome + 5) * 1.2f,
                          (random01(genome + 6) - .5f) * .8f});
    }
    // A second, fainter background row fills deeper gaps behind the main reef
    // without altering foreground shelter or ecology.
    for (int i = 0; i < 36; i++) {
        uint32_t genome = hash(seed * 271 + i * 1153 + 7919);
        float u = random01(genome + 1);
        float x = i < 30 ? std::array<float, 4>{140, 580, 1180, 1650}[i % 4] +
                               (random01(genome + 2) - .5f) * 320
                         : 40 + random01(genome + 2) * 1720;
        x = clamp(x, 25.f, worldW - 25.f) * (width / worldW);
        float height = u < .35f ? 35 + u * 130 : u < .85f ? 80 + (u - .35f) * 260 : 210 + (u - .85f) * 680;
        backgroundPlants.push_back({x, height, random01(genome + 3) * 2 * pi,
                                    .08f + random01(genome + 4) * .16f, int(hash(genome) % 4), genome,
                                    .65f + random01(genome + 5) * .85f, (random01(genome + 6) - .5f) * .5f});
    }
    constexpr std::array<std::pair<Species, int>, 6> defaultGroups = {{
        {Species::Shoal, 65},
        {Species::Shoal, 65},
        {Species::Medusa, 4},
        {Species::Hunter, 4},
        {Species::Ribbon, 9},
        {Species::Shrimp, 16},
    }};
    for (auto [species, count] : defaultGroups) {
        const auto &spec = speciesSpec(species);
        groups.push_back({nextGroupId++, species, count, spec.defaultColorSlot, spec.defaultSize,
                          SchoolingProfile::Natural});
        const auto &group = groups.back();
        for (int i = 0; i < count; i++) {
            Creature c;
            spawn(c, species, nextCreatureId++, false, &group);
            creatures.push_back(std::move(c));
        }
    }
    for (int y = 0; y < fieldH; y++)
        for (int x = 0; x < fieldW; x++) {
            V2 p{(x + .5f) * width / fieldW, (y + .5f) * 15};
            float depth = (p.y - 800) / 280;
            field[y * fieldW + x] = {
                .12f + .36f * std::exp(-depth * depth) * (.5f + .5f * std::sin(x * .13f)), 0};
        }
    feed({410 * width / worldW, 620}, 1.2f);
    feed({1220 * width / worldW, 450}, .7f);
    rebuildBiomeStructures();
    updateStats();
}
V2 Simulation::current(V2 p) const {
    float t = time * .08f;
    // Derivatives of an evolving streamfunction: layered, incompressible eddies.
    V2 v{12 * std::sin(p.y * .006f + t) + 6 * std::cos(p.x * .004f - p.y * .003f - t * .8f),
         -8 * std::cos(p.x * .004f + t * .7f) + 8 * std::cos(p.x * .004f - p.y * .003f - t * .8f)};
    for (int i = 0; i < 3; i++) {
        V2 centre{(400.f + i * 520 + 80 * std::sin(t * .5f + i)) * width / worldW,
                  400.f + 120 * std::cos(t * .7f + i * 2)};
        V2 d = p - centre;
        float r2 = dot(d, d);
        v += V2{-d.y, d.x} * ((i % 2 ? -.075f : .09f) * std::exp(-r2 / 95000));
    }
    if (biome == 2) {
        // Buoyant thermal updraft plumes rising from active foreground vents + subtle entrainment.
        for (const auto &ch : chimneys) {
            if (ch.background)
                continue;
            for (int k = 0; k < ch.ventCount; k++) {
                const auto &vent = ch.vents[size_t(k)];
                float dy = vent.p.y - p.y;
                if (dy < -25.f || dy > 680.f)
                    continue;
                float spread = 32.f + std::max(0.f, dy) * .22f;
                float dx = p.x - vent.p.x - std::sin(time * .7f + dy * .014f + ch.seed * .01f) * (8.f + dy * .03f);
                float env = std::exp(-(dx * dx) / (spread * spread)) * std::exp(-std::max(0.f, dy) / 560.f) *
                            smooth((dy + 25.f) / 45.f);
                v.y -= 34.f * vent.strength * env;
                v.x += (-dx / spread) * 7.f * vent.strength * env;
            }
        }
    }
    if (stirring) {
        V2 d = p - stirAt;
        v += V2{-d.y, d.x} * (2.2f * std::exp(-dot(d, d) / 35000));
    }
    return v * currentStrength;
}
FieldCell Simulation::sample(V2 p) const {
    float gx = clamp(p.x / (width / fieldW) - .5f, 0, fieldW - 1.001f),
          gy = clamp(p.y / 15 - .5f, 0, fieldH - 1.001f);
    int x = int(gx), y = int(gy);
    float fx = gx - x, fy = gy - y;
    auto a = field[y * fieldW + x], b = field[y * fieldW + x + 1], c = field[(y + 1) * fieldW + x],
         d = field[(y + 1) * fieldW + x + 1];
    return {mix(mix(a.food, b.food, fx), mix(c.food, d.food, fx), fy),
            mix(mix(a.scent, b.scent, fx), mix(c.scent, d.scent, fx), fy)};
}
V2 Simulation::foodGradient(V2 p) const {
    auto value = [&](V2 q) {
        auto c = sample(q);
        return c.food + .15f * c.scent;
    };
    return {value(p + V2{18, 0}) - value(p - V2{18, 0}), value(p + V2{0, 18}) - value(p - V2{0, 18})};
}
float Simulation::shelter(V2 p) const {
    if (biome == 1) {
        float underIce = p.y - iceCeiling(p.x);
        return underIce > 0 && underIce < 95 ? clamp(1 - underIce / 95) * .65f : 0.f;
    }
    if (biome == 2) {
        float cover = 0;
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
    float height = substrate(p.x) - p.y;
    if (height > 200 || height < 0)
        return 0;
    float cover = 0;
    for (const auto &plant : plants) {
        float dx = std::abs(plant.x - p.x);
        if (dx < 45 && height < plant.height)
            cover = std::max(cover, (1 - dx / 45) * clamp((plant.height - height) / 60));
    }
    return cover;
}
void Simulation::feed(V2 p, float amount) {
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
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(amount) || amount <= 0 || p.x < 0 ||
        p.x > width || p.y < 0 || p.y > worldH)
        return;
    feed(p, amount);
    if (blooms.size() >= 6)
        blooms.erase(blooms.begin());
    blooms.push_back({p, 0});
    for (auto &c : creatures)
        if (c.species == Species::Shoal && c.cooldown <= 0) {
            float distance = length(c.p - p);
            if (distance > 360)
                continue;
            float strength = 1 - distance / 360;
            c.feedingCentre = p;
            c.feedingExcitement = .45f + .55f * strength;
            c.feedingMemory = 6 + 3 * strength;
            c.gait = FishGait::Dart;
            c.locomotionClock = .4f + .3f * random01(c.id * 37);
            c.desiredSpeed = 75 + 25 * strength;
            c.turnAngle = std::atan2(p.y - c.p.y, p.x - c.p.x);
        }
}
void Simulation::tapGlass(V2 p) {
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || p.x < 0 || p.x > width || p.y < 0 || p.y > worldH)
        return;
    if (taps.size() >= 6)
        taps.erase(taps.begin());
    taps.push_back({p, 0});
    for (auto &c : creatures) {
        if (c.species != Species::Shoal || c.cooldown > 0)
            continue;
        V2 delta = c.p - p;
        float range = 220 + 140 * random01(c.id * 233 + seed);
        float strength = smooth(1 - length(delta) / range);
        if (strength <= 0)
            continue;
        V2 away = length(delta) > .001f ? norm(delta) : rotate({1, 0}, random01(c.id * 239) * 2 * pi);
        c.evasionDirection = rotate(away, (random01(c.id * 241) - .5f) * .8f);
        c.fear = std::max(c.fear, std::sqrt(strength));
        c.evasionMemory = 2 + 2 * random01(c.id * 251);
        c.feedingMemory = 0;
        c.feedingExcitement = 0;
    }
}
void Simulation::updateField(float dt) {
    if (fieldAccelerator && fieldAccelerator(*this, dt))
        return;
    auto next = field;
    parallelFor(fieldH, 4, [&](size_t begin, size_t end) {
        for (int y = int(begin); y < int(end); y++)
            for (int x = 0; x < fieldW; x++) {
                V2 p{(x + .5f) * width / fieldW, (y + .5f) * 15};
                auto c = sample(p - current(p) * dt);
                float sum = 0, sc = 0;
                for (V2 d : std::array<V2, 4>{V2{width / fieldW, 0}, V2{-width / fieldW, 0}, V2{0, 15},
                                              V2{0, -15}}) {
                    auto q = sample(p + d);
                    sum += q.food;
                    sc += q.scent;
                }
                c.food += dt * ((sum - 4 * c.food) * .6f - .018f * c.food);
                c.scent += dt * ((sc - 4 * c.scent) * .9f - .12f * c.scent);
                float source = .07f * std::exp(-std::pow((p.y - floor(p.x) + 25) / 55, 2));
                source += .13f * std::exp(-dot(p - V2{1060 * width / worldW, 900},
                                               p - V2{1060 * width / worldW, 900}) /
                                          8000);
                c.food = clamp(c.food + dt * source, 0, 3);
                c.scent = clamp(c.scent, 0, 2);
                next[y * fieldW + x] = c;
            }
    });
    field = next;
}
void Simulation::resolveBodies() {
    // Soft steering normally keeps bodies apart. These projections prevent a
    // fast dart, a spawn, or a strong mouse vortex from passing through a bell.
    float range = 0;
    for (const auto &c : creatures)
        range = std::max(range, bodyRadius(c) * 2 + 1);
    int reachX = int(std::ceil(range / gridCellWidth())), reachY = int(std::ceil(range / gridCellHeight));
    for (int pass = 0; pass < 3; pass++) {
        for (size_t i = 0; i < creatures.size(); i++) {
            auto &a = creatures[i];
            if (a.cooldown > 0)
                continue;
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
                        resolveBodyContact(a, b);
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
        cover[i] = shelter(c.p);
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
    for (auto &bloom : blooms)
        bloom.p.x *= ratio;
    for (auto &tap : taps)
        tap.p.x *= ratio;
    stirAt.x *= ratio;
    rebuildBiomeStructures();
    std::vector<V2> oldPositions;
    oldPositions.reserve(creatures.size());
    for (auto &c : creatures) {
        oldPositions.push_back(c.p);
        c.p.x *= ratio;
        c.destination.x *= ratio;
        c.feedingCentre.x *= ratio;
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
    }
}
void Simulation::step(float dt) {
    if (!(dt > 0) || dt > .1f || !std::isfinite(dt))
        throw std::invalid_argument("Simulation requires a finite timestep in (0, 0.1]");
    time += dt;
    fieldClock += dt;
    if (fieldClock >= .05f) {
        updateField(fieldClock);
        fieldClock = 0;
    }
    for (auto &bloom : blooms) {
        bloom.age += dt;
        bloom.p += current(bloom.p) * dt;
    }
    std::erase_if(blooms, [](const FeedingBloom &bloom) { return bloom.age > 9; });
    for (auto &tap : taps)
        tap.age += dt;
    std::erase_if(taps, [](const GlassTap &tap) { return tap.age > .65f; });
    indexCreatures();
    float neighbourExtent = 0;
    for (const auto &c : previous)
        neighbourExtent = std::max(neighbourExtent, bodyRadius(c) + length(bodyCentre(c) - c.p));
    std::vector<int> caught;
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
        SchoolingProfile schooling =
            (c.species == Species::Shoal && group) ? group->schooling : SchoolingProfile::Natural;
        c.age += dt;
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
                     : c.species == Species::Ribbon ? 3.4f
                     : c.species == Species::Shoal  ? 2.2f + length(c.v) * .13f
                                                    : 4;
        c.phase = std::fmod(c.phase + dt * rate, 200 * pi);
        V2 force{}, separate{}, align{}, cohere{}, escape{};
        V2 sensedEscape{};
        float sensedDanger = 0;
        float detection = 150 + 115 * random01(c.id * 137 + seed);
        float centreOffset = length(bodyCentre(old) - old.p);
        float padding = (c.species == Species::Shoal ? 87.f : 65.f) * 1.4f;
        float searchRange = std::max({200.f, detection * 1.15f + centreOffset,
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
                    V2 delta = bodyCentre(old) - bodyCentre(q);
                    float d = length(delta);
                    if (d < 90)
                        c.density += 1 - d / 90;
                    float personal = bodyRadius(c) + bodyRadius(q);
                    bool medusa = c.species == Species::Medusa || q.species == Species::Medusa;
                    bool hunting = (c.species == Species::Hunter && q.species == Species::Shoal) ||
                                   (q.species == Species::Hunter && c.species == Species::Shoal);
                    float shoalExtra = schooling == SchoolingProfile::Tight    ? 14.f
                                       : schooling == SchoolingProfile::Vortex ? 15.f
                                       : schooling == SchoolingProfile::Loose  ? 46.f
                                                                               : 24.f;
                    float extra = medusa                   ? 42.f
                                  : c.species == q.species ? (c.species == Species::Hunter  ? 65.f
                                                              : c.species == Species::Shoal ? shoalExtra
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
                    float future = length(predicted);
                    if (!hunting && (d < safe || future < safe * .85f)) {
                        V2 n = d > .001f ? delta / d : rotate({1, 0}, random01(c.id * 37 + q.id) * 2 * pi);
                        float pressure = clamp(1 - d / safe) + .65f * clamp(1 - future / (safe * .85f));
                        float responsibility = 2 * bodyMass(q) / (bodyMass(c) + bodyMass(q));
                        separate += n * (pressure * pressure * (medusa ? 165.f : 150.f) * responsibility);
                    }
                    bool sameShoal = (c.groupId == 0 || q.groupId == 0 || c.groupId == q.groupId);
                    float flockRange = schooling == SchoolingProfile::Tight    ? 165.f
                                       : schooling == SchoolingProfile::Vortex ? 190.f
                                       : schooling == SchoolingProfile::Loose  ? 95.f
                                                                               : 125.f;
                    if (c.species == Species::Shoal && q.species == Species::Shoal && sameShoal &&
                        d < flockRange &&
                        (schooling == SchoolingProfile::Vortex || dot(norm(q.p - c.p), norm(c.v)) > -.65f)) {
                        for (size_t k = 0; k < nearest.size(); k++)
                            if (d < nearest[k].first) {
                                for (size_t z = nearest.size() - 1; z > k; z--)
                                    nearest[z] = nearest[z - 1];
                                nearest[k] = {d, j};
                                break;
                            }
                    }
                    bool predator = q.species == Species::Hunter && c.species != Species::Hunter;
                    bool otherSpecies = c.species == Species::Shoal && q.species != Species::Shoal;
                    if (predator || otherSpecies) {
                        // Forward attention and individual sensitivity break up
                        // circular detection fronts. The edge fades smoothly.
                        float attention = .85f + .3f * clamp(dot(norm(c.v), -norm(delta)));
                        float awareness = predator ? detection * attention : safe + 45 * temperament;
                        float danger = smooth((awareness - d) / std::max(1.f, awareness - personal));
                        if (!predator)
                            danger *= .65f;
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
        if (sensedDanger > .025f && length(sensedEscape) > .001f) {
            V2 direction = norm(sensedEscape);
            if (c.evasionMemory <= 0 || length(c.evasionDirection) < .01f)
                c.evasionDirection = direction;
            else
                c.evasionDirection = norm(mix(c.evasionDirection, direction, 1 - std::exp(-dt * 6)));
            c.fear = std::max(c.fear, sensedDanger);
            c.evasionMemory = 1.8f + 2.2f * random01(c.id * 191);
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
        c.target = prey;
        V2 flow = current(c.p), grad = foodGradient(c.p), habitat = avoidHabitat(c);
        float wander = std::sin(time * .37f + c.id * 1.17f) + .5f * std::sin(time * .81f + c.id * .7f);
        if (c.species == Species::Shoal) {
            c.locomotionClock -= dt;
            if (c.locomotionClock <= 0) {
                uint32_t decision = hash(c.id * 177 + seed * 31 + (++c.decisions) * 977);
                float choice = random01(decision);
                float coastCutoff = schooling == SchoolingProfile::Tight    ? .15f
                                    : schooling == SchoolingProfile::Vortex ? .08f
                                    : schooling == SchoolingProfile::Loose  ? .52f
                                                                            : .36f;
                float forageCutoff = schooling == SchoolingProfile::Tight    ? .9f
                                     : schooling == SchoolingProfile::Vortex ? .9f
                                     : schooling == SchoolingProfile::Loose  ? .88f
                                                                             : .78f;
                c.gait = choice < coastCutoff    ? FishGait::Coast
                         : choice < forageCutoff ? FishGait::Forage
                                                 : FishGait::Dart;
                c.locomotionClock = c.gait == FishGait::Dart ? .22f + random01(decision + 1) * .45f
                                                             : 1.1f + random01(decision + 1) * 2.7f;
                float baseForage = schooling == SchoolingProfile::Tight    ? 34 + random01(decision + 2) * 14
                                   : schooling == SchoolingProfile::Vortex ? 38 + random01(decision + 2) * 18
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
            float heading = c.gait == FishGait::Dart ? c.turnAngle : c.angle + wander * .38f;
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
            float turnZone = 55 + 40 * random01(c.id * 223) + std::abs(c.v.x) * .35f;
            float radius = bodyRadius(c);
            bool turnRight = c.p.x - 22 - radius < turnZone && (c.v.x < -3 || std::cos(heading) < -.2f);
            bool turnLeft = width - 22 - radius - c.p.x < turnZone && (c.v.x > 3 || std::cos(heading) > .2f);
            if (turnRight || turnLeft) {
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
                avoiding = true;
            } else if (length(habitat) > 25) {
                V2 normal;
                float gap = clearance(bodyCentre(c) + c.v * .85f, normal, c.depth) - bodyRadius(c);
                if (gap < 55 && dot(rotate({1, 0}, heading), normal) < -.15f) {
                    V2 tangent{-normal.y, normal.x};
                    float side = dot(c.v, tangent);
                    if (std::abs(side) < 3)
                        side = (hash(c.id) & 1) ? 1 : -1;
                    if (side < 0)
                        tangent *= -1;
                    V2 direction = norm(tangent + normal * .45f);
                    heading = std::atan2(direction.y, direction.x);
                    cruise = std::max(18.f, cruise);
                    avoiding = true;
                }
            }
            if (!avoiding && schooling != SchoolingProfile::Vortex) {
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
                heading -= (pitch - preferredPitch) * (1 - alarm);
            }
            float response = startled || c.gait == FishGait::Dart || avoiding || feeding ? 11.f
                             : c.gait == FishGait::Coast                                 ? .12f
                                                                                         : 2.f;
            force += limit((rotate({cruise, 0}, heading) - c.v) * response,
                           startled || c.gait == FishGait::Dart || avoiding || feeding ? 520.f : 65.f);
            c.activity = std::max(c.activity, startled                    ? 1.f
                                              : c.gait == FishGait::Dart  ? .9f
                                              : c.gait == FishGait::Coast ? .02f
                                                                          : .3f);
            if (feeding)
                c.activity = std::max(c.activity, c.feedingExcitement);
            if (neighbors) {
                // Apply the group's schooling profile (Natural, Tight, Vortex, Loose).
                float alignGain = schooling == SchoolingProfile::Tight
                                      ? (c.gait == FishGait::Coast ? .45f : 1.15f)
                                  : schooling == SchoolingProfile::Vortex ? .55f
                                  : schooling == SchoolingProfile::Loose  ? .1f
                                                                          : (c.gait == FishGait::Coast ? .08f : .35f);
                float cohereRadius = schooling == SchoolingProfile::Tight    ? 32.f
                                     : schooling == SchoolingProfile::Vortex ? 24.f
                                     : schooling == SchoolingProfile::Loose  ? 115.f
                                                                             : 65.f;
                float cohereGain = schooling == SchoolingProfile::Tight    ? .26f
                                   : schooling == SchoolingProfile::Vortex ? .34f
                                   : schooling == SchoolingProfile::Loose  ? .025f
                                                                           : .08f;
                float targetSpeed = schooling == SchoolingProfile::Tight ? mix(length(c.v), length(align) / neighbors, .35f)
                                                                         : length(c.v);
                force += (norm(align) * targetSpeed - c.v) * alignGain * (1 - .85f * alarm);
                V2 centre = cohere / float(neighbors) - c.p;
                float centreDist = length(centre);
                if (centreDist > cohereRadius)
                    force += limit(centre, 110) * (cohereGain * (1 - alarm));
                if (schooling == SchoolingProfile::Vortex && centreDist > 8) {
                    float dir = (c.groupId & 1) ? 1.f : -1.f;
                    V2 tangent{-centre.y / centreDist * dir, centre.x / centreDist * dir};
                    force += tangent * (44 * (1 - .7f * alarm));
                }
            }
            force += limit(grad * 180, 12) * (.25f + 1 - c.energy) + escape * 160;
            if (c.fear > .25f) {
                const Plant *refuge = nullptr;
                float best = 300 * 300;
                for (const auto &plant : plants) {
                    V2 target{plant.x, substrate(plant.x) - plant.height * .45f};
                    float d2 = dot(target - c.p, target - c.p);
                    if (d2 < best) {
                        best = d2;
                        refuge = &plant;
                    }
                }
                if (refuge)
                    force += norm(V2{refuge->x, substrate(refuge->x) - refuge->height * .45f} - c.p) *
                             (35 * c.fear);
            }
            c.energy -= dt * .035f;
        } else if (c.species == Species::Medusa) {
            if (length(c.destination - c.p) < 100 || c.rest <= 0) {
                float margin = std::min(200.f, width * .2f);
                // Deep excursions are followed by a climb into open water.
                float targetHeight = random01(c.id + uint32_t(time) * 317);
                float destinationY =
                    c.p.y > worldH * .6f ? 230 + targetHeight * 330 : 250 + targetHeight * 560;
                float destX = margin + random01(c.id + uint32_t(time) * 71) * (width - 2 * margin);
                float ceilY = surfaceCeiling(destX) + 120.f;
                float floorY = surfaceFloor(destX, c.depth) - 140.f;
                c.destination = {destX, floorY > ceilY ? clamp(destinationY, ceilY, floorY) : (ceilY + floorY) * .5f};
                c.rest = 18 + random01(c.id + uint32_t(time)) * 18;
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
            // A larger bell produces a stronger jet. Apply acceleration only
            // during contraction, leaving the recovery phase free to coast.
            float thrust = 172 * std::sqrt(creatureScale(c));
            force += rotate({0, -1}, c.angle) * (c.activity * thrust);
            force += V2{0, 11};
            c.energy -= dt * .02f;
        } else if (c.species == Species::Hunter) {
            float pulse = std::pow(std::max(0.f, std::sin(c.phase * .65f)), 8);
            float hunt = clamp((.9f - c.energy) * 3);
            V2 forward = rotate({1, 0}, c.angle);
            c.rest -= dt;
            c.locomotionClock = std::max(0.f, c.locomotionClock - dt);
            auto pickPatrol = [&](V2 bias, bool straightAhead = false) {
                float marginX = std::min(220.f, width * .22f);
                uint32_t s = hash(c.id * 97 + uint32_t(time * 7) + c.decisions * 31);
                c.decisions++;
                float fx = clamp(c.p.x + bias.x * 380, marginX, width - marginX);
                float fTop = surfaceCeiling(fx) + 95.f;
                float fBot = surfaceFloor(fx, c.depth) - 110.f;
                V2 forwardTarget{fx, fBot > fTop ? clamp(c.p.y + bias.y * 300, fTop, fBot) : (fTop + fBot) * .5f};
                if (straightAhead && length(bias) > .1f) {
                    c.destination = forwardTarget;
                    c.rest = 6 + random01(s + 31) * 6;
                    return;
                }
                float cx = marginX + random01(s) * std::max(40.f, width - 2 * marginX);
                float cTop = surfaceCeiling(cx) + 95.f;
                float cBot = surfaceFloor(cx, c.depth) - 110.f;
                V2 candidate{cx, cBot > cTop ? clamp(170 + random01(s + 17) * (worldH - 410), cTop, cBot)
                                             : (cTop + cBot) * .5f};
                if (length(bias) > .1f) {
                    candidate = mix(candidate, forwardTarget, .55f);
                    float mTop = surfaceCeiling(candidate.x) + 95.f;
                    float mBot = surfaceFloor(candidate.x, c.depth) - 110.f;
                    candidate.y = mBot > mTop ? clamp(candidate.y, mTop, mBot) : (mTop + mBot) * .5f;
                }
                c.destination = candidate;
                c.rest = 8 + random01(s + 31) * 8;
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
                c.turnElapsed = 0;
                V2 openTarget = norm(inward + rotate(inward, ((hash(c.id + c.decisions) & 1) ? .25f : -.25f)) * .3f);
                float targetAngle = std::atan2(openTarget.y, openTarget.x);
                float span = std::remainder(targetAngle - c.angle, 2 * pi);
                if (std::abs(span) > 2.45f)
                    span = std::copysign(2.45f, std::abs(c.angularVelocity) > .12f
                                                    ? c.angularVelocity
                                                    : ((hash(c.id) & 1) ? 1.f : -1.f));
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
            force += forward * (cruiseThrust + 195 * strike);
            c.activity = strike;
            c.energy -= dt * .018f;
            float reach = prey >= 0 ? bodyRadius(c) + bodyRadius(previous[prey]) + 5 : 0;
            if (prey >= 0 && preyD < reach * reach && c.energy < .85f &&
                std::find(caught.begin(), caught.end(), prey) == caught.end()) {
                caught.push_back(prey);
                c.energy = 1;
                stats.captures++;
            }
        } else if (c.species == Species::Ribbon) {
            force += rotate({22, 0}, c.angle + wander * .5f) + limit(grad * 100, 18) + escape * 65;
            force.y += std::sin(c.phase) * 6 + 4;
            c.energy -= dt * .025f;
        } else {
            auto pickShrimpDest = [&](V2 escapeBias) {
                float margin = std::min(120.f, width * .18f);
                float minClear = bodyRadius(c) + 26.f;
                for (int attempt = 0; attempt < 8; attempt++) {
                    uint32_t salt = c.id + uint32_t(time) * 17u + uint32_t(++c.decisions) * 131u;
                    float side = length(escapeBias) > .1f && attempt < 4
                                     ? (escapeBias.x >= 0 ? 1.f : -1.f)
                                     : ((hash(salt) & 1) ? 1.f : -1.f);
                    float x = clamp(c.p.x + side * (180 + random01(salt + 17) * 430), margin, width - margin);
                    float ceilY = surfaceCeiling(x) + 45.f;
                    float floorY = surfaceFloor(x, c.depth);
                    float y = clamp(floorY - (45 + random01(salt + 31) * 250), ceilY, std::max(ceilY, floorY - 35.f));
                    if (length(escapeBias) > .1f && escapeBias.y < -.2f && attempt < 4)
                        y = std::max(ceilY, y - 90.f);
                    V2 normal;
                    if (clearance({x, y}, normal, c.depth) >= minClear) {
                        c.destination = {x, y};
                        return;
                    }
                }
                float safeX = clamp(width * .45f, margin, width - margin);
                float safeY = std::max(surfaceCeiling(safeX) + 60.f, surfaceFloor(safeX, c.depth) - 120.f);
                c.destination = {safeX, safeY};
            };
            c.rest -= dt;
            if (!c.swimming && (c.rest <= 0 || c.fear > .15f)) {
                c.swimming = true;
                c.locomotionClock = 0;
                pickShrimpDest({});
            }
            if (c.swimming) {
                c.locomotionClock += dt;
                bool blocked = c.locomotionClock > 1.8f && length(habitat) > 38.f &&
                               dot(c.destination - c.p, habitat) < 0.f;
                if (blocked || c.locomotionClock > 11.f) {
                    V2 away = length(habitat) > 1.f ? norm(habitat)
                                                    : V2{c.p.x > width * .5f ? -1.f : 1.f, -.5f};
                    pickShrimpDest(away);
                    c.locomotionClock = 0;
                }
            }
            V2 d = c.destination - c.p;
            float dist = length(d);
            if (c.swimming && dist < 28 && c.fear < .15f) {
                c.swimming = false;
                c.locomotionClock = 0;
                c.destination = c.p;
                c.rest = 4 + random01(c.id + uint32_t(time)) * 10;
            }
            if (c.swimming) {
                // Ease off the tail strokes on arrival rather than overshooting
                // the target and chasing it back and forth while hovering.
                float u = clamp(c.turnElapsed / c.turnDuration);
                float turning = 4 * u * (1 - u);
                float stroke = clamp(dist / 90);
                float flick = std::pow(std::max(0.f, std::sin(c.phase * 1.7f)), 10) * stroke;
                c.activity = std::max(c.activity, std::max(flick, turning * .35f));
                float cruise = std::min(45.f, dist * .7f) * (1 - .22f * turning);
                // The downward tail flick pushes water beneath the shrimp,
                // giving a subtle upward lift before it settles between strokes.
                float lift = std::sqrt(creatureScale(c));
                force += (norm(d) * cruise - c.v) * 2.4f + norm(d) * (flick * 65) +
                         V2{0, (stroke * 31 - flick * 260) * lift} + escape * 160;
            } else
                force += (c.destination - c.p) * 1.4f - c.v * 2 + V2{std::sin(c.phase * .2f) * 3, 0};
            c.energy -= dt * .023f;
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
        } else {
            float drag = c.species == Species::Medusa ? .34f : .25f;
            c.v *= std::exp(-dt * drag);
        }
        c.v = limit(c.v, c.species == Species::Hunter   ? 140.f
                         : c.species == Species::Shoal  ? 145.f
                         : c.species == Species::Medusa ? 78.f
                         : c.species == Species::Shrimp ? 115.f
                                                        : 90.f);
        c.p += c.v * dt;
        constrain(c);
        if (c.species == Species::Shrimp) {
            float speed = length(c.v);
            if (c.swimming && speed > 6) {
                bool left = c.facingLeft;
                if (std::abs(c.v.x) > std::max(5.f, speed * .2f))
                    left = c.v.x < 0;
                if (left != c.facingLeft) {
                    c.facingLeft = left;
                    c.turnStartYaw = c.bodyYaw;
                    c.turnElapsed = 0;
                }
                // Stay upright: mirror horizontal reversals, and only pitch
                // gently while travelling. Small hovering drift never turns us.
                float pitch = std::atan2(c.v.y * (left ? -1.f : 1.f), std::abs(c.v.x) + 18);
                pitch = clamp(pitch, -.65f, .65f);
                float rate = std::min(.9f, speed / std::max(25.f, bodyRadius(c) * 2));
                float turn = clamp((pitch - c.bodyPitch) * 2.5f, -rate, rate);
                c.angularVelocity = mix(c.angularVelocity, turn, 1 - std::exp(-dt * 4));
                c.angularVelocity = clamp(c.angularVelocity, -rate, rate);
                c.bodyPitch = clamp(c.bodyPitch + c.angularVelocity * dt, -.65f, .65f);
                c.angle = c.bodyPitch + (left ? pi : 0);
            } else
                c.angularVelocity = 0;
            // Complete a turn even if the shrimp settles partway through it.
            // Quintic easing starts and ends with zero angular velocity.
            c.turnElapsed = std::min(c.turnDuration, c.turnElapsed + dt);
            float u = c.turnElapsed / c.turnDuration;
            float ease = u * u * u * (10 + u * (-15 + 6 * u));
            float span = (c.facingLeft ? pi : 0) - c.turnStartYaw;
            c.bodyYaw = c.turnStartYaw + span * ease;
            c.yawVelocity = span * 30 * u * u * (1 - u) * (1 - u) / c.turnDuration;
        } else if (c.species == Species::Hunter) {
            // Heading is steered smoothly by the hunter's hydrodynamic turn controller above.
        } else if (c.species != Species::Medusa && length(c.v) > 3) {
            float desired = std::atan2(c.v.y, c.v.x);
            float delta = std::remainder(desired - c.angle, 2 * pi);
            c.angle += clamp(delta, -dt * (c.species == Species::Shoal ? 22.f : 6.f),
                             dt * (c.species == Species::Shoal ? 22.f : 6.f));
            if (c.species == Species::Shoal) {
                // Mirror a reversal instead of rotating the body through a
                // half-circle. A dead band prevents flicker while slowing down.
                bool left = c.facingLeft;
                if (std::abs(c.v.x) > std::max(4.f, length(c.v) * .15f))
                    left = c.v.x < 0;
                if (left != c.facingLeft) {
                    c.facingLeft = left;
                    c.bodyPitch = -c.bodyPitch;
                }
                float pitch = std::atan2(c.v.y * (left ? -1.f : 1.f), std::abs(c.v.x) + 12);
                c.bodyPitch = mix(c.bodyPitch, pitch, 1 - std::exp(-dt * 8));
            }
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
    resolveBodies();
    for (auto &c : creatures)
        if (c.cooldown <= 0) {
            c.trail[0] = c.p;
            float segment = (c.species == Species::Ribbon ? 3.5f : 2.f) * creatureScale(c);
            for (size_t k = 1; k < c.trail.size(); k++) {
                V2 d = c.trail[k] - c.trail[k - 1];
                float l = length(d);
                if (l > segment)
                    c.trail[k] = c.trail[k - 1] + d * (segment / l);
            }
        }
    std::vector<size_t> medusae;
    for (size_t i = 0; i < creatures.size(); i++)
        if (creatures[i].species == Species::Medusa && creatures[i].cooldown <= 0)
            medusae.push_back(i);
    parallelFor(medusae.size(), 1, [&](size_t begin, size_t end) {
        for (size_t i = begin; i < end; i++)
            updateFilaments(creatures[medusae[i]], dt);
    });
    updateStats();
}
void Simulation::updateFilaments(Creature &c, float dt, bool initialize) {
    constexpr int count = 11;
    if (c.filaments.size() != count)
        initialize = true;
    if (!initialize &&
        length(c.filaments.front().position[0] - medusaRimPoint(c, 0)) > 130 * creatureScale(c))
        initialize = true;
    if (initialize) {
        c.filaments.resize(count);
        for (int j = 0; j < count; j++) {
            auto &arm = c.filaments[j];
            arm.length = (55 + 85 * random01(c.id * 31 + j)) * creatureScale(c);
            V2 root = medusaRimPoint(c, j / float(count - 1));
            for (size_t k = 0; k < arm.position.size(); k++) {
                float f = k / float(arm.position.size() - 1);
                arm.position[k] = root + V2{std::sin(f * 4 + j) * f * 4 * creatureScale(c), f * arm.length};
                arm.previous[k] = arm.position[k];
            }
        }
        return;
    }
    for (int j = 0; j < count; j++) {
        auto &arm = c.filaments[j];
        V2 root = medusaRimPoint(c, j / float(count - 1));
        float restLength = arm.length / (arm.position.size() - 1);
        for (size_t k = 1; k < arm.position.size(); k++) {
            V2 position = arm.position[k], velocity = (position - arm.previous[k]) / dt;
            float f = k / float(arm.position.size() - 1);
            V2 fluid = current(position) +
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
            // Soft oral-arm attachment: the first joints leave the underside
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
void Simulation::updateStats() {
    stats.counts.fill(0);
    stats.food = 0;
    stats.meanEnergy = 0;
    int n = 0;
    for (auto &c : creatures)
        if (c.cooldown <= 0) {
            stats.counts[int(c.species)]++;
            stats.meanEnergy += c.energy;
            n++;
        }
    if (n)
        stats.meanEnergy /= n;
    for (auto &c : field)
        stats.food += c.food;
    stats.food /= field.size();
}
} // namespace tank
