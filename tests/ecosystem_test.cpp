#include "scene.hpp"
#include <iostream>
#include <stdexcept>
using namespace tank;
static void require(bool good, const char *message) {
    if (!good)
        throw std::runtime_error(message);
}
int main() {
    try {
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
        require(a.creatures.size() == 163, "initial population");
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
                        require(s.clearance(bodyCentre(c), normal) >= bodyRadius(c) - .2f,
                                "body clears walls, seabed and rocks");
                    }
                }
            }
            for (auto f : s.field)
                require(std::isfinite(f.food) && f.food >= 0 && f.food <= 3 && f.scent >= 0 && f.scent <= 2,
                        "finite, bounded nutrient field");
            for (int count : s.stats.counts)
                require(count > 0, "each species survives");
            std::cout << "Stable for 60 simulated seconds, seed " << seed << ", captures " << s.stats.captures
                      << "\n";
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
            for (auto &c : sim.creatures)
                c.cooldown = 1000;
            auto c = *std::find_if(sim.creatures.begin(), sim.creatures.end(),
                                   [&](const Creature &q) { return q.species == species; });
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
                  : wall == 3 ? V2{900, sim.floor(900) - 20}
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
                require(sim.clearance(bodyCentre(c), normal) >= bodyRadius(c) - .05f,
                        "edge and corner containment");
            }
            std::cout << "Edge " << wall << " displacement " << length(c.p - start) << " speed "
                      << length(c.v) << "\n";
            V2 edgeNormal;
            require(length(c.p - start) > 45 && sim.clearance(bodyCentre(c), edgeNormal) > bodyRadius(c) + 20,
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
            require(rock.clearance(bodyCentre(c), normal) >= bodyRadius(c) - .1f, "rock collision clearance");
            detour = std::max(detour, std::abs(c.p.y - 550));
        }
        std::cout << "Rock detour " << detour << "\n";
        V2 rockNormal;
        require(detour > 35 && rock.clearance(bodyCentre(rock.creatures[0]), rockNormal) >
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
        auto own = isolated(Species::Medusa);
        auto second = own.creatures[0];
        second.id = 999;
        second.p.x += 20;
        own.creatures.push_back(second);
        for (int k = 0; k < 240; k++) {
            own.step(1 / 60.f);
            require(length(bodyCentre(own.creatures[0]) - bodyCentre(own.creatures[1])) >=
                        bodyRadius(own.creatures[0]) + bodyRadius(own.creatures[1]) - .2f,
                    "medusae avoid one another");
        }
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
        auto liftSim = isolated(Species::Shrimp);
        auto &glider = liftSim.creatures[0];
        glider.p = {400, 700};
        glider.destination = {1200, 700};
        glider.v = {45, 0};
        glider.swimming = true;
        glider.phase = 0;
        float troughY = -1e6f, crestY = 1e6f, bestUpward = 0;
        for (int k = 0; k < 180; k++) {
            liftSim.step(1 / 60.f);
            if (k >= 60) {
                troughY = std::max(troughY, glider.p.y);
                crestY = std::min(crestY, glider.p.y);
                bestUpward = std::min(bestUpward, glider.v.y);
            }
        }
        float bob = troughY - crestY;
        std::cout << "Shrimp tail-stroke vertical bob: " << bob << " peak upward vy: " << bestUpward << "\n";
        require(bestUpward < -8 && bob > 1.8f && bob < 8 && crestY < 700,
                "shrimp tail flick subtly raises height during propulsion");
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
        quick.locomotionClock = 2;
        for (int k = 0; k < 24; k++)
            turning.step(1 / 60.f);
        require(quick.v.x < -45 && std::abs(std::remainder(quick.angle, 2 * pi)) > 2.4f,
                "fish can reverse heading rapidly");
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
            require(hunterCorner.clearance(bodyCentre(boxed), normal) >= bodyRadius(boxed) - .1f,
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
        // Customizer group API: add, clamp count, scale size range, recolor, schooling, remove.
        Simulation custom(42);
        require(custom.groups.size() == 6, "default habitat initializes six species groups");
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
        custom.updateGroupSchooling(newShoal, SchoolingProfile::Vortex);
        require(custom.findGroup(newShoal)->schooling == SchoolingProfile::Vortex,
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
        float vortexSpread = measureSchoolSpread(SchoolingProfile::Vortex);
        std::cout << "Schooling median spacing (Tight / Vortex / Loose): " << tightSpread << " / "
                  << vortexSpread << " / " << looseSpread << "\n";
        require(tightSpread < looseSpread * .8f && vortexSpread < looseSpread * .85f,
                "tight and vortex schooling profiles stay visibly tighter than loose drift");
        std::cout << "Determinism, ecology, predator avoidance, capture, hatching, field transport, "
                     "collisions and scene geometry passed.\n";
    } catch (const std::exception &e) {
        std::cerr << "FAIL: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
