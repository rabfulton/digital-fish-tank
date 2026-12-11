#include "scene.hpp"
#include "parallel.hpp"
#include <cstring>
#include <numeric>
namespace tank {
static Vertex vertex(V2 p, Color c, V2 uv = {2, 2}) {
    return {p.x, p.y, uv.x, uv.y, c.r, c.g, c.b, c.a};
}
void Mesh::triangle(V2 a, V2 b, V2 c, Color ca, Color cb, Color cc) {
    vertices.insert(vertices.end(), {vertex(a, ca), vertex(b, cb), vertex(c, cc)});
}
void Mesh::line(V2 a, V2 b, float width, Color ca, Color cb) {
    V2 d = norm(b - a), n = {-d.y * width * .5f, d.x * width * .5f};
    vertices.insert(vertices.end(),
                    {vertex(a + n, ca, {3, 1}), vertex(a - n, ca, {3, -1}), vertex(b + n, cb, {3, 1}),
                     vertex(b + n, cb, {3, 1}), vertex(a - n, ca, {3, -1}), vertex(b - n, cb, {3, -1})});
}
void Mesh::disc(V2 p, float rx, float ry, Color centre, Color edge, float angle, int segments) {
    static const auto circles = []() {
        std::array<std::array<V2, 65>, 65> out{};
        for (int n = 1; n <= 64; n++)
            for (int i = 0; i <= n; i++) {
                float a = i * 2 * pi / n;
                out[n][i] = {std::cos(a), std::sin(a)};
            }
        return out;
    }();
    float cs = std::cos(angle), sn = std::sin(angle);
    auto point = [&](int i) {
        V2 q;
        if (segments <= 64)
            q = circles[segments][i];
        else {
            float a = i * 2 * pi / segments;
            q = {std::cos(a), std::sin(a)};
        }
        q = {q.x * rx, q.y * ry};
        return p + V2{q.x * cs - q.y * sn, q.x * sn + q.y * cs};
    };
    V2 previous = point(0);
    for (int i = 0; i < segments; i++) {
        V2 next = point(i + 1);
        triangle(p, previous, next, centre, edge, edge);
        previous = next;
    }
}
void Mesh::glow(V2 p, float r, Color c) {
    Vertex a = vertex(p + V2{-r, -r}, c, {-1, -1}), b = vertex(p + V2{r, -r}, c, {1, -1}),
           d = vertex(p + V2{-r, r}, c, {-1, 1}), e = vertex(p + V2{r, r}, c, {1, 1});
    vertices.insert(vertices.end(), {a, b, d, d, b, e});
}
void Mesh::rect(float x, float y, float w, float h, Color c) {
    triangle({x, y}, {x + w, y}, {x, y + h}, c);
    triangle({x, y + h}, {x + w, y}, {x + w, y + h}, c);
}
void Scene::line(V2 a, V2 b, float width, Color c) {
    // Analytical coverage-preserving anti-aliased line: pad the quad outward by an AA fringe so
    // thin/diagonal stems never miss pixel centres, and attenuate sub-pixel widths proportionally.
    V2 sa = cam->screen(a), sb = cam->screen(b);
    V2 diff = sb - sa;
    float len = length(diff);
    if (len < .001f)
        return;
    float actualW = std::max(.35f, width * cam->scale());
    float cov = clamp(actualW, .28f, 1.f);
    float drawW = std::max(1.f, actualW);
    float halfCore = drawW * .5f;
    float halfQuad = halfCore + 1.15f;
    Color ca = c.alpha(c.a * cov);
    V2 d = diff / len, n = {-d.y * halfQuad, d.x * halfQuad};
    float uCore = 3.f + halfCore;
    mesh.vertices.insert(mesh.vertices.end(),
                         {vertex(sa + n, ca, {uCore, halfQuad}), vertex(sa - n, ca, {uCore, -halfQuad}),
                          vertex(sb + n, ca, {uCore, halfQuad}), vertex(sb + n, ca, {uCore, halfQuad}),
                          vertex(sa - n, ca, {uCore, -halfQuad}), vertex(sb - n, ca, {uCore, -halfQuad})});
}
void Scene::glow(V2 p, float r, Color c) {
    mesh.glow(cam->screen(p), r * cam->scale(), c);
}
void Scene::disc(V2 p, float rx, float ry, Color c, Color edge, float angle, int n) {
    mesh.disc(cam->screen(p), rx * cam->scale(), ry * cam->scale(), c, edge, angle, n);
}
void Scene::plant(const Plant &p, bool background) {
    uint32_t seed = p.genome ? p.genome : hash(uint32_t(p.x) * 17);
    auto r = [&](uint32_t n) { return random01(seed + n * 713); };
    float t = sim->time;
    // Distant flora lags gently behind foreground camera panning for subtle parallax.
    V2 parallax = background ? (cam->centre - V2{sim->width * .5f, worldH * .5f}) * .14f : V2{};
    V2 base = background ? V2{p.x + parallax.x, sim->backgroundFloor(p.x) + 4 + parallax.y * .45f}
                         : V2{p.x, sim->substrate(p.x) + 2};
    const auto &colours = paletteAt(palette);
    Color col = colours.plants[p.type % 4];
    float alphaScale = background ? .58f : 1.f;
    if (background) {
        Color waterFog{.008f * colours.water.r, .024f * colours.water.g, .034f * colours.water.b};
        col = mix(col * (.28f + .36f * p.depth), waterFog, .42f);
    } else {
        col = mix(col, colours.animals[4], r(88) * .3f) * (.38f + .62f * p.depth);
    }
    auto tint = [&](Color c, float a) { return c.alpha(a * alphaScale); };
    float scaleH = background ? .88f : 1.f;
    float plantH = p.height * scaleH;
    float swayFreq = background ? (.22f + r(8) * .18f) : (.32f + r(8) * .3f);
    float swayAmp = background ? .032f : .045f;
    // Each colony has its own branching genome, proportions and delayed sway.
    auto bent = [&](V2 local) {
        float f = clamp(-local.y / plantH);
        float bend = std::sin(t * swayFreq + p.phase - f * 2.4f) * plantH * swayAmp +
                     sim->current(base + local).x * (background ? .3f : .5f);
        return base + local + V2{(bend + p.lean * plantH) * f * f, 0};
    };
    if (p.type == 0) {
        auto branch = [&](auto &&self, V2 root, float angle, float len, float width, int depth,
                          uint32_t gene) -> void {
            V2 previous = bent(root), tip = root;
            int steps = background ? 4 : 6;
            float curve = (random01(gene + 3) - .5f) * .65f;
            for (int k = 1; k <= steps; k++) {
                float f = k / float(steps);
                tip = root + rotate({0, -len * f}, angle + curve * f);
                V2 q = bent(tip);
                line(previous, q, width * (1 - .5f * f), tint(col, .5f));
                previous = q;
            }
            if (depth > 0) {
                int forks = 2 + (!background && random01(gene + 7) > .8f);
                for (int j = 0; j < forks; j++) {
                    float spread = (j - (forks - 1) * .5f) * (.5f + random01(gene + 11) * .6f);
                    self(self, tip, angle + curve + spread, len * (.48f + random01(gene + 17 + j) * .25f),
                         width * .6f, depth - 1, hash(gene + j * 43));
                }
            } else {
                disc(previous, 1.5f * p.width, 2.3f * p.width, tint(col, .35f), tint(col, .05f));
                if (!background && random01(gene) > .6f)
                    glow(previous, 7, col.alpha(.12f));
            }
        };
        int maxDepth = background ? 2 : (3 + int(r(9) > .5f));
        branch(branch, {0, 0}, p.lean * .35f, plantH * .44f, 3.5f * p.width, maxDepth, seed);
    } else if (p.type == 1) {
        int fronds = (background ? 2 : 2) + int(r(1) * (background ? 3 : 4));
        int segs = background ? 18 : 32;
        for (int j = 0; j < fronds; j++) {
            float h = plantH * (.4f + .6f * r(10 + j)), spread = (j - (fronds - 1) * .5f) * .13f;
            V2 previous = base, previousLeft = base, previousRight = base;
            for (int k = 1; k <= segs; k++) {
                float f = k / float(segs);
                V2 local{spread * h * f +
                             std::sin(f * 5 + p.phase + j * .8f - t * (background ? .26f : .38f)) * h * .06f * f,
                         -h * f};
                V2 q = bent(local);
                V2 tangent = norm(q - previous), normal{-tangent.y, tangent.x};
                float w = std::pow(std::max(0.f, std::sin(f * pi)), .8f) * (4 + 12 * r(30 + j)) * p.width *
                          (.8f + .2f * std::sin(f * 25 + j));
                V2 left = q + normal * w, right = q - normal * w;
                mesh.triangle(cam->screen(previousLeft), cam->screen(previousRight), cam->screen(left),
                              tint(col, .025f), tint(col, .08f), tint(col, .035f));
                mesh.triangle(cam->screen(left), cam->screen(previousRight), cam->screen(right),
                              tint(col, .035f), tint(col, .08f), tint(col, .12f));
                line(previous, q, .8f, tint(col, .52f));
                line(previousRight, right, .55f, tint(col, .25f));
                if (!background && k % 4 == 0) {
                    line(q, left, .5f, col.alpha(.17f));
                    line(q, right, .5f, col.alpha(.17f));
                }
                previous = q;
                previousLeft = left;
                previousRight = right;
            }
        }
    } else if (p.type == 2) {
        int arms = (background ? 4 : 5) + int(r(2) * (background ? 5 : 8));
        int segs = background ? 14 : 25;
        for (int j = 0; j < arms; j++) {
            float h = plantH * (.35f + .65f * r(20 + j));
            V2 previous = base;
            for (int k = 1; k <= segs; k++) {
                float f = k / float(segs), angle = (j / float(arms - 1) - .5f) * 1.5f;
                V2 local = rotate({0, -h * f}, angle) +
                           V2{std::sin(t * (background ? .45f : .65f) + p.phase - j * .5f - f * 3) * h * .09f *
                                  f * f,
                              0};
                V2 q = bent(local);
                float w = (2 + 5 * r(40 + j)) * p.width * std::pow(1 - f * .9f, .7f);
                line(previous, q, w, tint(col, .2f));
                if (!background)
                    line(previous + V2{-w * .18f, 0}, q + V2{-w * .18f, 0}, .65f, (col * 1.35f).alpha(.42f));
                previous = q;
            }
            disc(previous, 1.3f * p.width, 2.4f * p.width, tint(col * (background ? 1.1f : 1.4f), .65f),
                 tint(col, .05f));
        }
    } else {
        int stems = 1 + int(r(3) * (background ? 2 : 3));
        int segs = background ? 13 : 20;
        for (int j = 0; j < stems; j++) {
            V2 previous = base;
            float h = plantH * (.55f + .45f * r(50 + j));
            for (int k = 1; k <= segs; k++) {
                float f = k / float(segs);
                V2 q = bent(
                    {(j - (stems - 1) * .5f) * h * .18f * f + std::sin(f * 3 + p.phase) * h * .05f, -h * f});
                line(previous, q, 2.5f * p.width * (1 - f * .8f), tint(col, .5f));
                if (k > 2 && k < segs - 1)
                    for (float side : {-1.f, 1.f}) {
                        float feather = std::sin(f * pi) * h * (.14f + .11f * r(k + j * 20 + 90));
                        V2 leaf = q + V2{side * feather, -feather * (.2f + .4f * r(k + 90))};
                        line(q, leaf, 1.1f * p.width, tint(col, .46f));
                        int leaflets = background ? 3 : 5;
                        for (int z = 1; z <= leaflets; z++) {
                            V2 root = mix(q, leaf, z / float(leaflets + 1));
                            float size = feather * .24f * (1 - z / float(leaflets + 2));
                            V2 tip = root + V2{side * size, -size * .9f};
                            mesh.triangle(cam->screen(root), cam->screen(tip),
                                          cam->screen(root + V2{side * size * .65f, 3}), tint(col, .4f),
                                          tint(col, .1f), tint(col, .3f));
                        }
                    }
                previous = q;
            }
        }
    }
}
void Scene::creature(const Creature &c) {
    V2 screen = cam->screen(c.p);
    if (screen.x < -200 || screen.x > cam->width + 200 || screen.y < -250 || screen.y > cam->height + 250)
        return;
    float t = sim->time, s = creatureScale(c), phase = c.phase;
    const CreatureGroup *group = c.groupId ? sim->findGroup(c.groupId) : nullptr;
    Color col = group ? paletteSwatch(palette, group->colorSlot)
                      : paletteSwatch(palette, speciesSpec(c.species).defaultColorSlot);
    if (mode == 1)
        col = mix(Color{.1f, .38f, .66f}, Color{1, .76f, .35f}, clamp(c.density / 12));
    if (mode == 2)
        col = mix(mix(Color{.58f, .34f, 1}, Color{.16f, .95f, .71f}, c.energy), Color{1, .52f, .17f},
                  clamp(c.activity + c.fear));
    float light = .5f + .5f * c.depth;
    light *= .8f + .2f * std::sin(c.p.x * .003f - t * .12f);
    col = col * light;
    auto at = [&](V2 q, float angle) { return c.p + rotate(q * s, angle); };
    if (c.species == Species::Medusa) {
        float domeStroke = c.stroke;
        // Slight phase lag from apex to rim makes the bell pulse like soft tissue.
        float rimStroke = medusaStroke(phase - .42f).contraction * (.25f + .75f * c.swimDrive);
        float w = 34 * (1 - .38f * domeStroke), h = 26 * (1 + .3f * domeStroke);
        float a = c.angle, spin = c.bodyYaw;
        auto P = [&](V2 q) { return at(q, a); };
        float uPhase = std::fmod(phase / (2 * pi), 1.f);
        if (uPhase < 0)
            uPhase += 1;
        float driveGlow = .35f + .65f * c.swimDrive;
        Color bio = mix(col * 1.45f, paletteAt(palette).accent * light * 1.35f, .45f);
        auto bellSurface = [&](float f, float theta) {
            float ang = f * pi * .5f;
            float inv = std::max(0.f, 1 - f);
            float flare = (1 - 2.7f * rimStroke) * .11f * std::pow(inv, 2.4f);
            float r = w * (std::pow(std::max(0.f, std::cos(ang)), .88f) + flare);
            float cs = std::cos(theta), sn = std::sin(theta);
            float rimDrop = rimStroke * 6.5f * (inv * inv) * (cs * cs);
            float depthY = sn * (3.6f * (1 - .3f * rimStroke)) * inv;
            return P({cs * r, -h * std::pow(std::max(0.f, std::sin(ang)), .92f) + rimDrop + depthY});
        };
        glow(P({0, -h * .35f}), 88 * s, mix(col, bio, c.activity * .35f).alpha(.06f + .025f * c.activity));
        auto drawTentacles = [&](bool frontHalf) {
            for (size_t j = 0; j < c.filaments.size(); j++) {
                float u = c.filaments.size() > 1 ? j / float(c.filaments.size() - 1) : .5f;
                float sn = std::sin(medusaRimAngle(c, u));
                if ((sn >= 0) != frontHalf)
                    continue;
                float depthFade = frontHalf ? (.82f + .18f * sn) : (.62f + .2f * (1 + sn));
                const auto &arm = c.filaments[j];
                V2 previous = arm.position[0];
                for (size_t k = 0; k + 1 < arm.position.size(); k++)
                    for (int sub = 1; sub <= 3; sub++) {
                        float tSub = sub / 3.f;
                        auto p0 = arm.position[k ? k - 1 : k], p1 = arm.position[k], p2 = arm.position[k + 1],
                             p3 = arm.position[std::min(k + 2, arm.position.size() - 1)];
                        V2 q = (p1 * 2 + (p2 - p0) * tSub + (p0 * 2 - p1 * 5 + p2 * 4 - p3) * (tSub * tSub) +
                                (-p0 + p1 * 3 - p2 * 3 + p3) * (tSub * tSub * tSub)) *
                               .5f;
                        float f = (k + tSub) / float(arm.position.size() - 1);
                        line(previous, q, (j % 3 == 0 ? 1.45f : .62f) * s * (1 - .78f * f),
                             col.alpha((j % 3 == 0 ? .4f : .24f) * (1 - .7f * f) * depthFade));
                        if (j % 3 == 0 && k % 4 == 0 && sub == 3) {
                            float ripple = std::pow(.5f + .5f * std::sin(t * 2.4f - f * 9 + j * 1.3f + c.id), 4.f);
                            Color bead = mix(col * 1.35f, bio * 1.3f, ripple * .7f);
                            disc(q, (1.05f + .55f * ripple) * s, (1.05f + .55f * ripple) * s,
                                 bead.alpha((.3f + .42f * ripple) * (1 - f) * depthFade), col.alpha(0), 0, 8);
                        }
                        previous = q;
                    }
            }
        };
        // Rear bell margin and back-hemisphere tentacles sit behind the internals.
        auto drawRimArc = [&](bool frontHalf) {
            constexpr int steps = 18;
            float start = frontHalf ? 0.f : pi, end = frontHalf ? pi : 2 * pi;
            float rimWave = std::exp(-std::pow(uPhase - .34f, 2) / .018f) * driveGlow;
            V2 prev = bellSurface(0, start);
            for (int j = 1; j <= steps; j++) {
                float theta = mix(start, end, j / float(steps));
                float scallop = 1.1f * std::sin(theta * 14 + spin * 14);
                V2 q = bellSurface(0, theta) + rotate({0, scallop * s}, a);
                float shimmer = .5f + .5f * std::sin(theta * 2 - t * 2.1f + c.id * 1.7f);
                float glowAmt = clamp(shimmer * .55f + rimWave * .65f);
                float vis = frontHalf ? 1.f : .42f;
                Color rimCol = mix(col * 1.35f, bio * 1.3f, glowAmt * .7f);
                line(prev, q, (frontHalf ? .9f : .65f) * s, rimCol.alpha((.36f + .26f * glowAmt) * vis));
                if (j < steps) {
                    float rBead = (frontHalf ? 1.15f : .85f) * (1 + .35f * glowAmt) * s;
                    disc(q, rBead, rBead * .85f, rimCol.alpha((.45f + .38f * glowAmt) * vis), col.alpha(0), a,
                         8);
                }
                prev = q;
            }
        };
        drawRimArc(false);
        drawTentacles(false);
        // Central ruffled oral arms hanging inside the marginal tentacle curtain.
        for (int j = 0; j < 4; j++) {
            float theta = spin + j * (pi * .5f) + .75f;
            float cs = std::cos(theta), sn = std::sin(theta);
            float vis = .55f + .35f * (.5f + .5f * sn);
            float armLen = (36 + 14 * random01(c.id * 43 + j)) * (1 + .08f * domeStroke);
            V2 prev = P({cs * w * .12f, -h * .28f});
            V2 prevRuffle = prev;
            for (int k = 1; k <= 12; k++) {
                float f = k / 12.f;
                float sway = std::sin(t * 1.1f + j * 1.6f - f * 4.5f) * (2.5f + f * 6.5f) -
                             c.v.x * .06f * f * f;
                float ruffle = std::sin(f * 15 - t * 2.2f + j * 2.1f) * (2.2f * (1 - f * .65f));
                V2 mid = P({cs * w * (.12f + .06f * f) + sway, -h * .28f + f * armLen});
                V2 edge = mid + rotate({ruffle * s, 0}, a);
                line(prev, mid, (2.2f * (1 - f * .75f)) * s, col.alpha(.22f * (1 - f * .7f) * vis));
                line(prevRuffle, edge, .55f * s,
                     mix(col * 1.3f, bio, .25f).alpha(.34f * (1 - f * .75f) * vis));
                prev = mid;
                prevRuffle = edge;
            }
        }
        // Central manubrium column and 4 rotating horseshoe clover gonads inside the dome.
        float coreGlow = .25f + .45f * c.activity + .2f * (.5f + .5f * std::sin(t * 1.4f + c.id));
        Color coreCol = mix(col * 1.2f, bio, .35f + .4f * c.activity);
        disc(P({0, -h * .4f}), w * .22f * s, h * .26f * s, coreCol.alpha(.18f + .1f * coreGlow),
             col.alpha(0), a, 16);
        line(P({0, -h * .68f}), P({0, -h * .14f}), (2.4f - .6f * domeStroke) * s,
             coreCol.alpha(.22f + .14f * coreGlow));
        std::array<int, 4> gonadOrder = {0, 1, 2, 3};
        std::sort(gonadOrder.begin(), gonadOrder.end(), [&](int lhs, int rhs) {
            return std::sin(spin + lhs * (pi * .5f) + .35f) < std::sin(spin + rhs * (pi * .5f) + .35f);
        });
        for (int g : gonadOrder) {
            float theta = spin + g * (pi * .5f) + .35f;
            float cs = std::cos(theta), sn = std::sin(theta);
            float depthVis = .55f + .45f * (.5f + .5f * sn);
            float pulse = (.5f + .5f * std::sin(t * 1.7f + c.id * 2.1f + g * 1.1f)) * .4f + c.activity * .6f;
            V2 centre = {cs * w * .31f, -h * .46f + sn * 2.6f};
            float loopW = (4.2f + 2.4f * std::abs(sn)) * (1 - .28f * domeStroke);
            float loopH = (3.0f + .9f * domeStroke);
            Color gCol = mix(col * 1.25f, bio * 1.25f, .35f + .55f * pulse);
            glow(P(centre), (7.5f + 4.f * pulse) * s, gCol.alpha((.08f + .11f * pulse) * depthVis));
            // Open horseshoe filament loop (avoids solid oval "eye" silhouettes).
            V2 prev{};
            constexpr int arcSteps = 8;
            for (int k = 0; k <= arcSteps; k++) {
                float u = mix(-pi * .78f, pi * .78f, k / float(arcSteps));
                V2 pt = P({centre.x + std::sin(u) * loopW * .62f, centre.y - std::cos(u) * loopH * .75f});
                if (k > 0) {
                    float midFade = .6f + .4f * std::sin(k / float(arcSteps) * pi);
                    line(prev, pt, (1.15f + .45f * pulse) * s * midFade,
                         gCol.alpha((.32f + .36f * pulse) * midFade * depthVis));
                    line(prev, pt, (.5f + .2f * pulse) * s,
                         (bio * 1.35f).alpha((.22f + .32f * pulse) * midFade * depthVis));
                }
                prev = pt;
            }
        }
        // Sculpted translucent bell dome filled continuously over the open sub-umbrella cavity.
        V2 domeCenter = P({0, -h * .36f});
        constexpr int halfSteps = 22;
        auto drawDomeSide = [&](float theta) {
            V2 prev = bellSurface(0, theta);
            for (int j = 1; j <= halfSteps; j++) {
                float f = j / float(halfSteps);
                V2 cur = bellSurface(f, theta);
                float rimShade = .05f + .1f * (1 - f) + .04f * c.activity;
                mesh.triangle(cam->screen(domeCenter), cam->screen(prev), cam->screen(cur),
                              col.alpha(.13f + .04f * c.activity), col.alpha(rimShade), col.alpha(rimShade));
                float contourGlow = std::exp(-std::pow((1 - f) - uPhase * 2.5f, 2) / .06f) *
                                    clamp(1 - uPhase / .55f) * driveGlow;
                Color edgeCol = mix(col * 1.45f, bio * 1.4f, contourGlow * .75f);
                line(prev, cur, (.85f + .35f * contourGlow) * s, edgeCol.alpha(.6f + .32f * contourGlow));
                prev = cur;
            }
        };
        drawDomeSide(0);
        drawDomeSide(pi);
        {
            constexpr int skirtSteps = 16;
            V2 prev = bellSurface(0, 0);
            for (int j = 1; j <= skirtSteps; j++) {
                float theta = pi * (j / float(skirtSteps));
                V2 cur = bellSurface(0, theta);
                mesh.triangle(cam->screen(domeCenter), cam->screen(prev), cam->screen(cur),
                              col.alpha(.05f), col.alpha(.09f + .04f * c.activity),
                              col.alpha(.09f + .04f * c.activity));
                prev = cur;
            }
        }
        // 8 rotating 3D radial canals carrying a subtle apex-to-rim contraction wave.
        for (int j = 0; j < 8; j++) {
            float theta = spin + j * (pi * .25f);
            float sn = std::sin(theta);
            float depthVis = .45f + .55f * (.5f + .5f * sn);
            V2 prev = bellSurface(0, theta);
            for (int k = 1; k <= 14; k++) {
                float f = k / 14.f;
                V2 q = bellSurface(f, theta);
                float canalWave = std::exp(-std::pow((1 - f) - uPhase * 2.5f, 2) / .045f) *
                                  clamp(1 - uPhase / .55f) * driveGlow;
                Color ribCol = mix(col * 1.1f, bio * 1.45f, canalWave * .85f);
                line(prev, q, (.52f + .55f * canalWave) * s, ribCol.alpha((.2f + .52f * canalWave) * depthVis));
                prev = q;
            }
        }
        drawTentacles(true);
        drawRimArc(true);
    } else if (c.species == Species::Shoal) {
        float a = c.bodyPitch;
        auto P = [&](V2 q) { return at({q.x * (c.facingLeft ? -1.f : 1.f), q.y}, a); };
        float flutter = std::sin(phase * (.8f + random01(c.id) * .5f)) * (2 + random01(c.id + 1) * 2);
        if (c.feedingMemory > 0)
            glow(c.p, 22 * s, paletteAt(palette).nutrients.alpha(.1f * c.feedingExcitement));
        float aspect = .8f + random01(c.id * 31) * .5f;
        glow(c.p, 14 * s, col.alpha(.09f));
        mesh.triangle(cam->screen(P({-5, 0})), cam->screen(P({-13, flutter - 4})),
                      cam->screen(P({-12, flutter + 4})), col.alpha(.5f), col.alpha(.03f), col.alpha(.03f));
        disc(c.p, 8 * s * aspect, (2.6f + random01(c.id * 73) * 1.6f) * s, col.alpha(.65f), col.alpha(.07f),
             a, 18);
        line(P({-6, 0}), P({5, 0}), .9f * s, (col * 1.7f).alpha(.65f));
        disc(P({4, -.8f}), 1.2f * s, 1.2f * s, Color{.72f, 1, .9f, .85f}, col.alpha(.2f), a, 8);
        if (c.fear > .1f) {
            float glowStrength = clamp((c.fear - .1f) / .2f);
            glowStrength *= glowStrength * (3 - 2 * glowStrength);
            glow(c.p, 20 * s, Color{1, .63f, .26f, c.fear * .12f * glowStrength});
        }
    } else if (c.species == Species::Hunter) {
        float a = c.angle;
        float bend = clamp(c.angularVelocity / 2.4f, -1.f, 1.f);
        auto spine = [&](float x) {
            float k = x < 0 ? .015f : .007f;
            float tailFlex = x < 0 ? std::sin(phase * 1.1f + x * .18f) * (-x / 19.f) * (.45f + 1.1f * c.activity)
                                   : 0;
            return V2{x, k * bend * x * x + tailFlex};
        };
        auto B = [&](V2 q) {
            V2 c0 = spine(q.x), c1 = spine(q.x + .5f);
            V2 tang = norm(c1 - c0);
            V2 perp{-tang.y, tang.x};
            return at(c0 + perp * q.y, a);
        };
        glow(c.p, 35 * s, col.alpha(.08f + .1f * c.activity));
        for (float side : {-1.f, 1.f}) {
            // Bank wings asymmetrically into turns: inner wing tucks and sweeps
            // back slightly as a pivot rudder while the outer wing flares.
            float bank = 1 - .32f * side * bend;
            float flutter = 3 * std::sin(phase + side * .25f) * (1 - .4f * std::abs(bend));
            float span = (10 + flutter) * bank;
            float sweep = -12 - 2.5f * std::max(0.f, side * bend);
            mesh.triangle(cam->screen(B({12, 0})), cam->screen(B({sweep, side * span})),
                          cam->screen(B({-22, side * 2})), col.alpha(.35f), col.alpha(.04f), col.alpha(.2f));
            V2 prev = B({-13, side * 2});
            V2 dir = norm(B({-14, side * 2}) - B({-12, side * 2}));
            for (int k = 1; k <= 14; k++) {
                dir = rotate(dir, -bend * .055f);
                V2 perp{-dir.y, dir.x};
                float wave = std::sin(phase - k * .4f + side) * (.45f + k * .06f);
                V2 q = prev + (dir * 2.5f + perp * wave) * s;
                line(prev, q, .7f * s, col.alpha(.6f * (1 - k / 15.f)));
                prev = q;
            }
        }
        // Flexing tapered needle fuselage built along the curved spine.
        constexpr int bodySteps = 14;
        V2 prevC = B({-19, 0}), prevL = prevC, prevR = prevC;
        for (int j = 1; j <= bodySteps; j++) {
            float u = j / float(bodySteps);
            float x = mix(-19.f, 19.f, u);
            float halfW = 4.3f * std::pow(std::max(0.f, std::sin(u * pi)), .82f) * (.92f + .16f * u);
            V2 curC = B({x, 0});
            V2 curL = B({x, -halfW}), curR = B({x, halfW});
            Color core = col.alpha(.62f), edge = col.alpha(.08f);
            mesh.triangle(cam->screen(prevC), cam->screen(curC), cam->screen(curL), core, core, edge);
            mesh.triangle(cam->screen(prevC), cam->screen(curL), cam->screen(prevL), core, edge, edge);
            mesh.triangle(cam->screen(prevC), cam->screen(curR), cam->screen(curC), core, edge, core);
            mesh.triangle(cam->screen(prevC), cam->screen(prevR), cam->screen(curR), core, edge, edge);
            prevC = curC;
            prevL = curL;
            prevR = curR;
        }
        V2 prevSpine = B({-14, 0});
        for (int j = 1; j <= 10; j++) {
            V2 curSpine = B({mix(-14.f, 17.f, j / 10.f), 0});
            line(prevSpine, curSpine, 1.2f * s, (col * 1.8f).alpha(.7f));
            prevSpine = curSpine;
        }
        disc(B({10, 0}), 1.5f * s, 1.5f * s, Color{1, .91f, .6f, 1}, col.alpha(0), a, 12);
        for (int i = 0; i < 5; i++)
            disc(B({-i * 4.f, 0}), 1.2f * s, 1.2f * s, (col * 1.8f).alpha(.7f), col.alpha(.1f), a, 8);
    } else if (c.species == Species::Ribbon) {
        V2 prev = c.p;
        for (int j = 1; j < 24; j++) {
            float f = j / 23.f;
            V2 tangent = norm(c.trail[j] - c.trail[j - 1]);
            if (length(tangent) < .1f)
                tangent = rotate({-1, 0}, c.angle);
            V2 side{-tangent.y, tangent.x};
            V2 q = c.trail[j] + side * (std::sin(phase - f * 9) * 5 * s * std::sin(f * pi));
            float width = 5 * s * std::sin((f * .8f + .1f) * pi);
            line(prev, q, width, col.alpha(.3f * (1 - f * .6f)));
            line(prev, q, .8f * s, (col * 1.5f).alpha(.65f * (1 - f * .7f)));
            line(q - side * width, q + side * width, .55f * s, col.alpha(.5f * (1 - f * .6f)));
            if (j % 3 == 0)
                glow(q, 7 * s, col.alpha(.12f));
            prev = q;
        }
        disc(c.p, 3 * s, 2 * s, col.alpha(.8f), col.alpha(.1f), c.angle, 12);
    } else if (c.species == Species::Squid) {
        // Showcase Pelagic Squid: sleeker breathing conical mantle, feathered undulating rhomboid fins,
        // Shrimp-style 3D orthographic yaw projection with phase lag during large reversals,
        // reactive multi-hue chromatophore colour ripples, photophore constellations, and 10 arms.
        float a = c.angle;
        auto yawPose = [&](float lag) -> V2 {
            if (!c.squidYawTurning)
                return {1.f, 0.f};
            float ya = clamp(c.squidYaw - c.squidYawVel * lag, 0.f, pi);
            return {std::cos(ya), std::sin(ya) * c.squidTurnDir};
        };
        auto P3 = [&](V2 q, float z, V2 pose) {
            return at({q.x * pose.x + z * pose.y, q.y}, a);
        };
        auto orthoRx = [&](float len, float thick, V2 pose) {
            return std::hypot(len * pose.x, thick * pose.y) * s;
        };
        V2 midPose = yawPose(.006f);
        V2 headPose = yawPose(.032f);
        Color accent = paletteAt(palette).accent * light;
        Color flashCol = mix(Color{.92f, .98f, 1.f}, accent * 1.4f, .45f);
        float chromaAmt = c.skinPlayEnergy > .01f ? std::sin(clamp(c.skinPlayEnergy) * pi) : 0.f;
        Color chromaA = paletteSwatch(palette, c.skinPlaySlot) * light * 1.18f;
        Color chromaB = paletteSwatch(palette, (c.skinPlaySlot + 2) % 6) * light * 1.24f;
        Color base = mix(col, flashCol, c.flashEnergy * .52f);
        float hadalCoreDim = sim->biome == 2 ? .72f : 1.f;
        float girth = 1.f + c.mantleInflation;
        Color haloCol = mix(mix(base, accent, .35f), mix(chromaA, chromaB, .5f), chromaAmt * .68f);
        glow(P3({-18.f, 0.f}, 0.f, midPose), (64.f + 26.f * c.flashEnergy + 20.f * chromaAmt) * s,
             haloCol.alpha(.058f + .052f * c.flashEnergy + .046f * chromaAmt));

        auto drawFins = [&]() {
            // 1. Feathered undulating translucent lateral rhomboid fins (reversing wave + turn flare!).
            for (float side : {-1.f, 1.f}) {
                float turnSide = side * c.bodyYaw; // < 0 is the outside fin pushing water!
                float finFlare = turnSide < 0.f ? (1.f + .48f * (-turnSide)) : (1.f - .38f * turnSide);
                float waveBoost = turnSide < 0.f ? (1.f + .65f * (-turnSide)) : (1.f - .25f * turnSide);
                constexpr int fSegs = 12;
                V2 prevIn{}, prevOut{};
                for (int k = 0; k <= fSegs; k++) {
                    float u = k / float(fSegs);
                    V2 fPose = yawPose(mix(.014f, -.020f, u));
                    float x = mix(-14.f, -55.f, u);
                    float bodyW = std::pow(std::max(0.f, std::sin(clamp((1.f - u) * .88f + .06f) * pi)), .65f) *
                                  10.2f * girth;
                    float finShape = std::sin(u * pi) * (1.f - .24f * u);
                    float wave =
                        std::sin(c.finWavePhase - u * 8.2f + (side < 0 ? .5f : 0.f)) * 4.4f * finShape * waveBoost;
                    float finW =
                        finShape * 16.0f * finFlare * (1.f - .38f * std::max(0.f, -c.mantleInflation * 3.f));
                    V2 inPt = P3({x, side * (bodyW * .82f)}, 0.f, fPose);
                    V2 outPt = P3({x + wave * .45f, side * (bodyW + finW) + wave}, wave * .75f, fPose);
                    if (k > 0) {
                        float wGlow = .5f + .5f * std::sin(u * 7.2f - c.wavePhase);
                        Color chromaHue =
                            mix(chromaA, chromaB, .5f + .5f * std::sin(u * 5.8f - c.wavePhase * 1.15f));
                        Color fCol = mix(base, accent * 1.3f, wGlow * .40f + c.flashEnergy * .35f);
                        fCol = mix(fCol, chromaHue, chromaAmt * (.35f + .55f * wGlow));
                        mesh.triangle(cam->screen(prevIn), cam->screen(prevOut), cam->screen(inPt), fCol.alpha(.30f),
                                      fCol.alpha(.05f), fCol.alpha(.26f));
                        mesh.triangle(cam->screen(inPt), cam->screen(prevOut), cam->screen(outPt), fCol.alpha(.26f),
                                      fCol.alpha(.05f), fCol.alpha(.05f));
                        line(prevOut, outPt, .72f * s, fCol.alpha(.36f + .26f * wGlow + .18f * chromaAmt));
                    }
                    prevIn = inPt;
                    prevOut = outPt;
                }
            }
        };

        auto drawArms = [&]() {
            // 2. 8 muscular arms + 2 longer spatulate feeding tentacles rendered smoothly from ArmChains.
            bool inspecting = c.cephMode == CephMode::FinHover;
            for (size_t j = 0; j < c.arms.size(); j++) {
                const auto &arm = c.arms[j];
                bool tent = arm.isTentacle;
                V2 prev = arm.pos[0];
                for (int k = 0; k + 1 < ArmChain::nodes; k++)
                    for (int sub = 1; sub <= 2; sub++) {
                        float tSub = sub * .5f;
                        V2 p0 = arm.pos[size_t(k ? k - 1 : k)], p1 = arm.pos[size_t(k)],
                           p2 = arm.pos[size_t(k + 1)], p3 = arm.pos[size_t(std::min(k + 2, ArmChain::nodes - 1))];
                        V2 q = (p1 * 2 + (p2 - p0) * tSub + (p0 * 2 - p1 * 5 + p2 * 4 - p3) * (tSub * tSub) +
                                (-p0 + p1 * 3 - p2 * 3 + p3) * (tSub * tSub * tSub)) *
                               .5f;
                        float f = (k + tSub) / float(ArmChain::nodes - 1);
                        float w = (tent ? 1.48f : 2.38f) * std::pow(1.f - f * .88f, .95f) * s;
                        float pulse = std::pow(.5f + .5f * std::sin(c.wavePhase - f * 7.2f + j * .48f), 2.6f);
                        Color armChroma =
                            mix(chromaA, chromaB, .5f + .5f * std::sin(c.wavePhase - f * 6.f + j * .35f));
                        Color aCol = mix(base * .76f, accent * 1.35f, pulse * .48f + c.flashEnergy * .38f);
                        aCol = mix(aCol, armChroma, chromaAmt * (.32f + .58f * pulse));
                        line(prev, q, w, aCol.alpha((tent ? .56f : .52f) * (1.f - .38f * f)));
                        prev = q;
                    }
                if (tent) {
                    V2 tip = arm.pos[ArmChain::nodes - 1];
                    V2 dir = norm(tip - arm.pos[ArmChain::nodes - 2]);
                    float clubAng = std::atan2(dir.y, dir.x);
                    float clubPulse = inspecting ? (.5f + .5f * std::sin(sim->time * 3.8f + j * 1.5f)) : .25f;
                    Color clubCol = mix(base * 1.25f, accent * 1.48f, .55f);
                    clubCol = mix(clubCol, chromaB * 1.15f, chromaAmt * .65f);
                    disc(tip, 4.1f * s, 1.85f * s, clubCol.alpha(.78f + .16f * clubPulse), clubCol.alpha(.05f),
                         clubAng, 12);
                    glow(tip, (12.f + 5.f * clubPulse) * s,
                         clubCol.alpha(.14f + .12f * c.flashEnergy + .12f * clubPulse + .10f * chromaAmt));
                }
            }
        };

        auto drawMantle = [&]() {
            // 3. Sleeker breathing conical mantle with 3D orthographic body thickness & chromatophore waves!
            float turnSin = std::abs(midPose.y);
            Color coreGlow = mix(mix(base * 1.25f, accent * 1.38f, .45f), chromaA, chromaAmt * .55f);
            // Smooth 3D volumetric barrel fill during mid-yaw (yaw ~ 90 deg) so mantle stays rounded, never flat!
            if (turnSin > .06f) {
                float bellyR = 11.4f * girth;
                disc(P3({-17.f, 0.f}, 0.f, midPose), orthoRx(17.5f, bellyR * 1.05f, midPose), bellyR * s,
                     (base * (.42f * hadalCoreDim)).alpha(.68f * turnSin),
                     mix(base, chromaA, chromaAmt * .5f).alpha(.26f * turnSin), a, 20);
            }
            constexpr int mSegs = 14;
            V2 pL{}, pR{}, pC{};
            for (int k = 0; k <= mSegs; k++) {
                float u = k / float(mSegs);
                V2 mPose = yawPose(mix(.026f, -.020f, u));
                float x = mix(3.f, -56.f, u);
                float profile = std::sin(std::pow(u, .70f) * pi * .94f + .14f) * (1.f - .19f * u);
                float halfW = std::max(.55f, profile * 11.8f * girth);
                V2 lPt = P3({x, -halfW}, 0.f, mPose);
                V2 rPt = P3({x, halfW}, 0.f, mPose);
                V2 cPt = P3({x, 0.f}, halfW * .55f, mPose);
                float wave = std::pow(std::max(0.f, std::sin(u * 9.5f - c.wavePhase)), 2.4f);
                float darkBand = std::pow(std::max(0.f, -std::sin(u * 9.5f - c.wavePhase)), 1.9f);
                float chromaPhase = .5f + .5f * std::sin(u * 7.8f - c.wavePhase * 1.15f);
                Color chromaTint = mix(chromaA, chromaB, chromaPhase);
                float bandShade = 1.f - (.28f + .26f * chromaAmt) * darkBand;
                Color rimC = mix(base * (.90f * bandShade), accent * 1.45f, wave * .62f + c.flashEnergy * .45f);
                Color coreC = mix(base * (.34f * hadalCoreDim * bandShade), accent * 1.02f,
                                  wave * .48f + c.flashEnergy * .38f);
                rimC = mix(rimC, chromaTint * 1.16f, chromaAmt * (.28f + .68f * wave));
                coreC =
                    mix(coreC, chromaTint * (.72f * hadalCoreDim + .28f * wave), chromaAmt * (.24f + .64f * wave));
                if (k > 0) {
                    mesh.triangle(cam->screen(pL), cam->screen(pC), cam->screen(lPt), rimC.alpha(.46f),
                                  coreC.alpha(.74f), rimC.alpha(.46f));
                    mesh.triangle(cam->screen(lPt), cam->screen(pC), cam->screen(cPt), rimC.alpha(.46f),
                                  coreC.alpha(.74f), coreC.alpha(.74f));
                    mesh.triangle(cam->screen(pC), cam->screen(pR), cam->screen(cPt), coreC.alpha(.74f),
                                  rimC.alpha(.46f), coreC.alpha(.74f));
                    mesh.triangle(cam->screen(cPt), cam->screen(pR), cam->screen(rPt), coreC.alpha(.74f),
                                  rimC.alpha(.46f), rimC.alpha(.46f));
                    line(pL, lPt, 1.0f * s, rimC.alpha(.62f + .28f * wave + .12f * chromaAmt));
                    line(pR, rPt, 1.0f * s, rimC.alpha(.62f + .28f * wave + .12f * chromaAmt));
                }
                if (k >= 2 && k <= mSegs - 2 && k % 2 == 0) {
                    Color dotCol = mix(mix(Color{.94f, .99f, 1.f}, accent * 1.5f, .38f), chromaTint * 1.35f,
                                       chromaAmt * .62f);
                    float pa = (.28f + .62f * wave + .35f * c.flashEnergy + .30f * chromaAmt);
                    disc(P3({x, -halfW * .72f}, halfW * .38f, mPose), 1.32f * s, 1.32f * s,
                         dotCol.alpha(clamp(pa)), dotCol.alpha(0), 0, 8);
                    disc(P3({x, halfW * .72f}, halfW * .38f, mPose), 1.32f * s, 1.32f * s,
                         dotCol.alpha(clamp(pa)), dotCol.alpha(0), 0, 8);
                }
                pL = lPt;
                pR = rPt;
                pC = cPt;
            }
            disc(P3({-18.f, 0.f}, 0.f, midPose), orthoRx(13.5f, 5.2f * girth, midPose), 4.9f * girth * s,
                 coreGlow.alpha(.34f + .14f * chromaAmt), base.alpha(0), a, 16);
            line(P3({2.f, 0.f}, 2.f, headPose), P3({-52.f, 0.f}, 0.f, yawPose(-.020f)), .75f * s,
                 mix(coreGlow * 1.15f, Color{.92f, .98f, 1.f}, .35f).alpha(.32f + .16f * chromaAmt));
        };

        auto drawHead = [&]() {
            // 4. Head, collar & luminous tracking eyes (orthographic thickness stays rounded at 90 deg yaw!).
            float collarY = c.bodyYaw * 2.2f;
            Color collarCol = mix(base, chromaA * .88f, chromaAmt * .45f);
            disc(P3({9.f, collarY}, 1.5f, headPose), orthoRx(8.0f, 7.2f, headPose), 7.2f * s,
                 collarCol.alpha(.74f), collarCol.alpha(.18f), a + c.bodyYaw * .14f * headPose.x, 16);
            V2 gaze = length(c.gazeTarget - c.p) > 5.f ? norm(c.gazeTarget - c.p) : rotate({1.f, 0.f}, a);
            for (float side : {-1.f, 1.f}) {
                V2 eyePos = P3({10.f, collarY + side * 6.3f}, 2.4f, headPose);
                float eyeRx = orthoRx(3.45f, 2.85f, headPose);
                disc(eyePos, eyeRx, 2.95f * s, mix(accent * 1.3f, Color{.95f, .98f, 1.f}, .55f).alpha(.88f),
                     base.alpha(.18f), a, 12);
                disc(eyePos + gaze * (.95f * s), 1.78f * s, 1.78f * s, Color{.02f, .04f, .06f, .96f},
                     Color{.02f, .04f, .06f, .8f}, 0, 10);
                disc(eyePos + V2{-.75f * s, -.75f * s}, .68f * s, .68f * s, Color{.95f, .99f, 1.f, .85f},
                     Color{1, 1, 1, 0}, 0, 6);
            }
        };

        // Painter's depth order adapts during 3D yaw reversals so mantle & head overlap volumetrically!
        if (c.squidYawTurning && c.squidTurnDir < 0.f) {
            drawArms();
            drawHead();
            drawFins();
            drawMantle();
        } else {
            drawFins();
            drawArms();
            drawMantle();
            drawHead();
        }
    } else if (c.species == Species::Octopus) {
        // Showcase Benthic Octopus: soft spring-damped mantle, Predator-style adaptive camouflage +
        // deimatic startle flash, translucent scalloped interbrachial webbing, 8 tapered sucker-dotted arms,
        // and raised eye turrets with gravity-leveled horizontal-slit pupils!
        Color accent = paletteAt(palette).accent * light;
        // Keep base skin velvety and rich inside the tank's HDR range so only startle flashes & rims bloom.
        Color baseSkin = col * .62f;
        // Spontaneous playful chromatophore display: lush shifting palette colours & travelling waves!
        float playAmt = c.skinPlayEnergy > .01f ? std::sin(clamp(c.skinPlayEnergy) * pi) * (1.f - c.camoBlend * .85f)
                                                : 0.f;
        Color playColA = paletteSwatch(palette, c.skinPlaySlot) * light * .76f;
        Color playColB = paletteSwatch(palette, (c.skinPlaySlot + 2) % 5) * light * .78f;
        if (playAmt > .01f) {
            float mWave = .5f + .5f * std::sin(c.wavePhase);
            baseSkin = mix(baseSkin, mix(playColA, playColB, mWave), playAmt * .82f);
        }
        Color skin = mix(baseSkin, c.camoColor, c.camoBlend * .94f);
        Color flashCol = mix(Color{.92f, .93f, .96f}, accent * 1.38f, .48f);
        skin = mix(skin, flashCol, c.flashEnergy * .76f);
        // Deep Predator-style optical translucency when fully camouflaged onto stone or escaping behind ink!
        float alphaFade = mix(1.f, .38f, c.camoBlend * .88f);
        Color ventCol = mix(skin * 1.52f, Color{.86f, .84f, .80f} * light, .28f * (1.f - c.camoBlend * .75f));
        Color rimGlow = mix(col * 1.05f, accent * 1.25f, .38f + .45f * c.flashEnergy);
        if (playAmt > .05f)
            rimGlow = mix(rimGlow, playColB * 1.35f, playAmt * .65f);

        if (c.flashEnergy > .05f || c.camoBlend < .55f)
            glow(c.p, (54.f + 34.f * c.flashEnergy) * s,
                 mix(rimGlow, accent, .35f).alpha((.032f * (1.f - c.camoBlend * .85f) + .085f * c.flashEnergy)));

        // 1. Translucent scalloped interbrachial webbing between adjacent arm bases (blooms during ParachuteDrift!).
        float webVis = (.18f + .52f * c.webSpread) * alphaFade;
        if (c.arms.size() >= 8) {
            for (size_t j = 0; j + 1 < c.arms.size(); j++) {
                V2 a0 = c.arms[j].pos[0], a1 = c.arms[j].pos[3];
                V2 b0 = c.arms[j + 1].pos[0], b1 = c.arms[j + 1].pos[3];
                // Scallop inward slightly toward the oral crown so the membrane curves naturally between arms.
                V2 mid = mix((a1 + b1) * .5f, (a0 + b0) * .5f, .24f);
                mesh.triangle(cam->screen(a0), cam->screen(a1), cam->screen(mid), skin.alpha(webVis * .65f),
                              skin.alpha(webVis * .20f), skin.alpha(webVis * .12f));
                mesh.triangle(cam->screen(a0), cam->screen(mid), cam->screen(b0), skin.alpha(webVis * .65f),
                              skin.alpha(webVis * .12f), skin.alpha(webVis * .65f));
                mesh.triangle(cam->screen(b0), cam->screen(mid), cam->screen(b1), skin.alpha(webVis * .65f),
                              skin.alpha(webVis * .12f), skin.alpha(webVis * .20f));
                if (c.webSpread > .32f) {
                    line(a1, mid, .65f * s, rimGlow.alpha(webVis * .28f));
                    line(mid, b1, .65f * s, rimGlow.alpha(webVis * .28f));
                }
            }
        }

        // 2. 8 smoothly tapered muscular hydrostat arms with delicate whip tips, dorsal rim & suction cups!
        for (size_t j = 0; j < c.arms.size(); j++) {
            const auto &arm = c.arms[j];
            bool backArm = (j == 0 || j == 1 || j == 6 || j == 7);
            float armShade = backArm ? .76f : 1.f;
            Color aBody = skin * armShade;
            Color aRim = mix(ventCol, rimGlow, .28f) * armShade;
            // Soft rounded oral-root shoulder so thick arm bases blend seamlessly into the collar.
            disc(arm.pos[0], 3.8f * s, 3.8f * s, aBody.alpha(.82f * alphaFade), aBody.alpha(.15f * alphaFade), 0, 10);
            V2 prev = arm.pos[0];
            for (int k = 0; k + 1 < ArmChain::nodes; k++) {
                for (int sub = 1; sub <= 2; sub++) {
                    float tSub = sub * .5f;
                    V2 p0 = arm.pos[size_t(k ? k - 1 : k)], p1 = arm.pos[size_t(k)],
                       p2 = arm.pos[size_t(k + 1)], p3 = arm.pos[size_t(std::min(k + 2, ArmChain::nodes - 1))];
                    V2 q = (p1 * 2 + (p2 - p0) * tSub + (p0 * 2 - p1 * 5 + p2 * 4 - p3) * (tSub * tSub) +
                            (-p0 + p1 * 3 - p2 * 3 + p3) * (tSub * tSub * tSub)) *
                           .5f;
                    float f = (k + tSub) / float(ArmChain::nodes - 1);
                    float w = (6.6f * std::pow(1.f - f, 1.15f) + .45f) * s;
                    Color segBody = aBody;
                    if (playAmt > .02f) {
                        float armWave = .5f + .5f * std::sin(c.wavePhase - f * 6.8f + j * .45f);
                        segBody = mix(segBody, mix(playColA, playColB, armWave) * armShade, playAmt * .78f);
                    }
                    line(prev, q, w, segBody.alpha(.86f * alphaFade));
                    // Subtle lighter dorsal ridge highlight along upper arm spine.
                    V2 segDir = norm(q - prev);
                    V2 sideN{-segDir.y, segDir.x};
                    if (f < .84f)
                        line(prev + sideN * (w * .24f), q + sideN * (w * .24f), std::max(.5f * s, w * .24f),
                             aRim.alpha(.38f * alphaFade * (1.f - .75f * f)));
                    prev = q;
                }
                // Delicate paired suction-cup dots along the ventral side (especially crisp on glass/curled arms!).
                if (k >= 2 && k <= 11) {
                    float f = k / float(ArmChain::nodes - 1);
                    V2 pt = arm.pos[size_t(k)];
                    V2 segDir = norm(arm.pos[size_t(k + 1)] - arm.pos[size_t(k - 1)]);
                    V2 ventDir{-segDir.y, segDir.x};
                    if (arm.role == ArmRole::AnchorStep && dot(ventDir, arm.anchorNormal) > 0.f)
                        ventDir *= -1.f;
                    else if (arm.curlBias < 0.f)
                        ventDir *= -1.f;
                    float cupR = (1.75f * (1.f - .68f * f)) * s;
                    float cupAlpha = (arm.role == ArmRole::AnchorStep && c.cephMode == CephMode::GlassClimb ? .82f : .54f) *
                                     alphaFade * (1.f - c.camoBlend * .5f);
                    disc(pt + ventDir * (2.6f * (1.f - .58f * f) * s), cupR, cupR * .85f,
                         aRim.alpha(cupAlpha), aRim.alpha(0), 0, 8);
                }
            }
        }

        // 3. Soft spring-damped deformable pear-shaped bulbous mantle + unified 3/4 head-yaw turning!
        float yaw = clamp(c.bodyYaw, -.85f, .85f);
        float absYaw = std::abs(yaw);
        float mAng = c.mantleAngle;
        float headAng = std::remainder(c.angle + std::remainder(mAng - c.angle, 2 * pi) * .42f, 2 * pi);
        float mStretch = 1.f - c.mantleSquash * .55f - c.mantleInflation * .32f;
        float mWidth = 1.f + c.mantleSquash * .48f + c.mantleInflation * .52f;
        // As the head turns in 3/4 yaw, the bulbous mantle sac shifts subtly behind the trailing cheek
        // so the entire head + brow + mantle turns together as one solid 3D volume (never eyes sliding!).
        float mantleYawOff = -yaw * 5.5f;
        float mantleTilt = mAng - yaw * .15f;
        V2 mantleNeck = c.p + rotate({14.f * mStretch * s, mantleYawOff * .42f * s}, mAng);
        V2 mantleBulb = c.p + rotate({27.f * mStretch * s, mantleYawOff * s}, mAng);
        // Subtle pear sac: narrower tapered neck into a wider rounded bulbous crown.
        disc(mantleNeck, 17.f * mStretch * s, 13.5f * mWidth * s, skin.alpha(.86f * alphaFade),
             skin.alpha(.18f * alphaFade), mantleTilt, 20);
        disc(mantleBulb, 20.5f * mStretch * s, 17.5f * mWidth * s, (skin * 1.06f).alpha(.88f * alphaFade),
             (rimGlow * .65f).alpha(.26f * alphaFade), mantleTilt, 24);
        // Delicate translucent bioluminescent rim crest on the crown.
        disc(c.p + rotate({32.f * mStretch * s, mantleYawOff * 1.15f * s}, mAng), 13.f * mStretch * s,
             12.f * mWidth * s, (skin * 1.18f).alpha(.46f * alphaFade), rimGlow.alpha(.05f * alphaFade),
             mantleTilt, 18);
        // Subtle mottled dermal chromatophore papillae texture + deimatic startle ocelli!
        for (int m = 0; m < 7; m++) {
            float mu = (m / 6.f - .5f) * 2.f;
            V2 spotPos = mantleBulb + rotate({(mu * 11.f + std::sin(m * 2.3f) * 3.5f) * mStretch * s,
                                              (std::cos(m * 3.7f) * 9.5f - yaw * 2.2f) * mWidth * s},
                                             mantleTilt);
            float sr = (2.6f + random01(c.id * 53u + uint32_t(m)) * 2.6f) * s;
            float spotWave = .5f + .5f * std::sin(c.wavePhase * 1.4f + m * 1.1f);
            Color spotCol = c.flashEnergy > .18f ? accent * 1.45f
                            : playAmt > .12f     ? mix(playColA * 1.35f, playColB * 1.5f, spotWave)
                                                 : mix(skin * .45f, c.camoColor * 1.55f, .40f + .60f * c.camoBlend);
            disc(spotPos, sr, sr * .78f,
                 spotCol.alpha((.44f + .44f * c.camoBlend + .48f * c.flashEnergy + .42f * playAmt) * alphaFade),
                 spotCol.alpha(0), mantleTilt, 10);
        }
        // Visible respiratory siphon funnel tube tucked on the trailing flank of the neck collar.
        float siphonSide = yaw >= 0.f ? -1.f : 1.f;
        disc(c.p + rotate({13.f * s, siphonSide * (11.f * mWidth) * s}, headAng), 4.6f * s, 2.6f * s,
             (skin * .78f).alpha(.72f * alphaFade), skin.alpha(0), headAng + siphonSide * .55f, 10);

        // 4. Unified brow ridge & rigidly mounted 3/4 recessed eye turrets with horizontal slit pupils!
        V2 headPivot = c.p + rotate({5.5f * s, yaw * 1.5f * s}, headAng);
        disc(headPivot, 12.2f * s, 10.6f * s, (skin * 1.04f).alpha(.88f * alphaFade),
             skin.alpha(.14f * alphaFade), headAng, 18);
        V2 gaze = length(c.gazeTarget - c.p) > 8.f ? norm(c.gazeTarget - c.p) : V2{c.facingLeft ? -1.f : 1.f, 0.f};
        // Draw far eye first (tucked slightly into brow edge), near eye second on the leading brow.
        float farSide = yaw >= 0.f ? -1.f : 1.f;
        std::array<float, 2> eyeOrder = {farSide, -farSide};
        for (float side : eyeOrder) {
            bool isFar = (side == farSide);
            float persp = isFar ? mix(1.f, .70f, absYaw) : mix(1.f, 1.05f, absYaw);
            // Mounted rigidly to headPivot's brow ridges so eyes move WITH the head, never sliding across it.
            float latOff = side * 7.8f * (isFar ? mix(1.f, .64f, absYaw) : 1.f) + yaw * 1.3f;
            float fwdOff = isFar ? (5.2f + absYaw * 1.2f) : (3.6f - absYaw * .6f);
            V2 turret = headPivot + rotate({fwdOff * s, latOff * s}, headAng);
            float eyeVis = mix(.92f, .42f, c.camoBlend * .78f) * (isFar ? mix(1.f, .74f, absYaw) : 1.f);
            // Sculpted fleshy upper brow & recessed orbital shadow socket.
            disc(turret + rotate({1.3f * s, 0.f}, headAng), 4.6f * persp * s, 3.9f * persp * s,
                 (skin * .62f).alpha(.78f * alphaFade * eyeVis), skin.alpha(0), headAng, 12);
            disc(turret, 4.0f * persp * s, 3.4f * persp * s, (skin * 1.02f).alpha(.88f * alphaFade),
                 (skin * .5f).alpha(.25f * alphaFade), headAng, 12);
            // Muted translucent bronze-umber iris harmonizing with skin tone.
            Color iris = mix(skin * .96f, Color{.64f, .52f, .36f} * light, .42f * (1.f - c.camoBlend * .5f));
            disc(turret, 2.45f * persp * s, 1.95f * persp * s, iris.alpha(.90f * eyeVis),
                 (skin * .32f).alpha(.55f * eyeVis), 0.f, 12);
            // Recessed dark eyelid crease along upper rim of the iris.
            V2 lidL = turret + V2{-2.2f * persp * s, -1.2f * persp * s};
            V2 lidR = turret + V2{2.2f * persp * s, -1.2f * persp * s};
            line(lidL, lidR, .92f * persp * s, (skin * .38f).alpha(.76f * eyeVis));
            // Gravity-leveled dark horizontal rectangular slit pupil (angle = 0 always!).
            V2 pOff = gaze * (.55f * persp * s);
            V2 slitL = turret + pOff + V2{-1.65f * persp * s, 0.f};
            V2 slitR = turret + pOff + V2{1.65f * persp * s, 0.f};
            line(slitL, slitR, 1.0f * persp * s, Color{.012f, .020f, .030f, .96f * eyeVis});
            // Subtle tiny wet cornea catchlight.
            disc(turret + V2{-.7f * persp * s, -.7f * persp * s}, .44f * persp * s, .44f * persp * s,
                 Color{.95f, .96f, .92f, .52f * eyeVis}, Color{1, 1, 1, 0}, 0, 6);
        }
    } else {
        float a = c.bodyPitch, cs = std::cos(a), sn = std::sin(a);
        auto yaw = [&](float lag) {
            float angle = clamp(c.bodyYaw - c.yawVelocity * lag, 0, pi);
            return V2{std::cos(angle), std::sin(angle)};
        };
        // Orthographic yaw projection includes lateral thickness. A front view
        // retains a rounded shell and separated appendages, rather than a flat
        // sprite collapsing to a line at the halfway point.
        auto P = [&](V2 q, float z, V2 pose) {
            float x = q.x * pose.x + z * pose.y;
            return c.p + V2{x * cs - q.y * sn, x * sn + q.y * cs} * s;
        };
        auto radius = [&](float length, float thickness, V2 pose) {
            return std::hypot(length * pose.x, thickness * pose.y) * s;
        };
        V2 head = yaw(-.008f), tailPose = yaw(.04f), feelers = yaw(.015f);
        float flex = c.activity * .65f;
        Color shell = mix(col, Color{.58f, .74f, .72f}, .18f) * (.9f + .1f * std::abs(head.x));
        std::array<float, 2> sides = head.x >= 0 ? std::array<float, 2>{-1, 1} : std::array<float, 2>{1, -1};
        glow(c.p, 24 * s, col.alpha(.04f));
        // Tail and legs sit behind the translucent shell. Tail yaw follows the
        // head, with a small curl that accompanies the turn's braking stroke.
        V2 tailLocal{-19, 7 + flex * 13};
        V2 tail = P(tailLocal, 0, tailPose), tailRoot = P({-15, 5 + flex * 8}, 0, tailPose);
        for (int j = 0; j < 5; j++) {
            float spread = (j - 2) * 2.8f;
            V2 local = tailLocal + rotate({-(7 + std::sin(j * pi / 4) * 3), spread * .65f}, -flex);
            V2 tip = P(local, spread, tailPose);
            mesh.triangle(cam->screen(tailRoot), cam->screen(tip), cam->screen(tail), col.alpha(.32f),
                          col.alpha(.04f), col.alpha(.12f));
            line(tail, tip, .5f * s, col.alpha(.42f));
        }
        for (int j = 0; j < 5; j++) {
            float f = j / 5.f;
            V2 pose = yaw(.01f + f * .03f);
            V2 local{-j * 3.f, 1 + f * f * (5 + flex * 13)};
            for (float side : sides) {
                float kick = std::sin(phase * 2 - j * .9f + side) * 2;
                float visibility = .65f + .25f * side * pose.x;
                V2 root = P(local, side * 2, pose);
                V2 knee = P(local + V2{-2 + kick, 4 - f}, side * (5 - f), pose);
                V2 tip = P(local + V2{-6 + kick, 7 - f * 2}, side * (7 - f * 2), pose);
                line(root, knee, .6f * s, col.alpha(.5f * visibility));
                line(knee, tip, .5f * s, col.alpha(.25f * visibility));
            }
        }
        // Draw from tail to head so the frontal carapace covers the abdomen
        // naturally as the shrimp turns toward the viewer.
        V2 previous = tailRoot;
        for (int j = 5; j >= 0; j--) {
            float f = j / 5.f;
            V2 pose = yaw(.008f + f * .025f);
            V2 q = P({-j * 3.f, 1 + f * f * (5 + flex * 13)}, 0, pose);
            float angle = a - pose.x * (.25f * f + flex * f);
            disc(q, radius(4 - f * 1.4f, 2.7f - f * 1.1f, pose), (4 - f * 1.9f) * s, col.alpha(.19f),
                 (shell * 1.3f).alpha(.36f), angle, 16);
            line(previous, q, .6f * s, (col * 1.5f).alpha(.5f));
            previous = q;
        }
        // Forward-facing feeding legs (chelipeds and maxillipeds) tucked beneath
        // the thorax, flexing more briskly while grazing than while cruising.
        auto feedingLegs = [&](float side) {
            float visibility = .6f + .3f * side * head.x;
            float tuck = c.swimming ? 1.f : 0.f;
            constexpr std::array<std::array<float, 9>, 3> layout = {{
                {2.0f, 3.2f, 2.3f, 6.8f, 7.3f, 4.4f, 12.6f, 5.6f, 2.7f},
                {4.8f, 3.0f, 2.1f, 9.6f, 6.4f, 3.6f, 14.8f, 4.3f, 2.1f},
                {7.6f, 2.3f, 1.7f, 11.6f, 4.6f, 2.7f, 15.6f, 2.6f, 1.5f},
            }};
            for (int j = 0; j < 3; j++) {
                const auto &leg = layout[j];
                float pick =
                    std::sin(phase * (c.swimming ? 1.2f : 2.6f) + j * 1.4f + side) * (c.swimming ? .6f : 1.35f);
                V2 root = P({leg[0], leg[1]}, side * leg[2], head);
                V2 knee = P({leg[3] + pick * .45f, leg[4] - tuck * (1.45f - j * .2f)}, side * leg[5], head);
                V2 tip = P({leg[6] + pick, leg[7] - tuck * (1.5f - j * .25f) + pick * (.35f - j * .25f)},
                           side * leg[8], head);
                line(root, knee, .64f * s, col.alpha(.56f * visibility));
                line(knee, tip, .5f * s, (shell * 1.25f).alpha(.5f * visibility));
            }
        };
        constexpr std::array<std::array<float, 4>, 6> carapace = {{
            {-1.4f, -3.4f, 4.2f, 3.7f},
            {1.8f, -4.6f, 4.7f, 4.5f},
            {5.6f, -4.7f, 4.1f, 4.3f},
            {9.0f, -4.2f, 3.0f, 3.3f},
            {11.5f, -3.4f, 1.6f, 2.0f},
            {13.4f, -2.8f, .1f, .7f},
        }};
        auto carapaceHalf = [&](float side) {
            float visibility = .72f + .22f * side * head.x;
            for (size_t i = 0; i + 1 < carapace.size(); i++) {
                const auto &c0 = carapace[i], &c1 = carapace[i + 1];
                float rear0 = i == 0 ? .55f : 1.f;
                float topX0 = i == 0 ? c0[0] - .7f : c0[0];
                float botX0 = i == 0 ? c0[0] + .9f : c0[0];
                Color tCol0 = (shell * 1.28f).alpha(.22f * visibility * rear0);
                Color tCol1 = (shell * 1.28f).alpha(.22f * visibility);
                Color mCol0 = col.alpha(.075f * visibility * rear0);
                Color mCol1 = col.alpha(.075f * visibility);
                Color bCol0 = (shell * 1.15f).alpha(.17f * visibility * rear0);
                Color bCol1 = (shell * 1.15f).alpha(.17f * visibility);
                V2 t0 = cam->screen(P({topX0, c0[1]}, 0, head));
                V2 t1 = cam->screen(P({c1[0], c1[1]}, 0, head));
                V2 m0 = cam->screen(P({c0[0], (c0[1] + c0[2]) * .5f}, side * c0[3], head));
                V2 m1 = cam->screen(P({c1[0], (c1[1] + c1[2]) * .5f}, side * c1[3], head));
                V2 b0 = cam->screen(P({botX0, c0[2]}, side * (c0[3] * .55f), head));
                V2 b1 = cam->screen(P({c1[0], c1[2]}, side * (c1[3] * .55f), head));
                mesh.triangle(t0, t1, m0, tCol0, tCol1, mCol0);
                mesh.triangle(t1, m1, m0, tCol1, mCol1, mCol0);
                mesh.triangle(m0, m1, b0, mCol0, mCol1, bCol0);
                mesh.triangle(m1, b1, b0, mCol1, bCol1, bCol0);
                line(P({botX0, c0[2]}, side * (c0[3] * .55f), head),
                     P({c1[0], c1[2]}, side * (c1[3] * .55f), head), .45f * s,
                     (shell * 1.1f).alpha(.24f * visibility));
            }
        };
        feedingLegs(sides[0]);
        carapaceHalf(sides[0]);
        // Translucent internal organ mass visible inside the glass carapace.
        Color organ = mix(shell, paletteAt(palette).nutrients * light, .38f);
        disc(P({2.6f, -1.0f}, 0, head), radius(4.4f, 2.5f, head), 2.5f * s, organ.alpha(.28f), organ.alpha(0), a,
             16);
        disc(P({5.8f, -1.3f}, 0, head), radius(2.2f, 1.5f, head), 1.4f * s, (organ * 1.18f).alpha(.22f),
             col.alpha(0), a, 12);
        carapaceHalf(sides[1]);
        feedingLegs(sides[1]);
        // Crisp dorsal carapace ridge and upturned translucent rostrum blade.
        for (size_t i = 0; i + 1 < carapace.size(); i++) {
            float x0 = i == 0 ? carapace[i][0] - .7f : carapace[i][0];
            line(P({x0, carapace[i][1]}, 0, head), P({carapace[i + 1][0], carapace[i + 1][1]}, 0, head),
                 .65f * s, (shell * 1.45f).alpha(.48f));
        }
        V2 brow = P({9.0f, -4.2f}, 0, head), rostrumMid = P({14.8f, -4.0f}, 0, head),
           rostrumTip = P({20.5f, -4.7f}, 0, head), snoutBase = P({12.4f, -2.5f}, 0, head);
        mesh.triangle(cam->screen(brow), cam->screen(rostrumTip), cam->screen(snoutBase),
                      (shell * 1.25f).alpha(.34f), col.alpha(.06f), col.alpha(.2f));
        line(brow, rostrumMid, .65f * s, (shell * 1.45f).alpha(.65f));
        line(rostrumMid, rostrumTip, .5f * s, (shell * 1.35f).alpha(.55f));
        for (float side : sides) {
            float visibility = .7f + .25f * side * head.x;
            // Small antennal scale flanking the snout below the eye.
            V2 scaleRoot = P({11.4f, -.4f}, side * 1.8f, head);
            V2 scaleTip = P({16.0f, -.2f}, side * 2.8f, head);
            V2 scaleBot = P({12.8f, .9f}, side * 2.2f, head);
            mesh.triangle(cam->screen(scaleRoot), cam->screen(scaleTip), cam->screen(scaleBot),
                          col.alpha(.28f * visibility), col.alpha(.05f * visibility),
                          col.alpha(.18f * visibility));
            // Stalked compound eye set in the orbital notch below the rostrum.
            V2 eye = P({12.5f, -2.3f}, side * 3.3f, head);
            line(P({9.6f, -1.9f}, side * 1.7f, head), eye, .75f * s, col.alpha(.58f * visibility));
            disc(eye, 1.55f * s, 1.45f * s, Color{.68f, .96f, .9f, .78f * visibility}, col.alpha(.06f), a, 12);
            disc(eye, .95f * s, .9f * s, Color{.03f, .06f, .08f, .92f * visibility},
                 Color{.08f, .14f, .16f, .65f * visibility}, a, 10);
            disc(P({12.9f, -2.65f}, side * 3.4f, head), .42f * s, .42f * s,
                 Color{.88f, 1, .96f, .95f * visibility}, col.alpha(0), a, 8);
            // Short, delicate upper antennules fanning slightly upward.
            V2 antLast = P({12.8f, -1.2f}, side * 1.8f, feelers);
            for (int k = 1; k <= 6; k++) {
                float f = k / 6.f;
                float flickWave = std::sin(phase * .9f - f * 2.4f + side * .5f) * f * 1.1f;
                V2 q = P({12.8f + f * 11.5f, -1.2f - f * 3.6f + flickWave}, side * (1.8f + f * f * 4.5f),
                         feelers);
                line(antLast, q, .38f * s, (shell * 1.2f).alpha(.52f * (1 - f * .75f) * visibility));
                antLast = q;
            }
            // Long sweeping antennae rooted cleanly below the eye.
            V2 last = P({12.4f, -.1f}, side * 2.5f, feelers);
            for (int k = 1; k <= 13; k++) {
                float f = k / 13.f;
                float wave = std::sin(phase * .4f - f * 1.8f + side * .45f) * f * 1.8f;
                V2 q = P({12.4f + f * 27, -.1f - f * 2.2f + f * f * 1.6f + wave},
                         side * (2.5f + f * f * 12.5f), feelers);
                line(last, q, .52f * s, col.alpha(.54f * (1 - f * .8f) * visibility));
                last = q;
            }
        }
    }
}
void Scene::backgroundTerrain() {
    // A darker rocky shelf using the same procedural substrate material as the
    // foreground floor, recessed in depth and shifted gently with parallax.
    V2 parallax = (cam->centre - V2{sim->width * .5f, worldH * .5f}) * .14f;
    float step = clamp(7 / cam->scale(), 2.f, 12.f);
    float left = std::floor((cam->world({-24, 0}).x - parallax.x) / step) * step;
    float right = cam->world({float(cam->width) + 24, 0}).x - parallax.x;
    float bottom = std::max(worldH + 240, cam->world({0, float(cam->height)}).y + 24);
    Color base = sim->biome == 2 ? Color{.0035f, .0048f, .0068f} * .48f
                                 : mix(Color{.006f, .009f, .011f}, paletteAt(palette).plants[0] * .025f, .35f) * .42f;
    auto surfaceVertex = [&](V2 worldPos, V2 texCoord, float depth, Color colour) {
        V2 screen = cam->screen(worldPos);
        // Offset world-space UVs so the background stone pattern is distinct
        // from the foreground floor, and start deeper so bright rim highlights stay muted.
        return Vertex{screen.x, screen.y, texCoord.x + 731.f, texCoord.y + 193.f,
                      colour.r, colour.g, colour.b, -1 - std::max(0.f, depth + 16.f)};
    };
    for (float x = left; x < right; x += step) {
        float ya = sim->backgroundFloor(x), yb = sim->backgroundFloor(x + step);
        V2 pa{x + parallax.x, ya + parallax.y * .45f};
        V2 pb{x + step + parallax.x, yb + parallax.y * .45f};
        Vertex topLeft = surfaceVertex(pa, {x, ya}, 0, base),
               topRight = surfaceVertex(pb, {x + step, yb}, 0, base);
        Vertex bottomLeft = surfaceVertex({pa.x, bottom}, {x, bottom}, bottom - pa.y, base),
               bottomRight = surfaceVertex({pb.x, bottom}, {x + step, bottom}, bottom - pb.y, base);
        mesh.vertices.insert(mesh.vertices.end(),
                             {topLeft, topRight, bottomLeft, bottomLeft, topRight, bottomRight});
    }
    int first = int(std::floor(left / 24)), last = int(std::ceil(right / 24));
    for (int i = first; i <= last; i++) {
        uint32_t seed = hash(uint32_t(i) * 1093 + sim->seed * 47);
        float x = (i + random01(seed)) * 24, y = sim->backgroundFloor(x);
        float w = 2 + random01(seed + 1) * 5, h = 1 + random01(seed + 2) * 3;
        Color stone = base * (.7f + random01(seed + 3) * .5f);
        V2 o{parallax.x, parallax.y * .45f};
        auto a = surfaceVertex({x - w + o.x, y + 2 + o.y}, {x - w, y + 2}, 4, stone),
             b = surfaceVertex({x - w * .35f + o.x, y - h + o.y}, {x - w * .35f, y - h}, 0, stone * 1.05f);
        auto c = surfaceVertex({x + w * .55f + o.x, y - h * .65f + o.y}, {x + w * .55f, y - h * .65f}, 0,
                               stone),
             d = surfaceVertex({x + w + o.x, y + 2 + o.y}, {x + w, y + 2}, 4, stone * .8f);
        mesh.vertices.insert(mesh.vertices.end(), {a, b, c, a, c, d});
    }
}
void Scene::terrain() {
    // A continuous crust follows the same surface used by roots and collision.
    // Extend beyond the simulation bounds to cover wide displays and camera pans.
    float step = clamp(5 / cam->scale(), 1.25f, 10);
    float left = std::floor(cam->world({-16, 0}).x / step) * step;
    float right = cam->world({float(cam->width) + 16, 0}).x;
    float bottom = std::max(worldH + 240, cam->world({0, float(cam->height)}).y + 16);
    Color base = sim->biome == 2 ? Color{.0045f, .0060f, .0085f}
                                 : mix(Color{.006f, .009f, .011f}, paletteAt(palette).plants[0] * .025f, .35f);
    auto surfaceVertex = [&](V2 p, float depth, Color colour) {
        V2 screen = cam->screen(p);
        // Negative alpha identifies the procedural substrate material. UV is a
        // world-space coordinate, so texture remains fixed during zoom and pan.
        return Vertex{screen.x, screen.y, p.x, p.y, colour.r, colour.g, colour.b, -1 - std::max(0.f, depth)};
    };
    for (float x = left; x < right; x += step) {
        float a = sim->substrate(x), b = sim->substrate(x + step);
        Vertex topLeft = surfaceVertex({x, a}, 0, base), topRight = surfaceVertex({x + step, b}, 0, base);
        Vertex bottomLeft = surfaceVertex({x, bottom}, bottom - a, base),
               bottomRight = surfaceVertex({x + step, bottom}, bottom - b, base);
        mesh.vertices.insert(mesh.vertices.end(),
                             {topLeft, topRight, bottomLeft, bottomLeft, topRight, bottomRight});
    }
    // Sparse angular chips (larger rugged crags in The Sulphur Spires) break up the contour.
    float chipStep = sim->biome == 2 ? 22.f : 18.f;
    int first = int(std::floor(left / chipStep)), last = int(std::ceil(right / chipStep));
    for (int i = first; i <= last; i++) {
        uint32_t seed = hash(uint32_t(i) * 977 + sim->seed * 31);
        float x = (i + random01(seed)) * chipStep, y = sim->substrate(x);
        float scaleCrag = sim->biome == 2 ? 2.6f : 1.f;
        float width = (2 + random01(seed + 1) * 6) * scaleCrag;
        float height = (1 + random01(seed + 2) * 4) * scaleCrag;
        Color stone = base * (.75f + random01(seed + 3) * .65f);
        auto a = surfaceVertex({x - width, y + 3 * scaleCrag}, 3 * scaleCrag, stone),
             b = surfaceVertex({x - width * .35f, y - height}, 0, stone * 1.1f);
        auto c = surfaceVertex({x + width * .55f, y - height * .65f}, 0, stone),
             d = surfaceVertex({x + width, y + 3 * scaleCrag}, 3 * scaleCrag, stone * .8f);
        mesh.vertices.insert(mesh.vertices.end(), {a, b, c, a, c, d});
    }
    // Contact shadows and micro-vents belong only to The Luminous Deep.
    if (sim->biome == 0) {
        for (const auto &plant : sim->plants) {
            V2 root{plant.x, sim->substrate(plant.x) + 2};
            disc(root, 5 + plant.width * 5, 2.5f, Color{.0003f, .001f, .0015f, .6f},
                 Color{.0003f, .001f, .0015f, 0}, 0, 16);
        }
        for (int j = 0; j < 4; j++) {
            float x = (1048 + j * 6.f) * sim->width / worldW, ground = sim->substrate(x);
            line({x, ground}, {x + 2, ground - 18 - j * 4.f}, 4, Color{.025f, .028f, .026f, .9f});
            glow({x + 2, ground - 18 - j * 4.f}, 12, Color{1, .4f, .12f, .08f});
        }
    }
}
void Scene::iceCeiling(bool background) {
    // Sculpted Antarctic overhanging ice sheet ceiling with backlit sunlit fissures.
    V2 parallax = background ? (cam->centre - V2{sim->width * .5f, worldH * .5f}) * .14f : V2{};
    float step = clamp((background ? 8.f : 5.f) / cam->scale(), 2.f, 12.f);
    float left = std::floor((cam->world({-24, 0}).x - parallax.x) / step) * step;
    float right = cam->world({float(cam->width) + 24, 0}).x - parallax.x;
    float top = std::min(-80.f, cam->world({0, -24}).y - parallax.y * .45f);
    Color tintCol = background ? Color{.36f, .48f, .72f} : Color{1.f, 1.f, 1.f};
    auto iceVertex = [&](V2 worldPos, V2 texCoord, float edgeDist, Color col) {
        V2 sc = cam->screen(worldPos);
        float uvOffX = background ? 613.f : 0.f;
        float uvOffY = background ? 271.f : 0.f;
        return Vertex{sc.x, sc.y, texCoord.x + uvOffX, texCoord.y + uvOffY,
                      col.r, col.g, col.b, -100.f - clamp(edgeDist, 0.f, 95.f)};
    };
    for (float x = left; x < right; x += step) {
        float ya = background ? sim->backgroundIceCeiling(x) : sim->iceCeiling(x);
        float yb = background ? sim->backgroundIceCeiling(x + step) : sim->iceCeiling(x + step);
        V2 pa{x + parallax.x, ya + parallax.y * .45f};
        V2 pb{x + step + parallax.x, yb + parallax.y * .45f};
        V2 ta{pa.x, top + parallax.y * .45f};
        V2 tb{pb.x, top + parallax.y * .45f};
        float dA = std::max(0.f, pa.y - ta.y) * .45f;
        float dB = std::max(0.f, pb.y - tb.y) * .45f;
        Vertex vTopL = iceVertex(ta, {x, top}, dA, tintCol);
        Vertex vTopR = iceVertex(tb, {x + step, top}, dB, tintCol);
        Vertex vBotL = iceVertex(pa, {x, ya}, 0.f, tintCol);
        Vertex vBotR = iceVertex(pb, {x + step, yb}, 0.f, tintCol);
        mesh.vertices.insert(mesh.vertices.end(), {vTopL, vTopR, vBotL, vBotL, vTopR, vBotR});
    }
    // Glistening backlit turquoise halos beneath sunlit polynya openings (seamless continuous ice sheet).
    if (!background) {
        for (int i = 0; i < 3; i++) {
            float px = sim->polynyaX[size_t(i)] * sim->width;
            float py = sim->iceCeiling(px);
            float rad = (i == 1 ? 290.f : 210.f);
            glow({px, py + 14.f}, rad, Color{.09f, .58f, .80f, .20f});
            glow({px, py + 4.f}, rad * .46f, Color{.42f, .94f, 1.f, .26f});
        }
    }
}
void Scene::chimney(const Chimney &ch) {
    // 3D raymarched fractal volcanic massif: emit a single world-space bounding quad covering
    // the right-side hydrothermal towers, foreground spurs, and recessed rear ridges.
    if (ch.background)
        return;
    float x0 = std::max(0.f, ch.base.x - 335.f);
    float x1 = sim->width + 16.f;
    float y0 = std::max(0.f, worldH - ch.height - 65.f);
    float y1 = worldH + 10.f;
    V2 tl = cam->screen({x0, y0});
    V2 tr = cam->screen({x1, y0});
    V2 bl = cam->screen({x0, y1});
    V2 br = cam->screen({x1, y1});
    float code = -250.f;
    Vertex a{tl.x, tl.y, x0, y0, 1.f, 1.f, 1.f, code};
    Vertex b{tr.x, tr.y, x1, y0, 1.f, 1.f, 1.f, code};
    Vertex c{bl.x, bl.y, x0, y1, 1.f, 1.f, 1.f, code};
    Vertex d{br.x, br.y, x1, y1, 1.f, 1.f, 1.f, code};
    mesh.vertices.insert(mesh.vertices.end(), {a, b, c, c, b, d});
}
void Scene::grottoLayer(bool background) {
    // Full-habitat quad dispatched to world.frag's 3D raymarched rocky sea-cave cavern
    // (code -500 = distant recessed twin-arch backdrop, code -505 = foreground interactive rocks & nooks).
    V2 tl = cam->screen({0.f, 0.f});
    V2 tr = cam->screen({sim->width, 0.f});
    V2 bl = cam->screen({0.f, worldH});
    V2 br = cam->screen({sim->width, worldH});
    float code = background ? -500.f : -505.f;
    Vertex a{tl.x, tl.y, 0.f, 0.f, 1.f, 1.f, 1.f, code};
    Vertex b{tr.x, tr.y, sim->width, 0.f, 1.f, 1.f, 1.f, code};
    Vertex c{bl.x, bl.y, 0.f, worldH, 1.f, 1.f, 1.f, code};
    Vertex d{br.x, br.y, sim->width, worldH, 1.f, 1.f, 1.f, code};
    mesh.vertices.insert(mesh.vertices.end(), {a, b, c, c, b, d});
}
void Scene::smokePlume(float opacity) {
    // Full-world quad invoking world.frag::smokePlume() over the live GPU fluid field.
    V2 tl = cam->screen({0.f, 0.f});
    V2 tr = cam->screen({sim->width, 0.f});
    V2 bl = cam->screen({0.f, worldH});
    V2 br = cam->screen({sim->width, worldH});
    float code = -300.f - clamp(opacity, 0.f, 1.f) * 10.f;
    Vertex a{tl.x, tl.y, 0.f, 0.f, 1.f, 1.f, 1.f, code};
    Vertex b{tr.x, tr.y, sim->width, 0.f, 1.f, 1.f, 1.f, code};
    Vertex c{bl.x, bl.y, 0.f, worldH, 1.f, 1.f, 1.f, code};
    Vertex d{br.x, br.y, sim->width, worldH, 1.f, 1.f, 1.f, code};
    mesh.vertices.insert(mesh.vertices.end(), {a, b, c, c, b, d});
}
void Scene::inkCloud(const InkCloud &cloud) {
    float ageNorm = clamp(cloud.age / std::max(.1f, cloud.duration));
    for (const auto &pf : cloud.puffs) {
        float r = pf.radius * 1.75f;
        V2 tl = cam->screen(pf.p + V2{-r, -r});
        V2 tr = cam->screen(pf.p + V2{r, -r});
        V2 bl = cam->screen(pf.p + V2{-r, r});
        V2 br = cam->screen(pf.p + V2{r, r});
        float code = -400.f - clamp(pf.density, 0.f, 1.f) * 90.f;
        Vertex a{tl.x, tl.y, -1.f, -1.f, pf.seed, ageNorm, 1.f, code};
        Vertex b{tr.x, tr.y, 1.f, -1.f, pf.seed, ageNorm, 1.f, code};
        Vertex c{bl.x, bl.y, -1.f, 1.f, pf.seed, ageNorm, 1.f, code};
        Vertex d{br.x, br.y, 1.f, 1.f, pf.seed, ageNorm, 1.f, code};
        mesh.vertices.insert(mesh.vertices.end(), {a, b, c, c, b, d});
    }
}
void Scene::nutrients(int begin, int end) {
    float t = sim->time;
    // Nutrient clouds and their granular luminous food particles.
    for (int i = begin; i < end; i++) {
        float x = random01(i * 7 + 19) * sim->width, y = random01(i * 7 + 51) * worldH;
        V2 p{x + std::sin(t * .07f + i) * 12, y + std::sin(t * .1f + i * .3f) * 8};
        float food = sim->sample(p).food;
        if (food < random01(i + 119) * 1.4f)
            continue;
        float size = .6f + random01(i + 97) * 1.2f;
        float dim = sim->biome == 2 ? .22f : 1.f;
        Color col = mode == 1 ? Color{1, .63f, .26f} : paletteAt(palette).nutrients;
        glow(p, 6 * size, col.alpha(.045f * food * dim));
        disc(p, size, size, col.alpha((.2f + .25f * food) * dim), col.alpha(0), 0, 8);
    }
}
void Scene::snow(int begin, int end) {
    float t = sim->time;
    // Marine snow: biome-adapted motes (ice platelets in Subglacial Vault, mineral snow in Sulphur Spires).
    for (int i = begin; i < end; i++) {
        float d = random01(i + 713), speed = 2 + d * 5;
        float dirY = sim->biome == 1 ? -.65f : sim->biome == 2 ? -1.1f : 1.f;
        float rawY = random01(i + 117) * worldH + t * speed * dirY;
        float wrappedY = std::fmod(std::fmod(rawY, worldH) + worldH, worldH);
        V2 p{std::fmod(random01(i + 5) * sim->width + std::sin(t * .04f + i) * 25 + sim->width, sim->width),
             wrappedY};
        if (sim->biome == 1 && p.y < sim->iceCeiling(p.x) + 6.f)
            continue;
        Color baseCol = sim->biome == 1   ? Color{.52f, .86f, 1.f}
                        : sim->biome == 2 ? Color{.20f, .28f, .38f}
                        : sim->biome == 3 ? Color{.46f, .78f, .82f}
                                          : mix(Color{.32f, .55f, .61f}, paletteAt(palette).accent, .22f);
        float snowDim = sim->biome == 2 ? .42f : 1.f;
        Color col = baseCol.alpha((.05f + d * .13f) * snowDim * (.65f + .35f * std::sin(t * .8f + i)));
        glow(p, 2 + d * 3, col);
        if (d > .93f)
            disc(p, .7f, .7f, col.alpha(.34f), col.alpha(0), 0, 8);
    }
}
void Scene::flowVectors() {
    for (int y = 170; y < 1000; y += 65)
        for (int x = 65; x < sim->width; x += 65) {
            V2 p{float(x), float(y)}, flow = sim->current(p);
            V2 q = p + flow * 1.2f;
            line(p, q, .7f, Color{.29f, .68f, .8f, .26f});
            V2 n = norm(flow);
            line(q, q - rotate(n, .6f) * 5, .7f, Color{.29f, .68f, .8f, .4f});
            line(q, q - rotate(n, -.6f) * 5, .7f, Color{.29f, .68f, .8f, .4f});
        }
}
void Scene::overlay(int selected) {
    // Subtle translucent siphon jet vortex rings drifting from squid jet bursts.
    for (const auto &puff : sim->siphonPuffs) {
        float life = clamp(puff.age / std::max(.01f, puff.duration));
        float ramp = clamp(life / .12f);
        float fade = (1.f - life) * (1.f - life) * ramp * ramp * (3.f - 2.f * ramp);
        float dim = sim->biome == 2 ? .55f : .82f;
        Color ringCol = mix(puff.color, paletteAt(palette).accent, .32f) * dim;
        V2 ax = length(puff.axis) > .01f ? norm(puff.axis) : V2{1.f, 0.f};
        V2 perp{-ax.y, ax.x};
        float rx = puff.radius * .36f;
        float ry = puff.radius;
        constexpr int segs = 24;
        for (int j = 0; j < segs; j++) {
            float a0 = j * 2 * pi / segs, a1 = (j + 1) * 2 * pi / segs;
            V2 p0 = puff.p + ax * (std::cos(a0) * rx) + perp * (std::sin(a0) * ry);
            V2 p1 = puff.p + ax * (std::cos(a1) * rx) + perp * (std::sin(a1) * ry);
            line(p0, p1, mix(1.35f, .55f, life), ringCol.alpha(.19f * fade));
        }
        glow(puff.p, puff.radius * 1.45f, ringCol.alpha(.035f * fade));
    }
    for (const auto &tap : sim->taps) {
        float fade = clamp(1 - tap.age / .65f);
        float radius = 8 + tap.age * 220;
        Color colour{.55f, .75f, .85f, .25f * fade * fade};
        for (int j = 0; j < 48; j++) {
            float a = j * 2 * pi / 48, b = (j + 1) * 2 * pi / 48;
            line(tap.p + rotate({radius, 0}, a), tap.p + rotate({radius, 0}, b), .8f, colour);
        }
    }
    for (const auto &bloom : sim->blooms) {
        Color colour = paletteAt(palette).nutrients;
        glow(bloom.p, 85, colour.alpha(.045f * clamp(1 - bloom.age / 9)));
        if (bloom.age < 1.2f) {
            float radius = 10 + bloom.age * 55;
            for (int j = 0; j < 48; j++) {
                float a = j * 2 * pi / 48, b = (j + 1) * 2 * pi / 48;
                line(bloom.p + rotate({radius, 0}, a), bloom.p + rotate({radius, 0}, b), .8f,
                     colour.alpha(.35f * (1 - bloom.age / 1.2f)));
            }
        }
    }
    if (selected >= 0 && selected < int(sim->creatures.size())) {
        auto &c = sim->creatures[selected];
        if (c.cooldown <= 0) {
            float r = c.species == Species::Medusa                              ? 50 * c.size
                      : (c.species == Species::Squid || c.species == Species::Octopus) ? 40 * c.size
                                                                                       : 26 * c.size;
            for (int i = 0; i < 64; i++)
                if (i % 16 < 10) {
                    float a = i * 2 * pi / 64, b = (i + 1) * 2 * pi / 64;
                    line(c.p + V2{std::cos(a), std::sin(a)} * r, c.p + V2{std::cos(b), std::sin(b)} * r, .7f,
                         Color{.65f, .9f, .85f, .55f});
                }
        }
    }
}
void Scene::build(const Simulation &simulation, const Camera &camera, int displayMode, bool currents,
                  int selected, int colourScheme) {
    sim = &simulation;
    cam = &camera;
    mode = displayMode;
    palette = colourScheme;
    enum Kind {
        Nutrient,
        BackgroundTerrain,
        BackgroundPlant,
        BackgroundIce,
        BackgroundChimney,
        Terrain,
        PlantKind,
        IceCeiling,
        SmokePlume,
        InkCloudKind,
        GrottoBackground,
        GrottoForeground,
        ForegroundChimney,
        Animal,
        Snow,
        Flow,
        Overlay
    };
    struct Item {
        Kind kind;
        int begin, end;
    };
    std::vector<Item> items;
    for (int i = 0; i < 1700; i += 128)
        items.push_back({Nutrient, i, std::min(i + 128, 1700)});
    if (sim->biome == 0) {
        items.push_back({BackgroundTerrain, 0, 0});
        std::vector<size_t> bgOrder(sim->backgroundPlants.size());
        std::iota(bgOrder.begin(), bgOrder.end(), 0);
        std::stable_sort(bgOrder.begin(), bgOrder.end(), [&](size_t a, size_t b) {
            return sim->backgroundPlants[a].depth < sim->backgroundPlants[b].depth;
        });
        for (size_t i : bgOrder)
            items.push_back({BackgroundPlant, int(i), 0});
        items.push_back({Terrain, 0, 0});
        struct DepthEntry {
            Kind kind;
            int index;
            float depth;
        };
        std::vector<DepthEntry> mid;
        mid.reserve(sim->creatures.size() + sim->plants.size());
        for (size_t i = 0; i < sim->plants.size(); i++)
            if (sim->plants[i].depth < .72f)
                mid.push_back({PlantKind, int(i), sim->plants[i].depth});
        for (size_t i = 0; i < sim->creatures.size(); i++)
            mid.push_back({Animal, int(i), sim->creatures[i].depth});
        std::stable_sort(mid.begin(), mid.end(),
                         [](const DepthEntry &a, const DepthEntry &b) { return a.depth < b.depth; });
        for (const auto &entry : mid)
            items.push_back({entry.kind, entry.index, 0});
        for (size_t i = 0; i < sim->plants.size(); i++)
            if (sim->plants[i].depth >= .72f)
                items.push_back({PlantKind, int(i), 0});
    } else if (sim->biome == 1) {
        // The Subglacial Vault: no plants and no substrate — bottomless polar ocean under ice.
        items.push_back({BackgroundIce, 0, 0});
        std::vector<size_t> order(sim->creatures.size());
        std::iota(order.begin(), order.end(), 0);
        std::stable_sort(order.begin(), order.end(),
                         [&](size_t a, size_t b) { return sim->creatures[a].depth < sim->creatures[b].depth; });
        for (size_t i : order)
            items.push_back({Animal, int(i), 0});
        items.push_back({IceCeiling, 0, 0});
    } else if (sim->biome == 3) {
        // The Kraken's Lair: recessed twin-arch sea-cave backdrop behind all life, deep fish behind
        // foreground boulders, 3D raymarched interactive overhangs/arches/nooks, then mid & foreground life
        // (including the Reef Octopus squeezing through openings and hiding in shadowed alcoves!).
        items.push_back({GrottoBackground, 0, 0});
        std::vector<size_t> order(sim->creatures.size());
        std::iota(order.begin(), order.end(), 0);
        std::stable_sort(order.begin(), order.end(),
                         [&](size_t a, size_t b) { return sim->creatures[a].depth < sim->creatures[b].depth; });
        for (size_t i : order)
            if (sim->creatures[i].depth < .46f)
                items.push_back({Animal, int(i), 0});
        items.push_back({GrottoForeground, 0, 0});
        for (size_t i : order)
            if (sim->creatures[i].depth >= .46f)
                items.push_back({Animal, int(i), 0});
    } else {
        // The Sulphur Spires: no substrate layers; floating nutrients & marine snow sit strictly behind
        // the billowing smoke and 3D raymarched fractal volcanic massif.
        for (int i = 0; i < 850; i += 128)
            items.push_back({Snow, i, std::min(i + 128, 850)});
        std::vector<size_t> order(sim->creatures.size());
        std::iota(order.begin(), order.end(), 0);
        std::stable_sort(order.begin(), order.end(),
                         [&](size_t a, size_t b) { return sim->creatures[a].depth < sim->creatures[b].depth; });
        for (size_t i : order)
            if (sim->creatures[i].depth < .56f)
                items.push_back({Animal, int(i), 0});
        items.push_back({SmokePlume, 0, 0});
        for (size_t i = 0; i < sim->chimneys.size(); i++)
            if (!sim->chimneys[i].background)
                items.push_back({ForegroundChimney, int(i), 0});
        for (size_t i : order)
            if (sim->creatures[i].depth >= .56f)
                items.push_back({Animal, int(i), 0});
    }
    if (sim->biome != 2)
        for (int i = 0; i < 850; i += 128)
            items.push_back({Snow, i, std::min(i + 128, 850)});
    for (size_t i = 0; i < sim->inkClouds.size(); i++)
        items.push_back({InkCloudKind, int(i), 0});
    if (currents)
        items.push_back({Flow, 0, 0});
    items.push_back({Overlay, selected, 0});
    parts.resize(items.size());
    parallelFor(items.size(), 1, [&](size_t begin, size_t end) {
        Scene scratch;
        scratch.sim = sim;
        scratch.cam = cam;
        scratch.mode = mode;
        scratch.palette = palette;
        for (size_t i = begin; i < end; i++) {
            auto item = items[i];
            scratch.mesh.vertices.swap(parts[i].vertices);
            scratch.mesh.vertices.clear();
            switch (item.kind) {
            case Nutrient:
                scratch.nutrients(item.begin, item.end);
                break;
            case BackgroundTerrain:
                scratch.backgroundTerrain();
                break;
            case BackgroundPlant:
                scratch.plant(sim->backgroundPlants[item.begin], true);
                break;
            case BackgroundIce:
                scratch.iceCeiling(true);
                break;
            case BackgroundChimney:
                scratch.chimney(sim->chimneys[size_t(item.begin)]);
                break;
            case Terrain:
                scratch.terrain();
                break;
            case PlantKind:
                scratch.plant(sim->plants[item.begin], false);
                break;
            case IceCeiling:
                scratch.iceCeiling(false);
                break;
            case SmokePlume:
                scratch.smokePlume(1.f);
                break;
            case InkCloudKind:
                scratch.inkCloud(sim->inkClouds[size_t(item.begin)]);
                break;
            case GrottoBackground:
                scratch.grottoLayer(true);
                break;
            case GrottoForeground:
                scratch.grottoLayer(false);
                break;
            case ForegroundChimney:
                scratch.chimney(sim->chimneys[size_t(item.begin)]);
                break;
            case Animal: {
                const auto &animal = sim->creatures[item.begin];
                if (animal.cooldown > 0)
                    break;
                size_t start = scratch.mesh.vertices.size();
                scratch.creature(animal);
                // Birth and starvation fade the whole animal, including its
                // eyes and glow, before the lifecycle hides or respawns it.
                float birth = clamp(animal.age / 2);
                float vitality = clamp((animal.energy - .015f) / .08f);
                // Young creatures are protected from starvation until age 120.
                float maturity = clamp((animal.age - 115) / 5);
                vitality = mix(1, vitality * vitality * (3 - 2 * vitality),
                               maturity * maturity * (3 - 2 * maturity));
                float opacity = birth * birth * (3 - 2 * birth) * vitality;
                if (opacity < 1)
                    for (size_t k = start; k < scratch.mesh.vertices.size(); k++)
                        scratch.mesh.vertices[k].a *= opacity;
                // At hadal depths (The Sulphur Spires), creatures travel as dark shadowy silhouettes
                // with intermittent, staggered bioluminescent flashes that also illuminate rock & smoke.
                if (sim->biome == 2) {
                    float lum = hadalLuminescence(animal, sim->time, sim->seed);
                    float bodyMul = mix(.18f, .96f, lum);
                    float glowMul = mix(.04f, .98f, lum);
                    for (size_t k = start; k < scratch.mesh.vertices.size(); k++) {
                        auto &v = scratch.mesh.vertices[k];
                        if (v.u < 1.5f) {
                            v.r *= mix(.45f, 1.05f, lum);
                            v.g *= mix(.45f, 1.05f, lum);
                            v.b *= mix(.45f, 1.05f, lum);
                            v.a *= glowMul;
                        } else {
                            v.r *= bodyMul;
                            v.g *= bodyMul;
                            v.b *= bodyMul;
                        }
                    }
                }
                break;
            }
            case Snow:
                scratch.snow(item.begin, item.end);
                break;
            case Flow:
                scratch.flowVectors();
                break;
            case Overlay:
                scratch.overlay(item.begin);
                break;
            }
            scratch.mesh.vertices.swap(parts[i].vertices);
        }
    });
    std::vector<size_t> offsets(parts.size() + 1);
    for (size_t i = 0; i < parts.size(); i++)
        offsets[i + 1] = offsets[i] + parts[i].vertices.size();
    mesh.vertices.resize(offsets.back());
    parallelFor(parts.size(), 8, [&](size_t begin, size_t end) {
        for (size_t i = begin; i < end; i++)
            if (!parts[i].vertices.empty())
                std::memcpy(mesh.vertices.data() + offsets[i], parts[i].vertices.data(),
                            parts[i].vertices.size() * sizeof(Vertex));
    });
}
} // namespace tank
