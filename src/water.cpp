#include "simulation.hpp"

namespace tank {
namespace {
void seedDrifter(Drifter &m, uint32_t id, float width) {
    uint32_t key = hash(id + m.generation * 7331u);
    m.p = {random01(key) * width, random01(key + 1) * worldH};
    m.lifetime = 26.f + 30.f * random01(key + 2);
    m.age = m.generation == 0 ? random01(key + 3) * m.lifetime : 0.f;
    m.depth = random01(key + 4);
}
} // namespace

void Simulation::resetWater() {
    wakes.assign(flowW * flowH, {});
    flowGrid.resize(flowW * flowH);
    buildFlow();
    marineSnow.assign(850, {});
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

// Sample the expensive ambient eddies once per node. The two cross-swells
// travel through the tank at different speeds. Each velocity is perpendicular
// to its wave vector so the surge doesn't sweep all the snow into bands.
void Simulation::buildFlow() {
    float t = time * .08f;
    std::array<V2, 3> centres;
    for (int i = 0; i < 3; i++)
        centres[i] = {(400.f + i * 520 + 80 * std::sin(t * .5f + i)) * width / worldW,
                      400.f + 120 * std::cos(t * .7f + i * 2)};
    constexpr float surge[] = {7.f, 4.5f, 5.f, 6.f, 11.f, 2.4f};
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
    for (auto &v : wakes)
        if (dot(v, v) > 35.f * 35.f)
            v = limit(v, 35.f);
    buildFlow();

    auto carry = [&](std::vector<Drifter> &motes, uint32_t offset, float settling) {
        for (size_t i = 0; i < motes.size(); ++i) {
            auto &m = motes[i];
            m.age += dt;
            if (m.age >= m.lifetime) {
                ++m.generation;
                seedDrifter(m, seed * 997u + offset + i, width);
            }
            m.p += current(m.p) * dt;
            m.p.y += (2.f + m.depth * 5.f) * settling * dt;
            if (m.p.x < 0 || m.p.x >= width)
                m.p.x -= width * std::floor(m.p.x / width);
            if (m.p.y < 0 || m.p.y >= worldH)
                m.p.y -= worldH * std::floor(m.p.y / worldH);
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
            flex(p.sway, {p.x, substrate(p.x)}, p.height);
        for (auto &p : backgroundPlants)
            flex(p.sway, {p.x, backgroundFloor(p.x)}, .88f * p.height);
    } else if (biome == 5) {
        updateKelp(dt);
    } else if (biome == 4) {
        for (auto &c : corals)
            if (c.type == 3)
                flex(c.sway, {c.x, c.y}, 78.f * c.scale);
    }
}
} // namespace tank
