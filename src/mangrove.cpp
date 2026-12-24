#include "scene.hpp"

namespace tank {
float Simulation::mangroveBed(float x, float depth) const {
    float bank = 2.f * (x / width - .53f);
    return 705.f + depth * 374.f - 122.f * bank * bank + 18.f * std::sin(x * worldW / width * .013f);
}
namespace {
MangroveLeaf newLeaf(uint32_t key, float width, float y) {
    V2 p{width * (.06f + .88f * random01(key)), y};
    float phase = 2.f * pi * random01(key + 1);
    return {p, phase, .32f + .67f * random01(key + 2), 0.f, key, p, phase, false};
}
} // namespace

void Simulation::seedRoots() {
    uint32_t key = hash(seed ^ 0xa15c3u);
    auto rnd = [&] { return random01(++key); };
    // Work in a fixed aspect for branching, then project to the window.
    // Resizing preserves the fork chosen by each sheltering juvenile.
    float scale = width / worldW;
    auto span = [scale](V2 v) { return length({v.x / scale, v.y}); };
    // The first control follows the limb outwards. The second turns down
    // towards the mud. A small crooked centreline survives at every fork.
    auto grow = [&](auto &self, V2 start, V2 shoulder, V2 end, float radius, float depth, int order,
                    bool grounded) -> void {
        V2 elbow = {end.x + (rnd() - .5f) * 155.f * scale, mix(start.y, end.y, .51f + .22f * rnd())};
        float phase = 6.28f * rnd(), sway = std::min(27.f, span(end - start) * .046f);
        int steps = std::clamp(int(span(end - start) / 13), 10, 90);
        PropRoot limb{{}, depth, grounded};
        for (int i = 0; i <= steps; ++i) {
            float u = float(i) / steps, v = 1.f - u;
            V2 p = start * (v * v * v) + shoulder * (3 * u * v * v) + elbow * (3 * u * u * v) +
                   end * (u * u * u);
            float bend = std::sin(10 * u + phase) + .34f * std::sin(23 * u - phase) +
                         .13f * std::sin(44 * u + phase) + .08f * (rnd() - .5f);
            p.x += 4 * u * v * sway * bend * scale;
            p.y += 4 * u * v * sway * .48f * std::cos(13 * u - phase);
            float taper = grounded ? .22f + .78f * v * v + .13f * std::pow(u, 10.f) : .025f + .975f * v;
            float r = radius * taper * (1.f + .084f * bend + .07f * (rnd() - .5f));
            limb.nodes.push_back({p, r});
            if (depth >= .8f && r > 3 && i % 4 == 0 && p.y > 215 && p.y < floor(p.x) - 100 &&
                p.x > .11f * width && p.x < .89f * width)
                refuges.push_back(p);
        }
        if (order) {
            int count = order == 2 ? 5 : 2;
            for (int i = 0; i < count; ++i) {
                float u = .14f + .62f * (i + rnd()) / count;
                auto fork = limb.nodes[int(steps * u)];
                float sign = rnd() < .5f ? -1.f : 1.f;
                float reach = sign * (.07f + .23f * rnd()) * width * (order == 2 ? 1.f : .41f);
                bool planted = rnd() > (order == 2 ? .18f : .53f);
                float x = fork.p.x + reach;
                if (depth > .32f) {
                    float edge = (depth > .9f ? .32f : .43f) * width;
                    x = start.x < width * .5f ? std::min(x, edge) : std::max(x, width - edge);
                }
                float y = mangroveBed(x, depth) + 44.f * (rnd() - .5f);
                if (y < fork.p.y + 50.f)
                    continue;
                if (!planted)
                    y = mix(fork.p.y, y, .21f + .66f * rnd());
                V2 arm{mix(fork.p.x, x, .72f), fork.p.y + (rnd() - .36f) * .42f * (y - fork.p.y)};
                float r = fork.radius * (planted ? .43f + .36f * rnd() : .14f + .14f * rnd());
                self(self, fork.p, arm, {x, y}, r, depth, planted && r > 5.f ? order - 1 : 0, planted);
            }
        }
        roots.push_back(std::move(limb));
    };
    // Hazy stands on the far bank behind two closer, asymmetric arcades.
    constexpr int distant = 16;
    for (int i = 0; i < distant; ++i) {
        float x = (i + rnd()) * width / distant, d = .04f + .22f * rnd();
        float dx = (rnd() - .5f) * width * .32f;
        grow(grow, {x, -60}, {x + dx, 110}, {x + .5f * dx, mangroveBed(x, d)}, 9 + 22 * rnd(), d, 1, true);
    }
    auto tree = [&](float top, float arch, float y, float foot, float r, float d) {
        float x = width * (foot + .043f * (rnd() - .5f));
        grow(grow, {width * top, -110}, {width * arch, y}, {x, mangroveBed(x, d)}, r, d, 2, true);
    };
    tree(.05f, .53f, 85, .32f, 39, .35f);
    tree(.85f, .51f, 58, .68f, 44, .38f);
    tree(.28f, .14f, 205, .08f, 52, .50f);
    tree(1.07f, .56f, 110, .76f, 56, .56f);
    tree(-.10f, .37f, 260, .21f, 74, .81f);
    tree(.72f, .94f, 290, .86f, 69, .84f);
    tree(.19f, .01f, 295, .045f, 91, .96f);
    tree(1.05f, .77f, 100, .97f, 114, .99f);

    // Low, arching braces subdivide the gaps between the tall props.
    size_t count = roots.size();
    for (size_t i = 0; i < count; ++i) {
        float depth = roots[i].depth;
        if (depth < .34f || !roots[i].grounded || roots[i].nodes.front().radius < 17.f)
            continue;
        for (int j = 0; j < 4; ++j) {
            const auto &nodes = roots[i].nodes;
            auto fork = nodes[size_t((.42f + .45f * rnd()) * (nodes.size() - 1))];
            float sign = (fork.p.x < width * .5f ? 1.f : -1.f) * (j == 0 ? -1.f : 1.f);
            float x = fork.p.x + sign * (.049f + .19f * rnd()) * width;
            float y = mangroveBed(x, depth) + 30.f * (rnd() - .5f);
            if (y < fork.p.y + 65.f || std::abs(x / width - .5f) < .11f)
                continue;
            V2 shoulder{mix(fork.p.x, x, .82f), fork.p.y - 67.f * rnd()};
            float r = fork.radius * (.18f + .44f * rnd());
            grow(grow, fork.p, shoulder, {x, y}, r, depth, r > 5.f ? 1 : 0, true);
        }
    }
    for (auto &limb : roots)
        for (auto &node : limb.nodes)
            node.radius *= clamp(std::sqrt(scale), .53f, 1.35f);
}

static void configureNurseryPass(NurseryVisitor &f, uint32_t key, float wait, bool initial) {
    f = {key, wait};
    if (initial) {
        // First visit crosses the mid-channel with an inquisitive turn so fry react early.
        f.style = 2;
        f.entryDepth = f.exitDepth = f.depth = .46f + .10f * random01(key + 13u);
        f.focusX = .43f + .085f * random01(key + 5u);
        return;
    }
    // Mix four genuinely distinct behaviours:
    //   0: distant background ghost cruising far behind the mid roots (0.07..0.22)
    //   1: diagonal depth crossing (far -> mid or mid -> far) with no center stall
    //   2: off-center stalk & bank (left, right, or center) investigating fry
    //   3: brisk, unhurried patrol straight across at varied altitude & depth
    float pick = random01(key + 17u);
    f.style = pick < .32f ? 0 : pick < .58f ? 1 : pick < .80f ? 2 : 3;
    float u = random01(key + 13u);
    float v = random01(key + 19u);
    if (f.style == 0) {
        f.entryDepth = .07f + .14f * u;
        f.exitDepth = clamp(f.entryDepth + (v - .5f) * .08f, .06f, .24f);
        f.focusX = .25f + .50f * random01(key + 5u);
    } else if (f.style == 1) {
        bool inward = (key & 2u) != 0u;
        float farD = .09f + .13f * u;
        float midD = .44f + .24f * v;
        f.entryDepth = inward ? farD : midD;
        f.exitDepth = inward ? midD : farD;
        f.focusX = .28f + .44f * random01(key + 5u);
    } else if (f.style == 2) {
        f.entryDepth = .32f + .36f * u;
        f.exitDepth = clamp(f.entryDepth + (v - .5f) * .18f, .22f, .70f);
        // Spread pauses across left third, right third, and mid-channel instead of always dead center.
        unsigned zone = (key / 5u) % 3u;
        float zU = random01(key + 5u);
        f.focusX = zone == 0u ? (.22f + .14f * zU) : zone == 1u ? (.62f + .14f * zU) : (.39f + .16f * zU);
    } else {
        f.entryDepth = .14f + .54f * u;
        f.exitDepth = clamp(f.entryDepth + (v - .5f) * .14f, .10f, .70f);
        f.focusX = .30f + .40f * random01(key + 5u);
    }
    f.depth = f.entryDepth;
}

void Simulation::resetNursery() {
    leaves.clear();
    nurseryVisitor = {};
    prevNurseryVisitor = {};
    if (biome != 7)
        return;
    for (int i = 0; i < 13; ++i)
        leaves.push_back(newLeaf(hash(seed * 577u + i), width, i * 72.f));
    uint32_t key = hash(aiSeed() + 371u);
    configureNurseryPass(nurseryVisitor, key, -6.f - 7.f * random01(key), true);
}

V2 Simulation::nurseryVisitorPosition(const NurseryVisitor &f) const {
    return {mix(-f.margin, width + f.margin, f.facing() > 0 ? f.progress : 1.f - f.progress), f.y};
}

V2 Simulation::nurseryVisitorPosition() const {
    return nurseryVisitorPosition(nurseryVisitor);
}

NurseryVisitor Simulation::nurseryVisitorPose(float fraction) const {
    NurseryVisitor pose = nurseryVisitor;
    if (fraction >= 1.f || prevNurseryVisitor.key != pose.key || !prevNurseryVisitor.passing() ||
        prevNurseryVisitor.speed <= 0.f)
        return pose;
    const auto &old = prevNurseryVisitor;
    pose.progress = mix(old.progress, pose.progress, fraction);
    pose.y = mix(old.y, pose.y, fraction);
    pose.depth = mix(old.depth, pose.depth, fraction);
    pose.drive = mix(old.drive, pose.drive, fraction);
    pose.phase = old.phase + std::remainder(pose.phase - old.phase, 2.f * pi) * fraction;
    pose.yaw = mix(old.yaw, pose.yaw, fraction);
    pose.pitch = mix(old.pitch, pose.pitch, fraction);
    pose.bank = mix(old.bank, pose.bank, fraction);
    return pose;
}

float NurseryVisitor::tailOffset() const {
    // Integrate the same tangents as the rendered spine in the fish's own
    // frame. Steering and perspective changes don't generate thrust.
    float lateral = 0.f;
    for (int s = pivot; s < tail; s += spineStep)
        lateral -= spineStep * std::sin(bend(float(s)));
    return lateral * bodyScale;
}

void Simulation::swimVisitor(float dt) {
    prevNurseryVisitor = nurseryVisitor;
    auto &f = nurseryVisitor;
    f.age += dt;
    if (!f.passing())
        return;
    if (f.speed == 0.f) {
        // Intercept near the shoal for stalking passes, or pick independent
        // high/mid/low swimming lanes for distant ghosts and steady patrols.
        float bedLimit = mangroveBed(width * .5f, f.depth) - 105.f;
        float maxY = std::max(320.f, std::min(635.f, bedLimit));
        if (f.style == 2) {
            float sum = 0, weight = 0;
            for (const auto &c : creatures) {
                if (c.species != Species::Shoal || c.cooldown > 0)
                    continue;
                float w = 1.f - std::abs(c.p.x / width - .5f);
                sum += c.p.y * w;
                weight += w;
            }
            f.targetY = clamp(weight > 0 ? sum / weight : 500.f, 300.f, maxY);
            float offset = 85.f + 95.f * random01(f.key + 7);
            f.y = clamp(f.targetY + (random01(f.key + 6) < .5f ? -offset : offset), 220.f, maxY);
            f.speed = 88.f;
            f.drive = .65f;
        } else {
            f.y = mix(245.f, maxY, random01(f.key + 6));
            f.targetY = mix(255.f, maxY, random01(f.key + 7));
            f.speed = f.style == 0 ? (64.f + 22.f * random01(f.key + 8))
                                   : f.style == 3 ? (92.f + 28.f * random01(f.key + 8))
                                                  : (78.f + 24.f * random01(f.key + 8));
            f.drive = f.style == 0 ? .42f : .58f;
        }
        f.phase = 2.f * pi * random01(f.key + 1);
    }
    auto smooth = [](float x) {
        x = clamp(x);
        return x * x * (3 - 2 * x);
    };
    float q = f.progress - f.focusX;
    float exit = smooth((q - .015f) / .105f);
    float burst = .5f + .5f * std::sin(1.48f * f.age + .64f * std::sin(f.age * .82f) + f.key % 17);
    float effort = .45f;
    float wantYaw = 0.f;
    if (f.style == 0) {
        // Distant background ghost: unhurried, steady cruise far among the hazy roots.
        effort = (.28f + .32f * smooth(burst * 1.45f)) * (.88f + .24f * random01(f.key + 9));
        float weave = .18f * std::sin(f.progress * 2.f * pi + random01(f.key + 11) * 6.28f);
        wantYaw = clamp((f.exitDepth - f.depth) * 1.6f + weave, -.26f, .26f);
    } else if (f.style == 1) {
        // Diagonal depth crossing: smoothly angles from far roots to mid-channel or back out.
        effort = (.34f + .44f * smooth(burst * 1.5f)) * (.88f + .26f * smooth(f.progress * 1.3f));
        float depthGoal = mix(f.entryDepth, f.exitDepth, smooth((f.progress - .08f) / .82f));
        float arc = .24f * std::sin(f.progress * pi * 1.5f + (f.key & 4u ? 0.f : pi));
        wantYaw = clamp((depthGoal - f.depth) * 2.8f + arc, -.68f, .68f);
    } else if (f.style == 2) {
        // Off-center or channel stalk: glides down slow to eye a patch of fry, then kicks away.
        effort = .12f + .60f * (1.f - smooth((q + .225f) / .12f)) +
                 exit * (.76f - .26f * smooth((q - .17f) / .10f));
        effort *= .64f + .36f * smooth(burst * 1.55f);
        float kick = (q + .072f) / .031f;
        effort += .52f * std::exp(-kick * kick);
        float yaw = .60f * smooth((q + .23f) / .20f) - 1.06f * smooth((q + .035f) / .16f) +
                    .41f * smooth((q - .18f) / .18f);
        float sign = (f.key & 8u) ? -1.f : 1.f;
        wantYaw = yaw * sign * (.76f + .48f * random01(f.key + 10));
    } else {
        // Brisk patrol: purposeful burst-and-glide crossing with no center pause.
        effort = .42f + .46f * smooth(burst * 1.6f);
        float depthGoal = mix(f.entryDepth, f.exitDepth, f.progress);
        float weave = .22f * std::sin(f.progress * 2.4f * pi + random01(f.key + 11) * 6.28f);
        wantYaw = clamp((depthGoal - f.depth) * 2.0f + weave, -.38f, .38f);
    }
    float previous = f.tailOffset();
    f.drive = mix(f.drive, effort, 1.f - std::exp(-dt * 3.2f));
    f.phase += 2 * pi * dt * (.36f + 1.04f * f.drive);
    // Each sweep pushes hardest as the tail crosses the centreline.
    // At reversal only momentum carries the fish against quadratic drag.
    float sweep = (f.tailOffset() - previous) / dt;
    f.thrust = .0041f * sweep * sweep;
    f.speed += (f.thrust - .0033f * f.speed * f.speed) * dt;

    float lastYaw = f.yaw;
    f.yaw = mix(f.yaw, wantYaw, 1.f - std::exp(-dt * 3.4f));
    f.bank = mix(f.bank, clamp((f.yaw - lastYaw) / dt * .27f, -.31f, .31f), 1.f - std::exp(-dt * 4.f));
    float bedFloor = mangroveBed(nurseryVisitorPosition().x, f.depth) - 90.f;
    float maxY = std::max(320.f, bedFloor);
    float exitY = std::min(270.f + 330.f * random01(f.key + 4), maxY);
    float gentleWave = f.style != 2 ? 32.f * std::sin(f.progress * 2.f * pi + random01(f.key + 15) * 6.28f) : 0.f;
    float target = clamp(mix(f.targetY, exitY, f.style == 2 ? exit : smooth(f.progress)) + gentleWave, 225.f, maxY);
    float distance = width + 2 * f.margin;
    float pitchSpan = f.style == 2 ? std::max(160.f, std::abs(q) * distance * .76f) : 340.f;
    float pitch = clamp((target - f.y) / pitchSpan, -.39f, .39f);
    f.pitch = mix(f.pitch, pitch, 1.f - std::exp(-dt * 2.8f));
    V2 flow = current(nurseryVisitorPosition());
    // Distant passes stay far behind the mid roots; closer passes still remain behind the foreground arcades.
    float minD = .06f;
    float maxD = f.style == 0 ? .24f : .72f;
    f.depth = clamp(f.depth + dt * f.speed * std::sin(f.yaw) / std::max(870.f, width * .47f), minD, maxD);
    f.y += dt * (f.speed * std::sin(f.pitch) + .29f * flow.y);
    float forward = f.speed * std::cos(f.pitch) * std::cos(f.yaw);
    f.progress += dt * (forward + .32f * flow.x * f.facing()) / distance;
    if (f.progress >= 1.f) {
        uint32_t key = hash(f.key + 1);
        configureNurseryPass(f, key, -14.f - 22.f * random01(key), false);
    }
}

void Simulation::updateNursery(float dt) {
    swimVisitor(dt);
    for (auto &leaf : leaves) {
        leaf.prevP = leaf.p;
        leaf.prevPhase = leaf.phase;
        leaf.hasPrev = true;
        float bottom = mangroveBed(leaf.p.x, leaf.depth);
        if (leaf.p.y >= bottom || leaf.settled > 0) {
            leaf.p.y = bottom;
            leaf.settled += dt;
            if (leaf.settled > 8.f)
                leaf = newLeaf(hash(leaf.key + 17), width, -50.f);
            continue;
        }
        leaf.phase += dt * (.85f + .75f * random01(leaf.key + 5));
        float speed = 12.f + 13.f * random01(leaf.key + 4);
        V2 drift = current(leaf.p) * .51f;
        drift.x += 29.f * std::cos(leaf.phase);
        drift.y += speed + 7.f * std::cos(leaf.phase * 2.f);
        leaf.p += drift * dt;
        if (leaf.p.x < -55 || leaf.p.x > width + 55)
            leaf = newLeaf(hash(leaf.key + 17), width, -50.f);
    }
}

V2 Simulation::nurserySteering(Creature &c, V2 force, float boldness, float dt) const {
    const auto &fish = nurseryVisitor;
    bool close = false;
    V2 away{};
    if (fish.passing() && !refuges.empty()) {
        // Measure proximity to the body in three dimensions. A fish swimming
        // past in another layer of water is less threatening than a near miss.
        V2 delta = c.p - nurseryVisitorPosition();
        float dz = (c.depth - fish.depth) * 460.f;
        float cp = std::cos(fish.pitch), forwardZ = cp * std::sin(fish.yaw);
        V2 forward{fish.facing() * cp * std::cos(fish.yaw), std::sin(fish.pitch)};
        float along = dot(delta, forward) + dz * forwardZ;
        float nearest = clamp(along, (fish.pivot - fish.tail) * fish.scale(), fish.pivot * fish.scale());
        V2 gap = delta - forward * nearest;
        dz -= forwardZ * nearest;
        // More wary fry break earlier. The wake behind the tail is safer.
        float range = mix(196.f, 146.f, boldness) * mix(.62f, 1.f, clamp(1.f + along / 105.f));
        if (c.hideTime > 0)
            range += 22.f;
        close = dot(gap, gap) + dz * dz < range * range;
        if (close && c.hideTime <= 0)
            away = norm(gap + delta * .25f);
    }
    if (!close && !refuges.empty()) {
        // User-added Mangrove Snook also startle nearby fry into the root cover.
        for (const auto &sn : creatures) {
            if (sn.species != Species::Snook || sn.cooldown > 0)
                continue;
            V2 delta = c.p - sn.p;
            float dz = (c.depth - sn.depth) * 460.f;
            float range = mix(190.f, 138.f, boldness) * clamp(creatureScale(sn), .7f, 1.5f);
            if (dot(delta, delta) + dz * dz < range * range) {
                close = true;
                if (c.hideTime <= 0)
                    away = norm(delta);
                break;
            }
        }
    }
    if (close && c.hideTime <= 0) {
        // Commit to one fork while startled, favouring an escape route
        // that doesn't take the juvenile back across the visitor's path.
        float best = 1e9f;
        uint32_t key = hash(c.id + fish.key);
        for (V2 site : refuges) {
            V2 d = site - c.p;
            float cost = length(d) - 105.f * dot(away, norm(d)) + 120.f * random01(++key);
            if (cost < best) {
                best = cost;
                c.destination = site;
            }
        }
        c.fear = 1.f;
    }
    // Each fish starts to relax as soon as its own patch of water is safe.
    // Leave the normal feeding target and schooling decisions intact.
    if (close)
        c.hideTime = mix(1.25f, .62f, boldness) + .19f * random01(c.id + fish.key);
    if (c.hideTime > 0) {
        if (!close)
            c.hideTime = std::max(0.f, c.hideTime - dt);
        float weight = clamp(c.hideTime / .62f);
        weight *= weight * (3.f - 2.f * weight);
        // Fade this alarm without cutting short a tap or a separate predator scare.
        if (c.evasionMemory <= 0)
            c.fear = std::min(c.fear, weight);
        V2 goal = c.destination - c.p;
        float dart = clamp(length(goal) / 95.f);
        c.fear = std::max(c.fear, weight * (.28f + .7f * dart));
        c.swimDrive = mix(c.swimDrive, .17f + .82f * dart, weight * clamp(16.f * dt));
        V2 velocity = limit(goal * 3.f, 135.f + 10.f * random01(c.id));
        return mix(force, limit((velocity - c.v) * 10.f, 760.f), weight);
    }
    // A portion of the nursery grazes the root fringe between excursions.
    if (c.id % 3 == 0 && c.feedingMemory <= 0 && c.fear < .1f) {
        float x = (c.id % 2 ? .26f : .74f) * width;
        force += limit(V2{x - c.p.x, 570.f - c.p.y} * .16f, 40.f);
    }
    return force;
}

void Scene::propRoot(const PropRoot &root) {
    float d = root.depth;
    float opacity = d < .3f ? .03f + .69f * d : clamp(.32f + (d - .34f) * 3.6f);
    auto &nodes = root.nodes;
    Color shadow{.0003f, .0006f, .0003f, .78f * opacity};
    if (root.grounded) {
        auto foot = nodes.back();
        float r = foot.radius;
        disc(foot.p, r * 4 + 12, 5 + r * .78f, shadow, shadow.alpha(0), -.1f, 14);
        disc(foot.p, r * 1.9f, r * .47f, shadow, shadow.alpha(0), 0, 12);
    }
    // U crosses the bark, V measures distance along the root. Keep the
    // illuminated side facing the opening even where a branch doubles back.
    Vertex a{}, b{};
    float arc = 60.f;
    for (size_t i = 0; i < nodes.size(); ++i) {
        auto node = nodes[i];
        auto prev = nodes[i ? i - 1 : i].p;
        auto next = nodes[std::min(i + 1, nodes.size() - 1)].p;
        arc += length(node.p - prev);
        V2 tangent = norm(next - prev), n{-tangent.y, tangent.x};
        V2 sun = norm(V2{sim->width * .59f, -250.f} - node.p);
        float backlight = dot(n, sun);
        float ambient = mix(1.f, .10f, clamp((d - .52f) * 2.2f));
        float toe = root.grounded ? clamp((nodes.back().p.y - node.p.y) / 95.f, .18f, 1.f) : 1.f;
        // Keep root trunks solid opaque; distance haze is applied in the shader
        // so distant roots cleanly occlude each other and passing fish behind them.
        float alpha = 1.f;
        if (root.grounded)
            alpha *= clamp((nodes.back().p.y - node.p.y) / (8.f + node.radius * .38f), .12f, 1.f);
        if (nodes.front().p.y > 0 && opacity < 1.f)
            alpha *= clamp((arc - 60.f) / 38.f);
        auto edge = [&](float side) {
            V2 p = cam->screen(node.p + n * (node.radius * side));
            float lit = std::max(0.f, side * backlight);
            Color c = mix(Color{.003f, .005f, .0026f}, Color{.049f, .033f, .009f}, lit);
            c = c * (ambient * toe);
            return Vertex{p.x, p.y, 2.f + .4f * side, arc, c.r, c.g, c.b, alpha};
        };
        auto l = edge(-1), r = edge(1);
        if (i)
            mesh.vertices.insert(mesh.vertices.end(), {a, b, l, l, b, r});
        a = l;
        b = r;
    }
    if (root.grounded && nodes.back().radius > 3.f) {
        auto foot = nodes.back();
        // A broken rim of silt hides the ends of the roots.
        for (int i = 0; i < 21; ++i) {
            uint32_t h = hash(i * 577u + uint32_t(foot.p.y * 139.f));
            V2 p = foot.p + V2{(random01(h) - .5f) * foot.radius * 3.f, random01(h + 1) * 8.f - 5.f};
            float r = 1.f + random01(h + 2) * 4.f;
            Color grit = mix(shadow, Color{.011f, .006f, .002f, opacity}, random01(h + 3));
            disc(p, r * 1.6f, r * .62f, grit, shadow.alpha(.15f * opacity), .2f, 6);
        }
    }
}

void Scene::mangroveLeaf(const MangroveLeaf &leaf, float size, float rest, float opacity) {
    V2 base = leaf.hasPrev && tickFraction < 1.f ? mix(leaf.prevP, leaf.p, tickFraction) : leaf.p;
    float phase = leaf.hasPrev && tickFraction < 1.f ? mix(leaf.prevPhase, leaf.phase, tickFraction) : leaf.phase;
    float turn = .5f + .5f * std::cos(phase);
    float angle = mix(1.37f + .84f * std::sin(phase) + .39f * std::sin(phase * .5f),
                      (random01(leaf.key + 9) - .5f) * 1.15f, rest);
    V2 axis = rotate({size, 0}, angle);
    V2 cross{-axis.y, axis.x};
    float fold = mix(.14f + .86f * std::abs(std::sin(phase + .4f)), .52f, rest);
    Color blade = mix(Color{.15f, .026f, .003f}, Color{.61f, .36f, .022f}, random01(leaf.key + 3));
    blade = blade * mix(.23f + .84f * turn, .018f + .115f * random01(leaf.key + 5), rest);
    auto point = [&](float t, float side) {
        float span = std::pow(std::max(0.f, std::sin(t * pi)), .78f) * .41f * (.85f + .36f * t);
        V2 p = base + axis * (2 * t - 1) +
               cross * (side * span * fold + .19f * std::sin(pi * t) * std::cos(phase));
        V2 s = cam->screen(p);
        return Vertex{s.x, s.y, 2.f + .4f * side, -2.f - t, blade.r, blade.g, blade.b, opacity};
    };
    line(base - axis, base - axis * 1.34f + cross * .06f, size * .039f, (blade * .52f).alpha(opacity));
    auto a = point(0, -1), b = point(0, 1);
    for (int i = 1; i <= 10; ++i) {
        auto l = point(i * .1f, -1), r = point(i * .1f, 1);
        mesh.vertices.insert(mesh.vertices.end(), {a, b, l, l, b, r});
        a = l;
        b = r;
    }
}

void Scene::leafLitter() {
    for (int i = 0; i < int(sim->width * .23f); ++i) {
        uint32_t h = hash(i * 137u + sim->seed);
        float x = random01(h) * sim->width, d = random01(h + 1);
        V2 p{x, sim->mangroveBed(x, d) + 130.f * d};
        float size = (4 + 25 * d) * (.32f + .75f * random01(h + 2));
        float a = clamp(d * 1.8f);
        Color dark{.0006f, .0006f, .0002f, .89f * a};
        disc(p + V2{1.f, 2.f}, size * 1.4f, size * .55f, dark, dark.alpha(0), 0, 9);
        if (i % 3) {
            mangroveLeaf({p, random01(h + 4) * 6.28f, d, 0, h}, size, 1, a);
        } else {
            V2 v = rotate({size * 1.7f, 0}, (random01(h + 6) - .5f) * 1.2f);
            line(p - v, p + v, size * .13f, dark);
            line(p, p + rotate(v, -.43f), size * .07f, dark);
        }
    }
}

} // namespace tank
