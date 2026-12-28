#include "parallel.hpp"
#include "simulation.hpp"
#include <numeric>

namespace tank {
namespace {
// Integrate a slow Lorenz system with the midpoint method. Switching
// between its lobes changes the bank and fold of the school.
V3 drift(V3 p, float dt) {
    auto rate = [](V3 q) {
        return V3{10.f * (q.y - q.x), q.x * (28.f - q.z) - q.y, q.x * q.y - (8.f / 3.f) * q.z};
    };
    float h = dt * .075f;
    return p + rate(p + rate(p) * (.5f * h)) * h;
}

// Sample the moving flow once per step. A broad front can fold across a
// receding return stream. Keeping an orbit coordinate prevents a fish from
// jumping onto the opposite branch when those streams cross in space.
constexpr int samples = 192;
struct Flow {
    struct Frame {
        V3 centre;
        float spread, shear;
        V3 point(V3 offset) const {
            offset.y += offset.x * shear;
            return centre + offset * spread;
        }
    };
    std::array<Frame, samples> frames;
    Flow(float t, V3 chaos, SchoolingProfile profile) {
        float breadth = profile == SchoolingProfile::Loose    ? 1.38f
                        : profile == SchoolingProfile::Tight  ? .72f
                        : profile == SchoolingProfile::Ripple ? .78f
                                                              : 1.f;
        float fold = .48f + .47f * std::sin(.203f * t - 1.43f);
        float roll = 1.16f * std::cos(.158f * t) + .031f * chaos.x + .19f;
        float reach = 564.f + 126.f * std::sin(.19f * t) + 7.f * chaos.y;
        float surge = 112.f * std::sin(.235f * t) + 95.f * std::sin(.117f * t + .6f);
        for (int i = 0; i < samples; ++i) {
            float u = i * (2 * pi / samples);
            float a = std::sin(u), b = std::cos(u);
            float curl = std::sin(2 * u + .26f * t + .028f * chaos.y);
            float arc = 343.f * a * (1.f - fold) + 328.f * fold * curl;
            float depth = 415.f * a + 145.f * std::cos(2 * u - .19f * t);
            float x = reach * b + 106.f * std::sin(2 * u - .21f * t) + 102.f * std::sin(.18f * t);
            float y = 34.f + arc * std::sin(roll) + (68.f * std::cos(.237f * t) + 4.f * chaos.x) * b +
                      48.f * std::sin(3 * u + .18f * t);
            float z = surge + depth * std::cos(.68f * roll) + b * 10.f * (chaos.z - 24.f) +
                      175.f * fold * std::sin(2 * u);
            if (profile == SchoolingProfile::Ripple) {
                // A world-space wave travels across both streams, with depth
                // delaying the crest so the two layers roll past one another.
                float phase = .0046f * x + .0016f * z - .72f * t;
                y = 34.f + .24f * (y - 34.f) + 90.f * a + 168.f * std::sin(phase);
            }
            float wave = std::sin(u - .36f * t + 1.2f);
            float spread = breadth * (.87f + .36f * wave + .23f * std::cos(3 * u - .46f * t));
            frames[i] = {{x, y, z}, spread, .58f * std::sin(2 * u + .29f * t)};
        }
    }
    V3 point(float orbit, V3 offset) const {
        int i = int(orbit);
        return mix(frames[i % samples].point(offset), frames[(i + 1) % samples].point(offset), orbit - i);
    }
};

// One empty border cell makes every 3x3x3 neighbourhood addressable.
constexpr int nx = 64, ny = 42, nz = 54;
constexpr float radius = 48.f;
int cell(V3 p) {
    auto index = [](float x, int n) { return std::clamp(int(x / radius + n * .5f), 1, n - 2); };
    return index(p.x, nx) + nx * (index(p.y, ny) + ny * index(p.z, nz));
}
} // namespace

static DeepVisitor nextShark(uint32_t key) {
    return {key, -300.f - 300.f * random01(key), 8.6f + 1.8f * random01(key + 1)};
}

SharkPass::SharkPass(const DeepVisitor &visit)
    : time((visit.age / visit.duration - .5f) * 9.f), facing(visit.key & 1 ? 1.f : -1.f),
      height(-188.f + 176.f * random01(visit.key + 2)), slope(-94.f + 132.f * random01(visit.key + 3)),
      depth(-25.f + 240.f * random01(visit.key + 4)) {}

V3 SharkPass::point(float t) const {
    // Rise out of the haze, bank through the school and turn back into deeper water.
    return {facing * speed * t, height + slope * t + 16.f * t * t, depth - 71.f * t * t};
}

V3 SharkPass::velocity(float t) const {
    return {facing * speed, slope + 32.f * t, -142.f * t};
}

void SharkPass::avoid(Sardine &fish, V3 &desired) const {
    // Anticipate the nose. Stay clear of the tail until it has swept past.
    float ahead = clamp(fish.p.x * facing / speed - time, -1.08f, 1.32f);
    V3 d = fish.p - point(time + ahead);
    d.z *= .52f;
    float near = clamp(1.f - length(d) / 425.f);
    if (near <= 0)
        return;
    near *= near * (3.f - 2.f * near);
    fish.alarm = std::max(fish.alarm, near);
    V3 escape = norm(V3{.28f * d.x, d.y, .65f * d.z});
    desired = mix(desired, escape * 495.f + V3{facing * 86.f, 0, 0}, clamp(1.5f * near));
}

void Simulation::resizeSchool(int count) {
    if (sardines.empty()) {
        schoolTime = 0;
        uint32_t sharkKey = hash(aiSeed() ^ 0x6831bda9u ^ uint32_t(time * 16.f));
        shark = randomInitialWait(nextShark(sharkKey), hash(sharkKey + 17u));
        attractor = {1.f, 1.f + random01(aiSeed()), 1.f};
        for (int i = 0; i < 1900; ++i)
            attractor = drift(attractor, .08f);
    }
    Flow flow(schoolTime, attractor, groups.front().schooling);
    sardines.reserve(count);
    while (int(sardines.size()) < count) {
        uint32_t key = hash(aiSeed() + uint32_t(sardines.size()) * 173u);
        auto random = [&] { return random01(key++); };
        Sardine f;
        f.orbit = random() * samples;
        f.beat = random() * 2 * pi;
        f.size = .77f + .45f * random();
        // A soft-edged core with a few outriders.
        auto jitter = [&] { return random() + random() + random() - 1.5f; };
        f.offset = {jitter() * 225.f, jitter() * 211.f, jitter() * 275.f};
        f.p = flow.point(f.orbit, f.offset);
        f.v = norm(flow.point(f.orbit + 1, f.offset) - f.p) * 184.f;
        sardines.push_back(f);
    }
    sardines.resize(count);
    nextSchool.clear();
}

void Simulation::swimSchool(float dt) {
    shark.age += dt;
    if (shark.age >= shark.duration) {
        // The 5–10 minute interval is measured between starts.
        float elapsed = shark.age;
        shark = nextShark(hash(shark.key + 1));
        shark.age += elapsed;
    }
    const bool crossing = shark.passing();
    const SharkPass pass(shark);
    const auto profile = groups.front().schooling;
    float pace = profile == SchoolingProfile::Loose ? .81f : 1.f;
    float clockStep = dt * pace;
    attractor = drift(attractor, clockStep);
    schoolTime += clockStep;
    Flow flow(schoolTime, attractor, profile);
    // Estimate the material velocity a little ahead to smooth out tight turns.
    constexpr float ahead = .12f;
    Flow future(schoolTime + ahead, drift(attractor, ahead), profile);
    // Bucket neighbours contiguously. Fill cells backwards to keep the
    // original newest-first summation order and the same swimming paths.
    schoolCells.assign(nx * ny * nz + 1, 0);
    neighbours.resize(sardines.size());
    nextSchool.resize(sardines.size());
    for (const auto &fish : sardines)
        ++schoolCells[cell(fish.p)];
    std::partial_sum(schoolCells.begin(), schoolCells.end(), schoolCells.begin());
    for (const auto &fish : sardines)
        neighbours[--schoolCells[cell(fish.p)]] = {fish.p, fish.v, fish.alarm};
    parallelFor(sardines.size(), 128, [&](size_t begin, size_t end) {
        for (size_t i = begin; i < end; ++i) {
            auto &f = nextSchool[i];
            f = sardines[i];
            V3 separation, centre, alignment;
            float weight = 0, alert = 0;
            int base = cell(f.p);
            // The grid and fish are immutable for the whole steering pass.
            for (int z = -1; z <= 1; ++z)
                for (int y = -1; y <= 1; ++y) {
                    // Three consecutive X cells form a single range.
                    int row = base + nx * (y + ny * z);
                    for (int j = schoolCells[row - 1]; j < schoolCells[row + 2]; ++j) {
                        const auto &other = neighbours[j];
                        V3 d = other.p - f.p;
                        float r2 = dot(d, d);
                        if (r2 >= radius * radius || r2 < .001f)
                            continue;
                        float w = 1.f - r2 / (radius * radius);
                        float gap = clamp(1.f - r2 / (23.f * 23.f));
                        separation += d * (-gap * gap / std::sqrt(r2));
                        // Ignore the heading of a counterflowing branch.
                        if (dot(f.v, other.v) < 0)
                            continue;
                        alignment += other.v * w;
                        centre += d * w;
                        alert += other.alarm * w;
                        weight += w;
                    }
                }
            f.density = mix(f.density, clamp(weight * .076f), dt * 4);
            float rate = (.332f + .029f * (f.size - 1.f) +
                          .043f * std::sin(schoolTime * .64f + f.orbit * (4 * pi / samples))) *
                         (samples / (2 * pi));
            f.orbit += rate * clockStep;
            if (f.orbit >= samples)
                f.orbit -= samples;
            V3 target = flow.point(f.orbit, f.offset);
            V3 cruise = (future.point(f.orbit + rate * ahead, f.offset) - target) * (pace / ahead);
            V3 desired = cruise + limit((target - f.p) * 1.42f, 195.f);
            if (weight > .01f) {
                float factor = profile == SchoolingProfile::Tight ? .45f : .30f;
                desired += limit(alignment * (1 / weight) - f.v, 130.f) * factor;
                desired += centre * (.62f / weight);
                f.alarm += dt * 3.f * (alert / weight - f.alarm);
            }
            desired += limit(separation * 82.f, 140.f);
            V2 pos = schoolProjection(f.p, width);
            V2 water = current(pos);
            desired += V3{water.x, water.y, 0} * .55f;
            f.alarm *= 1.f - 1.55f * dt;
            auto repel = [&](V2 p, float reach, float strength) {
                V2 d = pos - p;
                float near = clamp(1.f - length(d) / reach);
                if (near > 0) {
                    f.alarm = std::max(f.alarm, near * strength);
                    desired += norm(V3{d.x, d.y, f.p.z * .17f}) * (540.f * near * strength);
                }
            };
            for (const auto &tap : taps)
                repel(tap.p, 355.f, 1.f - tap.age / .65f);
            if (stirring)
                repel(stirAt, 230.f, .94f);
            for (const auto &b : blooms) {
                V2 d = b.p - pos;
                if (dot(d, d) < 3600.f && b.age < 5.f)
                    f.energy = clamp(f.energy + dt * .28f);
                desired += V3{d.x, d.y, -.21f * f.p.z} *
                           (1.45f * clamp(1.f - length(d) / 370.f) * clamp(1 - b.age * .19f));
            }
            if (crossing)
                pass.avoid(f, desired);
            desired = limit(desired * (1.f + .68f * f.alarm), 365.f + 175.f * f.alarm);
            f.v += limit(desired - f.v, 124.f + 130.f * f.alarm) * (1 - std::exp(-dt * 5.7f));
            f.p += f.v * dt;
            float speed = length(f.v);
            f.energy = clamp(f.energy + dt * (.19f * (1.f - f.energy) - .00013f * speed - .12f * f.alarm));
            f.beat += dt * (9.f + speed * .053f) / f.size;
            if (f.beat > 2 * pi)
                f.beat -= 2 * pi;
        }
    });
    nextSchool.swap(sardines);
}
} // namespace tank
