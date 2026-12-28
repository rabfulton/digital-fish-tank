#include "parallel.hpp"
#include "scene.hpp"
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <iostream>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
using namespace tank;
static void require(bool good, const char *text) {
    if (!good)
        throw std::runtime_error(text);
}
static void testReefCache() {
    Simulation reef(42);
    reef.setBiome(4);
    reef.loadGroups({{1, Species::Angelfish, 1, 3, 1.f}});
    reef.corals.resize(3);
    for (int i = 0; i < 3; ++i) {
        auto &c = reef.corals[i];
        c.type = i + 1;
        c.foreground = true;
        c.depth = .86f + i * .06f;
    }
    Camera camera;
    Scene scene;
    auto &mesh = scene.mesh;
    auto coralDraws = [&] {
        return std::count_if(mesh.draws.begin(), mesh.draws.end(), [](auto d) { return d.cached; });
    };
    reef.creatures[0].depth = .4f; // Between the first two colonies.
    scene.build(reef, camera, 0, false);
    auto cached = mesh.staticVertices;
    require(cached && !cached->empty() && coralDraws() == 2, "fish splits the static reef into two draws");
    auto checkFootprints = [&](const auto &vertices, int count) {
        int corners = 0;
        for (const auto &v : vertices) {
            if (v.a == reefFoot) {
                ++corners;
                require(std::abs(v.u) == 1 && std::abs(v.v) == 1, "contact quad spans the colony footprint");
            } else if (v.a <= reefBranch) {
                require(reefBranch - v.a <= 1.f, "coral opacity stays in range");
            }
        }
        require(corners == 6 * count, "one contact quad per foreground colony");
    };
    checkFootprints(*cached, 2);
    checkFootprints(mesh.vertices, 1);
    auto animated = mesh.vertices;
    reef.corals.back().sway.tip = .3f;
    scene.build(reef, camera, 0, false);
    require(cached == mesh.staticVertices && animated.size() == mesh.vertices.size() &&
                std::memcmp(animated.data(), mesh.vertices.data(), animated.size() * sizeof(Vertex)) != 0,
            "sea fans animate independently of cached coral");
    reef.creatures[0].depth = .9f;
    scene.build(reef, camera, 0, false);
    require(cached == mesh.staticVertices && coralDraws() == 1, "fish in front allows adjacent draws to merge");
    Scene fresh;
    setWorkerCount(1);
    fresh.build(reef, camera, 0, false);
    setWorkerCount(4);
    require(mesh.draws.size() == fresh.mesh.draws.size(), "cached and fresh draw counts match");
    for (size_t i = 0; i < mesh.draws.size(); ++i) {
        auto a = mesh.range(mesh.draws[i]), b = fresh.mesh.range(fresh.mesh.draws[i]);
        require(a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size_bytes()) == 0,
                "cached parallel reef matches freshly generated serial geometry in order");
    }
    camera.zoom = 1.8f;
    scene.build(reef, camera, 0, false);
    require(mesh.staticVertices != cached, "zoom refreshes screen-space antialiasing");
    cached = mesh.staticVertices;
    reef.corals.front().genome++;
    scene.build(reef, camera, 0, false);
    require(mesh.staticVertices != cached, "changed colony refreshes the cache");
    reef.setBiome(1);
    scene.build(reef, camera, 0, false);
    require(!mesh.staticVertices && !coralDraws(), "leaving the reef releases cached geometry");
}
static void testFieldDiffusion() {
    // Compare the separable neighbour lookups against four independent
    // samples, including the clamped last row and non-integral X strides.
    Simulation sim(42);
    sim.setBiome(3);
    std::vector<std::array<float, 4>> cells(fieldW * fieldH);
    std::vector<float> rates(cells.size());
    constexpr float dt = .05f;
    for (float width : {1800.f, 2000.f, 2397.5f}) {
        sim.resizeHabitat(width);
        sim.stirring = true;
        sim.stirAt = {390, 720};
        for (size_t i = 0; i < cells.size(); ++i)
            sim.field[i] = {random01(uint32_t(i)), random01(uint32_t(i + cells.size()))};
        sim.prepareFieldCompute(cells.data(), rates.data());
        const float dx = width / fieldW, dy = worldH / fieldH;
        auto expected = sim.field;
        for (int i = 0; i < fieldW * fieldH; ++i) {
            V2 p{(i % fieldW + .5f) * width / fieldW, (i / fieldW + .5f) * dy};
            auto c = sim.sample(p - V2{cells[i][2], cells[i][3]} * dt);
            float food = 0, scent = 0;
            for (V2 d : {V2{dx, 0}, V2{-dx, 0}, V2{0, dy}, V2{0, -dy}}) {
                auto neighbour = sim.sample(p + d);
                food += neighbour.food;
                scent += neighbour.scent;
            }
            c.food += dt * ((food - 4 * c.food) * .6f - .018f * c.food);
            c.scent += dt * ((scent - 4 * c.scent) * .9f - .12f * c.scent);
            expected[i] = {clamp(c.food + dt * rates[i], 0, 3), clamp(c.scent, 0, 2)};
        }
        sim.updateField(dt);
        require(!std::memcmp(expected.data(), sim.field.data(), sizeof(expected)),
                "diffusion changed at a neighbour or grid boundary");
    }
}

static void testLairNutrients() {
    Simulation lair(42);
    lair.setBiome(3);
    std::vector<std::array<float, 4>> cells(fieldW * fieldH);
    std::vector<float> direct(cells.size()), cached(cells.size());
    // A width change invalidates the old mask even before the rebuild.
    for (float width : {2317.f, 1800.f}) {
        lair.width = width;
        lair.prepareFieldCompute(cells.data(), direct.data());
        lair.rebuildBiomeStructures();
        lair.prepareFieldCompute(cells.data(), cached.data());
        require(direct == cached, "cached grotto changed nutrient rates");
        lair.time += 10.f;
    }
}
static void testStreamedScene() {
    Simulation sim(42);
    Scene packed, streamed(Scene::Output::Vulkan);
    Camera camera;
    std::shared_ptr<const std::vector<Vertex>> cachedIce;
    // Reuse the scene across changing visitor slots, cached coral draws,
    // Silver Tide's appended shadow and an empty 3D frame.
    for (int biome : {5, 1, 4, silverTide, shipwreckBiome, 0}) {
        sim.setBiome(biome);
        sim.loadGroups(Simulation::defaultBiomeGroups(biome));
        sim.turtle.age = sim.turtle.duration * .5f;
        sim.seal.age = sim.seal.duration * .5f;
        sim.shark.age = sim.shark.duration * .5f;
        for (int frame = 0; frame < 2; ++frame) {
            sim.step(1 / 60.f);
            streamed.build(sim, camera, 0, false);
            auto &mesh = streamed.mesh;
            if (biome == shipwreckBiome) {
                require(!mesh.vertexCount() && mesh.draws.empty(), "3D frame retained tank vertices");
                continue;
            }
            packed.build(sim, camera, 0, false);
            const auto &expected = packed.mesh.vertices;
            if (biome == 1) {
                require(mesh.staticVertices && !mesh.staticVertices->empty(), "ice bands were not cached");
                if (frame)
                    require(cachedIce == mesh.staticVertices, "moving animals invalidated the ice");
                cachedIce = mesh.staticVertices;
                std::vector<Vertex> moving(mesh.dynamicCount()), ordered;
                mesh.copyDynamicVertices(moving.data());
                for (auto draw : mesh.draws) {
                    if (draw.school)
                        continue;
                    const auto &source = draw.cached ? *cachedIce : moving;
                    require(draw.first + draw.count <= source.size(), "ice range outside upload");
                    auto first = source.begin() + draw.first;
                    ordered.insert(ordered.end(), first, first + draw.count);
                }
                require(ordered.size() == expected.size() &&
                            !std::memcmp(expected.data(), ordered.data(), expected.size() * sizeof(Vertex)),
                        "ice cache changed vertices or depth order");
                if (frame) {
                    Camera zoomed = camera;
                    zoomed.zoom = 2.f;
                    streamed.build(sim, zoomed, 0, false);
                    require(mesh.staticVertices != cachedIce, "zoom retained stale ice");
                    cachedIce = mesh.staticVertices;
                    sim.reset(83);
                    streamed.build(sim, zoomed, 0, false);
                    require(mesh.staticVertices != cachedIce, "new habitat retained stale ice");
                }
                continue;
            }
            require(mesh.dynamicCount() == expected.size() && mesh.vertexCount() == packed.mesh.vertexCount(),
                    "streamed vertex count differs");
            std::vector<Vertex> uploaded(mesh.dynamicCount());
            mesh.copyDynamicVertices(uploaded.data());
            require(std::memcmp(expected.data(), uploaded.data(), expected.size() * sizeof(Vertex)) == 0,
                    "streamed upload changed vertex data or draw order");
        }
    }
}

static void testWreckWorkers() {
    auto simulate = [](unsigned workers) {
        setWorkerCount(workers);
        shipwreck::World world(42);
        for (int i = 0; i < 60; ++i)
            world.update(1 / 60.f);
        std::vector<shipwreck::FishInstance> fish;
        world.buildFishInstances(fish);
        return fish;
    };
    auto serial = simulate(1);
    auto parallel = simulate(4);
    require(!serial.empty() && serial.size() == parallel.size() &&
                std::memcmp(serial.data(), parallel.data(), serial.size() * sizeof(serial[0])) == 0,
            "Shipwreck fish depend on worker count");
}

int main() {
    try {
        Simulation serial(42), parallel(42);
        setWorkerCount(1);
        for (int i = 0; i < 600; i++) {
            serial.stirring = i % 120 < 50;
            serial.stirAt = {900, 500};
            serial.step(1 / 60.f);
        }
        Scene one;
        Camera camera;
        one.build(serial, camera, 2, true, 3);
        setWorkerCount(4);
        for (int i = 0; i < 600; i++) {
            parallel.stirring = i % 120 < 50;
            parallel.stirAt = {900, 500};
            parallel.step(1 / 60.f);
        }
        require(std::memcmp(serial.field.data(), parallel.field.data(), sizeof(serial.field)) == 0,
                "CPU field differs with worker count");
        for (size_t i = 0; i < serial.creatures.size(); i++) {
            const auto &a = serial.creatures[i];
            const auto &b = parallel.creatures[i];
            require(a.p.x == b.p.x && a.p.y == b.p.y && a.v.x == b.v.x && a.v.y == b.v.y &&
                        a.energy == b.energy,
                    "creature state differs with worker count");
            for (size_t j = 0; j < a.filaments.size(); j++)
                require(std::memcmp(a.filaments[j].position.data(), b.filaments[j].position.data(),
                                    sizeof(a.filaments[j].position)) == 0,
                        "tentacles differ with worker count");
            for (size_t j = 0; j < a.oralArms.size(); j++)
                require(std::memcmp(a.oralArms[j].position.data(), b.oralArms[j].position.data(),
                                    sizeof(a.oralArms[j].position)) == 0,
                        "oral-arm ribbons differ with worker count");
        }
        Scene many;
        many.build(parallel, camera, 2, true, 3);
        require(one.mesh.vertices.size() == many.mesh.vertices.size(), "parallel mesh count differs");
        require(std::memcmp(one.mesh.vertices.data(), many.mesh.vertices.data(),
                            one.mesh.vertices.size() * sizeof(Vertex)) == 0,
                "parallel compositing order or mesh differs");
        testFieldDiffusion();
        testLairNutrients();
        testReefCache();
        testStreamedScene();
        testWreckWorkers();
        auto school = [](Simulation &sim, unsigned workers) {
            setWorkerCount(workers);
            sim.setBiome(silverTide);
            sim.reset(42);
            sim.updateGroupCount(1, 2000);
            sim.shark.age = .4f * sim.shark.duration;
            for (int i = 0; i < 60; ++i)
                sim.step(1 / 60.f);
        };
        school(serial, 1);
        school(parallel, 4);
        for (size_t i = 0; i < serial.sardines.size(); ++i) {
            auto &a = serial.sardines[i];
            auto &b = parallel.sardines[i];
            require(length(a.p - b.p) == 0 && length(a.v - b.v) == 0, "school depends on worker count");
        }
        std::mutex mutex;
        std::condition_variable ready;
        std::set<std::thread::id> ids;
        const unsigned participants = workerCount();
        // Keep one task on each execution thread until all have joined. Short
        // tasks may otherwise all finish on the caller before workers wake up.
        parallelFor(participants, 1, [&](size_t, size_t) {
            std::unique_lock lock(mutex);
            ids.insert(std::this_thread::get_id());
            ready.notify_all();
            require(
                ready.wait_for(lock, std::chrono::seconds(10), [&] { return ids.size() == participants; }),
                "worker threads did not execute tasks");
        });
        std::vector<int> visits(128 * 16);
        parallelFor(128, 1, [&](size_t begin, size_t end) {
            for (size_t i = begin; i < end; i++) {
                parallelFor(16, 1, [&](size_t a, size_t b) {
                    for (size_t j = a; j < b; j++)
                        visits[i * 16 + j]++;
                });
            }
        });
        for (int count : visits)
            require(count == 1, "nested parallel work lost or duplicated");
        require(ids.size() > 1, "worker threads did not execute tasks");
        bool caught = false;
        try {
            parallelFor(32, 1, [](size_t a, size_t) {
                if (a == 3)
                    throw std::runtime_error("test exception");
            });
        } catch (const std::runtime_error &) {
            caught = true;
        }
        require(caught, "worker exception did not reach caller");
        parallelFor(128, 1, [&](size_t a, size_t b) {
            for (size_t i = a; i < b; i++)
                visits[i] = 7;
        });
        for (size_t i = 0; i < 128; i++)
            require(visits[i] == 7, "pool did not recover from an exception");
        std::cout << "Serial/parallel simulation, fields, tentacles and geometry match exactly. "
                  << ids.size() << " execution threads; nested work and exception recovery passed.\n";
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
