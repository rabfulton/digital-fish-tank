#include "scene.hpp"

namespace tank {
namespace {
struct BladeStrip {
    Vertex prevL{}, prevR{};
    void append(Mesh &mesh, V2 p, V2 n, Color col, float f) {
        auto vertex = [&](V2 pt, float v) {
            return Vertex{pt.x, pt.y, 1.6f + .8f * f, v, col.r, col.g, col.b, col.a};
        };
        Vertex l = vertex(p + n, 1), r = vertex(p - n, -1);
        if (f > 0)
            mesh.vertices.insert(mesh.vertices.end(), {prevL, prevR, l, l, prevR, r});
        prevL = l;
        prevR = r;
    }
};
} // namespace

V2 Kelp::atHeight(float y) const {
    // The stipe is inextensible and always rises, so even a leaning plant
    // can be sampled cheaply by the shoal and shelter calculations.
    auto upper = std::lower_bound(nodes.begin() + 1, nodes.end(), y, [](V2 p, float h) { return p.y > h; });
    if (upper == nodes.end())
        return nodes.back();
    V2 a = upper[-1], b = *upper;
    return mix(a, b, clamp((y - a.y) / (b.y - a.y)));
}

void Simulation::seedKelp() {
    // Several stipes share each holdfast. Leave a channel under the break
    // in the canopy, with a few thinner stands visible through the blue.
    auto stand = [&](float fraction, float depth, int count, uint32_t id) {
        uint32_t key = hash(seed * 1237u + id * 613u);
        float x = fraction * width + (random01(key) - .5f) * std::min(.05f * width, 80.f);
        for (int i = 0; i < count; ++i) {
            auto &k = kelp.emplace_back();
            k.seed = hash(key + 37 * i);
            float fan = (i + .5f) / count - .5f;
            k.depth = depth + .035f * random01(k.seed + 2);
            k.scale = (.36f + .94f * depth) * (.84f + .32f * random01(k.seed + 3)) *
                      clamp(width / 1440.f, .5f, 1.f);
            k.lean = fan * .32f + .14f * (random01(k.seed + 4) - .5f);
            // Tall outer plants arch in over the open water.
            if (depth > .9f) {
                k.lean += fraction < .5f ? .21f : -.21f;
                k.scale *= 1.38f;
            }
            float root = x + fan * 11.f;
            float y = depth < .3f ? backgroundFloor(root) : floor(root);
            k.height = y * (1.04f + .09f * random01(k.seed + 5));
            if (i && random01(k.seed + 6) < .4f)
                k.height *= .32f + .55f * random01(k.seed + 7);
            k.nodes[0] = {root, y + 4.f};
        }
    };
    int farCount = std::clamp(int(width / 85.f), 8, 46);
    for (int i = 0; i < farCount; i++) {
        float x = (i + random01(seed + i * 29u)) / farCount;
        stand(x, .045f + .22f * random01(seed + i * 73u), 2, 100 + i);
    }
    std::stable_sort(kelp.begin(), kelp.end(), [](const Kelp &a, const Kelp &b) { return a.depth < b.depth; });
    stand(.025f, .55f, 3, 1);
    stand(.15f, .39f, 3, 2);
    stand(.36f, .48f, 3, 3);
    stand(.66f, .61f, 5, 4);
    stand(.455f, .31f, 2, 11);
    stand(.745f, .33f, 3, 12);
    stand(.815f, .53f, 3, 5);
    stand(.96f, .42f, 3, 6);
    stand(.022f, .95f, 4, 7);
    stand(.244f, .76f, 3, 8);
    stand(.888f, .88f, 4, 9);
    stand(.99f, .96f, 2, 10);
    updateKelp(0);
}

void Simulation::updateKelp(float dt) {
    const TurtlePass pass = turtle.passing() && dt > 0 ? turtlePass() : TurtlePass{};
    for (auto &k : kelp) {
        float phase = 2 * pi * random01(k.seed);
        float ds = k.height / Kelp::segments;
        // Load the stipe along the shell's path. Opposite bends above and
        // below the contact let the leaves part locally without moving the root.
        float push = 0;
        if (pass.size && pass.p.y >= k.nodes.back().y && pass.p.y < k.nodes.front().y) {
            float dx = (k.atHeight(pass.p.y).x - pass.p.x) / (.82f * pass.reach());
            float dz = (k.depth - pass.depth()) * 1100.f / (.69f * pass.size);
            float contact = clamp(1.f - dx * dx - dz * dz);
            push = 1.4f * pass.forward.x * contact * contact;
        }
        // Stipes load and release at slightly different rates in the same surge.
        float response = .9f + .2f * random01(k.seed + 10);
        for (int i = 1; i <= Kelp::segments; ++i) {
            float u = float(i) / Kelp::segments;
            // Each section trails its neighbour. Direction responds to the
            // water locally, while buoyancy keeps the segments under tension.
            float rest = k.lean * (1.35f - u) + .147f * std::sin(11.f * u + phase) +
                         .082f * std::sin(19.f * u - phase);
            float &bend = k.bend[i];
            if (dt == 0) {
                bend = rest;
            } else {
                float drag = clamp(current(k.nodes[i]).x * .0042f, -.32f, .32f);
                float target = rest + drag * (.48f + u * .7f);
                if (i > 1)
                    target = mix(target, k.bend[i - 1], .24f);
                bend = mix(bend, target, 1.f - std::exp(-dt * response / (.46f + u * 1.37f)));
                if (push != 0) {
                    float h = (k.nodes[i].y + .5f * ds - pass.p.y) / (1.24f * pass.reach());
                    float weight = clamp(1.f - h * h);
                    bend = clamp(bend + dt * push * h * weight * weight, -1.12f, 1.12f);
                }
            }
            k.nodes[i] = k.nodes[i - 1] + V2{std::sin(bend), -std::cos(bend)} * ds;
        }
    }
}

void Scene::kelpFrond(const Kelp &k) {
    bool far = k.depth < .3f;
    bool near = k.depth > .7f;
    float t = renderTime, size = k.scale;
    V2 parallax = (cam->centre - V2{sim->width * .5f, worldH * .5f}) * (far ? .36f - k.depth : 0.f);
    parallax.y *= .45f;
    float scale = cam->scale();
    float left = cam->world({0, 0}).x, right = cam->world({float(cam->width), 0}).x;
    float top = cam->world({0, 0}).y, bottom = cam->world({0, float(cam->height)}).y;
    float phase = 2 * pi * random01(k.seed + 8);
    Color brown = mix(Color{.056f, .023f, .001f}, Color{.011f, .038f, .001f}, random01(k.seed + 9));
    Color gold{.66f, .43f, .008f};
    Color water{.0006f, .031f, .022f};
    for (int i = 1; i <= Kelp::segments; i++) {
        V2 a = k.nodes[i - 1] + parallax, b = k.nodes[i] + parallax;
        float margin = 235.f * size + 55.f;
        if (b.x < left - margin || b.x > right + margin || b.y < top - margin || b.y > bottom + margin)
            continue;
        uint32_t key = hash(k.seed + i * 119u);
        auto rnd = [&](int n) { return random01(key + n); };
        float u = clamp(1.f - b.y / worldH);
        float light = .5f + .5f * std::sin(phase + 15.f * u + .36f * t);
        float glow = u * u * (.05f + .95f * light * light);
        Color stem = mix(brown, gold, .13f + .43f * glow) * (.18f + .55f * u);
        if (far)
            stem = water * ((.13f + .86f * u) * (1.3f - 3.4f * k.depth));
        float opacity = far ? .25f + k.depth * 2.26f : .98f;
        line(a, b, (near ? 3.6f : 2.7f) * size, stem.alpha(opacity));
        if (near) {
            // Thin cords twist around the stipe and catch the sun at different angles.
            for (int j = 0; j < 2; ++j) {
                float turn = phase + j * pi + .83f * i + .13f * t;
                V2 from = a + V2{size * 4.f * std::sin(turn - .83f), 0};
                V2 to = b + V2{size * 4.f * std::sin(turn), 0};
                line(from, to, 1.15f * size, (stem * (1.4f + 1.2f * std::cos(turn))).alpha(.88f));
            }
        }

        // Scattered bare stretches near the base, increasingly crowded
        // blades and gas floats towards the light.
        // Attach blades by distance along the stem. Sampling moving screen
        // height here would make whole blades appear and vanish in a swell.
        float growth = clamp(1.f - (k.nodes[0].y - k.height * i / Kelp::segments) / worldH);
        float density = .28f + .67f * growth + .14f * std::sin(phase + i * .68f);
        if (rnd(0) > density && i != Kelp::segments)
            continue;
        V2 base = mix(a, b, .16f + .68f * rnd(1));
        float side = std::sin(i * 2.4f + phase) > 0 ? 1.f : -1.f;
        float reach = size * (76.f + 112.f * rnd(2)) * (.77f + .35f * growth);
        float span = size * (7.f + rnd(3) * 14.f);
        float curl = .44f + 2.09f * rnd(4);
        float bearing = .12f + 1.08f * rnd(5);
        float theta = 6.28f * rnd(6) + t * (.42f + .17f * rnd(7));
        float flow = k.bend[i] - k.lean;
        Color blade = mix(brown, gold, glow * (.27f + .58f * rnd(8)));
        blade = blade * ((.15f + .71f * u) * (.38f + .94f * rnd(9)));
        if (!near)
            blade = mix(blade, water * (.1f + .42f * u), .57f);
        if (far)
            blade = stem;
        else if (k.depth > .90f)
            blade = blade * .31f;
        // A thin blade transmits yellow-green sunlight when the swell
        // turns it broadside under an opening. Stipes remain opaque.
        float gap = b.x / sim->width - sim->polynyaX[1] - .115f - .012f * std::sin(.13f * t);
        float ray = (gap + .27f * (1.f - u)) / (1.115f - u);
        float beam = clamp(.48f + .52f * std::sin(39.f * ray + .33f * t));
        float sun = beam * beam * u * u * u * rnd(10) * std::exp(-ray * ray * .73f);
        if (!far)
            blade = mix(blade, Color{.37f, .48f, .003f}, sun * (near ? .31f : 1.f));
        if (!far) {
            // A small pear-shaped float at the base of each blade.
            V2 floatPos = base + V2{side * 2.6f, -3.6f} * size;
            disc(floatPos, 3.2f * size, 6.1f * size, (stem * 1.8f).alpha(.96f), (stem * .46f).alpha(.9f),
                 side * .6f, 8);
        }
        // Integrate a curling, twisting ribbon along its length. The delayed
        // travelling wave increases towards the free tip. UV carries the
        // along-blade and transverse coordinates to the surface shader.
        int steps = far ? 5 : near ? 15 : 10;
        V2 pos = base;
        BladeStrip strip;
        for (int j = 0; j <= steps; j++) {
            float f = float(j) / steps;
            float wave = std::sin(theta - f * 6.6f);
            float angle = side * (bearing + curl * f + .29f * std::sin(7.f * f + phase)) +
                          flow * (1.f + .85f * f) + (.09f + .33f * f) * wave;
            V2 dir{std::sin(angle), -std::cos(angle)};
            if (j)
                pos += dir * (reach / steps);
            float twist = std::sin(7.f * f + theta * .83f);
            float taper = std::sin(pi * f);
            float w = span * (.055f + .945f * taper) * (1.f - .68f * twist * twist);
            V2 n = V2{-dir.y, dir.x} * (scale * w);
            Color col = blade * (.82f + .39f * twist + .22f * wave);
            strip.append(mesh, cam->screen(pos), n, col.alpha(opacity), f);
        }
    }
    if (far)
        return;
    // The holdfast spreads into a tangle of branching cords over the ledge.
    V2 root = k.nodes.front();
    disc(root, 32 * size, 8 * size, Color{.001f, .003f, .003f, .86f}, Color{0, 0, 0, 0}, 0, 12);
    for (int i = 0; i < 7; ++i) {
        float spread = (i - 3) * size * 11.f;
        V2 prev = k.nodes[1];
        for (int j = 1; j <= 8; ++j) {
            float v = j * .125f;
            V2 p = mix(k.nodes[1], root, v);
            p.x += spread * v * v + 2.f * std::sin(phase + i + 14 * v);
            p.y += v * (sim->floor(p.x) - root.y + 4.f * std::sin(i + v * 6.f));
            line(prev, p, size * (3.f - 1.8f * v), (brown * (.25f + .1f * std::cos(i))).alpha(.88f));
            prev = p;
        }
    }
}

void Scene::kelpUnderstory() {
    // Short shade-tolerant fans fill cracks between the holdfast clusters.
    for (int i = 0; i < sim->width / 33; ++i) {
        uint32_t key = hash(sim->seed + 6397u * i);
        auto rnd = [&](int n) { return random01(key + n); };
        float x = (i + rnd(0)) * 33.f;
        V2 root{x, sim->floor(x) + 7.f};
        if (cam->screen(root).y > cam->height + 180 * cam->scale())
            continue;
        float h = (27 + 114 * rnd(1)) * (.34f + .8f * std::abs(x / sim->width * 2.f - 1.f));
        float sway = clamp(sim->current(root - V2{0, h}).x * .0063f, -.42f, .42f);
        Color leaf = rnd(2) < .25f ? Color{.115f, .013f, .019f} : Color{.027f, .055f, .011f};
        for (int j = 0; j < 7; ++j) {
            float phase = rnd(3 + j) * 6.28f;
            float len = h * (.43f + .62f * rnd(12 + j));
            V2 p = root;
            BladeStrip strip;
            for (int m = 0; m <= 8; ++m) {
                float f = m * .125f;
                float angle = (j - 3) * (.15f + .32f * f) + f * sway +
                              .22f * std::sin(phase + f * 7.f - renderTime * .48f);
                V2 dir{std::sin(angle), -std::cos(angle)};
                if (m)
                    p += dir * (len * .125f);
                float width = (.045f + .084f * std::sin(pi * f)) * (1.f - f * f) * len;
                V2 n = V2{-dir.y, dir.x} * (width * cam->scale());
                Color col = leaf * ((.09f + f * .82f) * (.63f + .34f * std::sin(phase + 5 * f)));
                strip.append(mesh, cam->screen(p), n, col, f);
            }
        }
    }
}
} // namespace tank
