// Open Voyage groundwork tests: terrain periodicity / floating origin, swimmer
// stability, director framing + continuity, turtle rig joint continuity.
#include "scene.hpp"
#include "shipwreck_mesh.hpp"
#include "storage.hpp"
#include "voyage_camera.hpp"
#include "voyage_mesh.hpp"
#include "voyage_reef.hpp"
#include "voyage_surface.hpp"
#include "voyage_swim.hpp"
#include <algorithm>
#include <cstdio>
#include <set>

using namespace tank;
using namespace tank::voyage;

static int failures = 0;
#define CHECK(cond, ...)                                                                                     \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            std::printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                 \
            std::printf(__VA_ARGS__);                                                                        \
            std::printf("\n");                                                                               \
            ++failures;                                                                                      \
        }                                                                                                    \
    } while (0)

static bool finite(V3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

static void terrain() {
    for (int i = 0; i < 200; ++i) {
        float x = (random01(i * 3) - .5f) * 900, z = (random01(i * 3 + 1) - .5f) * 900;
        float h = seabed(x, z, 0, 0).height;
        CHECK(std::abs(seabed(-.001f, z, 0, 0).height - seabed(.001f, z, 0, 0).height) < .003f,
              "seam at the terrain wrap");
        CHECK(std::abs(h - seabed(x + kPeriod, z - kPeriod, 0, 0).height) < 1e-3f, "terrain not periodic");
        // Re-basing by one cell must leave the world unchanged.
        CHECK(std::abs(h - seabed(x - kRebase, z, kRebase, 0).height) < 1e-3f, "rebase changes terrain");
        CHECK(h > -6 && h < 6, "terrain out of range %f", h);
    }
}

static void surfaceWaves() {
    const auto map = surfaceMap();
    // The upload expects a tightly packed RGBA chain through the 1x1 mip.
    size_t bytes = 0;
    for (unsigned d = surfaceSize; d; d /= 2)
        bytes += d * d * 4;
    CHECK(map.size() == bytes, "incomplete surface mips");
    if (map.size() != bytes)
        return;
    for (unsigned c = 0; c < 4; ++c) {
        CHECK(map[bytes - 4 + c] == 128, "distant ripples have nonzero bias");
        int low = 255, high = 0;
        for (unsigned i = c; i < surfaceSize * surfaceSize * 4; i += 4) {
            low = std::min(low, int(map[i]));
            high = std::max(high, int(map[i]));
        }
        CHECK(low < 90 && high > 166, "flat surface channel %u", c);
    }
}

static void rockTransitions() {
    for (int quality : {0, 1, 2}) {
        for (float size : {.03f, .4f, .76f}) {
            float previous = 0.f;
            for (int cm = 0; cm <= 2400; ++cm) {
                auto detail = rockDetail(cm * .01f, size, quality);
                float level = detail.level + detail.morph;
                CHECK(level >= previous && level - previous < .02f, "rock detail jumped at %d cm", cm);
                if (quality == 2 || cm <= 800)
                    CHECK(level == 0.f, "lost full reef detail at %d cm", cm);
                previous = level;
            }
            CHECK(previous == (quality == 2 ? 0.f : 2.f), "wrong distant rock grid");
        }
    }
    // Check each edge of a coarse cell, including the sector wrap, the
    // diagonal shared by both triangles and the last row meeting the apex.
    for (int layer : {0, 1, 10}) {
        for (int lod : {0, 1}) {
            int step = (layer == 0 ? 1 : layer < 10 ? 2 : 4) << lod;
            auto vertex = [layer](int r, int s) { return (layer * 17 + r) * 32 + s % 32; };
            for (int r = 0; r < 16; r += step * 2) {
                for (int s = 0; s < 32; s += step * 2) {
                    int a = vertex(r, s), b = vertex(r + step * 2, s), c = vertex(r, s + step * 2);
                    auto checkEdge = [&](int i, int u, int v) {
                        auto [x, y] = rockMorphEdge(i, lod);
                        if (step == 8)
                            u = v = i; // Loose stones already use the coarsest grid.
                        CHECK((x == u && y == v) || (x == v && y == u), "wrong edge for vertex %d", i);
                    };
                    checkEdge(a, a, a);
                    checkEdge(vertex(r + step, s), a, b);
                    checkEdge(vertex(r, s + step), a, c);
                    checkEdge(vertex(r + step, s + step), b, c);
                }
            }
        }
    }
}

static void reefPlacement() {
    Reef reef;
    CHECK(reef.update({52, 3, -30}, 0, 0, 2), "first reef map");
    CHECK(!reef.rocks.empty() && reef.rocks.size() <= Reef::capacity, "reef instance count");
    CHECK(!reef.update({52.9f, 4, -30.6f}, 0, 0, 2), "unnecessary reef rebuild");
    CHECK(reef.dirty.size() == reef.rocks.size(), "first reef bake needs all rocks");
    auto original = reef.rocks;
    CHECK(reef.update({53.1f, 3, -30}, 0, 0, 2), "reef window did not move");
    CHECK(reef.dirty.size() < reef.rocks.size() / 4, "two metre pan rebuilt most of the reef");
    for (auto &r : original) {
        if (std::abs(r.x - 52) > 22 || std::abs(r.z + 30) > 22)
            continue;
        auto same = [&](const Outcrop &other) {
            return r.x == other.x && r.y == other.y && r.z == other.z && r.size == other.size &&
                   r.seedX == other.seedX && r.seedZ == other.seedZ;
        };
        CHECK(std::any_of(reef.rocks.begin(), reef.rocks.end(), same), "rock changed across map boundary");
        auto moved = reefTile(int(std::floor(r.x)) - 256, int(std::floor(r.z)) + 256, 256, 4096 - 256);
        moved.x += 256;
        moved.z -= 256;
        CHECK(same(moved), "rock changed across rebase");
    }
    CHECK(reef.update({53.1f, 3, -30}, 0, 0, 0), "stale relief on quality change");
    CHECK(reef.dirty.size() == reef.rocks.size(), "new mesh density reused stale geometry");
    auto view = M4::lookAt({52, 5, -30}, {52, 0, -30}, {1, 0, 0});
    auto vp = M4::perspective(.85f, 1.6f, .03f, 60.f) * view;
    std::vector<uint32_t> visible(Reef::capacity);
    auto count = reef.visibleIndices(visible.data(), vp, {52, 5, -30});
    CHECK(count > 0 && count < reef.rocks.size(), "frustum culling");
    for (auto &r : reef.rocks) {
        auto clip = vp.point({r.x, r.y, r.z});
        if (std::abs(clip.x) < 1 && std::abs(clip.y) < 1)
            CHECK(std::any_of(visible.begin(), visible.begin() + count,
                              [&](uint32_t i) { return &reef.rocks[i] == &r; }),
                  "culled a visible rock");
    }

    // Reconstruct the GPU cache using only the incremental updates. Exercise
    // growing and shrinking windows, diagonal movement, rebases and cuts.
    std::vector<Outcrop> cache(Reef::capacity);
    for (int step = 0; step < 32; ++step) {
        int origin = step < 16 ? 0 : 256;
        V3 eye{float(52 + 2 * step - origin), 3.f, float(-30 + step)};
        reef.update(eye, origin, 0, 1);
        if (step == 0 || step == 16)
            CHECK(reef.dirty.size() == reef.rocks.size(), "missing cache reset");
        for (const auto &r : reef.dirty)
            cache.at(r.slot) = r;
        std::vector<bool> used(reef.rocks.size());
        for (const auto &r : reef.rocks) {
            CHECK(r.slot < used.size() && !used[r.slot], "overlapping or invalid rock slot");
            used.at(r.slot) = true;
            const auto &cached = cache.at(r.slot);
            CHECK(cached.x == r.x && cached.z == r.z && cached.y == r.y && cached.size == r.size,
                  "stale geometry after reef shift %d", step);
        }
    }
    auto forward = M4::perspective(.85f, 1.6f, .03f, 60.f) *
                   M4::lookAt({0, 0, 0}, {0, 0, -1}, {0, 1, 0});
    reef.rocks = {{0, 0, -22.3f, .65f, 0, 0}, {0, 0, -24.f, .65f, 0, 0}};
    count = reef.visibleIndices(visible.data(), forward, {});
    CHECK(count == 1 && visible[0] == 0, "fog culling must preserve overhanging lobes");
    reef.quality = 2;
    CHECK(reef.visibleIndices(visible.data(), forward, {}) == 2, "High should retain distant rocks");
}

static void quaternions() {
    for (int i = 0; i < 100; ++i) {
        Quat q = normalize(
            {random01(i) - .5f, random01(i + 99) - .5f, random01(i + 199) - .5f, random01(i + 299) - .5f});
        Quat r = fromBasis(q.forward(), q.up());
        CHECK(std::abs(std::abs(dot(q, r)) - 1) < 1e-4f, "fromBasis mismatch");
    }
    M4 v = M4::lookAt({0, 0, 5}, {0, 0, 0}, {0, 1, 0});
    M4 p = M4::perspective(1.f, 1.f, .1f, 100.f);
    V3 c = (p * v).point({0, 0, 0});
    CHECK(std::abs(c.x) < 1e-5f && std::abs(c.y) < 1e-5f && c.z > 0 && c.z < 1, "projection centre");
    V3 top = (p * v).point({0, 1, 0});
    CHECK(top.y < 0, "Vulkan clip must flip Y (world up -> negative NDC y)");
}

static void journey() {
    Swimmer s;
    s.seed = 3;
    SwimTuning tune;
    Director director(7);
    auto floorAt = [&](float x, float z) { return s.floorAt(x, z).height; };
    const float dt = 1.f / 60.f;
    double speedSum = 0;
    int frames = 0, outOfFrame = 0, rebases = 0;
    std::set<int> shots;
    V3 prevEye{};
    bool havePrev = false;
    for (float t = 0; t < 1800; t += dt, ++frames) {
        step(s, tune, dt);
        speedSum += s.speed;
        if (s.lastRebase.x != 0 || s.lastRebase.z != 0)
            ++rebases;
        CHECK(finite(s.position), "swimmer NaN");
        float floor = s.floorAt(s.position.x, s.position.z).height;
        CHECK(s.position.y >= floor + tune.minAltitude * .69f, "swimmer clipped floor at t=%f", t);
        Subject subject{s.position, s.velocity(), s.yaw, 1.1f, s.yawRate, s.glide};
        CameraView view = director.update(subject, s.lastRebase, 16.f / 9.f, dt, floorAt);
        shots.insert(int(view.shot));
        CHECK(finite(view.eye) && finite(view.aim), "camera NaN");
        CHECK(view.eye.y >= floorAt(view.eye.x, view.eye.z) + .5f, "camera under seabed");
        V3 ndc = (view.proj * view.view).point(s.position);
        if (std::abs(ndc.x) > .9f || std::abs(ndc.y) > .9f || ndc.z < 0 || ndc.z > 1)
            ++outOfFrame;
        if (havePrev && !view.cutThisFrame) {
            V3 step = view.eye - (prevEye + s.lastRebase);
            CHECK(length(step) < .25f, "camera jumped %f m without a cut (shot %d)", length(step),
                  int(view.shot));
        }
        prevEye = view.eye;
        havePrev = true;
        if (failures > 20)
            return;
    }
    double meanSpeed = speedSum / frames;
    std::printf("voyage: mean speed %.2f m/s, out-of-frame %.2f%%, rebases %d, shots used %zu\n", meanSpeed,
                100.0 * outOfFrame / frames, rebases, shots.size());
    CHECK(meanSpeed > tune.cruiseSpeed * .7 && meanSpeed < tune.cruiseSpeed * 1.3, "mean speed %f",
          meanSpeed);
    CHECK(outOfFrame < frames / 100, "subject out of frame too often (%d / %d)", outOfFrame, frames);
    CHECK(rebases > 0, "floating origin never exercised");
    CHECK(shots.size() == size_t(Shot::Count), "director did not use every shot");
}

// CT0: camera smoothness telemetry. Measures acceleration / jerk / view angular
// velocity / clamp pops on the director for several seeds over 30 simulated
// minutes, ignoring frames flagged as cuts. VOYAGE_TRACE=<file.csv> dumps seed 0.
struct CameraStats {
    double maxAccel = 0, maxJerk = 0, maxOmega = 0, maxAlpha = 0, maxFovRate = 0;
    double maxScreen = 0; // worst |ndc| of subject centre on non-cut frames
    double maxRoll = 0, maxRollAccel = 0;
    int cuts = 0, frames = 0;
};
static CameraStats cameraQuality(uint32_t seed, bool trace) {
    Swimmer s;
    s.seed = seed + 3;
    SwimTuning tune;
    Director director(seed + 7);
    auto floorAt = [&](float x, float z) { return s.floorAt(x, z).height; };
    const float dt = 1.f / 60.f;
    CameraStats st;
    FILE *csv = trace ? std::fopen(std::getenv("VOYAGE_TRACE"), "w") : nullptr;
    if (csv)
        std::fprintf(csv, "t,shot,cut,speed,accel,jerk,omega,alpha,fov,screenx,screeny,range,roll_rate\n");
    V3 cum{}, prevPos{}, prevVel{}, prevAcc{}, prevDir{}, prevUp{};
    float prevOmega = 0, prevFov = 0, prevRoll = 0;
    int settled = 0; // frames since last cut; derivatives need history
    for (int i = 0; i < 108000; ++i) {
        float t = i * dt;
        step(s, tune, dt);
        cum += s.lastRebase;
        Subject subject{s.position, s.velocity(), s.yaw, 1.1f, s.yawRate, s.glide};
        CameraView v = director.update(subject, s.lastRebase, 16.f / 9.f, dt, floorAt);
        V3 pos = v.eye - cum, dir = norm(v.aim - v.eye);
        if (v.cutThisFrame) {
            settled = 0;
            ++st.cuts;
        }
        V3 vel = (pos - prevPos) * (1.f / dt), acc = (vel - prevVel) * (1.f / dt);
        V3 jerk = (acc - prevAcc) * (1.f / dt);
        float omega = std::atan2(length(cross(prevDir, dir)), dot(dir, prevDir)) / dt;
        float roll = std::atan2(dot(cross(prevUp, v.up), dir), dot(prevUp, v.up)) / dt;
        float alpha = (omega - prevOmega) / dt, fovRate = (v.fovY - prevFov) / dt;
        V3 ndc = (v.proj * v.view).point(s.position);
        if (settled >= 4) {
            ++st.frames;
            st.maxRoll = std::max<double>(st.maxRoll, std::abs(roll));
            st.maxRollAccel = std::max<double>(st.maxRollAccel, std::abs(roll - prevRoll) / dt);
            st.maxAccel = std::max<double>(st.maxAccel, length(acc));
            st.maxJerk = std::max<double>(st.maxJerk, length(jerk));
            st.maxOmega = std::max<double>(st.maxOmega, omega);
            st.maxAlpha = std::max<double>(st.maxAlpha, std::abs(alpha));
            st.maxFovRate = std::max<double>(st.maxFovRate, std::abs(fovRate));
            st.maxScreen = std::max<double>(st.maxScreen, std::max(std::abs(ndc.x), std::abs(ndc.y)));
            if (csv)
                std::fprintf(csv, "%.3f,%d,%d,%.3f,%.3f,%.3f,%.4f,%.3f,%.4f,%.3f,%.3f,%.3f,%.4f\n", t,
                             int(v.shot), v.cutThisFrame, length(vel), length(acc), length(jerk), omega,
                             alpha, v.fovY, ndc.x, ndc.y, length(v.eye - s.position), roll);
        }
        prevUp = v.up;
        prevRoll = roll;
        ++settled;
        prevPos = pos, prevVel = vel, prevAcc = acc, prevDir = dir, prevOmega = omega, prevFov = v.fovY;
    }
    if (csv)
        std::fclose(csv);
    return st;
}

static void cameraSmoothness() {
    bool trace = std::getenv("VOYAGE_TRACE") != nullptr;
    for (uint32_t seed = 0; seed < 10; ++seed) {
        auto st = cameraQuality(seed, trace && seed == uint32_t(std::getenv("VOYAGE_SEED") ? std::atoi(std::getenv("VOYAGE_SEED")) : 0));
        std::printf("camera seed %u: cuts %d maxAccel %.2f m/s2 maxJerk %.1f m/s3 maxOmega %.1f deg/s "
                    "maxRoll %.1f deg/s maxAlpha %.0f deg/s2 maxFovRate %.1f deg/s maxScreen %.2f\n",
                    seed, st.cuts, st.maxAccel, st.maxJerk, st.maxOmega * 180 / pi, st.maxRoll * 180 / pi,
                    st.maxAlpha * 180 / pi, st.maxFovRate * 180 / pi, st.maxScreen);
        // Regression guards (limits sit ~1.5x above the stage-2 results; tighten as polish lands).
        CHECK(st.maxAccel < 8 && st.maxJerk < 250, "camera accel/jerk pop (seed %u)", seed);
        CHECK(st.maxOmega < 60 * pi / 180, "camera pans too fast (seed %u)", seed);
        CHECK(st.maxFovRate < 40 * pi / 180, "FOV changes too fast (seed %u)", seed);
        CHECK(st.cuts == 1, "cinematic playback cut after initialization (seed %u)", seed);
        CHECK(st.maxRoll < 15.1f * pi / 180, "horizon rolls too quickly (seed %u)", seed);
        CHECK(st.maxRollAccel < 125.f * pi / 180, "abrupt change in horizon speed (seed %u)", seed);
        CHECK(st.maxScreen < .6, "subject strays from frame centre (seed %u)", seed);
    }
}

// Exercise the actual packed skin, including vertices split at UV seams.
// Joint transforms alone cannot catch a scale pinned to the stationary shell.
static void flipperStretch(const TurtleMesh &skin) {
    std::vector<V3> deformed(skin.vertices.size());
    float shortest = 1, longest = 1;
    for (float yawRate : {-.25f, 0.f, .25f}) {
        for (int i = 0; i <= 32; ++i) {
            Swimmer s;
            s.phase = i * pi / 16;
            s.glide = i == 32 ? 1.f : 0.f;
            s.yawRate = yawRate;
            auto pose = turtlePose(s, {}, skin.pivots);
            for (size_t j = 0; j < skin.vertices.size(); ++j) {
                const auto &v = skin.vertices[j];
                deformed[j] = {};
                for (int k = 0; k < 4; ++k)
                    deformed[j] += pose[v.joints[k]].point(v.position) * (v.weights[k] / 255.f);
            }
            for (size_t j = 0; j < skin.indices.size(); j += 3) {
                for (int k = 0; k < 3; ++k) {
                    auto a = skin.indices[j + k], b = skin.indices[j + (k + 1) % 3];
                    auto p = skin.vertices[a].position, q = skin.vertices[b].position;
                    if (std::min(p.x, q.x) < .155f || std::min(std::abs(p.z), std::abs(q.z)) < .128f)
                        continue;
                    float ratio = length(deformed[a] - deformed[b]) / length(p - q);
                    shortest = std::min(shortest, ratio);
                    longest = std::max(longest, ratio);
                }
            }
        }
    }
    CHECK(shortest > .5f && longest < 1.5f, "flipper edge length range %.3f to %.3f", shortest, longest);
}

static void turtleRig() {
    TurtleMesh skin;
    const auto &pivots = skin.pivots;
    CHECK(skin.indices.size() == 51000 && skin.vertices.size() > 10000, "unexpected turtle mesh");
    float centerMinY = 0.f, outerMinY = 0.f;
    for (const auto &v : skin.vertices) {
        if (v.position.y >= -0.05f)
            continue;
        float r2 = (v.position.x - 0.015f) * (v.position.x - 0.015f) / (0.355f * 0.355f) +
                   (v.position.z * v.position.z) / (0.275f * 0.275f);
        if (r2 < 0.09f)
            centerMinY = std::min(centerMinY, v.position.y);
        else if (r2 > 0.49f && r2 < 0.64f)
            outerMinY = std::min(outerMinY, v.position.y);
    }
    CHECK(outerMinY - centerMinY > 0.015f, "plastron should curve upward from centre (%.4f -> %.4f)", centerMinY,
          outerMinY);
    for (size_t i = 0; i < skin.indices.size(); i += 3) {
        auto a = skin.vertices[skin.indices[i]].uv;
        auto b = skin.vertices[skin.indices[i + 1]].uv;
        auto c = skin.vertices[skin.indices[i + 2]].uv;
        float area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
        CHECK(std::abs(area) > 1e-9f, "collapsed texture coordinates on face %zu", i / 3);
    }
    flipperStretch(skin);
    for (const auto &v : skin.vertices) {
        CHECK(finite(v.position) && finite(v.normal), "nonfinite turtle vertex");
        V3 t{v.tangent[0], v.tangent[1], v.tangent[2]};
        CHECK(std::abs(length(t) - 1) < 1e-4f && std::abs(dot(t, v.normal)) < 1e-4f, "tangent frame");
        int sum = 0;
        for (uint8_t weight : v.weights)
            sum += weight;
        CHECK(sum == 255, "packed weights must sum to one");
    }
    Swimmer s;
    TurtleRigState rig;
    s.phase = .2f;
    auto high = turtlePose(s, rig, pivots);
    s.phase = pi;
    auto low = turtlePose(s, rig, pivots);
    for (int j : {TTipL, TTipR}) {
        auto tip = pivots[j];
        V3 top = high[j].point(tip), bottom = low[j].point(tip);
        CHECK(top.y > bottom.y + .22f && top.x > bottom.x + .12f, "stroke must push down and back");
    }
    for (int i = 0; i < 600; ++i) {
        step(s, SwimTuning{}, 1.f / 60);
        rig.update(s, 1.f / 60);
        auto pose = turtlePose(s, rig, pivots);
        for (int j = 1; j < TurtleJointCount; ++j) {
            int p = turtleParent[size_t(j)];
            // The joint pivot must map to the same point under parent and child.
            V3 a = pose[size_t(j)].point(pivots[size_t(j)]), b = pose[size_t(p)].point(pivots[size_t(j)]);
            CHECK(finite(a) && length(a - b) < 1e-4f, "joint %d detached by %f", j, length(a - b));
        }
    }
}

static void cinematicPacing() {
    for (int target : {minShotSeconds, defaultShotSeconds, maxShotSeconds}) {
        Journey j(42);
        j.director.tuning.shotSeconds = target;
        j.select(Shot::Orbit, true);
        CHECK(j.director.tuning.autoDirect, "choosing an angle disabled automatic shots");
        int changes = 0;
        float elapsed = 0;
        for (int i = 0; i < 30 * 900; ++i) {
            auto before = j.camera.shot;
            j.update(1.f / 30);
            CHECK(!j.camera.cutThisFrame, "automatic cut at %d second pacing", target);
            if (j.camera.shot != before) {
                ++changes;
                elapsed = (i + 1) / 30.f;
            }
            if (j.camera.shot == Shot::FlyBy)
                CHECK(j.director.duration() >= 8 && j.director.duration() <= 12, "fly-by stretched");
        }
        CHECK(changes && std::abs(elapsed / changes - target) < .22f * target,
              "director missed the %d second pacing target", target);
    }
    // A held fly-by must get ahead of the swimmer and let it pass on
    // successive runs, without teleporting back to its starting position.
    Journey pass(17);
    pass.cinematic(false);
    pass.select(Shot::SideTrack, true);
    pass.select(Shot::FlyBy, false);
    bool ahead = false;
    int overtakes = 0;
    for (int i = 0; i < 60 * 36; ++i) {
        pass.update(1.f / 60);
        CHECK(!pass.camera.cutThisFrame && pass.camera.shot == Shot::FlyBy, "held fly-by reset");
        float lead = dot(pass.camera.eye - pass.swimmer.position, pass.swimmer.forward());
        if (lead > .4f)
            ahead = true;
        if (ahead && lead < -.25f) {
            ++overtakes;
            ahead = false;
        }
    }
    CHECK(overtakes >= 3, "only %d complete passes", overtakes);

    // A request from behind needs a longer approach than one from the side.
    for (int seed = 0; seed < 12; ++seed) {
        Journey j(seed);
        j.select(Shot::FlyBy, false);
        float maxLead = -10;
        for (int i = 0; i < 12 * 60 && j.camera.shot == Shot::FlyBy; ++i) {
            maxLead = std::max(maxLead, dot(j.camera.eye - j.swimmer.position, j.swimmer.forward()));
            j.update(1.f / 60);
        }
        CHECK(maxLead > .2f, "fly-by never got ahead of the turtle (seed %d)", seed);
    }

    // A low-angle preview over a raised seabed should start at the required
    // clearance, with no jump when the lift spring starts to catch up.
    Director low(7);
    low.requestShot(Shot::LowQuarter, true);
    Subject subject{{0, 1.15f, 0}, {}, 0, 1};
    auto flat = [](float, float) { return 0.f; };
    auto v = low.update(subject, {}, 1.6f, 0, flat);
    CHECK(std::abs(v.eye.y - low.tuning.clearance) < .001f, "low preview starts at hard floor");
    for (int i = 0; i < 30; ++i) {
        auto next = low.update(subject, {}, 1.6f, 1.f / 60, flat);
        CHECK(std::abs(next.eye.y - v.eye.y) < .005f, "lift jerk after low preview");
        v = next;
    }

    // All ordered pairs should start from the current view, including when
    // redirecting a glide halfway through. Explicit cuts still work on pause.
    for (int from = 0; from < int(Shot::Count); ++from) {
        for (int to = 0; to < int(Shot::Count); ++to) {
            Journey j(19);
            j.cinematic(false);
            j.select(Shot(from), true);
            CHECK(j.camera.cutThisFrame && j.camera.shot == Shot(from), "immediate preview");
            for (int i = 0; i < 480; ++i) {
                auto before = j.camera;
                if (i == 0 || i == 120) {
                    j.select(i == 0 ? Shot(to) : Shot::Orbit, false);
                    CHECK(!j.camera.cutThisFrame && length(j.camera.eye - before.eye) < .001f,
                          "redirect snapped the eye %d -> %d", from, to);
                }
                j.update(1.f / 60);
                CHECK(!j.camera.cutThisFrame && length(j.camera.eye - before.eye) < .08f &&
                      length(j.camera.up - before.up) < .025f, "glide discontinuity %d -> %d", from, to);
            }
        }
    }
}

static void enabledViews() {
    Simulation sim(7);
    sim.setBiome(openVoyage);
    auto &j = sim.journey;
    auto &tuning = j.director.tuning;
    auto cfg = captureTankConfig(sim, "Views", openVoyage, 3, 0, false, false, true, .6f);
    tuning.viewMask = 1u << int(Shot::FlyBy);
    tuning.toggleView(Shot::FlyBy);
    CHECK(tuning.viewEnabled(Shot::FlyBy), "disabled last view");
    auto filtered = captureTankConfig(sim, "Views", openVoyage, 3, 0, false, false, true, .6f);
    CHECK(hasTankChanges(filtered, cfg), "unsaved views not detected");
    auto copy = parseTankConfig(serializeTankConfig(filtered));
    CHECK(copy && copy->viewMask == filtered.viewMask, "lost saved views");
    applyTankConfig(sim, filtered);
    CHECK(j.camera.shot == Shot::FlyBy, "initial view excluded");
    j.select(Shot::SideTrack, false);
    for (int i = 0; i < 60 * 10; ++i)
        j.update(1.f / 60);
    CHECK(j.camera.shot == Shot::SideTrack, "view filter interrupted manual selection");
    for (int i = 0; i < 60 * 50; ++i) {
        auto prev = j.camera;
        j.update(1.f / 60);
        if (i > 60 * 15)
            CHECK(j.camera.shot == Shot::FlyBy, "director used an excluded shot");
        CHECK(!j.camera.cutThisFrame && length(j.camera.eye - prev.eye) < .08f, "single view discontinuity");
    }
    tuning.toggleView(Shot::Orbit);
    bool orbit = false;
    for (int i = 0; i < 60 * 45; ++i) {
        j.update(1.f / 60);
        orbit |= j.camera.shot == Shot::Orbit;
        CHECK(tuning.viewEnabled(j.camera.shot), "two-view fallback selected an excluded shot");
    }
    CHECK(orbit, "enabled orbit never selected");
}

static void integration() {
    Simulation sim(7);
    sim.setBiome(silverTide);
    sim.setBiome(openVoyage);
    sim.releaseNutrients({200, 300});
    sim.tapGlass({400, 250});
    CHECK(!sim.addGroup(Species::Shoal) && sim.blooms.empty() && sim.taps.empty() && sim.sardines.empty(),
          "voyage must not inherit tank interactions");
    sim.journey.cinematic(false);
    sim.journey.select(Shot::SideTrack, true);
    sim.journey.director.tuning.shotSeconds = 23;
    auto cfg = captureTankConfig(sim, "Side", openVoyage, 3, 0, false, false, true, .6f);
    auto copy = parseTankConfig(serializeTankConfig(cfg));
    CHECK(copy && !copy->cinematic && copy->shot == Shot::SideTrack && copy->groups.empty(),
          "saved camera mode");
    if (!copy)
        return;
    auto original = cfg;
    original.shotSeconds = defaultShotSeconds;
    CHECK(hasTankChanges(cfg, original), "pacing edit not marked unsaved");
    applyTankConfig(sim, *copy);
    CHECK(sim.journey.director.tuning.shotSeconds == 23, "lost saved shot timing");
    for (int i = 0; i < 2000; ++i)
        sim.step(1.f / 60);
    CHECK(sim.journey.camera.shot == Shot::SideTrack, "held shot changed");
    sim.journey.cinematic(true);
    sim.journey.update(.01f);
    CHECK(sim.journey.camera.shot == Shot::SideTrack, "resuming used time spent locked");
    sim.journey.director.tuning.shotSeconds = defaultShotSeconds;
    sim.journey.distance = .72f;
    for (int i = 0; i < 36000; ++i) {
        auto prev = sim.journey.camera;
        sim.step(1.f / 60);
        auto &v = sim.journey.camera;
        auto &s = sim.journey.swimmer;
        CHECK(length(v.eye - s.position) > 1.4f, "camera too close");
        CHECK(v.cutThisFrame || length(prev.up - v.up) < .08f, "abrupt camera roll");
        for (float x : {-.46f, .54f}) {
            auto point = (v.proj * v.view).point(s.position + s.forward() * x);
            CHECK(finite(point) && std::abs(point.x) < 1 && std::abs(point.y) < 1, "cropped subject");
        }
        if (failures > 20)
            return;
    }
    sim.setBiome(4);
    CHECK(!sim.creatures.empty(), "empty roster after voyage");
}

static void randomStartAndSmoothClimb() {
    SwimTuning tune;
    std::set<std::pair<int, int>> startCells;
    float minStartYaw = pi, maxStartYaw = -pi;
    for (uint32_t seed = 0; seed < 24; ++seed) {
        Journey a(seed), b(seed);
        CHECK(a.swimmer.position.x == b.swimmer.position.x && a.swimmer.position.y == b.swimmer.position.y &&
                  a.swimmer.position.z == b.swimmer.position.z && a.swimmer.yaw == b.swimmer.yaw &&
                  a.swimmer.originCellsX == b.swimmer.originCellsX &&
                  a.swimmer.originCellsZ == b.swimmer.originCellsZ,
              "Journey(%u) start not deterministic", seed);
        CHECK(std::abs(a.swimmer.position.x) <= kRebase && std::abs(a.swimmer.position.z) <= kRebase,
              "spawn local coordinates out of rebase cell (seed %u)", seed);
        float wx = a.swimmer.position.x + a.swimmer.originX();
        float wz = a.swimmer.position.z + a.swimmer.originZ();
        startCells.insert({int(std::floor(wx / 64.f)), int(std::floor(wz / 64.f))});
        minStartYaw = std::min(minStartYaw, a.swimmer.yaw);
        maxStartYaw = std::max(maxStartYaw, a.swimmer.yaw);

        const float dt = 1.f / 60.f;
        for (int i = 0; i < 60 * 120; ++i) {
            float prevY = a.swimmer.position.y;
            a.update(dt);
            float floor = a.swimmer.floorAt(a.swimmer.position.x, a.swimmer.position.z).height;
            float actualVy = (a.swimmer.position.y - prevY) / dt;
            float swimVy = a.swimmer.velocity().y;
            CHECK(a.swimmer.position.y > floor + tune.minAltitude * .75f,
                  "swimmer hit hard floor clamp (seed %u, t=%.2f)", seed, a.swimmer.time);
            CHECK(std::abs(actualVy - swimVy) < .05f,
                  "sudden vertical lift: actualVy=%.3f swimVy=%.3f (seed %u, t=%.2f)", actualVy, swimVy, seed,
                  a.swimmer.time);
            if (failures > 20)
                return;
        }
    }
    CHECK(startCells.size() >= 18, "starting locations not spread across seabed (%zu unique cells)",
          startCells.size());
    CHECK(maxStartYaw - minStartYaw > pi, "starting headings clustered (%.2f .. %.2f)", minStartYaw,
          maxStartYaw);
}

static void subTickInterpolation() {
    // Open Voyage: smooth midpoint, rebase invariance, and clean snap on cuts.
    Journey j(42);
    for (int i = 0; i < 60; ++i)
        j.update(1.f / 60.f);
    V3 prevPos = j.swimmer.position;
    V3 prevEye = j.camera.eye;
    float prevTime = j.swimmer.time;
    j.update(1.f / 60.f);
    V3 rebase = j.swimmer.lastRebase;
    auto mid = j.interpolated(.5f);
    V3 expectedPos = lerp(prevPos + rebase, j.swimmer.position, .5f);
    V3 expectedEye = lerp(prevEye + rebase, j.camera.eye, .5f);
    CHECK(length(mid.swimmer.position - expectedPos) < 1e-4f, "voyage swimmer midpoint mismatch");
    CHECK(length(mid.camera.eye - expectedEye) < 1e-4f, "voyage camera midpoint mismatch");
    CHECK(std::abs(mid.swimmer.time - .5f * (prevTime + j.swimmer.time)) < 1e-5f, "voyage time midpoint");

    // Force a floating-origin rebase and confirm interpolation stays continuous.
    j.swimmer.position.x = kRebase - .002f;
    j.swimmer.yaw = 0.f;
    j.update(0.f);
    j.update(1.f / 60.f); // establish clean pre-rebase snapshot
    V3 beforeRebase = j.swimmer.position;
    V3 eyeBefore = j.camera.eye;
    j.swimmer.position.x = kRebase - .001f;
    j.update(1.f / 60.f);
    CHECK(j.swimmer.lastRebase.x != 0.f, "expected rebase in interpolation test");
    auto rebasedMid = j.interpolated(.5f);
    CHECK(length(rebasedMid.swimmer.position - j.swimmer.position) < 1.f,
          "voyage interpolation jumped across rebase");
    CHECK(length(rebasedMid.camera.eye - j.camera.eye) < 1.f,
          "voyage camera interpolation jumped across rebase (before=%.2f)", eyeBefore.x);
    (void)beforeRebase;

    // Explicit cuts must not blend from the old shot.
    j.select(Shot::TopDown, true);
    auto cutMid = j.interpolated(.5f);
    CHECK(length(cutMid.camera.eye - j.camera.eye) < 1e-5f, "voyage blended across an explicit cut");

    // Silver Tide: sub-tick sardine interpolation matches midpoint between ticks.
    Simulation tide(11);
    tide.setBiome(silverTide);
    tide.step(1.f / 60.f);
    auto prevSchool = tide.sardines;
    tide.step(1.f / 60.f);
    CHECK(tide.previousSchool().size() == tide.sardines.size(), "missing previous school snapshot");
    Camera cam;
    Scene s0, sHalf, s1;
    s0.build(tide, cam, 0, false, -1, 0, 0.f);
    sHalf.build(tide, cam, 0, false, -1, 0, .5f);
    s1.build(tide, cam, 0, false, -1, 0, 1.f);
    CHECK(!sHalf.mesh.school.empty() && s0.mesh.school.size() > 100 && s1.mesh.school.size() > 100,
          "silver tide school empty");
    V3 mean0{}, meanHalf{}, mean1{};
    for (const auto &f : prevSchool)
        mean0 += f.p;
    for (const auto &f : tide.sardines)
        mean1 += f.p;
    mean0 = mean0 * (1.f / float(prevSchool.size()));
    mean1 = mean1 * (1.f / float(tide.sardines.size()));
    float maxDiff = 0.f;
    for (size_t i = 0; i < tide.sardines.size(); ++i)
        maxDiff = std::max(maxDiff, length(tide.previousSchool()[i].p - prevSchool[i].p));
    CHECK(maxDiff < 1e-5f, "previousSchool did not preserve last tick");
    CHECK(length(mean1 - mean0) > 1e-4f, "silver tide school did not move");
    // Ensure rendering with tickFraction=0.5 actually shifts rendered instances from tickFraction=1.
    bool moved = false;
    size_t n = std::min(sHalf.mesh.school.size(), s1.mesh.school.size());
    for (size_t i = 0; i < n; ++i)
        if (length(sHalf.mesh.school[i].position - s1.mesh.school[i].position) > 1e-3f) {
            moved = true;
            break;
        }
    CHECK(moved, "silver tide tickFraction did not interpolate rendered sardines");
    (void)meanHalf;

    // Regular biome creatures: creaturePose interpolates smoothly for all species.
    Simulation deep(13);
    deep.setBiome(0);
    deep.step(1.f / 60.f);
    auto before = deep.creatures;
    deep.step(1.f / 60.f);
    int checked = 0;
    for (size_t i = 0; i < deep.creatures.size(); ++i) {
        if (deep.creatures[i].cooldown > 0 || before[i].cooldown > 0)
            continue;
        if (length(deep.creatures[i].p - before[i].p) > 60.f)
            continue;
        auto pose = deep.creaturePose(i, .5f);
        V2 expected = mix(before[i].p, deep.creatures[i].p, .5f);
        CHECK(length(pose.p - expected) < 1e-4f, "creaturePose midpoint mismatch (species %d)",
              int(pose.species));
        ++checked;
    }
    CHECK(checked > 0, "no creatures verified for creaturePose");
}

// Check the intended subjects of the tighter Shipwreck cameras at default zoom.
static void shipwreckViews() {
    constexpr float dt = 1.f / 60.f;
    shipwreck::World w(42);
    w.director.tuning.autoDirect = false;
    auto centred = [&](V3 target) {
        V3 p = w.camera.view.point(target);
        return p.z < 0 && std::hypot(p.x, p.y) < -p.z * std::tan(0.5f * w.camera.fovY) * 0.55f;
    };
    w.select(Shot::TopDown, true);
    CHECK(centred({-7.2f, 4.2f, 0.f}) && w.camera.eye.y > 11.f, "overhead missed forward hatch");
    for (float distance : {1.f, .55f}) {
        w.distance = distance;
        w.select(Shot::LowQuarter, true);
        CHECK(centred({-9.f, 6.f, 0.f}), "lookout missed the forward deck");
        V3 mast = w.camera.view.point({-13.4f, 10.8f, 0.f});
        float frameHeight = -2.f * mast.z * std::tan(.5f * w.camera.fovY);
        CHECK(frameHeight > 14.f, "lookout magnified the foremast scan");
    }
    w.distance = 1.f;
    w.select(Shot::Orbit, true);
    CHECK(w.camera.eye.x < -25.f && w.camera.eye.y < 4.f && centred({-18.5f, 6.f, 0.f}),
          "bow view lost low angle on prow");

    for (auto shot : {Shot::SideTrack, Shot::FlyBy}) {
        shipwreck::World patrol(42);
        patrol.director.tuning.autoDirect = false;
        patrol.select(shot, true);
        int closeFrames = 0;
        for (int i = 0; i < 10 * 60; ++i) {
            patrol.update(dt);
            const auto &cam = patrol.camera;
            for (auto &sh : patrol.sharks) {
                V3 p = cam.view.point(sh.position);
                if (!sh.distant && length(p) < 9.5f && p.z < 0.f &&
                    std::hypot(p.x, p.y) < -p.z * std::tan(cam.fovY * 0.5f)) {
                    ++closeFrames;
                    break;
                }
            }
        }
        CHECK(closeFrames > 120, "no sustained close pass in shipwreck shot %d", int(shot));
    }
}

static void shipwreckSchooling() {
    shipwreck::World w(42);
    auto cfg = w.population;
    cfg.sharkCount = 0;
    cfg.fishCount = 3 * shipwreck::kShelterCount;
    cfg.fishBehavior = shipwreck::FishBehavior::Sheltered;
    w.applyPopulation(cfg);
    // Three fish in open water with one startled neighbour. The alarm
    // should reach the nearest fish first, then subside even in cover.
    auto &first = w.fish[0];
    first.position = {-7.f, 8.f, 0.f};
    first.panic = 1.f;
    w.fish[1].position = first.position + V3{0.35f, 0.f, 0.f};
    w.fish[2].position = first.position + V3{1.4f, 0.f, 0.f};
    w.pockets[0].threat = 1.f;
    constexpr float dt = 1.f / 60.f;
    w.update(dt);
    CHECK(w.fish[1].panic > 0.f && w.fish[2].panic == 0.f, "alarm spread across the entire school at once");
    for (int i = 0; i < 240; ++i)
        w.update(dt);
    CHECK(w.pockets[0].threat > 0.3f && first.panic < 0.05f, "sheltering fish stayed in flight");
    float size = first.size;
    cfg.fishSize = 1.2f;
    w.applyPopulation(cfg);
    w.applyPopulation(cfg);
    CHECK(std::abs(first.size - size * cfg.fishSize) < 1e-6f, "fish size setting compounded");
}

static void shipwreckBiomeTest() {
    shipwreck::WreckMesh hull(false);
    CHECK(hull.vertices.size() > 20000 && hull.indices.size() > 150000 && hull.indices.size() % 3 == 0,
          "unexpected shipwreck hull mesh");
    CHECK(!hull.sdf.mm.empty() && hull.sdf.sample({0, 10, 0}) > 1.f, "invalid shipwreck SDF");
    bool hasMasthead = false, hasForeStay = false, strayScan = false, hasBlend = false;
    bool aftHead = false, boom = false;
    for (const auto &v : hull.vertices) {
        CHECK(finite(v.position) && finite(v.normal) && v.ao >= 0.f && v.ao <= 1.01f, "nonfinite wreck vertex");
        const V3 p = v.position;
        if (p.x < -11.f && p.y > 7.5f) {
            strayScan |= v.material <= 0.f;
            hasMasthead |= v.material == 2.f && p.y > 14.f && std::abs(p.x + 13.3f) < 0.3f;
            hasForeStay |= v.material == 1.f && p.x < -15.f;
        }
        if (std::abs(p.x - 8.8f) < 0.6f && p.y > 9.f && std::abs(p.z) < 1.f) {
            strayScan |= v.material <= 0.f;
            aftHead |= v.material == 2.f && p.y > 12.8f;
        }
        // The lowered boom crosses the hold here. The old scan formed a
        // hanging sheet below it and joined it to the opposite coaming.
        if (p.x > -9.7f && p.x < -8.6f && p.z > -1.5f && p.z < -0.4f && p.y > 3.5f && p.y < 5.2f) {
            strayScan |= v.material <= 0.f;
            boom |= v.material == 2.f;
        }
        hasBlend |= v.material < -0.1f && v.material > -0.9f && std::abs(p.x + 13.4f) < 0.5f;
    }
    CHECK(hasMasthead && hasForeStay && aftHead && boom && !strayScan,
          "missing mast, stay or boom, or stray fragments in repaired steel");
    CHECK(hasBlend, "missing finish transition at the foremast joint");
    CHECK(hull.sdf.sample({-13.34f, 10.8f, -0.07f}) < 0.5f, "foremast missing from collision grid");

    CHECK(hull.sdf.sample({8.8f, 11.4f, -0.3f}) < 0.5f && hull.sdf.sample({-9.12f, 4.48f, -1.f}) < 0.5f,
          "aft mast or boom missing from collision grid");

    // The side plates in the scan share one UV winding. A flipped or
    // collapsed triangle here leaves a conspicuous patch in the relief.
    size_t plates = 0;
    for (size_t i = 0; i < hull.indices.size(); i += 3) {
        const auto &a = hull.vertices[hull.indices[i]];
        const auto &b = hull.vertices[hull.indices[i + 1]];
        const auto &c = hull.vertices[hull.indices[i + 2]];
        const V3 p = (a.position + b.position + c.position) * (1.f / 3.f);
        if (p.x <= -7.f || p.x >= 5.f || p.y <= 1.1f || p.y >= 2.75f || std::abs(p.z) <= 3.f) continue;
        float du = (b.uv[0] - a.uv[0]) * (c.uv[1] - a.uv[1]);
        float dv = (b.uv[1] - a.uv[1]) * (c.uv[0] - a.uv[0]);
        CHECK(du - dv < 0.f, "folded UV triangle on shipwreck plating");
        ++plates;
    }
    CHECK(plates > 0, "missing shipwreck plating");
    CHECK(shipwreck::seabedHeight(-6.8f, -3.f) > 0.64f && shipwreck::seabedHeight(-6.4f, 3.2f) > 0.70f,
          "sand no longer meets the lower hull strips");

    const size_t scanVertices = hull.vertices.size(), scanIndices = hull.indices.size();
    const auto [seam, steel, stone, wire, sand] = shipwreck::prepareGeometry(hull);
    CHECK(seam <= steel && steel <= stone && stone <= wire && seam % 3 == 0 && steel % 3 == 0 && stone % 3 == 0,
          "invalid hull material draw ranges");
    CHECK(wire > 0 && wire < sand && wire % 3 == 0, "invalid wire draw range");
    CHECK(sand > scanIndices && sand < hull.indices.size() && sand % 3 == 0 && hull.indices.size() % 3 == 0,
          "invalid stone or seabed draw range");
    bool buried = false, exposed = false, originalRubble = false;
    for (size_t i = 0; i < scanVertices; ++i) {
        const auto p = hull.vertices[i].position;
        if (p.x < -17.f && std::abs(p.z) > 1.f && p.y < 0.5f)
            originalRubble |= p.y > shipwreck::seabedHeight(p.x, p.z) + 0.03f;
    }
    CHECK(originalRubble, "original rubble at the bow completely buried");
    bool portRubble = false, starboardRubble = false;
    for (size_t i = 0; i < hull.indices.size(); ++i) {
        auto index = hull.indices[i];
        CHECK(index < hull.vertices.size(), "invalid static geometry index");
        const auto &v = hull.vertices.at(index);
        if (i < wire) {
            CHECK(v.material != 1.f && (index < scanVertices || v.material == 3.f), "unexpected opaque material");
        } else if (i < sand) {
            CHECK(v.material == 1.f && v.skirt > 0.01f && v.skirt < 0.03f, "bad wire material or radius");
        } else {
            CHECK(index >= scanVertices && v.material == 0.f, "unexpected sand material");
        }
    }
    for (size_t i = scanVertices; i < hull.vertices.size(); ++i) {
        const auto &v = hull.vertices[i];
        const auto p = v.position;
        float offset = p.y - shipwreck::seabedHeight(p.x, p.z);
        CHECK(finite(p) && finite(v.normal) && std::abs(length(v.normal) - 1.f) < 0.001f, "bad seabed vertex");
        if (v.material == 3.f) {
            buried |= offset < -0.05f;
            exposed |= offset > 0.1f;
            if (std::abs(p.x) < 12.f && std::abs(p.z) < 6.f && offset > 0.08f) {
                portRubble |= p.z < -3.6f;
                starboardRubble |= p.z > 3.6f;
            }
        } else {
            CHECK(std::abs(offset) < 0.001f && v.normal.y > 0.f, "sand diverges from simulation floor");
        }
    }
    CHECK(buried && exposed, "stones should be partly embedded in sand");
    CHECK(portRubble && starboardRubble, "missing rubble along one side of the hull");
    CHECK(shipwreck::seabedHeight(-5.f, -3.35f) > shipwreck::seabedHeight(-5.f, -5.8f) + 0.2f,
          "missing bank and scour at keel");

    shipwreck::SharkMesh sharkSkin;
    CHECK(sharkSkin.indices.size() == 44160 && sharkSkin.vertices.size() > 7000, "unexpected shark mesh");
    for (const auto &v : sharkSkin.vertices) {
        CHECK(finite(v.position) && finite(v.normal), "nonfinite shark vertex");
        int sum = 0;
        for (uint8_t w : v.weights) sum += w;
        CHECK(sum == 255, "shark weights must sum to 255");
    }

    // 11-bone carangiform shark rig continuity across turns and swimming cycles.
    shipwreck::Shark testShark;
    testShark.speed = 1.6f;
    for (int i = 0; i < 180; ++i) {
        testShark.phase = i * 0.14f;
        testShark.tailTurn = std::sin(i * 0.05f);
        testShark.pitch = 0.2f * std::cos(i * 0.04f);
        auto pose = shipwreck::sharkPose(testShark, sharkSkin.pivots);
        for (int j = 1; j < shipwreck::SharkJointCount; ++j) {
            int p = shipwreck::sharkParent[size_t(j)];
            V3 a = pose[size_t(j)].point(sharkSkin.pivots[size_t(j)]);
            V3 b = pose[size_t(p)].point(sharkSkin.pivots[size_t(j)]);
            CHECK(finite(a) && length(a - b) < 1e-4f, "shark joint %d detached by %f", j, length(a - b));
        }
    }

    // Full 3D Shipwreck world simulation: shark SDF clearance, fish hiding response, camera smoothness.
    Simulation sim(42);
    sim.setBiome(shipwreckBiome);
    CHECK(sim.creatures.empty() && sim.wreck.fish.size() == size_t(shipwreck::kFishCount),
          "shipwreck world population");
    const auto &sdf = shipwreck::sharedSdf();
    float maxThreatSeen = 0.f;
    float minUpY = 1.f;
    float minCamSdf = 999.f;
    float minBowDist = 999.f, minSternDist = 999.f;
    float maxOmega = 0.f, maxEyeSpeed = 0.f;
    float snagSec = 0.f, maxSnagSec = 0.f;
    float maxFishStep = 0.f;
    float minFishHeadingDot = 1.f;
    std::set<int> shots;
    V3 prevEye = sim.wreck.camera.eye;
    V3 prevFwd = norm(sim.wreck.camera.aim - sim.wreck.camera.eye);
    const float dt = 1.f / 60.f;
    for (int i = 0; i < 60 * 180; ++i) {
        auto prevFish = sim.wreck.fish;
        sim.step(dt);
        const auto &w = sim.wreck;
        shots.insert(int(w.camera.shot));
        minUpY = std::min(minUpY, w.camera.up.y);
        float camSdf = sdf.sample(w.camera.eye);
        minCamSdf = std::min(minCamSdf, camSdf);
        float bowD = length(w.camera.eye - V3{-18.5f, 5.5f, 0.f});
        float sternD = length(w.camera.eye - V3{18.5f, 5.5f, 0.f});
        minBowDist = std::min(minBowDist, bowD);
        minSternDist = std::min(minSternDist, sternD);
        float eyeStep = length(w.camera.eye - prevEye);
        maxEyeSpeed = std::max(maxEyeSpeed, eyeStep / dt);
        V3 curFwd = norm(w.camera.aim - w.camera.eye);
        float omega = std::acos(clamp(dot(prevFwd, curFwd), -1.f, 1.f)) / dt;
        maxOmega = std::max(maxOmega, omega);
        prevFwd = curFwd;
        float goalDist = length(w.camera.eye - w.director.eyeGoal());
        if (camSdf < 6.4f && goalDist > 5.0f && eyeStep / dt < 0.25f)
            snagSec += dt;
        else
            snagSec = 0.f;
        maxSnagSec = std::max(maxSnagSec, snagSec);
        CHECK(finite(w.camera.eye) && finite(w.camera.aim), "shipwreck camera NaN");
        CHECK(!w.camera.cutThisFrame, "unexpected cinematic cut in shipwreck");
        CHECK(w.camera.up.y > 0.72f, "shipwreck camera inverted (up.y=%.3f, shot=%d)", w.camera.up.y,
              int(w.camera.shot));
        CHECK(eyeStep < 0.14f, "shipwreck camera moved too fast (%.2f m/s)", eyeStep / dt);
        CHECK(omega < 20.f * pi / 180.f, "shipwreck camera panned too fast (%.1f deg/s)", omega * 180.f / pi);
        V3 aft = V3{14.f, 4.f, 0.f} - w.camera.eye;
        CHECK(length(aft) > 16.f || dot(norm(aft), curFwd) < 0.9f, "close camera framed the damaged stern");
        CHECK(camSdf >= 5.0f, "shipwreck camera too close to steel (d=%.2f)", camSdf);
        CHECK(bowD >= 12.0f && sternD >= 12.0f, "shipwreck camera too close to bow/stern (%.1f/%.1f)", bowD, sternD);
        CHECK(w.camera.eye.y >= shipwreck::seabedHeight(w.camera.eye.x, w.camera.eye.z) + 0.8f,
              "shipwreck camera clipped seabed");
        prevEye = w.camera.eye;
        for (const auto &sh : w.sharks) {
            CHECK(finite(sh.position) && sdf.sample(sh.position) >= 1.0f,
                  "shark clipped wreck steel (d=%.2f)", sdf.sample(sh.position));
            CHECK(sh.position.y >= shipwreck::seabedHeight(sh.position.x, sh.position.z) + 1.0f,
                  "shark clipped seabed");
        }
        // Sample fish continuity: zero teleports, bounded pitch, smooth heading turns!
        for (size_t fi = 0; fi < w.fish.size(); fi += 9) {
            float step = length(w.fish[fi].position - prevFish[fi].position);
            maxFishStep = std::max(maxFishStep, step);
            float hDot = dot(w.fish[fi].heading, prevFish[fi].heading);
            minFishHeadingDot = std::min(minFishHeadingDot, hDot);
            CHECK(step < 0.08f, "boids fish teleported %.3f m in one tick", step);
            CHECK(std::abs(w.fish[fi].heading.y) <= 0.60f, "boids fish pitched vertical (%.2f)",
                  w.fish[fi].heading.y);
            CHECK(hDot > 0.80f, "boids fish snapped heading (dot=%.2f)", hDot);
        }
        for (const auto &pk : w.pockets)
            maxThreatSeen = std::max(maxThreatSeen, pk.threat);
        if (failures > 20)
            return;
    }
    std::printf("shipwreck: minUpY=%.3f minCamSdf=%.2f m bow/stern=%.1f/%.1f m maxOmega=%.1f deg/s "
                "maxSpeed=%.2f m/s maxSnag=%.2f s maxFishStep=%.4f m minHeadingDot=%.4f maxThreat=%.2f shots=%zu\n",
                minUpY, minCamSdf, minBowDist, minSternDist, maxOmega * 180.f / pi, maxEyeSpeed,
                maxSnagSec, maxFishStep, minFishHeadingDot, maxThreatSeen, shots.size());
    CHECK(maxSnagSec < 0.5f, "shipwreck camera snagged on geometry for %.2f s", maxSnagSec);
    CHECK(maxThreatSeen > 0.35f, "sharks never triggered fish shelter reaction (maxThreat=%.2f)", maxThreatSeen);
    CHECK(shots.size() >= 4, "shipwreck director did not vary shots (%zu)", shots.size());

    // Sub-tick interpolation and saved config round-trip (including Shipwreck shark & fish population).
    auto mid = sim.wreck.interpolated(0.5f);
    CHECK(finite(mid.camera.eye) && mid.fish.size() == sim.wreck.fish.size(), "shipwreck interpolation");
    sim.wreck.cinematic(false);
    sim.wreck.select(Shot::Orbit, true);
    sim.wreck.director.tuning.shotSeconds = 22;
    shipwreck::PopulationConfig customPop{12, 1.25f, 960, 1.15f, shipwreck::FishSpeciesMix::Chromis,
                                          shipwreck::FishBehavior::Bold};
    sim.wreck.applyPopulation(customPop);
    CHECK(sim.wreck.sharks.size() == 12 && sim.wreck.fish.size() == 960, "shipwreck custom population applied");
    for (const auto &f : sim.wreck.fish)
        CHECK(f.species == 2, "shipwreck chromis species mix");
    auto cfg = captureTankConfig(sim, "Wreck", shipwreckBiome, 3, 0, false, false, true, .6f);
    auto copy = parseTankConfig(serializeTankConfig(cfg));
    CHECK(copy && copy->biome == shipwreckBiome && !copy->cinematic && copy->shot == Shot::Orbit &&
              copy->shotSeconds == 22 && copy->wreckPopulation == customPop,
          "shipwreck config round-trip");
    CHECK(hasTankChanges(cfg, defaultTankConfig(42, shipwreckBiome)), "shipwreck population edit marks unsaved");

    // Edge populations: 0 sharks / 0 fish and max 32 sharks / 1200 fish step cleanly without NaN or crashes.
    sim.wreck.applyPopulation({0, 1.f, 0, 1.f, shipwreck::FishSpeciesMix::Mixed, shipwreck::FishBehavior::Natural});
    sim.wreck.select(Shot::SideTrack, true);
    for (int i = 0; i < 30; ++i)
        sim.step(dt);
    CHECK(sim.wreck.sharks.empty() && sim.wreck.fish.empty() && finite(sim.wreck.camera.eye),
          "shipwreck 0-shark/0-fish step");
    sim.wreck.applyPopulation(
        {shipwreck::kMaxSharks, 1.35f, shipwreck::kMaxFishCount, 1.20f, shipwreck::FishSpeciesMix::Anthias,
         shipwreck::FishBehavior::Sheltered});
    for (int i = 0; i < 30; ++i)
        sim.step(dt);
    CHECK(sim.wreck.sharks.size() == size_t(shipwreck::kMaxSharks) &&
              sim.wreck.fish.size() == size_t(shipwreck::kMaxFishCount) &&
              finite(sim.wreck.interpolated(0.5f).camera.eye),
          "shipwreck max population step");

    // Verify M4::inverse() and jittered static TAA reprojection recover exact screen UV.
    M4 view = M4::lookAt({-18.f, 7.5f, 16.f}, {-2.f, 2.5f, 0.f}, {0.f, 1.f, 0.f});
    M4 proj = M4::perspective(0.78f, 16.f / 9.f, 0.35f, 220.f);
    M4 vpUnjit = proj * view;
    float jUvX = 0.25f / 1440.f, jUvY = -0.33f / 900.f;
    M4 projJit = proj;
    projJit.at(0, 2) -= 2.f * jUvX;
    projJit.at(1, 2) -= 2.f * jUvY;
    M4 vpJit = projJit * view;
    M4 prod = vpJit * vpJit.inverse();
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            CHECK(std::abs(prod.at(r, c) - (r == c ? 1.f : 0.f)) < 1e-4f, "M4::inverse residual (%d,%d)", r, c);
    M4 reproj = vpUnjit * vpJit.inverse();
    V3 worldPt{-4.f, 3.2f, 1.5f};
    V3 ndcJit = vpJit.point(worldPt);
    V3 prevNdc = reproj.point(ndcJit);
    float uvX = ndcJit.x * 0.5f + 0.5f, uvY = ndcJit.y * 0.5f + 0.5f;
    float prevUvX = prevNdc.x * 0.5f + 0.5f + jUvX;
    float prevUvY = prevNdc.y * 0.5f + 0.5f + jUvY;
    CHECK(std::abs(prevUvX - uvX) < 1e-5f && std::abs(prevUvY - uvY) < 1e-5f,
          "static TAA reprojection drift (%g, %g)", prevUvX - uvX, prevUvY - uvY);
}

int main() {
    terrain();
    surfaceWaves();
    rockTransitions();
    reefPlacement();
    quaternions();
    turtleRig();
    cinematicPacing();
    enabledViews();
    integration();
    randomStartAndSmoothClimb();
    subTickInterpolation();
    journey();
    cameraSmoothness();
    shipwreckViews();
    shipwreckSchooling();
    shipwreckBiomeTest();
    if (failures)
        std::printf("%d failure(s)\n", failures);
    else
        std::printf("voyage tests passed\n");
    return failures ? 1 : 0;
}
