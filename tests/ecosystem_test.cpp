#include "audio.hpp"
#include "whale_mesh.hpp"
#include "scene.hpp"
#include "storage.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace tank;
static void require(bool good, const char *message) {
    if (!good)
        throw std::runtime_error(message);
}
static void testWhaleMesh() {
    auto mesh = WhaleMeshBundle::load("data/whale_fall.mesh");
    require(mesh.pieces.size() == 7 && mesh.indices.size() == 330000, "packed skeleton triangle count");
    for (const auto &piece : mesh.pieces) {
        require(piece.vertexCount && piece.indexCount && piece.vertexCount <= 65535 &&
                    piece.firstVertex + piece.vertexCount <= mesh.vertices.size() &&
                    piece.firstIndex + piece.indexCount <= mesh.indices.size(), "bone mesh ranges");
        for (uint32_t i = 0; i < piece.indexCount; ++i)
            require(mesh.indices[piece.firstIndex + i] < piece.vertexCount, "bone index in range");
    }
    for (const auto &v : mesh.vertices) {
        for (int i = 0; i < 3; ++i)
            require(std::isfinite(v.position[i]) && std::isfinite(v.normal[i]), "finite bone vertex");
        require(v.ao >= 0 && v.ao <= 1 && v.stain >= 0 && v.stain <= 1, "bone material range");
    }
    require(WhaleMeshBundle::load("data/missing.mesh").vertices.empty(), "missing asset is safe");
}

static void testTurtle() {
    Simulation sim(42);
    float wait = sim.turtle.age;
    sim.step(.05f);
    require(wait >= -900 && wait <= -20 && sim.turtle.age == wait, "turtle waits for time in the forest");
    sim.setBiome(5);
    sim.loadGroups({});
    Simulation quiet = sim;
    require(sim.triggerEasterEgg() && !sim.triggerEasterEgg(), "only one turtle at a time");
    Scene scene;
    Camera camera;
    scene.build(quiet, camera, 0, false);
    auto baseline = scene.mesh.vertexCount();
    for (uint32_t side : {0u, 1u}) {
        sim.turtle.key = side;
        sim.turtle.age = 0;
        auto start = sim.turtlePass();
        auto previous = start;
        int distant = 0, middle = 0, approaches = 0;
        for (int i = 1; i <= 200; ++i) {
            sim.turtle.age = sim.turtle.duration * i / 200;
            auto pass = sim.turtlePass();
            float speed = length(pass.p - previous.p) * 200 / sim.turtle.duration;
            require(speed < .5f * pass.reach(), "turtle cruises below half a body length per second");
            distant += pass.depth() < .2f;
            middle += pass.depth() >= .3f;
            approaches += previous.depth() < .3f && pass.depth() >= .3f;
            previous = pass;
        }
        require(distant >= 140 && approaches == 1 && middle > 0 && middle <= 40,
                "turtle spends most of the pass in the distance with one brief approach");
        // Freeze the forest and move just the turtle. No plant should switch
        // from in front of the shell to behind it as the turtle approaches.
        size_t firstVertex = baseline;
        for (float fraction : {.25f, .45f, .475f, .5f, .525f, .55f, .75f}) {
            sim.turtle.age = fraction * sim.turtle.duration;
            if (fraction == .5f)
                require(sim.turtlePass().depth() > .36f, "turtle arcs into midwater in the clearing");
            scene.build(sim, camera, 0, false);
            require(scene.mesh.vertexCount() > baseline + 1000, "turtle skin renders throughout the arc");
            size_t first = scene.mesh.vertices.size();
            for (size_t i = 0; i < scene.mesh.vertices.size(); ++i) {
                const auto &v = scene.mesh.vertices[i];
                if (v.u == 2.f && v.v > 256.f && v.a >= 0) {
                    first = std::min(first, i);
                    require(v.v <= 1024.f, "even the nearer flipper stays behind the midplane");
                }
            }
            require(first < baseline && (firstVertex == baseline || first == firstVertex),
                    "the shell keeps a stable draw order among the kelp");
            firstVertex = first;
        }
        sim.turtle.age = sim.turtle.duration - .01f;
        auto end = sim.turtlePass();
        require(start.depth() < .3f && end.depth() < .3f, "turtle enters and leaves in deep cover");
        require(std::min(start.p.x, end.p.x) < -start.reach() &&
                    std::max(start.p.x, end.p.x) > sim.width + end.reach(),
                "both ends of the crossing are outside the view");
    }
    sim.step(.05f);
    quiet.step(.05f);
    require(sim.turtle.age >= -900 && sim.turtle.age <= -300, "turtle has a five to fifteen minute cooldown");
    sim.turtle.age = -.02f;
    sim.step(.05f);
    quiet.step(.05f);
    require(sim.turtle.passing() && sim.creatures.empty(), "scheduled turtle leaves the roster alone");
    // Compare against the same forest in the same swell, without a visitor.
    float peak = 0, displacement = 0;
    for (int i = 0; i < (sim.turtle.duration + 10) * 20; ++i) {
        sim.step(.05f);
        quiet.step(.05f);
        displacement = 0;
        for (size_t j = 0; j < sim.kelp.size(); ++j) {
            auto &k = sim.kelp[j], &ref = quiet.kelp[j];
            require(length(k.nodes.front() - ref.nodes.front()) == 0, "turtle leaves the holdfast anchored");
            for (int n = 1; n <= Kelp::segments; ++n) {
                require(k.nodes[n].y < k.nodes[n - 1].y &&
                            std::abs(length(k.nodes[n] - k.nodes[n - 1]) - k.height / Kelp::segments) < .001f,
                        "kelp bends without folding or stretching");
                if (k.depth >= .3f)
                    displacement = std::max(displacement, length(k.nodes[n] - ref.nodes[n]));
            }
        }
        peak = std::max(peak, displacement);
    }
    require(peak > 10 && displacement < 1, "stipes yield to the turtle then recover in the swell");
}

static void testSeal() {
    Simulation sim(42);
    float wait = sim.seal.age;
    sim.step(.05f);
    require(wait <= -15 && wait >= -40 && sim.seal.age == wait, "only time in the vault counts");
    sim.setBiome(1);
    sim.loadGroups({});
    Scene scene;
    Camera camera;
    scene.build(sim, camera, 0, false);
    auto quiet = scene.mesh.vertexCount();
    require(sim.triggerEasterEgg() && sim.seal.passing() && !sim.triggerEasterEgg(),
            "the vault shortcut starts a single pass");
    // Measure the rendered body in tank space. A turn towards the glass
    // can look slow in projection even when it carries substantial speed.
    auto centreAt = [&](float age) {
        sim.seal.age = age;
        scene.build(sim, camera, 0, false);
        require(scene.mesh.vertexCount() > quiet + 1000, "seal skin is present through the bank and glide");
        V3 lo{1e5f, 1e5f, 1e5f}, hi{-1e5f, -1e5f, -1e5f};
        for (auto &v : scene.mesh.vertices) {
            if (v.u != 2.f || v.v <= 256.f || v.a < 0)
                continue;
            float z = v.v - 1024.f;
            V2 p = (camera.world({v.x, v.y}) - camera.extent * .5f) / schoolScale(z);
            require(std::isfinite(p.x + p.y + z) && std::isfinite(v.r + v.g + v.b),
                    "seal pose and shading stay finite");
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, z)};
            hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, z)};
        }
        require(length(hi - lo) > 125 && length(hi - lo) < 210, "seal keeps its scale through the turn");
        require(hi.z <= 0.f, "the full seal silhouette stays behind the midplane");
        return (lo + hi) * .5f;
    };
    for (uint32_t direction : {0u, 1u}) {
        sim.seal.key = direction;
        auto bubbleCount = [&] {
            return std::count_if(scene.mesh.vertices.begin(), scene.mesh.vertices.end(), [](const Vertex &v) {
                return v.u == 2.f && v.v == 2.f && v.b > 1.f && v.a > 0.f;
            });
        };
        centreAt(3.f);
        require(bubbleCount() > 30, "both dive directions trail bright, detached bubbles");
        V3 dive = centreAt(3.f), approach = centreAt(7.75f), turn = centreAt(8.25f);
        require(bubbleCount() == 0, "entry bubbles have dispersed before the bank");
        V3 push = centreAt(9.75f), glide = centreAt(10.25f), exit = centreAt(15.f);
        require(dive.z < -350 && glide.z > -130 && exit.z < -180,
                "seal glides from the distant ice into midwater and recedes");
        require(length(glide - push) > 2.f * length(turn - approach), "kicks accelerate out of the turn");
        V3 coast = centreAt(12.f);
        require(length(centreAt(12.5f) - coast) < .8f * length(glide - push),
                "seal loses speed as the flippers trail in the glide");
    }
    sim.seal.age = sim.seal.duration - .01f;
    sim.step(.05f);
    require(sim.seal.age <= -70 && sim.seal.age >= -130, "seal rests for 70 to 130 seconds between dives");
    sim.seal.age = -.02f;
    sim.step(.05f);
    require(sim.seal.passing() && sim.creatures.empty(), "scheduled seal leaves the roster unchanged");
}

static void testShoalModels() {
    Simulation sim(42);
    auto defaults = defaultTankConfig(42);
    require(sim.isDefaultBiomeRoster(0), "initial lantern groups use the default roster");
    auto first = sim.groups[0].id, second = sim.groups[1].id;
    auto before = sim.creatures.front();
    sim.updateGroupFishModel(first, FishModel::Reef);
    sim.updateGroupFishModel(second, FishModel::Sardine);
    sim.updateGroupFishModel(sim.groups[2].id, FishModel::Reef);
    require(!sim.isDefaultBiomeRoster(0) && sim.groups[2].fishModel == FishModel::Lantern,
            "only regular shoals accept a model change");
    require(sim.creatures.front().id == before.id && sim.creatures.front().phase == before.phase &&
                length(sim.creatures.front().p - before.p) == 0 && sim.groups[0].schooling == defaults.groups[0].schooling,
            "changing models preserves the population and swimming pose");
    auto cfg = defaults;
    cfg.groups = sim.groups;
    require(hasTankChanges(cfg, defaults), "model edits mark a tank as changed");
    auto parsed = parseTankConfig(serializeTankConfig(cfg));
    require(parsed && !hasTankChanges(*parsed, cfg), "shoal model choices round trip");
    applyTankConfig(sim, *parsed);
    require(sim.groups == cfg.groups, "tank loading restores mixed models");
    auto legacy = parseTankConfig("group = shoal 12 0 1.0 ripple\ngroup = shoal 12 1 1.0 tight unknown\n");
    require(legacy && legacy->groups.size() == 2 && legacy->groups[0].fishModel == FishModel::Lantern &&
                legacy->groups[1].fishModel == FishModel::Lantern,
            "missing and unknown model keys use lantern fish");

    Scene scene;
    Camera cam;
    for (auto &c : sim.creatures)
        c.age = 75;
    sim.creatures[0].age = 1;
    sim.creatures[1].cooldown = 2;
    scene.build(sim, cam, 0, false);
    int reef = 0, silver = 0, fading = 0;
    for (const auto &f : scene.mesh.shoal) {
        reef += f.model == float(FishModel::Reef);
        silver += f.model == float(FishModel::Sardine);
        fading += f.tint.a == .5f;
    }
    require(reef == sim.groups[0].count - 1 && silver == sim.groups[1].count && fading == 1,
            "instanced fish respect the group model, cooldown and hatch fade");
    size_t total = 0;
    for (auto draw : scene.mesh.draws)
        if (draw.school) {
            require(draw.first == total && !draw.cached, "shoal draws are contiguous instance ranges");
            total += draw.count;
        }
    require(total == scene.mesh.shoal.size(), "all posed fish are drawn once");
    sim.updateGroupFishModel(first, FishModel::Lantern);
    scene.build(sim, cam, 0, false);
    require(scene.mesh.shoal.size() == size_t(silver), "lantern and instanced fish coexist");
    sim.updateGroupFishModel(second, FishModel::Lantern);
    scene.build(sim, cam, 0, false);
    require(scene.mesh.shoal.empty() && sim.isDefaultBiomeRoster(0), "restoring lantern clears instance draws");
}

static void testRipple() {
    // Hold a line of fish in their normal cruising gait for one wave.
    Simulation sim(42);
    sim.loadGroups({{1, Species::Shoal, 12, 0, 1.f, SchoolingProfile::Ripple}});
    sim.currentStrength = 0;
    for (int i = 0; i < 12; ++i) {
        auto &c = sim.creatures[i];
        c.p = {500.f + 56.f * i, 500.f};
        c.v = {45.f, 0};
        c.angle = 0;
        c.gait = FishGait::Forage;
        c.locomotionClock = 12.f;
        c.desiredSpeed = 55.f;
    }
    // The strongest downward stroke should pass from one section to the next.
    std::array<float, 3> peak{};
    std::array<int, 3> arrival{};
    for (int frame = 0; frame < 240; ++frame) {
        sim.step(1.f / 30);
        for (int section = 0; section < 3; ++section) {
            float speed = 0;
            for (int i = 0; i < 3; ++i)
                speed += sim.creatures[3 * section + i + 1].v.y / 3;
            if (speed > peak[section]) {
                peak[section] = speed;
                arrival[section] = frame;
            }
        }
    }
    require(*std::min_element(peak.begin(), peak.end()) > 8.f &&
                arrival[0] + 15 < arrival[1] && arrival[1] + 15 < arrival[2],
            "a travelling ripple reaches successive sections of the shoal");

    sim.reset(42);
    sim.setBiome(silverTide);
    sim.updateGroupCount(1, 2200);
    sim.updateGroupSchooling(1, SchoolingProfile::Ripple);
    bool leftHigh = false, rightHigh = false;
    for (int i = 0; i < 220; ++i) {
        sim.step(.05f);
        if (i % 10 != 9)
            continue;
        float left = 0, right = 0;
        int nl = 0, nr = 0;
        for (const auto &fish : sim.sardines) {
            if (fish.p.x < 0) {
                left += fish.p.y;
                ++nl;
            } else {
                right += fish.p.y;
                ++nr;
            }
        }
        require(nl && nr, "sardines span both sides of the tank");
        float slope = left / nl - right / nr;
        leftHigh |= slope < -90.f;
        rightHigh |= slope > 90.f;
    }
    require(leftHigh && rightHigh, "the crest sweeps across Silver Tide");
}

static void testShark() {
    Simulation sim(42);
    sim.setBiome(silverTide);
    sim.updateGroupCount(1, 2000);
    float wait = -sim.shark.age;
    auto key = sim.shark.key;
    require(wait >= 20 && wait <= 600, "first shark starts partway into its five to ten minute cycle");
    sim.shark.age = -.01f;
    sim.step(.02f);
    require(sim.shark.passing() && !sim.triggerEasterEgg(), "a scheduled pass cannot retrigger");
    sim.shark.age = .5f * sim.shark.duration;
    SharkPass pass(sim.shark);
    sim.sardines.front().p = pass.point(.4f) + V3{0, 60, 0};
    sim.sardines.front().v = {};
    sim.step(1 / 60.f);
    require(sim.sardines.front().alarm > .8f && sim.sardines.front().v.y > 0,
            "sardines flee the path in advance of contact");

    Scene scene;
    Camera camera;
    scene.build(sim, camera, 0, false);
    auto &draws = scene.mesh.draws;
    require(draws.size() >= 3 && draws[0].school && !draws[1].school && draws[2].school &&
                draws[0].count == draws[2].first && draws[0].count + draws[2].count == scene.mesh.school.size(),
            "one shadow between the far and near fish, no lost instances");
    for (auto v : scene.mesh.range(draws[1]))
        require(std::isfinite(v.x) && std::isfinite(v.y) && v.a >= 0 && v.a <= 1, "valid shadow geometry");

    float duration = sim.shark.duration;
    sim.shark.age = duration - .01f;
    sim.step(.02f);
    float interval = duration + .01f - sim.shark.age;
    require(!sim.shark.passing() && sim.shark.key != key && interval >= 300 && interval <= 600,
            "next crossing gets an independent wait");
    scene.build(sim, camera, 0, false);
    require(draws[0].school && draws[0].count == scene.mesh.school.size(), "one school draw between visits");
    require(sim.triggerEasterEgg() && sim.shark.passing() && !sim.triggerEasterEgg(),
            "shortcut starts one crossing");
    sim.setBiome(6);
    require(!sim.shark.passing() && sim.triggerEasterEgg() && sim.visitor.passing(),
            "leaving Silver Tide clears the shark and keeps the Whale Fall shortcut");
}

static void testSilverTide() {
    Simulation sim(42);
    sim.setBiome(silverTide);
    auto count = [&] { return sim.stats.counts[size_t(Species::Sardine)]; };
    require(sim.creatures.empty() && sim.groups.size() == 1 && sim.groups.front().species == Species::Sardine &&
                count() == 9600 && sim.groupMemberCount(1) == count(),
            "Silver Tide has a single, separately instanced school");
    require(!sim.addGroup(Species::Hunter) && !sim.removeGroup(1), "keep the single-species roster");
    auto first = sim.sardines.front().p;
    sim.updateGroupCount(1, 99999);
    require(count() == 16000 && length(sim.sardines.front().p - first) == 0, "grow without reseeding");
    sim.updateGroupCount(1, 2200);
    sim.updateGroupSize(1, 1.15f);
    sim.updateGroupSchooling(1, SchoolingProfile::Tight);
    auto cfg = defaultTankConfig(42, silverTide);
    cfg.groups = sim.groups;
    auto saved = parseTankConfig(serializeTankConfig(cfg));
    require(saved && saved->groups == sim.groups, "sardine group round trip");
    saved->groups.push_back({2, Species::Hunter, 3});
    applyTankConfig(sim, *saved);
    require(sim.creatures.empty() && count() == 2200 && sim.groups.size() == 1, "ignore foreign groups");

    // Resolve the same projected neighbour differently when separated along Z.
    Simulation probe = sim;
    probe.sardines.resize(2);
    probe.sardines[0].p = {};
    probe.sardines[1].p = {10, 0, 0};
    Simulation far = probe;
    far.sardines[1].p.z = 100;
    probe.step(1 / 60.f);
    far.step(1 / 60.f);
    require(probe.sardines[0].v.x < far.sardines[0].v.x, "local separation uses 3D distance");

    auto initialRush = sim.stats.schoolRush;
    auto start = sim.sardines;
    sim.tapGlass({sim.width * .75f, worldH * .5f});
    sim.step(1 / 60.f);
    require(std::any_of(sim.sardines.begin(), sim.sardines.end(), [](auto &f) { return f.alarm > .1f; }),
            "tap reaches the school");
    for (int i = 0; i < 240; ++i)
        sim.step(.05f);
    int changedDepth = 0;
    for (size_t i = 0; i < start.size(); ++i) {
        const auto &f = sim.sardines[i];
        require(length(f.p) < 2300 && length(f.v) <= 541, "school stays bounded");
        changedDepth += std::abs(f.p.z - start[i].p.z) > 100;
    }
    require(length(sim.stats.schoolRush) > 0 && length(sim.stats.schoolRush - initialRush) > .01f,
            "the passing school changes the soundscape");
    require(changedDepth > count() / 2, "swimmers cross depth layers");
    Scene scene;
    Camera cam;
    scene.build(sim, cam, 0, false);
    const auto &instances = scene.mesh.school;
    require(instances.size() > start.size() / 2 &&
                std::is_sorted(instances.begin(), instances.end(),
                               [](auto &a, auto &b) { return a.position.z < b.position.z; }),
            "visible instances are ordered back to front");
    sim.setBiome(0);
    scene.build(sim, cam, 0, false);
    require(length(sim.stats.schoolRush) == 0, "leaving the shoal clears its sound");
    require(instances.empty() && sim.sardines.empty() && !sim.addGroup(Species::Sardine) &&
                sim.isDefaultBiomeRoster(0), "school and instance data stay in the open-water biome");
}

static void testNurseryEncounter() {
    Simulation sim(42);
    sim.setBiome(7);
    auto groups = Simulation::defaultBiomeGroups(7);
    sim.loadGroups(groups);
    auto &visitor = sim.nurseryVisitor;
    visitor.age = 0;
    visitor.progress = .28f;
    visitor.speed = 88.f;
    visitor.y = visitor.targetY = 530.f;
    visitor.depth = .42f;
    V2 centre = sim.nurseryVisitorPosition();
    auto &fry = sim.creatures;
    for (int i = 0; i < 5; ++i) {
        fry[i].p = centre + V2{55.f * visitor.facing(), (i - 2) * 35.f};
        fry[i].depth = visitor.depth;
    }
    fry[5].p = centre + V2{55.f * visitor.facing(), 108.f};
    fry[5].depth = .79f;
    fry[6].p = centre + V2{290.f * visitor.facing(), 0};
    sim.releaseNutrients(centre);
    sim.step(1.f / 60);
    for (int i = 0; i < 5; ++i)
        require(fry[i].hideTime > 0 && sim.shelter(fry[i].destination) > .8f,
                "juveniles near the snout startle");
    require(fry[5].hideTime == 0 && fry[6].hideTime == 0 && fry[6].feedingMemory > 0,
            "fish separated in depth or distance continue feeding");
    // Move the visitor clear but leave it in the tank.
    visitor.progress = .75f;
    bool staggered = false;
    for (int frame = 0; frame < 90; ++frame) {
        sim.step(1.f / 60);
        int hiding = 0;
        for (int i = 0; i < 5; ++i)
            hiding += fry[i].hideTime > 0;
        staggered |= hiding > 0 && hiding < 5;
    }
    require(staggered && visitor.passing(), "fry emerge individually while the visitor is still crossing");
    for (int i = 0; i < 5; ++i)
        require(fry[i].hideTime == 0 && fry[i].fear < .1f && fry[i].feedingMemory > 0,
                "cleared juveniles quickly return to their feeding spots");
}

static void testVisitor() {
    Simulation sim(42);
    float first = sim.visitor.age;
    require(first <= -20 && first >= -330, "first whale crossing starts partway into its five minute cycle");
    require(!sim.triggerEasterEgg(), "visitor shortcut is inactive in Luminous Deep");
    sim.step(.05f);
    require(sim.visitor.age == first, "time in another habitat does not trigger a visitor");
    sim.setBiome(6);
    sim.loadGroups({});
    require(sim.triggerEasterEgg() && sim.visitor.passing() && sim.visitor.age == 0,
            "visitor shortcut starts at the beginning of the approach");
    float crossing = sim.visitor.age;
    require(!sim.triggerEasterEgg() && sim.visitor.age == crossing, "no double trigger during crossing");
    sim.visitor.age = -.02f;
    sim.step(.05f);
    require(sim.visitor.passing() && sim.creatures.empty(), "a passing shadow leaves the roster alone");
    Scene scene;
    Camera camera;
    // With no food or animals the shadow is the first geometry in the mesh.
    sim.foodMotes.clear();
    sim.visitor.age = -1.f;
    scene.build(sim, camera, 0, false, -1, 0);
    auto baseline = scene.mesh.vertices.size();
    for (uint32_t key : {0u, 1u}) {
        sim.visitor.key = key;
        for (float progress : {0.f, .1f, .999f}) {
            sim.visitor.age = progress * sim.visitor.duration;
            scene.build(sim, camera, 0, false, -1, 0);
            const auto &vertices = scene.mesh.vertices;
            require(vertices.size() > baseline, "whale silhouette present during approach");
            bool visible = false;
            for (size_t i = 0; i < vertices.size() - baseline; ++i) {
                const auto &v = vertices[i];
                if (v.x < 0 || v.x > camera.width || v.a <= 0)
                    continue;
                visible |= v.a > .2f;
                float fromEdge = key == 0 ? camera.width - v.x : v.x;
                require(progress == .1f && fromEdge < camera.width * .2f,
                        "whale clears both ends of the path and enters at the edge");
            }
            require(visible == (progress == .1f), "the nose is visible as it enters");
        }
    }
    sim.visitor.age = .5f * sim.visitor.duration;
    scene.build(sim, camera, 0, false, -1, 0);
    require(scene.mesh.vertices.size() > baseline, "the distant silhouette crosses the scene");
    for (auto &v : scene.mesh.vertices)
        require(std::isfinite(v.x) && std::isfinite(v.y), "visitor geometry finite");
    for (int i = 0; i < 12; ++i) {
        float duration = sim.visitor.duration;
        sim.visitor.age = duration - .01f;
        sim.step(.05f);
        float interval = duration + .04f - sim.visitor.age;
        require(!sim.visitor.passing() && interval >= 270 && interval <= 330,
                "whale crossings start roughly five minutes apart");
    }
}

static void testBellContact() {
    Creature a{}, b{};
    a.species = b.species = Species::Medusa;
    a.age = b.age = 100;
    a.size = b.size = 1;
    a.p = {750, 500};
    a.v = {15, 0};
    b.v = {-15, 0};
    // The old circular envelopes overlap in both arrangements, but the
    // contracted bells are clear, side by side and one above the other.
    a.stroke = b.stroke = 1;
    a.phase = b.phase = .32f * 2 * pi;
    for (V2 offset : {V2{54, 0}, V2{0, 52}}) {
        b.p = a.p + offset;
        resolveBodyContact(a, b);
        require(length(b.p - a.p - offset) < .001f && a.v.x == 15 && b.v.x == -15 && !a.bellDent.depth,
                "contracted bells glide through the space between their old collision circles");
    }
    a.stroke = b.stroke = a.phase = b.phase = 0;
    b.p = a.p + V2{70, 0};
    resolveBodyContact(a, b);
    require(a.bellDent.depth > 0 && b.bellDent.depth > 0 && b.p.x - a.p.x == 70,
            "both bells yield before their centres are forced apart");
    require(a.v.x > 0 && a.v.x < 15 && length(a.v + b.v) < .001f,
            "a gentle collision cushions the approach without reversing it in one step");
    V2 near = MedusaBell(a).surface(0, 0), far = MedusaBell(a).surface(0, pi);
    require(a.bellDent.apply(near).x < near.x - 1.f && length(a.bellDent.apply(far) - far) < .001f,
            "only the contacting side of the bell folds in");
    b.p = a.p;
    resolveBodyContact(a, b);
    require(length(a.p - b.p) > 15 && a.bellDent.depth <= 5 && b.bellDent.depth <= 5,
            "coincident bells separate without crushing the dome");

    Simulation pair(42);
    pair.loadGroups({{1, Species::Medusa, 2, 1, 1.f}});
    for (auto &c : pair.creatures) {
        float side = c.id == 1 ? 1.f : -1.f;
        // Put the two residents in the same plane for the entire encounter.
        c.depth = c.depthTarget = .66f;
        c.projection = deepSwimmerScale(c.depth);
        c.depthHold = 10.f;
        c.size = c.id == 1 ? 1.8f : 1.55f;
        c.p = {900 - side * 120, 550 + side * 12};
        c.v = {side * 28, 0};
        c.destination = {900 + side * 245, c.id == 1 ? 400.f : 492.f};
        c.angle = side * .2f;
        c.rest = 25;
        c.filaments.clear();
    }
    int touching = 0;
    for (int k = 0; k < 360; ++k) {
        pair.step(1.f / 60);
        const auto &bell = pair.creatures.front();
        if (bell.bellDent.depth > 0) {
            ++touching;
            require(length(bell.filaments.front().position.front() - medusaRimPoint(bell, 0)) < .001f,
                    "filaments follow the yielding rim");
        }
    }
    require(touching > 10 && pair.creatures.front().bellDent.depth == 0,
            "approaching jellyfish make sustained contact then recover");
}

static void testDeepMedusae() {
    Simulation deep(42);
    deep.loadGroups({{1, Species::Medusa, 4, 1, 1.f}});
    auto &near = deep.creatures[0];
    auto &far = deep.creatures[1];
    auto &traveller = deep.creatures[2];
    require(near.depth > .75f && far.depth < .2f && near.projection > far.projection * 2.4f,
            "a default quartet spans near and distant water");
    Creature fish{};
    fish.species = Species::Shoal;
    fish.size = 1.f;
    fish.depth = far.depth;
    fish.p = bodyCentre(near);
    resolveBodyContact(near, fish, 1.f / 60, deep.biome);
    require(length(fish.p - bodyCentre(near)) == 0, "a distant fish passes behind a foreground bell");
    far.p = near.p;
    deep.step(1.f / 60);
    require(length(near.p - far.p) < 1 && !near.bellDent.depth && !far.bellDent.depth,
            "overlapping projections at separate depths neither dent nor displace bells");

    float mass = bodyMass(traveller);
    bool approached = false, receded = false;
    float maxPitch = 0, minPitch = 0, veilLag = 0;
    for (int i = 0; i < 120 * 30; ++i) {
        float previous = traveller.depth;
        deep.step(1.f / 30);
        require(std::abs(previous - traveller.depth) < .0025f &&
                    std::abs(traveller.projection - deepSwimmerScale(traveller.depth)) < .0001f,
                "medusa moves continuously in the seabed projection");
        require(std::abs(bodyMass(traveller) / mass - 1.f) < .0001f,
                "perspective changes apparent size without changing inertia");
        require(length(traveller.filaments[5].position[0] - medusaRimPoint(traveller, .5f)) < .001f &&
                    length(traveller.oralArms[0].position[0] - medusaOralRoot(traveller, 0)) < .001f,
                "inclined veil follows the projected bell throughout the pass");
        maxPitch = std::max(maxPitch, traveller.zFacing);
        minPitch = std::min(minPitch, traveller.zFacing);
        veilLag = std::max(veilLag, std::abs(traveller.zFacing - traveller.veilPitch));
        approached |= traveller.depth > .8f;
        receded |= approached && traveller.depth < .28f;
    }
    require(receded, "a midwater jelly approaches the glass and returns to the distance");
    require(maxPitch > .6f && minPitch < -.6f && veilLag > .15f,
            "the apex leads both turns and the relaxed veil follows");
    require(maxPitch <= std::sin(pi / 4) && minPitch >= -std::sin(pi / 4),
            "the bell stays within 45 degrees of side view on approach and retreat");
    deep.setBiome(1);
    float depth = traveller.depth;
    for (int i = 0; i < 300; ++i)
        deep.step(1.f / 30);
    require(std::abs(traveller.depth - depth) > .03f &&
                traveller.projection == schoolScale(vaultZ(traveller.depth)) * (.66f + .38f * traveller.depth),
            "the travelling bell continues swimming under the vault's camera");
    deep.setBiome(2);
    depth = traveller.depth;
    for (int i = 0; i < 300; ++i)
        deep.step(1.f / 30);
    require(traveller.depth == depth && traveller.projection == 1.f && traveller.zFacing == 0.f,
            "leaving a layered habitat clears the bell projection and tilt");
}

static void testBellLight() {
    Simulation sim(42);
    sim.loadGroups({{1, Species::Medusa, 3, 1, 1.f}});
    auto &source = sim.creatures[0];
    auto &far = sim.creatures[1];
    auto &neighbour = sim.creatures[2];
    source.p = far.p = {700, 400};
    neighbour.p = {930, 400};
    neighbour.depth = neighbour.depthTarget = source.depth;
    neighbour.projection = source.projection;
    sim.marineSnow.resize(2);
    auto &lit = sim.marineSnow[0];
    lit.p = source.p;
    lit.depth = source.depth;
    lit.age = 1;
    lit.lifetime = 30;
    sim.marineSnow[1] = lit;
    sim.marineSnow[1].depth = .46f;
    sim.tapGlass(bodyCentre(source));
    sim.step(1.f / 60);
    require(lit.illumination > .4f && sim.marineSnow[1].illumination == 0,
            "only particles within the local light volume brighten");
    for (int i = 1; i < 48; ++i)
        sim.step(1.f / 60);
    require(source.flashEnergy > .9f && neighbour.flashEnergy == 0 && far.flashEnergy == 0,
            "a tap excites one bell before its neighbours respond");
    for (int i = 0; i < 75; ++i)
        sim.step(1.f / 60);
    require(neighbour.flashEnergy > .2f && neighbour.flashEnergy < .75f && far.flashEnergy == 0,
            "nearby bells answer softly with a delay, distant ones remain quiet");
    for (int i = 0; i < 260; ++i)
        sim.step(1.f / 60);
    sim.tapGlass(bodyCentre(source));
    sim.step(1.f / 60);
    require(source.flashEnergy == 0 && neighbour.flashEnergy == 0 && source.bellLightAge > 6.f,
            "repeated taps cannot restart the wave during recovery");
    sim.setBiome(1);
    sim.tapGlass(bodyCentre(neighbour));
    sim.step(1.f / 60);
    require(neighbour.bellLightPeak == 0 && neighbour.flashEnergy == 0,
            "the light response stays in the deep");
}

static void testDepthPreferences() {
    using Depth = DepthPreference;
    Simulation sim(42);
    auto original = defaultTankConfig(42);
    auto cfg = original;
    for (auto &group : sim.groups)
        require(group.depthPreference == Depth::Natural, "the authored composition starts on Natural");
    sim.updateGroupDepth(3, Depth::Far);
    cfg.groups = sim.groups;
    require(!sim.isDefaultBiomeRoster(0) && hasTankChanges(cfg, original), "a depth-only edit is unsaved");
    sim.updateGroupDepth(3, Depth::Natural);
    require(sim.isDefaultBiomeRoster(0), "restoring Natural clears the roster edit");

    sim.loadGroups({{1, Species::Medusa, 2, 1}, {2, Species::Medusa, 1, 2}, {3, Species::Shoal, 8, 0},
                    {4, Species::Hunter, 1, 3}, {5, Species::Shrimp, 4, 4}});
    sim.updateGroupFishModel(3, FishModel::Reef);
    sim.updateGroupSchooling(3, SchoolingProfile::Tight);
    sim.updateGroupDepth(1, Depth::Near);
    sim.updateGroupDepth(2, Depth::Far);
    sim.updateGroupDepth(3, Depth::Mid);
    sim.updateGroupDepth(4, Depth::Roaming);
    sim.updateGroupDepth(5, Depth::Near);
    cfg.groups = sim.groups;
    auto parsed = parseTankConfig(serializeTankConfig(cfg));
    require(parsed && parsed->groups == cfg.groups && !hasTankChanges(*parsed, cfg),
            "depth, model and schooling round trip together");
    applyTankConfig(sim, *parsed);
    require(sim.groups == cfg.groups && sim.creatures[0].depth > .7f && sim.creatures[1].depth > .7f &&
                sim.creatures[2].depth < .3f && std::abs(sim.creatures[3].depth - .5f) < .1f &&
                sim.creatures.back().depth > .7f, "saved groups start at their own preferred distances");
    auto before = sim.creatures.front();
    sim.updateGroupDepth(1, Depth::Far);
    sim.updateGroupDepth(3, Depth::Near);
    sim.updateGroupDepth(5, Depth::Far);
    require(sim.creatures.front().depth == before.depth && sim.creatures.front().id == before.id &&
                sim.creatures.front().phase == before.phase && sim.creatures.front().size == before.size &&
                length(sim.creatures.front().p - before.p) == 0, "live depth edits preserve the swimming pose");
    sim.updateGroupCount(1, 3);
    require(sim.creatures.back().depth < .3f, "added group members inherit their depth preference");
    float low = 1, high = 0;
    for (int i = 0; i < 110 * 30; ++i) {
        float previousDepth = sim.creatures.front().depth;
        sim.step(1.f / 30);
        require(std::abs(sim.creatures.front().depth - previousDepth) < .003f, "a live edit never jumps in Z");
        require(sim.creatures[2].depth < .3f, "a second group of the same species remains independent");
        const auto &shrimp = sim.creatures[12];
        require(shrimp.p.y <= sim.surfaceFloor(shrimp.p.x, shrimp.depth) &&
                    shrimp.projection == deepScaleAtZ(deepZ(shrimp.depth)), "shrimp follow the projected floor");
        const auto &hunter = sim.creatures[11];
        low = std::min(low, hunter.depth);
        high = std::max(high, hunter.depth);
    }
    require(low < .3f && high > .7f, "roaming hunters travel between near and far");
    require(sim.creatures.front().depth < .3f && sim.creatures[3].depth > .7f &&
                sim.creatures[12].depth < .3f, "existing animals swim into the new bands");
    sim.setBiome(1);
    require(sim.groups.front().depthPreference == Depth::Far && sim.creatures.front().depth < .3f,
            "compatible groups retain their preferences under the ice");
    float x = sim.width * (sim.polynyaX[0] + sim.polynyaX[1]) * .5f;
    float roof = std::max(sim.vaultCeiling(x, .16f), sim.vaultCeiling(x, .84f));
    float keel = sim.vaultCeiling(x, .5f);
    require(keel > roof + 100, "a pressure keel leaves a passage behind and in front");
    for (int j = VaultIce::farRow; j < VaultIce::nearRow; j += 7) {
        for (int i = 0; i < VaultIce::columns; i += 17) {
            auto projected = [&](int col, int row) {
                return schoolProjection(sim.ice.at(col, row).position, sim.width);
            };
            V2 middle = (projected(i, j) + projected(i + 1, j) + projected(i, j + 1)) * (1.f / 3);
            float depth = mix(VaultIce::depthAt(j), VaultIce::depthAt(j + 1), 1.f / 3);
            require(std::abs(sim.vaultCeiling(middle.x, depth) - std::max(30.f, middle.y)) < .01f,
                    "swimmers follow the projected ice triangles between depth samples");
        }
    }
    V2 normal;
    V2 gap{x, (roof + keel) * .5f};
    require(sim.clearance(gap, normal, .5f) < 0 && sim.clearance(gap, normal, .16f) > 0 &&
                sim.clearance(gap, normal, .84f) > 0, "keel clearance follows the rendered depth");
    float cover = sim.iceOcclusionDepth(gap);
    require(cover >= .5f && cover < .84f && sim.iceOcclusionDepth({x, worldH * .6f}) < 0,
            "the keel masks far swimmers but leaves the foreground and open water selectable");
    sim.updateGroupDepth(1, Depth::Roaming);
    sim.updateGroupDepth(3, Depth::Mid);
    sim.updateGroupDepth(5, Depth::Near);
    cfg.biome = 1;
    cfg.groups = sim.groups;
    parsed = parseTankConfig(serializeTankConfig(cfg));
    require(parsed && parsed->groups == cfg.groups, "polar depth settings persist with the tank");
    for (int i = 0; i < 40 * 30; ++i) {
        sim.step(1.f / 30);
        for (const auto &c : sim.creatures) {
            V2 centre = bodyCentre(c);
            require(centre.y >= sim.vaultCeiling(centre.x, c.depth), "a depth change cannot enter solid ice");
        }
    }
    require(sim.creatures[12].depth > .7f && std::abs(sim.creatures[3].depth - .5f) < .12f,
            "polar shrimp and shoals can be placed independently");
    sim.setBiome(4);
    sim.updateGroupDepth(1, Depth::Near);
    require(sim.groups.front().depthPreference == Depth::Natural && sim.creatures[12].projection == 1.f,
            "switching habitats clears the depth controls and projection");
    auto legacy = parseTankConfig("group = medusa 2 1 1.0 natural\ngroup = shoal 8 0 1.0 loose reef depth=unknown\n");
    require(legacy && legacy->groups.size() == 2 && legacy->groups[0].depthPreference == Depth::Natural &&
                legacy->groups[1].depthPreference == Depth::Natural && legacy->groups[1].fishModel == FishModel::Reef,
            "older tanks and unrecognised depth keys retain their natural placement");
}

static void testDeepPlantLighting() {
    Simulation sim(42);
    Scene scene;
    scene.build(sim, Camera{}, 0, false);
    size_t mounds = 0;
    uint8_t last = 0;
    for (auto draw : scene.mesh.draws) {
        if (draw.layerPercent) {
            require(draw.layerPercent >= last && !draw.school, "lit colonies stay in depth order");
            last = draw.layerPercent;
        }
        bool rooted = false;
        for (auto v : scene.mesh.range(draw)) {
            if (v.a != -760.f)
                continue;
            rooted = true;
            require(draw.layerPercent == 1 + std::lround(v.g * 100.f),
                    "fronds sample the light at the depth of their mound");
            ++mounds;
        }
        require(rooted == (draw.layerPercent != 0), "only colonies carry a plant lighting depth");
    }
    require(mounds >= 6 * (sim.plants.size() + sim.backgroundPlants.size()), "both planting rows are lit");
}

static void testDeepFish() {
    Simulation deep(42);
    require(deep.stats.counts[size_t(Species::Medusa)] == 9, "the default bloom includes distant bells");
    auto &near = deep.creatures.front();
    auto &far = deep.creatures[32];
    require(near.species == Species::Shoal && far.species == Species::Shoal &&
                near.projection > far.projection * 1.8f,
            "the lantern shoal has distinct apparent scales across depth");
    float initial = near.depth;
    for (int i = 0; i < 180; ++i)
        deep.step(1.f / 30);
    require(std::abs(near.depth - initial) > .01f && std::abs(near.depth - deep.creatures[1].depth) < .1f &&
                near.projection == deepSwimmerScale(near.depth),
            "shoalmates drift in depth together");

    auto &hunter = *std::find_if(deep.creatures.begin(), deep.creatures.end(),
                                 [](const Creature &c) { return c.species == Species::Hunter; });
    for (auto &c : deep.creatures)
        c.cooldown = 10.f;
    far.cooldown = hunter.cooldown = 0;
    hunter.depth = .85f;
    hunter.projection = deepSwimmerScale(hunter.depth);
    hunter.energy = .35f;
    hunter.p = far.p = {850, 420};
    hunter.v = far.v = {};
    far.fear = far.evasionMemory = 0;
    deep.step(1.f / 60);
    require(hunter.target == -1 && far.fear == 0 && far.cooldown == 0 && length(far.p - hunter.p) < 1,
            "a hunter cannot see, scare, displace or eat a fish far behind it");
    deep.setBiome(1);
    require(near.projection > far.projection && hunter.projection != 1.f, "polar swimmers keep perspective");
    deep.setBiome(2);
    require(near.projection > far.projection && near.projection == spireSwimmerScale(near.depth) &&
                hunter.projection == spireSwimmerScale(hunter.depth),
            "Sulphur Spires swimmers use spire perspective");
    deep.setBiome(4);
    require(near.projection == 1 && far.projection == 1 && hunter.projection == 1,
            "leaving a layered biome clears fish perspective");
}

static void testSulphurSpiresDepth() {
    using Depth = DepthPreference;
    Simulation sim(42);
    sim.setBiome(2);
    sim.loadGroups(Simulation::defaultBiomeGroups(2));

    // Authored Sulphur Spires shoals span near, mid, and far bands, and the squid uses spireSquidScale.
    float minShoalD = 1.f, maxShoalD = 0.f;
    float minShoalP = 10.f, maxShoalP = 0.f;
    int squidCount = 0;
    for (const auto &c : sim.creatures) {
        if (c.species == Species::Shoal) {
            minShoalD = std::min(minShoalD, c.depth);
            maxShoalD = std::max(maxShoalD, c.depth);
            minShoalP = std::min(minShoalP, c.projection);
            maxShoalP = std::max(maxShoalP, c.projection);
            require(std::abs(c.projection - spireSwimmerScale(c.depth)) < 1e-4f,
                    "Spires shoal projection follows spireSwimmerScale");
        } else if (c.species == Species::Squid) {
            ++squidCount;
            require(std::abs(c.projection - spireSquidScale(c.depth)) < 1e-4f,
                    "Sulphur Spires squid projection follows spireSquidScale");
        }
    }
    require(squidCount == 1 && minShoalD < .26f && maxShoalD > .68f && maxShoalP > minShoalP * 1.45f,
            "Sulphur Spires spreads shoals across near, mid, and far depth planes");

    // Separated Z-planes prevent false hunting/collision across depth.
    Simulation sep(42);
    sep.setBiome(2);
    sep.loadGroups({{1, Species::Shoal, 8, 0}, {2, Species::Hunter, 1, 2}});
    for (auto &c : sep.creatures)
        c.cooldown = 10.f;
    auto &farFish = sep.creatures[0];
    auto &nearHunter = sep.creatures.back();
    farFish.cooldown = nearHunter.cooldown = 0.f;
    farFish.depth = .16f;
    farFish.projection = spireSwimmerScale(farFish.depth);
    nearHunter.depth = .84f;
    nearHunter.projection = spireSwimmerScale(nearHunter.depth);
    nearHunter.energy = .35f;
    nearHunter.p = farFish.p = {520.f, 440.f};
    nearHunter.v = farFish.v = {};
    farFish.fear = farFish.evasionMemory = 0.f;
    sep.step(1.f / 60.f);
    require(nearHunter.target == -1 && farFish.fear == 0.f && farFish.cooldown == 0.f &&
                length(farFish.p - nearHunter.p) < 1.f,
            "a foreground Sulphur Spires hunter ignores a fish deep near the distant chimney");

    // Foreground swimmers overlapping the right-side massif never pop behind the rock face.
    Simulation rockGuard(42);
    rockGuard.setBiome(2);
    rockGuard.loadGroups({{1, Species::Shoal, 8, 0}});
    rockGuard.updateGroupDepth(1, Depth::Far);
    auto &fgFish = rockGuard.creatures[0];
    const Chimney *mainCh = nullptr;
    for (const auto &ch : rockGuard.chimneys)
        if (!ch.background)
            mainCh = &ch;
    require(mainCh != nullptr, "Sulphur Spires has a foreground massif");
    fgFish.p = {mainCh->base.x, rockGuard.massifSurface(mainCh->base.x) + 60.f};
    fgFish.v = {};
    fgFish.depth = spireForeground + .01f;
    fgFish.depthVel = -.04f;
    fgFish.projection = spireSwimmerScale(fgFish.depth);
    rockGuard.step(1.f / 30.f);
    require(fgFish.depth >= spireForeground, "a fish in front of the massif face cannot pop behind it");

    // Depth preference controls persist cleanly for Shoal, Hunter, Squid, and Shrimp in Sulphur Spires.
    TankConfig cfg = defaultTankConfig(42);
    cfg.biome = 2;
    cfg.groups = sim.groups;
    sim.updateGroupDepth(sim.groups[0].id, Depth::Far);
    sim.updateGroupDepth(sim.groups[1].id, Depth::Near);
    sim.updateGroupDepth(sim.groups[2].id, Depth::Roaming);
    sim.updateGroupDepth(sim.groups[3].id, Depth::Mid);
    sim.updateGroupDepth(sim.groups[4].id, Depth::Near);
    require(sim.groups[0].depthPreference == Depth::Far && sim.groups[1].depthPreference == Depth::Near &&
                sim.groups[2].depthPreference == Depth::Roaming && sim.groups[3].depthPreference == Depth::Mid &&
                sim.groups[4].depthPreference == Depth::Near,
            "Sulphur Spires depth preferences apply to Shoal, Hunter, Squid, and Shrimp");
    cfg.groups = sim.groups;
    auto parsed = parseTankConfig(serializeTankConfig(cfg));
    require(parsed && parsed->biome == 2 && parsed->groups == cfg.groups,
            "Sulphur Spires depth preferences round trip through tank persistence");
    // Verify Sulphur Spires shrimp honour Near, Mid, Far, and Roaming depth bands cleanly.
    for (Depth pref : {Depth::Near, Depth::Mid, Depth::Far}) {
        Simulation shPref(42);
        shPref.setBiome(2);
        CreatureGroup g{1, Species::Shrimp, 10, 4, .65f};
        g.depthPreference = pref;
        shPref.loadGroups({g});
        for (const auto &c : shPref.creatures) {
            if (pref == Depth::Near)
                require(c.depthStage == 0 && c.depth >= spireForeground,
                        "Near Sulphur Spires shrimp populate the foreground massif");
            else
                require(c.depthStage >= 1 && c.depth < .30f,
                        "Mid and Far Sulphur Spires shrimp populate the distant spire formations");
        }
    }
    // Live transition from Near -> Far smoothly migrates shrimp in Z without popping behind foreground rock.
    {
        Simulation migrate(42);
        migrate.setBiome(2);
        CreatureGroup g{1, Species::Shrimp, 6, 4, .65f};
        g.depthPreference = Depth::Near;
        migrate.loadGroups({g});
        migrate.updateGroupDepth(1, Depth::Far);
        int reachedFar = 0;
        for (int t = 0; t < 24 * 30; ++t)
            migrate.step(1.f / 30.f);
        for (const auto &c : migrate.creatures)
            if (c.depth < .30f)
                ++reachedFar;
        require(reachedFar == 6, "Sulphur Spires shrimp smoothly migrate to distant spires when switched to Far");
    }
    sim.loadGroups(Simulation::defaultBiomeGroups(2));

    // Squid travels smoothly in Z across foreground, rear-of-plume, and deep chasm stages,
    // and receives continuous partial smoke veiling while crossing the plume corridor.
    Simulation sqSim(42);
    sqSim.setBiome(2);
    sqSim.loadGroups({{1, Species::Squid, 1, 5}});
    float sqMinD = 1.f, sqMaxD = 0.f;
    int sqStages = 0;
    for (int t = 0; t < 150 * 30; ++t) {
        float prevD = sqSim.creatures[0].depth;
        sqSim.step(1.f / 30.f);
        const auto &sq = sqSim.creatures[0];
        require(std::abs(sq.depth - prevD) < .012f, "Spires squid Z travel stays calm and continuous");
        require(std::abs(sq.projection - spireSquidScale(sq.depth)) < 1e-4f,
                "Spires squid projection tracks spireSquidScale throughout depth travel");
        sqMinD = std::min(sqMinD, sq.depth);
        sqMaxD = std::max(sqMaxD, sq.depth);
        sqStages |= 1 << sq.depthStage;
    }
    require(sqMinD < .48f && sqMaxD > .60f && (sqStages & 3) == 3,
            "Spires squid visits both foreground and rear-of-plume depth planes");
    sqSim.creatures[0].depth = .49f;
    sqSim.creatures[0].projection = spireSquidScale(.49f);
    Scene plumeScene;
    plumeScene.build(sqSim, Camera{}, 0, false);
    bool squidVeiled = false;
    for (auto draw : plumeScene.mesh.draws)
        if (draw.layerPercent > 0 && draw.layerPercent < 100)
            squidVeiled = true;
    require(squidVeiled, "a squid gliding into the plume corridor receives smooth partial smoke transmission");

    // Mineral ash catches 3D bioluminescent light near pulsing swimmers and stays dark elsewhere.
    for (int i = 0; i < 60; ++i)
        sim.step(1.f / 30.f);
    int litAsh = 0, darkAsh = 0;
    for (const auto &m : sim.marineSnow) {
        if (m.illumination > .05f)
            ++litAsh;
        else if (m.illumination < 1e-4f)
            ++darkAsh;
    }
    require(sim.marineSnow.size() == 1100 && litAsh > 0 && darkAsh > int(sim.marineSnow.size()) / 2,
            "Sulphur Spires volcanic ash catches local creature light while preserving dark intervals");

    // Default Sulphur Spires disperses small vent shrimp across both foreground and distant spires.
    int ventShrimp = 0, fgShrimp = 0, farShrimp = 0, leftSpireShrimp = 0;
    for (const auto &c : sim.creatures) {
        if (c.species != Species::Shrimp)
            continue;
        ++ventShrimp;
        require(std::abs(c.projection - spireShrimpScale(c.depth)) < 1e-4f,
                "Sulphur Spires vent shrimp track spireShrimpScale");
        if (c.depthStage == 0) {
            ++fgShrimp;
            require(c.depth >= spireForeground && c.p.x >= mainCh->base.x - 360.f && c.p.x <= sim.width - 90.f,
                    "foreground Sulphur Spires vent shrimp stay clustered around the smoking massif");
        } else {
            ++farShrimp;
            require(c.depth < .30f, "distant Sulphur Spires vent shrimp draw in front of distant rock");
            if (c.p.x < sim.width * .45f)
                ++leftSpireShrimp;
        }
    }
    require(ventShrimp == 14 && fgShrimp > 0 && farShrimp > 0 && leftSpireShrimp > 0,
            "Sulphur Spires defaults to fourteen vent shrimp dispersed across near and distant spires");

    // Scene draw order places distant formations (-260) behind the lower abyssal mist (-755),
    // and both strictly behind smoke (-310) and foreground massif (-250), keeping all ash behind smokers.
    Scene scene;
    scene.build(sim, Camera{}, 0, false);
    const auto &verts = scene.mesh.vertices;
    auto bgSpire = std::find_if(verts.begin(), verts.end(), [](auto v) { return v.a == -260.f; });
    auto lowerMist = std::find_if(verts.begin(), verts.end(), [](auto v) { return v.a == -755.f; });
    auto smoke = std::find_if(verts.begin(), verts.end(), [](auto v) { return v.a == -310.f; });
    auto fgMassif = std::find_if(verts.begin(), verts.end(), [](auto v) { return v.a == -250.f; });
    require(bgSpire != verts.end() && lowerMist != verts.end() && smoke != verts.end() && fgMassif != verts.end() &&
                bgSpire < lowerMist && lowerMist < smoke && smoke < fgMassif,
            "distant spires draw behind lower abyssal mist, smoke plume, and foreground massif");
    // Ensure a creature-free Spires scene emits zero ash vertices after the foreground massif.
    Simulation ashCheck(42);
    ashCheck.setBiome(2);
    ashCheck.loadGroups({});
    Scene ashScene;
    ashScene.build(ashCheck, Camera{}, 0, false);
    auto ashFg = std::find_if(ashScene.mesh.vertices.begin(), ashScene.mesh.vertices.end(),
                              [](auto v) { return v.a == -250.f; });
    require(ashFg != ashScene.mesh.vertices.end() && ashScene.mesh.vertices.end() - ashFg == 6,
            "all Sulphur Spires mineral ash stays strictly behind the smokers and foreground massif");
}

static void testRibbonRoutes() {
    Simulation sim(42);
    sim.setBiome(2);
    sim.loadGroups({{1, Species::Ribbon, 8, 1, 1.f}});
    // Start a whole group skimming along the foreground bed in both directions.
    for (size_t i = 0; i < sim.creatures.size(); ++i) {
        auto &c = sim.creatures[i];
        require(length(c.p - c.trail.back()) > 70.f * creatureScale(c), "ribbons hatch fully extended");
        c.depth = .8f;
        float x = 200.f + 200.f * i;
        c.p = {x, sim.surfaceFloor(x, c.depth) - 95.f};
        c.angle = i % 2 ? 0 : pi;
        c.v = rotate({42, 0}, c.angle);
        for (size_t k = 0; k < c.trail.size(); ++k)
            c.trail[k] = c.p - norm(c.v) * (3.5f * k * creatureScale(c));
    }
    int samples = 0, bottom = 0, upper = 0;
    for (int step = 0; step < 2400; ++step) {
        sim.step(.05f);
        if (step < 400)
            continue;
        for (const auto &c : sim.creatures) {
            if (c.cooldown > 0)
                continue;
            ++samples;
            bottom += c.p.y > .8f * worldH;
            upper += c.p.y < .5f * worldH;
            for (size_t k = 1; k < c.trail.size(); ++k)
                require(std::abs(length(c.trail[k] - c.trail[k - 1]) - 3.5f * creatureScale(c)) < .01f,
                        "a ribbon retains its length through bends");
        }
    }
    require(bottom * 3 < samples && upper * 5 > samples, "ribbons leave the bed and roam the water column");
}

static void testEelpout() {
    Simulation sim(42);
    sim.setBiome(6);
    sim.loadGroups({{1, Species::Eel, 1, 4}});
    auto &eel = sim.creatures.front();
    float bed = sim.surfaceFloor(eel.p.x, eel.depth);
    int resting = 0;
    int crawling = 0;
    float startX = 0, low = bed, high = 0;
    float tailY = sim.eelSpine(eel).back().y;
    bool shouldersDown = false;
    bool lifted = false;
    for (int frame = 0; frame < 60 * 50; ++frame) {
        auto previous = eel.eelMode;
        sim.step(1.f / 60);
        auto spine = sim.eelSpine(eel);
        for (size_t k = 1; k < spine.size(); ++k) {
            require(std::abs(length(spine[k] - spine[k - 1]) - eelSegment * creatureScale(eel)) < .01f,
                    "travelling wave preserves the length of the eel");
            require(spine[k].y <= bed, "eel tail stays above the projected seabed");
        }
        if (eel.eelMode == EelMode::Glide) {
            if (previous == EelMode::Descend)
                startX = eel.p.x;
            require(spine.back().y - tailY < 1.f, "the tail sinks gradually through touchdown");
            if (!shouldersDown && bed - spine[4].y < 12.f) {
                require(bed - spine.back().y > 30.f && eel.v.x > 4.f,
                        "the shoulders skim the sand while the eel still carries forward");
                shouldersDown = true;
                Simulation probe = sim;
                probe.tapGlass(eel.p + V2{20, 0});
                probe.step(1.f / 60);
                require(probe.creatures.front().eelMode == EelMode::Rise, "a glass tap interrupts landing");
            }
        }
        tailY = spine.back().y;
        if (eel.eelMode == EelMode::Rest) {
            if (!resting)
                require(shouldersDown && eel.p.x - startX > 30 && length(eel.v) < 2 && bed - tailY < 10,
                        "the eel coasts to a stop with its tail already near the bed");
            if (++resting > 180)
                require(bed - spine.back().y < 18 && length(eel.v) < 6, "eel settles along the seabed");
        }
        if (eel.eelMode == EelMode::Crawl) {
            if (previous == EelMode::Rest)
                startX = eel.p.x;
            ++crawling;
            require(bed - eel.p.y < 20 && bed - spine.back().y < 18, "eel hugs the bed during its sand stroke");
            float height = bed - spine[12].y;
            low = std::min(low, height);
            high = std::max(high, height);
        }
        if (previous == EelMode::Crawl && eel.eelMode == EelMode::Rise) {
            require(crawling > 180 && std::abs(eel.p.x - startX) > 35 && high - low > 5,
                    "eel bends and propels itself along the sand before swimming up");
            require(!sim.sediment.empty(), "eel stirs sediment on lifting off");
            auto &cloud = sim.sediment.back();
            require(cloud.depth == eel.depth && std::abs(cloud.grains[0].p.x - spine[17].x) < 15,
                    "eel sediment starts beneath the tail at the animal's depth");
            lifted = true;
        }
        if (lifted && eel.eelMode == EelMode::Cruise)
            break;
    }
    require(resting > 400 && lifted && bed - eel.p.y > 55, "eel alternates rest and open-water swimming");
    float whaleDepth = eel.depth;
    sim.setBiome(2);
    for (int frame = 0; frame < 600; ++frame)
        sim.step(1.f / 60);
    require(eel.eelMode == EelMode::Cruise && sim.sediment.empty() && eel.depth < spireForeground,
            "an eel carried into the vents stays in open water behind the chimneys");

    Scene scene;
    sim.setBiome(6);
    scene.build(sim, Camera{}, 0, false);
    require(eel.depth == whaleDepth && std::none_of(scene.mesh.draws.begin(), scene.mesh.draws.end(),
            [](auto draw) { return draw.layerPercent != 0; }), "returning to Whale Fall restores the eel's depth");

    sim.setBiome(2);
    sim.loadGroups({{1, Species::Eel, 2, 4}});
    int distant = 0, middle = 0;
    for (const auto &c : sim.creatures)
        if (c.species == Species::Eel) {
            require(c.depth < spireForeground, "no vent eels in the foreground");
            if (c.depth < .50f)
                ++distant;
            else
                ++middle;
        }
    require(distant == 1 && middle == 1, "vent eels are spread behind and within the plume");
    scene.build(sim, Camera{}, 0, false);
    const auto &vertices = scene.mesh.vertices;
    auto smoke = std::find_if(vertices.begin(), vertices.end(), [](auto v) { return v.a == -310.f; });
    auto rock = std::find_if(vertices.begin(), vertices.end(), [](auto v) { return v.a == -250.f; });
    int veiled = 0;
    for (auto draw : scene.mesh.draws)
        if (draw.layerPercent) {
            ++veiled;
            require(draw.layerPercent < 100 && smoke < vertices.begin() + draw.first && rock != vertices.end() &&
                        vertices.begin() + draw.first + draw.count <= rock, "middle eel draws between smoke and rock");
        }
    require(veiled == 1, "only the middle eel needs partial smoke coverage");
}

static void testOctopusCamouflage() {
    Simulation sim(83);
    sim.setBiome(3);
    sim.loadGroups({{1, Species::Octopus, 1, 0}});
    sim.step(1.f / 60.f);
    auto &c = sim.creatures.front();
    require(c.arms.size() == 8, "camouflage comparison includes the arms");
    c.cephMode = CephMode::PerchCamouflage;
    c.restPigment = 1.f;
    c.flashEnergy = 0.f;
    Scene scene;
    Camera camera;
    // Freeze pose and lighting, then change only the group's selected colour.
    auto swatchDifference = [&](float blend) {
        c.camoBlend = blend;
        sim.updateGroupColor(c.groupId, 0);
        scene.build(sim, camera, 0, false);
        auto first = scene.mesh.vertices;
        sim.updateGroupColor(c.groupId, 3);
        scene.build(sim, camera, 0, false);
        require(first.size() == scene.mesh.vertices.size(), "a swatch change keeps the same geometry");
        float difference = 0.f;
        for (size_t i = 0; i < first.size(); ++i) {
            const auto &a = first[i], &b = scene.mesh.vertices[i];
            difference = std::max({difference, std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b)});
        }
        return difference;
    };
    float visible = swatchDifference(0.f), partial = swatchDifference(.5f);
    require(visible > .01f && partial > 0.f && partial < visible * .5f,
            "partial camouflage softens the selected colour");
    require(swatchDifference(.86f) == 0.f && swatchDifference(1.f) == 0.f,
            "den and full camouflage suppress the swatch on every surface");
    require(hadalLuminescence(c, sim.time, sim.seed) == 0.f, "hidden octopus does not light the rock");
    c.flashEnergy = 1.f;
    require(hadalLuminescence(c, sim.time, sim.seed) > .9f, "startle flash breaks camouflage");
}

static void testPerchAppearance(Simulation sim) {
    auto &c = sim.creatures.front();
    require(c.restPigment > .65f, "resting skin develops after landing");
    Scene scene;
    Camera camera;
    auto shadow = [&]() {
        scene.build(sim, camera, 0, false);
        std::vector<float> samples;
        for (const Vertex &v : scene.mesh.vertices)
            if (v.a == -512.f && v.u == 0.f && v.v == 0.f)
                samples.push_back(v.r);
        return samples;
    };
    auto arms = c.arms;
    float depth = c.depth;
    c.arms.resize(1);
    auto one = shadow();
    require(!one.empty() && *std::max_element(one.begin(), one.end()) > .1f,
            "a planted arm shades the rock");
    c.arms.assign(8, arms.front());
    require(shadow() == one, "overlapping arms cast a single contact shadow");
    for (auto &arm : c.arms)
        arm.pos.fill({sim.width * .5f, 500.f});
    require(shadow().empty(), "lifted arms release their contact shadows");
    c.arms = arms;
    c.depth = .34f;
    require(shadow().empty(), "a diving octopus casts no foreground arm shadow");
    c.depth = depth;
    // Resume probing after a trip from the upper rocks. No arm should
    // spend a step reaching for its old foothold through the mantle.
    c.cephMode = CephMode::CuriosityProbe;
    c.modeTimer = 6.f;
    for (auto &arm : c.arms) {
        arm.stepTarget = {c.p.x, 150.f};
        arm.stepPhase = 1.f;
    }
    sim.step(1.f / 60.f);
    int steps = 0;
    for (const auto &arm : c.arms)
        if (arm.role == ArmRole::AnchorStep) {
            ++steps;
            require(length(arm.stepTarget - arm.pos.front()) < arm.length, "probe uses a local foothold");
        }
    require(steps > 0, "a probing octopus plants supporting arms");
    sim.tapGlass(c.p);
    for (int frame = 0; frame < 45; ++frame)
        sim.step(1.f / 60.f);
    require(c.restPigment < .05f, "the escape response clears resting pigmentation");
}

static void testLairTurn() {
    Simulation sim(42);
    sim.setBiome(3);
    sim.loadGroups({{1, Species::Octopus, 1, 1}});
    auto &c = sim.creatures.front();
    c.p = {850, 385};
    c.v = {130, 0};
    c.angle = c.mantleAngle = c.angularVelocity = 0;
    c.depth = c.depthTarget = .76f;
    c.depthStage = 0;
    c.cephMode = CephMode::JetSwim;
    c.modeTimer = 20.f;
    c.destination = {360, 396};
    c.arms.clear();
    float transverse = 0;
    float entryRate = 0, peakRate = 0, peakSlip = 0, slowest = length(c.v);
    for (int frame = 0; frame < 150; ++frame) {
        V2 start = c.p;
        float angle = c.angle;
        sim.step(1.f / 60.f);
        transverse = std::max(transverse, std::abs(c.v.y));
        if (frame == 19)
            entryRate = std::abs(c.angularVelocity);
        peakRate = std::max(peakRate, std::abs(c.angularVelocity));
        slowest = std::min(slowest, length(c.v));
        float course = std::atan2(c.v.y, c.v.x);
        peakSlip = std::max(peakSlip, std::abs(std::remainder(c.angle - course, 2 * pi)));
        require(std::abs(std::remainder(c.angle - c.mantleAngle, 2 * pi)) < .2f,
                "mantle and crown bank together during a swimming reversal");
        if (frame > 0) {
            auto mid = sim.lairPose(0, .5f);
            require(length(mid.p - mix(start, c.p, .5f)) < .001f &&
                        std::abs(std::remainder(mid.angle - angle, 2 * pi)) < .025f,
                    "intermediate poses follow the short turn through the angle wrap");
        }
    }
    require(transverse > 30.f && c.v.x < -50.f, "a swimming reversal carries momentum through an arc");
    require(peakRate > 1.5f * entryRate && std::abs(c.angularVelocity) < .3f * peakRate,
            "rotation builds as the octopus slows and eases out on the new course");
    require(peakSlip > .25f && peakSlip < 1.f, "the mantle turns ahead of the old glide without sliding broadside");
    require(slowest > 15.f && length(c.v) > 1.5f * slowest, "a jet accelerates the octopus out of the turn");

    Camera camera;
    Scene scene;
    auto bubbleY = [&](float fraction) {
        scene.build(sim, camera, 0, false, -1, 0, fraction);
        auto &v = scene.mesh.vertices;
        auto bubble = std::find_if(v.begin(), v.end(), [](const Vertex &a) { return a.a == -515.f; });
        require(bubble != v.end(), "the lair contains a bubble plume");
        return bubble->y;
    };
    float a = bubbleY(0), b = bubbleY(.5f), end = bubbleY(1);
    require(a > b && b > end && std::abs((a + end) * .5f - b) < .01f,
            "the bubble plume advances evenly between simulation steps at 120 Hz");
}

static void testCentralDive() {
    Simulation sim(6);
    sim.setBiome(3);
    sim.loadGroups({{1, Species::Octopus, 1, 1}});
    auto &c = sim.creatures.front();
    c.p = {sim.width * .36f, 695.f};
    c.v = {};
    c.depth = c.depthTarget = .34f;
    c.depthStage = 2;
    c.cephMode = CephMode::JetSwim;
    c.destination = c.p;
    c.modeTimer = 0.f;
    c.arms.clear();
    int covered = 0;
    bool concealed = false;
    for (int tick = 0; tick < 50 * 60 && c.depthStage; ++tick) {
        sim.step(1.f / 60.f);
        if (c.depthStage == 7) {
            require(c.depth > .24f && c.depth < .46f && std::abs(c.p.x / sim.width - .5f) < .09f &&
                        sim.grottoSDF(c.p) < -bodyRadius(c),
                    "central dive passes behind the front lip");
            bool hidden = true;
            for (const auto &arm : c.arms)
                for (V2 p : arm.pos)
                    hidden &= sim.grottoSDF(p) < -2.f;
            covered = hidden ? covered + 1 : 0;
            if (covered == 6 * 60) {
                concealed = true;
                sim.tapGlass(c.p);
                require(c.cephMode == CephMode::JetSwim, "a tap cannot startle a hidden octopus through stone");
            }
        }
        if (c.depth >= .46f)
            require(sim.grottoSDF(c.p) > bodyRadius(c), "ascent clears the lip before entering the foreground");
    }
    require(concealed && !c.depthStage && c.depth >= .62f && c.p.y < 935.f,
            "octopus disappears for a sustained interval and swims back up");
}

static void testLairPerches() {
    // On the same rock different rests can fold to either side. The arms
    // stay planted while the mantle settles, even across a skin display.
    bool left = false, right = false, low = false, raised = false;
    for (int seed : {1, 2, 4, 7}) {
        Simulation sim(seed);
        sim.setBiome(3);
        sim.loadGroups({{1, Species::Octopus, 1, 1}});
        sim.fieldAccelerator = [](Simulation &, float) { return true; };
        auto &c = sim.creatures.front();
        c.depth = c.depthTarget = .8f;
        c.depthStage = 0;
        c.size = 1.2f;
        c.age = 100.f;
        auto rock = sim.nearestSurface({sim.width * .4f, 935.f}, c.depth);
        c.p = rock.point + rock.normal * (bodyRadius(c) + 3.f);
        c.v = {};
        c.angle = c.mantleAngle = std::atan2(rock.normal.y, rock.normal.x);
        c.cephMode = CephMode::PerchCamouflage;
        c.modeTimer = c.chromaCooldown = 30.f;
        c.arms.clear();
        for (int i = 0; i < 300; ++i)
            sim.step(1.f / 60.f);
        float tilt = std::remainder(c.mantleAngle - c.angle, 2 * pi);
        left |= tilt < -.4f;
        right |= tilt > .4f;
        raised |= std::abs(tilt) < .75f;
        low |= std::abs(tilt) > 1.2f;
        c.skinPlayTimer = 0.f;
        for (int i = 0; i < 60; ++i) {
            sim.step(1.f / 60.f);
            require(std::abs(std::remainder(c.mantleAngle - c.angle - tilt, 2 * pi)) < .15f,
                    "resting octopus keeps its chosen tilt");
            V2 bulb = c.p + rotate({27.f * creatureScale(c), 0.f}, c.mantleAngle);
            require(sim.grottoSDF(bulb) > bodyRadius(c), "resting mantle clears the boulder");
            // A single fingertip grazing the boulder still looks like hovering.
            // Look for a continuous strip of contact on each side of the crown.
            int planted[2]{};
            for (size_t j = 0; j < c.arms.size(); ++j) {
                int run = 0;
                for (V2 p : c.arms[j].pos) {
                    run = std::abs(sim.grottoSDF(p)) < .75f ? run + 1 : 0;
                    if (run >= 3) {
                        ++planted[j >= c.arms.size() / 2];
                        break;
                    }
                }
            }
            require(planted[0] >= 2 && planted[1] >= 2, "resting arms hug both sides of the boulder");
        }
        c.modeTimer = 1.6f;
        for (int i = 0; i < 95; ++i)
            sim.step(1.f / 60.f);
        require(std::abs(std::remainder(c.mantleAngle - c.angle, 2 * pi)) < .2f,
                "the mantle lifts before the arms release their grip");
    }
    require(left && right && low && raised, "resting poses vary in side and height");

    // The underside of the right den slopes away from the arm crown.
    // Check the supporting sections, since curled tips can be above the rock.
    Simulation ledge(42);
    ledge.setBiome(3);
    ledge.loadGroups({{1, Species::Octopus, 1, 1}});
    auto &keeper = ledge.creatures.front();
    keeper.depth = .8f;
    keeper.depthStage = 0;
    auto brow = ledge.nearestSurface({1580.f, 716.f}, keeper.depth);
    keeper.p = brow.point + brow.normal * (bodyRadius(keeper) + 3.f);
    keeper.v = {};
    keeper.angle = keeper.mantleAngle = std::atan2(brow.normal.y, brow.normal.x);
    keeper.cephMode = CephMode::PerchCamouflage;
    keeper.modeTimer = 20.f;
    keeper.arms.clear();
    for (int frame = 0; frame < 300; ++frame) {
        ledge.step(1.f / 60.f);
        if (frame < 180)
            continue;
        int touching = 0;
        for (const auto &arm : keeper.arms)
            touching += std::any_of(arm.pos.begin() + 1, arm.pos.end(),
                                    [&](V2 p) { return std::abs(ledge.grottoSDF(p)) < .75f; });
        require(keeper.surfaceNormal.y > .55f && touching >= 2,
                "an upside-down octopus keeps several arms against the den roof");
    }

    // Keep the default pair's identities, with no passing fish to interrupt
    // a rest. Let them choose their own destinations from spawn.
    int hanging = 0, onBoulder = 0, camouflaged = 0;
    for (int seed : {1, 60, 83}) {
        Simulation sim(seed);
        sim.setBiome(3);
        sim.loadGroups(Simulation::defaultBiomeGroups(3));
        std::erase_if(sim.creatures, [](const Creature &c) { return c.species != Species::Octopus; });
        require(sim.creatures.size() == 2, "two resident octopuses");
        float ratio = sim.creatures[0].size / sim.creatures[1].size;
        ratio = std::max(ratio, 1.f / ratio);
        require(ratio > 1.09f && ratio < 1.20f, "residents have distinguishable adult sizes");
        for (int frame = 0; frame < 16 * 30; ++frame) {
            sim.step(1.f / 30.f);
            for (int i = 0; i < 2; ++i) {
                const Creature &c = sim.creatures[i];
                if (c.cephMode != CephMode::PerchCamouflage || c.restPigment < .65f)
                    continue;
                int planted = 0, trailing = 0;
                for (const auto &arm : c.arms) {
                    float link = arm.length / (ArmChain::nodes - 1);
                    for (int k = 1; k < ArmChain::nodes; ++k) {
                        require(length(arm.pos[k] - arm.pos[k - 1]) < 1.2f * link,
                                "resting arm follows the rock without stretching around a corner");
                        require(sim.grottoSDF(arm.pos[k]) > -1.f, "resting arm stays outside the rock");
                    }
                    float gap = sim.grottoSDF(arm.pos.back());
                    planted += gap < 10.f;
                    trailing += gap > bodyRadius(c) + 5.f;
                }
                if (c.p.y < 380.f && c.surfaceNormal.y > .5f && planted >= 3 && trailing &&
                    sim.creatures[1 - i].cephMode != c.cephMode)
                    ++hanging;
                if (c.p.y < 380.f && c.surfaceNormal.y > .5f && c.camoBlend > .72f)
                    ++camouflaged;
                // Measure proximity to the boulder itself. The resident can
                // settle on either side of its centre as its size changes.
                if (length(c.p - V2{sim.width * .40f, 1022.f}) < 52.f + bodyRadius(c) + 12.f)
                    ++onBoulder;
            }
        }
    }
    require(hanging >= 4 * 30, "one resident hangs with free arms while the other explores");
    require(camouflaged >= 3 * 30, "an octopus blends into the underside of an upper ledge");
    require(onBoulder >= 3 * 30, "a resident settles beside the small lower boulder");
}

static void testLairFootholds() {
    for (CephMode mode : {CephMode::BenthicWalk, CephMode::CuriosityProbe, CephMode::GlassClimb}) {
        Simulation sim(60);
        sim.setBiome(3);
        sim.loadGroups(Simulation::defaultBiomeGroups(3));
        std::erase_if(sim.creatures, [](const Creature &c) { return c.species != Species::Octopus; });
        sim.creatures[1].cooldown = 200.f;
        auto &c = sim.creatures[0];
        bool roof = mode == CephMode::GlassClimb;
        c.depth = .78f;
        c.depthStage = 0;
        auto hit = sim.nearestSurface(roof ? V2{1521, 158} : sim.dens[0].floor, c.depth);
        c.p = hit.point + hit.normal * (bodyRadius(c) + 4.f);
        c.v = {};
        c.angle = c.mantleAngle = std::atan2(hit.normal.y, hit.normal.x);
        c.arms.clear();
        c.wallClimbDir = 1;
        c.facingLeft = false;
        c.cephMode = mode;
        c.modeTimer = 17.f;
        c.chromaCooldown = 20.f;
        c.gazeTarget = c.p + V2{120, -80};
        c.camoGoal = .25f;
        c.camoBlend = 0.f;
        float startX = c.p.x;
        for (int frame = 0; frame < 330; ++frame) {
            if (frame == 220) {
                if (roof) {
                    require(std::abs(c.p.x - startX) > 20.f, "octopus makes progress along a shallow overhang");
                    require(c.camoBlend > .35f, "climbing octopus retains some roof colour");
                }
                c.wallClimbDir *= -1;
                c.facingLeft = !c.facingLeft;
            }
            sim.step(1.f / 60.f);
            if (frame < 90)
                continue;
            for (const auto &arm : c.arms)
                for (int k = 2; k < ArmChain::nodes; ++k) {
                    V2 a = arm.pos[k - 1] - arm.pos[k - 2], b = arm.pos[k] - arm.pos[k - 1];
                    // Ignore links that are almost end-on to the camera.
                    if (length(a) > 1.5f && length(b) > 1.5f)
                        require(dot(norm(a), norm(b)) > -.30f, "arm does not double back during a turn on rock");
                }
        }
    }
}

static void testRibPassage() {
    Simulation sim(42);
    sim.setBiome(6);
    sim.loadGroups({{1, Species::Eel, 2, 4}});
    auto &eel = sim.creatures[1];
    float scale = whaleScale(sim.width);
    V2 eye{sim.width * .5f, whaleEyeY};
    bool inside = false, emerging = false, cleared = false;
    for (int frame = 0; frame < 60 * 43; ++frame) {
        float previousZ = whaleZ(eel.depth);
        sim.step(1.f / 60);
        require(std::abs(whaleZ(eel.depth) - previousZ) < 1.f, "eel changes depth without jumping");
        if (eel.eelMode != EelMode::Explore) {
            if (emerging && eel.eelMode == EelMode::Cruise) {
                cleared = true;
                break;
            }
            continue;
        }
        auto spine = sim.eelSpine(eel);
        auto unproject = [&](size_t i) { return (spine[i] - eye) * (1.f - eel.eelZ[i] / whaleEyeZ); };
        float link = eelSegment * creatureScale(eel) * (1.f - whaleZ(eel.eelHomeDepth) / whaleEyeZ);
        for (size_t k = 1; k < spine.size(); ++k) {
            float span = std::hypot(length(unproject(k) - unproject(k - 1)), eel.eelZ[k] - eel.eelZ[k - 1]);
            require(std::abs(span - link) < .02f, "projected spine retains its length in three dimensions");
        }
        float x = unproject(0).x / scale, lift = (whaleBed - whaleEyeY - unproject(0).y) / scale;
        if (x > 40 && x < 120 && lift > 75 && lift < 215 && std::abs(eel.eelZ.front()) < 60)
            inside = true;
        if (inside && !emerging && x < -45 && eel.eelZ.front() - eel.eelZ.back() > 70) {
            Scene scene;
            scene.build(sim, Camera{}, 0, false);
            auto &v = scene.mesh.vertices;
            auto front = std::find_if(v.begin(), v.end(), [](auto a) { return a.a == -545.f; });
            auto hasDepth = [&](float z) {
                return std::any_of(front, v.end(), [&](auto a) {
                    return a.a > 0 && a.u == 2.f && std::abs(a.v - boneDepthBias - z) < .001f;
                });
            };
            require(hasDepth(eel.eelZ.front()) && hasDepth(eel.eelZ.back()),
                    "head and tail carry separate depths for bone occlusion");
            emerging = true;
        }
    }
    require(cleared && eel.p.x < eye.x - 180 * scale, "eel enters from the vertebrae and exits over the skull");
}

static void testWhaleFallDepth() {
    auto countBands = [](const Simulation &sim, Species sp) {
        std::array<int, 3> bands{};
        for (const auto &c : sim.creatures) {
            if (c.species != sp || c.cooldown > 0)
                continue;
            bands[c.depth < .28f ? 0 : c.depth < .58f ? 1 : 2]++;
        }
        return bands;
    };
    for (uint32_t s : {42u, 77u, 901u}) {
        Simulation sim(s);
        sim.setBiome(6);
        sim.loadGroups(Simulation::defaultBiomeGroups(6));
        require(sim.stats.counts[size_t(Species::Shoal)] == 30 &&
                    sim.stats.counts[size_t(Species::Shrimp)] == 12 &&
                    sim.stats.counts[size_t(Species::Squid)] == 2 &&
                    sim.stats.counts[size_t(Species::Eel)] == 2,
                "Whale Fall Pass 1 preserves default roster");
        auto fishBands = countBands(sim, Species::Shoal);
        auto shrimpBands = countBands(sim, Species::Shrimp);
        require(fishBands[0] >= 10 && fishBands[1] >= 10 && fishBands[2] <= 6,
                "Whale Fall shoal inhabits rear and chest while keeping foreground sparse");
        require(shrimpBands[0] == 4 && shrimpBands[1] == 4 && shrimpBands[2] == 4,
                "Whale Fall shrimp distribute across rear bed, chest floor and foreground apron");
        float minFishProj = 1e9f, maxFishProj = 0.f;
        float minShrimpProj = 1e9f, maxShrimpProj = 0.f;
        for (const auto &c : sim.creatures) {
            if (c.species == Species::Shoal) {
                minFishProj = std::min(minFishProj, c.projection);
                maxFishProj = std::max(maxFishProj, c.projection);
                require(std::abs(c.projection - whaleSwimmerScale(c.depth)) < 1e-4f,
                        "Whale Fall shoal projection matches whaleSwimmerScale");
            }
            if (c.species == Species::Shrimp) {
                minShrimpProj = std::min(minShrimpProj, c.projection);
                maxShrimpProj = std::max(maxShrimpProj, c.projection);
                require(std::abs(c.projection - whaleShrimpScale(c.depth)) < 1e-4f,
                        "Whale Fall shrimp projection matches whaleShrimpScale");
            }
        }
        require(maxFishProj > minFishProj * 1.45f && maxShrimpProj > minShrimpProj * 1.25f,
                "Whale Fall animals show clear perspective scale across depth");
    }

    // Track foreground occupancy, depth continuity and shrimp foot placement over 60 seconds.
    Simulation sim(42);
    sim.setBiome(6);
    sim.loadGroups(Simulation::defaultBiomeGroups(6));
    int fgFishSum = 0, fgShrimpSum = 0, quietFgFishTicks = 0;
    constexpr int ticks = 60 * 30;
    for (int t = 0; t < ticks; ++t) {
        std::vector<float> prevDepth(sim.creatures.size());
        for (size_t i = 0; i < sim.creatures.size(); ++i)
            prevDepth[i] = sim.creatures[i].depth;
        sim.step(1.f / 30);
        int fgFish = 0, fgShrimp = 0;
        for (size_t i = 0; i < sim.creatures.size(); ++i) {
            const auto &c = sim.creatures[i];
            if (c.cooldown > 0)
                continue;
            if (c.species == Species::Shoal) {
                require(std::abs(c.depth - prevDepth[i]) < .01f, "Whale Fall shoal depth changes smoothly");
                require(std::abs(c.projection - whaleSwimmerScale(c.depth)) < 1e-4f,
                        "Whale Fall shoal projection tracks depth");
                if (c.depth >= .58f)
                    ++fgFish;
            }
            if (c.species == Species::Shrimp) {
                require(std::abs(c.depth - prevDepth[i]) < .01f, "Whale Fall shrimp depth changes smoothly");
                require(std::abs(c.projection - whaleShrimpScale(c.depth)) < 1e-4f,
                        "Whale Fall shrimp projection tracks depth");
                if (!c.swimming)
                    require(c.depthVel == 0.f, "perched Whale Fall shrimp holds depth");
                float floorY = sim.surfaceFloor(c.p.x, c.depth);
                float footY = c.p.y + 7.5f * creatureScale(c);
                require(footY <= floorY + 2.5f, "Whale Fall shrimp feet never sink below receding bed");
                if (c.depth >= .58f)
                    ++fgShrimp;
            }
        }
        fgFishSum += fgFish;
        fgShrimpSum += fgShrimp;
        if (fgFish <= 2)
            ++quietFgFishTicks;
    }
    std::cout << "Whale Fall Pass 1 (60s, seed 42): avgFgFish=" << (float(fgFishSum) / ticks)
              << " avgFgShrimp=" << (float(fgShrimpSum) / ticks)
              << " quietFgPct=" << (100.f * quietFgFishTicks / ticks) << "%\n";
    require(float(fgFishSum) / ticks < 5.f && float(fgShrimpSum) / ticks < 5.5f,
            "Whale Fall foreground remains noticeably quieter over time");

    // 3D spatial separation: overlapping rear and foreground fish cross without colliding.
    Simulation cross(42);
    cross.setBiome(6);
    cross.loadGroups({{1, Species::Shoal, 2, 0, 1.f}});
    auto &a = cross.creatures[0], &b = cross.creatures[1];
    a.depth = a.depthTarget = .14f;
    b.depth = b.depthTarget = .84f;
    a.projection = whaleSwimmerScale(a.depth);
    b.projection = whaleSwimmerScale(b.depth);
    a.p = b.p = {900.f, 450.f};
    a.v = b.v = {};
    a.size = b.size = 1.f;
    a.age = b.age = 80.f;
    require(std::abs(physicalScale(a) - physicalScale(b)) < 1e-5f &&
                creatureScale(b) > creatureScale(a) * 1.6f,
            "physical emitter scale stays invariant across Whale Fall perspective");
    cross.step(1.f / 60);
    require(length(a.p - b.p) < 1.f, "Whale Fall fish separated in Z do not collide in projection");

    // Verify cold-water distance absorption makes far fish dimmer/cooler than near fish at equal glow.
    cross.groups.front().colorSlot = 3;
    cross.marineSnow.clear();
    cross.bonePlumes.clear();
    for (size_t i = 2; i < cross.creatures.size(); ++i)
        cross.creatures[i].cooldown = 10.f;
    a.whaleGlow = b.whaleGlow = .75f;
    a.angle = b.angle = a.bodyYaw = b.bodyYaw = a.bodyPitch = b.bodyPitch = a.phase = b.phase = 0.f;
    a.p = {700.f, 220.f};
    b.p = {1100.f, 220.f};
    Camera cam{};
    Scene scene;
    scene.build(cross, cam, 0, false, -1, 0);
    auto avgRgb = [&](V2 centre) {
        V2 sc = cam.screen(centre);
        float r = 0, g = 0, bl = 0;
        int n = 0;
        for (const auto &v : scene.mesh.vertices) {
            if (v.u >= 1.5f && v.a > .15f && std::abs(v.x - sc.x) < 40.f && std::abs(v.y - sc.y) < 40.f) {
                r += v.r;
                g += v.g;
                bl += v.b;
                ++n;
            }
        }
        return std::array<float, 4>{n ? r / n : 0.f, n ? g / n : 0.f, n ? bl / n : 0.f, float(n)};
    };
    auto farCol = avgRgb(a.p);
    auto nearCol = avgRgb(b.p);
    require(farCol[3] > 0 && farCol[3] == nearCol[3] && farCol[2] < nearCol[2] &&
                farCol[0] / std::max(1e-5f, farCol[2]) < nearCol[0] / std::max(1e-5f, nearCol[2]),
            "distant Whale Fall swimmers fade and cool through abyssal water");

    // Bone occlusion for picking: front skull/ribs occlude <0.58, open water returns -1, rear bone <0.28.
    auto openHit = whaleBoneAt({900.f, 120.f}, cross.width);
    require(!openHit.front() && !openHit.rear() && openHit.occlusionDepth() < 0.f,
            "open water above skeleton has no bone occlusion");
    bool foundFront = false, foundRearOnly = false;
    for (float y = 520.f; y <= 880.f; y += 20.f) {
        for (float x = 350.f; x <= 1450.f; x += 25.f) {
            auto hit = whaleBoneAt({x, y}, cross.width);
            if (hit.front() && hit.occlusionDepth() == .58f)
                foundFront = true;
            if (!hit.front() && hit.rear() && hit.occlusionDepth() == .28f)
                foundRearOnly = true;
        }
    }
    require(foundFront && foundRearOnly, "whaleBoneAt distinguishes front and rear bone layers for picking");

    // Biome switch clears Whale Fall projection when moving to a non-projected habitat.
    cross.setBiome(4);
    require(cross.creatures[0].projection == 1.f && cross.creatures[1].projection == 1.f,
            "leaving Whale Fall clears fish perspective");
}

static void testWhaleSquidExcursions() {
    Simulation sim(42);
    sim.setBiome(6);
    sim.loadGroups(Simulation::defaultBiomeGroups(6));
    std::vector<size_t> squids;
    for (size_t i = 0; i < sim.creatures.size(); ++i)
        if (sim.creatures[i].species == Species::Squid)
            squids.push_back(i);
    require(squids.size() == 2, "Whale Fall has two Vespera Squid");
    require(sim.creatures[squids[0]].depthStage != sim.creatures[squids[1]].depthStage,
            "the two Whale Fall squid start on distinct depth planes");

    require(!sim.whaleBones.empty() && sim.whaleBones.distance({1040.f, 455.f}, 5.f) < 14.f &&
                sim.whaleBones.distance({920.f, 470.f}, 15.f) < 14.f &&
                sim.whaleBones.distance({995.f, 680.f}, -30.f) > 100.f,
            "WhaleBoneField flags solid dorsal spine and upper ribs while keeping hollow chest open");

    std::array<float, 2> minDepth{1.f, 1.f}, maxDepth{-1.f, -1.f};
    std::array<int, 2> stageMask{};
    int midBandTicks = 0, rearOrDeepTicks = 0, emptyFgSquidTicks = 0;
    constexpr int ticks = 210 * 30;
    for (int t = 0; t < ticks; ++t) {
        std::array<float, 2> prevD{sim.creatures[squids[0]].depth, sim.creatures[squids[1]].depth};
        sim.step(1.f / 30);
        int fgSquid = 0;
        for (int k = 0; k < 2; ++k) {
            const auto &c = sim.creatures[squids[size_t(k)]];
            minDepth[size_t(k)] = std::min(minDepth[size_t(k)], c.depth);
            maxDepth[size_t(k)] = std::max(maxDepth[size_t(k)], c.depth);
            stageMask[size_t(k)] |= 1 << c.depthStage;
            require(std::abs(c.depth - prevD[size_t(k)]) < .012f,
                    "Whale Fall squid depth transitions stay calm and unhurried");
            require(std::abs(c.projection - whaleSquidScale(c.depth)) < 1e-4f,
                    "Whale Fall squid projection matches whaleSquidScale");
            require(std::abs(c.zFacing) <= .56f,
                    "Whale Fall squid keeps a gentle geometric 3/4 turn into depth");
            require(!c.arms.empty() && length(c.arms[0].pos[0] - c.p) < 28.f * creatureScale(c) + 2.f,
                    "Whale Fall squid arms stay anchored to the foreshortened head crown");
            {
                float phys = physicalScale(c), sc = creatureScale(c);
                float margin = std::max(bodyRadius(c), 24.f * phys) + 16.f;
                float py = clamp(-(c.squidBackward ? -1.f : 1.f) * c.zFacing, -.56f, .56f);
                float px = std::sqrt(std::max(0.f, 1.f - py * py));
                for (float bx : {12.f, -18.f, -44.f}) {
                    V2 pt = c.p + rotate({bx * px * sc, 0.f}, c.angle);
                    float ptZ = whaleZ(c.depth) - bx * py * phys;
                    require(sim.whaleBones.distance(pt, ptZ) >= margin - 2.f,
                            "Whale Fall squid head, mantle and fins never clip through solid bone");
                }
            }
            if (c.depth >= .28f && c.depth < .58f)
                ++midBandTicks;
            if (c.depth < .28f)
                ++rearOrDeepTicks;
            if (c.depth >= .58f)
                ++fgSquid;
        }
        if (fgSquid == 0)
            ++emptyFgSquidTicks;
    }
    std::cout << "Whale Fall Pass 2 (210s, seed 42): depthRanges=([" << minDepth[0] << "," << maxDepth[0]
              << "],[" << minDepth[1] << "," << maxDepth[1]
              << "]) midPct=" << (50.f * midBandTicks / ticks) << "% rearDeepPct=" << (50.f * rearOrDeepTicks / ticks)
              << "% emptyFgSquidPct=" << (100.f * emptyFgSquidTicks / ticks) << "%\n";
    for (int k = 0; k < 2; ++k) {
        int visitedPlanes = ((stageMask[size_t(k)] & 1) != 0) + ((stageMask[size_t(k)] & 2) != 0) +
                            ((stageMask[size_t(k)] & 4) != 0) + ((stageMask[size_t(k)] & 8) != 0);
        require(visitedPlanes >= 2 && (maxDepth[size_t(k)] - minDepth[size_t(k)]) > .35f,
                "each Whale Fall squid freely wanders across multiple depth planes");
    }
    require(midBandTicks > ticks / 5 && rearOrDeepTicks > ticks / 10,
            "Whale Fall squid spend meaningful time on mid bone-exploring and rear planes");

    // Whale Fall DepthPreference controls (Shoal, Shrimp, Squid) and wider Squid size range (0.60x..2.60x).
    {
        using Depth = DepthPreference;
        Simulation pref(42);
        pref.setBiome(6);
        pref.loadGroups(Simulation::defaultBiomeGroups(6));
        require(supportsDepthPreference(6, Species::Shoal) && supportsDepthPreference(6, Species::Shrimp) &&
                    supportsDepthPreference(6, Species::Squid) && !supportsDepthPreference(6, Species::Eel),
                "Whale Fall exposes depth preferences for shoal, shrimp and squid");
        uint32_t shoalId = pref.groups[0].id, shrimpId = pref.groups[1].id, squidId = pref.groups[2].id;
        pref.updateGroupDepth(shoalId, Depth::Far);
        pref.updateGroupDepth(shrimpId, Depth::Mid);
        pref.updateGroupDepth(squidId, Depth::Near);
        pref.updateGroupSize(squidId, 2.50f);
        auto cfg = defaultTankConfig(42, 6);
        cfg.groups = pref.groups;
        auto parsed = parseTankConfig(serializeTankConfig(cfg));
        require(parsed && parsed->groups == cfg.groups &&
                    std::abs(parsed->groups[2].sizeGuide - 2.50f) < .01f,
                "Whale Fall depth preferences and large squid size round trip in tank config");
        applyTankConfig(pref, *parsed);
        for (const auto &c : pref.creatures) {
            if (c.groupId == shoalId)
                require(c.depth < .28f, "Far Whale Fall shoal starts behind the skeleton");
            if (c.groupId == shrimpId)
                require(c.depth >= .32f && c.depth <= .64f, "Mid Whale Fall shrimp start in midwater/chest");
            if (c.groupId == squidId)
                require(c.depth >= .68f && c.size > 1.8f, "Near giant Whale Fall squid starts large in foreground");
        }
        // Live edit squid to Mid and step 60s: giant 2.5x squid smoothly glides into midwater without clipping.
        pref.updateGroupDepth(squidId, Depth::Mid);
        for (int i = 0; i < 60 * 30; ++i) {
            pref.step(1.f / 30);
            for (const auto &c : pref.creatures) {
                if (c.groupId != squidId)
                    continue;
                V2 n;
                require(pref.clearance(bodyCentre(c), n, c.depth) >= bodyRadius(c) - 1.5f,
                        "giant 2.5x Whale Fall squid stays clear of tank bounds and skull");
                float margin = std::max(bodyRadius(c), 24.f * physicalScale(c)) + 16.f;
                require(pref.whaleBones.distance(c.p, whaleZ(c.depth)) >= margin - 2.f,
                        "giant 2.5x Whale Fall squid never clips into ribs or spine");
            }
        }
        for (const auto &c : pref.creatures)
            if (c.groupId == squidId)
                require(c.depth >= .28f && c.depth <= .60f,
                        "live Mid depth preference guides Whale Fall squid smoothly into the mid plane");
        // Roaming squid explores widely across depth.
        pref.updateGroupDepth(squidId, Depth::Roaming);
        float lo = 1.f, hi = -1.f;
        for (int i = 0; i < 90 * 30; ++i) {
            pref.step(1.f / 30);
            for (const auto &c : pref.creatures)
                if (c.groupId == squidId) {
                    lo = std::min(lo, c.depth);
                    hi = std::max(hi, c.depth);
                }
        }
        require(hi - lo > .28f, "Roaming Whale Fall squid actively wanders across planes");
    }

    // Verify per-vertex bone depth spans mantle-to-arms cleanly during a rib crossing,
    // and that a deep squid ignores foreground glass taps and resets cleanly on biome switch.
    Simulation probe(42);
    probe.setBiome(6);
    probe.loadGroups({{1, Species::Squid, 1, 5, 1.f}});
    auto &sq = probe.creatures.front();
    sq.depth = .45f;
    sq.projection = whaleSquidScale(sq.depth);
    sq.zFacing = -.48f;
    sq.squidBackward = true;
    sq.angle = 0.f;
    sq.p = {920.f, 440.f};
    sq.age = 100.f;
    sq.whaleGlow = .75f;
    probe.marineSnow.clear();
    probe.bonePlumes.clear();
    Camera cam{};
    Scene scene;
    scene.build(probe, cam, 0, false, -1, 0);
    float minV = 1e9f, maxV = -1e9f;
    int boneTested = 0;
    for (const auto &v : scene.mesh.vertices) {
        if (v.u > 1.5f && v.u < 2.5f && v.a > 0.f && v.v > 256.f) {
            minV = std::min(minV, v.v);
            maxV = std::max(maxV, v.v);
            ++boneTested;
        }
    }
    require(boneTested > 100 && (maxV - minV) > 12.f,
            "bone-crossing Whale Fall squid carries continuous per-vertex Z from mantle to arms");

    sq.depth = -.32f;
    sq.depthStage = 3;
    sq.projection = whaleSquidScale(sq.depth);
    sq.cephMode = CephMode::FinHover;
    sq.fear = 0.f;
    probe.tapGlass(sq.p);
    require(sq.cephMode != CephMode::InkDart && sq.fear == 0.f,
            "a Whale Fall squid lingering far beyond the skeleton ignores foreground glass taps");
    probe.setBiome(4);
    require(sq.depth >= .46f && sq.projection == 1.f && sq.depthStage == 0 && sq.zFacing == 0.f,
            "leaving Whale Fall resets squid excursion depth and projection");
}

static void testWhaleBoneFeeding() {
    Simulation sim(42);
    sim.setBiome(6);
    sim.loadGroups(Simulation::defaultBiomeGroups(6));

    // 1. Eelpout near-apron home plane clears the frontmost flipper phalanges (z ≈ +262.6).
    for (const auto &c : sim.creatures)
        if (c.species == Species::Eel)
            require(whaleZ(c.eelHomeDepth) > 264.f,
                    "Whale Fall eelpout near-apron plane clears the front flipper bones");

    // 2. Verify real mesh-derived bone feeding patches exist, including the whale's eye socket.
    require(sim.bonePatches.size() >= 8, "Whale Fall derives bone-surface feeding patches from the mesh");
    int eyePatches = 0;
    for (const auto &patch : sim.bonePatches) {
        require(patch.occupant == 0, "bone patches start unoccupied");
        if (patch.kind == 0) {
            ++eyePatches;
            require(patch.p.x > 580.f && patch.p.x < 750.f && patch.p.y > 650.f && patch.p.y < 735.f &&
                        patch.depth >= .58f,
                    "eye-socket patches sit on the visible orbital floor ledge");
        }
    }
    require(eyePatches >= 1, "Whale Fall includes eye-socket feeding patches");

    // 3. Run 90s of default Whale Fall and verify shrimp reserve, land, pick, shift, and release
    //    (including inside the eye socket!) without crowding or leaking occupancy.
    int boneLandedTicks = 0, eyeLandedTicks = 0, maxConcurrent = 0;
    for (int t = 0; t < 90 * 30; ++t) {
        sim.step(1.f / 30);
        int occupied = 0, eyeOcc = 0;
        for (size_t pi = 0; pi < sim.bonePatches.size(); ++pi) {
            const auto &p = sim.bonePatches[pi];
            if (p.occupant != 0) {
                ++occupied;
                if (p.kind == 0)
                    ++eyeOcc;
                int claimants = 0;
                for (const auto &c : sim.creatures)
                    if (c.bonePatch == int(pi)) {
                        ++claimants;
                        require(c.id == p.occupant, "bone patch occupant matches creature reservation");
                    }
                require(claimants == 1, "every reserved bone patch has exactly one shrimp claimant");
            }
        }
        require(occupied <= 4 && eyeOcc <= 1, "bone feeding stays spread out with at most one shrimp in the eye socket");
        maxConcurrent = std::max(maxConcurrent, occupied);
        for (const auto &c : sim.creatures) {
            if (c.species != Species::Shrimp)
                continue;
            float bDist = sim.whaleBones.distance(c.p, whaleZ(c.depth));
            if (c.swimming) {
                if (c.bonePatch < 0) {
                    require(bDist >= 5.f * creatureScale(c),
                            "free-swimming Whale Fall shrimp keeps clear of solid 3D bone");
                } else {
                    const auto &patch = sim.bonePatches[size_t(c.bonePatch)];
                    float d3 = std::max(length(patch.p - c.p), std::abs(whaleZ(c.depth) - patch.z));
                    if (d3 > 52.f)
                        require(bDist >= 5.f * creatureScale(c),
                                "transiting Whale Fall shrimp steers around skull and ribs instead of clipping");
                }
            } else if (c.bonePatch >= 0) {
                ++boneLandedTicks;
                const auto &patch = sim.bonePatches[size_t(c.bonePatch)];
                if (patch.kind == 0)
                    ++eyeLandedTicks;
                float footY = c.p.y + 7.5f * creatureScale(c);
                require(std::abs(footY - patch.p.y) < 18.f && std::abs(c.depth - patch.depth) < .01f,
                        "bone-perched shrimp plants its legs on the actual bone ledge");
            } else {
                require(bDist >= 5.f * creatureScale(c),
                        "seabed-resting Whale Fall shrimp does not sit inside solid bone");
            }
        }
    }
    std::cout << "Whale Fall Pass 3 (90s, seed 42): boneLandedTicks=" << boneLandedTicks
              << " eyeLandedTicks=" << eyeLandedTicks << " maxConcurrent=" << maxConcurrent << "\n";
    require(boneLandedTicks > 150 && eyeLandedTicks > 30,
            "shrimp actively land and feed on the whale bones including inside the eye socket");

    // 4. Bone-perched shrimp disturb zero seabed silt and release cleanly on glass tap & resize.
    Simulation siltProbe(42);
    siltProbe.setBiome(6);
    siltProbe.loadGroups({{1, Species::Shrimp, 4, 4, 1.f}});
    siltProbe.creatures.resize(1);
    int eyeIdx = -1;
    for (size_t pi = 0; pi < siltProbe.bonePatches.size(); ++pi)
        if (siltProbe.bonePatches[pi].kind == 0) {
            eyeIdx = int(pi);
            break;
        }
    require(eyeIdx >= 0, "eye socket patch available for silt and interruption probe");
    auto &sh = siltProbe.creatures.front();
    auto &eyePatch = siltProbe.bonePatches[size_t(eyeIdx)];
    eyePatch.occupant = sh.id;
    sh.bonePatch = eyeIdx;
    sh.depth = eyePatch.depth;
    sh.projection = whaleShrimpScale(sh.depth);
    sh.p = {eyePatch.p.x, eyePatch.p.y - 7.5f * creatureScale(sh)};
    sh.destination = sh.p;
    sh.swimming = false;
    sh.rest = 10.f;
    sh.siltCooldown = 0.f;
    siltProbe.sediment.clear();
    for (int i = 0; i < 60; ++i)
        siltProbe.step(1.f / 60);
    require(siltProbe.sediment.empty(), "bone-grazing shrimp never kicks up seabed silt");
    siltProbe.tapGlass(sh.p);
    siltProbe.step(1.f / 60);
    require(sh.bonePatch == -1 && eyePatch.occupant == 0,
            "startling a bone-grazing shrimp releases its reserved patch cleanly");
    siltProbe.resizeHabitat(2200.f);
    for (const auto &c : siltProbe.creatures)
        require(c.bonePatch == -1, "habitat resize resets active bone patch indices safely");

    // 5. Verify a Far Whale Fall squid cruises behind the ribcage without clipping.
    Simulation farSq(42);
    farSq.setBiome(6);
    farSq.loadGroups({{1, Species::Squid, 2, 5, 1.f}});
    farSq.updateGroupDepth(farSq.groups.front().id, DepthPreference::Far);
    applyTankConfig(farSq, [&] {
        auto cfg = defaultTankConfig(42, 6);
        cfg.groups = farSq.groups;
        return cfg;
    }());
    int behindRibsTicks = 0;
    for (int i = 0; i < 60 * 30; ++i) {
        farSq.step(1.f / 30);
        for (const auto &c : farSq.creatures) {
            require(c.depth < -.18f, "Far Whale Fall squid stays cleanly behind the rear ribs");
            if (c.p.x > 680.f && c.p.x < 1260.f && c.p.y > 390.f)
                ++behindRibsTicks;
        }
    }
    require(behindRibsTicks > 30, "Far Whale Fall squid visibly crosses behind the ribcage");
}

static void testWhaleSnowAndEel() {
    Simulation sim(42);
    sim.setBiome(6);
    sim.loadGroups({{1, Species::Squid, 1, 5, 1.f}, {2, Species::Eel, 2, 4, 1.f}});
    auto &squid = sim.creatures[0];
    squid.p = {900.f, 420.f};
    squid.depth = .65f;
    squid.projection = whaleSquidScale(squid.depth);
    squid.whaleGlow = .75f;
    squid.age = 10.f;
    sim.marineSnow.resize(3);
    // Same-depth flake right beside the squid, far-depth flake at same screen XY, and distant XY flake.
    sim.marineSnow[0] = {{915.f, 425.f}, 5.f, 30.f, .65f, 0, 0.f, 0.f, 0.f, 0.f};
    sim.marineSnow[1] = {{915.f, 425.f}, 5.f, 30.f, .10f, 0, 0.f, 0.f, 0.f, 0.f};
    sim.marineSnow[2] = {{200.f, 200.f}, 5.f, 30.f, .65f, 0, 0.f, 0.f, 0.f, 0.f};
    sim.step(1.f / 60);
    require(sim.marineSnow[0].illumination > .35f && sim.marineSnow[0].lightB > sim.marineSnow[0].lightR,
            "Whale Fall marine snow catches 3D bioluminescent light and tint at the creature's depth");
    require(sim.marineSnow[1].illumination == 0.f && sim.marineSnow[2].illumination == 0.f,
            "Whale Fall marine snow at other depths or distant screen positions stays unlit");
    require(length(sim.currentAtDepth({900.f, 450.f}, .1f) - sim.currentAtDepth({900.f, 450.f}, .9f)) > 2.f,
            "Whale Fall carries near and far marine snow with distinct depth shear");

    // Verify Whale Fall eelpout glow stays restrained across a full swell period.
    float maxEelGlow = 0.f;
    for (int i = 0; i < 70 * 15; ++i) {
        sim.step(1.f / 15);
        for (const auto &c : sim.creatures)
            if (c.species == Species::Eel)
                maxEelGlow = std::max(maxEelGlow, c.whaleGlow);
    }
    require(maxEelGlow < .68f, "Whale Fall eelpout glow stays ghostly and subdued across swells");
}

static void testWhalePredatorReactions() {
    // 1. Shoal fish flee an approaching Squid on the same 3D depth plane, but ignore one far behind.
    Simulation sqSim(42);
    sqSim.setBiome(6);
    sqSim.loadGroups({{1, Species::Squid, 1, 5, 1.f}, {2, Species::Shoal, 8, 1, 1.f}});
    sqSim.creatures.resize(3); // 1 squid + 2 shoal fish
    auto &squid = sqSim.creatures[0];
    auto &nearFish = sqSim.creatures[1];
    auto &farFish = sqSim.creatures[2];
    squid.p = {820.f, 360.f};
    squid.v = {55.f, 0.f};
    squid.depth = squid.depthTarget = .70f;
    squid.projection = whaleSquidScale(squid.depth);
    squid.swimDrive = .6f;
    nearFish.p = {925.f, 360.f};
    nearFish.v = {-25.f, 0.f};
    nearFish.depth = nearFish.depthTarget = .70f;
    nearFish.projection = whaleSwimmerScale(nearFish.depth);
    nearFish.fear = 0.f;
    farFish.p = {925.f, 360.f};
    farFish.v = {-25.f, 0.f};
    farFish.depth = farFish.depthTarget = .12f;
    farFish.projection = whaleSwimmerScale(farFish.depth);
    farFish.fear = 0.f;
    for (int i = 0; i < 12; ++i)
        sqSim.step(1.f / 60);
    require(nearFish.fear > .42f, "shoal fish strongly reacts to an approaching squid on the same depth plane");
    require(farFish.fear < .05f, "shoal fish ignores a squid cruising on a distant 3D depth plane");

    // 2. Shoal fish and shrimp react warily to an approaching Eelpout on the same 3D depth plane.
    Simulation eelSim(42);
    eelSim.setBiome(6);
    eelSim.loadGroups({{1, Species::Eel, 1, 4, 1.f}, {2, Species::Shoal, 8, 1, 1.f}, {3, Species::Shrimp, 4, 4, 1.f}});
    Creature eel = eelSim.creatures[0];
    Creature fish{}, shrimp{};
    for (const auto &c : eelSim.creatures) {
        if (c.species == Species::Shoal && fish.id == 0)
            fish = c;
        if (c.species == Species::Shrimp && shrimp.id == 0)
            shrimp = c;
    }
    eelSim.creatures = {eel, fish, shrimp};
    auto &e = eelSim.creatures[0];
    auto &f = eelSim.creatures[1];
    auto &s = eelSim.creatures[2];
    e.p = {1320.f, 840.f};
    e.v = {40.f, 0.f};
    e.depth = .72f;
    e.eelMode = EelMode::Glide;
    e.swimDrive = .65f;
    for (auto &pt : e.trail)
        pt = e.p;
    f.p = {1405.f, 830.f};
    f.v = {-18.f, 0.f};
    f.depth = f.depthTarget = .72f;
    f.projection = whaleSwimmerScale(f.depth);
    f.fear = 0.f;
    s.p = {1390.f, 865.f};
    s.v = {};
    s.depth = s.depthTarget = .72f;
    s.projection = whaleShrimpScale(s.depth);
    s.swimming = false;
    s.bonePatch = -1;
    s.rest = 8.f;
    s.fear = 0.f;
    for (int i = 0; i < 15; ++i)
        eelSim.step(1.f / 60);
    require(f.fear > .25f, "shoal fish reacts warily to an approaching Ghost Eelpout at the same depth");
    require(s.fear > .22f && s.swimming, "glass shrimp startles and flicks away from an approaching Eelpout");
}

static void testMangroveSnookPromotion() {
    // 1. Mangrove Roots visitor appears more frequently and varies across multiple non-foreground depths.
    Simulation mg(42);
    mg.setBiome(7);
    mg.loadGroups(Simulation::defaultBiomeGroups(7));
    require(!mg.nurseryVisitor.passing() && mg.nurseryVisitor.age >= -14.f,
            "Mangrove Roots visitor starts with a shorter calm lead-in");
    std::vector<float> passDepths;
    std::array<int, 4> styleCounts{};
    bool wasPassing = false;
    for (int i = 0; i < 360 * 30; ++i) {
        mg.step(1.f / 30);
        if (mg.nurseryVisitor.passing()) {
            require(mg.nurseryVisitor.depth >= .05f && mg.nurseryVisitor.depth <= .74f,
                    "Mangrove Roots visitor spans distant background to inner channel without entering foreground");
            if (!wasPassing) {
                passDepths.push_back(mg.nurseryVisitor.depth);
                ++styleCounts[size_t(mg.nurseryVisitor.style % 4u)];
            }
        }
        wasPassing = mg.nurseryVisitor.passing();
    }
    require(passDepths.size() >= 6, "Mangrove Roots snook makes frequent visits over several minutes");
    float minD = *std::min_element(passDepths.begin(), passDepths.end());
    float maxD = *std::max_element(passDepths.begin(), passDepths.end());
    int distinctStyles = 0;
    for (int sc : styleCounts)
        distinctStyles += sc > 0;
    require(minD < .24f && maxD - minD > .30f && distinctStyles >= 3,
            "Mangrove Roots snook uses distant background lanes and varied routes/motions");

    // 2. Mangrove Snook is promoted to a Studio-selectable species that persists and swims cleanly across biomes.
    for (int b : {0, 1, 4, 6, 7}) {
        Simulation sim(42);
        sim.setBiome(b);
        sim.loadGroups(Simulation::defaultBiomeGroups(b));
        require(sim.addGroup(Species::Snook), "user can add Mangrove Snook to other biomes via Studio");
        const auto &snookGroup = sim.groups.back();
        require(snookGroup.species == Species::Snook, "added group is Mangrove Snook");
        if (b == 0 || b == 1 || b == 6 || b == 7)
            require(supportsDepthPreference(b, Species::Snook),
                    "promoted Snook supports Studio depth preferences in layered biomes");
        auto cfg = defaultTankConfig(42, b);
        cfg.groups = sim.groups;
        auto parsed = parseTankConfig(serializeTankConfig(cfg));
        require(parsed && parsed->groups.size() == cfg.groups.size() &&
                    parsed->groups.back().species == Species::Snook,
                "Mangrove Snook group persists and reloads cleanly in tank config");
        for (int t = 0; t < 180; ++t) {
            sim.step(1.f / 30);
            for (const auto &c : sim.creatures) {
                if (c.species != Species::Snook)
                    continue;
                require(std::isfinite(c.p.x) && std::isfinite(c.p.y) && std::isfinite(c.depth),
                        "promoted Snook maintains finite 3D state across biomes");
                if (b == 7)
                    require(c.depth <= .75f, "user-added Mangrove Snook stays behind Mangrove foreground roots");
                if (b == 6)
                    require(sim.whaleBones.distance(c.p, whaleZ(c.depth)) >= 4.f,
                            "user-added Snook steers clear of Whale Fall bones");
            }
        }
    }
}

static void testSediment() {
    Simulation sim(42);
    sim.setBiome(6);
    sim.loadGroups({{1, Species::Shrimp, 1, 1, 1.f}});
    constexpr float dt = 1.f / 60;
    auto kick = [&](float height) {
        auto &c = sim.creatures.front();
        c.p = {315.f, sim.surfaceFloor(315.f, c.depth) - height};
        c.v = {};
        c.swimming = false;
        c.rest = c.siltCooldown = 0;
        sim.step(dt);
    };
    kick(230.f);
    require(sim.sediment.empty(), "no silt from a shrimp in open water");
    kick(28.f);
    require(sim.sediment.size() == 1, "one puff on push-off");
    auto before = sim.sediment.front();
    require(before.count > 1 && before.count <= before.grains.size(), "bounded silt particle burst");
    for (size_t i = 0; i < before.count; ++i) {
        auto p = before.grains[i].p;
        require(std::abs(p.y + 1.f - sim.surfaceFloor(p.x, before.depth)) < .01f,
                "silt starts on the projected floor");
    }
    sim.loadGroups({});
    for (int i = 0; i < 60; ++i)
        sim.step(dt);
    require(!sim.sediment.empty() && sim.sediment.front().count > 1, "silt stays suspended after release");
    const auto &cloud = sim.sediment.front();
    float low = 0, high = 0;
    for (size_t i = 0; i < cloud.count; ++i) {
        float rise = before.grains[0].p.y - cloud.grains[i].p.y;
        if (!i)
            low = high = rise;
        low = std::min(low, rise);
        high = std::max(high, rise);
    }
    require(high > 5.f && high - low > 2.f, "individual grains rise to different heights");
    auto floating = cloud;
    sim.resizeHabitat(2 * sim.width);
    for (size_t i = 0; i < floating.count; ++i)
        require(std::abs(sim.sediment.front().grains[i].p.x - 2 * floating.grains[i].p.x) < .01f,
                "each grain follows habitat resize");
    for (int i = 0; i < 110; ++i)
        sim.step(.1f);
    require(sim.sediment.empty(), "sediment settles and expires");
    sim.sediment.push_back(before);
    sim.setBiome(5);
    require(sim.sediment.empty(), "biome changes clear sediment");
}

static void testWater() {
    Simulation water(42);
    water.loadGroups({});
    constexpr float dt = 1.f / 60.f;
    V2 p{900, 562.5f};
    water.releaseNutrients(p);
    auto &mote = water.foodMotes.front();
    auto &snow = water.marineSnow.front();
    mote.p = snow.p = p;
    mote.age = snow.age = 2;
    water.tapGlass(p - V2{30, 0});
    water.step(dt);
    V2 drift = water.current(p) * dt;
    require(drift.x > .45f, "glass tap displaces nearby water outwards");
    require(length(mote.p - (p + drift)) < .001f && length(mote.p - water.blooms.front().p) < .001f,
            "food particles and bloom centre share the local current");
    V2 localDrift = water.currentAtDepth(p, snow.depth) * dt;
    require(length(snow.p - p - localDrift - V2{0, (2 + 5 * snow.depth) * dt}) < .001f,
            "marine snow settles relative to water at its depth");
    require(length(water.currentAtDepth(p, .1f) - water.currentAtDepth(p, .9f)) > 5.f,
            "the deep carries near and distant snow in different currents");
    water.resizeHabitat(2 * worldW);
    require(std::abs(mote.p.x - 2 * (p.x + drift.x)) < .001f, "resizing preserves particle locations");
    water.currentStrength = 0;
    V2 still = mote.p;
    water.setBiome(1);
    float iceY = snow.p.y;
    water.step(dt);
    require(length(mote.p - still) == 0 && snow.p.y < iceY, "ice rises through still water");
    snow.age = snow.lifetime;
    water.step(dt);
    require(snow.age == 0 && snow.opacity(water.width) == 0 && snow.p.x >= 0 && snow.p.x < water.width,
            "replacement motes fade in within the resized habitat");

    Simulation pulse(42);
    pulse.loadGroups({{1, Species::Medusa, 1, 1, 1.f}});
    auto &bell = pulse.creatures.front();
    bell.angle = 0;
    bell.activity = 1;
    bell.p = p - V2{0, bodyRadius(bell) * 1.55f};
    Simulation control(42);
    control.loadGroups({});
    pulse.step(dt);
    control.step(dt);
    auto wash = [&](V2 q) { return pulse.current(q) - control.current(q); };
    require(wash(p).y > 1 && wash(p + V2{60, 0}).y < 0 && length(wash(p + V2{300, 0})) == 0,
            "bell jet produces local downwash with a return flow");
    pulse.loadGroups({});
    for (int i = 0; i < 120; ++i) {
        pulse.step(dt);
        control.step(dt);
    }
    require(wash(p).y > 0 && wash(p).y < .1f, "wake decays after the swimmer leaves");

    control.plants = {{900, 150, 0, 1, 1}};
    control.stirring = true;
    control.stirAt = {900, control.surfaceFloor(900, 1.f)};
    control.step(dt);
    auto bend = control.plants.front().sway;
    require(bend.stem > bend.tip && bend.tip > 0, "the stem leans before the tip follows");
    control.currentStrength = 0;
    for (int i = 0; i < 120; ++i)
        control.step(dt);
    require(control.plants.front().sway.stem < .001f, "plant relaxes in calm water");

    Simulation forest(42);
    forest.setBiome(5);
    forest.loadGroups({});
    forest.fieldAccelerator = [](Simulation &, float) { return true; }; // No nutrients needed here.
    for (float width : {worldW, 2.f * worldW}) {
        forest.resizeHabitat(width);
        const Kelp *left = nullptr, *right = nullptr;
        for (const auto &k : forest.kelp) {
            if (k.depth < .7f || k.height < 900.f)
                continue;
            if (!left || k.nodes.front().x < left->nodes.front().x)
                left = &k;
            if (!right || k.nodes.front().x > right->nodes.front().x)
                right = &k;
        }
        require(left && right && left != right, "tall foreground kelp at opposite edges");
        // Allow brief disagreement where the swell turns, but the stands
        // should travel together through most of each stroke.
        int together = 0;
        for (int i = 0; i < 300; ++i) {
            float a = left->nodes[23].x, b = right->nodes[23].x;
            forest.step(.1f);
            if (i >= 60 && (left->nodes[23].x - a) * (right->nodes[23].x - b) > 0)
                ++together;
        }
        require(together > 210, "opposite stands of kelp follow the same swell");
    }
}
int main() {
    try {
        testWhaleMesh();
        testBellContact();
        testDeepMedusae();
        testDepthPreferences();
        testDeepPlantLighting();
        testBellLight();
        testDeepFish();
        testSulphurSpiresDepth();
        testRibbonRoutes();
        testEelpout();
        testRibPassage();
        testWhaleFallDepth();
        testWhaleSquidExcursions();
        testWhaleBoneFeeding();
        testWhaleSnowAndEel();
        testWhalePredatorReactions();
        testMangroveSnookPromotion();
        testOctopusCamouflage();
        testLairPerches();
        testLairFootholds();
        testLairTurn();
        testCentralDive();
        testSediment();
        testVisitor();
        testSilverTide();
        testTurtle();
        testSeal();
        testShoalModels();
        testRipple();
        testShark();
        testNurseryEncounter();
        testWater();
        Simulation a(42), b(42);
        auto speciesIndex = [](const Simulation &sim, Species species) {
            return std::find_if(sim.creatures.begin(), sim.creatures.end(),
                                [&](const Creature &c) { return c.species == species; }) -
                   sim.creatures.begin();
        };
        for (int i = 0; i < 600; i++) {
            a.step(1 / 60.f);
            b.step(1 / 60.f);
        }
        require(a.creatures.size() == 98, "initial population");
        for (size_t i = 0; i < a.creatures.size(); i++)
            require(a.creatures[i].p.x == b.creatures[i].p.x && a.creatures[i].p.y == b.creatures[i].p.y,
                    "seeded fixed-step determinism");
        for (uint32_t seed : {1u, 42u, 917u}) {
            Simulation s(seed);
            for (int step = 0; step < 3600; step++) {
                if (step % 300 == 0)
                    s.feed({400, 500}, 1);
                s.stirring = step % 600 < 180;
                s.stirAt = {900, 500};
                s.step(1 / 60.f);
                for (auto &c : s.creatures) {
                    require(std::isfinite(c.p.x) && std::isfinite(c.p.y) && std::isfinite(c.v.x) &&
                                std::isfinite(c.v.y),
                            "finite creature state");
                    require(c.p.x >= 0 && c.p.x <= worldW && c.p.y >= 0 && c.p.y <= worldH,
                            "world containment");
                    require(c.energy >= 0 && c.energy <= 1, "energy bounds");
                    if (c.cooldown <= 0) {
                        V2 normal;
                        require(s.clearance(bodyCentre(c), normal, c.depth) >= bodyRadius(c) - .2f,
                                "body clears walls, seabed and rocks");
                    }
                }
            }
            for (auto f : s.field)
                require(std::isfinite(f.food) && f.food >= 0 && f.food <= 3 && f.scent >= 0 && f.scent <= 2,
                        "finite, bounded nutrient field");
            std::cout << "Stable for 60 simulated seconds, seed " << seed << ", captures " << s.stats.captures
                      << "\n";
            // All three hunters can be between hatches at the 60-second mark.
            // In that case verify they actually return within the 20-second cooldown.
            for (int i = 0; i < 20 * 60 && !s.stats.counts[size_t(Species::Hunter)]; ++i)
                s.step(1 / 60.f);
            for (const auto &g : s.groups)
                require(s.stats.counts[size_t(g.species)] > 0, "each active biome species survives");
        }
        Simulation f(99);
        for (auto &c : f.field)
            c = {};
        f.feed({900, 500});
        require(f.sample({900, 500}).food > f.sample({100, 100}).food, "localized food injection");
        require(f.foodGradient({850, 500}).x > 0, "food sensing points toward bloom");
        float peak = f.sample({900, 500}).food;
        for (int i = 0; i < 120; i++)
            f.step(1 / 60.f);
        require(f.sample({900, 500}).food < peak, "nutrients disperse and are consumed");
        Simulation fear(1);
        for (auto &c : fear.creatures)
            c.cooldown = 100;
        fear.creatures[0].cooldown = 0;
        fear.creatures[0].p = {900, 500};
        fear.creatures[0].v = {};
        auto &hunter = fear.creatures[speciesIndex(fear, Species::Hunter)];
        require(hunter.species == Species::Hunter, "hunter setup");
        hunter.cooldown = 0;
        hunter.p = {950, 500};
        hunter.v = {};
        fear.step(1 / 60.f);
        require(fear.creatures[0].fear > .5f, "shoal detects predators");
        require(fear.creatures[0].v.x < 0, "shoal escapes predator");
        Simulation exposed(7);
        exposed.plants.clear();
        for (auto &c : exposed.creatures)
            c.cooldown = 100;
        exposed.creatures[0].cooldown = 0;
        exposed.creatures[0].p = {900, exposed.floor(900) - 55};
        exposed.creatures[speciesIndex(exposed, Species::Hunter)].cooldown = 0;
        exposed.creatures[speciesIndex(exposed, Species::Hunter)].p = exposed.creatures[0].p - V2{0, 100};
        Simulation hidden = exposed;
        hidden.plants.push_back({900, 190, 0, 1, 0});
        exposed.step(1 / 60.f);
        hidden.step(1 / 60.f);
        require(exposed.creatures[speciesIndex(exposed, Species::Hunter)].target == 0,
                "hunter sees exposed prey");
        require(hidden.creatures[speciesIndex(hidden, Species::Hunter)].target < 0,
                "plant canopy hides prey");
        Simulation capture(1);
        for (auto &c : capture.creatures)
            c.cooldown = 100;
        auto &prey = capture.creatures[0];
        prey.cooldown = 0;
        prey.p = {900, 500};
        prey.fear = .8f;
        auto &predator = capture.creatures[speciesIndex(capture, Species::Hunter)];
        predator.cooldown = 0;
        predator.p = {905, 500};
        predator.energy = .4f;
        capture.step(1 / 60.f);
        require(prey.cooldown > 0 && capture.stats.captures > 0, "predator captures prey");
        for (int i = 0; i < 1800; i++)
            capture.step(1 / 60.f);
        require(capture.stats.hatches > 0, "recycling returns larvae to ecosystem");
        auto isolated = [](Species species) {
            Simulation sim(42);
            if (species == Species::Squid) {
                sim.setBiome(2);
                sim.loadGroups(Simulation::defaultBiomeGroups(2));
            } else if (species == Species::Octopus) {
                sim.setBiome(3);
                sim.loadGroups(Simulation::defaultBiomeGroups(3));
            }
            for (auto &c : sim.creatures)
                c.cooldown = 1000;
            auto c = *std::find_if(sim.creatures.begin(), sim.creatures.end(),
                                   [&](const Creature &q) { return q.species == species; });
            if (species == Species::Squid || species == Species::Octopus)
                sim.setBiome(0);
            c.cooldown = 0;
            c.size = 1;
            c.age = 100;
            c.p = {900, 550};
            c.v = {};
            c.angle = 0;
            c.phase = 0;
            c.destination = {900, 200};
            c.rest = 100;
            sim.creatures = {c};
            sim.currentStrength = 0;
            sim.rocks.clear();
            return sim;
        };
        for (int wall = 0; wall < 5; wall++) {
            auto sim = isolated(Species::Shoal);
            auto &c = sim.creatures[0];
            c.p = wall == 0   ? V2{42, 500}
                  : wall == 1 ? V2{worldW - 42, 500}
                  : wall == 2 ? V2{900, 50}
                  : wall == 3 ? V2{900, sim.surfaceFloor(900, c.depth) - 20}
                              : V2{42, 50};
            c.v = wall == 0   ? V2{-85, 0}
                  : wall == 1 ? V2{85, 0}
                  : wall == 2 ? V2{0, -85}
                  : wall == 3 ? V2{0, 85}
                              : V2{-70, -70};
            c.angle = std::atan2(c.v.y, c.v.x);
            V2 start = c.p;
            for (int k = 0; k < 240; k++) {
                sim.step(1 / 60.f);
                V2 normal;
                require(sim.clearance(bodyCentre(c), normal, c.depth) >= bodyRadius(c) - .05f,
                        "edge and corner containment");
            }
            std::cout << "Edge " << wall << " displacement " << length(c.p - start) << " speed "
                      << length(c.v) << "\n";
            V2 edgeNormal;
            require(length(c.p - start) > 45 &&
                        sim.clearance(bodyCentre(c), edgeNormal, c.depth) > bodyRadius(c) + 20,
                    "swimmers turn and move clear of edges");
        }
        auto rock = isolated(Species::Shoal);
        rock.rocks = {{{900, 550}, 65, .8f, 1}};
        rock.creatures[0].p = {735, 550};
        rock.creatures[0].v = {85, 0};
        rock.creatures[0].gait = FishGait::Forage;
        rock.creatures[0].locomotionClock = 100;
        rock.creatures[0].desiredSpeed = 40;
        float detour = 0;
        for (int k = 0; k < 360; k++) {
            rock.step(1 / 60.f);
            auto &c = rock.creatures[0];
            V2 normal;
            require(rock.clearance(bodyCentre(c), normal, c.depth) >= bodyRadius(c) - .1f,
                    "rock collision clearance");
            detour = std::max(detour, std::abs(c.p.y - 550));
        }
        std::cout << "Rock detour " << detour << "\n";
        V2 rockNormal;
        require(detour > 35 &&
                    rock.clearance(bodyCentre(rock.creatures[0]), rockNormal, rock.creatures[0].depth) >
                        bodyRadius(rock.creatures[0]) + 15,
                "predictive steering changes course and stays clear of an obstacle");
        auto spacing = isolated(Species::Shoal);
        auto prototype = spacing.creatures[0];
        spacing.creatures.clear();
        for (int i = 0; i < 30; i++) {
            auto c = prototype;
            c.id = i + 1;
            c.size = .8f;
            c.p = {760.f + (i % 6) * 12, 430.f + (i / 6) * 12};
            c.v = {32, 0};
            spacing.creatures.push_back(c);
        }
        for (int k = 0; k < 900; k++)
            spacing.step(1 / 60.f);
        std::vector<float> nearestDistances;
        for (size_t i = 0; i < spacing.creatures.size(); i++) {
            float nearest = 1e6f;
            for (size_t j = 0; j < spacing.creatures.size(); j++)
                if (i != j)
                    nearest = std::min(nearest, length(spacing.creatures[i].p - spacing.creatures[j].p));
            nearestDistances.push_back(nearest);
        }
        std::sort(nearestDistances.begin(), nearestDistances.end());
        std::cout << "Median shoal spacing: " << nearestDistances[15] << "\n";
        require(nearestDistances[15] > 22, "school spreads out instead of collapsing into a clump");
        auto bells = isolated(Species::Medusa);
        auto fish = prototype;
        fish.id = 999;
        fish.depth = fish.depthTarget = bells.creatures[0].depth;
        bells.creatures[0].depthHold = 10.f;
        fish.p = bodyCentre(bells.creatures[0]);
        fish.v = {100, 0};
        bells.creatures.push_back(fish);
        for (int k = 0; k < 360; k++) {
            bells.step(1 / 60.f);
            auto &m = bells.creatures[0];
            auto &f = bells.creatures[1];
            require(length(bodyCentre(m) - bodyCentre(f)) >= bodyRadius(m) + bodyRadius(f) - .2f,
                    "fish never pass through a jellyfish bell");
        }
        auto drifting = isolated(Species::Medusa);
        auto &loose = drifting.creatures.front();
        loose.destination = loose.p + V2{0, 350};
        loose.swimDrive = 0;
        float lowRim = 100, highRim = -100;
        for (int k = 0; k < 360; k++) {
            drifting.step(1 / 60.f);
            MedusaBell shape(loose);
            float tilt = shape.surface(0, 0).y - shape.surface(0, pi).y;
            lowRim = std::min(lowRim, tilt);
            highRim = std::max(highRim, tilt);
        }
        require(lowRim < -3 && highRim > 3, "the drifting skirt keeps rippling between weak pulses");
        require(medusaStroke(.1f * 2 * pi).jet > .9f && medusaStroke(.5f * 2 * pi).jet == 0,
                "medusa thrust only during rapid contraction");
        require(medusaStroke(.2f * 2 * pi).contraction > .99f &&
                    medusaStroke(.32f * 2 * pi).contraction > .92f &&
                    medusaStroke(.9f * 2 * pi).contraction < .1f,
                "medusa holds contraction through thrust follow-through before slow recovery");
        auto pulsing = isolated(Species::Medusa);
        float low = 1e6f, high = 0, maxSpin = 0, yawTravel = 0;
        for (int k = 0; k < 420; k++) {
            float prevYaw = pulsing.creatures[0].bodyYaw;
            pulsing.step(1 / 60.f);
            auto &m = pulsing.creatures[0];
            maxSpin = std::max(maxSpin, std::abs(m.yawVelocity));
            yawTravel += std::abs(std::remainder(m.bodyYaw - prevYaw, 2 * pi));
            if (k > 180) {
                float speed = length(m.v);
                low = std::min(low, speed);
                high = std::max(high, speed);
            }
        }
        std::cout << "Medusa glide/burst speeds: " << low << " / " << high << " axial spin travel: " << yawTravel
                  << "\n";
        require(high > low * 1.65f && high - low > 15,
                "contraction produces burst and glide rather than linear travel");
        require(maxSpin <= .46f && yawTravel > .05f,
                "medusa gently rotates around its vertical axis without excessive spin");
        auto shrimp = isolated(Species::Shrimp);
        auto &swimmer = shrimp.creatures[0];
        swimmer.rest = .1f;
        swimmer.swimming = false;
        swimmer.destination = swimmer.p;
        V2 start = swimmer.p;
        int swimming = 0;
        for (int k = 0; k < 600; k++) {
            shrimp.step(1 / 60.f);
            swimming += swimmer.swimming;
        }
        require(swimming > 120 && length(swimmer.p - start) > 100,
                "shrimp leave a grazing site and swim elsewhere");
        // A shrimp stopped in mid-water drifts with the local water current instead of hovering
        // motionlessly on an invisible pin, while a seabed-perched shrimp remains anchored.
        for (int b : {0, 1, 2, 6}) {
            Simulation driftSim(42);
            driftSim.setBiome(b);
            driftSim.loadGroups({{1, Species::Shrimp, 1, 4, 1.f}});
            auto &drifter = driftSim.creatures[0];
            drifter.p = {driftSim.width * .45f, 360.f};
            drifter.destination = drifter.p;
            drifter.v = {};
            drifter.swimming = false;
            drifter.bonePatch = -1;
            drifter.rest = 6.f;
            V2 origin = drifter.p;
            V2 expectedFlow{};
            for (int k = 0; k < 120; ++k) {
                expectedFlow += driftSim.currentAtDepth(drifter.p, drifter.depth) * (1.f / 60.f);
                driftSim.step(1.f / 60.f);
            }
            V2 displacement = drifter.p - origin;
            require(!drifter.swimming && length(displacement) > 8.f &&
                        (length(expectedFlow) < 4.f || dot(norm(displacement), norm(expectedFlow)) > .35f),
                    "mid-water resting shrimp drift with the water current across biomes");
        }
        {
            Simulation perchSim(42);
            perchSim.setBiome(0);
            perchSim.loadGroups({{1, Species::Shrimp, 1, 4, 1.f}});
            auto &perched = perchSim.creatures[0];
            perched.p = {perchSim.width * .5f,
                         perchSim.surfaceFloor(perchSim.width * .5f, perched.depth) - bodyRadius(perched) - 4.f};
            perched.destination = perched.p;
            perched.v = {};
            perched.swimming = false;
            perched.rest = 6.f;
            V2 origin = perched.p;
            for (int k = 0; k < 120; ++k)
                perchSim.step(1.f / 60.f);
            require(!perched.swimming && length(perched.p - origin) < 12.f,
                    "seabed-perched shrimp stay anchored while grazing");
        }
        // Hold speed and slope steady to compare tail excursion independently
        // of the acceleration and bob generated by the stroke itself.
        auto peakCurl = [&](V2 course, float speed) {
            auto sim = isolated(Species::Shrimp);
            auto &c = sim.creatures[0];
            c.swimming = true;
            c.destination = c.p + course * 400.f;
            float peak = 0;
            for (int k = 0; k < 180; ++k) {
                c.p = {900, 550};
                c.v = course * speed;
                sim.step(1 / 60.f);
                if (k >= 60)
                    peak = std::max(peak, c.stroke);
            }
            return peak;
        };
        float level = peakCurl({1, 0}, 40);
        require(level < .5f && peakCurl({1, 0}, 15) < level - .08f && peakCurl({1, 0}, 65) > level + .08f,
                "shrimp cruise with a shallow tail stroke that grows with speed");
        require(peakCurl({.6f, .8f}, 40) < level - .06f && peakCurl({.6f, -.8f}, 40) > level + .1f,
                "shrimp ease off downhill and lengthen their stroke on a climb");
        auto liftSim = isolated(Species::Shrimp);
        auto &glider = liftSim.creatures[0];
        glider.p = {400, 700};
        glider.destination = {1200, 700};
        glider.v = {45, 0};
        glider.swimming = true;
        glider.phase = 0;
        glider.finWavePhase = 0;
        int pushes = 0, glides = 0;
        float troughY = -1e6f, crestY = 1e6f, bestUpward = 0;
        for (int k = 0; k < 180; k++) {
            float curl = glider.stroke;
            V2 velocity = glider.v;
            liftSim.step(1 / 60.f);
            if (k >= 60) {
                float midStroke = level * .5f;
                if (curl < midStroke && glider.stroke >= midStroke &&
                    glider.v.x > velocity.x && glider.v.y < velocity.y)
                    ++pushes;
                if (curl > midStroke && glider.stroke <= midStroke &&
                    glider.v.x < velocity.x && glider.v.y > velocity.y)
                    ++glides;
                troughY = std::max(troughY, glider.p.y);
                crestY = std::min(crestY, glider.p.y);
                bestUpward = std::min(bestUpward, glider.v.y);
            }
        }
        float bob = troughY - crestY;
        std::cout << "Shrimp tail-stroke vertical bob: " << bob << " peak upward vy: " << bestUpward << "\n";
        require(bestUpward < -8 && bob > 1.8f && bob < 8 && crestY < 700,
                "shrimp tail flick subtly raises height during propulsion");
        require(pushes >= 1 && glides >= 1, "shrimp accelerate on the curl and coast as the abdomen opens");
        glider.destination = glider.p;
        for (int k = 0; k < 120; ++k)
            liftSim.step(1 / 60.f);
        require(!glider.swimming && glider.stroke < .01f && std::abs(glider.bodyPitch) < .02f,
                "grazing shrimp relax and level out");
        Simulation diversity(42);
        float minHeight = 1e6f, maxHeight = 0, minSize = 1e6f, maxSize = 0;
        for (auto &p : diversity.plants) {
            minHeight = std::min(minHeight, p.height);
            maxHeight = std::max(maxHeight, p.height);
        }
        for (auto &c : diversity.creatures)
            if (c.species == Species::Shoal) {
                minSize = std::min(minSize, c.size);
                maxSize = std::max(maxSize, c.size);
            }
        require(maxHeight / minHeight > 8 && maxSize / minSize > 2.5f,
                "broad variation in colony and animal scale");
        auto upright = isolated(Species::Medusa);
        upright.creatures[0].destination = {1400, 900};
        upright.creatures[0].v = {25, 30};
        for (int k = 0; k < 900; k++) {
            upright.step(1 / 60.f);
            auto &m = upright.creatures[0];
            require(std::abs(m.angle) <= .66f, "medusa stays upright when destination is below it");
            for (auto &arm : m.filaments)
                for (auto p : arm.position)
                    require(std::isfinite(p.x) && std::isfinite(p.y), "finite flexible tentacles");
            for (auto &arm : m.oralArms)
                for (auto p : arm.position)
                    require(std::isfinite(p.x) && std::isfinite(p.y), "finite oral-arm ribbons");
        }
        auto contact = isolated(Species::Medusa).creatures[0];
        auto small = isolated(Species::Shoal).creatures[0];
        contact.p = {900, 500};
        contact.v = {23, 7};
        small.p = bodyCentre(contact) + V2{bodyRadius(contact) + bodyRadius(small) - .5f, 0};
        small.v = {-90, -11};
        V2 oldVelocity = contact.v, oldPosition = contact.p;
        float ma = bodyMass(contact), mb = bodyMass(small);
        V2 momentum = contact.v * ma + small.v * mb;
        float kinetic = ma * dot(contact.v, contact.v) + mb * dot(small.v, small.v);
        resolveBodyContact(contact, small);
        require(length(contact.v * ma + small.v * mb - momentum) < .02f,
                "collision conserves total linear momentum");
        require(ma * dot(contact.v, contact.v) + mb * dot(small.v, small.v) <= kinetic + 1,
                "inelastic contact does not add energy");
        require(std::abs(contact.v.y - 7) < .0001f && std::abs(small.v.y + 11) < .0001f,
                "contact preserves tangential momentum");
        require(length(contact.v - oldVelocity) < 5 && length(contact.p - oldPosition) < .02f,
                "small fish cannot shove a massive jellyfish sideways");
        auto turning = isolated(Species::Shoal);
        auto &quick = turning.creatures[0];
        quick.gait = FishGait::Dart;
        quick.turnAngle = pi;
        quick.desiredSpeed = 110;
        quick.v = {40, 0};
        quick.angle = 0;
        quick.facingLeft = false;
        quick.bodyYaw = quick.bodyPitch = quick.turnStartYaw = 0;
        quick.locomotionClock = 2;
        bool frontView = false;
        for (int k = 0; k < 24; k++) {
            float yaw = quick.bodyYaw;
            turning.step(1 / 60.f);
            frontView |= std::abs(quick.bodyYaw - pi * .5f) < .25f;
            require(quick.bodyYaw >= yaw && quick.bodyYaw - yaw < .46f, "shoal yaw progresses smoothly");
        }
        require(frontView && std::abs(quick.bodyYaw - pi) < .01f, "shoal turns through a front view");
        require(quick.v.x < -45 && std::abs(std::remainder(quick.angle, 2 * pi)) > 2.4f,
                "fish can reverse heading rapidly");
        quick.locomotionClock = 0;
        float dartSpeed = length(quick.v);
        for (int k = 0; k < 24; k++)
            turning.step(1 / 60.f);
        require(quick.gait == FishGait::Coast && quick.swimDrive < .15f &&
                    length(quick.v) > dartSpeed * .5f && length(quick.v) < dartSpeed,
                "tail relaxes after a burst while the fish carries momentum");
        {
            // Space the receivers beyond the first fish's direct signalling radius.
            auto wave = isolated(Species::Shoal);
            auto &fish = wave.creatures;
            fish.resize(4, prototype);
            for (int i = 0; i < 4; ++i) {
                fish[i].id = i + 1;
                fish[i].p = {650.f + i * 76.f, 500.f};
                fish[i].gait = FishGait::Coast;
                fish[i].locomotionClock = 10.f;
            }
            fish[3].groupId++;
            fish[0].alarmAge = 0;
            fish[0].alarmStrength = fish[0].fear = 1.f;
            fish[0].evasionDirection = {0, -1};
            fish[0].evasionMemory = 2.f;
            for (int k = 0; k < 5; ++k)
                wave.step(1 / 60.f);
            require(fish[1].fear == 0, "a shoal alarm takes time to travel");
            for (int k = 0; k < 7; ++k)
                wave.step(1 / 60.f);
            require(fish[1].fear > .4f && fish[1].v.y < 0 && fish[2].fear == 0,
                    "the nearest fish follows the escape first");
            for (int k = 0; k < 12; ++k)
                wave.step(1 / 60.f);
            require(fish[2].fear > .2f && fish[2].fear < fish[1].fear && fish[3].fear == 0,
                    "a weaker wave reaches the next fish and stays within its group");
            for (int k = 0; k < 360; ++k)
                wave.step(1 / 60.f);
            for (const auto &c : fish)
                require(c.fear < .1f && c.evasionMemory == 0, "a wave subsides without feedback");
        }
        {
            auto split = isolated(Species::Shoal);
            split.creatures.push_back(prototype);
            split.creatures[1].id++;
            split.creatures[1].p.x += 160.f;
            for (auto &c : split.creatures) {
                c.gait = FishGait::Coast;
                c.locomotionClock = 3.f;
            }
            auto unrelated = split;
            unrelated.creatures[1].groupId++;
            auto separation = [](const Simulation &s) { return length(s.creatures[1].p - s.creatures[0].p); };
            for (int k = 0; k < 75; ++k) {
                split.step(1 / 60.f);
                unrelated.step(1 / 60.f);
            }
            require(separation(split) + 4.f < separation(unrelated),
                    "stragglers close the gap to their own shoal");
        }
        auto speeds = isolated(Species::Shoal);
        float slow = 1e6f, fast = 0;
        bool coast = false, dart = false;
        for (int k = 0; k < 1800; k++) {
            speeds.step(1 / 60.f);
            auto &f = speeds.creatures[0];
            coast |= f.gait == FishGait::Coast;
            dart |= f.gait == FishGait::Dart;
            if (k > 120) {
                slow = std::min(slow, length(f.v));
                fast = std::max(fast, length(f.v));
            }
        }
        std::cout << "Fish coast/dart speeds: " << slow << " / " << fast << "\n";
        require(coast && dart && fast > slow * 3 && fast - slow > 35,
                "fish alternate variable-speed foraging, coasting and darts");
        auto hunterArc = isolated(Species::Hunter);
        auto &stalker = hunterArc.creatures[0];
        stalker.p = {900, 550};
        stalker.v = {32, 0};
        stalker.angle = 0;
        stalker.energy = .45f;
        stalker.locomotionClock = 0;
        stalker.bodyYaw = 0;
        auto bait = prototype;
        bait.id = 998;
        bait.p = {790, 600};
        bait.v = {};
        hunterArc.creatures.push_back(bait);
        float maxHunterOmega = 0, arcExtent = 0;
        for (int k = 0; k < 150; k++) {
            hunterArc.creatures[1].p = {790, 600};
            hunterArc.creatures[1].v = {};
            hunterArc.step(1 / 60.f);
            maxHunterOmega = std::max(maxHunterOmega, std::abs(stalker.angularVelocity));
            arcExtent = std::max(arcExtent, stalker.p.x - 900);
        }
        std::cout << "Hunter U-turn arc extent: " << arcExtent << " max omega: " << maxHunterOmega << "\n";
        require(arcExtent > 15 && maxHunterOmega < 2.2f && std::abs(std::remainder(stalker.angle, 2 * pi)) > 1.8f,
                "hunter carves a smooth forward arc instead of snapping on the spot");
        auto hunterCorner = isolated(Species::Hunter);
        auto &boxed = hunterCorner.creatures[0];
        boxed.p = {95, 95};
        boxed.v = {-25, -25};
        boxed.angle = -2.4f;
        boxed.locomotionClock = 0;
        float cornerSpin = 0, maxCornerSpin = 0;
        for (int k = 0; k < 180; k++) {
            float prevAngle = boxed.angle;
            hunterCorner.step(1 / 60.f);
            float da = std::abs(std::remainder(boxed.angle - prevAngle, 2 * pi));
            if (std::abs(boxed.angularVelocity) > .7f) {
                cornerSpin += da;
                maxCornerSpin = std::max(maxCornerSpin, cornerSpin);
            } else
                cornerSpin = 0;
            V2 normal;
            require(hunterCorner.clearance(bodyCentre(boxed), normal, boxed.depth) >= bodyRadius(boxed) - .1f,
                    "hunter stays clear while working out of a tight corner");
        }
        require((boxed.p.x > 110 || boxed.p.y > 110) && maxCornerSpin < pi,
                "hunter executes a single <180 deg C-turn and swims free of a corner");
        Simulation spinCheck(42);
        std::vector<float> tightAccum(spinCheck.creatures.size(), 0);
        float worstTightTurn = 0;
        for (int k = 0; k < 1800; k++) {
            std::vector<float> prevAngles(spinCheck.creatures.size());
            for (size_t i = 0; i < spinCheck.creatures.size(); i++)
                prevAngles[i] = spinCheck.creatures[i].angle;
            spinCheck.step(1 / 60.f);
            for (size_t i = 0; i < spinCheck.creatures.size(); i++) {
                const auto &c = spinCheck.creatures[i];
                if (c.species != Species::Hunter || c.cooldown > 0)
                    continue;
                if (std::abs(c.angularVelocity) > .7f) {
                    tightAccum[i] += std::abs(std::remainder(c.angle - prevAngles[i], 2 * pi));
                    worstTightTurn = std::max(worstTightTurn, tightAccum[i]);
                } else
                    tightAccum[i] = 0;
            }
        }
        std::cout << "Worst hunter tight turn: " << (worstTightTurn * 180 / pi) << " deg\n";
        require(worstTightTurn < pi, "hunters never spin 180 deg or more in a tight turn");
        auto flexible = isolated(Species::Medusa);
        for (int k = 0; k < 120; k++)
            flexible.step(1 / 60.f);
        auto &jelly = flexible.creatures[0];
        auto oldTip = jelly.filaments[5].position.back();
        jelly.p.x += 18;
        flexible.step(1 / 60.f);
        auto &arm = jelly.filaments[5];
        require(length(arm.position.back() - oldTip) < 12, "tentacle tips lag behind a displaced bell");
        require(length(arm.position[0] - medusaRimPoint(jelly, .5f)) < .001f,
                "tentacle root remains attached");
        require(jelly.oralArms.size() == 4, "medusa initializes four central oral-arm ribbons");
        float maxOuterLen = 0.f;
        for (const auto &fArm : jelly.filaments)
            maxOuterLen = std::max(maxOuterLen, fArm.length);
        for (int oi = 0; oi < 4; oi++) {
            require(length(jelly.oralArms[oi].position[0] - medusaOralRoot(jelly, oi)) < .001f,
                    "oral-arm root remains attached");
            require(jelly.oralArms[oi].length > maxOuterLen, "oral-arm ribbons extend slightly past outer tentacles");
        }
        {
            // Wrapping bodyYaw across 2*pi -> 0 must not snap the central oral-arm ribbons.
            Simulation wrapSim = flexible;
            wrapSim.foodMotes.clear();
            wrapSim.marineSnow.clear();
            wrapSim.plants.clear();
            wrapSim.backgroundPlants.clear();
            wrapSim.creatures[0].filaments.clear();
            Camera cam;
            Scene beforeWrap, afterWrap;
            wrapSim.creatures[0].bodyYaw = 2.f * pi - 1e-4f;
            beforeWrap.build(wrapSim, cam, 0, false);
            wrapSim.creatures[0].bodyYaw = 1e-4f;
            afterWrap.build(wrapSim, cam, 0, false);
            require(beforeWrap.mesh.vertices.size() == afterWrap.mesh.vertices.size(),
                    "medusa mesh vertex count stays continuous across axial yaw wrap");
            float maxJump = 0.f;
            for (size_t vi = 0; vi < beforeWrap.mesh.vertices.size(); ++vi) {
                const auto &u = beforeWrap.mesh.vertices[vi];
                const auto &v = afterWrap.mesh.vertices[vi];
                maxJump = std::max(maxJump, std::hypot(u.x - v.x, u.y - v.y));
            }
            require(maxJump < .5f, "medusa oral-arm ribbons stay continuous across bodyYaw wrap");
        }
        flexible.stirring = true;
        flexible.stirAt = jelly.p + V2{75, 90};
        for (int k = 0; k < 180; k++)
            flexible.step(1 / 60.f);
        float bend = 0;
        for (auto &arm : jelly.filaments) {
            V2 chord = arm.position.back() - arm.position[0];
            for (size_t k = 1; k + 1 < arm.position.size(); k++) {
                V2 delta = arm.position[k] - arm.position[0];
                bend = std::max(bend, std::abs(delta.x * chord.y - delta.y * chord.x) /
                                          std::max(1.f, length(chord)));
            }
        }
        std::cout << "Tentacle curvature under current: " << bend << "\n";
        require(bend > 5, "currents bend tentacle chains rather than moving rigid lines");
        bool invalid = false;
        try {
            a.step(1);
        } catch (const std::invalid_argument &) {
            invalid = true;
        }
        require(invalid, "invalid timestep rejected");
        Camera camera;
        V2 p{123, 456};
        require(length(camera.world(camera.screen(p)) - p) < .001f, "camera inverse");
        require(!a.backgroundPlants.empty(), "background planting row populated");
        Simulation wideCheck(42);
        float bgX0 = wideCheck.backgroundPlants[0].x;
        wideCheck.resizeHabitat(worldW * 1.5f);
        require(std::abs(wideCheck.backgroundPlants[0].x - bgX0 * 1.5f) < .01f,
                "background plants remap with habitat width");
        Scene scene;
        for (int mode = 0; mode < 3; mode++) {
            scene.build(a, camera, mode, true, 12);
            require(!scene.mesh.vertices.empty() && scene.mesh.vertices.size() % 3 == 0,
                    "scene triangle mesh");
            for (auto v : scene.mesh.vertices)
                require(std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.a),
                        "finite scene geometry");
        }
        camera.centre = {worldW * .35f, worldH * .45f};
        camera.zoom = 1.6f;
        scene.build(a, camera, 0, false, -1, 2);
        require(!scene.mesh.vertices.empty() && scene.mesh.vertices.size() % 3 == 0,
                "panned and zoomed scene with background parallax");
        // Camera zoom-out restriction & smooth return to the initial tank view.
        {
            Camera cam;
            cam.width = 2560;
            cam.height = 1080;
            cam.extent = {worldH * cam.width / cam.height, worldH};
            V2 initialCentre = cam.extent * .5f;
            cam.centre = initialCentre;
            cam.zoomAt({200.f, 150.f}, .5f);
            require(cam.zoom == 1.f && length(cam.centre - initialCentre) < .01f,
                    "camera cannot zoom out past the initial tank view dimension");
            for (int z = 0; z < 8; z++)
                cam.zoomAt({220.f, 160.f}, 1.12f);
            require(cam.zoom > 2.f && cam.centre.x < initialCentre.x - 100.f && cam.centre.y < initialCentre.y - 80.f,
                    "zooming in focuses toward the cursor inside tank bounds");
            for (int z = 0; z < 12; z++)
                cam.zoomAt({2100.f, 900.f}, 1.f / 1.12f);
            require(cam.zoom == 1.f && length(cam.centre - initialCentre) < .01f,
                    "zooming back out returns smoothly to the exact initial tank viewing area");
        }
        // Customizer group API: add, clamp count, scale size range, recolor, schooling, remove.
        Simulation custom(42);
        require(custom.groups.size() == 5, "default habitat initializes five species groups");
        uint32_t newShoal = custom.addGroup(Species::Shoal, 24, 2, 1.2f, SchoolingProfile::Tight);
        require(newShoal != 0 && custom.groupMemberCount(newShoal) == 24,
                "customizer adds a new shoal group");
        custom.updateGroupCount(newShoal, 999);
        require(custom.findGroup(newShoal)->count <= speciesSpec(Species::Shoal).maxCount,
                "shoal count clamps to safe upper bound");
        custom.updateGroupCount(newShoal, 1);
        require(custom.findGroup(newShoal)->count == speciesSpec(Species::Shoal).minCount,
                "shoal count clamps to safe lower bound");
        custom.updateGroupCount(newShoal, 28);
        custom.updateGroupSize(newShoal, 1.35f);
        float sMin = 1e6f, sMax = 0, sSum = 0;
        int sCount = 0;
        for (const auto &c : custom.creatures)
            if (c.groupId == newShoal) {
                sMin = std::min(sMin, c.size);
                sMax = std::max(sMax, c.size);
                sSum += c.size;
                sCount++;
            }
        require(sCount == 28 && sMax > sMin * 1.4f && (sSum / sCount) > .9f,
                "size guide scales group while preserving natural individual size variation");
        custom.updateGroupColor(newShoal, 5);
        require(custom.findGroup(newShoal)->colorSlot == 5, "group palette colour slot updates");
        custom.updateGroupSchooling(newShoal, SchoolingProfile::Ripple);
        require(custom.findGroup(newShoal)->schooling == SchoolingProfile::Ripple,
                "group schooling profile updates");
        scene.build(custom, camera, 0, false, -1, 0);
        require(!scene.mesh.vertices.empty(), "custom groups render cleanly");
        size_t beforeRemove = custom.creatures.size();
        require(custom.removeGroup(newShoal) && custom.creatures.size() == beforeRemove - 28 &&
                    custom.findGroup(newShoal) == nullptr,
                "removing a group cleanly removes all its members");
        // Verify Tight vs Loose schooling profiles produce distinct spatial cohesion.
        auto measureSchoolSpread = [](SchoolingProfile profile) {
            Simulation sim(42);
            sim.groups.clear();
            sim.creatures.clear();
            sim.currentStrength = 0;
            uint32_t gid = sim.addGroup(Species::Shoal, 26, 0, 1.f, profile);
            for (auto &c : sim.creatures) {
                c.age = 100;
                c.p = {900.f + (random01(c.id * 17) - .5f) * 180, 520.f + (random01(c.id * 31) - .5f) * 140};
                c.v = {32, 0};
            }
            for (int k = 0; k < 480; k++)
                sim.step(1 / 60.f);
            std::vector<float> nearest;
            for (size_t i = 0; i < sim.creatures.size(); i++) {
                float best = 1e6f;
                for (size_t j = 0; j < sim.creatures.size(); j++)
                    if (i != j && sim.creatures[i].groupId == gid && sim.creatures[j].groupId == gid)
                        best = std::min(best, length(sim.creatures[i].p - sim.creatures[j].p));
                nearest.push_back(best);
            }
            std::sort(nearest.begin(), nearest.end());
            return nearest[nearest.size() / 2];
        };
        float tightSpread = measureSchoolSpread(SchoolingProfile::Tight);
        float looseSpread = measureSchoolSpread(SchoolingProfile::Loose);
        float rippleSpread = measureSchoolSpread(SchoolingProfile::Ripple);
        std::cout << "Schooling median spacing (Tight / Ripple / Loose): " << tightSpread << " / "
                  << rippleSpread << " / " << looseSpread << "\n";
        require(tightSpread < looseSpread * .8f && rippleSpread < looseSpread * .85f,
                "tight and ripple schooling profiles stay visibly tighter than loose drift");
        // Plain-text tank storage, XDG slot list, auto-save/restore, and forward-compatible parsing.
        {
            TankConfig sample = defaultTankConfig(1337);
            sample.id = "001-ember";
            sample.name = "Ember Ripple";
            sample.builtin = false;
            sample.palette = 2;
            sample.mode = 1;
            sample.currents = true;
            sample.bloom = false;
            sample.soundEnabled = false;
            sample.soundVolume = .42f;
            uint32_t selected = soundClassBit(SoundClass::WaterBed) | soundClassBit(SoundClass::Shakuhachi) |
                                soundClassBit(SoundClass::DeepDrone);
            sample.soundMixes.bank(SoundTheme::Acoustic)[0].off = defaultSoundMask(0) & ~selected;
            sample.groups = {
                {1, Species::Shoal, 36, 4, 1.25f, SchoolingProfile::Ripple},
                {2, Species::Medusa, 3, 1, 1.1f, SchoolingProfile::Natural},
            };
            std::string serialized = serializeTankConfig(sample);
            auto legacy = serialized;
            auto profile = legacy.find(" ripple\n");
            require(profile != std::string::npos, "new tanks write the ripple profile");
            legacy.replace(profile, 7, " vortex");
            auto migrated = parseTankConfig(legacy);
            require(migrated && migrated->groups == sample.groups, "older vortex tanks load as ripple");
            serialized += "future_option = 999\ngroup = future_eel 10 0 1.00 natural\n";
            auto parsed = parseTankConfig(serialized);
            require(parsed.has_value(), "valid plain-text tank config parses");
            require(parsed->name == "Ember Ripple" && parsed->seed == 1337 && parsed->palette == 2 &&
                        parsed->mode == 1 && parsed->currents && !parsed->bloom && !parsed->soundEnabled &&
                        std::abs(parsed->soundVolume - .42f) < .02f && parsed->soundMixes.mask(0) == selected,
                    "scalar tank fields and sound class mask round-trip cleanly");
            require(parsed->groups.size() == 2 && parsed->groups[0].count == 36 &&
                        parsed->groups[0].colorSlot == 4 &&
                        std::abs(parsed->groups[0].sizeGuide - 1.25f) < .02f &&
                        parsed->groups[0].schooling == SchoolingProfile::Ripple &&
                        parsed->groups[1].species == Species::Medusa && parsed->groups[1].count == 3,
                    "group configs round-trip while ignoring unknown future species");
            require(!parseTankConfig("not a valid config file\n").has_value(),
                    "malformed config text is rejected");

            auto tmpDir = std::filesystem::temp_directory_path() / "digital_fish_tank_storage_test";
            std::filesystem::remove_all(tmpDir);
            auto initialList = listSavedTanks(tmpDir);
            require(initialList.size() == 1 && initialList[0].builtin && initialList[0].biome == 0,
                    "empty config dir still provides the built-in default tank");
            const auto &deep = initialList[0].groups;
            require(deep.size() >= 2 && deep[0].schooling == SchoolingProfile::Ripple &&
                        deep[1].schooling == SchoolingProfile::Loose,
                    "The Luminous Deep pairs a main Ripple shoal with a smaller Loose shoal");
            auto lairList = listSavedTanks(tmpDir, 3);
            require(lairList.size() == 1 && lairList[0].builtin && lairList[0].biome == 3 &&
                        lairList[0].groups.back().species == Species::Octopus &&
                        lairList[0].groups.back().colorSlot == 1,
                    "listSavedTanks reflects the active biome's built-in defaults (mauve reef octopuses)");
            require(!deleteUserTank("default", tmpDir), "built-in default tank cannot be deleted");

            // Empty config dir resolves to clean default session preferences.
            auto emptySession = loadSessionConfig(tmpDir);
            require(emptySession.biome == 0 && emptySession.activeTankId == "default" &&
                        emptySession.soundEnabled && std::abs(emptySession.soundVolume - .65f) < .01f &&
                        !emptySession.systemClock && !emptySession.soundTheme,
                    "empty config dir returns default session preferences");

            // Legacy last.tank migration: carry over biome, slot id, and master audio,
            // while discarding any unsaved groups, palette, or sound-mix edits.
            {
                std::filesystem::create_directories(tmpDir);
                TankConfig dirtyLegacy = defaultTankConfig(75, 5);
                dirtyLegacy.id = "default";
                dirtyLegacy.palette = 2;
                dirtyLegacy.soundEnabled = false;
                dirtyLegacy.soundVolume = .23f;
                dirtyLegacy.soundMixes.theme = SoundTheme::Synthesizer;
                dirtyLegacy.soundMixes.bank(SoundTheme::Acoustic)[5].off = allSoundClassesMask;
                dirtyLegacy.groups.back().count = 9;
                std::ofstream legacyOut(tmpDir / "last.tank", std::ios::binary | std::ios::trunc);
                legacyOut << serializeTankConfig(dirtyLegacy);
                legacyOut.close();

                auto migrated = loadSessionConfig(tmpDir);
                require(migrated.biome == 5 && migrated.activeTankId == "default" && !migrated.soundEnabled &&
                            std::abs(migrated.soundVolume - .23f) < .01f,
                        "legacy last.tank migrates biome and master audio preferences");
                auto startup = resolveStartupTank(migrated, listSavedTanks(tmpDir, migrated.biome), 42);
                require(
                    startup.builtin && startup.biome == 5 && startup.palette == biomes[5].defaultPalette &&
                        startup.groups == Simulation::defaultBiomeGroups(5) &&
                        startup.soundMixes.theme == SoundTheme::Synthesizer &&
                        startup.soundMixes.bank(SoundTheme::Acoustic)[5].empty(),
                    "startup from legacy last.tank discards unsaved biome edits and loads clean defaults");
            }

            // Explicit user tank save and session persistence.
            auto saved1 = saveUserTank(sample, true, tmpDir);
            require(saved1.has_value() && !saved1->id.empty() && !saved1->builtin,
                    "saving a new user tank creates a numbered slot file");
            SessionConfig session{saved1->biome, saved1->id, false, .37f, true};
            require(saveSessionConfig(session, tmpDir), "session.cfg persists cleanly");
            auto restoredSession = loadSessionConfig(tmpDir);
            require(restoredSession.biome == saved1->biome && restoredSession.activeTankId == saved1->id &&
                        !restoredSession.soundEnabled &&
                        std::abs(restoredSession.soundVolume - .37f) < .01f && restoredSession.systemClock,
                    "session.cfg round-trips active biome, tank slot, master audio, and clock mode");

            auto listAfterSave = listSavedTanks(tmpDir, restoredSession.biome);
            require(listAfterSave.size() == 2 && listAfterSave[1].id == saved1->id,
                    "saved user tank appears in the tank list");
            auto resolvedSaved = resolveStartupTank(restoredSession, listAfterSave, 42);
            require(!resolvedSaved.builtin && resolvedSaved.id == saved1->id &&
                        resolvedSaved.groups.size() == 2 && resolvedSaved.palette == 2,
                    "startup resolves an explicitly saved tank slot from disk");

            // The session overrides the tank on startup without modifying the saved preset.
            listAfterSave[1].soundMixes.theme = SoundTheme::Synthesizer;
            require(!restoredSession.soundTheme &&
                        resolveStartupTank(restoredSession, listAfterSave).soundMixes.theme ==
                            SoundTheme::Synthesizer,
                    "old session inherits the saved tank theme");
            for (auto info : soundThemes) {
                session.soundTheme = info.id;
                require(saveSessionConfig(session, tmpDir), "save session theme");
                auto reopened = resolveStartupTank(loadSessionConfig(tmpDir), listAfterSave);
                require(reopened.soundMixes.theme == info.id &&
                            reopened.soundMixes.banks == saved1->soundMixes.banks &&
                            listAfterSave[1].soundMixes.theme == SoundTheme::Synthesizer,
                        "session theme round trip across saved tanks");
            }
            std::ofstream(tmpDir / "session.cfg") << "sound_theme = unavailable\n";
            require(!loadSessionConfig(tmpDir).soundTheme, "unknown theme should fall back to the tank");

            // Built-in biomes keep the theme without carrying over unsaved instrument edits.
            SessionConfig biomeSession{3, "default", true, .80f, false, SoundTheme::Synthesizer};
            require(saveSessionConfig(biomeSession, tmpDir), "session.cfg updates on biome switch");
            auto reloadedBiomeSession = loadSessionConfig(tmpDir);
            require(!reloadedBiomeSession.systemClock, "session.cfg persists simulation clock mode");
            auto resolvedBiome = resolveStartupTank(reloadedBiomeSession, listSavedTanks(tmpDir, 3), 42);
            require(resolvedBiome.builtin && resolvedBiome.biome == 3 &&
                        resolvedBiome.palette == biomes[3].defaultPalette &&
                        resolvedBiome.soundMixes.theme == SoundTheme::Synthesizer &&
                        resolvedBiome.groups == Simulation::defaultBiomeGroups(3) &&
                        resolvedBiome.soundMixes.bank(SoundTheme::Acoustic)[3].empty(),
                    "built-in biome session always resumes the clean biome default");

            // Missing/deleted active tank slot falls back safely to the session biome default.
            SessionConfig missingSlot{2, "999-missing", true, .5f};
            auto resolvedFallback = resolveStartupTank(missingSlot, listAfterSave, 42);
            require(resolvedFallback.builtin && resolvedFallback.biome == 2 &&
                        resolvedFallback.groups == Simulation::defaultBiomeGroups(2),
                    "missing saved slot falls back to clean biome default");

            // Biome cycle configuration: rotation order, interval stepping, and session.cfg persistence.
            {
                BiomeCycleConfig cycle{};
                require(!cycle.enabled && cycle.intervalSeconds == 300 && cycle.biomeMask == allBiomesMask,
                        "default biome cycle is disabled at 5 min with all biomes enabled");
                cycle.biomeMask = (1u << 1) | (1u << 4) | (1u << 7);
                require(cycle.enabledCount() == 3, "enabledCount matches selected biomes");
                require(cycle.nextBiome(0) == 1 && cycle.nextBiome(1) == 4 && cycle.nextBiome(4) == 7 &&
                            cycle.nextBiome(7) == 1,
                        "nextBiome rotates cleanly through enabled biomes and wraps around");
                cycle.biomeMask = (1u << 3);
                require(cycle.nextBiome(0) == 3 && cycle.nextBiome(3) == 3,
                        "single enabled biome transitions into it and stays there");
                cycle.biomeMask = 0;
                require(cycle.nextBiome(0) == -1, "empty biome mask reports no next biome");
                // Custom biome ordering governs both B/Shift+B stepping and auto-cycle rotation.
                cycle.biomeMask = (1u << 0) | (1u << 4) | (1u << 7);
                cycle.moveOrder(7, 0); // move Mangrove Roots (7) to front: [7, 0, 1, 2, 3, 4, 5, 6, 8, 9, 10]
                require(cycle.hasCustomOrder() && cycle.order[0] == 7 && cycle.order[1] == 0,
                        "moveOrder shifts biomes cleanly");
                require(cycle.stepOrder(7, 1) == 0 && cycle.stepOrder(0, -1) == 7 &&
                            cycle.stepOrder(7, -1) == int(biomes.size()) - 1,
                        "stepOrder follows custom biome order in both directions");
                require(cycle.nextBiome(7) == 0 && cycle.nextBiome(0) == 4 && cycle.nextBiome(4) == 7,
                        "nextBiome rotates in custom biome order");
                cycle.resetOrder();
                require(!cycle.hasCustomOrder(), "resetOrder restores default order");
                require(stepCycleInterval(30, 1) == 45 && stepCycleInterval(45, 1) == 60 &&
                            stepCycleInterval(60, 1) == 120 && stepCycleInterval(120, -1) == 60 &&
                            stepCycleInterval(60, -1) == 45 && stepCycleInterval(600, 1) == 900 &&
                            stepCycleInterval(900, -1) == 600 && stepCycleInterval(3600, 1) == 4500 &&
                            stepCycleInterval(4500, -1) == 3600,
                        "stepCycleInterval moves symmetrically across duration ranges");
                require(formatCycleDuration(30) == "30 sec" && formatCycleDuration(300) == "5 min" &&
                            formatCycleDuration(3600) == "1 hour" && formatCycleDuration(5400) == "1h 30m",
                        "formatCycleDuration produces readable labels");

                SessionConfig cycleSession{4, "default", true, .7f, false, SoundTheme::Acoustic,
                                           BiomeCycleConfig{true, 900, (1u << 0) | (1u << 4) | (1u << 6)}};
                cycleSession.cycle.moveOrder(10, 0);
                cycleSession.cycle.moveOrder(5, 2);
                require(saveSessionConfig(cycleSession, tmpDir), "session.cfg saves biome cycle config");
                auto loadedCycle = loadSessionConfig(tmpDir);
                require(loadedCycle.cycle == cycleSession.cycle,
                        "session.cfg round-trips biome cycle enabled flag, interval, biomes, and custom order");

                cycleSession.cycle = {false, 60, 0};
                cycleSession.keepClockHidden = true;
                cycleSession.keepTitleHidden = true;
                require(saveSessionConfig(cycleSession, tmpDir), "session.cfg saves empty cycle biome mask");
                auto loadedEmpty = loadSessionConfig(tmpDir);
                require(!loadedEmpty.cycle.enabled && loadedEmpty.cycle.intervalSeconds == 60 &&
                            loadedEmpty.cycle.biomeMask == 0 && loadedEmpty.keepClockHidden &&
                            loadedEmpty.keepTitleHidden,
                        "session.cfg preserves cleared cycle mask and hidden-HUD clock/title options");

                // Window geometry round-trips through session.cfg (including negative multi-monitor x)
                // and validates cleanly against connected display bounds.
                cycleSession.window = {-1280, 90, 1280, 820, true};
                require(saveSessionConfig(cycleSession, tmpDir), "session.cfg saves window placement");
                auto loadedWin = loadSessionConfig(tmpDir);
                require(loadedWin.window == cycleSession.window,
                        "session.cfg round-trips window x, y, width, height, and maximized state");

                // Custom user palettes: HSL / water-tint round-trip, harmonize, randomize, file I/O, and registry.
                {
                    CustomPalette custom = copyPaletteData(0);
                    custom.id.clear();
                    custom.name = "Midnight Coral";
                    applyPaletteRoleSliders(custom, 0, {.05f, .85f, .55f});
                    applyPaletteRoleSliders(custom, 9, {.58f, .45f, .52f});
                    Hsl readBack0 = paletteRoleToSliders(custom, 0);
                    Hsl readBackWater = paletteRoleToSliders(custom, 9);
                    require(std::abs(readBack0.h - .05f) < .03f && std::abs(readBack0.s - .85f) < .04f &&
                                std::abs(readBack0.l - .55f) < .04f,
                            "creature HSL slider round-trip stays accurate");
                    require(std::abs(readBackWater.l - .52f) < .05f && readBackWater.s > .2f,
                            "water tint slider round-trip stays in safe range");
                    harmonizePalette(custom);
                    randomizePalette(custom, 12345u);
                    custom.name = "Midnight Coral";

                    auto savedPal = saveUserPalette(custom, true, tmpDir);
                    require(savedPal.has_value() && savedPal->id == "midnight_coral",
                            "saveUserPalette writes slugified custom .palette file");
                    loadUserPalettesIntoRegistry(tmpDir);
                    int customIdx = findPaletteByKey("midnight_coral");
                    require(customIdx >= builtinPaletteCount && !isBuiltinPalette(customIdx) &&
                                paletteAt(customIdx).name == "Midnight Coral",
                            "registry loads custom palette after built-ins");

                    // Preview override swaps active slot live without altering stored palette.
                    CustomPalette draft = *savedPal;
                    draft.name = "Live Draft";
                    setPalettePreviewOverride(customIdx, &draft);
                    require(paletteAt(customIdx).name == "Live Draft",
                            "palette preview override reflects live edits");
                    setPalettePreviewOverride(-1, nullptr);
                    require(paletteAt(customIdx).name == "Midnight Coral",
                            "clearing preview override restores saved palette");

                    // Saved tanks round-trip custom palette keys.
                    TankConfig palTank = defaultTankConfig(42, 0);
                    palTank.palette = customIdx;
                    auto parsedPalTank = parseTankConfig(serializeTankConfig(palTank));
                    require(parsedPalTank.has_value() && parsedPalTank->palette == customIdx,
                            "saved tank config preserves custom palette reference");

                    require(deleteUserPalette("midnight_coral", tmpDir), "deleteUserPalette removes file");
                    loadUserPalettesIntoRegistry(tmpDir);
                    require(findPaletteByKey("midnight_coral") < 0 && paletteCount() == builtinPaletteCount,
                            "deleting custom palette restores built-in palette count");
                }

                std::vector<DisplayRect> dual = {{0, 0, 1920, 1040}, {-1920, 0, 1920, 1080}};
                auto onLeft = resolveWindowPlacement(loadedWin.window, dual, 1440, 900);
                require(onLeft.x == -1280 && onLeft.y == 90 && onLeft.width == 1280 && onLeft.height == 820 &&
                            onLeft.maximized,
                        "window restores to secondary monitor with negative coordinates");

                std::vector<DisplayRect> primaryOnly = {{0, 0, 1920, 1040}};
                auto unplugged = resolveWindowPlacement(loadedWin.window, primaryOnly, 1440, 900);
                require(!unplugged.x && !unplugged.y && unplugged.width == 1280 && unplugged.height == 820 &&
                            unplugged.maximized,
                        "disconnected monitor falls back to centered placement while keeping size");

                auto wayland = resolveWindowPlacement(loadedWin.window, dual, 1440, 900, 960, 600, false, true);
                require(!wayland.x && !wayland.y && wayland.width == 1280 && wayland.height == 820 &&
                            wayland.maximized,
                        "Wayland mode restores size and maximized state without forcing position");

                auto cliOverride =
                    resolveWindowPlacement(loadedWin.window, dual, 1100, 700, 960, 600, true, false);
                require(cliOverride.width == 1100 && cliOverride.height == 700 && !cliOverride.maximized,
                        "explicit CLI dimensions override saved window size and maximized state");

                WindowPlacement oversized{100, 50, 3840, 2160, false};
                auto clamped = resolveWindowPlacement(oversized, primaryOnly, 1440, 900);
                require(clamped.width == 1920 && clamped.height == 1040 && clamped.x && clamped.y,
                        "saved window size clamps to usable display bounds");
            }

            // hasTankChanges detects tank-level edits and ignores app preferences / runtime ids.
            {
                TankConfig base = defaultTankConfig(42, 4);
                TankConfig same = base;
                same.seed = 999;
                same.bloom = true;
                same.soundEnabled = false;
                same.soundVolume = .1f;
                same.groups[0].id = 999;
                require(!hasTankChanges(same, base),
                        "hasTankChanges ignores seed, bloom, master audio, and runtime group ids");
                TankConfig palEdit = base;
                palEdit.palette = (base.palette + 1) % int(palettes.size());
                require(hasTankChanges(palEdit, base), "hasTankChanges detects palette edits");
                TankConfig groupEdit = base;
                groupEdit.groups[0].count += 1;
                require(hasTankChanges(groupEdit, base), "hasTankChanges detects group edits");
                TankConfig mixEdit = base;
                mixEdit.soundMixes.bank(SoundTheme::Acoustic)[4].toggle(SoundClass::WhaleCall,
                                                                        defaultSoundMask(4));
                require(hasTankChanges(mixEdit, base), "hasTankChanges detects sound-mix edits");
            }

            Simulation loadedSim(1);
            applyTankConfig(loadedSim, resolvedSaved);
            require(loadedSim.seed == 1337 && loadedSim.groups.size() == 2 &&
                        loadedSim.creatures.size() == 39 &&
                        loadedSim.groups[0].schooling == SchoolingProfile::Ripple,
                    "applying a loaded TankConfig restores seed, groups, counts and schooling");

            require(deleteUserTank(saved1->id, tmpDir) && listSavedTanks(tmpDir).size() == 1,
                    "deleting a user tank removes it while preserving built-in default");
            std::filesystem::remove_all(tmpDir);
        }
        // Procedural soundscape engine: stability, zero-DC, startup fade, class mask/preview, mute/pause, WAV.
        {
            const std::array<SoundCue, 8> allCues = {
                SoundCue::GlassTap,     SoundCue::FeedDrop,  SoundCue::MedusaGong,   SoundCue::Echolocation,
                SoundCue::DeepDrone,    SoundCue::WhaleCall, SoundCue::IceResonance, SoundCue::Shakuhachi};
            std::vector<float> buf(48000 * 2);
            for (size_t idx = 0; idx < allCues.size(); idx++) {
                SoundscapeEngine eng(48000.f, 700u + uint32_t(idx) * 19u);
                eng.setVolume(.75f);
                eng.setStartupFadeSeconds(0.f);
                eng.setEnvironment(1.0f, .8f, 0);
                std::vector<float> warm(8192 * 2);
                eng.render(warm.data(), 8192);
                eng.trigger(allCues[idx], -.25f + .07f * float(idx), 1.f, 1.f);
                eng.render(buf.data(), 48000);
                float peak = 0.f;
                double sum = 0.0, sq = 0.0;
                for (float s : buf) {
                    require(std::isfinite(s) && std::abs(s) <= 1.0f, "audio sample finite and bounded");
                    peak = std::max(peak, std::abs(s));
                    sum += s;
                    sq += double(s) * s;
                }
                double rms = std::sqrt(sq / double(buf.size()));
                double dc = std::abs(sum / double(buf.size()));
                require(peak > .02f && rms > .005, "soundscape cue produces audible stereo energy");
                require(dc < .01, "soundscape output stays DC-centered near zero");
            }
            // Gradual launch fade-in rises gently from near-silence over several seconds.
            {
                SoundscapeEngine fadeEng(48000.f, 42u);
                fadeEng.setVolume(.75f);
                fadeEng.setClassMask(soundClassBit(SoundClass::WaterBed));
                std::vector<float> early(24000 * 2);
                fadeEng.render(early.data(), 24000);
                double earlySq = 0;
                for (float s : early)
                    earlySq += double(s) * s;
                double earlyRms = std::sqrt(earlySq / double(early.size()));
                for (int sec = 0; sec < 8; sec++)
                    fadeEng.render(buf.data(), 48000);
                double settledSq = 0;
                for (float s : buf)
                    settledSq += double(s) * s;
                double settledRms = std::sqrt(settledSq / double(buf.size()));
                require(earlyRms < settledRms * .1f && settledRms > .005,
                        "soundscape gradually fades in from silence on launch");
            }
            // Disabled sound classes stay silent on normal triggers, while Acoustics preview still plays them.
            {
                SoundscapeEngine maskEng(48000.f, 123u);
                maskEng.setVolume(.75f);
                maskEng.setStartupFadeSeconds(0.f);
                maskEng.setClassMask(0);
                for (int i = 0; i < 4; i++)
                    maskEng.render(buf.data(), 48000); // Allow water bed smooth fade to settle to 0
                maskEng.trigger(SoundCue::GlassTap, 0.f, 1.f, 1.f, false);
                maskEng.render(buf.data(), 48000);
                float mutedClassPeak = 0.f;
                for (float s : buf)
                    mutedClassPeak = std::max(mutedClassPeak, std::abs(s));
                require(mutedClassPeak < 1e-4f, "disabled sound classes suppress bed and normal triggers");

                maskEng.previewClass(SoundClass::Shakuhachi);
                maskEng.render(buf.data(), 48000);
                maskEng.render(buf.data(), 48000);
                float previewPeak = 0.f;
                for (float s : buf)
                    previewPeak = std::max(previewPeak, std::abs(s));
                require(previewPeak > .02f, "Acoustics preview plays even when class is toggled off");
            }
            // Background ocean bed stays click-free across full LFO wrap cycles (>60s), and swells enter softly.
            {
                SoundscapeEngine bedEng(48000.f, 42u);
                bedEng.setVolume(.70f);
                bedEng.setStartupFadeSeconds(0.f);
                bedEng.setClassMask(soundClassBit(SoundClass::WaterBed));
                float maxStep = 0.f, prevL = 0.f, prevR = 0.f;
                bool havePrev = false;
                for (int sec = 0; sec < 65; sec++) {
                    bedEng.render(buf.data(), 48000);
                    for (size_t i = 0; i < 48000; i++) {
                        float l = buf[i * 2], r = buf[i * 2 + 1];
                        if (havePrev) {
                            maxStep = std::max(maxStep, std::abs(l - prevL));
                            maxStep = std::max(maxStep, std::abs(r - prevR));
                        }
                        prevL = l;
                        prevR = r;
                        havePrev = true;
                    }
                }
                require(maxStep < .02f, "evolving ocean bed has no abrupt phase-wrap discontinuities");

                // All 4 multi-gesture Shakuhachi styles enter gently and stay finite/bounded.
                SoundscapeEngine shEng(48000.f, 555u);
                shEng.setVolume(.70f);
                shEng.setStartupFadeSeconds(0.f);
                shEng.setClassMask(0);
                for (int i = 0; i < 4; i++)
                    shEng.render(buf.data(), 48000);
                for (int style = 0; style < 4; style++) {
                    shEng.previewClass(SoundClass::Shakuhachi);
                    double onsetSq = 0.0, peakSq = 0.0;
                    for (int sec = 0; sec < 11; sec++) {
                        shEng.render(buf.data(), 48000);
                        if (sec == 0) {
                            for (size_t i = 0; i < 7200 * 2; i++)
                                onsetSq += double(buf[i]) * buf[i];
                        }
                        double secSq = 0.0;
                        for (float s : buf) {
                            require(std::isfinite(s) && std::abs(s) <= 1.0f, "shakuhachi sample finite");
                            secSq += double(s) * s;
                        }
                        peakSq = std::max(peakSq, secSq / double(buf.size()));
                    }
                    double onsetRms = std::sqrt(onsetSq / double(7200 * 2));
                    double peakRms = std::sqrt(peakSq);
                    require(peakRms > .008 && onsetRms < peakRms * .2f,
                            "shakuhachi phrases enter softly out of breath and reach clear tone");
                }

                // Subglacial Vault (biome 1): pure-tone shakuhachi, click-free biome morph, and airy polar voices.
                SoundscapeEngine iceEng(48000.f, 777u);
                iceEng.setVolume(.70f);
                iceEng.setStartupFadeSeconds(0.f);
                iceEng.setClassMask(soundClassBit(SoundClass::WaterBed));
                float morphMaxStep = 0.f, mPrevL = 0.f, mPrevR = 0.f;
                bool mHavePrev = false;
                for (int sec = 0; sec < 8; sec++) {
                    iceEng.setEnvironment(1.f, 1.f, (sec >= 2 && sec < 6) ? 1 : 0);
                    iceEng.render(buf.data(), 48000);
                    for (size_t i = 0; i < 48000; i++) {
                        float l = buf[i * 2], r = buf[i * 2 + 1];
                        require(std::isfinite(l) && std::isfinite(r) && std::abs(l) <= 1.f && std::abs(r) <= 1.f,
                                "subglacial morph samples finite");
                        if (mHavePrev) {
                            morphMaxStep = std::max(morphMaxStep, std::abs(l - mPrevL));
                            morphMaxStep = std::max(morphMaxStep, std::abs(r - mPrevR));
                        }
                        mPrevL = l;
                        mPrevR = r;
                        mHavePrev = true;
                    }
                }
                require(morphMaxStep < .02f, "biome audio transition between Luminous Deep and Subglacial Vault is click-free");

                iceEng.setEnvironment(1.f, 1.f, 1);
                iceEng.setClassMask(0);
                for (int i = 0; i < 4; i++)
                    iceEng.render(buf.data(), 48000);
                for (int style = 0; style < 4; style++) {
                    iceEng.previewClass(SoundClass::Shakuhachi);
                    double onsetSq = 0.0, peakSq = 0.0;
                    for (int sec = 0; sec < 11; sec++) {
                        iceEng.render(buf.data(), 48000);
                        if (sec == 0) {
                            for (size_t i = 0; i < 7200 * 2; i++)
                                onsetSq += double(buf[i]) * buf[i];
                        }
                        double secSq = 0.0;
                        for (float s : buf) {
                            require(std::isfinite(s) && std::abs(s) <= 1.0f, "subglacial shakuhachi finite");
                            secSq += double(s) * s;
                        }
                        peakSq = std::max(peakSq, secSq / double(buf.size()));
                    }
                    double onsetRms = std::sqrt(onsetSq / double(7200 * 2));
                    double peakRms = std::sqrt(peakSq);
                    require(peakRms > .008 && onsetRms < peakRms * .2f,
                            "subglacial shakuhachi enters softly and sustains pure luminous tone");
                }
                for (SoundClass cls : {SoundClass::DeepDrone, SoundClass::IceResonance, SoundClass::MedusaGong,
                                       SoundClass::GlassTap, SoundClass::FeedDrop, SoundClass::Echolocation}) {
                    iceEng.previewClass(cls);
                    float peak = 0.f;
                    for (int sec = 0; sec < 4; sec++) {
                        iceEng.render(buf.data(), 48000);
                        for (float s : buf) {
                            require(std::isfinite(s) && std::abs(s) <= 1.0f, "subglacial voice finite");
                            peak = std::max(peak, std::abs(s));
                        }
                    }
                    require(peak > .005f, "subglacial voice produces audible output");
                }
            }
            // Mute and pause must smoothly ramp to exact silence.
            SoundscapeEngine eng(48000.f, 42u);
            eng.setVolume(.75f);
            eng.setStartupFadeSeconds(0.f);
            eng.trigger(SoundCue::GlassTap, 0.f, 1.f, 1.f);
            eng.render(buf.data(), 24000);
            eng.setEnabled(false);
            eng.render(buf.data(), 48000);
            float muteTailPeak = 0.f;
            for (size_t i = 44000 * 2; i < 48000 * 2; i++)
                muteTailPeak = std::max(muteTailPeak, std::abs(buf[i]));
            require(muteTailPeak == 0.f, "muting ramps smoothly to exact silence");

            eng.setEnabled(true);
            eng.render(buf.data(), 12000);
            eng.setPaused(true);
            eng.render(buf.data(), 48000);
            float pauseTailPeak = 0.f;
            for (size_t i = 44000 * 2; i < 48000 * 2; i++)
                pauseTailPeak = std::max(pauseTailPeak, std::abs(buf[i]));
            require(pauseTailPeak == 0.f, "pausing ramps smoothly to exact silence");

            // MedusaGong cooldown keeps dense jellyfish scenes from ever sounding busy.
            SoundscapeEngine g1(48000.f, 99u), g2(48000.f, 99u);
            g1.setVolume(.75f);
            g2.setVolume(.75f);
            g1.setStartupFadeSeconds(0.f);
            g2.setStartupFadeSeconds(0.f);
            g1.trigger(SoundCue::MedusaGong, 0.f, 1.f, 1.f);
            g2.trigger(SoundCue::MedusaGong, 0.f, 1.f, 1.f);
            g2.trigger(SoundCue::MedusaGong, 0.f, 1.f, 1.f);
            std::vector<float> b1(24000 * 2), b2(24000 * 2);
            g1.render(b1.data(), 24000);
            g2.render(b2.data(), 24000);
            float maxDiff = 0.f;
            for (size_t i = 0; i < b1.size(); i++)
                maxDiff = std::max(maxDiff, std::abs(b1[i] - b2[i]));
            require(maxDiff < 1e-6f, "medusa gong global cooldown suppresses immediate double-triggers");

            // Offline stereo WAV export writes valid RIFF/WAVE header and payload.
            auto wavPath = std::filesystem::temp_directory_path() / "digital_fish_tank_audio_test.wav";
            std::filesystem::remove(wavPath);
            require(writeWavStereo(wavPath.string(), b1.data(), 24000, 48000), "WAV export succeeds");
            std::ifstream in(wavPath, std::ios::binary);
            char hdr[12]{};
            in.read(hdr, 12);
            require(std::string(hdr, 4) == "RIFF" && std::string(hdr + 8, 4) == "WAVE" &&
                        std::filesystem::file_size(wavPath) == 44 + 24000 * 4,
                    "WAV file has valid RIFF/WAVE header and expected PCM byte length");
            in.close();
            std::filesystem::remove(wavPath);
        }
        // Multi-biome environments: Subglacial Vault (ice ceiling, no plants) and Sulphur Spires (chimneys, updrafts).
        {
            for (int b = 0; b < int(biomes.size()); ++b) {
                Simulation bSim(42);
                bSim.setBiome(b);
                bSim.loadGroups(Simulation::defaultBiomeGroups(b));
                // A hunter can take a lantern fish within the first two seconds.
                if (b == 2)
                    require(bSim.stats.counts[size_t(Species::Shoal)] == 48 &&
                                bSim.stats.counts[size_t(Species::Hunter)] == 2,
                            "Sulphur Spires starts with sparse shoals and two hunters");
                for (int i = 0; i < 120; i++)
                    bSim.step(1 / 60.f);
                require(bSim.stats.counts[size_t(Species::Octopus)] == (b == 3 ? 2 : 0),
                        "Reef Octopuses only appear by default in The Kraken's Lair");
                if (b == 0) {
                    require(bSim.stats.counts[size_t(Species::Ribbon)] == 0 &&
                                bSim.stats.counts[size_t(Species::Shrimp)] == 6 &&
                                bSim.groups.back().species == Species::Shrimp &&
                                bSim.groups.back().sizeGuide == .8f,
                            "Luminous Deep starts with six shrimp at 0.8 size and no ribbon worms");
                    require(bSim.surfaceFloor(900, .15f) < deepBed &&
                                bSim.surfaceFloor(900, .85f) > deepBed,
                            "Luminous Deep seabed recedes with depth");
                }
                if (b == 1)
                    require(bSim.stats.counts[size_t(Species::Ribbon)] == 0 &&
                                bSim.stats.counts[size_t(Species::Shrimp)] == 14,
                            "Subglacial Vault keeps its shrimp and omits ribbon worms by default");
                if (b == 2) {
                    require(biomes[2].defaultPalette == 4, "Sulphur Spires defaults to the Violet Bloom palette");
                    require(bSim.stats.counts[size_t(Species::Squid)] == 1 &&
                                bSim.stats.counts[size_t(Species::Eel)] == 0 &&
                                bSim.stats.counts[size_t(Species::Shrimp)] == 14 &&
                                bSim.stats.counts[size_t(Species::Ribbon)] == 0 &&
                                bSim.stats.counts[size_t(Species::Medusa)] == 0,
                            "Sulphur Spires defaults to sparse shoals, two hunters, a lone squid, and fourteen vent shrimp");
                }
                if (b == 3) {
                    require(bSim.stats.counts[size_t(Species::Medusa)] == 0 &&
                                bSim.stats.counts[size_t(Species::Shrimp)] == 0 &&
                                bSim.stats.counts[size_t(Species::Ribbon)] == 0 &&
                                bSim.stats.counts[size_t(Species::Octopus)] == 2,
                            "Kraken's Lair default roster excludes jellyfish & shrimp and features 2 Reef Octopuses");
                    // Verify the two Octopuses act independently rather than mirroring each other in lockstep!
                    std::vector<const Creature *> octos;
                    for (const auto &c : bSim.creatures)
                        if (c.species == Species::Octopus)
                            octos.push_back(&c);
                    require(octos.size() == 2 &&
                                (length(octos[0]->p - octos[1]->p) > 80.f ||
                                 octos[0]->cephMode != octos[1]->cephMode ||
                                 length(octos[0]->destination - octos[1]->destination) > 80.f),
                            "multiple Octopuses diverge into independent decisions and locations");
                }
                for (const auto &c : bSim.creatures) {
                    require(std::isfinite(c.p.x) && std::isfinite(c.p.y), "biome creature positions finite");
                    if (b == 1)
                        require(c.p.y >= bSim.iceCeiling(c.p.x) - 2.f,
                                "Subglacial Vault creatures stay beneath the overhanging ice ceiling");
                    if (b == 4)
                        require(c.p.y >= bSim.surfaceCeiling(c.p.x) - 2.f,
                                "Sunlit Reef creatures stay beneath the top liquid-mirror water surface");
                }
                if (b == 4) {
                    require(bSim.corals.size() >= 20, "Sunlit Reef generates procedural coral colonies");
                    require(bSim.stats.counts[size_t(Species::Angelfish)] == 4 &&
                                bSim.stats.counts[size_t(Species::Lyretail)] == 4 &&
                                bSim.stats.counts[size_t(Species::Octopus)] == 0 &&
                                bSim.stats.counts[size_t(Species::Shrimp)] == 0,
                            "Sunlit Reef defaults to peaceful tropical fish (shoals, Emperor Angels, Sunburst Lyretails)");
                }
                if (b == 6) {
                    require(bSim.isDefaultBiomeRoster(6) && bSim.stats.counts[size_t(Species::Shoal)] == 30 &&
                                bSim.stats.counts[size_t(Species::Eel)] == 2 &&
                                bSim.stats.counts[size_t(Species::Shrimp)] == 12 &&
                                bSim.stats.counts[size_t(Species::Squid)] == 2, "whale fall roster");
                    auto saved = parseTankConfig(serializeTankConfig(defaultTankConfig(42, 6)));
                    require(saved && saved->biome == 6 && saved->groups == bSim.groups &&
                                saved->soundMixes.mask(6) == defaultSoundMask(6), "whale fall config round trip");
                    require(!bSim.bonePlumes.empty() && bSim.marineSnow.size() == 1700,
                            "whale fall populates bone ridges and snow");
                    // Even a sudden alarm or tail kick must leave the reflected
                    // light continuous. Check both the response and its release.
                    auto &shrimp = *std::find_if(bSim.creatures.begin(), bSim.creatures.end(),
                                                 [](const Creature &c) { return c.species == Species::Shrimp; });
                    float initial = shrimp.whaleGlow, last = initial, change = 0;
                    for (int frame = 0; frame < 180; ++frame) {
                        if (frame == 0)
                            shrimp.fear = shrimp.activity = 1.f;
                        bSim.step(1.f / 60);
                        require(shrimp.whaleGlow >= 0 && shrimp.whaleGlow <= 1 &&
                                    std::abs(shrimp.whaleGlow - last) < .01f,
                                "whale fall light changes smoothly through a startle");
                        change = std::max(change, std::abs(shrimp.whaleGlow - initial));
                        last = shrimp.whaleGlow;
                    }
                    require(change > .01f, "whale fall light still pulses");
                    V2 n;
                    const V2 skull{670, whaleBed - 150}, passage{951, whaleBed - 170};
                    require(bSim.clearance(skull, n, .7f) < 0 && bSim.clearance(skull, n, .18f) > 70 &&
                                bSim.clearance(passage, n, .4f) > 80,
                            "skull blocks swimmers while middle rib passage remains open");
                }
                if (b == 7) {
                    require(bSim.roots.size() > 40 && !bSim.leaves.empty() && bSim.creatures.size() == 104 &&
                                !bSim.nurseryVisitor.passing(), "mangrove nursery starts in calm water");
                    Simulation nursery = bSim;
                    auto leaf = nursery.leaves.front();
                    nursery.nurseryVisitor.age = 0.f;
                    auto entry = nursery.nurseryVisitorPosition();
                    for (int i = 0; i < 100; ++i)
                        nursery.step(1.f / 60);
                    require(nursery.leaves.front().p.y > leaf.p.y && nursery.leaves.front().phase != leaf.phase,
                            "a mangrove leaf tumbles as it sinks");
                    for (const auto &fish : nursery.creatures)
                        require(fish.hideTime == 0 || length(fish.p - nursery.nurseryVisitorPosition()) < 310,
                                "the visitor's arrival leaves distant juveniles undisturbed");
                    for (int i = 0; i < 260; ++i)
                        nursery.step(1.f / 60);
                    int hiding = 0, sheltered = 0;
                    for (const auto &fish : nursery.creatures) {
                        if (fish.hideTime <= 0)
                            continue;
                        require(nursery.shelter(fish.destination) > .8f, "startled fish choose root cover");
                        ++hiding;
                        sheltered += nursery.shelter(fish.p) > .5f;
                    }
                    float travel = std::abs(entry.x - nursery.nurseryVisitorPosition().x);
                    require(hiding > 0 && hiding < 52 && sheltered > 0 && travel > 350 && travel < 700,
                            "only part of the nursery takes cover during the slow approach");
                    auto age = nursery.nurseryVisitor.age;
                    nursery.resizeHabitat(2400);
                    require(nursery.nurseryVisitor.age == age, "resize preserves the visit");
                    for (const auto &fish : nursery.creatures)
                        require(fish.hideTime == 0 || nursery.shelter(fish.destination) > .8f,
                                "resize preserves each occupied refuge");
                    float slow = 1e4f, fast = 0, bank = 0;
                    auto phase = nursery.nurseryVisitor.phase;
                    int pushes = 0, reversals = 0;
                    for (int i = 0; i < 3000 && nursery.nurseryVisitor.passing(); ++i) {
                        const auto &v = nursery.nurseryVisitor;
                        slow = std::min(slow, v.speed);
                        fast = std::max(fast, v.speed);
                        bank = std::max(bank, std::abs(v.bank));
                        require(v.phase >= phase && std::isfinite(v.y) && v.depth > 0 && v.depth < 1,
                                "the visitor keeps its stroke through the turn");
                        phase = v.phase;
                        float tail = v.tailOffset(), speed = v.speed;
                        nursery.step(1.f / 60);
                        if (!v.passing())
                            break;
                        float sweep = std::abs(v.tailOffset() - tail) * 60;
                        if (sweep > 1.3f * speed) {
                            require(v.speed > speed, "a strong tail sweep propels the visitor");
                            ++pushes;
                        } else if (sweep < .1f * speed) {
                            require(v.speed < speed, "visitor coasts through a tail reversal");
                            ++reversals;
                        }
                    }
                    require(pushes > 20 && reversals > 20 && fast < 155 && fast > slow * 1.6f && bank > .04f,
                            "visitor banks, coasts and powers away at a measured pace");
                    nursery.leaves.front().settled = 8.f;
                    nursery.step(.02f);
                    require(nursery.leaves.front().p.y < 0 && nursery.nurseryVisitor.age < -12,
                            "next leaf enters from the surface during the quiet interval");
                    for (int i = 0; i < 90; ++i)
                        nursery.step(1.f / 60);
                    for (const auto &fish : nursery.creatures)
                        require(fish.hideTime == 0, "shoals resume foraging after the scare");
                    nursery.setBiome(0);
                    require(nursery.leaves.empty() && nursery.roots.empty(), "leaving the nursery clears its scenery");
                }
                if (b == 5) {
                    require(bSim.kelp.size() >= 30 && bSim.isDefaultBiomeRoster(5) &&
                                bSim.stats.counts[size_t(Species::Shrimp)] == 0,
                            "Kelp Forest seeds the forest and its own roster");
                    const auto &k = bSim.kelp.back();
                    require(bSim.shelter(k.nodes[12]) > .75f, "moving stipe provides cover");
                    Simulation stirred = bSim;
                    stirred.stirring = true;
                    stirred.stirAt = k.nodes[15] + V2{0, 105};
                    for (int n = 0; n < 45; ++n) {
                        bSim.step(1 / 60.f);
                        stirred.step(1 / 60.f);
                    }
                    const auto &bent = stirred.kelp.back();
                    require(length(k.nodes[0] - bent.nodes[0]) == 0 && length(k.nodes[22] - bent.nodes[22]) > 6,
                            "kelp responds to stirring while its holdfast stays fixed");
                    for (const auto &plant : stirred.kelp)
                        for (int j = 1; j <= Kelp::segments; ++j)
                            require(plant.nodes[j].y < plant.nodes[j - 1].y &&
                                        std::abs(length(plant.nodes[j] - plant.nodes[j - 1]) -
                                                 plant.height / Kelp::segments) < .002f,
                                    "stipes rise without stretching in strong current");
                    auto bladeVertices = [](const Simulation &sim) {
                        Camera wide;
                        wide.extent *= 2.f; // Include the entire forest even at maximum sway.
                        Scene forest;
                        forest.build(sim, wide, 0, false);
                        const auto &v = forest.mesh.vertices;
                        return std::count_if(v.begin(), v.end(), [](const Vertex &p) {
                            return p.a >= 0 && p.u > 1.5f && p.u < 2.5f && p.v < 1.5f;
                        });
                    };
                    auto blades = bladeVertices(bSim);
                    require(blades > 0 && blades == bladeVertices(stirred),
                            "kelp keeps its blades as the stems bend");
                    float bend = bent.bend[15];
                    stirred.resizeHabitat(2200.f);
                    require(stirred.kelp.back().bend[15] == bend, "resize preserves kelp motion");
                    stirred.setBiome(0);
                    require(stirred.kelp.empty(), "leaving the forest clears the stipes");
                }
                if (b == 3) {
                    // The Kraken's Lair: wide open sunlit center, real carved hiding nooks & squeeze gaps,
                    // and clean SDF containment for all creatures including squeezing Octopus.
                    require(bSim.grottoSDF({bSim.width * .5f, 520.f}) > 180.f,
                            "Kraken's Lair has generous open water in the center");
                    for (V2 nook : bSim.grottoNooks()) {
                        require(bSim.grottoSDF(nook) > 20.f, "Kraken's Lair hiding nooks are navigable open cavities");
                        require(bSim.shelter(nook) > .5f, "Kraken's Lair nooks provide real shelter cover");
                    }
                    for (int step = 0; step < 360; step++) {
                        bSim.step(1 / 60.f);
                        for (const auto &c : bSim.creatures) {
                            if (c.cooldown > 0)
                                continue;
                            V2 n;
                            float effR = c.species == Species::Octopus ? bodyRadius(c) * .72f : bodyRadius(c);
                            require(bSim.clearance(bodyCentre(c), n, c.depth) >= effR - .4f,
                                    "Kraken's Lair creatures stay clear of cavern walls and boulders");
                        }
                    }
                    require(bSim.lairLight({900.f, 410.f}, .75f) >
                                2.f * bSim.lairLight(bSim.grottoNooks()[0], .75f),
                            "the skylight illuminates animals more strongly than the den");
                    require(bSim.dens[0].owner && bSim.dens[1].owner &&
                                bSim.dens[0].owner != bSim.dens[1].owner,
                            "octopuses occupy distinct home dens");
                    auto garden = isolated(Species::Octopus);
                    garden.setBiome(3);
                    auto &keeper = garden.creatures.front();
                    auto &den = garden.dens[0];
                    require(den.available, "found a shelf for gardening");
                    keeper.p = den.floor + den.normal * 24.f + V2{70.f, -25.f};
                    keeper.v = {};
                    keeper.depth = .8f;
                    keeper.depthStage = 0;
                    keeper.cephMode = CephMode::JetSwim;
                    keeper.modeTimer = den.timer = 0.f;
                    keeper.arms.clear();
                    V2 initial = den.shellPosition(0);
                    bool returning = false, lifted = false;
                    for (int step = 0; step < 900 && !den.visits; ++step) {
                        garden.step(1.f / 60.f);
                        returning |= den.phase == LairDen::Phase::Returning;
                        if (den.phase == LairDen::Phase::Tending && den.timer > 2.5f && den.timer < 4.9f) {
                            V2 shell = den.shellPosition(0);
                            require(length(keeper.arms[den.arm].pos.back() - shell) < 5.f,
                                    "the arm tip holds the moving shell");
                            lifted |= garden.grottoSDF(shell) > 7.f;
                        }
                    }
                    require(returning && lifted && den.visits == 1 && length(den.shellPosition(0) - initial) > 20.f,
                            "a keeper returns, lifts and deposits a shell in its collection");
                    int slot = den.slots[0];
                    garden.resizeHabitat(3870.f);
                    require(den.available && den.slots[0] == slot && den.owner == keeper.id &&
                                std::abs(garden.grottoSDF(den.shellPosition(0))) < 6.f,
                            "the collection stays on its shelf after resizing");
                    garden.setBiome(0);
                    require(!garden.dens[0].available && garden.lairLight({}, .8f) == 1.f,
                            "cave shadows and shells stay in the lair");

                    // A return becoming due on final approach must wait for
                    // the octopus to land, rest and release the exposed rock.
                    auto ledge = isolated(Species::Octopus);
                    ledge.setBiome(3);
                    auto &visitor = ledge.creatures.front();
                    visitor.depth = visitor.depthTarget = .72f;
                    visitor.depthStage = 0;
                    visitor.cephMode = CephMode::JetSwim;
                    visitor.modeTimer = 8.f;
                    visitor.destination = {ledge.width * .40f, 970.f - bodyRadius(visitor) - 10.f};
                    visitor.p = visitor.destination - V2{0.f, 68.f};
                    visitor.arms.clear();
                    ledge.dens[0].timer = 0.f;
                    for (int step = 0; step < 360; ++step)
                        ledge.step(1.f / 60.f);
                    require(ledge.dens[0].owner == visitor.id && ledge.dens[0].phase == LairDen::Phase::Away &&
                                visitor.cephMode == CephMode::PerchCamouflage && length(visitor.v) < 10.f &&
                                ledge.grottoSDF(visitor.p) <= bodyRadius(visitor) + 8.f,
                            "Octopus settles on the exposed boulder before a due den visit");
                    testPerchAppearance(ledge);
                    for (int step = 0; step < 45 * 60 && ledge.dens[0].phase == LairDen::Phase::Away; ++step)
                        ledge.step(1.f / 60.f);
                    require(ledge.dens[0].phase == LairDen::Phase::Returning,
                            "Octopus resumes its home visit after resting outside");

                    // Verify Octopus in The Kraken's Lair can actually navigate into a crevice and reach upper overhangs!
                    auto octoCave = isolated(Species::Octopus);
                    octoCave.setBiome(3);
                    auto &oc = octoCave.creatures[0];
                    auto nooks = octoCave.grottoNooks();
                    // Each placement starts a new foreground scenario, even
                    // when the previous swim ended partway through a dive.
                    auto placeOnFrontPlane = [&](V2 p) {
                        oc.p = p;
                        oc.v = {};
                        oc.depth = oc.depthTarget = .72f;
                        oc.depthVel = oc.zFacing = 0.f;
                        oc.depthStage = 0;
                        oc.arms.clear();
                    };
                    // Test 1: Enter Left Shadowed Den crevice from open center.
                    placeOnFrontPlane({octoCave.width * .42f, 800.f});
                    oc.cephMode = CephMode::JetSwim;
                    oc.destination = nooks[0]; // Left deep shadowed den
                    oc.modeTimer = 12.f;
                    bool enteredCrevice = false;
                    for (int step = 0; step < 480; step++) {
                        octoCave.step(1 / 60.f);
                        if (length(oc.p - nooks[0]) < 95.f)
                            enteredCrevice = true;
                    }
                    require(enteredCrevice, "Octopus successfully navigates into Kraken's Lair rocky crevice");
                    // Test 2: Swim up to upper-left cave ceiling overhang and latch on!
                    placeOnFrontPlane({octoCave.width * .38f, 520.f});
                    oc.cephMode = CephMode::JetSwim;
                    oc.destination = nooks[2]; // Upper-left cave ceiling overhang
                    oc.modeTimer = 12.f;
                    bool reachedUpperRock = false;
                    for (int step = 0; step < 420; step++) {
                        octoCave.step(1 / 60.f);
                        if (oc.p.y < 320.f && (oc.surfaceKind == SurfaceKind::CaveCeiling || oc.cephMode == CephMode::GlassClimb))
                            reachedUpperRock = true;
                    }
                    require(reachedUpperRock, "Octopus ventures up to upper cave overhangs and climbs ceiling rock");
                    // Test 2b: Under a rock ceiling overhang, mantle tucks along the underside rather than hanging vertically!
                    placeOnFrontPlane(nooks[2]);
                    oc.cephMode = CephMode::PerchCamouflage;
                    oc.modeTimer = 6.f;
                    bool tuckedUnderCeiling = false;
                    for (int step = 0; step < 180; step++) {
                        octoCave.step(1 / 60.f);
                        if (step > 60 && oc.surfaceKind == SurfaceKind::CaveCeiling) {
                            auto sh = octoCave.nearestSurface(oc.p, oc.depth);
                            V2 mDir{std::cos(oc.angle), std::sin(oc.angle)};
                            tuckedUnderCeiling |= (std::abs(mDir.x) > .65f && dot(mDir, sh.normal) > .15f);
                        }
                    }
                    require(tuckedUnderCeiling,
                            "Octopus tucks mantle horizontally along rock underside instead of hanging vertically");
                    // Test 2c: Right den-roof rock spur tip — exact SDF projection with no phantom y=635 shelf!
                    placeOnFrontPlane({octoCave.width * .78f, 650.f});
                    oc.cephMode = CephMode::PerchCamouflage;
                    oc.modeTimer = 8.f;
                    for (int step = 0; step < 120; step++)
                        octoCave.step(1 / 60.f);
                    SurfaceHit spurHit = octoCave.nearestSurface(oc.p, oc.depth);
                    require(std::abs(octoCave.grottoSDF(spurHit.point)) < 2.5f &&
                                spurHit.dist <= bodyRadius(oc) + 8.f,
                            "Octopus clings flush to the true rock spur surface rather than hovering at arm's length");
                    // Test 2d: Two Octopuses placed on the same perch recognize each other and separate!
                    Simulation octoPair(42);
                    octoPair.setBiome(3);
                    octoPair.loadGroups({{1, Species::Octopus, 2, 6, 1.f, SchoolingProfile::Natural}});
                    octoPair.creatures[0].p = {octoPair.width * .48f, 920.f};
                    octoPair.creatures[1].p = {octoPair.width * .48f + 90.f, 920.f};
                    octoPair.creatures[0].v = octoPair.creatures[1].v = {};
                    octoPair.creatures[0].cephMode = CephMode::PerchCamouflage;
                    octoPair.creatures[1].cephMode = CephMode::BenthicWalk;
                    octoPair.creatures[0].modeTimer = 15.f;
                    octoPair.creatures[1].modeTimer = 15.f;
                    for (int step = 0; step < 240; step++)
                        octoPair.step(1 / 60.f);
                    require(length(octoPair.creatures[0].p - octoPair.creatures[1].p) > 170.f,
                            "peer Octopuses sense each other and avoid occupying the same rock perch");
                    // Test 2e: 3D depth roaming in The Kraken's Lair (FG -> Mid -> Far through archway -> FG) & biome gating!
                    auto octo3d = isolated(Species::Octopus);
                    octo3d.setBiome(3);
                    auto &o3 = octo3d.creatures[0];
                    o3.p = {octo3d.width * .48f, 620.f};
                    o3.v = {};
                    o3.depth = .74f;
                    o3.depthTarget = .34f;
                    o3.depthStage = 1;
                    o3.cephMode = CephMode::JetSwim;
                    o3.destination = {octo3d.width * .48f, 640.f};
                    o3.modeTimer = 14.f;
                    o3.arms.clear();
                    float fgScale = creatureScale(o3);
                    bool sawTurnAway = false, reachedMid = false, poppedOnRock = false;
                    float diveGlide = 0.f;
                    for (int step = 0; step < 300; step++) {
                        float prevD = o3.depth;
                        octo3d.step(1 / 60.f);
                        require(o3.zFacing >= -.71f, "foreground dive retains a side profile");
                        if (o3.zFacing < -.55f) {
                            diveGlide += std::abs(o3.v.x) / 60.f;
                            sawTurnAway = true;
                        }
                        if (prevD >= .46f && o3.depth < .46f && octo3d.grottoSDF(o3.p) < 25.f)
                            poppedOnRock = true;
                        if (o3.depthStage == 2 && o3.depth < .40f)
                            reachedMid = true;
                    }
                    require(sawTurnAway && diveGlide > 55.f && reachedMid && !poppedOnRock &&
                                creatureScale(o3) < fgScale * .80f,
                            "Octopus turns away in open water and dives smoothly to midground with perspective scale");
                    // Dive Midground -> Far abyss through Left Archway!
                    o3.depthStage = 3;
                    o3.depthTarget = .14f;
                    o3.destination = {.362f * octo3d.width, 745.f};
                    o3.modeTimer = 16.f;
                    bool reachedFar = false;
                    for (int step = 0; step < 480; step++) {
                        octo3d.step(1 / 60.f);
                        require(o3.zFacing >= -.71f, "arch dive stays oblique to the viewer");
                        if (o3.depthStage == 4 && o3.depth < .20f)
                            reachedFar = true;
                    }
                    require(reachedFar && creatureScale(o3) < fgScale * .55f,
                            "Octopus dives through archway behind background ridge into far depth band");
                    require(o3.modeTimer > 34.f, "the far excursion leaves time for several passes behind the arches");
                    // Emerge back toward viewer Far -> Mid -> Foreground!
                    o3.depthStage = 5;
                    o3.depthTarget = .72f;
                    o3.destination = {.362f * octo3d.width, 745.f};
                    o3.modeTimer = 24.f;
                    bool sawTurnToward = false, returnedFg = false;
                    float glide = 0.f;
                    for (int step = 0; step < 720; step++) {
                        octo3d.step(1 / 60.f);
                        require(o3.zFacing <= .71f, "an emerging octopus stays oblique to the camera");
                        if (o3.zFacing > .55f) {
                            glide += std::abs(o3.v.x) / 60.f;
                            sawTurnToward = true;
                        }
                        if (o3.depthStage == 0 && o3.depth >= .62f)
                            returnedFg = true;
                    }
                    require(sawTurnToward && returnedFg && glide > 45.f,
                            "Octopus glides sideways as it emerges through the archway to the foreground");
                    // Verify strict biome gating: deep Octopus resets cleanly to foreground in non-Kraken biomes!
                    o3.depth = .18f;
                    o3.depthStage = 4;
                    o3.zFacing = -.8f;
                    octo3d.setBiome(0);
                    require(o3.depth >= .64f && o3.depthStage == 0 && o3.zFacing == 0.f,
                            "Octopus 3D depth roaming is strictly gated to The Kraken's Lair");
                    // Test 3: Exit Left Shadowed Den crevice cleanly around the overhang to reach upper ceiling rock!
                    placeOnFrontPlane(nooks[0]);
                    oc.cephMode = CephMode::JetSwim;
                    oc.destination = nooks[2]; // Upper-left ceiling overhang (blocked straight up by bluff roof!)
                    oc.modeTimer = 14.f;
                    bool exitedCreviceToTop = false;
                    for (int step = 0; step < 660; step++) {
                        octoCave.step(1 / 60.f);
                        if (oc.p.y < 360.f)
                            exitedCreviceToTop = true;
                    }
                    require(exitedCreviceToTop,
                            "Octopus exits Left Den crevice around rock overhang to reach upper cavern");
                    // Test 4: Startling an Octopus inside Left Den (tapping to its right) escapes OUT into open water!
                    placeOnFrontPlane(nooks[0]);
                    oc.cephMode = CephMode::PerchCamouflage;
                    oc.inkCooldown = 0.f;
                    octoCave.tapGlass(nooks[0] + V2{95.f, 0.f}); // Raw 'away' points straight left into solid rock!
                    for (int step = 0; step < 150; step++)
                        octoCave.step(1 / 60.f);
                    require(oc.p.x > octoCave.width * .24f,
                            "startled Octopus inside crevice steers out the opening into open water instead of into rock");
                }
                if (b == 2) {
                    require(!bSim.chimneys.empty(), "Sulphur Spires generates hydrothermal chimneys");
                    bool hasFg = false, hasBg = false;
                    for (const auto &ch : bSim.chimneys) {
                        hasFg = hasFg || (!ch.background && ch.ventCount > 0);
                        hasBg = hasBg || ch.background;
                    }
                    require(hasFg && hasBg, "Sulphur Spires builds both foreground smoking and background chimneys");
                    // Add a shrimp group to verify bottom-dwellers & fish never get stuck on rocks or in lower-right corner.
                    bSim.addGroup(Species::Shrimp, 9);
                    std::vector<V2> beforePos(bSim.creatures.size());
                    for (size_t i = 0; i < bSim.creatures.size(); i++)
                        beforePos[i] = bSim.creatures[i].p;
                    int shrimpMoved = 0, shrimpCount = 0;
                    for (int step = 0; step < 900; step++) {
                        bSim.step(1 / 60.f);
                        for (const auto &c : bSim.creatures) {
                            if (c.cooldown > 0)
                                continue;
                            V2 normal;
                            require(bSim.clearance(bodyCentre(c), normal, c.depth) >= bodyRadius(c) - .2f,
                                    "Sulphur Spires creatures respect depth-aware massif clearance");
                            if (c.species == Species::Shrimp && c.swimming)
                                require(bSim.clearance(c.destination, normal, c.depth) >= bodyRadius(c) + 10.f,
                                        "Sulphur Spires shrimp always target valid clear destinations");
                        }
                    }
                    int stuckCorner = 0;
                    for (size_t i = 0; i < bSim.creatures.size(); i++) {
                        const auto &c = bSim.creatures[i];
                        if (c.cooldown > 0)
                            continue;
                        if (c.species == Species::Shrimp) {
                            shrimpCount++;
                            if (length(c.p - beforePos[i]) > 35.f)
                                shrimpMoved++;
                        }
                        if (c.p.x > bSim.width - 110.f && c.p.y > worldH - 120.f &&
                            length(c.p - beforePos[i]) < 25.f)
                            stuckCorner++;
                    }
                    require(shrimpCount > 0 && shrimpMoved * 2 >= shrimpCount,
                            "Sulphur Spires shrimp continue moving freely instead of getting stuck on rocks");
                    require(stuckCorner == 0, "no creatures stuck in Sulphur Spires lower-right corner");
                }
                Camera cam;
                Scene bScene;
                bScene.build(bSim, cam, 0, false, -1, 0);
                if (b == openVoyage) {
                    require(bScene.mesh.vertexCount() == 0 && bScene.mesh.school.empty() &&
                                bSim.groups.empty() && bSim.creatures.empty() && bSim.sardines.empty() &&
                                bSim.journey.swimmer.time > 1.9f,
                            "Open Voyage advances the 3D swimmer without emitting tank geometry");
                } else {
                    require(bScene.mesh.vertices.size() > 1000, "biome scene geometry renders");
                }
                if (b == 3) {
                    bool behindLip = false, atOpening = false, inSkylight = false;
                    for (const auto &v : bScene.mesh.vertices) {
                        if (v.a == -500.f || v.a == -505.f)
                            behindLip = v.a == -500.f;
                        if (v.a != -515.f)
                            continue;
                        require(behindLip, "lair bubbles are in front of the arch and behind the rock lip");
                        V2 p = cam.world({v.x, v.y});
                        if (p.y > 925.f) {
                            require(std::abs(p.x - bSim.width * .5f) < 100.f,
                                    "bubbles emerge from the central gap");
                            atOpening = true;
                        }
                        inSkylight |= p.y < 250.f;
                    }
                    require(atOpening && inSkylight, "the plume spans the cave floor to the skylight");
                }
                if (b == 6) {
                    const auto &v = bScene.mesh.vertices;
                    auto findLayer = [&](float code) {
                        return std::find_if(v.begin(), v.end(), [&](const Vertex &a) { return a.a == code; });
                    };
                    auto rear = findLayer(-540.f), front = findLayer(-545.f), floor = findLayer(-700.f);
                    require(floor < rear && rear < front && front != v.end(),
                            "perspective seabed extends behind both bone layers");
                    require(bSim.surfaceFloor(900, .2f) < whaleBed &&
                                bSim.surfaceFloor(900, .8f) > whaleBed,
                            "near scavengers can forage lower in the frame than distant fish");
                    require(std::any_of(rear, front, [](const Vertex &a) { return a.a > 0; }),
                            "creatures and plumes are drawn between bone layers");
                }
                for (const auto &v : bScene.mesh.vertices)
                    require(std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.a),
                            "biome scene vertices finite");

                TankConfig cfg = defaultTankConfig(42);
                cfg.biome = b;
                auto roundTrip = parseTankConfig(serializeTankConfig(cfg));
                require(roundTrip.has_value() && roundTrip->biome == b,
                        "new biome keys serialize and parse cleanly in .tank configs");
            }
            // Graphics config persistence and GPU-tier auto-resolution.
            auto gfxDir = std::filesystem::temp_directory_path() / "digital_fish_tank_gfx_test";
            std::filesystem::remove_all(gfxDir);
            GraphicsConfig defGfx = loadGraphicsConfig(gfxDir);
            auto autoDiscrete = resolveGraphics(defGfx, 2);
            auto autoIntegrated = resolveGraphics(defGfx, 1);
            auto autoLow = resolveGraphics(defGfx, 0);
            require(autoDiscrete.quality == 2 && autoDiscrete.renderScalePct == 100 && !autoDiscrete.bloom,
                    "discrete GPU auto-resolves to High quality");
            require(autoIntegrated.quality == 1 && autoIntegrated.renderScalePct == 80 && !autoIntegrated.bloom,
                    "integrated GPU auto-resolves to Medium quality at 80% render scale");
            require(autoLow.quality == 0 && autoLow.renderScalePct == 65 && !autoLow.bloom,
                    "low-tier GPU auto-resolves to Low quality at 65% render scale");
            std::filesystem::create_directories(gfxDir);
            std::ofstream(gfxDir / "graphics.cfg") << "bloom = auto\n";
            require(!resolveGraphics(loadGraphicsConfig(gfxDir), 2).bloom, "legacy auto bloom defaults to off");
            GraphicsConfig forceBloom{};
            forceBloom.bloom = true;
            require(saveGraphicsConfig(forceBloom, gfxDir) && resolveGraphics(loadGraphicsConfig(gfxDir), 0).bloom,
                    "explicit bloom survives restart at any quality");
            require(!autoDiscrete.lowSmokeLighting && autoIntegrated.lowSmokeLighting &&
                        autoLow.lowSmokeLighting,
                    "automatic smoke and lighting follows the resolved quality preset");
            require(autoDiscrete.msaa == 4 && autoIntegrated.msaa == 1 && autoLow.msaa == 1,
                    "automatic 3D MSAA defaults to 4x on High and Off on Medium/Low");
            GraphicsConfig customGfx{1, 80, 0, 30, 1.15f};
            customGfx.smokeLighting = 0;
            customGfx.msaa = 2;
            require(saveGraphicsConfig(customGfx, gfxDir), "saveGraphicsConfig writes graphics.cfg");
            GraphicsConfig loadedGfx = loadGraphicsConfig(gfxDir);
            require(loadedGfx.quality == 1 && loadedGfx.renderScalePct == 80 && loadedGfx.bloom == 0 &&
                        loadedGfx.fpsLimit == 30 && std::abs(loadedGfx.uiScale - 1.15f) < .02f &&
                        loadedGfx.smokeLighting == 0 && loadedGfx.msaa == 2,
                    "loadGraphicsConfig restores saved graphics settings");
            loadedGfx.quality = 2;
            require(resolveGraphics(loadedGfx, 2).lowSmokeLighting &&
                        resolveGraphics(loadedGfx, 2).renderScalePct == 80 &&
                        resolveGraphics(loadedGfx, 2).msaa == 2,
                    "Low smoke/lighting and 2x MSAA override High defaults without changing render scale");
            loadedGfx.quality = 0;
            loadedGfx.smokeLighting = 1;
            loadedGfx.renderScalePct = 50;
            loadedGfx.msaa = 4;
            require(!resolveGraphics(loadedGfx, 0).lowSmokeLighting &&
                        resolveGraphics(loadedGfx, 0).renderScalePct == 50 &&
                        resolveGraphics(loadedGfx, 0).msaa == 4 &&
                        std::abs(resolveGraphics(loadedGfx, 0).renderScale - .5f) < 1e-4f,
                    "High smoke and lighting, 4x MSAA, and 50% render scale override automatic Low defaults");
            require(saveGraphicsConfig(loadedGfx, gfxDir) && loadGraphicsConfig(gfxDir).smokeLighting == 1 &&
                        loadGraphicsConfig(gfxDir).renderScalePct == 50 &&
                        loadGraphicsConfig(gfxDir).msaa == 4,
                    "explicit High smoke/lighting, 4x MSAA, and 50% render scale persist");
            std::filesystem::remove_all(gfxDir);
        }
        // Showcase Cephalopods: Octopus multi-mode locomotion, Squid bi-directional & jet locomotion,
        // adaptive camouflage, and fluid-advected InkCloud defence.
        {
            // 1. Octopus BenthicWalk & finite above-floor 8-arm hydrostat chains.
            auto octoWalk = isolated(Species::Octopus);
            auto &octo = octoWalk.creatures[0];
            octo.p = {700.f, octoWalk.floor(700.f) - 34.f};
            octo.v = {};
            octo.cephMode = CephMode::BenthicWalk;
            octo.modeTimer = 6.f;
            octo.arms.clear();
            V2 walkStart = octo.p;
            bool sawAnchored = false;
            for (int k = 0; k < 240; k++) {
                octoWalk.step(1 / 60.f);
                require(octo.arms.size() == 8, "octopus has 8 hydrostat arms");
                for (const auto &arm : octo.arms) {
                    sawAnchored |= arm.anchored;
                    for (V2 pt : arm.pos) {
                        require(std::isfinite(pt.x) && std::isfinite(pt.y), "finite octopus arm nodes");
                        require(pt.y <= octoWalk.floor(pt.x) + 1.f, "octopus arms stay above seabed");
                    }
                }
            }
            require(sawAnchored && length(octo.p - walkStart) > 25.f,
                    "octopus anchors arms and walks smoothly along seabed");

            // 2. Octopus GlassClimb along left tank wall.
            auto octoWall = isolated(Species::Octopus);
            auto &climber = octoWall.creatures[0];
            climber.p = {34.f, 680.f};
            climber.v = {};
            climber.cephMode = CephMode::GlassClimb;
            climber.wallClimbDir = -1;
            climber.modeTimer = 4.f;
            climber.arms.clear();
            float startY = climber.p.y;
            bool stayedNearGlass = false;
            for (int k = 0; k < 180; k++) {
                octoWall.step(1 / 60.f);
                if (climber.cephMode == CephMode::GlassClimb && climber.p.x < 70.f)
                    stayedNearGlass = true;
            }
            require(stayedNearGlass && climber.p.y < startY - 35.f,
                    "octopus climbs vertically along tank glass wall");

            // 3. Open-water Octopus never enters a cartoonish downward-bell parachute pose:
            //    even legacy ParachuteDrift immediately transitions to streamlined swimming with zero WebSpread!
            auto octoDrift = isolated(Species::Octopus);
            auto &drifter = octoDrift.creatures[0];
            drifter.p = {900.f, 380.f};
            drifter.v = {};
            drifter.cephMode = CephMode::ParachuteDrift;
            drifter.modeTimer = 4.f;
            drifter.arms.clear();
            float maxWeb = 0.f;
            bool sawStreamline = false, sawSpread = false;
            for (int k = 0; k < 120; k++) {
                octoDrift.step(1 / 60.f);
                maxWeb = std::max(maxWeb, drifter.webSpread);
                for (const auto &arm : drifter.arms) {
                    sawStreamline |= arm.role == ArmRole::Streamline;
                    sawSpread |= arm.role == ArmRole::WebSpread;
                }
            }
            require(maxWeb < .05f && !sawSpread && sawStreamline && drifter.cephMode != CephMode::ParachuteDrift,
                    "octopus skips cartoonish downward-leg parachute float and swims streamlined");

            // 3b. Interactive behaviorSeed produces distinct runs while preserving deterministic default seed!
            Simulation runA(42), runB(42);
            runA.behaviorSeed = 101u;
            runB.behaviorSeed = 202607u;
            runA.reset(42);
            runB.reset(42);
            runA.setBiome(3);
            runB.setBiome(3);
            runA.loadGroups(Simulation::defaultBiomeGroups(3));
            runB.loadGroups(Simulation::defaultBiomeGroups(3));
            V2 octoPosA{}, octoPosB{};
            for (const auto &c : runA.creatures)
                if (c.species == Species::Octopus) {
                    octoPosA = c.p;
                    break;
                }
            for (const auto &c : runB.creatures)
                if (c.species == Species::Octopus) {
                    octoPosB = c.p;
                    break;
                }
            require(length(octoPosA - octoPosB) > 25.f,
                    "distinct behaviorSeed values vary creature placement and behavior across runs");

            // 4. Octopus PerchCamouflage rises at rest and snaps to InkEscape + startle flash on close tapGlass.
            auto octoCamo = isolated(Species::Octopus);
            auto &camo = octoCamo.creatures[0];
            camo.p = {820.f, octoCamo.floor(820.f) - 26.f};
            camo.v = {};
            camo.cephMode = CephMode::PerchCamouflage;
            camo.camoGoal = 1.f;
            camo.modeTimer = 10.f;
            camo.inkCooldown = 0.f;
            camo.arms.clear();
            for (int k = 0; k < 240; k++)
                octoCamo.step(1 / 60.f);
            SurfaceHit sitHit = octoCamo.nearestSurface(camo.p, camo.depth);
            require(camo.camoBlend > .65f && sitHit.dist <= bodyRadius(camo) + 5.f,
                    "octopus sits flush on substrate and blends into camouflage during PerchCamouflage");
            V2 tapPt = camo.p + V2{35.f, -20.f};
            octoCamo.tapGlass(tapPt);
            require(camo.cephMode == CephMode::InkEscape && camo.flashEnergy > .8f && !octoCamo.inkClouds.empty(),
                    "close glass tap triggers octopus startle flash, InkEscape, and InkCloud");
            V2 cloudOrig = octoCamo.inkClouds[0].puffs[0].p;
            float r0 = octoCamo.inkClouds[0].puffs[0].radius;
            require(octoCamo.shelter(octoCamo.inkClouds[0].origin) > .25f,
                    "ink cloud provides concealment shelter");
            float escapeCamo = 0.f;
            for (int k = 0; k < 180; k++) {
                octoCamo.step(1 / 60.f);
                escapeCamo = std::max(escapeCamo, camo.camoBlend);
            }
            require(escapeCamo > .55f, "octopus engages vanish camouflage during InkEscape after releasing ink");
            require(!octoCamo.inkClouds.empty() && octoCamo.inkClouds[0].puffs[0].radius > r0 &&
                        length(octoCamo.inkClouds[0].puffs[0].p - cloudOrig) > 5.f,
                    "ink cloud puffs expand and advect with tank currents");
            for (int k = 0; k < 1000; k++)
                octoCamo.step(1 / 60.f);
            require(octoCamo.inkClouds.empty(), "ink cloud dissipates and expires cleanly");
            // 4b. Calm Octopus spontaneously plays with its chromatophore skin colour!
            camo.cephMode = CephMode::BenthicWalk;
            camo.fear = 0.f;
            camo.camoBlend = 0.f;
            camo.skinPlayTimer = .1f;
            camo.skinPlayEnergy = 0.f;
            float peakPlay = 0.f;
            for (int k = 0; k < 60; k++) {
                octoCamo.step(1 / 60.f);
                peakPlay = std::max(peakPlay, camo.skinPlayEnergy);
            }
            require(peakPlay > .75f, "calm octopus spontaneously triggers playful skin colour display");

            // 5. Vespera Squid 10-arm structure (8 arms + 2 longer feeding tentacles), breathing mantle, and InkDart.
            auto squidTest = isolated(Species::Squid);
            auto &sq = squidTest.creatures[0];
            sq.p = {900.f, 460.f};
            sq.v = {-25.f, 0.f};
            sq.angle = 0.f;
            sq.destination = {460.f, 460.f};
            sq.squidSteerDir = {-1.f, 0.f};
            sq.cephMode = CephMode::MantleJet;
            sq.squidBackward = true;
            sq.modeTimer = 4.f;
            sq.inkCooldown = 0.f;
            sq.arms.clear();
            squidTest.step(1 / 60.f);
            require(sq.arms.size() == 8 && std::none_of(sq.arms.begin(), sq.arms.end(),
                                                        [](const ArmChain &a) { return a.isTentacle; }),
                    "squid has 8 sleek arms without trailing feeding tentacles");
            float minInfl = 1.f, maxInfl = -1.f;
            bool sawSiphonPuff = false;
            for (int k = 0; k < 180; k++) {
                squidTest.step(1 / 60.f);
                minInfl = std::min(minInfl, sq.mantleInflation);
                maxInfl = std::max(maxInfl, sq.mantleInflation);
                sawSiphonPuff |= !squidTest.siphonPuffs.empty();
                for (const auto &arm : sq.arms)
                    for (V2 pt : arm.pos)
                        require(std::isfinite(pt.x) && std::isfinite(pt.y), "finite squid arm nodes");
            }
            require(maxInfl - minInfl > .12f && !sawSiphonPuff,
                    "squid mantle visibly inhales and contracts during MantleJet without emitting thrust rings");
            // 5b. Squid arcs smoothly on shallow turns, swims bidirectionally, and never spins in place!
            sq.p = {700.f, 460.f};
            sq.v = {-40.f, 0.f};
            sq.cephMode = CephMode::BiDirCruise;
            sq.squidBackward = true;
            sq.modeTimer = 6.f;
            sq.angle = 0.f;
            sq.angularVelocity = 0.f;
            sq.squidYawTurning = false;
            sq.squidLoopTurn = false;
            sq.destination = sq.p + V2{-280.f, 180.f}; // ~33 deg shallow turn (mantle-first!)
            sq.squidSteerDir = norm(sq.destination - sq.p);
            float peakTurnYaw = 0.f, maxAngleStep = 0.f, prevAng = sq.angle;
            bool flippedOnShallow = false;
            for (int k = 0; k < 120; k++) {
                squidTest.step(1 / 60.f);
                peakTurnYaw = std::max(peakTurnYaw, std::abs(sq.bodyYaw));
                maxAngleStep = std::max(maxAngleStep, std::abs(std::remainder(sq.angle - prevAng, 2 * pi)));
                prevAng = sq.angle;
                flippedOnShallow |= sq.squidYawTurning;
            }
            V2 mantleLead = rotate({-1.f, 0.f}, sq.angle);
            float glideAlign = length(sq.v) > 5.f ? dot(mantleLead, norm(sq.v)) : 0.f;
            require(!flippedOnShallow && maxAngleStep < .035f && peakTurnYaw > .15f && glideAlign > .75f,
                    "squid carves smooth non-jerky mantle-first arc on shallow turns");
            // Large reversals smoothly switch to arms-first swimming or carve a wide moving arc—never spin on the spot!
            bool sawArmsFirst = false, sawWideLoop = false, spunInPlace = false;
            for (int trial = 0; trial < 14; trial++) {
                sq.p = {880.f, 480.f};
                sq.v = {-38.f, 0.f};
                sq.angle = 0.f;
                sq.angularVelocity = 0.f;
                sq.squidYawTurning = false;
                sq.squidLoopTurn = false;
                sq.squidBackward = true;
                sq.squidYaw = 0.f;
                sq.cephMode = CephMode::BiDirCruise;
                sq.modeTimer = 6.f;
                sq.destination = sq.p + V2{420.f, 20.f}; // 177 deg reversal behind squid!
                sq.squidSteerDir = norm(sq.destination - sq.p);
                for (int k = 0; k < 90; k++) {
                    squidTest.step(1 / 60.f);
                    spunInPlace |= sq.squidYawTurning;
                    sawArmsFirst |= !sq.squidBackward;
                    sawWideLoop |= sq.squidLoopTurn;
                }
                for (const auto &arm : sq.arms)
                    for (V2 pt : arm.pos)
                        require(std::isfinite(pt.x) && std::isfinite(pt.y), "finite squid arms through bidirectional reversal");
            }
            require(!spunInPlace && sawArmsFirst && sawWideLoop,
                    "squid reverses cleanly into arms-first swimming or wide moving arcs without spinning on the spot");
            // 5c. Reactive chromatophore skin ripple triggers when brushing close to rock/wall!
            sq.p = {52.f, 460.f};
            sq.skinPlayEnergy = 0.f;
            sq.chromaCooldown = 0.f;
            squidTest.step(1 / 60.f);
            require(sq.skinPlayEnergy > .85f,
                    "squid triggers reactive chromatophore colour ripple near wall or rock surface");
            sq.p = {900.f, 460.f};
            squidTest.tapGlass(sq.p + V2{40.f, 10.f});
            require(sq.cephMode == CephMode::InkDart && sq.flashEnergy > .7f && !squidTest.inkClouds.empty(),
                    "close glass tap triggers squid InkDart flash and InkCloud");
            // 5d. Squid banks into a 3/4 or dorsal plan view when changing height.
            {
                auto bankTest = isolated(Species::Squid);
                auto &bs = bankTest.creatures[0];
                float peakPlan = 0.f;
                for (float startTime : {0.f, 12.f, 24.f}) {
                    bankTest.time = startTime;
                    bs.p = {820.f, 760.f};
                    bs.v = {26.f, -34.f};
                    bs.angle = std::atan2(-34.f, 26.f);
                    bs.squidRoll = 0.f;
                    bs.squidYawTurning = false;
                    bs.squidBackward = false;
                    bs.cephMode = CephMode::BiDirCruise;
                    bs.destination = {1120.f, 260.f};
                    bs.squidSteerDir = norm(bs.destination - bs.p);
                    bs.modeTimer = 6.f;
                    for (int k = 0; k < 150; k++) {
                        bankTest.step(1 / 60.f);
                        require(std::isfinite(bs.squidRoll), "finite squid bank roll");
                        peakPlan = std::max(peakPlan, std::sin(bs.squidRoll));
                    }
                }
                require(peakPlan > .80f, "squid banks toward dorsal plan view when climbing");
            }

            // 6. Per-biome default tank configs serialize and restore cleanly (Sulphur Spires -> Squid, Kraken's Lair -> Octopus).
            TankConfig spiresCfg = defaultTankConfig(42, 2);
            auto parsedSpires = parseTankConfig(serializeTankConfig(spiresCfg));
            require(parsedSpires.has_value() && parsedSpires->biome == 2, "Sulphur Spires default config parses");
            bool hasSquid = false, spiresHasJelly = false;
            for (const auto &g : parsedSpires->groups) {
                hasSquid |= g.species == Species::Squid;
                spiresHasJelly |= g.species == Species::Medusa;
            }
            require(hasSquid && !spiresHasJelly,
                    "Sulphur Spires default config includes Vespera Squid and excludes jellyfish");

            TankConfig lairCfg = defaultTankConfig(42, 3);
            auto parsedLair = parseTankConfig(serializeTankConfig(lairCfg));
            require(parsedLair.has_value() && parsedLair->biome == 3, "Kraken's Lair default config parses");
            bool hasOcto = false, hasJelly = false, hasShrimp = false;
            for (const auto &g : parsedLair->groups) {
                hasOcto |= g.species == Species::Octopus;
                hasJelly |= g.species == Species::Medusa;
                hasShrimp |= g.species == Species::Shrimp;
            }
            require(hasOcto && !hasJelly && !hasShrimp,
                    "Kraken's Lair default config includes Reef Octopus and excludes jellyfish & shrimp");

            TankConfig reefCfg = defaultTankConfig(42, 4);
            auto parsedReef = parseTankConfig(serializeTankConfig(reefCfg));
            require(parsedReef.has_value() && parsedReef->biome == 4, "Sunlit Reef default config parses");

            // 7. Tropical reef fish (Emperor Angel & Sunburst Lyretail): feeding bloom, tap startle & territorial bullying!
            {
                Simulation reef(42);
                reef.setBiome(4);
                reef.loadGroups(Simulation::defaultBiomeGroups(4));
                Creature *angel = nullptr, *lyre = nullptr, *shoal = nullptr;
                for (auto &c : reef.creatures) {
                    if (c.species == Species::Angelfish && !angel)
                        angel = &c;
                    else if (c.species == Species::Lyretail && !lyre)
                        lyre = &c;
                    else if (c.species == Species::Shoal && !shoal)
                        shoal = &c;
                }
                require(angel && lyre && shoal, "Sunlit Reef spawns Emperor Angel, Sunburst Lyretail and Shoal");
                // 7a. Feeding bloom attracts both Angelfish & Lyretail.
                V2 foodPt = {900.f, 480.f};
                angel->p = {740.f, 480.f};
                lyre->p = {1060.f, 480.f};
                reef.releaseNutrients(foodPt, 1.5f);
                require(angel->feedingMemory > 5.f && lyre->feedingMemory > 5.f,
                        "nutrient release attracts both Emperor Angel and Sunburst Lyretail");
                float dAngel0 = length(angel->p - foodPt), dLyre0 = length(lyre->p - foodPt);
                for (int k = 0; k < 90; k++)
                    reef.step(1 / 60.f);
                require(length(angel->p - foodPt) < dAngel0 - 25.f && length(lyre->p - foodPt) < dLyre0 - 25.f,
                        "Emperor Angel and Sunburst Lyretail swim toward feeding bloom");

                // 7b. Glass tap startles both Angelfish & Lyretail away from tap!
                angel->p = {860.f, 480.f};
                lyre->p = {940.f, 480.f};
                reef.tapGlass({900.f, 480.f});
                require(angel->fear > .5f && lyre->fear > .5f && angel->feedingMemory == 0.f,
                        "glass tap startles Emperor Angel and Sunburst Lyretail");
                for (int k = 0; k < 45; k++)
                    reef.step(1 / 60.f);
                require(length(angel->p - V2{900.f, 480.f}) > 80.f && length(lyre->p - V2{900.f, 480.f}) > 85.f,
                        "startled Emperor Angel and Sunburst Lyretail dart away from glass tap");

                // 7c. Occasional territorial bullying chases nearby smaller Shoal fish and scatters them!
                bool sawBully = false;
                for (int trial = 0; trial < 12 && !sawBully; trial++) {
                    angel->p = {900.f, 480.f};
                    angel->fear = 0.f;
                    angel->evasionMemory = 0.f;
                    angel->chromaCooldown = 0.f;
                    angel->target = -1;
                    angel->modeTimer = 0.f;
                    shoal->p = {955.f, 480.f};
                    shoal->fear = 0.f;
                    reef.step(1 / 60.f);
                    if (angel->target >= 0 && angel->modeTimer > 0.f)
                        sawBully = true;
                }
                require(sawBully, "Emperor Angel occasionally initiates territorial chase against smaller Shoal fish");
                int chase = angel->target;
                angel->finWavePhase = 8.f * pi - .03f;
                for (int k = 0; k < 30; k++) {
                    float beat = angel->finWavePhase;
                    reef.step(1 / 60.f);
                    float advance = std::remainder(angel->finWavePhase - beat, 8.f * pi);
                    require(advance > .12f && advance < .23f,
                            "angel tail maintains cadence through wrap and chase");
                    require(angel->target == chase && angel->modeTimer > 0.f, "territorial chase persists");
                }
                require(shoal->fear > .25f, "smaller Shoal fish scatters when bullied by larger reef fish");
                reef.releaseNutrients(angel->p + V2{125.f, 0.f});
                require(angel->target < 0 && angel->modeTimer == 0.f, "fresh food interrupts a chase");

                // An angel visits a particular coral, tips down to graze and returns to cruising.
                Simulation garden(42);
                garden.setBiome(4);
                garden.loadGroups({{1, Species::Angelfish, 1, 3, 1.f}});
                auto &grazer = garden.creatures.front();
                bool approached = false, grazed = false, departed = false;
                for (int k = 0; k < 90 * 60 && !departed; ++k) {
                    garden.step(1 / 60.f);
                    if (grazer.reefMode == ReefMode::ApproachCoral)
                        approached = true;
                    if (grazer.reefMode == ReefMode::Browse) {
                        require(approached && length(grazer.p - grazer.destination) < 35.f,
                                "angel holds station at the end of a coral approach");
                        require(std::any_of(garden.corals.begin(), garden.corals.end(), [&](const auto &coral) {
                                    return coral.x == grazer.gazeTarget.x && coral.y > grazer.gazeTarget.y;
                                }), "angel grazes at a real colony");
                        grazed |= grazer.stroke > .6f && grazer.bodyPitch * std::cos(grazer.bodyYaw) > .25f;
                    }
                    departed = grazed && grazer.reefMode == ReefMode::Cruise;
                }
                require(departed, "angel nibbles coral and moves on");

                // The follower joins a passing fish in its own group and breaks formation to feed.
                Simulation pair(42);
                pair.setBiome(4);
                pair.loadGroups({{1, Species::Lyretail, 2, 1, 1.f}});
                auto &leader = pair.creatures[0];
                auto &follower = pair.creatures[1];
                leader.p = {850, 490};
                follower.p = {715, 450};
                for (auto &fish : pair.creatures) {
                    fish.destination = {1500, 500};
                    fish.v = {35, 0};
                    fish.rest = 0;
                    fish.locomotionClock = 20;
                }
                float lowDrive = 1, highDrive = 0;
                for (int k = 0; k < 240; ++k) {
                    float beat = follower.finWavePhase;
                    pair.step(1 / 60.f);
                    require(follower.reefMode == ReefMode::Follow && follower.partnerId == leader.id &&
                                leader.reefMode == ReefMode::Cruise, "lyretails form a stable staggered pair");
                    float advance = std::remainder(follower.finWavePhase - beat, 8.f * pi);
                    require(advance > .06f && advance < .28f, "lyretail veil follows a continuous beat");
                    lowDrive = std::min(lowDrive, follower.swimDrive);
                    highDrive = std::max(highDrive, follower.swimDrive);
                }
                require(highDrive - lowDrive > .45f, "lyretail alternates surging and gliding");
                pair.releaseNutrients(follower.p + V2{-95, 0});
                pair.step(1 / 60.f);
                require(follower.reefMode != ReefMode::Follow && follower.feedingMemory > 0,
                        "feeding interrupts a paired swim");
                bool turned = false;
                for (int k = 0; k < 55; ++k) {
                    float yaw = follower.bodyYaw;
                    pair.step(1 / 60.f);
                    require(std::abs(follower.bodyYaw - yaw) < .19f, "reef fish turns smoothly towards food");
                    turned |= swimmerYaw(follower, -.01f) > swimmerYaw(follower, .13f) + .8f;
                }
                require(turned && follower.facingLeft, "nose leads the trailing veil in a feeding turn");

                // 7d. Wide / ultrawide fullscreen aspect ratios: fish actively utilize both outer wings!
                Simulation wideReef(42);
                wideReef.setBiome(4);
                wideReef.loadGroups(Simulation::defaultBiomeGroups(4));
                wideReef.resizeHabitat(4000.f);
                require(wideReef.corals.size() > 34, "ultrawide reef scales coral count to stay lush edge-to-edge");
                bool angelLeft = false, angelRight = false, lyreLeft = false, lyreRight = false;
                bool shoalLeft = false, shoalRight = false;
                for (int k = 0; k < 4800; k++) {
                    wideReef.step(1 / 60.f);
                    if (k < 600 || k % 15 != 0)
                        continue;
                    for (const auto &c : wideReef.creatures) {
                        if (c.cooldown > 0)
                            continue;
                        float u = c.p.x / wideReef.width;
                        if (c.species == Species::Angelfish) {
                            angelLeft |= (u < .20f);
                            angelRight |= (u > .80f);
                        } else if (c.species == Species::Lyretail) {
                            lyreLeft |= (u < .20f);
                            lyreRight |= (u > .80f);
                        } else if (c.species == Species::Shoal) {
                            shoalLeft |= (u < .12f);
                            shoalRight |= (u > .88f);
                        }
                    }
                }
                require(angelLeft && angelRight && lyreLeft && lyreRight && shoalLeft && shoalRight,
                        "reef fish actively cruise both outer wings on ultrawide aspect ratios");

                // 7e. Kraken's Lair rock edges: shoal fish must not get stuck rapid-flipping on rocks/alcoves.
                Simulation kraken(42);
                kraken.setBiome(3);
                kraken.loadGroups(Simulation::defaultBiomeGroups(3));
                std::vector<bool> prevFace(kraken.creatures.size(), false);
                std::vector<std::array<float, 6>> flipRing(kraken.creatures.size());
                std::vector<int> flipHead(kraken.creatures.size(), 0);
                std::vector<int> flipCount(kraken.creatures.size(), 0);
                for (size_t i = 0; i < kraken.creatures.size(); i++)
                    prevFace[i] = kraken.creatures[i].facingLeft;
                int worstRockEdgeFlips = 0;
                int leftAlcoveVisits = 0, rightAlcoveVisits = 0;
                for (int k = 0; k < 2400; k++) {
                    kraken.step(1 / 60.f);
                    for (size_t i = 0; i < kraken.creatures.size(); i++) {
                        const auto &c = kraken.creatures[i];
                        if (c.species != Species::Shoal || c.cooldown > 0)
                            continue;
                        if (c.facingLeft != prevFace[i]) {
                            prevFace[i] = c.facingLeft;
                            flipRing[i][size_t(flipHead[i])] = kraken.time;
                            flipHead[i] = (flipHead[i] + 1) % 6;
                            flipCount[i] = std::min(6, flipCount[i] + 1);
                        }
                        if (k > 600 && k % 30 == 0) {
                            if (c.p.x < kraken.width * .24f && c.p.y > 760.f)
                                leftAlcoveVisits++;
                            else if (c.p.x > kraken.width * .76f && c.p.y > 690.f)
                                rightAlcoveVisits++;
                        }
                        if (kraken.grottoSDF(c.p) < 65.f) {
                            int recent = 0;
                            for (int j = 0; j < flipCount[i]; j++)
                                if (kraken.time - flipRing[i][size_t(j)] <= 1.5f)
                                    recent++;
                            worstRockEdgeFlips = std::max(worstRockEdgeFlips, recent);
                        }
                    }
                }
                require(leftAlcoveVisits > 0 && rightAlcoveVisits > 0,
                        "shoal fish still visit the smaller alcoves in The Kraken's Lair");
                require(worstRockEdgeFlips <= 4,
                        "shoal fish do not get stuck rapidly flipping direction on Kraken's Lair rock edges");
            }
            {
                // 7f. Subglacial Vault nutrients: upwelling lifts nutrients off the base (no bottom
                // horizontal line) and shoals-only populations roam through open water over time.
                Simulation vault(42);
                vault.setBiome(1);
                vault.loadGroups({{1, Species::Shoal, 60, 0, 1.f, SchoolingProfile::Natural},
                                  {2, Species::Shoal, 60, 2, 1.f, SchoolingProfile::Natural}});
                for (auto &c : vault.field)
                    c = {};
                float minMeanX = 1e9f, maxMeanX = -1e9f;
                float minMeanY = 1e9f, maxMeanY = -1e9f;
                float worstBottomShare = 0.f;
                for (int step = 0; step < 180 * 60; step++) {
                    vault.step(1 / 60.f);
                    if (step >= 30 * 60 && step % 60 == 0) {
                        float sx = 0, sy = 0;
                        int live = 0, nearBottom = 0;
                        for (const auto &c : vault.creatures) {
                            if (c.cooldown > 0)
                                continue;
                            sx += c.p.x;
                            sy += c.p.y;
                            live++;
                            if (c.p.y > worldH - 180.f)
                                nearBottom++;
                        }
                        if (live > 0) {
                            minMeanX = std::min(minMeanX, sx / live);
                            maxMeanX = std::max(maxMeanX, sx / live);
                            minMeanY = std::min(minMeanY, sy / live);
                            maxMeanY = std::max(maxMeanY, sy / live);
                            worstBottomShare = std::max(worstBottomShare, float(nearBottom) / live);
                        }
                    }
                }
                double bottomFood = 0, midFood = 0, upperFood = 0;
                int bottomN = 0, midN = 0, upperN = 0;
                for (int y = 0; y < fieldH; y++) {
                    float py = (y + .5f) * (worldH / fieldH);
                    for (int x = 0; x < fieldW; x++) {
                        float food = vault.field[size_t(y * fieldW + x)].food;
                        if (py > worldH - 120.f) {
                            bottomFood += food;
                            bottomN++;
                        } else if (py >= 420.f && py <= 820.f) {
                            midFood += food;
                            midN++;
                        } else if (py >= 240.f && py < 420.f) {
                            upperFood += food;
                            upperN++;
                        }
                    }
                }
                double meanBottom = bottomFood / std::max(1, bottomN);
                double meanMid = midFood / std::max(1, midN);
                double meanUpper = upperFood / std::max(1, upperN);
                std::cout << "Subglacial shoals-only (180s): food bottom=" << meanBottom << " mid=" << meanMid
                          << " upper=" << meanUpper << ", centroid X=[" << minMeanX << "," << maxMeanX
                          << "] Y=[" << minMeanY << "," << maxMeanY << "], worstBottomShare="
                          << worstBottomShare << ", meanEnergy=" << vault.stats.meanEnergy << "\n";
                require(meanMid > meanBottom * 1.4 && meanUpper > meanBottom,
                        "subglacial upwelling keeps nutrients higher in mid/upper water than at the bottom edge");
                require(meanBottom < .18, "no glowing horizontal nutrient band along subglacial base");
                require(worstBottomShare < .35f, "shoals-only population does not congregate at the bottom");
                require(maxMeanY < 760.f && minMeanY < 620.f,
                        "shoals-only population occupies mid/upper subglacial water");
                require(vault.stats.meanEnergy > .5f, "shoals-only population stays well fed in subglacial vault");

                // All four easter egg timers randomize their initial countdown so short
                // sessions and biome cycling have a chance of early appearances.
                bool earlySeal = false, earlyTurtle = false, earlyVisitor = false, earlyShark = false;
                for (uint32_t s = 1; s <= 40; ++s) {
                    Simulation probe(s);
                    require(probe.seal.age <= -15.f && probe.seal.age >= -40.f, "seal initial wait bounded");
                    require(probe.turtle.age <= -20.f && probe.turtle.age >= -900.f, "turtle initial wait bounded");
                    require(probe.visitor.age <= -20.f && probe.visitor.age >= -330.f,
                            "visitor initial wait bounded");
                    earlySeal |= probe.seal.age > -25.f;
                    earlyTurtle |= probe.turtle.age > -120.f;
                    earlyVisitor |= probe.visitor.age > -120.f;
                    probe.setBiome(silverTide);
                    require(probe.shark.age <= -20.f && probe.shark.age >= -600.f, "shark initial wait bounded");
                    earlyShark |= probe.shark.age > -120.f;
                }
                require(earlySeal && earlyTurtle && earlyVisitor && earlyShark,
                        "every easter egg can appear within the first two minutes across seeds");

                // Drifting upwelling nutrients in Sulphur Spires, Kraken's Lair, Sunlit Reef,
                // and Kelp Forest keep mid-water fed without forming a glowing bottom strip.
                for (int b : {2, 3, 4, 5}) {
                    Simulation bio(42);
                    bio.setBiome(b);
                    bio.loadGroups({});
                    for (auto &c : bio.field)
                        c = {};
                    for (int step = 0; step < 60 * 60; step++)
                        bio.step(1 / 60.f);
                    double btm = 0, mid = 0;
                    int btmN = 0, midN = 0;
                    for (int y = 0; y < fieldH; y++) {
                        float py = (y + .5f) * (worldH / fieldH);
                        for (int x = 0; x < fieldW; x++) {
                            float food = bio.field[size_t(y * fieldW + x)].food;
                            if (py > worldH - 90.f) {
                                btm += food;
                                btmN++;
                            } else if (py >= 360.f && py <= 820.f) {
                                mid += food;
                                midN++;
                            }
                        }
                    }
                    double meanB = btm / std::max(1, btmN);
                    double meanM = mid / std::max(1, midN);
                    require(meanM > meanB * 1.4 && meanB < .18,
                            "drifting biome keeps nutrients in mid-water rather than a bottom strip");
                }

                // 7g. Octopus added to non-Kraken biomes (e.g. Subglacial Vault with Medusae):
                // steers smoothly around jellyfish at all visual depths and never perches on the
                // bottomless vault floor edge.
                {
                    Simulation vaultOcto(42);
                    vaultOcto.setBiome(1);
                    vaultOcto.loadGroups({{1, Species::Medusa, 6, 1, 1.1f},
                                          {2, Species::Octopus, 2, 0, 1.f}});
                    // Force a mix of background-depth (<0.46) and foreground-depth Medusae to verify
                    // Kraken's Lair 3D-plane skip never lets octopuses ghost through jellyfish outside Lair.
                    int mIdx = 0;
                    for (auto &c : vaultOcto.creatures)
                        if (c.species == Species::Medusa)
                            c.depth = (mIdx++ % 2 == 0) ? .25f : .75f;
                    int bellContacts = 0, bottomWalkTicks = 0;
                    float octoTravel = 0.f;
                    V2 prevOctoPos{};
                    bool hasPrev = false;
                    for (int step = 0; step < 90 * 60; step++) {
                        vaultOcto.step(1 / 60.f);
                        for (size_t i = 0; i < vaultOcto.creatures.size(); i++) {
                            const auto &a = vaultOcto.creatures[i];
                            if (a.species != Species::Octopus || a.cooldown > 0)
                                continue;
                            if (i == vaultOcto.creatures.size() - 1) {
                                if (hasPrev)
                                    octoTravel += length(a.p - prevOctoPos);
                                prevOctoPos = a.p;
                                hasPrev = true;
                            }
                            if (a.p.y > worldH - 90.f &&
                                (a.cephMode == CephMode::BenthicWalk || a.cephMode == CephMode::PerchCamouflage))
                                bottomWalkTicks++;
                            for (const auto &b : vaultOcto.creatures) {
                                if (b.species != Species::Medusa || b.cooldown > 0)
                                    continue;
                                float d = length(bodyCentre(a) - bodyCentre(b));
                                float minSep = bodyRadius(a) + bodyRadius(b);
                                require(d >= minSep - 1.5f,
                                        "octopus never passes through a jellyfish bell in Subglacial Vault");
                                if (d < minSep + 6.f)
                                    bellContacts++;
                            }
                        }
                    }
                    std::cout << "Subglacial Vault octopus+medusa (90s): travel=" << octoTravel
                              << " bellContacts=" << bellContacts << " bottomWalkTicks=" << bottomWalkTicks << "\n";
                    require(bottomWalkTicks == 0,
                            "octopus does not walk or perch on the bottomless Subglacial Vault edge");
                    require(bellContacts < 90, "octopus proactively steers around jellyfish in Subglacial Vault");
                    require(octoTravel > 1200.f, "octopus actively navigates open water in Subglacial Vault");
                }
            }
        }
        std::cout << "Determinism, ecology, predator avoidance, capture, hatching, field transport, "
                     "collisions, audio, biomes, cephalopods and scene geometry passed.\n";
    } catch (const std::exception &e) {
        std::cerr << "FAIL: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
