#include "scene.hpp"
#include "parallel.hpp"
#include <cstring>
#include <numeric>
namespace tank {
static Vertex vertex(V2 p, Color c, V2 uv = {2, 2}) {
    return {p.x, p.y, uv.x, uv.y, c.r, c.g, c.b, c.a};
}
void Mesh::copyDynamicVertices(Vertex *destination) const {
    if (!streamedVertices) {
        if (!vertices.empty())
            std::memcpy(destination, vertices.data(), vertices.size() * sizeof(Vertex));
        return;
    }
    for (const auto &part : parts) {
        if (part.empty())
            continue;
        std::memcpy(destination, part.data(), part.size() * sizeof(Vertex));
        destination += part.size();
    }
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
void Scene::deepMound(V2 centre, float rx, float ry, float depth, float rockiness, float opacity) {
    V2 tl = cam->screen(centre + V2{-rx, -ry});
    V2 tr = cam->screen(centre + V2{rx, -ry});
    V2 bl = cam->screen(centre + V2{-rx, ry});
    V2 br = cam->screen(centre + V2{rx, ry});
    Vertex a{tl.x, tl.y, -1.f, -1.f, rockiness, depth, opacity, -760.f};
    Vertex b{tr.x, tr.y, 1.f, -1.f, rockiness, depth, opacity, -760.f};
    Vertex c{bl.x, bl.y, -1.f, 1.f, rockiness, depth, opacity, -760.f};
    Vertex d{br.x, br.y, 1.f, 1.f, rockiness, depth, opacity, -760.f};
    mesh.vertices.insert(mesh.vertices.end(), {a, b, c, c, b, d});
}
void Scene::plant(const Plant &p, bool background) {
    uint32_t seed = p.genome ? p.genome : hash(uint32_t(p.x) * 17);
    auto r = [&](uint32_t n) { return random01(seed + n * 713); };
    float t = renderTime;
    // Anchor every colony directly onto the receding 3D seabed at its true depth & perspective scale.
    float z = deepZ(p.depth);
    float pScale = deepScaleAtZ(z);
    V2 base{p.x, sim->surfaceFloor(p.x, p.depth) + 2.5f * pScale};
    float distFade = clamp((p.depth - .02f) / .82f);
    const auto &colours = paletteAt(palette);
    Color waterDeep{.005f * colours.water.r, .016f * colours.water.g, .034f * colours.water.b};
    // Cohesive deep-sea benthic tones derived from the active palette:
    // rich, shadowy abyssal silhouettes carrying translucent bioluminescent accents.
    Color coolTint = mix(colours.plants[0], colours.plants[1], .45f + .35f * (r(81) - .5f));
    Color deepAccent = mix(colours.accent, colours.animals[p.type % 2], .38f);
    // Leave room for passing light to pick out individual branches.
    float depthShade = mix(.12f, .54f, distFade) * (background ? .72f : 1.f);
    float alphaScale = mix(.34f, .96f, distFade) * (background ? .78f : 1.f);
    float fogAmt = mix(.66f, .18f, distFade);
    Color bodyCol = mix(coolTint * (.28f * depthShade), waterDeep * 1.3f, fogAmt);
    Color rimCol = mix(coolTint * (.56f * depthShade), deepAccent * (.48f * depthShade), .48f);
    Color bioCol = mix(deepAccent, Color{.76f, .94f, 1.f}, .16f) * (.70f * depthShade);
    if (distFade < .4f) {
        float farMix = (1.f - distFade / .4f) * .55f;
        rimCol = mix(rimCol, waterDeep * 1.5f, farMix);
        bioCol = mix(bioCol * .65f, waterDeep * 1.4f, farMix);
    }
    auto tint = [&](Color c, float a) { return c.alpha(a * alphaScale); };
    // Grounding ambient-occlusion contact shadow resting directly on the receding seabed.
    float shadowR = (9.f + p.width * 7.f + (p.type == 3 ? 10.f : 0.f)) * pScale;
    disc(base + V2{0, 1.5f * pScale}, shadowR, shadowR * .34f,
         Color{.0003f, .0009f, .0018f, (.58f * mix(.45f, 1.f, distFade))},
         Color{.0003f, .0009f, .0018f, 0.f}, 0, 14);
    // Fluid-driven sway triggers a subtle traveling bioluminescent excitation wave.
    float surge = clamp(std::abs(p.sway.tip - p.sway.stem) * 8.5f + std::abs(p.sway.tip) * 1.3f);
    auto bioWave = [&](float frac, float offset) {
        float w = .5f + .5f * std::sin(t * (.85f + .4f * r(91)) + p.phase + offset - frac * 5.2f);
        return clamp(.16f + .64f * w * w * w + surge * .55f);
    };
    float plantH = p.height * pScale * (background ? .92f : 1.f);
    float swayFreq = background ? (.20f + r(8) * .16f) : (.28f + r(8) * .24f);
    float swayAmp = background ? .011f : .016f;
    auto bent = [&](V2 local) {
        float f = clamp(-local.y / std::max(12.f, plantH));
        float sway = mix(p.sway.stem, p.sway.tip, f) * (background ? .65f : .88f);
        sway += std::sin(t * swayFreq + p.phase - f * 2.2f) * swayAmp;
        return base + local + V2{(sway + p.lean) * plantH * f * f, .6f * sway * sway * plantH * f * f * f};
    };

    if (p.type == 0) {
        // Type 0: Deep-Sea Gorgonian Sea Fan — gnarled holdfast root-foot gripping a
        // GPU-lit volcanic basalt hummock, basal AO fading darkly into the rock crevice,
        // lacy branching coral fan, and a lit foreground silt lip tucking the root tips in.
        Color fanBody = mix(bodyCol, colours.plants[2] * (.22f * depthShade), .34f);
        Color fanRim = mix(rimCol, mix(colours.animals[1], colours.accent, .42f) * (.50f * depthShade), .42f);
        Color holdDark = mix(waterDeep * .65f, fanBody * .42f, .45f);
        float hummockRX = (14.f + 9.f * p.width + .06f * plantH) * pScale;
        float hummockRY = (7.f + 4.f * p.width) * pScale;
        // 1. GPU-lit volcanic basalt rock hummock anchored in the seabed behind the holdfast.
        deepMound(base + V2{0, 1.5f * pScale}, hummockRX, hummockRY, p.depth, 1.f, .96f);
        // Dark shadowed rock crevice directly beneath the flared holdfast crown.
        disc(base + V2{0, -.5f * pScale}, (5.5f + 3.8f * p.width) * pScale, 2.8f * pScale,
             Color{.0002f, .0006f, .0014f, .78f * alphaScale}, Color{.0002f, .0006f, .0014f, 0.f}, 0, 12);

        // 2. Gnarled grasping holdfast root buttresses curving down over the basalt shoulder.
        float trunkW = (3.2f + .011f * plantH) * p.width * pScale;
        int rootsN = background ? 2 : 4;
        for (int j = 0; j < rootsN; j++) {
            float u = rootsN > 1 ? (j / float(rootsN - 1)) * 2.f - 1.f : 0.f;
            float rLen = (6.f + 5.5f * p.width + 4.f * r(40 + j)) * pScale;
            V2 r0 = base + V2{u * trunkW * .35f, -3.5f * pScale};
            V2 r1 = base + V2{u * rLen * .58f, -.6f * pScale + (r(45 + j) - .5f) * 2.f * pScale};
            V2 r2 = base + V2{u * rLen, (2.2f + 1.5f * r(50 + j)) * pScale};
            line(r0, r1, trunkW * .78f, tint(holdDark, .90f));
            line(r1, r2, trunkW * .42f, tint(holdDark * .82f, .68f));
        }

        auto branch = [&](auto &&self, V2 root, float angle, float len, float w, int depth,
                          uint32_t gene) -> void {
            int steps = background ? 4 : 5;
            float curve = (random01(gene + 3) - .5f) * .56f;
            V2 prev = bent(root), tip = root;
            V2 prevL = prev, prevR = prev;
            for (int k = 1; k <= steps; k++) {
                float f = k / float(steps);
                tip = root + rotate({0, -len * f}, angle + curve * f);
                V2 q = bent(tip);
                V2 dir = norm(q - prev), perp{-dir.y, dir.x};
                float hFrac = clamp(-tip.y / std::max(20.f, plantH));
                // Flared holdfast swell near hFrac == 0 + basal ambient occlusion darkening.
                float baseFlare = 1.f + .65f * std::pow(1.f - clamp(hFrac / .16f), 2.f);
                float ao = .28f + .72f * clamp(hFrac / .22f);
                float hw = std::max(.28f, w * (1.f - .42f * f) * baseFlare * .5f);
                V2 curL = q + perp * hw, curR = q - perp * hw;
                Color cCore = mix(holdDark, mix(fanBody, fanRim, .18f + .48f * hFrac), ao);
                Color cEdge = mix(cCore, bioCol, .18f * hFrac * ao);
                if (k > 1) {
                    mesh.triangle(cam->screen(prevL), cam->screen(prevR), cam->screen(curL), tint(cEdge, .58f),
                                  tint(cCore * .65f, .54f), tint(cEdge, .52f));
                    mesh.triangle(cam->screen(curL), cam->screen(prevR), cam->screen(curR), tint(cEdge, .52f),
                                  tint(cCore * .65f, .54f), tint(cCore * .6f, .46f));
                } else {
                    line(prev, q, hw * 1.80f, tint(cCore, .66f));
                }
                // Delicate feathery lateral coral branchlets give the fan a lush lacy silhouette.
                if (depth <= 1 && k >= 2) {
                    float pw = bioWave(hFrac, float((gene + k * 7) % 23) * .31f);
                    for (float side : {-1.f, 1.f}) {
                        float twigLen = (background ? 4.5f : 7.5f) *
                                        (.55f + .45f * random01(gene + k * 13 + (side > 0 ? 1 : 0))) *
                                        (.7f + .35f * p.width) * pScale;
                        V2 twigTip = q + (perp * side * .78f + dir * .62f) * twigLen;
                        line(q, twigTip, (background ? .38f : .48f) * pScale,
                             tint(mix(cEdge, bioCol, .25f * pw), .38f));
                        if (!background && random01(gene + k * 29 + (side > 0 ? 3 : 0)) > .32f)
                            disc(twigTip, (.95f + .45f * pw) * p.width * pScale,
                                 (.95f + .45f * pw) * p.width * pScale,
                                 tint(bioCol * (1.05f + .55f * pw), .26f + .42f * pw), tint(bioCol, 0), 0, 6);
                    }
                }
                prev = q;
                prevL = curL;
                prevR = curR;
            }
            if (depth > 0) {
                int forks = 2 + (depth >= 2 && random01(gene + 7) > (background ? .52f : .42f));
                for (int j = 0; j < forks; j++) {
                    float spread = (j - (forks - 1) * .5f) * (.50f + random01(gene + 11 + j) * .42f);
                    float nextLen = len * (.55f + random01(gene + 17 + j) * .20f);
                    self(self, tip, angle + curve * .82f + spread, nextLen, w * .62f, depth - 1,
                         hash(gene + uint32_t(j + 1) * 97u));
                }
            } else {
                float hFrac = clamp(-tip.y / std::max(20.f, plantH));
                float pw = bioWave(hFrac, float(gene % 23) * .28f);
                disc(prev, (1.15f + .55f * pw) * p.width * pScale, (1.30f + .55f * pw) * p.width * pScale,
                     tint(bioCol * (1.1f + .55f * pw), .30f + .44f * pw), tint(bioCol, 0), 0, 7);
                if (!background && pw > .62f && random01(gene + 29) > .58f)
                    glow(prev, (6.5f + 3.5f * pw) * pScale, tint(bioCol, .055f * pw));
            }
        };
        int maxDepth = background ? 3 : (3 + int(plantH > 135.f));
        branch(branch, {0, 0}, p.lean * .28f, plantH * .36f, trunkW, maxDepth, seed);
        // 3. Subtle GPU-lit foreground silt collar tucking the bottom root tips into the seabed.
        deepMound(base + V2{0, 3.8f * pScale}, hummockRX * .82f, 4.2f * pScale, p.depth, .08f, .92f);

    } else if (p.type == 1) {
        // Type 1: Deep-Sea Sea Pen Grove (Pennatulacea) — clustered multi-size plumes
        // rooted inside shadowed silt burrow dimples with basal AO & a GPU-lit foreground
        // sand crest overlapping the buried stalk bases.
        int plumes = background ? (2 + int(r(1) > .45f)) : (3 + int(r(1) * 3.f));
        Color penBody = mix(bodyCol, colours.plants[0] * (.30f * depthShade), .42f);
        Color penBuried = mix(waterDeep * .55f, penBody * .35f, .45f);
        Color penGlow = mix(colours.accent, colours.animals[0], .36f) * (.64f * depthShade);
        if (background)
            penGlow = mix(penGlow * .45f, waterDeep * 1.4f, .65f);
        struct PlumeSpec {
            float h, offX, offY, lean, arch, phaseOff, widthScale;
        };
        std::vector<PlumeSpec> grove;
        grove.reserve(size_t(plumes));
        float clusterSpan = (12.f + .11f * plantH) * pScale;
        for (int j = 0; j < plumes; j++) {
            float hScale = j == 0   ? (1.f)
                           : j == 1 ? (.62f + .20f * r(10 + j))
                           : j == 2 ? (.42f + .22f * r(10 + j))
                                    : (.26f + .24f * r(10 + j));
            int slot = (j + int(hash(seed + 19u) % uint32_t(plumes))) % plumes;
            float su = plumes > 1 ? (slot / float(plumes - 1)) * 2.f - 1.f : 0.f;
            float offX = su * clusterSpan * (.75f + .35f * r(22 + j));
            float offY = (r(28 + j) - .45f) * 7.f * pScale;
            float lean = su * (.18f + .16f * r(14 + j)) + (r(16 + j) - .5f) * .12f;
            float arch = su * (.16f + .18f * r(18 + j)) + (r(19 + j) - .5f) * .20f;
            grove.push_back({plantH * hScale, offX, offY, lean, arch, float(j) * 1.35f,
                             .72f + .32f * hScale});
        }
        std::sort(grove.begin(), grove.end(), [](const PlumeSpec &a, const PlumeSpec &b) {
            return a.offY < b.offY;
        });
        for (size_t gi = 0; gi < grove.size(); gi++) {
            const auto &g = grove[gi];
            float h = g.h;
            int segs = background ? 13 : (h < 65.f ? 14 : 22);
            V2 rootOff{g.offX, g.offY + 2.f * pScale};
            V2 prev = base + rootOff;
            // Concave dark burrow dimple in the silt behind the entering peduncle.
            disc(prev + V2{0, -.5f * pScale}, (4.2f + 2.2f * p.width) * g.widthScale * pScale,
                 2.1f * g.widthScale * pScale, Color{.0002f, .0006f, .0014f, .76f * alphaScale},
                 Color{.0002f, .0006f, .0014f, 0.f}, 0, 10);
            for (int k = 1; k <= segs; k++) {
                float f = k / float(segs);
                float sCurve = std::sin(f * pi) * g.arch * .35f + g.arch * f * f;
                float wave = std::sin(t * (.36f + .10f * float(gi)) + p.phase + g.phaseOff - f * 3.1f) *
                             h * .028f * f;
                V2 local{g.offX + g.lean * h * .65f * f + sCurve * h + wave, rootOff.y - h * f};
                V2 q = bent(local);
                V2 tang = norm(q - prev), normV{-tang.y, tang.x};
                // Fleshy swollen peduncle tapering into dark buried AO right where it enters the silt.
                float peduncle = 1.f + .45f * std::pow(1.f - clamp(f / .18f), 2.f);
                float ao = .18f + .82f * clamp(f / .24f);
                float stalkW = (2.1f * (1.f - .72f * f) + .40f) * peduncle * p.width * g.widthScale * pScale;
                float pw = bioWave(f, g.phaseOff);
                Color stalkC = mix(penBuried, mix(penBody * 1.15f, rimCol * .88f, .35f * f), ao);
                line(prev, q, stalkW, tint(stalkC, .68f * (.55f + .45f * ao)));
                if (f > .10f)
                    line(prev + normV * (stalkW * .22f), q + normV * (stalkW * .22f), stalkW * .32f,
                         tint(mix(rimCol, penGlow, .38f * pw), .30f * ao));

                // Overlapping curved translucent pinnae along the upper 78% of the rachis.
                if (f >= .18f && f <= .96f) {
                    float u = (f - .18f) / .78f;
                    float env = std::pow(std::max(0.f, std::sin(u * pi)), .72f) * (1.f - .18f * u);
                    float pinnaLen = (.14f + .07f * r(30 + uint32_t(gi))) * h * env * (.85f + .25f * p.width);
                    float pinnaH = (2.2f + .019f * h) * env * (.8f + .25f * p.width);
                    for (float side : {-1.f, 1.f}) {
                        float flutter = std::sin(t * .95f + p.phase + g.phaseOff - f * 6.f + side * .8f) * .12f;
                        V2 outDir = norm(normV * side + tang * (.62f + .28f * u + flutter));
                        V2 upDir = norm(tang - normV * (side * .28f));
                        V2 pMid = q + outDir * (pinnaLen * .55f) + upDir * (pinnaH * .45f);
                        V2 pTip = q + outDir * pinnaLen + upDir * (pinnaH * 1.15f);
                        V2 pMidBot = q + outDir * (pinnaLen * .52f) - upDir * (pinnaH * .55f);
                        V2 pRootTop = q + upDir * (pinnaH * .55f);
                        V2 pRootBot = q - upDir * (pinnaH * .48f);
                        Color cRoot = tint(penBody * 1.05f, .30f);
                        Color cMid = tint(mix(rimCol * .85f, penGlow, .32f + .34f * pw), .18f + .16f * pw);
                        Color cTip = tint(penGlow * (1.08f + .48f * pw), .26f + .36f * pw);
                        mesh.triangle(cam->screen(pRootTop), cam->screen(pRootBot), cam->screen(pMid), cRoot,
                                      cRoot, cMid);
                        mesh.triangle(cam->screen(pRootBot), cam->screen(pMidBot), cam->screen(pMid), cRoot,
                                      tint(penBody, .12f), cMid);
                        mesh.triangle(cam->screen(pMid), cam->screen(pMidBot), cam->screen(pTip), cMid,
                                      tint(rimCol, .09f), cTip);
                        if (!background && k % 2 == 0) {
                            disc(pTip, (.88f + .42f * pw) * g.widthScale * pScale,
                                 (.88f + .42f * pw) * g.widthScale * pScale,
                                 tint(penGlow * (1.28f + .45f * pw), .32f + .44f * pw), tint(penGlow, 0), 0, 6);
                        }
                    }
                    if (!background && k % 5 == 0 && pw > .55f)
                        glow(q, (10.f + 5.f * env) * pScale, tint(penGlow, .05f * pw * env));
                }
                prev = q;
            }
            // GPU-lit foreground silt burrow lip overlapping the buried lower stalk of each plume!
            deepMound(base + V2{g.offX, g.offY + 3.2f * pScale},
                      (7.5f + 3.2f * p.width) * g.widthScale * pScale,
                      (4.5f + 1.4f * g.widthScale) * pScale, p.depth, .0f, .96f);
        }

    } else if (p.type == 2) {
        // Type 2: Bioluminescent Tube Anemone (Ceriantharia) — organically curving,
        // silt-ringed parchment sheath emerging seamlessly from the seabed, with the oral
        // calyx and double whorl of smooth arching tentacles aligned to the tube's top axis.
        float tubeH = clamp(plantH * (.24f + .12f * r(4)), 8.f, 28.f);
        float tubeW = (3.4f + .052f * plantH) * p.width;
        float tubeCurve = (r(6) - .5f) * .48f + p.lean * .35f;
        auto tubeLocal = [&](float f) { return V2{tubeCurve * tubeH * f * f, -tubeH * f}; };
        auto tubeSpine = [&](float f) { return bent(tubeLocal(f)); };
        V2 crownLocal = tubeLocal(1.f);
        V2 crown = tubeSpine(1.f);
        V2 crownAxis = norm(crown - tubeSpine(.88f));
        V2 crownPerp{-crownAxis.y, crownAxis.x};
        float crownTilt = std::atan2(crownPerp.y, crownPerp.x);

        Color tentCol = mix(colours.animals[1], colours.accent, .48f) * (.58f * depthShade);
        Color tipCol = mix(colours.accent, Color{.85f, .96f, 1.f}, .24f) * (.82f * depthShade);
        if (background) {
            tentCol = mix(tentCol * .5f, waterDeep * 1.4f, .62f);
            tipCol = mix(tipCol * .5f, waterDeep * 1.4f, .62f);
        }
        float crownPulse = bioWave(.7f, .5f);
        Color moundCol = mix(waterDeep * .65f, colours.plants[1] * (.05f * depthShade), .3f);
        Color tubeShadow = mix(waterDeep * .75f, colours.plants[1] * (.06f * depthShade), .35f);
        Color tubeMid = mix(waterDeep * 1.15f, bodyCol * .62f, .44f);
        Color tubeRim = mix(tubeMid, rimCol * .58f, .35f);
        Color calyxGlow = mix(tubeRim, tentCol * .72f, .55f);

        // Soft flared silt burrow mound anchoring the sheath into the rocky floor.
        disc(base + V2{0, 2.5f}, tubeW * 2.15f, tubeW * .82f, tint(moundCol, .92f), tint(moundCol, 0), 0, 14);
        disc(base + V2{-tubeW * .25f, 1.2f}, tubeW * 1.45f, tubeW * .56f, tint(tubeMid * .75f, .48f),
             tint(moundCol, 0), 0, 12);

        auto tubeHalfW = [&](float f) {
            float flareBase = 1.35f * std::pow(1.f - f, 2.6f);
            float flareTop = .24f * std::pow(f, 3.2f);
            float organicWobble = .05f * std::sin(f * 17.f + seed * .1f) + .035f * std::cos(f * 9.f + p.phase);
            return tubeW * (.76f + flareBase + flareTop + organicWobble);
        };
        float topHW = tubeHalfW(1.f);

        // Curving, organically contoured parchment tube fading smoothly into the seabed at f=0.
        constexpr int tSegs = 9;
        V2 prevL{}, prevML{}, prevMR{}, prevR{};
        Color pColL{}, pColML{}, pColMR{}, pColR{};
        for (int k = 0; k <= tSegs; k++) {
            float f = k / float(tSegs);
            V2 cPt = tubeSpine(f);
            V2 cNext = tubeSpine(std::min(1.f, f + .06f));
            V2 cPrev = tubeSpine(std::max(0.f, f - .06f));
            V2 tang = norm(cNext - cPrev), perp{-tang.y, tang.x};
            float hw = tubeHalfW(f);
            V2 cL = cPt - perp * hw, cML = cPt - perp * (hw * .36f);
            V2 cMR = cPt + perp * (hw * .32f), cR = cPt + perp * hw;
            float topGlow = std::pow(f, 2.2f);
            float bf = clamp(f / .22f);
            float rootAlpha = bf * bf * (3.f - 2.f * bf);
            float ringMod = .84f + .16f * std::sin(f * 26.f + p.phase);
            Color colL = tint(mix(tubeRim * ringMod, calyxGlow, topGlow * .65f), .88f * rootAlpha);
            Color colML = tint(mix(tubeMid * (1.08f * ringMod), calyxGlow * 1.1f, topGlow * .72f), .90f * rootAlpha);
            Color colMR = tint(mix(tubeShadow * (1.15f * ringMod), tubeMid, topGlow * .48f), .92f * rootAlpha);
            Color colR = tint(tubeShadow * .72f, .90f * rootAlpha);
            if (k > 0) {
                mesh.triangle(cam->screen(prevL), cam->screen(prevML), cam->screen(cL), pColL, pColML, colL);
                mesh.triangle(cam->screen(cL), cam->screen(prevML), cam->screen(cML), colL, pColML, colML);
                mesh.triangle(cam->screen(prevML), cam->screen(prevMR), cam->screen(cML), pColML, pColMR, colML);
                mesh.triangle(cam->screen(cML), cam->screen(prevMR), cam->screen(cMR), colML, pColMR, colMR);
                mesh.triangle(cam->screen(prevMR), cam->screen(prevR), cam->screen(cMR), pColMR, pColR, colMR);
                mesh.triangle(cam->screen(cMR), cam->screen(prevR), cam->screen(cR), colMR, pColR, colR);
                if (!background && k >= 2 && k <= tSegs - 1) {
                    V2 rA = mix(cL, cML, .25f), rB = mix(cML, cMR, .5f) - tang * (hw * .12f),
                       rC = mix(cMR, cR, .78f);
                    line(rA, rB, .50f, tint(tubeShadow * .55f, .50f * rootAlpha));
                    line(rB, rC, .44f, tint(tubeShadow * .45f, .42f * rootAlpha));
                    line(rA + tang * .7f, rB + tang * .7f, .36f,
                         tint(mix(tubeRim, calyxGlow, topGlow * .4f), .22f * rootAlpha));
                }
            }
            prevL = cL;
            prevML = cML;
            prevMR = cMR;
            prevR = cR;
            pColL = colL;
            pColML = colML;
            pColMR = colMR;
            pColR = colR;
        }
        // Oral calyx collar oriented strictly flush with the curved tube mouth.
        disc(crown, topHW * 1.02f, topHW * .38f, tint(mix(waterDeep, tentCol, .40f + .16f * crownPulse), .76f),
             tint(calyxGlow, .22f), crownTilt, 16);
        disc(crown + crownAxis * (topHW * .10f), topHW * .76f, topHW * .24f,
             tint(mix(tentCol, tipCol, .42f), .28f + .18f * crownPulse), tint(tentCol, 0), crownTilt, 14);

        if (!background)
            glow(crown + crownAxis * (topHW * .8f), 15.f + plantH * .22f,
                 tint(tentCol, .065f + .045f * crownPulse));

        // Continuous smooth tapered ribbon helper for tentacles (zero rectangular dash artifacts).
        auto drawTentacle = [&](const std::vector<V2> &pts, float baseW, float frontVis, float pw,
                                Color cBase, Color cTip) {
            if (pts.size() < 2)
                return;
            V2 pL{}, pC{}, pR{}, pGL{}, pGR{};
            Color pCoreC{}, pEdgeC{}, pGlowC{};
            for (size_t k = 0; k < pts.size(); k++) {
                float f = k / float(pts.size() - 1);
                V2 tang = k == 0              ? norm(pts[1] - pts[0])
                          : k + 1 == pts.size() ? norm(pts[k] - pts[k - 1])
                                              : norm(pts[k + 1] - pts[k - 1]);
                V2 perp{-tang.y, tang.x};
                float hw = baseW * std::pow(1.f - f * .82f, .85f) * .5f;
                float ghw = hw * 2.2f;
                V2 cL = pts[k] - perp * hw, cR = pts[k] + perp * hw;
                V2 gL = pts[k] - perp * ghw, gR = pts[k] + perp * ghw;
                Color segC = mix(cBase, cTip, f * f * (.55f + .38f * pw));
                float alpha = (.22f + .34f * (1.f - f * .45f)) * frontVis;
                Color coreC = tint(segC, alpha);
                Color edgeC = tint(segC, alpha * .28f);
                Color glowC = tint(cBase, .075f * (1.f - f * .45f) * frontVis);
                if (k > 0) {
                    if (!background) {
                        mesh.triangle(cam->screen(pGL), cam->screen(pC), cam->screen(gL), tint(cBase, 0), pGlowC,
                                      tint(cBase, 0));
                        mesh.triangle(cam->screen(gL), cam->screen(pC), cam->screen(pts[k]), tint(cBase, 0), pGlowC,
                                      glowC);
                        mesh.triangle(cam->screen(pC), cam->screen(pGR), cam->screen(pts[k]), pGlowC, tint(cBase, 0),
                                      glowC);
                        mesh.triangle(cam->screen(pts[k]), cam->screen(pGR), cam->screen(gR), glowC, tint(cBase, 0),
                                      tint(cBase, 0));
                    }
                    mesh.triangle(cam->screen(pL), cam->screen(pC), cam->screen(cL), pEdgeC, pCoreC, edgeC);
                    mesh.triangle(cam->screen(cL), cam->screen(pC), cam->screen(pts[k]), edgeC, pCoreC, coreC);
                    mesh.triangle(cam->screen(pC), cam->screen(pR), cam->screen(pts[k]), pCoreC, pEdgeC, coreC);
                    mesh.triangle(cam->screen(pts[k]), cam->screen(pR), cam->screen(cR), coreC, pEdgeC, edgeC);
                }
                pL = cL;
                pC = pts[k];
                pR = cR;
                pGL = gL;
                pGR = gR;
                pCoreC = coreC;
                pEdgeC = edgeC;
                pGlowC = glowC;
            }
        };

        // Outer whorl: long, silky arching tentacles rooted flush along the tilted oral rim.
        int outerN = (background ? 7 : 13) + int(r(2) * (background ? 3 : 6));
        int segs = background ? 12 : 18;
        std::vector<V2> tPts;
        tPts.reserve(size_t(segs + 1));
        for (int j = 0; j < outerN; j++) {
            float u = outerN > 1 ? (j / float(outerN - 1)) * 2.f - 1.f : 0.f;
            float frontVis = .58f + .42f * (1.f - std::abs(u) * .42f);
            float tLen = plantH * (.44f + .42f * r(20 + j));
            float startAng = crownTilt + u * (.90f + .16f * r(40 + j));
            float droop = (.32f + .34f * std::abs(u)) * (u >= 0.f ? 1.f : -1.f);
            V2 rootWorld = crown + crownPerp * (u * topHW * .82f) - crownAxis * (topHW * .08f * (1.f - u * u));
            V2 rootLocal = crownLocal + rotate({u * topHW * .82f, topHW * .08f * (1.f - u * u)}, crownTilt);
            float pw = bioWave(.85f, float(j) * .55f);
            tPts.clear();
            tPts.push_back(rootWorld);
            for (int k = 1; k <= segs; k++) {
                float f = k / float(segs);
                float ang = startAng + droop * f * f * .82f;
                float curl = std::sin(t * (.68f + .18f * r(60 + j)) + p.phase - j * .65f - f * 3.8f) *
                             (.06f + .18f * f * f);
                V2 local = rootLocal + rotate({0, -tLen * f}, ang + curl);
                local.y = std::min(local.y, -4.f);
                V2 q = bent(local);
                // Smoothly anchor the very root to exact tube-rim world coordinates.
                if (k == 1)
                    q = mix(rootWorld + rotate({0, -tLen * f}, ang + curl), q, .5f);
                tPts.push_back(q);
            }
            drawTentacle(tPts, .95f + 1.45f * p.width, frontVis, pw, tentCol, tipCol);
            disc(tPts.back(), (1.05f + .55f * pw) * p.width, (1.05f + .55f * pw) * p.width,
                 tint(tipCol * (1.15f + .48f * pw), (.38f + .46f * pw) * frontVis), tint(tipCol, 0), 0, 8);
        }
        // Inner labial whorl: short, brighter curled tendrils aligned to the oral disc.
        if (!background) {
            int innerN = 6 + int(r(5) * 3);
            for (int j = 0; j < innerN; j++) {
                float u = innerN > 1 ? (j / float(innerN - 1)) * 2.f - 1.f : 0.f;
                float tLen = plantH * (.18f + .12f * r(70 + j));
                V2 rootWorld = crown + crownPerp * (u * topHW * .42f);
                V2 rootLocal = crownLocal + rotate({u * topHW * .42f, 0.f}, crownTilt);
                tPts.clear();
                tPts.push_back(rootWorld);
                for (int k = 1; k <= 8; k++) {
                    float f = k / 8.f;
                    float swayW = std::sin(t * 1.1f + p.phase + j * .9f - f * 2.8f) * .16f * f;
                    tPts.push_back(bent(rootLocal + rotate({0, -tLen * f}, crownTilt + u * .52f + swayW)));
                }
                drawTentacle(tPts, 1.05f * p.width, .88f, crownPulse, mix(tentCol, tipCol, .35f),
                             mix(tipCol, bioCol, .45f));
            }
        }
        // GPU-lit foreground silt crater rim wrapping in front of the flared sheath base!
        deepMound(base + V2{0, 3.2f * pScale}, tubeW * 2.45f, (5.5f + tubeW * .55f), p.depth, .05f, .96f);

    } else {
        // Type 3: Deep-Sea Branching Soft Coral (Gersemia / Anthomastus "Sea Cauliflower") —
        // a single gnarled, darkly-grounded fleshy trunk anchored into a GPU-lit basalt hummock,
        // splitting into smooth translucent curved boughs crowned with soft glowing polyp florets.
        Color trunkDark = mix(waterDeep * .58f, colours.plants[2] * (.09f * depthShade), .36f);
        Color trunkMid = mix(bodyCol * .58f, colours.plants[2] * (.18f * depthShade), .42f);
        Color trunkRim = mix(rimCol * .52f, mix(colours.animals[1], colours.accent, .46f) * (.36f * depthShade), .42f);
        Color floretCol = mix(colours.accent, colours.animals[1], .44f) * (.56f * depthShade);
        Color budCol = mix(floretCol, Color{.80f, .94f, 1.f}, .18f);
        if (background) {
            trunkMid = mix(trunkMid * .50f, waterDeep * 1.20f, .66f);
            floretCol = mix(floretCol * .38f, waterDeep * 1.25f, .70f);
            budCol = mix(budCol * .38f, waterDeep * 1.25f, .70f);
        }

        float hummockRX = (18.f + plantH * .30f) * (.82f + .24f * p.width) * pScale;
        float hummockRY = (9.5f + plantH * .14f) * (.82f + .22f * p.width) * pScale;
        // 1. GPU-lit volcanic basalt hummock anchoring the soft coral naturally to the seabed.
        deepMound(base + V2{0, 1.5f * pScale}, hummockRX, hummockRY, p.depth, 1.f, .98f);
        // Dark basal rock crevice directly under the fleshy holdfast.
        disc(base + V2{0, -.6f * pScale}, hummockRX * .44f, hummockRY * .32f,
             Color{.0002f, .0006f, .0014f, .82f * alphaScale}, Color{.0002f, .0006f, .0014f, 0.f}, 0, 12);

        float coralPulse = bioWave(.5f, .6f);
        if (!background)
            glow(base - V2{0, plantH * .58f}, (22.f + plantH * .38f) * pScale,
                 tint(floretCol, .045f + .035f * coralPulse));

        // Helper: draw a smooth fleshy curving bough as a 3-column shaded tapered ribbon
        // with rounded joint caps so child boughs merge seamlessly into parent branches.
        auto drawBough = [&](V2 startLocal, V2 endLocal, float bow, float wStart, float wEnd,
                             float aoStart, bool smoothJoin) {
            constexpr int segs = 7;
            V2 pL{}, pC{}, pR{};
            Color pCL{}, pCC{}, pCR{};
            V2 chord = endLocal - startLocal;
            V2 sideN = norm(V2{-chord.y, chord.x});
            for (int k = 0; k <= segs; k++) {
                float f = k / float(segs);
                V2 loc = mix(startLocal, endLocal, f) + sideN * (std::sin(f * pi) * bow);
                V2 pt = bent(loc);
                V2 nextPt = bent(mix(startLocal, endLocal, std::min(1.f, f + .08f)) +
                                 sideN * (std::sin(std::min(1.f, f + .08f) * pi) * bow));
                V2 prevPt = bent(mix(startLocal, endLocal, std::max(0.f, f - .08f)) +
                                 sideN * (std::sin(std::max(0.f, f - .08f) * pi) * bow));
                V2 tang = norm(nextPt - prevPt), perp{-tang.y, tang.x};
                float hw = mix(wStart, wEnd, f) * (.92f + .10f * std::sin(f * pi * 2.f)) * .5f;
                float ao = mix(aoStart, 1.f, clamp(f * 1.45f));
                float joinFade = smoothJoin ? clamp(f / .22f) : 1.f;
                V2 cL = pt - perp * hw, cR = pt + perp * hw;
                Color cCore = tint(mix(trunkDark, trunkMid, ao * (.72f + .28f * f)), .82f * joinFade);
                Color cRim = tint(mix(trunkDark, trunkRim, ao * (.62f + .38f * f)), .74f * joinFade);
                Color cShad = tint(trunkDark * (.82f + .18f * ao), .84f * joinFade);
                if (k > 0) {
                    mesh.triangle(cam->screen(pL), cam->screen(pC), cam->screen(cL), pCL, pCC, cRim);
                    mesh.triangle(cam->screen(cL), cam->screen(pC), cam->screen(pt), cRim, pCC, cCore);
                    mesh.triangle(cam->screen(pC), cam->screen(pR), cam->screen(pt), pCC, pCR, cCore);
                    mesh.triangle(cam->screen(pt), cam->screen(pR), cam->screen(cR), cCore, pCR, cShad);
                }
                pL = cL;
                pC = pt;
                pR = cR;
                pCL = cRim;
                pCC = cCore;
                pCR = cShad;
            }
            return pC;
        };

        // Helper: draw a lush deep-sea soft-coral floret cluster (translucent colored lobes + delicate buds).
        auto drawFloretCrown = [&](V2 tip, float radius, uint32_t gene, float phaseOff) {
            float pw = bioWave(.78f, phaseOff);
            // Soft dark-plum fleshy receptacle cushion behind the translucent florets.
            disc(tip + V2{0, radius * .14f}, radius * .92f, radius * .66f, tint(trunkMid, .72f),
                 tint(trunkDark, .04f), 0, 12);
            int buds = background ? 4 : (6 + int(random01(gene + 3) * 4.f));
            for (int b = 0; b < buds; b++) {
                float ba = (b / float(buds)) * 2.f * pi + random01(gene + 11 + b) * .55f;
                float br = radius * (.20f + .56f * random01(gene + 23 + b));
                V2 bPt = tip + V2{std::cos(ba) * br, std::sin(ba) * br * .74f - radius * .10f};
                float bSize = radius * (.28f + .16f * random01(gene + 37 + b));
                float bWave = bioWave(.84f, phaseOff + b * .42f);
                // Translucent colored cauliflower lobe (rich palette hue, not washed-out white).
                disc(bPt, bSize * 1.12f, bSize * .92f,
                     tint(mix(trunkRim, floretCol, .48f + .36f * bWave), .38f + .24f * bWave),
                     tint(floretCol, 0.f), ba, 8);
                // Soft feathered miniature 5-petal polyp bud perched on outer florets.
                if (!background && b % 2 == 0) {
                    float pr = bSize * .88f;
                    float spin = p.phase + ba + std::sin(t * .5f + b) * .15f;
                    Color petIn = tint(mix(floretCol, budCol, .45f + .35f * bWave), .30f + .26f * bWave);
                    Color petOut = tint(floretCol, 0.f);
                    for (int k = 0; k < 5; k++) {
                        float a = spin + k * (2.f * pi / 5.f);
                        V2 pMid = bPt + V2{std::cos(a) * pr * .52f, std::sin(a) * pr * .42f};
                        disc(pMid, pr * .50f, pr * .22f, petIn, petOut, a, 6);
                    }
                    disc(bPt, bSize * .38f, bSize * .38f,
                         tint(budCol * (1.05f + .40f * bWave), .44f + .34f * bWave), tint(floretCol, 0.f), 0, 7);
                }
            }
            if (!background && pw > .52f)
                glow(tip, radius * 2.0f, tint(floretCol, .04f * pw));
        };

        // 2. Gnarled grasping holdfast root toes + single thick fleshy trunk rising out of the basalt crevice.
        float trunkW = (6.2f + plantH * .085f) * (.82f + .24f * p.width) * pScale;
        float trunkH = plantH * (.32f + .10f * r(7));
        V2 forkLocal{(r(9) - .5f) * plantH * .14f, -trunkH};
        for (int j = 0; j < 3; j++) {
            float u = (j - 1.f);
            V2 r0 = base + V2{u * trunkW * .28f, -2.5f * pScale};
            V2 r1 = base + V2{u * (trunkW * 1.15f + 4.f * pScale), (2.2f + std::abs(u) * 1.5f) * pScale};
            line(r0, r1, trunkW * .48f, tint(trunkDark, .90f));
        }
        drawBough({0, 2.5f * pScale}, forkLocal, (r(11) - .5f) * 6.f * pScale,
                  trunkW * 1.32f, trunkW * .76f, .06f, false);
        // Smooth fleshy crotch blend right at the main fork so boughs emerge organically.
        disc(bent(forkLocal), trunkW * .46f, trunkW * .38f, tint(trunkMid * .92f, .76f),
             tint(trunkDark, 0.f), 0, 10);

        // 3. Organic curved fleshy boughs splitting above the trunk, each crowned with glowing florets!
        int boughs = background ? 3 : (4 + int(r(13) * 2.f));
        for (int j = 0; j < boughs; j++) {
            float u = boughs > 1 ? (j / float(boughs - 1)) * 2.f - 1.f : 0.f;
            float spreadAng = u * (.82f + .16f * r(20 + j)) + (r(28 + j) - .5f) * .18f;
            float bLen = plantH * (.42f + .30f * (1.f - .35f * std::abs(u)) + .16f * r(36 + j));
            V2 bEnd = forkLocal + rotate({0, -bLen}, spreadAng);
            float bBow = u * (5.f + .08f * bLen) * pScale;
            V2 tip = drawBough(forkLocal + V2{u * trunkW * .12f, 2.f * pScale}, bEnd, bBow,
                               trunkW * .64f, trunkW * .32f, .52f, true);
            float crownR = (6.2f + .105f * plantH + 3.2f * r(44 + j)) * (.82f + .24f * p.width) * pScale;
            drawFloretCrown(tip, crownR, hash(seed + uint32_t(j + 1) * 131u), float(j) * .85f);
            // Secondary lower side-lobe seamlessly joined out of the outer bough.
            if (!background && bLen > plantH * .48f) {
                V2 subStart = mix(forkLocal, bEnd, .44f);
                V2 subEnd = subStart + rotate({0, -bLen * .44f}, spreadAng + (u >= 0 ? .50f : -.50f));
                V2 subTip = drawBough(subStart, subEnd, u * 2.8f * pScale,
                                      trunkW * .38f, trunkW * .22f, .70f, true);
                drawFloretCrown(subTip, crownR * .72f, hash(seed + uint32_t(j + 11) * 173u),
                                float(j) * 1.1f + .4f);
            }
        }
        // 4. GPU-lit foreground silt/rock collar burying the trunk's root toes cleanly into the hummock.
        deepMound(base + V2{0, 3.6f * pScale}, hummockRX * .86f, 4.8f * pScale, p.depth, .10f, .96f);
    }
}
void Scene::shoalFish(const Creature &c, Color col) {
    float s = creatureScale(c);
    V2 axis = rotate({s, 0}, c.bodyPitch), down{-axis.y, axis.x};
    auto point = [&](float x, float y) { return c.p + axis * x + down * y; };
    float side = std::cos(c.bodyYaw), front = std::sin(c.bodyYaw);
    float len = 7.3f + 2.2f * random01(c.id * 31);
    float height = 2.6f + 1.35f * random01(c.id * 73);
    float beat = .12f + c.swimDrive;
    float bend = -front * c.yawVelocity * .036f;
    float shimmer = front * front * (.5f + .5f * side) * (.65f + .35f * c.depth);
    bool forest = (sim->biome == 5 || sim->biome == 7) && mode == 0;
    Color pearl = mix(col, forest ? Color{1.5f, .84f, .23f} : Color{.8f, 1.f, 1.f}, shimmer);
    if (!forest)
        glow(c.p, 14 * s, pearl.alpha(.085f + .12f * shimmer));

    // The tail root stays inside the body. The fork follows the turn and the travelling
    // body wave a little later, folding towards the centreline during a glide.
    float tailSide = std::cos(clamp(c.bodyYaw - c.yawVelocity * .032f, 0.f, pi));
    float rootX = -.78f * len * side + bend;
    float rootY = beat * std::sin(c.phase - 1.2f) * .65f;
    float sweep = beat * std::sin(c.phase - 2.15f);
    float tipX = rootX - (6.8f - .85f * sweep * sweep) * tailSide;
    float tipY = rootY + 2.65f * sweep;
    V2 notch = cam->screen(point(mix(rootX, tipX, .58f), mix(rootY, tipY, .62f)));
    V2 base = cam->screen(point(rootX, rootY));
    for (float fin : {-1.f, 1.f}) {
        V2 root = cam->screen(point(rootX, rootY + fin * .65f));
        V2 tip = cam->screen(point(tipX, tipY + fin * (2.55f + 1.55f * beat)));
        V2 rim = cam->screen(point(mix(rootX, tipX, .65f), mix(rootY, tipY, .76f) + fin * 1.65f));
        mesh.triangle(base, root, rim, col.alpha(.58f), col.alpha(.36f), pearl.alpha(.22f));
        mesh.triangle(base, rim, notch, col.alpha(.58f), pearl.alpha(.22f), col.alpha(.1f));
        mesh.triangle(rim, tip, notch, pearl.alpha(.22f), pearl.alpha(.3f), col.alpha(.1f));
    }

    // Project a rounded cross section through the front view. The brighter belly
    // and tapered caudal end exchange sides continuously as the fish turns.
    float radius = std::hypot(len * side, .78f * height * front);
    Color stripe = (pearl * (1.15f + shimmer)).alpha(.64f);
    Color back = (col * .42f).alpha(.16f), belly = pearl.alpha(.14f);
    if (forest) {
        back = (col * .08f).alpha(.95f);
        belly = (pearl * .68f).alpha(.76f);
        stripe = (pearl * (.72f + .35f * shimmer)).alpha(.91f);
    }
    V2 lastTop{}, lastMid{}, lastBottom{};
    constexpr float sections[] = {-1.f, -.92f, -.66f, -.35f, 0.f, .35f, .66f, .92f, 1.f};
    for (float x : sections) {
        float tail = std::max(0.f, -x * side);
        float y = tail * tail * beat * std::sin(c.phase - 1.5f * tail);
        float r = height * std::sqrt(std::max(0.f, 1.f - x * x)) * (1.f + .38f * x * side);
        float px = radius * x + bend * x * x;
        V2 top = cam->screen(point(px, y - r));
        V2 mid = cam->screen(point(px, y));
        V2 bottom = cam->screen(point(px, y + r));
        if (x > -1.f) {
            mesh.triangle(lastTop, top, mid, back, back, stripe);
            mesh.triangle(lastTop, mid, lastMid, back, stripe, stripe);
            mesh.triangle(lastMid, mid, bottom, stripe, stripe, belly);
            mesh.triangle(lastMid, bottom, lastBottom, stripe, belly, belly);
        }
        lastTop = top;
        lastMid = mid;
        lastBottom = bottom;
    }
    // A narrow lateral reflection fades as the flank turns away.
    line(point(-.71f * len * side + bend, rootY), point(.42f * len * side, 0.f), .62f * s,
         (pearl * 1.8f).alpha(.6f * side * side));
    V2 finBase = point(.25f * len * side, .2f * height);
    float fan = 1.4f + .6f * std::sin(c.phase + .65f);
    mesh.triangle(cam->screen(finBase), cam->screen(point(-2.f * side, fan + 1.8f)),
                  cam->screen(point(-3.2f * side, fan)), pearl.alpha(.55f), col.alpha(.02f), col.alpha(.2f));
    for (float eye : {-1.f, 1.f}) {
        float visible = clamp(.94f + eye * side * 1.6f);
        if (visible > 0.f) {
            float x = .58f * len * side + bend * .5f + eye * front * height * .48f;
            disc(point(x, -.24f * height), s, s, Color{.82f, 1.f, .96f, visible}, col.alpha(0.f), 0, 7);
        }
    }
}

// Cold water preferentially removes warm colours. Apply it once to the
// complete animal, including its luminous markings and specular highlights.
static Color waterTransmission(float depth, int biome) {
    if (biome == 1) {
        float path = std::max(0.f, .88f - depth);
        return {std::exp(-3.5f * path), std::exp(-1.85f * path), std::exp(-1.18f * path)};
    }
    float path = std::max(0.f, .84f - depth);
    return {std::exp(-3.3f * path), std::exp(-2.15f * path), std::exp(-1.7f * path)};
}

static Color throughWater(Color source, Color trans) {
    return {mix(.008f, source.r, trans.r), mix(.026f, source.g, trans.g), mix(.052f, source.b, trans.b),
            source.a};
}

// Cold abyssal water in The Sulphur Spires: warm channels attenuate faster so
// distant swimmers dim into cold slate-cyan while still illuminating nearby rock.
static Color spireTransmission(float depth) {
    float path = std::max(0.f, .90f - clamp(depth, 0.f, 1.f));
    return {std::exp(-2.60f * path), std::exp(-1.72f * path), std::exp(-1.32f * path)};
}

static Color throughSpireWater(Color source, Color trans) {
    return {mix(.00035f, source.r, trans.r), mix(.00080f, source.g, trans.g), mix(.00135f, source.b, trans.b),
            source.a};
}

// Match the abyssal blue-black medium used by shadeBone and whaleSilt so
// distant Whale Fall residents recede smoothly into the dark behind the ribs.
static Color whaleTransmission(float depth) {
    float path = std::max(0.f, .95f - clamp(depth, -.85f, 1.f));
    return {std::exp(-2.65f * path), std::exp(-1.80f * path), std::exp(-1.35f * path)};
}

static Color throughWhaleWater(Color source, Color trans) {
    return {mix(.0015f, source.r, trans.r), mix(.0036f, source.g, trans.g), mix(.0047f, source.b, trans.b),
            source.a};
}

// Per-channel tannin-stained mangrove water absorption: blue dies fastest,
// warm olive-amber transmits farthest and veils into the brackish haze.
static Color mangroveTransmission(float depth) {
    float path = std::max(0.f, .86f - clamp(depth, 0.f, 1.f));
    return {std::exp(-3.1f * path), std::exp(-2.3f * path), std::exp(-4.6f * path)};
}

static Color throughMangroveWater(Color source, Color trans) {
    return {mix(.011f, source.r, trans.r), mix(.026f, source.g, trans.g), mix(.012f, source.b, trans.b),
            source.a};
}

static bool isSnookFlankVertex(const Vertex &v) {
    return v.u > 1.5f && v.u < 2.5f && v.v > 46.f && v.v < 50.f;
}

void Scene::creature(const Creature &c, ShoalInstance &fish) {
    V2 screen = cam->screen(c.p);
    float reach = c.species == Species::Eel
                      ? eelSegment * (c.trail.size() - 1) * creatureScale(c) * cam->scale()
                  : c.species == Species::Medusa ? 210.f * creatureScale(c) * cam->scale()
                  : c.species == Species::Squid  ? 140.f * creatureScale(c) * cam->scale()
                  : c.species == Species::Snook  ? 155.f * creatureScale(c) * cam->scale()
                                                 : 0.f;
    if (screen.x < -200 - reach || screen.x > cam->width + 200 + reach ||
        screen.y < -250 - reach || screen.y > cam->height + 250 + reach)
        return;
    float t = renderTime, s = creatureScale(c), phase = c.phase;
    const CreatureGroup *group = c.groupId ? sim->findGroup(c.groupId) : nullptr;
    Color col = group ? paletteSwatch(palette, group->colorSlot)
                      : paletteSwatch(palette, speciesSpec(c.species).defaultColorSlot);
    if (mode == 1)
        col = mix(Color{.1f, .38f, .66f}, Color{1, .76f, .35f}, clamp(c.density / 12));
    if (mode == 2)
        col = mix(mix(Color{.58f, .34f, 1}, Color{.16f, .95f, .71f}, c.energy), Color{1, .52f, .17f},
                  clamp(c.activity + c.fear));
    bool deep = sim->biome == 0 && mode == 0;
    float light = mode == 0 && (supportsDepthPreference(sim->biome, c.species) || sim->biome == 2 || sim->biome == 6)
                      ? 1.f
                      : .5f + .5f * c.depth;
    light *= .8f + .2f * std::sin(c.p.x * .003f - t * .12f);
    if (sim->biome == 7 && mode == 0) {
        float path = mangroveSunPath(c.p, sim->width, sim->polynyaX[1], t);
        float sun = mangroveSunBreath(t);
        float flash = .5f + .5f * std::sin(path * 104.f + t * .47f + std::sin(2.f * c.phase) * .17f);
        light *= (.58f + sun * (1.48f * flash * flash + .7f * std::exp(-38.f * path * path)));
    }
    if (sim->biome == 5 && mode == 0) {
        float glint = .5f + .5f * std::sin(.021f * c.p.x + .006f * c.p.y + .41f * t);
        light *= .46f + .79f * glint * glint;
    }
    if (sim->biome == 3 && mode == 0) {
        float transmission = mix(.48f, 1.f, clamp((c.depth - .12f) / .38f));
        light *= sim->lairLight(c.p, c.depth) * transmission;
    }
    col = col * light;
    auto at = [&](V2 q, float angle) { return c.p + rotate(q * s, angle); };
    if (c.species == Species::Medusa) {
        float domeStroke = c.stroke;
        MedusaBell bell(c);
        float w = bell.width, h = bell.height;
        float a = c.angle, spin = c.bodyYaw;
        auto P = [&](V2 q) { return at(q, a); };
        float uPhase = std::fmod(phase / (2 * pi), 1.f);
        if (uPhase < 0)
            uPhase += 1;
        float driveGlow = .35f + .65f * c.swimDrive;
        col = col * .74f;
        Color bio = mix(col * 1.28f, paletteAt(palette).accent * light * .92f, .42f);
        if (deep || (sim->biome == 1 && mode == 0)) {
            Color trans = waterTransmission(c.depth, sim->biome);
            // Excitation spreads from the bell to the illuminated margin.
            col = mix(col, bio * 1.75f, c.flashEnergy);
            bio = mix(bio, Color{.64f, 1.6f, 2.2f}, c.flashEnergy);
            col = throughWater(col, trans);
            bio = throughWater(bio, trans);

            // Lay down the absorbing tissue BEFORE its own canals, gonads
            // and rim. The animal behind loses contrast inside this silhouette.
            Color tissue = mix(deep ? Color{.005f, .014f, .027f} : Color{.008f, .05f, .11f}, col, .055f);
            V2 centre = cam->screen(P({0, -h * .36f * bell.pitchCos}));
            auto fan = [&](auto edge, int steps) {
                V2 prev = cam->screen(P(c.bellDent.apply(edge(0.f))));
                for (int i = 1; i <= steps; ++i) {
                    V2 q = cam->screen(P(c.bellDent.apply(edge(float(i) / steps))));
                    mesh.triangle(centre, prev, q, tissue.alpha(.91f), tissue.alpha(.72f),
                                  tissue.alpha(.72f));
                    prev = q;
                }
            };
            fan([&](float f) { return bell.contour(f, 0); }, 22);
            fan([&](float f) { return bell.contour(f, pi); }, 22);
            fan([&](float f) { return bell.lowerRim(f * pi); }, 16);

            // Only the thick oral arms obscure the water below the dome.
            // Feather each side and leave clear gaps between the ribbons.
            for (const auto &arm : c.oralArms) {
                V2 last = cam->screen(arm.position[0]), lastOffset{};
                Color lastColour = tissue.alpha(0);
                for (size_t k = 1; k < arm.position.size(); ++k) {
                    float f = float(k) / (arm.position.size() - 1);
                    V2 pt = cam->screen(arm.position[k]);
                    V2 tangent = norm(pt - last);
                    V2 offset = V2{-tangent.y, tangent.x} * (9.f * s * cam->scale() * (1.f - f * .8f));
                    Color shade = tissue.alpha(.58f * (1.f - f * f));
                    for (float side : {-1.f, 1.f}) {
                        V2 a = last + lastOffset * side, b = pt + offset * side;
                        mesh.triangle(last, pt, b, lastColour, shade, tissue.alpha(0));
                        mesh.triangle(last, b, a, lastColour, tissue.alpha(0), tissue.alpha(0));
                    }
                    last = pt;
                    lastOffset = offset;
                    lastColour = shade;
                }
            }
        }
        auto bellSurface = [&](float f, float theta) {
            return P(c.bellDent.apply(bell.surface(f, theta)));
        };
        float response = deep ? c.flashEnergy : 0.f;
        glow(P({0, -h * .35f * bell.pitchCos}), (84 + 38 * response) * s,
             mix(col, bio, c.activity * .35f).alpha(.045f + .02f * c.activity + .17f * response));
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
                        Color tentCol = mix(col * 1.26f, bio * 1.24f, .44f);
                        line(previous, q, (j % 3 == 0 ? 1.45f : .62f) * s * (1 - .78f * f),
                             tentCol.alpha((j % 3 == 0 ? .46f : .31f) * (1 - .68f * f) * depthFade));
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
                float vis = frontHalf ? 1.f : .42f + .4f * clamp(-bell.pitchSin);
                glowAmt = mix(glowAmt, 1.f, response);
                Color rimCol = mix(col * 1.35f, bio * 1.3f, glowAmt * .7f);
                if (response > .01f)
                    glow(q, 9.f * s, rimCol.alpha(.12f * response * vis));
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
        // Central ruffled oral-arm ribbons hanging inside the marginal tentacle curtain.
        if (!c.oralArms.empty()) {
            std::array<int, 4> oralOrder = {0, 1, 2, 3};
            int oralN = int(std::min<size_t>(4, c.oralArms.size()));
            std::sort(oralOrder.begin(), oralOrder.begin() + oralN, [&](int lhs, int rhs) {
                return std::sin(medusaOralAngle(c, lhs)) < std::sin(medusaOralAngle(c, rhs));
            });
            constexpr int subSteps = 4;
            constexpr int maxSamples = 19 * subSteps + 1;
            std::array<V2, maxSamples> spine{};
            for (int oi = 0; oi < oralN; oi++) {
                int j = oralOrder[oi];
                const auto &arm = c.oralArms[j];
                float theta = medusaOralAngle(c, j);
                float sn = std::sin(theta);
                float vis = .62f + .38f * (.5f + .5f * sn);
                int sampleCount = 0;
                spine[sampleCount++] = arm.position[0];
                for (size_t k = 0; k + 1 < arm.position.size(); k++) {
                    auto p0 = arm.position[k ? k - 1 : k], p1 = arm.position[k], p2 = arm.position[k + 1],
                         p3 = arm.position[std::min(k + 2, arm.position.size() - 1)];
                    for (int sub = 1; sub <= subSteps; sub++) {
                        float tSub = sub / float(subSteps);
                        spine[sampleCount++] =
                            (p1 * 2 + (p2 - p0) * tSub + (p0 * 2 - p1 * 5 + p2 * 4 - p3) * (tSub * tSub) +
                             (-p0 + p1 * 3 - p2 * 3 + p3) * (tSub * tSub * tSub)) *
                            .5f;
                    }
                }
                float baseWidth = 5.6f + 1.8f * random01(c.id * 67 + j);
                float twistRate = 7.2f + 2.6f * random01(c.id * 89 + j);
                float twistSpeed = .52f + .18f * random01(c.id * 101 + j);
                auto smooth01 = [](float x) {
                    x = clamp(x);
                    return x * x * (3.f - 2.f * x);
                };
                V2 lastTang = rotate({0.f, 1.f}, a);
                V2 prevM{}, prevA{}, prevB{};
                Color prevMidCol{}, prevColA{}, prevColB{};
                for (int idx = 0; idx < sampleCount; idx++) {
                    float f = idx / float(sampleCount - 1);
                    V2 delta = idx == 0                  ? spine[1] - spine[0]
                             : idx == sampleCount - 1    ? spine[idx] - spine[idx - 1]
                                                         : spine[idx + 1] - spine[idx - 1];
                    float dLen = length(delta);
                    V2 tang = dLen > .001f ? delta / dLen : lastTang;
                    lastTang = tang;
                    V2 perp{-tang.y, tang.x};

                    float taper = std::pow(clamp(1.f - f * .8f), .58f) * (.58f + .42f * smooth01(f * 8.f));
                    float tipPinch = 1.f - .9f * smooth01((f - .72f) / .28f);
                    float halfW = baseWidth * taper * tipPinch * s;

                    // Use integer 1x spin so axial yaw wrap (0 <-> 2*pi) is seamless on the central ribbons.
                    float twist = f * twistRate - t * twistSpeed + j * 1.65f + spin + c.id * .9f;
                    float face = std::cos(twist);
                    float edgeOn = 1.f - std::abs(face);
                    float sinTw = std::sin(twist);

                    float rA = std::sin(f * 42.f - t * 2.0f + j * 2.3f + c.id * 1.3f) * .46f +
                               std::sin(f * 73.f - t * 2.9f + j * 4.7f + c.id * 2.1f) * .24f;
                    float rB = std::sin(f * 45.f - t * 2.2f + j * 3.8f + 1.7f + c.id * .7f) * .42f +
                               std::sin(f * 77.f - t * 3.1f + j * 1.4f + .9f + c.id * 3.1f) * .22f;
                    float ruffleScale = 1.f - .38f * f;
                    float offA = halfW * (face * (1.08f + rA * ruffleScale) + .22f * sinTw * rA);
                    float offB = halfW * (-face * (.82f + rB * ruffleScale) + .22f * sinTw * rB);

                    V2 mid = spine[idx];
                    V2 ptA = mid + perp * offA;
                    V2 ptB = mid + perp * offB;

                    float fade = (1.f - .38f * f) * (1.f - .88f * smooth01((f - .76f) / .24f)) *
                                 (.14f + .86f * smooth01(f * 13.f));
                    float pulseWave = std::exp(-std::pow(f * 1.35f - uPhase * 1.6f, 2.f) / .085f) *
                                      driveGlow * .48f;
                    float shimmer = (.5f + .5f * std::sin(f * 10.f - t * 1.9f + j * 1.7f + c.id)) * .35f +
                                    pulseWave + c.activity * .25f;
                    float crestA = std::max(0.f, rA);
                    float crestB = std::max(0.f, rB);

                    Color midCol = mix(col * 1.02f, bio, .24f + .2f * shimmer)
                                       .alpha((.095f + .095f * edgeOn + .045f * c.activity) * fade * vis);
                    Color colA = mix(col * .95f, bio * 1.18f, .42f + .3f * edgeOn + .22f * crestA)
                                     .alpha((.048f + .085f * edgeOn + .048f * crestA + .03f * shimmer) * fade * vis);
                    Color colB = mix(col * .92f, bio * 1.12f, .36f + .26f * edgeOn + .18f * crestB)
                                     .alpha((.04f + .072f * edgeOn + .04f * crestB + .025f * shimmer) * fade * vis);

                    if (idx > 0) {
                        V2 sPrevM = cam->screen(prevM), sMid = cam->screen(mid);
                        V2 sPrevA = cam->screen(prevA), sPtA = cam->screen(ptA);
                        V2 sPrevB = cam->screen(prevB), sPtB = cam->screen(ptB);
                        mesh.triangle(sPrevM, sMid, sPtA, prevMidCol, midCol, colA);
                        mesh.triangle(sPrevM, sPtA, sPrevA, prevMidCol, colA, prevColA);
                        mesh.triangle(sPrevM, sPtB, sMid, prevMidCol, colB, midCol);
                        mesh.triangle(sPrevM, sPrevB, sPtB, prevMidCol, prevColB, colB);

                        Color hemA = mix(col * 1.18f, bio * 1.35f, .52f + .3f * shimmer + .16f * crestA)
                                         .alpha((.33f + .2f * edgeOn + .18f * crestA) * fade * vis);
                        Color hemB = mix(col * 1.12f, bio * 1.24f, .44f + .24f * shimmer + .14f * crestB)
                                         .alpha((.21f + .16f * edgeOn + .14f * crestB) * fade * vis);
                        Color ribC = mix(col * 1.08f, bio, .26f + .16f * shimmer)
                                         .alpha((.12f + .1f * edgeOn) * fade * vis);
                        line(prevA, ptA, (.92f + .44f * crestA) * s * (1.f - .46f * f), hemA);
                        line(prevB, ptB, (.76f + .32f * crestB) * s * (1.f - .46f * f), hemB);
                        line(prevM, mid, (.78f * (1.f - .52f * f)) * s, ribC);
                    }
                    prevM = mid;
                    prevA = ptA;
                    prevB = ptB;
                    prevMidCol = midCol;
                    prevColA = colA;
                    prevColB = colB;
                }
            }
        }
        // Looking down on the bell, the curved cap lies between the eye
        // and the trailing arms. Soften the roots before drawing the canals.
        if (bell.pitchSin > 0.f) {
            float facing = bell.pitchSin * bell.pitchSin;
            Color shade = mix(Color{.006f, .014f, .03f}, col, .13f);
            disc(P({0, -h * .12f}), w * .95f * s, h * .97f * s, shade.alpha(.92f * facing), shade.alpha(0), a,
                 32);
        }
        // Soft sub-umbrella core glow and 4 rotating horseshoe clover gonads inside the dome.
        float coreGlow = .25f + .45f * c.activity + .2f * (.5f + .5f * std::sin(t * 1.4f + c.id));
        Color coreCol = mix(col * 1.2f, bio, .35f + .4f * c.activity);
        disc(P({0, -h * .36f * bell.pitchCos}), w * .28f * s, h * .28f * s,
             coreCol.alpha(.17f + .09f * coreGlow), col.alpha(0), a, 16);
        std::array<int, 4> gonadOrder = {0, 1, 2, 3};
        std::sort(gonadOrder.begin(), gonadOrder.end(), [&](int lhs, int rhs) {
            return std::sin(spin + lhs * (pi * .5f) + .35f) < std::sin(spin + rhs * (pi * .5f) + .35f);
        });
        for (int g : gonadOrder) {
            float theta = spin + g * (pi * .5f) + .35f;
            float cs = std::cos(theta), sn = std::sin(theta);
            float depthVis = .55f + .45f * (.5f + .5f * sn);
            float pulse = (.5f + .5f * std::sin(t * 1.7f + c.id * 2.1f + g * 1.1f)) * .4f + c.activity * .6f;
            V2 centre = {cs * w * .31f, -h * .46f * bell.pitchCos + sn * (2.6f + w * .31f * bell.pitchSin)};
            float loopW = (4.2f + 2.4f * std::abs(sn)) * (1 - .28f * domeStroke);
            float loopH = (3.0f + .9f * domeStroke) * (1.f + .4f * std::abs(bell.pitchSin));
            float loopAngle = cs * 1.65f * bell.pitchSin;
            V2 loopAxis = rotate({1.f, 0.f}, loopAngle);
            Color gCol = mix(col * 1.25f, bio * 1.25f, .35f + .55f * pulse);
            glow(P(centre), (7.5f + 4.f * pulse) * s, gCol.alpha((.08f + .11f * pulse) * depthVis));
            // Open horseshoe filament loop (avoids solid oval "eye" silhouettes).
            V2 prev{};
            constexpr int arcSteps = 8;
            for (int k = 0; k <= arcSteps; k++) {
                float u = mix(-pi * .78f, pi * .78f, k / float(arcSteps));
                // At oblique angles the four loops lie around the radial axis.
                float tangent = std::sin(u) * loopW * .62f;
                float radial = -std::cos(u) * loopH * .75f;
                V2 pt = P(centre + loopAxis * tangent + V2{-loopAxis.y, loopAxis.x} * radial);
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
        V2 domeCenter = P({0, -h * .36f * bell.pitchCos});
        constexpr int halfSteps = 22;
        auto drawDomeSide = [&](float theta) {
            V2 prev = bellSurface(0, theta);
            for (int j = 1; j <= halfSteps; j++) {
                float f = j / float(halfSteps);
                V2 cur = P(c.bellDent.apply(bell.contour(f, theta)));
                float rimShade = .05f + .1f * (1 - f) + .04f * c.activity;
                mesh.triangle(cam->screen(domeCenter), cam->screen(prev), cam->screen(cur),
                              col.alpha(.13f + .04f * c.activity), col.alpha(rimShade), col.alpha(rimShade));
                float contourGlow = std::exp(-std::pow((1 - f) - uPhase * 2.5f, 2) / .06f) *
                                    clamp(1 - uPhase / .55f) * driveGlow;
                Color edgeCol = mix(col * 1.3f, bio * 1.28f, contourGlow * .72f);
                line(prev, cur, (.85f + .35f * contourGlow) * s, edgeCol.alpha(.54f + .28f * contourGlow));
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
                V2 cur = P(c.bellDent.apply(bell.lowerRim(theta)));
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
                if (response > .01f) {
                    float wave = (1.f - f) - (c.bellLightAge - .24f) * .84f;
                    canalWave = std::max(canalWave, response * std::exp(-wave * wave / .048f));
                }
                Color ribCol = mix(col * 1.1f, bio * 1.45f, canalWave * .85f);
                line(prev, q, (.52f + .55f * canalWave) * s, ribCol.alpha((.2f + .52f * canalWave) * depthVis));
                prev = q;
            }
        }
        // The nearer skirt and the tentacles passing under it share the
        // same rim, with a softer inner lip visible when looking up inside.
        if (bell.pitchSin < -.1f) {
            float underside = clamp((-bell.pitchSin - .1f) * 1.7f);
            V2 prev = P(c.bellDent.apply(bell.surface(0, 0)) * .83f);
            for (int j = 1; j <= 48; ++j) {
                float theta = 2.f * pi * j / 48.f;
                V2 q = P(c.bellDent.apply(bell.surface(0, theta)) * .83f);
                line(prev, q, 1.55f * s, bio.alpha(.26f * underside));
                prev = q;
            }
        }
        drawTentacles(true);
        drawRimArc(true);
    } else if (c.species == Species::Shoal) {
        if (c.feedingMemory > 0 && sim->biome != 7)
            glow(c.p, 22 * s, paletteAt(palette).nutrients.alpha(.1f * c.feedingExcitement));
        if (!group || group->fishModel == FishModel::Lantern) {
            shoalFish(c, col);
        } else {
            float length = (21.f + 4.f * random01(c.id * 31)) * s;
            fish = {c.p, length, float(group->fishModel), c.bodyYaw, c.bodyPitch, c.swimDrive, c.phase, col};
        }
        if (c.fear > .1f && sim->biome != 7) {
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
    } else if (c.species == Species::Eel) {
        eel(c, col);
    } else if (c.species == Species::Snook) {
        snook(c, col);
    } else if (c.species == Species::Ribbon) {
        V2 prev = c.p;
        for (int j = 1; j < 24; j++) {
            float f = j / 23.f;
            V2 tangent = norm(c.trail[j] - c.trail[j - 1]);
            if (length(tangent) < .1f)
                tangent = rotate({-1, 0}, c.angle);
            V2 side{-tangent.y, tangent.x};
            float wave = std::sin(phase - f * 9.f);
            float envelope = std::sin(f * pi * .83f) * (2.6f + 3.5f * c.swimDrive);
            V2 q = c.trail[j] + side * (wave * s * envelope);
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
        // Showcase Pelagic Squid: mostly side-on 3D rolled profile (dorsal UP) with occasional
        // graceful 3/4 tipping, sleek conical mantle, undulating lateral fins depth-sorted across
        // the barrel, ventral siphon funnel, depth-sorted eyes, photophores, and 10 arms.
        float a = c.angle;
        float sr = std::sin(c.squidRoll), cr = std::cos(c.squidRoll);
        bool whaleDepth = sim->biome == 6 && c.depth >= -.22f;
        float depthAxisY = (sim->biome == 6 || sim->biome == 2)
                               ? clamp(-(c.squidBackward ? -1.f : 1.f) * c.zFacing, -.56f, .56f)
                               : 0.f;
        float depthAxisX = std::sqrt(std::max(0.f, 1.f - depthAxisY * depthAxisY));
        auto yawPose = [&](float lag) -> V2 {
            if (!c.squidYawTurning)
                return (sim->biome == 6 || sim->biome == 2) ? V2{depthAxisX, depthAxisY} : V2{1.f, 0.f};
            float ya = clamp(c.squidYaw - c.squidYawVel * lag, 0.f, pi);
            return {std::cos(ya), std::sin(ya) * c.squidTurnDir};
        };
        auto rollY = [&](float lat, float dv) { return lat * sr - dv * cr; };
        auto rollZ = [&](float lat, float dv) { return lat * cr + dv * sr; };
        auto P3B = [&](float bx, float lat, float dv, V2 pose) {
            float ly = rollY(lat, dv), cz = rollZ(lat, dv);
            return at({bx * pose.x + cz * pose.y, ly}, a);
        };
        auto ZB = [&](float bx, float lat, float dv, V2 pose) {
            float cz = rollZ(lat, dv);
            return cz * pose.x - bx * pose.y;
        };
        float phys = physicalScale(c), zBase = whaleZ(c.depth);
        auto zEncode = [&](float z) { return boneDepthBias + clamp(z, -245.f, 480.f); };
        auto zOf = [&](float bx, float lat, float dv, V2 pose) {
            return zBase + ZB(bx, lat, dv, pose) * phys;
        };
        auto setDepth = [&](size_t start, float z) {
            if (!whaleDepth)
                return;
            float enc = zEncode(z);
            for (size_t k = start; k < mesh.vertices.size(); ++k)
                mesh.vertices[k].v = enc;
        };
        auto strokeLine = [&](V2 p0, V2 p1, float w, Color col0, Color col1, float z0, float z1) {
            if (!whaleDepth) {
                mesh.line(cam->screen(p0), cam->screen(p1), w * cam->scale(), col0, col1);
                return;
            }
            // Solid triangle strip carries exact interpolated tank Z across ribs and skull.
            V2 d = p1 - p0;
            float len = length(d);
            if (len < .001f)
                return;
            V2 n = V2{-d.y, d.x} * (.5f * w / len);
            size_t start = mesh.vertices.size();
            V2 a0 = cam->screen(p0 - n), a1 = cam->screen(p0 + n);
            V2 b0 = cam->screen(p1 - n), b1 = cam->screen(p1 + n);
            mesh.triangle(a0, a1, b0, col0, col0, col1);
            mesh.triangle(a1, b1, b0, col0, col1, col1);
            float e0 = zEncode(z0), e1 = zEncode(z1);
            auto *v = mesh.vertices.data() + start;
            v[0].v = v[1].v = v[3].v = e0;
            v[2].v = v[4].v = v[5].v = e1;
        };
        auto orthoRx = [&](float len, float thick, V2 pose) {
            return std::hypot(len * pose.x, thick * pose.y) * s;
        };
        auto smooth01 = [](float t) {
            t = clamp(t);
            return t * t * (3.f - 2.f * t);
        };
        V2 midPose = yawPose(.006f);
        V2 headPose = yawPose(.032f);
        Color accent = paletteAt(palette).accent * light;
        Color flashCol = mix(Color{.92f, .98f, 1.f}, accent * 1.4f, .45f);
        float chromaAmt = c.skinPlayEnergy > .01f ? std::sin(clamp(c.skinPlayEnergy) * pi) : 0.f;
        Color chromaA = paletteSwatch(palette, c.skinPlaySlot) * light * 1.18f;
        Color chromaB = paletteSwatch(palette, (c.skinPlaySlot + 2) % 6) * light * 1.24f;
        Color base = mix(col, flashCol, c.flashEnergy * .28f);
        float hadalCoreDim = (sim->biome == 2 || sim->biome == 6) ? .72f : 1.f;
        float girth = 1.f + c.mantleInflation;
        auto mantleRadii = [&](float x, float &rLat, float &rDV) {
            float um = clamp((3.f - x) / 59.f);
            float profile = std::sin(std::pow(um, .70f) * pi * .94f + .14f) * (1.f - .19f * um);
            rLat = std::max(.55f, profile * 11.4f * girth);
            rDV = std::max(.55f, profile * 10.6f * girth);
        };
        Color haloCol = mix(mix(base, accent, .35f), mix(chromaA, chromaB, .5f), chromaAmt * .68f);
        {
            V2 haloPos = P3B(-20.f, 0.f, 0.f, midPose);
            // Keep bioluminescent scatter tightly hugged along the mantle rather than a bright circular orb.
            float haloRx = orthoRx(34.f + 5.f * c.flashEnergy + 5.f * chromaAmt, 14.f + 3.f * c.flashEnergy, midPose);
            float haloRy = (15.f + 3.f * c.flashEnergy + 3.f * chromaAmt) * s;
            float haloA = .028f + .018f * c.flashEnergy + .018f * chromaAmt;
            if (whaleDepth) {
                float aCore = haloA * mix(.04f, .98f, c.whaleGlow);
                float zHalo = zOf(-20.f, 0.f, 0.f, midPose);
                size_t start = mesh.vertices.size();
                disc(haloPos, haloRx * .70f, haloRy * .70f, haloCol.alpha(aCore * .65f), haloCol.alpha(0.f), a, 18);
                disc(haloPos, haloRx, haloRy, haloCol.alpha(aCore * .35f), haloCol.alpha(0.f), a, 18);
                setDepth(start, zHalo);
            } else {
                disc(haloPos, haloRx, haloRy, haloCol.alpha(haloA * .85f), haloCol.alpha(0.f), a, 18);
                glow(haloPos, (32.f + 6.f * c.flashEnergy + 6.f * chromaAmt) * s, haloCol.alpha(haloA * .65f));
            }
        }

        auto drawFinSide = [&](float side, bool isNear) {
            // 1. Feathered undulating translucent lateral rhomboid fin attached dorso-laterally:
            // side-on it ripples like a sinuous dorsal ribbon; tipping opens the diamond blade.
            float turnSide = side * c.bodyYaw;
            float finFlare = turnSide < 0.f ? (1.f + .44f * (-turnSide)) : (1.f - .34f * turnSide);
            float waveBoost = turnSide < 0.f ? (1.f + .60f * (-turnSide)) : (1.f - .22f * turnSide);
            float depthSplit = smooth01(std::abs(cr) * 1.4f);
            float sideDim = isNear ? 1.f : mix(1.f, .72f, depthSplit);
            float sideAlpha = isNear ? 1.f : mix(1.f, .68f, depthSplit);
            constexpr int fSegs = 12;
            V2 prevIn{}, prevOut{};
            float prevZIn = zBase, prevZOut = zBase;
            for (int k = 0; k <= fSegs; k++) {
                float u = k / float(fSegs);
                float x = mix(-14.f, -55.f, u);
                float um = clamp((3.f - x) / 59.f);
                V2 fPose = yawPose(mix(.026f, -.020f, um));
                float rLat = 0.f, rDV = 0.f;
                mantleRadii(x, rLat, rDV);
                float finShape = std::sin(u * pi) * (1.f - .24f * u);
                float wave =
                    std::sin(c.finWavePhase - u * 8.2f + (side < 0 ? .55f : 0.f)) * 5.0f * finShape * waveBoost;
                float finW =
                    finShape * 16.5f * finFlare * (1.f - .38f * std::max(0.f, -c.mantleInflation * 3.f));
                // Root the fin inside the exact elliptical mantle barrel (sqrt(0.62^2 + 0.36^2) < 1)
                // so it stays seamlessly attached at every axial roll and yaw angle.
                float latIn = side * (rLat * .62f);
                float dvIn = rDV * .36f;
                // Natural dorsal camber + vertical sinusoidal undulation reads clearly side-on AND 3/4!
                float latOut = side * (rLat * .72f + finW);
                float dvOut = dvIn + 2.8f * finShape + wave;
                V2 inPt = P3B(x, latIn, dvIn, fPose);
                V2 outPt = P3B(x + wave * .35f, latOut, dvOut, fPose);
                float zIn = zOf(x, latIn, dvIn, fPose);
                float zOut = zOf(x + wave * .35f, latOut, dvOut, fPose);
                if (k > 0) {
                    float wGlow = .5f + .5f * std::sin(u * 7.2f - c.wavePhase);
                    Color chromaHue =
                        mix(chromaA, chromaB, .5f + .5f * std::sin(u * 5.8f - c.wavePhase * 1.15f));
                    Color fCol = mix(base, accent * 1.3f, wGlow * .40f + c.flashEnergy * .35f) * sideDim;
                    fCol = mix(fCol, chromaHue * sideDim, chromaAmt * (.35f + .55f * wGlow));
                    size_t start = mesh.vertices.size();
                    mesh.triangle(cam->screen(prevIn), cam->screen(prevOut), cam->screen(inPt),
                                  fCol.alpha(.30f * sideAlpha), fCol.alpha(.05f * sideAlpha),
                                  fCol.alpha(.26f * sideAlpha));
                    mesh.triangle(cam->screen(inPt), cam->screen(prevOut), cam->screen(outPt),
                                  fCol.alpha(.26f * sideAlpha), fCol.alpha(.05f * sideAlpha),
                                  fCol.alpha(.05f * sideAlpha));
                    if (whaleDepth) {
                        auto *v = mesh.vertices.data() + start;
                        v[0].v = zEncode(prevZIn);
                        v[1].v = v[4].v = zEncode(prevZOut);
                        v[2].v = v[3].v = zEncode(zIn);
                        v[5].v = zEncode(zOut);
                    }
                    Color edgeCol = fCol.alpha((.36f + .26f * wGlow + .18f * chromaAmt) * sideAlpha);
                    strokeLine(prevOut, outPt, .74f * s, edgeCol, edgeCol, prevZOut, zOut);
                }
                prevIn = inPt;
                prevOut = outPt;
                prevZIn = zIn;
                prevZOut = zOut;
            }
        };

        static constexpr float armLat[8] = {-2.2f, -5.0f, -5.0f, -2.2f, 2.2f, 5.0f, 5.0f, 2.2f};
        static constexpr float armDV[8] = {4.4f, 1.6f, -1.6f, -4.4f, -4.4f, -1.6f, 1.6f, 4.4f};
        auto drawArmsHalf = [&](bool nearHalf) {
            // 2. 8 sleek muscular arms depth-sorted around the buccal crown (no trailing feeding tentacles).
            for (size_t j = 0; j < std::min<size_t>(c.arms.size(), 8); j++) {
                float az = ZB(13.5f, armLat[j], armDV[j], headPose);
                if ((az >= 0.f) != nearHalf)
                    continue;
                float depthShade = nearHalf ? 1.f : .72f;
                const auto &arm = c.arms[j];
                V2 prev = arm.pos[0];
                float prevZ = zBase + az * phys;
                for (int k = 0; k + 1 < ArmChain::nodes; k++)
                    for (int sub = 1; sub <= 2; sub++) {
                        float tSub = sub * .5f;
                        V2 p0 = arm.pos[size_t(k ? k - 1 : k)], p1 = arm.pos[size_t(k)],
                           p2 = arm.pos[size_t(k + 1)], p3 = arm.pos[size_t(std::min(k + 2, ArmChain::nodes - 1))];
                        V2 q = (p1 * 2 + (p2 - p0) * tSub + (p0 * 2 - p1 * 5 + p2 * 4 - p3) * (tSub * tSub) +
                                (-p0 + p1 * 3 - p2 * 3 + p3) * (tSub * tSub * tSub)) *
                               .5f;
                        float f = (k + tSub) / float(ArmChain::nodes - 1);
                        float w = 2.32f * std::pow(1.f - f * .90f, .95f) * s;
                        float pulse = std::pow(.5f + .5f * std::sin(c.wavePhase - f * 7.2f + j * .48f), 2.6f);
                        Color armChroma =
                            mix(chromaA, chromaB, .5f + .5f * std::sin(c.wavePhase - f * 6.f + j * .35f));
                        Color aCol = mix(base * .76f, accent * 1.35f, pulse * .48f + c.flashEnergy * .38f) * depthShade;
                        aCol = mix(aCol, armChroma * depthShade, chromaAmt * (.32f + .58f * pulse));
                        float qZ = zBase + (az - f * 52.f * headPose.y) * phys;
                        Color strokeC = aCol.alpha(.52f * (1.f - .38f * f) * (nearHalf ? 1.f : .80f));
                        strokeLine(prev, q, w, strokeC, strokeC, prevZ, qZ);
                        prev = q;
                        prevZ = qZ;
                    }
            }
        };

        auto drawMantle = [&]() {
            // 3. Sleek conical torpedo mantle with 3D dorsal highlight, ventral shading,
            // subtle ventral siphon funnel, and photophore rows wrapping around the barrel.
            float turnSin = std::abs(midPose.y);
            Color coreGlow = mix(mix(base * 1.25f, accent * 1.38f, .45f), chromaA, chromaAmt * .55f);
            // Subtle ventral siphon funnel tucked beneath the collar (expressive in side-on profile!).
            float siphonVis = smooth01(std::abs(cr) * 1.25f);
            if (siphonVis > .05f) {
                float puff = std::max(0.f, -c.mantleInflation * 2.5f);
                V2 sBase = P3B(2.5f, 0.f, -6.2f * girth, headPose);
                V2 sTip = P3B(11.5f, 0.f, -(8.4f + 1.4f * puff), headPose);
                V2 sMid = mix(sBase, sTip, .5f);
                float zB = zOf(2.5f, 0.f, -6.2f * girth, headPose);
                float zT = zOf(11.5f, 0.f, -(8.4f + 1.4f * puff), headPose);
                Color sCol = mix(base * .68f, accent * .95f, .25f + .35f * puff);
                strokeLine(sBase, sTip, (2.6f + .7f * puff) * s, sCol.alpha(.38f * siphonVis),
                           sCol.alpha(.38f * siphonVis), zB, zT);
                size_t start = mesh.vertices.size();
                disc(sMid, 3.2f * s, 1.7f * s, sCol.alpha(.30f * siphonVis), sCol.alpha(0), a, 10);
                setDepth(start, .5f * (zB + zT));
            }
            if (turnSin > .06f) {
                float bellyR = 11.0f * girth;
                size_t start = mesh.vertices.size();
                disc(P3B(-17.f, 0.f, 0.f, midPose), orthoRx(17.5f, bellyR * 1.05f, midPose), bellyR * s,
                     (base * (.42f * hadalCoreDim)).alpha(.68f * turnSin),
                     mix(base, chromaA, chromaAmt * .5f).alpha(.26f * turnSin), a, 20);
                setDepth(start, zOf(-17.f, 0.f, 0.f, midPose));
            }
            constexpr int mSegs = 14;
            V2 pTop{}, pBot{}, pMid{};
            float prevMZ = zBase;
            for (int k = 0; k <= mSegs; k++) {
                float u = k / float(mSegs);
                V2 mPose = yawPose(mix(.026f, -.020f, u));
                float x = mix(3.f, -56.f, u);
                float rLat = 0.f, rDV = 0.f;
                mantleRadii(x, rLat, rDV);
                // Projected vertical silhouette radius of the rolled elliptical barrel.
                float rY = std::hypot(rLat * sr, rDV * cr);
                // Blend dorsal vs ventral rim smoothly as cos(roll) passes through plan view (cr = 0).
                float dvBlend = .5f + .5f * clamp(cr * 2.2f, -1.f, 1.f);
                V2 topPt = at({x * mPose.x, -rY}, a);
                V2 botPt = at({x * mPose.x, rY}, a);
                // Internal luminous dorsal pen ridge rolls across the barrel as the squid tips!
                V2 midPt = P3B(x, 0.f, rDV * .22f, mPose);
                float mz = zOf(x, 0.f, 0.f, mPose);
                float wave = std::pow(std::max(0.f, std::sin(u * 9.5f - c.wavePhase)), 2.4f);
                float darkBand = std::pow(std::max(0.f, -std::sin(u * 9.5f - c.wavePhase)), 1.9f);
                float chromaPhase = .5f + .5f * std::sin(u * 7.8f - c.wavePhase * 1.15f);
                Color chromaTint = mix(chromaA, chromaB, chromaPhase);
                float bandShade = 1.f - (.28f + .26f * chromaAmt) * darkBand;
                Color dorsalRim = mix(base * (.96f * bandShade), accent * 1.48f, wave * .64f + c.flashEnergy * .45f);
                Color ventralRim = mix(base * (.72f * bandShade), accent * 1.20f, wave * .48f + c.flashEnergy * .38f);
                Color coreC = mix(base * (.34f * hadalCoreDim * bandShade), accent * 1.02f,
                                  wave * .48f + c.flashEnergy * .38f);
                dorsalRim = mix(dorsalRim, chromaTint * 1.18f, chromaAmt * (.28f + .68f * wave));
                ventralRim = mix(ventralRim, chromaTint * .96f, chromaAmt * (.24f + .58f * wave));
                coreC =
                    mix(coreC, chromaTint * (.72f * hadalCoreDim + .28f * wave), chromaAmt * (.24f + .64f * wave));
                Color topC = mix(ventralRim, dorsalRim, dvBlend);
                Color botC = mix(dorsalRim, ventralRim, dvBlend);
                if (k > 0) {
                    size_t start = mesh.vertices.size();
                    mesh.triangle(cam->screen(pTop), cam->screen(pMid), cam->screen(topPt), topC.alpha(.48f),
                                  coreC.alpha(.74f), topC.alpha(.48f));
                    mesh.triangle(cam->screen(topPt), cam->screen(pMid), cam->screen(midPt), topC.alpha(.48f),
                                  coreC.alpha(.74f), coreC.alpha(.74f));
                    mesh.triangle(cam->screen(pMid), cam->screen(pBot), cam->screen(midPt), coreC.alpha(.74f),
                                  botC.alpha(.44f), coreC.alpha(.74f));
                    mesh.triangle(cam->screen(midPt), cam->screen(pBot), cam->screen(botPt), coreC.alpha(.74f),
                                  botC.alpha(.44f), botC.alpha(.44f));
                    if (whaleDepth) {
                        float ep = zEncode(prevMZ), ec = zEncode(mz);
                        auto *v = mesh.vertices.data() + start;
                        v[0].v = v[1].v = v[4].v = v[6].v = v[7].v = v[10].v = ep;
                        v[2].v = v[3].v = v[5].v = v[8].v = v[9].v = v[11].v = ec;
                    }
                    Color topLine = topC.alpha(.62f + .28f * wave + .12f * chromaAmt);
                    Color botLine = botC.alpha(.54f + .24f * wave + .10f * chromaAmt);
                    strokeLine(pTop, topPt, 1.0f * s, topLine, topLine, prevMZ, mz);
                    strokeLine(pBot, botPt, .92f * s, botLine, botLine, prevMZ, mz);
                }
                // 3D photophore constellations wrapped around the cylindrical mantle barrel!
                if (k >= 2 && k <= mSegs - 2 && k % 2 == 0) {
                    Color dotCol = mix(mix(Color{.94f, .99f, 1.f}, accent * 1.5f, .38f), chromaTint * 1.35f,
                                       chromaAmt * .62f);
                    float pa = (.28f + .62f * wave + .35f * c.flashEnergy + .30f * chromaAmt);
                    static constexpr float pAngles[4] = {.42f, -.52f, pi - .42f, -pi + .52f};
                    for (float ang : pAngles) {
                        float pl = rLat * .92f * std::cos(ang);
                        float pd = rDV * .92f * std::sin(ang);
                        float pz = ZB(x, pl, pd, mPose);
                        float vis = smooth01((pz + 1.5f) / 6.0f);
                        if (vis > .02f) {
                            size_t start = mesh.vertices.size();
                            disc(P3B(x, pl, pd, mPose), 1.30f * s, 1.30f * s,
                                 dotCol.alpha(clamp(pa * vis)), dotCol.alpha(0), 0, 8);
                            setDepth(start, zBase + pz * phys);
                        }
                    }
                }
                pTop = topPt;
                pBot = botPt;
                pMid = midPt;
                prevMZ = mz;
            }
            {
                size_t start = mesh.vertices.size();
                disc(P3B(-18.f, 0.f, 0.f, midPose), orthoRx(13.5f, 5.0f * girth, midPose), 4.8f * girth * s,
                     coreGlow.alpha(.34f + .14f * chromaAmt), base.alpha(0), a, 16);
                setDepth(start, zOf(-18.f, 0.f, 0.f, midPose));
            }
            // Translucent dorsal pen (gladius) line rolls along the upper ridge.
            Color penCol = mix(coreGlow * 1.15f, Color{.92f, .98f, 1.f}, .35f).alpha(.32f + .16f * chromaAmt);
            strokeLine(P3B(2.f, 0.f, 4.2f, headPose), P3B(-52.f, 0.f, .6f, yawPose(-.020f)), .72f * s, penCol,
                       penCol, zOf(2.f, 0.f, 4.2f, headPose), zOf(-52.f, 0.f, .6f, yawPose(-.020f)));
        };

        auto drawEye = [&](float side, float eyeZ) {
            // Smoothly occlude the far eye behind the head when side-on; reveal it as the squid tips!
            float vis = eyeZ >= 0.f ? 1.f : smooth01((eyeZ + 5.6f) / 4.2f);
            if (vis < .02f)
                return;
            float collarLat = c.bodyYaw * 1.6f;
            V2 eyePos = P3B(10.f, collarLat + side * 6.3f, 1.0f, headPose);
            // Foreshorten slightly as the eye rotates away from facing the camera directly.
            float faceAmt = clamp(std::abs(eyeZ) / 6.3f, .42f, 1.f);
            float eyeRx = orthoRx(3.45f * mix(.75f, 1.f, faceAmt), 2.95f, headPose);
            float eyeRy = 3.15f * s * mix(.82f, 1.f, faceAmt);
            V2 gaze = length(c.gazeTarget - c.p) > 5.f ? norm(c.gazeTarget - c.p) : rotate({1.f, 0.f}, a);
            size_t start = mesh.vertices.size();
            disc(eyePos, eyeRx, eyeRy, mix(accent * 1.3f, Color{.95f, .98f, 1.f}, .55f).alpha(.88f * vis),
                 base.alpha(.18f * vis), a, 12);
            disc(eyePos + gaze * (.95f * s), 1.82f * s * mix(.80f, 1.f, faceAmt), 1.82f * s,
                 Color{.02f, .04f, .06f, .96f * vis}, Color{.02f, .04f, .06f, .8f * vis}, 0, 10);
            disc(eyePos + V2{-.75f * s, -.75f * s}, .68f * s, .68f * s, Color{.95f, .99f, 1.f, .85f * vis},
                 Color{1, 1, 1, 0}, 0, 6);
            setDepth(start, zBase + eyeZ * phys);
        };

        auto drawHead = [&]() {
            // 4. Head, collar & depth-sorted luminous tracking eyes (near eye on front, far eye behind!).
            float ezL = ZB(10.f, -6.3f, 1.0f, headPose);
            float ezR = ZB(10.f, 6.3f, 1.0f, headPose);
            float farEyeSide = ezL < ezR ? -1.f : 1.f;
            float nearEyeSide = -farEyeSide;
            drawEye(farEyeSide, std::min(ezL, ezR));

            Color collarCol = mix(base, chromaA * .88f, chromaAmt * .45f);
            size_t start = mesh.vertices.size();
            disc(P3B(9.f, c.bodyYaw * 1.6f, 0.f, headPose), orthoRx(8.0f, 7.1f, headPose), 7.1f * s,
                 collarCol.alpha(.78f), collarCol.alpha(.20f), a + c.bodyYaw * .12f * headPose.x, 16);
            setDepth(start, zOf(9.f, c.bodyYaw * 1.6f, 0.f, headPose));

            drawEye(nearEyeSide, std::max(ezL, ezR));
        };

        // Determine near vs far fin in 3D so the far fin tucks behind the mantle and the near fin
        // ripples cleanly in front of the dorsal-lateral flank!
        float fzL = ZB(-32.f, -14.f, 4.f, midPose);
        float fzR = ZB(-32.f, 14.f, 4.f, midPose);
        float farFin = fzL < fzR ? -1.f : 1.f;
        float nearFin = -farFin;

        // Painter's depth order adapts smoothly across side-on roll, 3/4 tips, and 3D yaw/Z reversals.
        bool mantleInFront = (c.squidYawTurning && c.squidTurnDir < 0.f) || (!c.squidYawTurning && depthAxisY > .18f);
        if (mantleInFront) {
            drawArmsHalf(false);
            drawArmsHalf(true);
            drawHead();
            drawFinSide(farFin, false);
            drawMantle();
            drawFinSide(nearFin, true);
        } else {
            drawFinSide(farFin, false);
            drawArmsHalf(false);
            drawMantle();
            drawFinSide(nearFin, true);
            drawHead();
            drawArmsHalf(true);
        }
    } else if (c.species == Species::Octopus) {
        // Showcase Benthic Octopus: soft spring-damped mantle, Predator-style adaptive camouflage +
        // deimatic startle flash, translucent scalloped interbrachial webbing, 8 tapered sucker-dotted arms,
        // and raised eye turrets with gravity-leveled horizontal-slit pupils!
        Color accent = paletteAt(palette).accent * light;
        // Keep base skin velvety and rich inside the tank's HDR range so only startle flashes & rims bloom.
        Color baseSkin = col * .62f;
        float baseWeight = octopusBaseWeight(c.camoBlend);
        // The iris shares the base colour and camouflage, but doesn't
        // cycle through the transient skin displays. Keep a little of the
        // reflected light around the pupil even when tucked under rock.
        Color iris = mix(c.camoColor, baseSkin, baseWeight);
        iris = mix(iris, Color{.79f, .78f, .74f} * light, mix(.18f, .38f, baseWeight));
        // Spontaneous playful chromatophore display: lush shifting palette colours & travelling waves!
        float playAmt = c.skinPlayEnergy > .01f ? std::sin(clamp(c.skinPlayEnergy) * pi) * baseWeight : 0.f;
        float settled = sim->biome == 3 && mode == 0 ? c.restPigment : 0.f;
        playAmt *= 1.f - .94f * settled;
        float pigment = settled * (1.f - clamp(c.flashEnergy * 3.f + c.fear + std::abs(c.zFacing)));
        float breath = octopusBreathPhase(c, t);
        // The mantle colours first, then the brow and arm crown. Keep the
        // patches in skin coordinates so they follow the animal as it flexes.
        auto restingTone = [&](Color tone, float u, float across) {
            if (pigment < .001f)
                return tone;
            float patch = std::sin(u * 13.f + across * 3.7f + c.id) * std::cos(across * 4.f - u * 6.f);
            float wave = std::sin(breath - .55f - (1.f - u) * 2.8f + .85f * patch);
            float amount = pigment * (.11f * patch + (.12f + .065f * patch) * wave);
            return Color{tone.r * (1.f + 1.25f * amount), tone.g * (1.f + amount),
                         tone.b * (1.f + .72f * amount), tone.a};
        };
        Color playColA = paletteSwatch(palette, c.skinPlaySlot) * light * .76f;
        Color playColB = paletteSwatch(palette, (c.skinPlaySlot + 2) % 5) * light * .78f;
        if (playAmt > .01f) {
            float mWave = .5f + .5f * std::sin(c.wavePhase);
            baseSkin = mix(baseSkin, mix(playColA, playColB, mWave), playAmt * .82f);
        }
        Color skin = mix(c.camoColor, baseSkin, baseWeight);
        Color flashCol = mix(Color{.92f, .93f, .96f}, accent * 1.38f, .48f);
        skin = mix(skin, flashCol, c.flashEnergy * .76f);
        // Deep Predator-style optical translucency when fully camouflaged onto stone or escaping behind ink!
        float alphaFade = mix(1.f, .38f, c.camoBlend * .88f);
        // Biome-3 (The Kraken's Lair) 3D perspective haze & Z-axis turn-away/turn-toward foreshortening!
        float zf = (sim->biome == 3) ? clamp(c.zFacing, -1.f, 1.f) : 0.f;
        float zAbs = std::abs(zf);
        float depthFog = 0.f;
        if (sim->biome == 3 && c.depth < .58f) {
            float dNorm = clamp((c.depth - .12f) / .46f);
            float farEase = dNorm * dNorm * (3.f - 2.f * dNorm);
            depthFog = std::pow(1.f - farEase, 1.25f) * .76f;
            alphaFade *= mix(.76f, 1.f, farEase);
        }
        Color fogWater{.026f, .078f, .106f};
        Color ventCol = mix(skin * 1.52f, Color{.86f, .84f, .80f} * light, .28f * baseWeight);
        Color rimGlow = mix(col * 1.05f, accent * 1.25f, .38f + .45f * c.flashEnergy);
        if (playAmt > .05f)
            rimGlow = mix(rimGlow, playColB * 1.35f, playAmt * .65f);
        // Arm stripes and suckers share this highlight with the mantle.
        rimGlow = mix(skin * 1.18f, rimGlow, baseWeight);
        if (depthFog > .01f) {
            skin = mix(skin, fogWater, depthFog);
            ventCol = mix(ventCol, fogWater * 1.15f, depthFog * .92f);
            rimGlow = mix(rimGlow, fogWater * 1.35f, depthFog * .88f);
        }

        if ((c.flashEnergy > .05f || baseWeight > .001f) && depthFog < .55f)
            glow(c.p, (54.f + 34.f * c.flashEnergy) * s,
                 mix(rimGlow, accent, .35f)
                     .alpha((.032f * baseWeight + .085f * c.flashEnergy) * (1.f - depthFog)));

        auto drawWebbing = [&]() {
            // 1. Subtle natural interbrachial webbing joining the arm bases.
            float webVis = .78f * alphaFade;
            if (c.arms.size() >= 8) {
                for (size_t j = 0; j + 1 < c.arms.size(); j++) {
                    V2 a0 = c.arms[j].pos[0], a1 = c.arms[j].pos[2];
                    V2 b0 = c.arms[j + 1].pos[0], b1 = c.arms[j + 1].pos[2];
                    Color web = restingTone(skin, .1f, j / 3.f - 1.f);
                    mesh.triangle(cam->screen(c.p), cam->screen(a0), cam->screen(b0),
                                  web.alpha(.95f * alphaFade));
                    V2 mid = mix((a1 + b1) * .5f, (a0 + b0) * .5f, .28f);
                    mesh.triangle(cam->screen(a0), cam->screen(a1), cam->screen(mid), web.alpha(webVis * .62f),
                                  web.alpha(webVis * .16f), web.alpha(webVis * .10f));
                    mesh.triangle(cam->screen(a0), cam->screen(mid), cam->screen(b0), web.alpha(webVis * .62f),
                                  web.alpha(webVis * .10f), web.alpha(webVis * .62f));
                    mesh.triangle(cam->screen(b0), cam->screen(mid), cam->screen(b1), web.alpha(webVis * .62f),
                                  web.alpha(webVis * .10f), web.alpha(webVis * .16f));
                }
            }
        };

        auto drawOctoArms = [&]() {
            // 2. 8 smoothly tapered muscular hydrostat arms with delicate whip tips, dorsal rim & suction cups,
            //    plus 3D Z-perspective thickness & shading when swimming away from or toward the viewer!
            float detailFade = 1.f - depthFog * .85f;
            float awayZ = clamp((-zf - .12f) / .78f);
            float towardZ = clamp((zf - .12f) / .78f);
            for (size_t j = 0; j < c.arms.size(); j++) {
                const auto &arm = c.arms[j];
                bool backArm = (j == 0 || j == 1 || j == 6 || j == 7);
                float armShade = mix(backArm ? .76f : 1.f, awayZ > .05f ? (1.06f - .12f * (j & 1u)) : .82f,
                                     std::max(awayZ, towardZ));
                float armSide = j / 3.5f - 1.f;
                Color aBody = restingTone(skin, .1f, armSide) * armShade;
                Color aRim = mix(ventCol, rimGlow, .28f) * armShade;
                disc(arm.pos[0], 3.8f * s, 3.8f * s, aBody.alpha(.82f * alphaFade),
                     aBody.alpha(.15f * alphaFade), 0, 10);
                V2 prev = arm.pos[0];
                // Share both edges of each slice with the next one. Independent
                // line caps used to leave wedges of water in tight curls.
                Vertex left{}, right{};
                auto edge = [&](V2 centre, V2 normal, float diameter, Color colour, bool first) {
                    float px = diameter * cam->scale();
                    float core = .5f * std::max(1.f, px), pad = core + 1.15f;
                    Color ink = colour.alpha(alphaFade * .94f * clamp(px, .28f, 1.f));
                    V2 pt = cam->screen(centre);
                    Vertex l = vertex(pt + normal * pad, ink, {3.f + core, pad});
                    Vertex r = vertex(pt - normal * pad, ink, {3.f + core, -pad});
                    if (!first)
                        mesh.vertices.insert(mesh.vertices.end(), {left, right, l, l, right, r});
                    left = l;
                    right = r;
                };
                float baseLight = sim->lairLight(c.p, c.depth);
                float armLight = 1.f;
                for (int k = 0; k + 1 < ArmChain::nodes; k++) {
                    for (int sub = 1; sub <= 2; sub++) {
                        float tSub = sub * .5f;
                        V2 p0 = arm.pos[size_t(k ? k - 1 : k)], p1 = arm.pos[size_t(k)],
                           p2 = arm.pos[size_t(k + 1)],
                           p3 = arm.pos[size_t(std::min(k + 2, ArmChain::nodes - 1))];
                        V2 q = (p1 * 2 + (p2 - p0) * tSub + (p0 * 2 - p1 * 5 + p2 * 4 - p3) * (tSub * tSub) +
                                (-p0 + p1 * 3 - p2 * 3 + p3) * (tSub * tSub * tSub)) *
                               .5f;
                        float f = (k + tSub) / float(ArmChain::nodes - 1);
                        // Trailing arms pointing toward viewer (awayZ) flare subtly thicker toward tips;
                        // trailing arms receding behind forward mantle (towardZ) taper & shade deeper!
                        float zWidthMul = 1.f + .26f * awayZ * f - .16f * towardZ * f;
                        float zTipShade = 1.f + .10f * awayZ * f - .22f * towardZ * f;
                        float w = (6.6f * std::pow(1.f - f, 1.15f) + .45f) * s * zWidthMul;
                        Color segBody = restingTone(skin, .1f - .65f * f, armSide) * armShade * zTipShade;
                        if (playAmt > .02f && detailFade > .15f) {
                            float armWave = .5f + .5f * std::sin(c.wavePhase - f * 6.8f + j * .45f);
                            segBody = mix(segBody, mix(playColA, playColB, armWave) * armShade * zTipShade,
                                          playAmt * .78f * detailFade);
                        }
                        if (sim->biome == 3 && mode == 0 && sub == 1)
                            armLight = clamp(sim->lairLight(q, c.depth) / baseLight, .46f, 2.3f);
                        V2 tangent = (p2 - p0) + (p0 * 2 - p1 * 5 + p2 * 4 - p3) * (2.f * tSub) +
                                     (-p0 + p1 * 3 - p2 * 3 + p3) * (3.f * tSub * tSub);
                        V2 segDir = norm(length(tangent) > .001f ? tangent : q - prev);
                        V2 sideN{-segDir.y, segDir.x};
                        if (k == 0 && sub == 1)
                            edge(prev, sideN, 7.8f * s, aBody * .75f, true);
                        edge(q, sideN, w, segBody * (armLight * (.74f + .26f * clamp(f * 4.f))), false);
                        if (f < .84f && detailFade > .18f)
                            line(prev + sideN * (w * .24f), q + sideN * (w * .24f),
                                 std::max(.5f * s, w * .24f),
                                 (aRim * armLight).alpha(.32f * alphaFade * detailFade * (1.f - .75f * f)));
                        prev = q;
                    }
                    if (k >= 2 && k <= 11 && detailFade > .25f) {
                        float f = k / float(ArmChain::nodes - 1);
                        V2 pt = arm.pos[size_t(k)];
                        V2 segDir = norm(arm.pos[size_t(k + 1)] - arm.pos[size_t(k - 1)]);
                        V2 ventDir{-segDir.y, segDir.x};
                        if (arm.role == ArmRole::AnchorStep && dot(ventDir, arm.anchorNormal) > 0.f)
                            ventDir *= -1.f;
                        else if (arm.curlBias < 0.f)
                            ventDir *= -1.f;
                        float cupR = (1.75f * (1.f - .68f * f)) * s * (1.f + .20f * awayZ * f);
                        float cupAlpha =
                            (arm.role == ArmRole::AnchorStep && c.cephMode == CephMode::GlassClimb ? .82f
                                                                                                   : .54f) *
                            alphaFade * detailFade * (1.f - c.camoBlend * .5f) * (1.f - .35f * towardZ);
                        disc(pt + ventDir * (2.6f * (1.f - .58f * f) * s), cupR, cupR * .85f,
                             aRim.alpha(cupAlpha), aRim.alpha(0), 0, 8);
                    }
                }
            }
        };

        auto drawMantleAndHead = [&]() {
            // 3. True 3D ellipsoid projection of the bulbous mantle + head across Z-axis turns:
            //    spine offsets foreshorten by cosZ -> 0.25 while cross-sectional radii preserve full
            //    3D dome volume via hypot(L * cosZ, W * zAbs) — zero pancake collapse and zero size pop!
            float toward = clamp((zf - .10f) / .72f);
            float away = clamp((-zf - .10f) / .58f);
            float cosZ = std::sqrt(std::max(.06f, 1.f - zAbs * zAbs * .92f));
            float yaw = clamp(c.bodyYaw, -.85f, .85f) * (1.f - .88f * zAbs);
            float mAng = c.mantleAngle;
            float bend = settled * clamp(1.f - std::cos(mAng - c.angle));
            float headAng = std::remainder(c.angle + std::remainder(mAng - c.angle, 2 * pi) * (.42f + .38f * bend),
                                           2 * pi);
            float mLen = 1.f - c.mantleSquash * .55f - c.mantleInflation * .32f;
            float mWidth = 1.f + c.mantleSquash * .48f + c.mantleInflation * .52f;
            auto projRx = [&](float l, float w) { return std::hypot(l * mLen * cosZ, w * mWidth * zAbs) * s; };
            float mantleYawOff = -yaw * 5.5f * cosZ;
            float mantleTilt = mAng - yaw * .15f;
            // When diving away (away > 0), mantle sits slightly behind/above the arm crown;
            // when swimming toward (toward > 0), mantle looms squarely forward in front of the trailing arms!
            float spineScale = mLen * cosZ;
            V2 zBias{0.f, (-4.5f * away + 2.5f * toward) * s};
            // Arch the brow above the planted arms as the far end of the
            // mantle settles beside them. Follow the actual bend on release.
            V2 arch = c.surfaceNormal * (7.f * s * bend);
            V2 mantleBulb = c.p + rotate({27.f * spineScale * s, mantleYawOff * s}, mAng) + zBias + arch * .65f;
            Color backShade = skin * (1.f - .22f * away + .08f * toward);
            // Keep the core opaque enough to hide the far arms even when
            // the outer skin is taking on the colour of the rock.
            float coreAlpha = sim->biome == 3 && c.cephMode != CephMode::InkEscape
                                  ? mix(alphaFade, 1.f, clamp((c.depth - .46f) / .12f)) : alphaFade;
            // One skin from the oral crown through the brow into the mantle.
            // Interpolate the cross-section along a curved spine, retaining
            // volume when the animal turns into the water column.
            constexpr std::array<float, 15> widths{0,     8.6f,  11.3f, 12.6f, 12.8f, 12.4f, 13.f, 14.8f,
                                                   16.3f, 16.8f, 16.4f, 15.f,  12.f,  8.6f,  0};
            constexpr std::array<float, 7> slice{-1.f, -.87f, -.54f, 0.f, .54f, .87f, 1.f};
            std::array<Vertex, slice.size()> previous{};
            float skinOffset = 24.f + 16.f * random01(c.id * 829u);
            V2 lateral = rotate({0, 1}, mantleTilt);
            float front = projRx(14.f, 15.f);
            float end = projRx(47.f, 18.f);
            float facing = zAbs * zAbs;
            float centreLight = sim->lairLight(c.p, c.depth);
            // Concentrate slices at the rounded ends. Interpolating area
            // rather than diameter avoids a point at the mantle crown.
            constexpr int sections = 24;
            for (int i = 0; i <= sections; ++i) {
                float u = .5f - .5f * std::cos(pi * i / sections);
                float idx = u * (widths.size() - 1);
                int lo = std::min(int(idx), int(widths.size()) - 2);
                float a = widths[lo], b = widths[lo + 1];
                float profile = std::sqrt(mix(a * a, b * b, idx - lo));
                float x = mix(-front, end, u);
                V2 centre = c.p + rotate({x, mantleYawOff * s * u}, mAng) + zBias * u +
                            arch * (4.f * u * (1.f - u));
                float w = mix(profile, 33.f * std::sqrt(u * (1.f - u)), facing);
                float radius = w * mix(1.f, mWidth, clamp(u * 2.f)) * s;
                float lit = 1.f;
                if (sim->biome == 3 && mode == 0)
                    lit = clamp(sim->lairLight(centre, c.depth) / centreLight, .48f, 1.8f);
                Vertex last{};
                for (size_t k = 0; k < slice.size(); ++k) {
                    float f = slice[k];
                    V2 pt = cam->screen(centre + lateral * (f * radius));
                    float falloff = f * f + .74f * (2 * u - 1) * (2 * u - 1);
                    float highlight = clamp(.45f - .64f * lateral.y * f + .24f * u);
                    Color tone = mix(backShade * (std::max(.12f, 1.07f - .66f * falloff)), rimGlow,
                                     highlight * (.04f + .12f * f * f) * (1.f - c.camoBlend));
                    float throat = clamp(u * 5.f + facing);
                    float edge = f * f * f * f;
                    float opacity = mix(.96f * coreAlpha, .71f * alphaFade, edge);
                    tone = (restingTone(tone, u, f) * lit).alpha(opacity * mix(.18f, 1.f, throat));
                    // Use the undeformed mantle profile so pigment stays on
                    // the same skin as the animal breathes, banks and turns.
                    V2 uv = mode == 0 ? V2{1.6f + .8f * u, skinOffset + .19f * f * profile} : V2{2, 2};
                    Vertex point = vertex(pt, tone, uv);
                    if (i && k)
                        mesh.vertices.insert(mesh.vertices.end(), {previous[k - 1], previous[k], point,
                                                                   previous[k - 1], point, last});
                    if (k)
                        previous[k - 1] = last;
                    last = point;
                }
                previous.back() = last;
            }
            float detailFade = 1.f - depthFog * .82f;
            if (detailFade > .15f) {
                for (int m = 0; m < 7; m++) {
                    float mu = (m / 6.f - .5f) * 2.f;
                    V2 spotPos = mantleBulb + rotate({(mu * 11.f + std::sin(m * 2.3f) * 3.5f) * spineScale * s,
                                                      (std::cos(m * 3.7f) * 9.5f - yaw * 2.2f) * mWidth * s},
                                                     mantleTilt);
                    float sr = (1.4f + random01(c.id * 53u + uint32_t(m)) * 2.0f) * s;
                    float spread = pigment * (.5f + .5f * std::sin(breath - 1.6f + mu + .55f * std::cos(m * 2.3f)));
                    sr *= 1.f + .55f * spread;
                    float spotWave = .5f + .5f * std::sin(c.wavePhase * 1.4f + m * 1.1f);
                    Color spotCol = c.flashEnergy > .18f ? accent * 1.45f
                                    : playAmt > .12f     ? mix(playColA * 1.35f, playColB * 1.5f, spotWave)
                                                         : mix(skin * .45f, c.camoColor * 1.55f, .40f + .60f * c.camoBlend);
                    spotCol = mix(spotCol, skin * .28f, spread);
                    disc(spotPos, sr, sr * .68f,
                         spotCol.alpha((.44f + .44f * c.camoBlend + .48f * c.flashEnergy + .42f * playAmt) *
                                       alphaFade * detailFade * .58f),
                         spotCol.alpha(0), mantleTilt, 10);
                }
            }
            if (away < .70f) {
                float siphonSide = yaw >= 0.f ? -1.f : 1.f;
                disc(c.p + rotate({13.f * cosZ * s, siphonSide * (11.f * mWidth) * s}, headAng), 4.6f * s, 2.6f * s,
                     (backShade * .78f).alpha(.72f * alphaFade * (1.f - away)), backShade.alpha(0),
                     headAng + siphonSide * .55f, 10);
            }

            iris = mix(iris, fogWater, depthFog);
            Color glint = mix(iris, Color{.92f, .97f, 1.f} * light, .72f * (1.f - depthFog));
            // Keep the slit level as the body rolls.
            V2 brow = c.p + rotate({5.f * cosZ * s, yaw * s}, headAng) + arch * .84f;
            V2 gaze = norm(c.gazeTarget - c.p);
            float awayFade = clamp(1.f - away * 1.55f);
            for (float side : {-1.f, 1.f}) {
                float visible = mix(clamp(.44f + side * yaw * 1.85f), 1.f, toward);
                visible *= visible;
                float alpha = visible * awayFade * (1.f - .45f * depthFog) * (.82f + .18f * alphaFade);
                if (alpha < .02f)
                    continue;
                float r = s * (.80f + .41f * visible);
                V2 profile = rotate({1.2f * s, side * (7.3f - 1.6f * bend) * s}, headAng);
                V2 turret = brow + mix(profile, V2{side * 7.7f * s, 2.7f * s}, toward);
                Color hood = mix(backShade * .46f, Color{.004f, .010f, .012f}, .68f);
                disc(turret, 4.9f * r, 3.65f * r, hood.alpha(.86f * alpha), skin.alpha(0), 0, 14);
                disc(turret, 2.6f * r, 1.89f * r, iris.alpha(alpha), (iris * .46f).alpha(.8f * alpha), 0, 20);
                V2 pupil = turret + gaze * (.35f * r);
                disc(pupil, 1.96f * r, .71f * r, Color{.002f, .004f, .007f, alpha},
                     Color{.002f, .004f, .007f, alpha * .94f}, 0, 18);
                disc(turret + V2{-.81f, -.78f} * r, .53f * r, .37f * r, glint.alpha(.8f * alpha), iris.alpha(0), 0, 7);
            }
        };

        // 3D Painter's depth order: when turning away to dive deeper (zf < -0.18),
        // draw the receding mantle/head FIRST and the trailing radial arms IN FRONT toward the viewer!
        if (zf < -.18f) {
            drawMantleAndHead();
            drawWebbing();
            drawOctoArms();
        } else {
            drawWebbing();
            drawOctoArms();
            drawMantleAndHead();
        }
        // The keeper brings the lifted shell around the front of its crown.
        if (sim->biome == 3)
            for (const auto &den : sim->dens)
                if (den.owner == c.id && den.carrying())
                    denShell(den, den.shell);
    } else if (c.species == Species::Angelfish) {
        // Showcase Multi-Coloured Emperor Angelfish: tall compressed diamond-oval tropical silhouette,
        // sweeping silk dorsal/ventral angel filaments, rich sapphire/gold/cyan multi-tone chevron bands,
        // dark regal eye mask, fluttering pectoral fin, and smooth 3D orthographic yaw-turn reversals!
        float a = c.bodyPitch, cs = std::cos(a), sn = std::sin(a);
        auto yaw = [&](float lag) {
            float ang = swimmerYaw(c, lag);
            return V2{std::cos(ang), std::sin(ang)};
        };
        auto P = [&](V2 q, float z, V2 pose) {
            float x = q.x * pose.x + z * pose.y;
            return c.p + V2{x * cs - q.y * sn, x * sn + q.y * cs} * s;
        };
        auto rx = [&](float len, float thick, V2 pose) {
            return std::hypot(len * pose.x, thick * pose.y) * s;
        };
        V2 headPose = yaw(-.010f), bodyPose = yaw(.010f), finPose = yaw(.042f);

        // Rich jewel-toned multi-colour triad driven directly by Ecosystem Studio colour selection (`col`)!
        auto hueShift = [](Color c, float rad) {
            float cs = std::cos(rad), sn = std::sin(rad);
            float k = (1.f - cs) / 3.f;
            float s3 = sn * .57735027f;
            float r = c.r * (cs + k) + c.g * (k - s3) + c.b * (k + s3);
            float g = c.r * (k + s3) + c.g * (cs + k) + c.b * (k - s3);
            float b = c.r * (k - s3) + c.g * (k + s3) + c.b * (cs + k);
            return Color{clamp(r, .015f, 1.4f), clamp(g, .015f, 1.4f), clamp(b, .015f, 1.4f)};
        };
        auto boostSat = [](Color c, float amt) {
            float lum = .299f * c.r + .587f * c.g + .114f * c.b;
            return Color{clamp(mix(lum, c.r, amt), .01f, 1.4f), clamp(mix(lum, c.g, amt), .01f, 1.4f),
                         clamp(mix(lum, c.b, amt), .01f, 1.4f)};
        };
        float reefSat = sim->biome == 4 ? .44f : .68f;
        float varHue = (float(int(c.id % 3u) - 1)) * .22f;
        Color chosen = boostSat(col, 1.28f) * reefSat;
        Color primary = hueShift(chosen, varHue) * .68f;
        Color stripeCol = hueShift(chosen, 2.38f + varHue * .5f) * 1.06f; // Bold contrasting chevron stripes
        Color trimCol = hueShift(chosen, -1.55f + varHue * .5f) * 1.10f;  // Electric triadic wing & gill trim
        Color maskCol = Color{.008f, .014f, .032f} * light;

        float beatPhase = c.finWavePhase;
        float lift = c.veilLift * bodyPose.x;
        float swimWave = std::sin(beatPhase) * (1.2f + 4.8f * c.swimDrive);
        float finFlutter = std::sin(beatPhase * 1.25f + c.id) * (3.2f + 2.4f * c.swimDrive);
        float peduncleSwayY = std::sin(beatPhase - 1.5f) * (.45f + 3.05f * c.swimDrive);

        // 1. Fluid, articulated 4-step undulating caudal tail fan (visibly wags & ripples in side view + 3D!).
        V2 tailBase = P({-20.5f, peduncleSwayY * .55f}, swimWave * .45f, finPose);
        constexpr int cRays = 7, cSteps = 4;
        std::array<V2, cRays> cPrev;
        cPrev.fill(tailBase);
        for (int st = 1; st <= cSteps; st++) {
            float f = float(st) / float(cSteps);
            V2 stPose = yaw(.042f + .055f * f);
            float sweepSin = std::sin(beatPhase - f * 3.8f);
            float foreshorten = 1.f - (.14f + .10f * c.swimDrive) * sweepSin * sweepSin;
            float fanSpread = 1.f + .16f * std::sin(beatPhase - f * 3.0f);
            float bodyWagY = std::sin(beatPhase - f * 4.2f) * (1.15f + 6.65f * c.swimDrive) * f * f;
            std::array<V2, cRays> cCur{};
            for (int r = 0; r < cRays; r++) {
                float u = (float(r) / float(cRays - 1) - .5f) * 2.f;
                float edgeNotch = 1.f - .16f * (1.f - std::abs(u)); // Gracefully scalloped outer tail edge
                float rayLen = (14.5f * edgeNotch) * foreshorten;
                float rayRippleY = std::sin(beatPhase - f * 4.8f + u * 2.1f) * (1.8f + 2.2f * c.swimDrive) * f;
                float qx = -20.5f - rayLen * f;
                float qy = peduncleSwayY * (1.f - f) + u * (3.4f + 9.2f * f * fanSpread) + bodyWagY + rayRippleY;
                float qz = swimWave * (.45f + .95f * f) + std::sin(beatPhase - f * 4.4f + u) * (3.6f * f);
                cCur[size_t(r)] = P({qx, qy}, qz, stPose);
            }
            for (int r = 0; r < cRays; r++) {
                float u = (float(r) / float(cRays - 1) - .5f) * 2.f;
                Color segC = mix(stripeCol * .92f, trimCol, .20f + .55f * f + .20f * std::abs(u));
                if (r > 0) {
                    float a0 = .74f - .26f * (f - 1.f / cSteps);
                    float a1 = .74f - .26f * f;
                    mesh.triangle(cam->screen(cPrev[size_t(r - 1)]), cam->screen(cPrev[size_t(r)]),
                                  cam->screen(cCur[size_t(r)]), segC.alpha(a0), segC.alpha(a0), segC.alpha(a1));
                    mesh.triangle(cam->screen(cPrev[size_t(r - 1)]), cam->screen(cCur[size_t(r)]),
                                  cam->screen(cCur[size_t(r - 1)]), segC.alpha(a0), segC.alpha(a1), segC.alpha(a1));
                }
                line(cPrev[size_t(r)], cCur[size_t(r)], (.85f - .30f * f) * s,
                     segC.alpha(.52f * (1.f - .25f * f)));
            }
            if (st == cSteps)
                for (int r = 1; r < cRays; r++)
                    line(cCur[size_t(r - 1)], cCur[size_t(r)], 1.15f * s, trimCol.alpha(.84f));
            cPrev = cCur;
        }

        // 2. Sweeping Angel-Wing Dorsal & Ventral Fins with lively trailing silk filaments!
        for (float side : {-1.f, 1.f}) { // -1 = dorsal (top), +1 = anal/ventral (bottom)
            constexpr int fSegs = 12;
            V2 prevBase{}, prevTip{};
            for (int k = 0; k <= fSegs; k++) {
                float u = float(k) / float(fSegs);
                float bx = mix(6.f, -15.f, u);
                float by = side * (11.f + 5.5f * std::sin(u * pi));
                float sweepX = mix(1.f, -34.f, std::pow(u, .88f));
                float wingH = side * (14.f + 22.f * std::sin(std::pow(u, .62f) * pi * .82f) + 6.f * u);
                float waveY = std::sin(beatPhase - u * 4.4f + side * .6f) * (2.6f + 2.6f * c.swimDrive) * u * u;
                waveY += lift * 3.f * u * u;
                float waveZ = swimWave * (.25f + .95f * u) + finFlutter * u * .45f;
                V2 bPt = P({bx, by}, 0.f, bodyPose);
                V2 fPt = P({sweepX, wingH + waveY}, waveZ, yaw(.015f + .068f * u));
                Color innerC = mix(primary * 1.15f, stripeCol, .22f + .35f * u);
                Color outerC = mix(stripeCol, trimCol, .48f + .42f * u);
                if (k > 0) {
                    mesh.triangle(cam->screen(prevBase), cam->screen(prevTip), cam->screen(bPt),
                                  innerC.alpha(.86f), outerC.alpha(.58f), innerC.alpha(.84f));
                    mesh.triangle(cam->screen(bPt), cam->screen(prevTip), cam->screen(fPt),
                                  innerC.alpha(.84f), outerC.alpha(.58f), outerC.alpha(.54f));
                    line(prevTip, fPt, (1.55f - .55f * u) * s, trimCol.alpha(.86f));
                }
                prevBase = bPt;
                prevTip = fPt;
            }
            // Flowing 3-segment silk filament rippling gracefully past the dorsal/anal wing apex!
            for (int i = 1; i <= 3; ++i) {
                float wave = std::sin(beatPhase - 1.2f - i * 1.4f + side * .5f);
                float y = side * (26.5f - i * 1.5f) + lift * (3.f + 1.8f * i) +
                          wave * (2.f + 1.5f * i) * (.72f + c.swimDrive);
                V2 tip = P({-34.f - 6.f * i, y}, swimWave * (1.05f + .2f * i), yaw(.083f + .019f * i));
                line(prevTip, tip, (1.45f - .31f * i) * s, trimCol.alpha(1.06f - .24f * i));
                prevTip = tip;
            }
        }

        // 3. Sculpted Anatomical Angelfish Body Silhouette (14-station contoured polygon: protruding
        //    pointed nipping snout -> concave brow -> high angular arched hump & deep ventral keel ->
        //    sharply pinched narrow caudal peduncle, projected cleanly in 3D!).
        struct AngelStation {
            float x, yTop, yBot, zThick;
        };
        static constexpr std::array<AngelStation, 14> angelProf = {{
            { 24.5f,  0.4f,  2.4f, 1.0f}, // Protruding pointed nipping snout/lips
            { 20.5f, -2.0f,  4.8f, 2.2f}, // Concave snout bridge & sculpted chin
            { 16.5f, -5.8f,  7.2f, 3.2f}, // Forehead inflection ahead of eye
            { 12.2f, -11.4f, 10.6f, 4.1f}, // Steep regal brow rising over eye
            {  7.2f, -16.4f, 14.5f, 4.9f}, // Upper shoulder crest & deep chest
            {  1.5f, -19.2f, 17.6f, 5.4f}, // Tall angular diamond apex & ventral keel
            { -4.2f, -17.6f, 16.4f, 5.0f}, // Mid-rear flank
            { -9.2f, -13.8f, 13.0f, 4.2f}, // Tapering rear flank
            {-13.2f, -9.2f,   8.8f, 3.2f}, // Steep taper into tail wrist
            {-16.2f, -5.0f,   4.8f, 2.2f}, // Narrow caudal peduncle start
            {-18.6f, -3.4f,   3.4f, 1.6f}, // Pinched caudal peduncle waist
            {-20.4f, -4.0f,   4.0f, 1.4f}, // Flaring tail root
            {-21.4f, -4.4f,   4.4f, 1.2f}, // Tail fan anchor
            {-22.0f, -4.6f,   4.6f, 1.1f},
        }};
        auto sampleAngelY = [&](float qx, float &yt, float &yb, float &zt) {
            for (size_t k = 0; k + 1 < angelProf.size(); k++) {
                if (qx <= angelProf[k].x && qx >= angelProf[k + 1].x) {
                    float t = clamp((angelProf[k].x - qx) / std::max(.01f, angelProf[k].x - angelProf[k + 1].x));
                    yt = mix(angelProf[k].yTop, angelProf[k + 1].yTop, t);
                    yb = mix(angelProf[k].yBot, angelProf[k + 1].yBot, t);
                    zt = mix(angelProf[k].zThick, angelProf[k + 1].zThick, t);
                    return;
                }
            }
            yt = -4.f;
            yb = 4.f;
            zt = 2.f;
        };
        // Keep the chest solid head-on. Crossfade the two flanks as the body turns.
        float front = clamp(1.f - std::abs(bodyPose.x) * 2.6f);
        if (front > 0.f)
            disc(c.p, 5.2f * s, 17.8f * s, (primary * 1.18f).alpha(front),
                 (primary * .72f).alpha(front * .85f), a, 20);
        float faceSign = clamp(bodyPose.x * 3.8f, -1.f, 1.f);
        float flankVis = clamp(std::abs(bodyPose.x) * 1.35f, 0.f, 1.f);
        V2 pTop{}, pMid{}, pBot{};
        for (size_t k = 0; k < angelProf.size(); k++) {
            float u = float(k) / float(angelProf.size() - 1);
            V2 stPose = yaw(mix(-.012f, .048f, u));
            float zFlex = swimWave * (.12f + .75f * u * u);
            float xm = angelProf[k].x;
            float tailFlexY = peduncleSwayY * std::max(0.f, (u - .62f) / .38f);
            float yt = angelProf[k].yTop + tailFlexY, yb = angelProf[k].yBot + tailFlexY, zt = angelProf[k].zThick;
            float ym = (yt + yb) * .5f;
            // Offset mid-spine subtly toward camera via zt so even 90-deg turns preserve solid 3D profile!
            V2 topPt = P({xm, yt}, zFlex, stPose);
            V2 midPt = P({xm, ym}, zFlex + faceSign * zt * .85f, stPose);
            V2 botPt = P({xm, yb}, zFlex, stPose);
            Color cDors = mix(primary * 1.25f, trimCol, .16f + .18f * (1.f - u));
            auto sstep = [](float e0, float e1, float x) {
                float t = clamp((x - e0) / (e1 - e0));
                return t * t * (3.f - 2.f * t);
            };
            Color cCore = mix(primary * 1.15f, stripeCol, .12f * sstep(.0f, .25f, 1.f - u));
            Color cBell = primary * .68f;
            if (k > 0) {
                mesh.triangle(cam->screen(pTop), cam->screen(pMid), cam->screen(topPt), cDors.alpha(.98f),
                              cCore.alpha(.98f), cDors.alpha(.98f));
                mesh.triangle(cam->screen(topPt), cam->screen(pMid), cam->screen(midPt), cDors.alpha(.98f),
                              cCore.alpha(.98f), cCore.alpha(.98f));
                mesh.triangle(cam->screen(pMid), cam->screen(pBot), cam->screen(midPt), cCore.alpha(.98f),
                              cBell.alpha(.96f), cCore.alpha(.98f));
                mesh.triangle(cam->screen(midPt), cam->screen(pBot), cam->screen(botPt), cCore.alpha(.98f),
                              cBell.alpha(.96f), cBell.alpha(.96f));
                // Crisp sunlit upper crest & subtle dark ventral keel contour
                line(pTop, topPt, .95f * s, mix(cDors, trimCol, .48f).alpha(.78f));
                line(pBot, botPt, .85f * s, (primary * .42f).alpha(.75f));
            }
            pTop = topPt;
            pMid = midPt;
            pBot = botPt;
        }
        // Sculpted delicate nipping lips at the protruding snout tip!
        disc(P({24.2f + 1.8f * c.stroke, 1.4f + .6f * c.stroke}, 0.f, headPose), rx(2.0f, 1.6f, headPose), 1.9f * s,
             stripeCol.alpha(.92f), primary.alpha(.4f), a, 8);

        // 4. Crisp Multi-Coloured Curved Chevron Tropical Stripes clipped to the exact anatomical contour!
        for (int b = 0; b < 5; b++) {
            float bx = mix(-12.5f, 7.2f, float(b) / 4.f);
            float yt, yb, zt;
            sampleAngelY(bx, yt, yb, zt);
            float bw = (b % 2 == 0 ? 2.4f : 1.55f) * s * flankVis;
            Color bandC = (b == 4) ? trimCol : stripeCol;
            V2 tPt = P({bx - 1.8f, yt * .92f}, faceSign * zt * .78f, bodyPose);
            V2 mPt = P({bx + 2.5f, (yt + yb) * .5f}, faceSign * zt, bodyPose);
            V2 bPt = P({bx - 1.8f, yb * .92f}, faceSign * zt * .78f, bodyPose);
            line(tPt, mPt, bw, bandC.alpha(.88f * flankVis));
            line(mPt, bPt, bw, bandC.alpha(.88f * flankVis));
        }

        // 5. Curved Gill Operculum Arc + Signature Angelfish Cheek Spine + Regal Velvety Eye Mask!
        V2 gillTop = P({9.2f, -6.5f}, faceSign * 4.4f, headPose);
        V2 gillMid = P({7.4f, 1.5f}, faceSign * 4.8f, headPose);
        V2 gillBot = P({9.8f, 8.2f}, faceSign * 4.2f, headPose);
        line(gillTop, gillMid, 1.15f * s * flankVis, trimCol.alpha(.72f * flankVis));
        line(gillMid, gillBot, 1.15f * s * flankVis, trimCol.alpha(.72f * flankVis));
        // Characteristic Pomacanthidae backward-pointing cheek spine!
        line(gillBot, P({3.6f, 10.6f}, faceSign * 4.4f, bodyPose), 1.05f * s * flankVis,
             stripeCol.alpha(.86f * flankVis));

        float mTopY, mBotY, mZ;
        sampleAngelY(13.2f, mTopY, mBotY, mZ);
        V2 maskTop = P({12.4f, mTopY * .94f}, faceSign * mZ * .88f, headPose);
        V2 maskBot = P({14.6f, mBotY * .88f}, faceSign * mZ * .88f, headPose);
        line(maskTop, maskBot, 4.2f * s * flankVis, maskCol.alpha(.90f * flankVis));
        line(maskTop + V2{-1.3f * faceSign * s, 0.f}, maskBot + V2{-1.3f * faceSign * s, 0.f},
             1.05f * s * flankVis, trimCol.alpha(.76f * flankVis));

        // Translucent fluttering pectoral fin & delicate long twin pelvic streamers!
        float pecWave = std::sin(phase * 2.8f + c.id) * (3.f + 2.4f * (1.f - c.swimDrive));
        V2 pecRoot = P({6.8f, 4.2f}, faceSign * 5.0f, bodyPose);
        V2 pecTop = P({-1.5f, 1.2f + pecWave * .4f}, faceSign * (6.8f + pecWave * .3f), bodyPose);
        V2 pecBot = P({-2.5f, 9.2f + pecWave * .5f}, faceSign * (6.8f + pecWave * .3f), bodyPose);
        mesh.triangle(cam->screen(pecRoot), cam->screen(pecTop), cam->screen(pecBot),
                      stripeCol.alpha(.58f), trimCol.alpha(.16f), trimCol.alpha(.12f));
        V2 pelv0 = P({5.5f, 14.8f}, 0.f, bodyPose);
        V2 pelv1 = P({-7.5f, 25.5f + std::sin(phase * 1.7f) * 2.4f}, swimWave * .55f, finPose);
        line(pelv0, pelv1, 1.35f * s, stripeCol.alpha(.84f));

        for (float side : {faceSign > 0.f ? -1.f : 1.f, faceSign > 0.f ? 1.f : -1.f}) {
            float vis = clamp(1.f + side * headPose.x * 2.f);
            V2 eyePos = P({13.8f, -2.8f}, side * 3.8f, headPose);
            disc(eyePos, rx(2.5f, 2.1f, headPose), 2.5f * s, stripeCol.alpha(.94f * vis),
                 maskCol.alpha(.6f * vis), a, 10);
            disc(eyePos, rx(1.42f, 1.28f, headPose), 1.42f * s, Color{.01f, .02f, .03f, .96f * vis},
                 Color{.01f, .02f, .03f, .8f * vis}, a, 8);
            disc(eyePos + V2{-.55f * s, -.55f * s}, .52f * s, .52f * s, Color{1.f, 1.f, .95f, .90f * vis},
                 Color{1, 1, 1, 0}, 0, 6);
        }
    } else if (c.species == Species::Lyretail) {
        // Showcase Multi-Coloured Sunburst Lyretail: sculpted torpedo-teardrop anatomical body with
        // inquisitive upturned snout, muscular undulating tail-stem, extravagant 9-ray flowing silk
        // lyre/veil tail, high billowing sail dorsal fin, long trailing pelvic ribbons & 3D yaw turns!
        float a = c.bodyPitch, cs = std::cos(a), sn = std::sin(a);
        auto yaw = [&](float lag) {
            float ang = swimmerYaw(c, lag);
            return V2{std::cos(ang), std::sin(ang)};
        };
        auto P = [&](V2 q, float z, V2 pose) {
            float x = q.x * pose.x + z * pose.y;
            return c.p + V2{x * cs - q.y * sn, x * sn + q.y * cs} * s;
        };
        auto rx = [&](float len, float thick, V2 pose) {
            return std::hypot(len * pose.x, thick * pose.y) * s;
        };
        V2 headPose = yaw(-.010f), bodyPose = yaw(.008f), tailRootPose = yaw(.042f);

        // Multi-hue tropical livery anchored directly to Ecosystem Studio colour selection (`col`)!
        auto hueShift = [](Color c, float rad) {
            float cs = std::cos(rad), sn = std::sin(rad);
            float k = (1.f - cs) / 3.f;
            float s3 = sn * .57735027f;
            float r = c.r * (cs + k) + c.g * (k - s3) + c.b * (k + s3);
            float g = c.r * (k + s3) + c.g * (cs + k) + c.b * (k - s3);
            float b = c.r * (k - s3) + c.g * (k + s3) + c.b * (cs + k);
            return Color{clamp(r, .015f, 1.4f), clamp(g, .015f, 1.4f), clamp(b, .015f, 1.4f)};
        };
        auto boostSat = [](Color c, float amt) {
            float lum = .299f * c.r + .587f * c.g + .114f * c.b;
            return Color{clamp(mix(lum, c.r, amt), .01f, 1.4f), clamp(mix(lum, c.g, amt), .01f, 1.4f),
                         clamp(mix(lum, c.b, amt), .01f, 1.4f)};
        };
        float reefSat = sim->biome == 4 ? .44f : .68f;
        float varHue = (float(int(c.id % 3u) - 1)) * .20f;
        Color chosen = boostSat(col, 1.28f) * reefSat;
        Color headCol = hueShift(chosen, varHue) * .92f;
        Color flankCol = hueShift(chosen, 2.15f + varHue * .4f) * .84f; // Contrasting iridescent mid-flank
        Color veilCol = hueShift(chosen, -1.05f + varHue * .4f) * .88f; // Deep triadic flowing silk veil
        Color tipCol = hueShift(chosen, .85f + varHue * .4f) * 1.12f;   // Luminous silk tips & dorsal crest

        float beat = c.finWavePhase;
        float drive = c.swimDrive;
        float flare = .73f + .52f * drive;
        float lift = c.veilLift * bodyPose.x;
        float tailRootY = std::sin(beat - 2.6f) * (.5f + 2.2f * drive);

        // 1. Extravagant Multi-Lobed Flowing Lyre / Veil Tail anchored to the flexing muscular tail-stem!
        float tailRootZ = std::sin(beat - 2.6f) * (1.2f + 3.f * drive);
        V2 tRoot = P({-19.5f, tailRootY}, tailRootZ, tailRootPose);
        constexpr int tRays = 9;
        std::array<V2, tRays> prevPts;
        prevPts.fill(tRoot);
        constexpr int tSteps = 6;
        for (int st = 1; st <= tSteps; st++) {
            float f = float(st) / float(tSteps);
            V2 stPose = yaw(.042f + .088f * f);
            std::array<V2, tRays> curPts{};
            for (int r = 0; r < tRays; r++) {
                float u = (float(r) / float(tRays - 1) - .5f) * 2.f;
                float edgeLyre = std::abs(u);
                float rayLen = (25.f + 28.f * edgeLyre * edgeLyre) * (.92f + .16f * flare);
                float x = -19.5f - rayLen * f;
                // Power travels from the caudal wrist into the veil. The long outer rays
                // follow pitch changes later than the shorter centre rays.
                float lag = f * (2.85f + 1.6f * edgeLyre);
                float wave = std::sin(beat - 2.6f - lag + u * f * .8f);
                float fanY = u * (6.2f + 18.f * std::pow(f, .8f) * flare) +
                             mix(tailRootY, wave * (1.7f + 5.4f * drive), f) +
                             lift * f * f * (5.f + 8.f * edgeLyre);
                float waveZ = mix(tailRootZ, wave * (3.f + 6.f * drive), f);
                curPts[size_t(r)] = P({x, fanY}, waveZ, stPose);
            }
            for (int r = 0; r < tRays; r++) {
                float u = (float(r) / float(tRays - 1) - .5f) * 2.f;
                float edgeLyre = std::abs(u);
                Color segC0 = mix(mix(headCol, veilCol, f * .85f), tipCol, std::max(0.f, f * 1.4f - .45f));
                if (r > 0) {
                    float midU = std::abs((u + ((float(r - 1) / float(tRays - 1) - .5f) * 2.f)) * .5f);
                    float a0 = (.66f - .32f * (f - 1.f / tSteps)) * (.72f + .28f * midU);
                    float a1 = (.66f - .32f * f) * (.72f + .28f * midU);
                    mesh.triangle(cam->screen(prevPts[size_t(r - 1)]), cam->screen(prevPts[size_t(r)]),
                                  cam->screen(curPts[size_t(r)]), segC0.alpha(a0), segC0.alpha(a0),
                                  segC0.alpha(a1));
                    mesh.triangle(cam->screen(prevPts[size_t(r - 1)]), cam->screen(curPts[size_t(r)]),
                                  cam->screen(curPts[size_t(r - 1)]), segC0.alpha(a0), segC0.alpha(a1),
                                  segC0.alpha(a1));
                }
                float rayW = (edgeLyre > .85f ? 1.85f : .78f) * (1.f - .52f * f) * s;
                Color rayCol = edgeLyre > .85f ? mix(veilCol, tipCol, f) : segC0;
                line(prevPts[size_t(r)], curPts[size_t(r)], rayW,
                     rayCol.alpha((edgeLyre > .85f ? .88f : .48f) * (1.f - .28f * f)));
            }
            if (st == tSteps)
                for (int r = 1; r < tRays; r++)
                    line(curPts[size_t(r - 1)], curPts[size_t(r)], 1.05f * s, tipCol.alpha(.68f));
            prevPts = curPts;
        }

        // 2. High Billowing Sail Dorsal Fin (with delicate anterior crest spines) & Flowing Ventral Veil Fin!
        for (float side : {-1.f, 1.f}) {
            constexpr int sSegs = 10;
            V2 pBase{}, pTop{};
            for (int k = 0; k <= sSegs; k++) {
                float u = float(k) / float(sSegs);
                float bx = mix(8.5f, -15.5f, u);
                float by = side * (side == -1.f ? (8.8f - 5.2f * u) : (7.6f - 4.4f * u));
                float sailH = side == -1.f ? (12.f + 17.5f * std::sin(std::pow(u, .62f) * pi * .88f) * flare)
                                           : (8.5f + 13.f * std::sin(std::pow(u, .68f) * pi * .86f) * flare);
                float sx = mix(4.5f, -33.f, std::pow(u, .92f));
                float ripple = std::sin(beat - u * 5.2f) * (1.5f + 2.1f * drive) * u + lift * u * 3.f;
                V2 bPt = P({bx, by}, 0.f, bodyPose);
                V2 tPt = P({sx, side * (std::abs(by) + sailH) + ripple}, ripple * .8f, yaw(.015f + .068f * u));
                Color cIn = mix(headCol, flankCol, u * .65f);
                Color cOut = mix(veilCol, tipCol, .32f + .58f * u);
                if (k > 0) {
                    mesh.triangle(cam->screen(pBase), cam->screen(pTop), cam->screen(bPt),
                                  cIn.alpha(.80f), cOut.alpha(.48f), cIn.alpha(.78f));
                    mesh.triangle(cam->screen(bPt), cam->screen(pTop), cam->screen(tPt),
                                  cIn.alpha(.78f), cOut.alpha(.48f), cOut.alpha(.44f));
                    line(bPt, tPt, (k <= 3 && side < 0.f ? 1.15f : .70f) * s,
                         (k <= 3 && side < 0.f ? tipCol : cOut).alpha(.55f));
                    line(pTop, tPt, 1.35f * s, tipCol.alpha(.86f));
                }
                pBase = bPt;
                pTop = tPt;
            }
        }

        // 3. Sculpted Sleek Torpedo-Teardrop Reef Body (14-station contoured profile: inquisitive upturned
        //    snout -> arched muscular shoulder -> sleek tapered flank -> slender undulating caudal wrist!).
        struct LyreStation {
            float x, yTop, yBot, zThick;
        };
        static constexpr std::array<LyreStation, 14> lyreProf = {{
            { 22.0f, -1.2f,  1.2f, 1.1f}, // Upturned inquisitive snout & coral lips
            { 18.8f, -3.6f,  3.2f, 2.4f}, // Sculpted nose bridge & lower jaw
            { 14.5f, -6.4f,  5.2f, 3.6f}, // Forehead & eye brow
            {  9.8f, -9.2f,  7.4f, 4.6f}, // Arched muscular shoulder & rounded chest
            {  4.2f, -10.4f, 8.4f, 5.2f}, // Peak dorsal arch & belly
            { -1.5f, -9.2f,  7.8f, 4.8f}, // Sleek mid-body
            { -6.8f, -7.2f,  6.2f, 4.0f}, // Tapering flank
            {-11.2f, -5.0f,  4.4f, 3.0f}, // Narrowing rear body
            {-14.8f, -3.4f,  3.1f, 2.2f}, // Slender caudal peduncle start
            {-17.4f, -2.5f,  2.4f, 1.6f}, // Pinched undulating tail wrist
            {-19.2f, -2.6f,  2.5f, 1.3f}, // Flaring tail root
            {-20.4f, -3.2f,  3.2f, 1.1f},
            {-21.0f, -3.6f,  3.6f, 1.0f},
            {-21.4f, -3.8f,  3.8f, 0.9f},
        }};
        // Keep the chest solid head-on. Crossfade the two flanks as the body turns.
        float front = clamp(1.f - std::abs(bodyPose.x) * 2.6f);
        if (front > 0.f)
            disc(c.p, 5.2f * s, 9.4f * s, (headCol * 1.18f).alpha(front),
                 (headCol * .72f).alpha(front * .85f), a, 20);
        float faceSign = clamp(bodyPose.x * 3.8f, -1.f, 1.f);
        float flankVis = clamp(std::abs(bodyPose.x) * 1.3f, 0.f, 1.f);
        V2 pTop{}, pMid{}, pBot{};
        for (size_t k = 0; k < lyreProf.size(); k++) {
            float u = float(k) / float(lyreProf.size() - 1);
            V2 stPose = yaw(mix(-.012f, .046f, u));
            float flex = std::sin(beat - u * 3.f) * u * u;
            float zFlex = flex * (1.2f + 3.f * drive);
            float xm = lyreProf[k].x, yt = lyreProf[k].yTop, yb = lyreProf[k].yBot, zt = lyreProf[k].zThick;
            yt += flex * (.5f + 2.2f * drive);
            yb += flex * (.5f + 2.2f * drive);
            float ym = (yt + yb) * .5f;
            V2 topPt = P({xm, yt}, zFlex, stPose);
            V2 midPt = P({xm, ym}, zFlex + faceSign * zt * .92f, stPose);
            V2 botPt = P({xm, yb}, zFlex, stPose);
            // Smooth multi-hue head-to-tail coral-orange -> iridescent turquoise -> ruby-violet gradient!
            auto sstep = [](float e0, float e1, float x) {
                float t = clamp((x - e0) / (e1 - e0));
                return t * t * (3.f - 2.f * t);
            };
            Color coreC = mix(headCol * 1.15f, flankCol, sstep(.18f, .58f, u));
            coreC = mix(coreC, veilCol, sstep(.62f, .96f, u));
            Color dorsC = mix(coreC * 1.25f, tipCol, .24f * (1.f - u));
            Color bellC = mix(coreC * .65f, headCol * .75f, .25f * (1.f - u));
            if (k > 0) {
                mesh.triangle(cam->screen(pTop), cam->screen(pMid), cam->screen(topPt), dorsC.alpha(.98f),
                              coreC.alpha(.98f), dorsC.alpha(.98f));
                mesh.triangle(cam->screen(topPt), cam->screen(pMid), cam->screen(midPt), dorsC.alpha(.98f),
                              coreC.alpha(.98f), coreC.alpha(.98f));
                mesh.triangle(cam->screen(pMid), cam->screen(pBot), cam->screen(midPt), coreC.alpha(.98f),
                              bellC.alpha(.96f), coreC.alpha(.98f));
                mesh.triangle(cam->screen(midPt), cam->screen(pBot), cam->screen(botPt), coreC.alpha(.98f),
                              bellC.alpha(.96f), bellC.alpha(.96f));
                line(pTop, topPt, .92f * s, mix(dorsC, tipCol, .45f).alpha(.78f));
            }
            pTop = topPt;
            pMid = midPt;
            pBot = botPt;
        }
        // Sculpted inquisitive lips & curving iridescent gill cover!
        disc(P({21.8f, -.2f}, 0.f, headPose), rx(1.8f, 1.4f, headPose), 1.6f * s, tipCol.alpha(.88f),
             headCol.alpha(.35f), a, 8);
        line(P({9.8f, -5.2f}, faceSign * 4.5f, headPose), P({8.0f, 1.0f}, faceSign * 4.8f, headPose),
             1.15f * s * flankVis, tipCol.alpha(.76f * flankVis));
        line(P({8.0f, 1.0f}, faceSign * 4.8f, headPose), P({10.4f, 5.8f}, faceSign * 4.2f, headPose),
             1.15f * s * flankVis, tipCol.alpha(.76f * flankVis));

        // Shimmering contoured iridescent flank bands following the tapered body!
        line(P({11.5f, -4.4f}, faceSign * 4.3f, bodyPose), P({-13.5f, -2.0f}, faceSign * 2.8f, bodyPose),
             2.1f * s * flankVis, tipCol.alpha(.82f * flankVis));
        line(P({7.5f, 2.2f}, faceSign * 4.8f, bodyPose), P({-14.5f, 1.2f}, faceSign * 2.6f, bodyPose),
             1.9f * s * flankVis, veilCol.alpha(.80f * flankVis));
        // Long trailing silk pelvic ribbons streaming beneath the chest!
        V2 pr0 = P({6.5f, 7.6f}, 0.f, bodyPose);
        V2 pr1 = P({-5.5f, 16.5f + std::sin(phase * 2.0f) * 2.f}, tailRootZ * .45f, yaw(.025f));
        V2 pr2 = P({-16.5f, 20.5f + std::sin(phase * 2.0f - 1.6f) * 3.4f}, tailRootZ * .85f, tailRootPose);
        line(pr0, pr1, 1.75f * s, veilCol.alpha(.82f));
        line(pr1, pr2, 1.0f * s, tipCol.alpha(.68f));

        // Fluttering translucent pectoral fan!
        float pecWave = std::sin(phase * 3.0f + c.id) * 3.2f;
        V2 pec0 = P({6.2f, 2.4f}, faceSign * 4.8f, bodyPose);
        V2 pec1 = P({-3.8f, -.2f + pecWave * .4f}, faceSign * (6.4f + pecWave * .3f), bodyPose);
        V2 pec2 = P({-4.8f, 7.4f + pecWave * .5f}, faceSign * (6.4f + pecWave * .3f), bodyPose);
        mesh.triangle(cam->screen(pec0), cam->screen(pec1), cam->screen(pec2),
                      tipCol.alpha(.62f), veilCol.alpha(.18f), veilCol.alpha(.14f));
        // Jewel-like eyes with sunlit golden iris ring & bright catchlight!
        for (float side : {faceSign > 0.f ? -1.f : 1.f, faceSign > 0.f ? 1.f : -1.f}) {
            float vis = clamp(1.f + side * headPose.x * 2.f);
            V2 eyePos = P({14.8f, -2.4f}, side * 3.5f, headPose);
            disc(eyePos, rx(2.4f, 2.0f, headPose), 2.4f * s, tipCol.alpha(.94f * vis),
                 headCol.alpha(.55f * vis), a, 10);
            disc(eyePos, rx(1.35f, 1.22f, headPose), 1.35f * s, Color{.01f, .02f, .03f, .96f * vis},
                 Color{.01f, .02f, .03f, .8f * vis}, a, 8);
            disc(eyePos + V2{-.55f * s, -.55f * s}, .52f * s, .52f * s, Color{1.f, 1.f, .95f, .90f * vis},
                 Color{1, 1, 1, 0}, 0, 6);
        }
    } else {
        float a = c.bodyPitch, cs = std::cos(a), sn = std::sin(a);
        bool whaleDepth = sim->biome == 6;
        bool onBone = whaleDepth && c.bonePatch >= 0 && c.bonePatch < int(sim->bonePatches.size());
        size_t shrimpStart = mesh.vertices.size();
        auto shrimpLine = [&](V2 p0, V2 p1, float w, Color col0) {
            if (!whaleDepth) {
                line(p0, p1, w, col0);
                return;
            }
            V2 d = p1 - p0;
            float len = length(d);
            if (len < .001f)
                return;
            V2 n = V2{-d.y, d.x} * (.5f * w / len);
            V2 a0 = cam->screen(p0 - n), a1 = cam->screen(p0 + n);
            V2 b0 = cam->screen(p1 - n), b1 = cam->screen(p1 + n);
            mesh.triangle(a0, a1, b0, col0, col0, col0);
            mesh.triangle(a1, b1, b0, col0, col0, col0);
        };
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
        float flex = c.stroke;
        Color shell = mix(col, Color{.58f, .74f, .72f}, .18f) * (.9f + .1f * std::abs(head.x));
        std::array<float, 2> sides = head.x >= 0 ? std::array<float, 2>{-1, 1} : std::array<float, 2>{1, -1};
        if (sim->biome == 6 || sim->biome == 0) {
            float supportY = onBone ? (sim->bonePatches[size_t(c.bonePatch)].p.y +
                                       c.boneShiftOffset * std::sin(sim->bonePatches[size_t(c.bonePatch)].slope))
                                    : sim->surfaceFloor(c.p.x, c.depth);
            float h = std::max(0.f, supportY - c.p.y - 7.5f * s);
            float contact = clamp(1.f - h / (32.f * s));
            if (contact > .02f) {
                float sr = (14.f + 5.f * (1.f - contact)) * s;
                float sy = (3.4f + 1.4f * (1.f - contact)) * s;
                disc({c.p.x, supportY + 1.f * s}, sr, sy, Color{.001f, .002f, .004f, .52f * contact * contact},
                     Color{.001f, .002f, .004f, 0.f}, 0.f, 16);
            }
        } else if (sim->biome == 2 && !c.swimming && c.depthStage == 0) {
            float supportY = sim->massifSurface(c.p.x);
            float h = std::abs(supportY - (c.p.y + 7.5f * s));
            float contact = clamp(1.f - h / (18.f * s));
            if (contact > .05f)
                disc({c.p.x, supportY + 1.f * s}, 12.f * s, 3.0f * s,
                     Color{.001f, .002f, .004f, .45f * contact * contact}, Color{.001f, .002f, .004f, 0.f}, a, 12);
        }
        if (whaleDepth) {
            float ga = .04f * mix(.04f, .98f, c.whaleGlow);
            disc(c.p, 11.f * s, 11.f * s, col.alpha(ga), col.alpha(0), 0.f, 12);
            disc(c.p, 21.f * s, 21.f * s, col.alpha(ga * .32f), col.alpha(0), 0.f, 12);
        } else {
            glow(c.p, 24 * s, col.alpha(.04f));
        }
        // Tail and legs sit behind the translucent shell. Tail yaw follows the
        // head, with a small curl that accompanies the turn's braking stroke.
        // Curl a jointed abdomen at constant length. The swimmerets, shell
        // plates and tail fan all attach to the same moving joints.
        std::array<V2, 7> abdomen{};
        abdomen[0] = {0, 1};
        for (int j = 1; j <= 6; ++j) {
            float f = (j - .5f) / 6.f;
            abdomen[j] = abdomen[j - 1] + rotate({-3.25f, 0}, -f * (.64f + flex * 1.04f));
        }
        V2 tail = P(abdomen[6], 0, tailPose), tailRoot = P(abdomen[5], 0, yaw(.033f));
        for (int j = 0; j < 5; j++) {
            float spread = (j - 2) * (2.35f + .8f * flex);
            V2 local = abdomen[6] + rotate({-(7 + std::sin(j * pi / 4) * 3), spread * .65f}, -.18f - 1.3f * flex);
            V2 tip = P(local, spread, tailPose);
            mesh.triangle(cam->screen(tailRoot), cam->screen(tip), cam->screen(tail), col.alpha(.32f),
                          col.alpha(.04f), col.alpha(.12f));
            shrimpLine(tail, tip, .5f * s, col.alpha(.42f));
        }
        for (int j = 0; j < 5; j++) {
            float f = j / 5.f;
            V2 pose = yaw(.008f + f * .025f);
            V2 local = abdomen[j];
            for (float side : sides) {
                float kick = std::sin(phase * 2 - j * .9f + side) * (1.f + 1.5f * c.swimDrive);
                float visibility = .65f + .25f * side * pose.x;
                V2 root = P(local, side * 2, pose);
                V2 knee = P(local + V2{-2 + kick, 4 - f}, side * (5 - f), pose);
                V2 tip = P(local + V2{-6 + kick, 7 - f * 2}, side * (7 - f * 2), pose);
                shrimpLine(root, knee, .6f * s, col.alpha(.5f * visibility));
                shrimpLine(knee, tip, .5f * s, col.alpha(.25f * visibility));
            }
        }
        // Draw from tail to head so the frontal carapace covers the abdomen
        // naturally as the shrimp turns toward the viewer.
        V2 previous = tailRoot;
        for (int j = 5; j >= 0; j--) {
            float f = j / 5.f;
            V2 pose = yaw(.008f + f * .025f);
            V2 q = P(abdomen[j], 0, pose);
            float angle = a - pose.x * f * (.53f + flex * .87f);
            disc(q, radius(4 - f * 1.4f, 2.7f - f * 1.1f, pose), (4 - f * 1.9f) * s, col.alpha(.19f),
                 (shell * 1.3f).alpha(.36f), angle, 16);
            shrimpLine(previous, q, .6f * s, (col * 1.5f).alpha(.5f));
            previous = q;
        }
        // Forward-facing feeding legs (chelipeds and maxillipeds) tucked beneath
        // the thorax, flexing more briskly while grazing on bone or sediment.
        auto feedingLegs = [&](float side) {
            float visibility = .6f + .3f * side * head.x;
            float tuck = clamp(c.swimDrive * 2.5f);
            bool spirePerched = sim->biome == 2 && !c.swimming &&
                                (c.depthStage >= 1 || c.p.y >= sim->massifSurface(c.p.x) - 26.f);
            bool rockGrazing = (sim->biome == 6 && c.bonePatch >= 0 && !c.swimming) || spirePerched;
            float boutU = clamp((std::sin(t * .95f + c.id * 2.3f) + .35f) * 2.f);
            float activeBout = rockGrazing ? boutU * boutU * (3.f - 2.f * boutU) : 0.f;
            constexpr std::array<std::array<float, 9>, 3> layout = {{
                {2.0f, 3.2f, 2.3f, 6.8f, 7.3f, 4.4f, 12.6f, 5.6f, 2.7f},
                {4.8f, 3.0f, 2.1f, 9.6f, 6.4f, 3.6f, 14.8f, 4.3f, 2.1f},
                {7.6f, 2.3f, 1.7f, 11.6f, 4.6f, 2.7f, 15.6f, 2.6f, 1.5f},
            }};
            for (int j = 0; j < 3; j++) {
                const auto &leg = layout[j];
                float offset = j * 1.4f + side;
                float grazePick = std::sin(phase * 4.4f + offset) * (1.85f + .35f * j) * activeBout;
                float pick = rockGrazing
                                 ? grazePick
                                 : mix(std::sin(phase * 2.6f + offset) * 1.35f,
                                       std::sin(phase * 1.2f + offset) * .6f, tuck);
                float reachDown = rockGrazing ? (1.45f * activeBout) : 0.f;
                V2 root = P({leg[0], leg[1]}, side * leg[2], head);
                V2 knee = P({leg[3] + pick * .45f, leg[4] + reachDown * .45f - tuck * (1.45f - j * .2f)},
                            side * leg[5], head);
                V2 tip = P({leg[6] + pick,
                            leg[7] + reachDown - tuck * (1.5f - j * .25f) + pick * (.35f - j * .25f)},
                           side * leg[8], head);
                shrimpLine(root, knee, .64f * s, col.alpha(.56f * visibility));
                shrimpLine(knee, tip, .5f * s, (shell * 1.25f).alpha(.5f * visibility));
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
                shrimpLine(P({botX0, c0[2]}, side * (c0[3] * .55f), head),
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
            shrimpLine(P({x0, carapace[i][1]}, 0, head), P({carapace[i + 1][0], carapace[i + 1][1]}, 0, head),
                       .65f * s, (shell * 1.45f).alpha(.48f));
        }
        V2 brow = P({9.0f, -4.2f}, 0, head), rostrumMid = P({14.8f, -4.0f}, 0, head),
           rostrumTip = P({20.5f, -4.7f}, 0, head), snoutBase = P({12.4f, -2.5f}, 0, head);
        mesh.triangle(cam->screen(brow), cam->screen(rostrumTip), cam->screen(snoutBase),
                      (shell * 1.25f).alpha(.34f), col.alpha(.06f), col.alpha(.2f));
        shrimpLine(brow, rostrumMid, .65f * s, (shell * 1.45f).alpha(.65f));
        shrimpLine(rostrumMid, rostrumTip, .5f * s, (shell * 1.35f).alpha(.55f));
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
            shrimpLine(P({9.6f, -1.9f}, side * 1.7f, head), eye, .75f * s, col.alpha(.58f * visibility));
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
                shrimpLine(antLast, q, .38f * s, (shell * 1.2f).alpha(.52f * (1 - f * .75f) * visibility));
                antLast = q;
            }
            // Long sweeping antennae rooted cleanly below the eye.
            V2 last = P({12.4f, -.1f}, side * 2.5f, feelers);
            for (int k = 1; k <= 13; k++) {
                float f = k / 13.f;
                float wave = std::sin(phase * .4f - f * 1.8f + side * .45f) * f * 1.8f;
                V2 q = P({12.4f + f * 27, -.1f - f * 2.2f + f * f * 1.6f + wave},
                         side * (2.5f + f * f * 12.5f), feelers);
                shrimpLine(last, q, .52f * s, col.alpha(.54f * (1 - f * .8f) * visibility));
                last = q;
            }
        }
        if (whaleDepth) {
            float zEnc = boneDepthBias + whaleZ(c.depth) + (onBone && !c.swimming ? 3.f : 0.f);
            for (size_t k = shrimpStart; k < mesh.vertices.size(); ++k)
                mesh.vertices[k].v = zEnc;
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
        float material = sim->biome == 5 ? 600.f : 1.f;
        return Vertex{screen.x, screen.y, texCoord.x + 731.f, texCoord.y + 193.f,
                      colour.r, colour.g, colour.b, -material - std::max(0.f, depth + 16.f)};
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
    if (sim->biome == 0) {
        // Receding 3D abyssal seafloor plane (open central silt basin + flanking basalt shelves).
        auto corner = [&](float x, float y) {
            V2 p = cam->screen({x, y});
            return Vertex{p.x, p.y, x, y, .003f, .007f, .012f, -750.f};
        };
        auto a = corner(left, 560), b = corner(right, 560);
        auto c = corner(left, bottom), d = corner(right, bottom);
        mesh.vertices.insert(mesh.vertices.end(), {a, b, c, c, b, d});
        return;
    }
    if (sim->biome == 2) {
        // Lower-level brooding abyssal mist shrouding the rift valley floor and distant spire bases.
        auto corner = [&](float x, float y) {
            V2 p = cam->screen({x, y});
            return Vertex{p.x, p.y, x, y, .004f, .007f, .011f, -755.f};
        };
        auto a = corner(left, 750), b = corner(right, 750);
        auto c = corner(left, bottom), d = corner(right, bottom);
        mesh.vertices.insert(mesh.vertices.end(), {a, b, c, c, b, d});
        return;
    }
    if (sim->biome == 6) {
        // A single receding plane. Bones intersect the bed in the depth bake.
        auto corner = [&](float x, float y) {
            V2 p = cam->screen({x, y});
            return Vertex{p.x, p.y, x, y, .003f, .005f, .007f, -700.f};
        };
        auto a = corner(left, 390), b = corner(right, 390);
        auto c = corner(left, bottom), d = corner(right, bottom);
        mesh.vertices.insert(mesh.vertices.end(), {a, b, c, c, b, d});
        return;
    }
    Color base = sim->biome == 2 ? Color{.0045f, .0060f, .0085f}
                                 : mix(Color{.006f, .009f, .011f}, paletteAt(palette).plants[0] * .025f, .35f);
    auto surfaceVertex = [&](V2 p, float depth, Color colour) {
        V2 screen = cam->screen(p);
        if (sim->biome == 5)
            depth = std::min(depth, 250.f);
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
    if (sim->biome == 5)
        kelpUnderstory();
}
void Scene::chimney(const Chimney &ch) {
    if (ch.background) {
        // Recessed distant volcanic formations across the abyssal rift (baked once into rockBg),
        // descending seamlessly into the lower abyssal mist.
        float x0 = 0.f;
        float x1 = sim->width + 16.f;
        float y0 = std::max(0.f, 1095.f - ch.height * 1.15f);
        float y1 = worldH + 20.f;
        V2 tl = cam->screen({x0, y0});
        V2 tr = cam->screen({x1, y0});
        V2 bl = cam->screen({x0, y1});
        V2 br = cam->screen({x1, y1});
        float code = -260.f;
        Vertex a{tl.x, tl.y, x0, y0, 1.f, 1.f, 1.f, code};
        Vertex b{tr.x, tr.y, x1, y0, 1.f, 1.f, 1.f, code};
        Vertex c{bl.x, bl.y, x0, y1, 1.f, 1.f, 1.f, code};
        Vertex d{br.x, br.y, x1, y1, 1.f, 1.f, 1.f, code};
        mesh.vertices.insert(mesh.vertices.end(), {a, b, c, c, b, d});
        return;
    }
    // 3D raymarched fractal volcanic massif: emit a single world-space bounding quad covering
    // the right-side hydrothermal towers, foreground spurs, and recessed rear ridges.
    float x0 = std::max(0.f, ch.base.x - 335.f);
    float x1 = std::min(sim->width + 16.f, ch.base.x + 855.f);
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
void Scene::distantVisitor() {
    DeepVisitor visit = sim->visitor;
    visit.age = std::max(0.f, visit.age + subTickOffset());
    float progress = visit.age / visit.duration;
    float direction = random01(visit.key + 2) < .5f ? -1.f : 1.f;
    float scale = .75f * (.88f + .23f * random01(visit.key + 3)) * std::min(1.f, sim->width / 1450.f);
    float beat = visit.age * .54f + .36f * std::sin(visit.age * .23f);
    float tilt = .09f * std::sin(visit.age * .093f);
    float centre = sim->width * .5f;
    float x = centre + direction * (progress - .5f) * (sim->width + 1450.f * scale);
    float y = 259.f + 86.f * random01(visit.key + 4) + 46.f * std::sin(visit.age * .096f);
    float veil = std::sin(pi * progress);
    // Both ends of the path clear the frame. Keep the nose visible as it
    // crosses the edge, then deepen the shadow as the whale comes closer.
    Color shade{.00006f, .00023f, .00042f, mix(.27f, .45f, veil * veil)};

    // A travelling bend grows towards the tail stock. The long flipper
    // banks on a much slower cycle and the flukes lag the last vertebra.
    auto spine = [&](float u) {
        float wave = std::sin(beat - 5.f * u);
        return V2{530.f - 1060.f * u, 15.f * std::cos(pi * u) + (4.f + 59.f * u * u * u) * wave};
    };
    auto screen = [&](V2 a) {
        V2 q = rotate(a, tilt) * scale;
        return cam->screen({x + direction * q.x, y + q.y});
    };
    // Combine the body and fins in a single local mask before softening
    // its outline. Overlapping sections only block the light once.
    constexpr int cols = 89, rows = 43;
    constexpr float step = 16.f;
    using Mask = std::array<std::array<float, cols>, rows>;
    Mask mask{}, horizontal{};
    auto fill = [&](V2 p, float radius) {
        float cx = (p.x + 64.f) / step + cols / 2, cy = p.y / step + rows / 2;
        float r = radius / step;
        for (int j = std::max(0, int(cy - r - 1)); j < rows && j <= cy + r + 1; ++j) {
            for (int i = std::max(0, int(cx - r - 1)); i < cols && i <= cx + r + 1; ++i) {
                float dx = i - cx, dy = j - cy;
                float coverage = clamp(.5f + r - std::sqrt(dx * dx + dy * dy));
                mask[j][i] = std::max(mask[j][i], coverage);
            }
        }
    };
    for (int i = 0; i <= 112; ++i) {
        float u = i / 112.f;
        float girth = 14.f + 83.f * std::sin(pi * std::pow(u, .66f)) + 37.f * std::exp(-9.f * u);
        girth *= std::sqrt(clamp(u * 14.f)) * (1.f - .36f * u);
        V2 p = spine(u);
        float dorsal = 34.f * std::exp(-std::pow((u - .64f) * 27.f, 2.f));
        fill(p, girth);
        if (dorsal > 1.f)
            fill(p - V2{0, girth + dorsal - 18.f}, 18.f);
    }
    float bank = 115.f + 45.f * std::sin(beat * .31f);
    float lag = 37.f * std::sin(beat - 5.8f);
    V2 shoulder = spine(.29f), tail = spine(1.f);
    for (int i = 0; i <= 36; ++i) {
        float u = i / 36.f;
        float taper = std::sqrt(1.f - u);
        V2 fin{-238.f * u, 54.f + bank * u + 26.f * std::sin(pi * u)};
        fill(shoulder + fin, 34.f * taper);
        for (float side : {-1.f, 1.f})
            fill(tail + V2{8.f - 128.f * u * u, (side * 78.f + lag) * u}, (23.f + 19.f * u) * taper);
    }

    // Separable blur in world units keeps the outline soft even at 4x
    // zoom. It also lets the thinner extremities disappear into the haze.
    constexpr float kernel[] = {1, 6, 15, 20, 15, 6, 1};
    for (int j = 0; j < rows; ++j)
        for (int i = 3; i < cols - 3; ++i)
            for (int k = 0; k < 7; ++k)
                horizontal[j][i] += mask[j][i + k - 3] * (kernel[k] / 64.f);
    std::array<Vertex, cols> last{}, row{};
    for (int j = 3; j < rows - 3; ++j) {
        for (int i = 3; i < cols - 3; ++i) {
            float coverage = 0;
            for (int k = 0; k < 7; ++k)
                coverage += horizontal[j + k - 3][i] * (kernel[k] / 64.f);
            V2 local{(i - cols / 2) * step - 64.f, (j - rows / 2) * step};
            row[i] = vertex(screen(local), shade.alpha(shade.a * coverage));
            if (i == 3 || j == 3 || row[i].a + row[i - 1].a + last[i].a + last[i - 1].a == 0.f)
                continue;
            mesh.vertices.insert(mesh.vertices.end(),
                                 {last[i - 1], row[i - 1], row[i], row[i], last[i], last[i - 1]});
        }
        last.swap(row);
    }
}

void Scene::whaleLayer(bool rear, const BoneCoverage &coverage) {
    auto v = [&](float x, float y) {
        V2 p = cam->screen({x, y});
        return Vertex{p.x, p.y, x, y, 1, 1, 1, rear ? -540.f : -545.f};
    };
    for (const auto &[x0, y0, x1, y1] : coverage[rear ? 0 : 1]) {
        Vertex a = v(x0, y0), b = v(x1, y0), c = v(x0, y1), d = v(x1, y1);
        mesh.vertices.insert(mesh.vertices.end(), {a, b, c, c, b, d});
    }
}
void Scene::osedax() {
    for (size_t i = 0; i < sim->bonePlumes.size(); ++i) {
        V2 root = sim->bonePlumes[i];
        float sway = clamp(sim->current(root).x * .034f, -.55f, .55f);
        uint32_t key = hash(sim->seed + 467u * i);
        float light = .018f;
        for (const auto &animal : sim->creatures) {
            V2 d = animal.p - root;
            float dz = whaleZ(animal.depth) + 25.f;
            float d2 = dot(d, d) + dz * dz;
            if (animal.cooldown <= 0 && d2 < 90000)
                light += animal.whaleGlow * (1.f - d2 / 90000.f) / (1.f + d2 * .00023f);
        }
        // Short, translucent gills pick up stray light like the bone underneath.
        Color gill = Color{.25f, .32f, .29f} * std::min(.16f, .018f + light * .22f);
        float growth = .36f + .36f * random01(key + 26);
        for (int j = -3; j <= 3; ++j) {
            float phase = random01(key + j) * 2 * pi;
            float h = (6 + 12 * random01(key + j + 10)) * whaleScale(sim->width) * growth;
            V2 a = root + V2{j * .55f, 2};
            for (int k = 1; k <= 6; ++k) {
                float f = k / 6.f;
                float wave = .16f * std::sin(phase + 4.f * f - renderTime * .68f);
                V2 b = root + V2{h * f * (.19f * j + f * (sway + wave)), 2 - h * f};
                line(a, b, .76f, (gill * (.36f + .47f * f)).alpha(.58f));
                a = b;
            }
            // Feathery gills stream from the tip of each tube.
            for (int k = -2; k <= 2; ++k) {
                float curl = .9f * std::sin(renderTime * .8f + phase + k);
                V2 tip = a + V2{1.35f * k + 4 * sway + curl, -growth * (7.f - .72f * k * k)};
                V2 mid = mix(a, tip, .52f) + V2{.54f * k, 0};
                line(a, mid, .88f, gill.alpha(.52f));
                line(mid, tip, .65f, gill.alpha(.32f));
            }
        }
    }
}
void Scene::octopusShadow(const Creature &c, float gap, float depthFade) {
    float s = creatureScale(c);
    if (s <= 0.f || gap >= 125.f * s || depthFade <= 0.f)
        return;
    // Flatten the mantle footprint along the ledge, including on the
    // underside of an overhang. It spreads and fades during lift-off.
    float height = std::max(0.f, gap / s);
    if (height < 58.f) {
        V2 n = sim->grottoNormal(c.p);
        float lift = height / 58.f;
        V2 tangent{-n.y, n.x};
        V2 centre = c.p - n * (gap + bodyRadius(c) + 6.f * s);
        centre += tangent * (dot(rotate({1, 0}, c.mantleAngle), tangent) * 9.f * s);
        V2 along = tangent * ((46.f + 15.f * lift) * s);
        V2 across = n * ((26.f + 24.f * lift) * s);
        Color shade{.76f * depthFade * (1.f - lift), 0, 0, -512.f};
        auto corner = [&](float u, float v) {
            return vertex(cam->screen(centre + along * u + across * v), shade, {u, v});
        };
        auto a = corner(-1, -1), b = corner(1, -1), d = corner(-1, 1), e = corner(1, 1);
        mesh.vertices.insert(mesh.vertices.end(), {a, b, d, d, b, e});
    }

    // Build one soft silhouette from all eight arms. Taking the strongest
    // occlusion at each sample avoids stacking dark stripes at crossings.
    // Project towards the local surface, then let world.frag trim the
    // result to the baked rock. Fade lifted tips out over a few arm widths.
    constexpr int half = 34, side = 2 * half + 1;
    float step = 4.f * s;
    V2 origin = c.p - V2{half * step, half * step};
    float mask[side][side]{};
    auto project = [&](V2 pt) {
        float distance = sim->grottoSDF(pt) / s;
        float weight = clamp((21.f - distance) / 16.f);
        if (weight > 0.f) {
            float reach = clamp(distance + 4.f, 0.f, 12.f) * clamp(weight * 4.f);
            pt = pt - sim->grottoNormal(pt) * (s * reach);
        }
        return std::pair{(pt - origin) / step, weight};
    };
    for (const auto &arm : c.arms) {
        auto [a, startWeight] = project(arm.pos.front());
        for (int k = 1; k < ArmChain::nodes; k += 2) {
            auto [b, endWeight] = project(arm.pos[k]);
            V2 ab = b - a;
            float invLen2 = 1.f / std::max(.0001f, dot(ab, ab));
            float f = (k - 1.f) / (ArmChain::nodes - 1);
            float r = mix(4.5f, 2.65f, f);
            int x0 = std::max(1, int(std::min(a.x, b.x) - r));
            int x1 = std::min(side - 2, int(std::max(a.x, b.x) + r));
            int y0 = std::max(1, int(std::min(a.y, b.y) - r));
            int y1 = std::min(side - 2, int(std::max(a.y, b.y) + r));
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x) {
                    V2 v = V2{float(x), float(y)} - a;
                    float u = clamp(dot(v, ab) * invLen2);
                    V2 d = v - ab * u;
                    float shade = clamp(1.f - dot(d, d) / (r * r));
                    float opacity = (.64f - .26f * f) * mix(startWeight, endWeight, u);
                    mask[y][x] = std::max(mask[y][x], shade * shade * opacity);
                }
            a = b;
            startWeight = endWeight;
        }
    }
    auto sample = [&](int x, int y) {
        V2 p = origin + V2{float(x), float(y)} * step;
        return vertex(cam->screen(p), {mask[y][x] * depthFade, 0, 0, -512.f}, {0, 0});
    };
    for (int y = 1; y < side; ++y)
        for (int x = 1; x < side; ++x) {
            if (mask[y - 1][x - 1] + mask[y - 1][x] + mask[y][x - 1] + mask[y][x] == 0.f)
                continue;
            Vertex a = sample(x - 1, y - 1), b = sample(x, y - 1), d = sample(x - 1, y), e = sample(x, y);
            mesh.vertices.insert(mesh.vertices.end(), {a, b, d, d, b, e});
        }
}

void Scene::grottoBubbles(float time) {
    // Reconstruct recent releases from simulation time, including those already
    // in flight when the habitat opens. The foreground lip hides their origin.
    constexpr float interval = 1.5f, minSpeed = 68.f;
    int latest = int(std::floor(time / interval));
    for (int batch = latest; batch >= latest - int(worldH / (minSpeed * interval)) - 2; --batch) {
        uint32_t key = hash(sim->seed + uint32_t(batch) * 179u);
        float elapsed = time - batch * interval - .8f * random01(key);
        float strength = random01(key + 1);
        float offset = random01(key + 2) - .5f;
        int count = 40 + int(104.f * strength);
        for (int i = 0; i < count; ++i) {
            auto r = [&](uint32_t n) { return random01(key + 16u * (i + 1) + n); };
            // A few fast, broad bubbles pull away from a wake of fine beads.
            float size = r(0);
            float radius = .85f + 2.45f * size * size * size * size;
            if (i < 1 + int(4.f * strength))
                radius += 3.f + 4.5f * r(1);
            float age = elapsed - r(2) * (radius > 3.5f ? .24f : .72f);
            float rise = age * (minSpeed + 11.f * radius + 10.f * r(3));
            if (rise < 0 || rise > worldH)
                continue;

            float h = rise / worldH;
            float phase = age * (3.3f + 1.8f * r(4)) + 2.f * pi * r(5);
            float drift = 38.f * std::sin(.58f * time - 5.f * h) +
                          18.f * std::sin(1.14f * time - 13.f * h);
            float spread = (r(6) + r(7) - 1.f) * (15.f + 105.f * h);
            float x = sim->width * .5f + offset * (22.f + 50.f * h) + spread +
                      clamp(h * 3.f) * drift + (2.f + radius) * std::sin(phase);
            V2 pos{x, worldH - rise};
            float light = sim->lairLight(pos, .36f) * (.78f + .65f * r(8));
            radius *= 1.f + .22f * h;
            // Padded quad for filtered highlights. RGB carries radius, light and wobble.
            mesh.glow(cam->screen(pos), 2.4f * radius * cam->scale(), {radius, light, std::cos(phase), -515.f});
        }
    }
}

void Scene::grottoLayer(bool background) {
    // Full-habitat quad dispatched to world.frag's 3D raymarched rocky sea-cave cavern
    // (code -500 = distant recessed twin-arch backdrop, code -505 = foreground interactive rocks & nooks).
    // No background ridge above the arch crowns. Clip the expensive
    // background pass there, including when zoomed into the skylight.
    float top = background ? 180.f : 0.f;
    V2 tl = cam->screen({0.f, top}), br = cam->screen({sim->width, worldH});
    float code = background ? -500.f : -505.f;
    Vertex a{tl.x, tl.y, 0.f, top, 1.f, 1.f, 1.f, code};
    Vertex b{br.x, tl.y, sim->width, top, 1.f, 1.f, 1.f, code};
    Vertex c{tl.x, br.y, 0.f, worldH, 1.f, 1.f, 1.f, code};
    Vertex d{br.x, br.y, sim->width, worldH, 1.f, 1.f, 1.f, code};
    mesh.vertices.insert(mesh.vertices.end(), {a, b, c, c, b, d});
    if (background)
        return;
    // Shadow only the rock underneath a nearby animal. The shader clips
    // these small soft footprints to the actual baked foreground.
    for (const auto &animal : sim->creatures) {
        if (animal.depth < .46f || animal.cooldown > 0)
            continue;
        float radius = bodyRadius(animal);
        float gap = sim->grottoSDF(animal.p) - radius;
        float depthFade = clamp((animal.depth - .46f) * 9.f);
        if (animal.species == Species::Octopus) {
            octopusShadow(animal, gap, depthFade);
            continue;
        }
        if (gap > 58.f)
            continue;
        float strength = .55f * clamp(1.f - gap / 58.f) * depthFade;
        V2 centre = animal.p - sim->grottoNormal(animal.p) * (gap + radius);
        mesh.glow(cam->screen(centre), (radius * 3.f + 12.f) * cam->scale(), {strength, 0, 0, -512.f});
    }
    for (const auto &den : sim->dens) {
        if (!den.available)
            continue;
        for (int i = 0; i < int(den.slots.size()); ++i)
            if (i != den.shell || !den.carrying())
                denShell(den, i);
    }
}

void Scene::denShell(const LairDen &den, int i) {
    V2 pt = den.shellPosition(i);
    uint32_t key = sim->seed + 791u * i + (den.floor.x < sim->width * .5f ? 0u : 311u);
    float size = 4.6f + 2.1f * random01(key);
    float tilt = std::atan2(den.normal.x, -den.normal.y) + (random01(key + 1) - .5f) * .7f;
    float light = .15f + .58f * sim->lairLight(pt, .8f);
    if (den.carrying() && i == den.shell) {
        float turn = std::sin(pi * (den.timer - LairDen::pickup) / LairDen::carryDuration);
        tilt += .8f * turn;
        light += .20f * turn;
    } else {
        disc(pt - den.normal * 2.f, size * 1.6f, size * .62f, Color{.002f, .004f, .008f, .6f},
             Color{0, 0, 0, 0}, tilt, 12);
    }
    Color chalk = mix(Color{.74f, .38f, .22f}, Color{.82f, .79f, .55f}, random01(key + 2)) * light;
    // Small fan shells with a darker hinge and radiating flutes.
    disc(pt, size, .58f * size, chalk.alpha(.92f), (chalk * .44f).alpha(.9f), tilt, 12);
    V2 hinge = pt + rotate({0, size * .48f}, tilt);
    for (int k = -2; k <= 2; ++k) {
        float x = k * .38f;
        V2 lip = pt + rotate({x, -.54f * std::sqrt(1.f - x * x)}, tilt) * size;
        line(hinge, lip, .82f, (chalk * 1.8f).alpha(.62f));
    }
}

void Scene::reefLayer(bool background) {
    // Full-habitat quad dispatched to world.frag's cached 3D coral reef G-buffer (Biome 4).
    V2 tlW = cam->world({-4.f, -4.f});
    V2 brW = cam->world({float(cam->width) + 4.f, float(cam->height) + 4.f});
    float code = background ? reefBackdrop : reefShelf;
    V2 tl{-4.f, -4.f}, tr{float(cam->width) + 4.f, -4.f}, bl{-4.f, float(cam->height) + 4.f},
        br{float(cam->width) + 4.f, float(cam->height) + 4.f};
    Vertex a{tl.x, tl.y, tlW.x, tlW.y, 1.f, 1.f, 1.f, code};
    Vertex b{tr.x, tr.y, brW.x, tlW.y, 1.f, 1.f, 1.f, code};
    Vertex c{bl.x, bl.y, tlW.x, brW.y, 1.f, 1.f, 1.f, code};
    Vertex d{br.x, br.y, brW.x, brW.y, 1.f, 1.f, 1.f, code};
    mesh.vertices.insert(mesh.vertices.end(), {a, b, c, c, b, d});
}
void Scene::coral(const CoralColony &colony) {
    // Procedural 3D-shaded living coral colonies (Staghorn Acropora, Cauliflower Pocillopora,
    // Foliose Plate Rosettes, and Swaying Gorgonian Sea Fans) in rich linear HDR colour!
    struct CoralSwatch {
        Color shadow, lit, tip;
    };
    static constexpr std::array<CoralSwatch, 7> swatches = {{
        {{.040f, .022f, .006f}, {.245f, .148f, .042f}, {.56f, .50f, .36f}}, // 0: Golden-Ochre Staghorn (reef2.jpg)
        {{.048f, .009f, .018f}, {.265f, .048f, .092f}, {.52f, .22f, .29f}}, // 1: Deep Raspberry Coral-Rose (reef1.jpg)
        {{.052f, .016f, .006f}, {.285f, .105f, .036f}, {.56f, .36f, .20f}}, // 2: Warm Terracotta / Apricot (reef3.jpg)
        {{.032f, .012f, .052f}, {.148f, .056f, .215f}, {.42f, .28f, .52f}}, // 3: Deep Reef Amethyst-Plum
        {{.042f, .025f, .008f}, {.225f, .138f, .048f}, {.52f, .44f, .28f}}, // 4: Honey-Amber Foliose Plate
        {{.008f, .042f, .042f}, {.038f, .175f, .158f}, {.28f, .48f, .42f}}, // 5: Reef Jade-Turquoise
        {{.045f, .008f, .022f}, {.245f, .038f, .088f}, {.48f, .18f, .26f}}, // 6: Deep Crimson Sea Fan
    }};
    const auto &sw = swatches[size_t(colony.colorIndex % 7)];
    Color fogCol{.004f, .078f, .172f};
    float fogAmt = colony.foreground ? clamp((1.f - colony.depth) * .22f, 0.f, .14f)
                                     : clamp(.84f - colony.depth * .36f, .58f, .82f);
    auto tintFog = [&](Color c) { return mix(c, fogCol, fogAmt); };
    Color cShad = tintFog(sw.shadow);
    Color cLit = tintFog(sw.lit);
    Color cTip = tintFog(sw.tip);

    float s = colony.scale;
    V2 root{colony.x, colony.y};
    // Footprints of staghorn thickets, bushes, plate rosettes and sea fans.
    constexpr V2 footprints[] = {{56, 32}, {43, 23}, {68, 21}, {19, 14}};
    V2 foot = footprints[std::clamp(colony.type, 0, 3)] * s;
    disc(root + V2{-3.f, 3.f} * s, foot.x * 1.22f, foot.y, Color{.001f, .004f, .009f, .92f},
         Color{.002f, .008f, .016f, 0.f}, 0.f, 20);
    size_t first = mesh.vertices.size();

    uint32_t g = colony.genome;
    auto rnd = [&](uint32_t salt) { return random01(hash(g ^ (salt * 2654435761u))); };

    if (colony.type == 0) {
        // Type 0: Fine, intricately branched Staghorn (Acropora — reef2/3.jpg) with delicate tapering twigs,
        // lateral side-spurs, shadowed rear thicket depth, and crisp tiny pale-ivory growing tips!
        auto drawLimb = [&](auto &self, V2 p0, float ang, float len, float rad, int depth, float backDim,
                            uint32_t salt) -> void {
            float bend = (rnd(salt + 1) - .5f) * .46f;
            V2 mid = p0 + rotate({len * .52f, 0.f}, ang + bend * .48f);
            V2 p1 = mid + rotate({len * .50f, 0.f}, ang + bend);
            float hLight = clamp((float(depth) + .35f) / 4.2f);
            Color baseC = mix(cShad, cLit, (.16f + .70f * hLight) * backDim);
            Color ridgeC = mix(cLit, cTip, (.16f + .40f * hLight) * backDim);
            // A single rounded branch picks up a continuous highlight across
            // the bend. The rear thicket stays in the shade of the tips.
            Color stem = mix(baseC, ridgeC, .48f * backDim);
            line(p0, mid, rad * 1.95f, stem.alpha(.98f));
            line(mid, p1, rad * 1.65f, stem.alpha(.98f));
            if (rad > 1.3f * s)
                disc(mid, rad * .88f, rad * .88f, stem, baseC.alpha(.72f), 0.f, 7);

            // Delicate lateral side-spur twiglets budding off intermediate branches (authentic Acropora detail!).
            if (depth >= 1 && depth <= 2 && rnd(salt + 5) < .58f) {
                float spurSide = (rnd(salt + 6) < .5f) ? -1.f : 1.f;
                float spurAng = ang + bend * .5f + spurSide * (.58f + rnd(salt + 7) * .25f);
                spurAng = mix(spurAng, -pi * .5f, .24f);
                float spurLen = len * (.46f + rnd(salt + 8) * .22f);
                self(self, mid, spurAng, spurLen, std::max(.95f * s, rad * .62f), depth + 2, backDim,
                     salt * 43u + 19u);
            }

            if (depth >= 4 || len < 9.5f * s) {
                Color tipC = mix(cShad, cTip, backDim);
                disc(p1, rad * 1.05f, rad * 1.05f, tipC.alpha(.98f), ridgeC.alpha(.68f), 0.f, 8);
                disc(p1 + V2{-rad * .22f, -rad * .26f}, rad * .50f, rad * .50f,
                     (tipC * 1.35f).alpha(.80f * (1.f - fogAmt * .65f)), tipC.alpha(0.f), 0.f, 6);
                return;
            }
            int kids = (depth == 0) ? (rnd(salt + 2) < .55f ? 2 : 3) : (rnd(salt + 3) < .62f ? 2 : 3);
            for (int k = 0; k < kids; k++) {
                float spread = kids == 2 ? (k == 0 ? -.44f : .44f) : ((k - 1) * .50f);
                float childAng = ang + bend + spread + (rnd(salt + 10 + uint32_t(k) * 7) - .5f) * .30f;
                childAng = mix(childAng, -pi * .5f + colony.lean * .5f, .20f);
                float childLen = len * (.66f + rnd(salt + 20 + uint32_t(k) * 5) * .22f);
                float childRad = std::max(.95f * s, rad * .72f);
                self(self, p1, childAng, childLen, childRad, depth + 1, backDim,
                     salt * 31u + uint32_t(k) * 13u + 7u);
            }
        };
        for (int layer = 0; layer < 2; layer++) {
            bool isRear = (layer == 0);
            int trunks = isRear ? 4 : (4 + int(rnd(2) * 2.5f));
            for (int i = 0; i < trunks; i++) {
                float u = trunks > 1 ? (float(i) / float(trunks - 1) - .5f) * 2.f : 0.f;
                uint32_t stem = uint32_t(layer * 19 + i);
                V2 start = root + V2{u * (isRear ? 25.f : 19.f) + 4.f * (rnd(140 + stem) - .5f),
                                     (isRear ? -2.f : 5.f) + 7.f * (rnd(180 + stem) - .5f)} * s;
                float ang = -pi * .5f + colony.lean + u * (isRear ? .68f : .56f) +
                            (rnd(40 + uint32_t(layer * 19 + i)) - .5f) * .20f;
                float len = (isRear ? 28.f : (32.f + rnd(60 + uint32_t(i)) * 22.f)) * s;
                float rad = (isRear ? 2.9f : (3.3f + rnd(80 + uint32_t(i)) * 1.1f)) * s;
                // Older skeleton flares out where the stems fuse to the rock.
                V2 fork = start + rotate({rad * 4.f, 0}, ang);
                mesh.triangle(cam->screen(fork), cam->screen(start + V2{-2.4f, 1.f} * rad),
                              cam->screen(start + V2{2.1f, 1.f} * rad), cLit, cShad, cShad);
                drawLimb(drawLimb, start, ang, len, rad, 0, isRear ? .50f : 1.f,
                         uint32_t(layer * 311 + i * 97 + 13));
            }
        }
    } else if (colony.type == 1) {
        // Type 1: Fine Branching Cauliflower / Pocillopora Bush (reef1.jpg coral-rose & peach fine clusters!)
        disc(root + V2{0.f, -14.f * s}, 30.f * s, 19.f * s, (cShad * .60f).alpha(.95f), cShad.alpha(0.f), 0.f, 16);
        auto drawTwig = [&](auto &self, V2 p0, float ang, float len, float w, int depth, float bright,
                            uint32_t salt) -> void {
            V2 p1 = p0 + rotate({len, 0.f}, ang);
            Color segC = mix(cShad * .70f, cLit, (.18f + .68f * bright) * (.55f + .16f * float(depth)));
            line(p0, p1, w, segC.alpha(.95f));
            if (depth >= 2 || len < 5.5f * s) {
                float r = std::max(1.25f * s, w * .85f);
                Color tipC = mix(cLit, cTip, .35f + .55f * bright);
                disc(p1, r * 1.15f, r * .95f, tipC.alpha(.96f), segC.alpha(.50f), ang, 7);
                disc(p1 + V2{-r * .24f, -r * .28f}, r * .48f, r * .44f, cTip.alpha(.84f * bright),
                     cTip.alpha(0.f), 0.f, 6);
                return;
            }
            int kids = rnd(salt + 1) < .55f ? 2 : 3;
            for (int k = 0; k < kids; k++) {
                float sp = kids == 2 ? (k == 0 ? -.42f : .42f) : ((k - 1) * .46f);
                float cAng = ang + sp + (rnd(salt + 5 + uint32_t(k) * 3) - .5f) * .22f;
                self(self, p1, cAng, len * (.64f + rnd(salt + 11 + uint32_t(k)) * .18f),
                     std::max(1.1f * s, w * .72f), depth + 1, clamp(bright + .16f),
                     salt * 29u + uint32_t(k) * 13u + 5u);
            }
        };
        int shoots = 15 + int(rnd(3) * 6.f);
        for (int i = 0; i < shoots; i++) {
            float fi = float(i) / float(shoots - 1);
            float ang = mix(-pi * .94f, -pi * .06f, fi) + (rnd(10 + uint32_t(i)) - .5f) * .12f;
            float baseR = (4.f + rnd(30 + uint32_t(i)) * 10.f) * s;
            V2 st = root + V2{std::cos(ang) * baseR * 1.4f, std::sin(ang) * baseR * .7f - 3.f * s};
            float upness = clamp((-std::sin(ang)) * .75f + .25f);
            float len = (11.f + rnd(50 + uint32_t(i)) * 9.f) * s;
            drawTwig(drawTwig, st, ang, len, 2.5f * s, 0, upness, uint32_t(i) * 73u + 11u);
        }
    } else if (colony.type == 2) {
        // Type 2: Delicate Lacy Foliose / Cabbage Coral Rosette (Montipora / Turbinaria from reef3.jpg!)
        Color pShad = colony.colorIndex == 3 ? tintFog({.050f, .022f, .008f}) : cShad;
        Color pLit = colony.colorIndex == 3 ? tintFog({.245f, .125f, .042f}) : cLit;
        Color pTip = colony.colorIndex == 3 ? tintFog({.58f, .44f, .24f}) : cTip;
        disc(root + V2{0.f, -13.f * s}, 30.f * s, 15.f * s, (pShad * .42f).alpha(.94f), pShad.alpha(0.f), 0.f, 16);
        int whorls = 12 + int(rnd(4) * 4.f);
        for (int i = 0; i < whorls; i++) {
            float fi = float(i) / float(whorls - 1);
            float fanAng = mix(-pi * .94f, -pi * .06f, rnd(20 + uint32_t(i) * 3));
            float reach = (13.f + (1.f - fi * .58f) * 24.f) * s;
            // Overlap the cupped plates at different heights. The nearest
            // folds run down into the encrusting base between the older ones.
            float lift = (rnd(90 + i) * 6.f - 3.f + 8.f * fi) * s;
            V2 basePt = root + V2{std::cos(fanAng) * reach * .42f, std::sin(fanAng) * reach * .24f + lift};
            V2 petalCtr = root + V2{std::cos(fanAng) * reach * 1.12f, std::sin(fanAng) * reach * .58f - 8.f * s};
            float pRad = (10.5f + (1.f - fi * .32f) * 11.5f) * s;
            if (i == whorls - 1) {
                // A short forward-facing plate bridges the two side fans.
                basePt = root;
                petalCtr = root + V2{(rnd(176) - .5f) * 11.f, -12.f - rnd(177) * 6.f} * s;
                pRad *= .78f;
            }
            float pFlat = .44f + rnd(30 + uint32_t(i)) * .15f;
            float pTilt = (petalCtr.x - root.x) * .004f + (rnd(120 + i) - .5f) * .24f;
            constexpr int pSegs = 16;
            Color innerC = mix(pShad * .62f, pLit, .26f + .44f * fi);
            Color outerC = mix(pLit, pTip, .22f + .36f * fi);
            V2 prevRim{}, prevShad{};
            for (int k = 0; k <= pSegs; k++) {
                float u = float(k) / float(pSegs);
                float a = mix(-pi * 1.05f, pi * .05f, u);
                float ruffle = 1.f + .18f * std::sin(u * 25.f + float(i) * 2.7f) +
                               .09f * std::cos(u * 13.f - float(i) * 1.9f);
                V2 rim = petalCtr + rotate({std::cos(a) * pRad * ruffle, std::sin(a) * pRad * pFlat * ruffle}, pTilt);
                V2 rimShad = rim + V2{0.f, 3.2f * s};
                if (k > 0) {
                    mesh.triangle(cam->screen(basePt + V2{0.f, 3.f * s}), cam->screen(prevShad),
                                  cam->screen(rimShad), (pShad * .38f).alpha(.76f), (pShad * .38f).alpha(.50f),
                                  (pShad * .38f).alpha(.50f));
                    mesh.triangle(cam->screen(basePt), cam->screen(prevRim), cam->screen(rim),
                                  innerC.alpha(.98f), outerC.alpha(.96f), outerC.alpha(.96f));
                    if (k % 2 == 0)
                        line(mix(basePt, rim, .22f), rim, .75f * s, innerC.alpha(.62f));
                    line(prevRim, rim, (1.15f + .55f * fi) * s, pTip.alpha(.92f));
                }
                prevRim = rim;
                prevShad = rimShad;
            }
        }
    } else {
        // Type 3: Finer, Lush Lacy Gorgonian Sea Fan (depth 5 delicate filigree swaying in the reef current!)
        float flutter = std::sin(renderTime * 1.35f + colony.x * .02f) * .034f;
        auto drawFan = [&](auto &self, V2 p0, float ang, float len, float w, int depth, uint32_t salt) -> void {
            float sway = mix(colony.sway.stem, colony.sway.tip, depth * .2f) + flutter;
            float a = ang + sway * (.28f + .22f * float(depth));
            V2 p1 = p0 + rotate({len, 0.f}, a);
            Color segC = mix(cShad, cLit, .28f + .18f * float(depth));
            line(p0, p1, w, segC.alpha(.86f));
            if (depth >= 5 || len < 5.5f * s) {
                disc(p1, w * 1.35f, w * 1.35f, cTip.alpha(.68f), cTip.alpha(0.f), 0.f, 6);
                return;
            }
            int kids = (depth == 1 || depth == 3) && rnd(salt + 2) < .38f ? 3 : 2;
            for (int k = 0; k < kids; k++) {
                float fork = kids == 2 ? (k == 0 ? -.34f : .34f) : ((k - 1) * .38f);
                fork += (rnd(salt + uint32_t(k) * 5) - .5f) * .16f;
                self(self, p1, ang + fork, len * (.70f + rnd(salt + 11 + uint32_t(k)) * .15f),
                     std::max(.55f * s, w * .72f), depth + 1, salt * 29u + uint32_t(k) * 17u + 3u);
            }
        };
        drawFan(drawFan, root, -pi * .5f + colony.lean * .6f, 26.f * s, 2.5f * s, 0, 17u);
    }
    if (!colony.foreground)
        return;

    // The canopy shades its own stems. Bake the falloff with the rigid
    // branches so it stays fixed in world space when the camera moves.
    V2 centre = cam->screen(root);
    float height = foot.y * cam->scale();
    for (size_t i = first; i < mesh.vertices.size(); ++i) {
        auto &v = mesh.vertices[i];
        float h = clamp((centre.y - v.y) / (height * (colony.type == 0 ? 2.5f : 1.4f)));
        float light = .16f + .84f * h * (2.f - h);
        v.r *= light;
        v.g *= light;
        v.b *= light;
        // Preserve the line and disc UVs. The reef shader unpacks opacity
        // and applies moving surface light to the cached geometry.
        v.a = reefBranch - v.a;
    }
    // Local coordinates bound the patch. The shader follows the baked rock
    // and its moving caustics rather than painting a flat cap over the base.
    auto corner = [&](float x, float y) {
        return vertex(centre + V2{x * foot.x, y * foot.y} * cam->scale(), sw.lit.alpha(reefFoot), {x, y});
    };
    Vertex a = corner(-1, -1), b = corner(1, -1), c = corner(-1, 1), d = corner(1, 1);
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
void Scene::siltCloud(const SiltPuff &puff) {
    float life = puff.age / puff.duration;
    float fade = clamp(puff.age / .10f) * (1.f - life) * (1.f - life);
    for (size_t i = 0; i < puff.count; ++i) {
        const auto &g = puff.grains[i];
        float height = sim->surfaceFloor(g.p.x, puff.depth) - g.p.y;
        float opacity = fade * clamp(height / 2.2f) * mix(.42f, .96f, g.weight);
        if (opacity < .004f)
            continue;
        // Tiny crisp glinting sand grains scaled to the disturbing creature.
        float ps = puff.grainScale;
        float speed = length(g.v);
        V2 dir = speed > 2.f ? g.v / speed : V2{1.f, 0.f};
        V2 side{-dir.y, dir.x};
        float rMinor = mix(.38f, .78f, g.weight) * ps;
        float stretch = clamp(speed * .014f, 0.f, 1.25f) * mix(.35f, .90f, g.weight) * ps;
        float rMajor = rMinor + stretch;
        V2 a = cam->screen(g.p - dir * rMajor - side * rMinor);
        V2 b = cam->screen(g.p + dir * rMajor - side * rMinor);
        V2 c = cam->screen(g.p - dir * rMajor + side * rMinor);
        V2 d = cam->screen(g.p + dir * rMajor + side * rMinor);
        float zEnc = (g.z != 0.f ? g.z : whaleZ(puff.depth)) + 512.f;
        Vertex va{a.x, a.y, -1.f, -1.f, opacity, g.weight, zEnc, -510.f};
        Vertex vb{b.x, b.y, 1.f, -1.f, opacity, g.weight, zEnc, -510.f};
        Vertex vc{c.x, c.y, -1.f, 1.f, opacity, g.weight, zEnc, -510.f};
        Vertex vd{d.x, d.y, 1.f, 1.f, opacity, g.weight, zEnc, -510.f};
        mesh.vertices.insert(mesh.vertices.end(), {va, vb, vc, vc, vb, vd});
    }
}
void Scene::siltVolume(float zMin, float zMax) {
    // Tightly bound the screen-space quad to the projected 3D seabed slab for this Z band.
    float wTop = 1.f - zMin / whaleEyeZ;
    float yTop = std::max(0.f, whaleEyeY + (whaleBed - whaleSedimentHeight - whaleEyeY) / wTop - 4.f);
    float yBot = std::min(worldH + 2.f, whaleFloorAtZ(zMax) + 4.f);
    if (yBot <= yTop)
        return;
    auto corner = [&](float x, float y) {
        V2 s = cam->screen({x, y});
        return Vertex{s.x, s.y, x, y, zMin, zMax, 0.f, -525.f};
    };
    Vertex a = corner(0.f, yTop), b = corner(sim->width, yTop);
    Vertex c = corner(0.f, yBot), d = corner(sim->width, yBot);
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
    // Let the field brighten and dim individual drifting specks continuously.
    for (int i = begin; i < end; i++) {
        const auto &m = sim->foodMotes[i];
        V2 p = m.hasPrev && tickFraction < 1.f ? mix(m.prevP, m.p, tickFraction) : m.p;
        if ((sim->biome == 1 || sim->biome == 4 || sim->biome == 5) && p.y < sim->surfaceCeiling(p.x) + 6.f)
            continue;
        float food = sim->sample(p).food;
        float visible = clamp((food - random01(i + 119) * 1.4f) / .10f + .5f) * m.opacity(sim->width);
        if (visible <= 0.f)
            continue;
        if (sim->biome == 3 && sim->grottoSDF(p) < 12.f)
            continue;
        float size = .6f + random01(i + 97) * 1.2f;
        float dim = visible * (sim->biome == silverTide || sim->biome == 6 ? .09f
                               : sim->biome == 2                           ? .12f
                               : sim->biome == 1 || sim->biome == 3        ? .24f
                               : sim->biome == 0 || sim->biome == 5        ? .26f
                               : sim->biome == 4                           ? .28f
                                                                           : 1.f);
        Color col = mode == 1 ? Color{1, .63f, .26f} : paletteAt(palette).nutrients;
        if (sim->biome == 7 && mode == 0)
            col = {.017f, .012f, .004f};
        else
            glow(p, 6 * size, col.alpha(.045f * food * dim));
        disc(p, size, size, col.alpha((.2f + .25f * food) * dim), col.alpha(0), 0, 8);
    }
}
void Scene::snow(int begin, int end) {
    float t = renderTime;
    // Marine snow: biome-adapted motes (ice platelets in Subglacial Vault, mineral snow in Sulphur Spires).
    for (int i = begin; i < end; i++) {
        const auto &m = sim->marineSnow[i];
        float d = m.depth;
        V2 p = m.hasPrev && tickFraction < 1.f ? mix(m.prevP, m.p, tickFraction) : m.p;
        if (sim->biome == 1 && p.y < sim->vaultCeiling(p.x, d) + 6.f)
            continue;
        if (sim->biome == 7) {
            float fade = m.opacity(sim->width) * clamp((sim->floor(p.x) - p.y) / 100.f);
            // Tannin-stained debris occludes the light behind it.
            float r = .73f + 1.92f * d * d;
            Color fleck{.004f, .0028f, .0008f, fade * (.26f + .39f * d)};
            disc(p, r, r * .51f, fleck, fleck.alpha(0), .32f * t + i, 6);
            continue;
        }
        Color baseCol = sim->biome == 6   ? Color{.23f, .32f, .44f}
                        : sim->biome == 1   ? Color{.52f, .86f, 1.f}
                        : sim->biome == 2 ? Color{.20f, .28f, .38f}
                        : sim->biome == 3 ? Color{.46f, .78f, .82f}
                        : sim->biome == 0 ? mix(Color{.22f, .40f, .54f}, paletteAt(palette).accent, .14f)
                                          : mix(Color{.32f, .55f, .61f}, paletteAt(palette).accent, .22f);
        float snowDim = m.opacity(sim->width) * (sim->biome == silverTide ? .32f
                                                 : sim->biome == 6        ? .14f
                                                 : sim->biome == 2        ? .18f
                                                 : sim->biome == 0        ? .26f
                                                                          : 1.f);
        if (sim->biome == 3) {
            float lit = sim->lairLight(p, d);
            snowDim *= .08f + lit * lit;
        }
        if (sim->biome == 0 || sim->biome == 6) {
            snowDim *= clamp((sim->surfaceFloor(p.x, d) - p.y) / 95.f);
            if (snowDim <= 0)
                continue;
        }
        if (sim->biome == 0) {
            // A few large defocused flecks close to the glass, with much
            // finer grains catching light in the focal plane of the animals.
            float focus = clamp((d - .86f) / .14f);
            float lit = clamp(m.illumination);
            Color dust = mix(baseCol, Color{.71f, .67f, 1.f}, lit);
            float glint = .78f + .22f * std::sin(t * .84f + i);
            float strength = snowDim * (.12f + .28f * d + .72f * lit) * glint;
            float radius = (1.6f + 2.4f * d + 6.f * focus * focus) * (.7f + random01(i + 191u) * .6f);
            glow(p, radius, dust.alpha(strength * (1.f - .56f * focus)));
            if (d > .24f && focus < .9f)
                disc(p, .55f + d, .5f + d * .54f, dust.alpha(strength * (1.f - focus)), dust.alpha(0), i, 6);
            continue;
        }
        if (sim->biome == 2) {
            // Drifting volcanic mineral ash sitting behind the smokers: stays barely visible
            // in dark intervals and catches brief 3D bioluminescent flashes across depth.
            Color trans = spireTransmission(d);
            float lit = clamp(m.illumination);
            Color litCol = m.illumination > 1e-4f
                               ? Color{m.lightR / m.illumination, m.lightG / m.illumination,
                                       m.lightB / m.illumination}
                               : Color{.48f, .78f, .88f};
            Color ambientCol{baseCol.r * trans.r, baseCol.g * trans.g, baseCol.b * trans.b};
            Color catchCol{litCol.r * mix(.40f, 1.f, trans.r), litCol.g * mix(.40f, 1.f, trans.g),
                           litCol.b * mix(.40f, 1.f, trans.b)};
            Color dust = mix(ambientCol, catchCol, clamp(lit * 1.15f));
            float glint = .74f + .26f * std::sin(t * .82f + i * 1.31f);
            float rawDim = m.opacity(sim->width);
            float strength = rawDim * (.016f + .026f * d + .38f * lit) * glint;
            float sizeJitter = .70f + random01(i + 191u) * .58f;
            float radius = (1.5f + 2.0f * d) * sizeJitter;
            glow(p, radius, dust.alpha(strength));
            if (d > .22f) {
                float speckA = strength * (.72f + .60f * lit);
                disc(p, (.48f + .76f * d) * sizeJitter, (.42f + .46f * d) * sizeJitter,
                     dust.alpha(speckA), dust.alpha(0), i, 6);
            }
            continue;
        }
        if (sim->biome == 6) {
            // Abyssal snowfall: distant flakes recede behind the whale skeleton
            // under water absorption, mid-plane flecks catch 3D creature light,
            // and a sparse scatter of near-glass flakes soften into bokeh.
            Color trans = whaleTransmission(d);
            bool nearBokeh = d > .86f && random01(i + 577u) > .68f;
            float focus = nearBokeh ? clamp((d - .86f) / .14f) : 0.f;
            float lit = clamp(m.illumination);
            Color litCol = m.illumination > 1e-4f
                               ? Color{m.lightR / m.illumination, m.lightG / m.illumination,
                                       m.lightB / m.illumination}
                               : Color{.56f, .82f, .95f};
            Color ambientCol{baseCol.r * trans.r, baseCol.g * trans.g, baseCol.b * trans.b};
            Color catchCol{litCol.r * mix(.45f, 1.f, trans.r), litCol.g * mix(.45f, 1.f, trans.g),
                           litCol.b * mix(.45f, 1.f, trans.b)};
            Color dust = mix(ambientCol, catchCol, clamp(lit * 1.15f));
            float glint = .76f + .24f * std::sin(t * .78f + i * 1.37f);
            float rawDim = m.opacity(sim->width) * clamp((sim->surfaceFloor(p.x, d) - p.y) / 95.f);
            float strength = rawDim * (.018f + .030f * d + .34f * lit) * glint;
            float sizeJitter = .72f + random01(i + 191u) * .56f;
            float radius = (1.5f + 2.1f * d + 5.8f * focus * focus) * sizeJitter;
            glow(p, radius, dust.alpha(strength * (1.f - .62f * focus)));
            if (d > .22f && focus < .65f) {
                float speckA = strength * (1.f - focus) * (.75f + .55f * lit);
                disc(p, (.50f + .85f * d) * sizeJitter, (.44f + .52f * d) * sizeJitter,
                     dust.alpha(speckA), dust.alpha(0), i, 6);
            }
            continue;
        }
        Color col = baseCol.alpha((.07f + d * .17f) * snowDim * (.65f + .35f * std::sin(t * .8f + i)));
        glow(p, 2 + d * 3, col);
        if (d > .82f)
            disc(p, .85f, .85f, col.alpha(.38f * snowDim), col.alpha(0), 0, 8);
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
        float radius = tap.radius();
        Color colour{.55f, .75f, .85f, .25f * fade * fade};
        for (int j = 0; j < 48; j++) {
            float a = j * 2 * pi / 48, b = (j + 1) * 2 * pi / 48;
            line(tap.p + rotate({radius, 0}, a), tap.p + rotate({radius, 0}, b), .8f, colour);
        }
    }
    for (const auto &bloom : sim->blooms) {
        bool organic = sim->biome == 7 && mode == 0;
        Color colour = organic ? Color{.16f, .069f, .012f} : paletteAt(palette).nutrients;
        if (!organic)
            glow(bloom.p, 85, colour.alpha(.045f * clamp(1 - bloom.age / 9)));
        for (size_t i = 0; i < bloom.grains.size(); ++i) {
            const auto &grain = bloom.grains[i];
            float size = .9f + .8f * random01(i + 92u);
            float fade = clamp(1 - bloom.age / (5.f + 4.f * random01(i + 57u)));
            float light = fade * clamp(sim->sample(grain.p).food * 1.5f);
            if (!organic)
                glow(grain.p, 6 * size, colour.alpha(.09f * light));
            disc(grain.p, size, size, colour.alpha(.74f * light), colour.alpha(0), 0, 8);
        }
    }
    if (selected >= 0 && selected < int(sim->creatures.size())) {
        auto &c = sim->creatures[selected];
        if (c.cooldown <= 0) {
            float r = c.species == Species::Medusa ? 50 * c.size * c.projection
                      : c.species == Species::Snook ? 62 * creatureScale(c)
                      : (c.species == Species::Squid || c.species == Species::Octopus)      ? 40 * c.size
                      : (c.species == Species::Angelfish || c.species == Species::Lyretail) ? 36 * c.size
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
bool Scene::staticCacheMatches() const {
    // The AA fringe is measured in pixels. Rebuild on projection changes to
    // keep the same subpixel coverage as freshly tessellated branches.
    if (cachedBiome != sim->biome || !mesh.staticVertices ||
        staticCamera.width != cam->width || staticCamera.height != cam->height ||
        staticCamera.centre.x != cam->centre.x || staticCamera.centre.y != cam->centre.y ||
        staticCamera.scale() != cam->scale())
        return false;
    // These are the inputs to buildVaultIce. Light animation stays in the shader.
    if (sim->biome == 1)
        return iceSeed == sim->seed && iceWidth == sim->width && iceOpenings == sim->polynyaX;
    return std::equal(cachedCorals.begin(), cachedCorals.end(), sim->corals.begin(), sim->corals.end(),
                      [](const CoralColony &a, const CoralColony &b) {
                          return a.x == b.x && a.y == b.y && a.scale == b.scale && a.depth == b.depth &&
                                 a.type == b.type && a.colorIndex == b.colorIndex && a.genome == b.genome &&
                                 a.lean == b.lean && a.foreground == b.foreground;
                      });
}

void Scene::build(const Simulation &simulation, const Camera &camera, int displayMode, bool currents,
                  int selected, int colourScheme, float tickFraction) {
    sim = &simulation;
    cam = &camera;
    mode = displayMode;
    palette = colourScheme;
    this->tickFraction = clamp(tickFraction);
    renderTime = std::max(0.f, sim->time + subTickOffset());
    enum Kind {
        Nutrient,
        BackgroundTerrain,
        BackgroundPlant,
        Seal,
        Turtle,
        BackgroundChimney,
        Terrain,
        PlantKind,
        Root,
        Litter,
        Leaf,
        NurseryFish,
        KelpKind,
        IceCeiling,
        SmokePlume,
        InkCloudKind,
        SiltCloud,
        SedimentRear,
        SedimentMid,
        SedimentFront,
        Visitor,
        WhaleBackground,
        WhaleForeground,
        BonePlumes,
        GrottoBackground,
        GrottoForeground,
        ReefBackground,
        ReefForeground,
        CoralKind,
        StaticCoral,
        ForegroundChimney,
        Animal,
        Snow,
        Flow,
        Overlay
    };
    struct Item {
        Kind kind;
        int begin, end;
        uint8_t layerPercent{};
    };
    std::vector<Item> items;
    std::vector<int> snowOrder;
    size_t visitorSlot = 0;
    auto &parts = mesh.parts;
    // Streamed parts stay in draw order through upload. Reclaim the visitor
    // buffer before resizing the slots for the next frame.
    if (previousVisitorSlot) {
        visitorVertices.swap(parts[previousVisitorSlot]);
        previousVisitorSlot = 0;
    }
    mesh.streamedVertices = 0;
    mesh.school.clear();
    mesh.shoal.clear();
    // Keep the contiguous preview's ice in the ordinary triangle stream.
    const bool cacheIce = sim->biome == 1 && output == Output::Vulkan;
    const bool cacheStatic = cacheIce || sim->biome == 4;
    const bool rebuildStatic = cacheStatic && !staticCacheMatches();
    auto isStatic = [cacheIce](Kind kind) { return kind == StaticCoral || (cacheIce && kind == IceCeiling); };
    if (!cacheStatic) {
        mesh.staticVertices.reset();
        cachedCorals.clear();
        staticRanges.clear();
    }
    if (sim->biome == openVoyage || (output == Output::Vulkan && sim->biome == shipwreckBiome)) {
        mesh.vertices.clear();
        mesh.draws.clear();
        return;
    }
    if (sim->biome == 2) {
        for (size_t i = 0; i < sim->chimneys.size(); i++)
            if (sim->chimneys[i].background)
                items.push_back({BackgroundChimney, int(i), 0});
    }
    for (int i = 0; i < int(sim->foodMotes.size()); i += 128)
        items.push_back({Nutrient, i, std::min(i + 128, int(sim->foodMotes.size()))});
    if (sim->biome == 0 || sim->biome == 1) {
        // Interleave snow with animals and foliage. Sort indices rather than
        // the simulation particles so their seed and drift history stay stable.
        if (sim->biome == 0)
            items.push_back({Terrain, 0, 0});

        struct DepthEntry {
            Kind kind;
            int index;
            float depth;
        };
        std::vector<DepthEntry> sorted;
        sorted.reserve(sim->backgroundPlants.size() + sim->plants.size() + sim->creatures.size() +
                       sim->marineSnow.size());
        snowOrder.reserve(sim->marineSnow.size());
        for (size_t i = 0; i < sim->marineSnow.size(); ++i)
            sorted.push_back({Snow, int(i), sim->marineSnow[i].depth});
        if (sim->biome == 1) {
            for (int j = 0; j < VaultIce::bands; ++j)
                sorted.push_back({IceCeiling, j, .5f * (VaultIce::depthAt(j) + VaultIce::depthAt(j + 1))});
            if (sim->seal.passing())
                sorted.push_back({Seal, 0, sealDepth()});
        } else {
            for (size_t i = 0; i < sim->backgroundPlants.size(); i++)
                sorted.push_back({BackgroundPlant, int(i), sim->backgroundPlants[i].depth});
            for (size_t i = 0; i < sim->plants.size(); i++)
                sorted.push_back({PlantKind, int(i), sim->plants[i].depth});
        }
        for (size_t i = 0; i < sim->creatures.size(); i++)
            sorted.push_back({Animal, int(i), sim->creatures[i].depth});
        std::stable_sort(sorted.begin(), sorted.end(),
                         [](const DepthEntry &a, const DepthEntry &b) { return a.depth < b.depth; });
        for (const auto &entry : sorted) {
            if (entry.kind == Snow) {
                if (items.empty() || items.back().kind != Snow)
                    items.push_back({Snow, int(snowOrder.size()), int(snowOrder.size())});
                snowOrder.push_back(entry.index);
                ++items.back().end;
            } else {
                if (entry.kind == Seal)
                    visitorSlot = items.size();
                // Keep the line widths, glow coordinates and alpha intact. The draw
                // carries the colony's depth to the same lights as its mound.
                uint8_t layer = 0;
                if (entry.kind == BackgroundPlant || entry.kind == PlantKind)
                    layer = uint8_t(1 + std::lround(100.f * clamp(entry.depth)));
                else if (mode == 0 && entry.kind == Animal &&
                         sim->creatures[size_t(entry.index)].species == Species::Snook)
                    layer = uint8_t(120 + std::lround(100.f * clamp(entry.depth)));
                items.push_back({entry.kind, entry.index, 0, layer});
            }
        }

    } else if (sim->biome == silverTide) {
        const auto &group = sim->groups.front();
        Color silver = paletteSwatch(palette, group.colorSlot);
        const auto &prev = sim->previousSchool();
        bool blend = this->tickFraction < 1.f && prev.size() == sim->sardines.size();
        mesh.school.reserve(sim->sardines.size());
        for (size_t i = 0; i < sim->sardines.size(); ++i) {
            const auto &f = sim->sardines[i];
            V3 p = f.p;
            V3 dir = norm(f.v);
            float beat = f.beat;
            float density = f.density;
            float alarm = f.alarm;
            if (blend) {
                const auto &old = prev[i];
                p = mix(old.p, f.p, this->tickFraction);
                V3 v = mix(old.v, f.v, this->tickFraction);
                dir = dot(v, v) > 1e-6f ? norm(v) : dir;
                beat = old.beat + std::remainder(f.beat - old.beat, 2.f * pi) * this->tickFraction;
                density = mix(old.density, f.density, this->tickFraction);
                alarm = mix(old.alarm, f.alarm, this->tickFraction);
            }
            float size = f.size * group.sizeGuide * 49.f;
            V2 centre = cam->screen(schoolProjection(p, sim->width));
            float margin = size * schoolScale(p.z) * cam->scale();
            if (centre.x < -margin || centre.x > cam->width + margin || centre.y < -margin ||
                centre.y > cam->height + margin)
                continue;
            Color tint = mode == 1   ? mix(Color{.06f, .58f, 1}, Color{1, .25f, .045f}, density)
                         : mode == 2 ? mix(Color{.1f, .95f, .65f}, Color{1, .08f, .025f}, alarm)
                                     : silver;
            mesh.school.push_back({p, size, dir, beat, tint.alpha(density)});
        }
        // Match the painter's order of the HDR pass without a full-screen depth attachment.
        std::sort(mesh.school.begin(), mesh.school.end(),
                  [](const auto &a, const auto &b) { return a.position.z < b.position.z; });
    } else if (sim->biome == 7) {
        items.push_back({Litter, 0, 0});
        struct Entry {
            Kind kind;
            int index;
            float depth;
        };
        std::vector<Entry> layer;
        for (size_t i = 0; i < sim->roots.size(); ++i)
            layer.push_back({Root, int(i), sim->roots[i].depth});
        for (size_t i = 0; i < sim->leaves.size(); ++i)
            layer.push_back({Leaf, int(i), sim->leaves[i].depth});
        for (size_t i = 0; i < sim->creatures.size(); ++i)
            layer.push_back({Animal, int(i), sim->creatures[i].depth});
        if (sim->nurseryVisitor.passing())
            layer.push_back({NurseryFish, 0, sim->nurseryVisitor.depth});
        std::stable_sort(layer.begin(), layer.end(),
                         [](const Entry &a, const Entry &b) { return a.depth < b.depth; });
        for (auto entry : layer) {
            uint8_t lp = 0;
            if (mode == 0 && entry.kind == Root)
                lp = uint8_t(1 + std::lround(100.f * clamp(entry.depth)));
            else if (mode == 0 && (entry.kind == NurseryFish ||
                                   (entry.kind == Animal &&
                                    sim->creatures[size_t(entry.index)].species == Species::Snook)))
                lp = uint8_t(120 + std::lround(100.f * clamp(entry.depth)));
            items.push_back({entry.kind, entry.index, 0, lp});
        }
    } else if (sim->biome == 5) {
        items.push_back({BackgroundTerrain, 0, 0});
        struct DepthEntry {
            Kind kind;
            int index;
            float depth;
        };
        std::vector<DepthEntry> mid;
        // The ledge separates the distant stands from the rooted foreground.
        mid.reserve(sim->creatures.size() + sim->kelp.size() + 2);
        // Keep the entire arc behind the ledge and in front of the distant
        // backdrop. Sorting on the shell centre would flip whole fronds
        // through the turtle as it turns. Z still drives projection and haze.
        if (sim->turtle.passing())
            mid.push_back({Turtle, 0, .3f});
        mid.push_back({Terrain, 0, .3f});
        for (size_t i = 0; i < sim->kelp.size(); ++i)
            mid.push_back({KelpKind, int(i), sim->kelp[i].depth});
        for (size_t i = 0; i < sim->creatures.size(); i++)
            mid.push_back({Animal, int(i), std::max(.3f, sim->creatures[i].depth)});
        std::stable_sort(mid.begin(), mid.end(),
                         [](const DepthEntry &a, const DepthEntry &b) { return a.depth < b.depth; });
        for (const auto &entry : mid) {
            if (entry.kind == Turtle)
                visitorSlot = items.size();
            items.push_back({entry.kind, entry.index, 0});
        }
    } else if (sim->biome == 4) {
        // The Sunlit Reef: receding tropical reef horizon, depth-sorted midground coral colonies behind
        // the main reef fish shoals, cached 3D sculpted coral boulders/terraces, then depth-interleaved
        // foreground life & foreground hero coral colonies (strictly sorted back-to-front by Y/depth!).
        items.push_back({ReefBackground, 0, 0});
        std::vector<size_t> bgCorals;
        for (size_t i = 0; i < sim->corals.size(); i++)
            if (!sim->corals[i].foreground)
                bgCorals.push_back(i);
        std::stable_sort(bgCorals.begin(), bgCorals.end(),
                         [&](size_t a, size_t b) { return sim->corals[a].y < sim->corals[b].y; });
        for (size_t i : bgCorals)
            items.push_back({sim->corals[i].type == 3 ? CoralKind : StaticCoral, int(i), 0});
        // Tropical fish swim along the near face of the terrace. The rear lip
        // projects above the simulation floor and would hide entire grazing visits.
        auto reefDepth = [](const Creature &fish) {
            return fish.species == Species::Angelfish || fish.species == Species::Lyretail
                       ? .84f + .14f * fish.depth
                       : fish.depth;
        };
        std::vector<size_t> order(sim->creatures.size());
        std::iota(order.begin(), order.end(), 0);
        std::stable_sort(order.begin(), order.end(),
                         [&](size_t a, size_t b) { return sim->creatures[a].depth < sim->creatures[b].depth; });
        for (size_t i : order)
            if (reefDepth(sim->creatures[i]) < .72f)
                items.push_back({Animal, int(i), 0});
        items.push_back({ReefForeground, 0, 0});
        struct ReefEntry {
            Kind kind;
            int index;
            float depth;
            float y;
        };
        std::vector<ReefEntry> fg;
        fg.reserve(sim->creatures.size() + sim->corals.size());
        for (size_t i : order)
            if (reefDepth(sim->creatures[i]) >= .72f)
                fg.push_back({Animal, int(i), reefDepth(sim->creatures[i]), sim->creatures[i].p.y});
        for (size_t i = 0; i < sim->corals.size(); i++)
            if (sim->corals[i].foreground)
                fg.push_back({sim->corals[i].type == 3 ? CoralKind : StaticCoral, int(i),
                              sim->corals[i].depth, sim->corals[i].y});
        std::stable_sort(fg.begin(), fg.end(), [](const ReefEntry &a, const ReefEntry &b) {
            return a.depth < b.depth;
        });
        for (const auto &entry : fg)
            items.push_back({entry.kind, entry.index, 0});
    } else if (sim->biome == 6) {
        if (boneWidth != sim->width) {
            boneWidth = sim->width;
            boneCoverage = whaleCoverage(boneWidth);
        }
        if (sim->visitor.passing())
            items.push_back({Visitor, 0, 0});
        items.push_back({Terrain, 0, 0});
        // Partition Whale Fall snow into four 3D depth bands so distant flakes
        // recede behind the skeleton, mid flakes drift inside the ribcage,
        // foreground specks mingle with bone-grazers, and sparse near-glass
        // bokeh passes in front of everything.
        std::array<int, 4> bandCount{};
        auto snowBandOf = [](float d) { return d < .28f ? 0 : d < .58f ? 1 : d < .86f ? 2 : 3; };
        for (const auto &m : sim->marineSnow)
            ++bandCount[size_t(snowBandOf(m.depth))];
        std::array<int, 5> bandOff{};
        for (int b = 0; b < 4; ++b)
            bandOff[size_t(b + 1)] = bandOff[size_t(b)] + bandCount[size_t(b)];
        snowOrder.resize(sim->marineSnow.size());
        std::array<int, 4> cursor = {bandOff[0], bandOff[1], bandOff[2], bandOff[3]};
        for (size_t i = 0; i < sim->marineSnow.size(); ++i) {
            int b = snowBandOf(sim->marineSnow[i].depth);
            snowOrder[size_t(cursor[size_t(b)]++)] = int(i);
        }
        auto emitSnowBand = [&](int b) {
            for (int k = bandOff[size_t(b)]; k < bandOff[size_t(b + 1)]; k += 128)
                items.push_back({Snow, k, std::min(k + 128, bandOff[size_t(b + 1)])});
        };
        std::vector<size_t> order(sim->creatures.size());
        std::iota(order.begin(), order.end(), 0);
        std::stable_sort(order.begin(), order.end(),
                         [&](size_t a, size_t b) { return sim->creatures[a].depth < sim->creatures[b].depth; });
        auto animals = [&](float lo, float hi) {
            // The same three depth bands occlude animals and their sediment.
            for (size_t i = 0; i < sim->sediment.size(); ++i)
                if (sim->sediment[i].depth >= lo && sim->sediment[i].depth < hi)
                    items.push_back({SiltCloud, int(i), 0});
            for (size_t i : order) {
                const auto &c = sim->creatures[i];
                // Draw long bodies, bone-grazing shrimp, and bone-crossing squid once after both bone layers,
                // using per-vertex tank Z against the baked bone maps so none pops across a rib or skull cheek.
                bool perPixelBone = c.species == Species::Eel || c.species == Species::Shrimp ||
                                    (c.species == Species::Squid && c.depth >= -.22f);
                float depth = perPixelBone ? std::max(.58f, c.depth) : c.depth;
                if (depth >= lo && depth < hi) {
                    uint8_t lp = (mode == 0 && c.species == Species::Snook)
                                     ? uint8_t(120 + std::lround(100.f * clamp(c.depth)))
                                     : uint8_t(0);
                    items.push_back({Animal, int(i), 0, lp});
                }
            }
        };
        bool hasSed = sim->hasActiveSediment();
        emitSnowBand(0);
        animals(-2.f, .28f);
        items.push_back({WhaleBackground, 0, 0});
        emitSnowBand(1);
        animals(.28f, .58f);
        if (hasSed)
            items.push_back({SedimentRear, 0, 0});
        items.push_back({BonePlumes, 0, 0});
        items.push_back({WhaleForeground, 0, 0});
        if (hasSed)
            items.push_back({SedimentMid, 0, 0});
        emitSnowBand(2);
        animals(.58f, 2.f);
        emitSnowBand(3);
        if (hasSed)
            items.push_back({SedimentFront, 0, 0});
    } else if (sim->biome == 3) {
        // The Kraken's Lair 3-plane 3D compositing:
        //   Far (< 0.24):       behind the twin-arch background ridge (visible through the sunlit archways!)
        //   Mid (0.24..0.46):   between background ridge and foreground boulders/bluffs (hides behind foreground rock!)
        //   Foreground (>=0.46): interactive front cavern plane (clings to grottoSDF, hides in dens, climbs overhangs!)
        std::vector<size_t> order(sim->creatures.size());
        std::iota(order.begin(), order.end(), 0);
        std::stable_sort(order.begin(), order.end(),
                         [&](size_t a, size_t b) { return sim->creatures[a].depth < sim->creatures[b].depth; });
        for (size_t i : order)
            if (sim->creatures[i].depth < .24f)
                items.push_back({Animal, int(i), 0});
        items.push_back({GrottoBackground, 0, 0});
        for (size_t i : order)
            if (sim->creatures[i].depth >= .24f && sim->creatures[i].depth < .46f)
                items.push_back({Animal, int(i), 0});
        items.push_back({GrottoForeground, 0, 0});
        for (size_t i : order)
            if (sim->creatures[i].depth >= .46f)
                items.push_back({Animal, int(i), 0});
    } else {
        // The Sulphur Spires: distant broken ridge sits behind everything (added before nutrients);
        // keep all mineral ash strictly behind the smokers and foreground massif, split across far
        // and midwater planes so it separates in depth without cluttering the foreground rock.
        std::array<int, 2> bandCount{};
        auto ashBandOf = [](float d) { return d < .30f ? 0 : 1; };
        for (const auto &m : sim->marineSnow)
            ++bandCount[size_t(ashBandOf(m.depth))];
        std::array<int, 3> bandOff{};
        for (int b = 0; b < 2; ++b)
            bandOff[size_t(b + 1)] = bandOff[size_t(b)] + bandCount[size_t(b)];
        snowOrder.resize(sim->marineSnow.size());
        std::array<int, 2> cursor = {bandOff[0], bandOff[1]};
        for (size_t i = 0; i < sim->marineSnow.size(); ++i) {
            int b = ashBandOf(sim->marineSnow[i].depth);
            snowOrder[size_t(cursor[size_t(b)]++)] = int(i);
        }
        auto emitAshBand = [&](int b) {
            for (int k = bandOff[size_t(b)]; k < bandOff[size_t(b + 1)]; k += 128)
                items.push_back({Snow, k, std::min(k + 128, bandOff[size_t(b + 1)])});
        };
        std::vector<size_t> order(sim->creatures.size());
        std::iota(order.begin(), order.end(), 0);
        std::stable_sort(order.begin(), order.end(),
                         [&](size_t a, size_t b) { return sim->creatures[a].depth < sim->creatures[b].depth; });
        // The nearest eels and any squid gliding across the front face of the plume receive
        // continuous partial smoke transmission; deeper than 0.48 the squid sits fully behind the column.
        auto inPlume = [](const Creature &c) {
            if (c.species == Species::Eel)
                return c.depth >= .50f;
            if (c.species == Species::Squid)
                return c.depth >= .48f && c.depth < spireForeground;
            return false;
        };
        emitAshBand(0);
        for (size_t i : order)
            if (sim->creatures[i].depth < .30f && !inPlume(sim->creatures[i]))
                items.push_back({Animal, int(i), 0});
        // Lower-level abyssal mist pools across the rift valley floor, shrouding the feet of the
        // distant volcanic ridges and gently veiling far-Z swimmers low in the trench.
        items.push_back({Terrain, 0, 0});
        emitAshBand(1);
        for (size_t i : order)
            if (sim->creatures[i].depth >= .30f && sim->creatures[i].depth < spireForeground &&
                !inPlume(sim->creatures[i]))
                items.push_back({Animal, int(i), 0});
        items.push_back({SmokePlume, 0, 0});
        for (size_t i : order) {
            const auto &c = sim->creatures[i];
            if (inPlume(c)) {
                uint8_t lp = 0;
                if (c.species == Species::Eel) {
                    float t = clamp((c.depth - .50f) / (spireForeground - .50f));
                    lp = uint8_t(mix(85.f, 60.f, t));
                } else {
                    float t = clamp((c.depth - .48f) / (spireForeground - .48f));
                    lp = uint8_t(clamp(std::lround(mix(98.f, 2.f, t)), 1l, 99l));
                }
                items.push_back({Animal, int(i), 0, lp});
            }
        }
        for (size_t i = 0; i < sim->chimneys.size(); i++)
            if (!sim->chimneys[i].background)
                items.push_back({ForegroundChimney, int(i), 0});
        for (size_t i : order)
            if (sim->creatures[i].depth >= spireForeground && sim->creatures[i].species != Species::Eel)
                items.push_back({Animal, int(i), 0});
    }
    if (sim->biome != 0 && sim->biome != 1 && sim->biome != 2 && sim->biome != 6)
        for (int i = 0; i < int(sim->marineSnow.size()); i += 128)
            items.push_back({Snow, i, std::min(i + 128, int(sim->marineSnow.size()))});
    for (size_t i = 0; i < sim->inkClouds.size(); i++)
        items.push_back({InkCloudKind, int(i), 0});
    if (currents)
        items.push_back({Flow, 0, 0});
    items.push_back({Overlay, selected, 0});
    parts.resize(items.size());
    // Each animal owns one slot during parallel posing. Compact visible
    // instances in painter's order alongside the ordinary vertex ranges.
    std::vector<ShoalInstance> posed(sim->creatures.size());
    // Keep the large skin buffer out of the individual fish slots as a visitor crosses depths.
    if (visitorSlot)
        visitorVertices.swap(parts[visitorSlot]);
    parallelFor(items.size(), 1, [&](size_t begin, size_t end) {
        Scene scratch;
        scratch.sim = sim;
        scratch.cam = cam;
        scratch.mode = mode;
        scratch.palette = palette;
        scratch.tickFraction = this->tickFraction;
        scratch.renderTime = renderTime;
        for (size_t i = begin; i < end; i++) {
            auto item = items[i];
            if (isStatic(item.kind) && !rebuildStatic) {
                parts[i].clear();
                continue;
            }
            scratch.mesh.vertices.swap(parts[i]);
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
            case Turtle:
                scratch.turtle();
                break;
            case Seal:
                scratch.seal();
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
            case Root:
                scratch.propRoot(sim->roots[item.begin]);
                break;
            case Litter:
                scratch.leafLitter();
                break;
            case NurseryFish:
                scratch.nurseryFish();
                break;
            case Leaf: {
                const auto &leaf = sim->leaves[item.begin];
                scratch.mangroveLeaf(leaf, 9 + 26 * leaf.depth, clamp(leaf.settled * 1.6f),
                                     clamp((8.f - leaf.settled) * .5f) * (.38f + .62f * leaf.depth));
                break;
            }
            case KelpKind:
                scratch.kelpFrond(sim->kelp[item.begin]);
                break;
            case IceCeiling:
                scratch.iceCeiling(item.begin);
                break;
            case SmokePlume:
                scratch.smokePlume(1.f);
                break;
            case Visitor:
                scratch.distantVisitor();
                break;
            case SiltCloud:
                scratch.siltCloud(sim->sediment[size_t(item.begin)]);
                break;
            case SedimentRear:
                scratch.siltVolume(whaleSedimentZMin, 0.f);
                break;
            case SedimentMid:
                scratch.siltVolume(0.f, 237.f);
                break;
            case SedimentFront:
                scratch.siltVolume(237.f, whaleSedimentZMax);
                break;
            case InkCloudKind:
                scratch.inkCloud(sim->inkClouds[size_t(item.begin)]);
                break;
            case WhaleBackground:
            case WhaleForeground:
                scratch.whaleLayer(item.kind == WhaleBackground, boneCoverage);
                break;
            case BonePlumes:
                scratch.osedax();
                break;
            case GrottoBackground:
                scratch.grottoLayer(true);
                scratch.grottoBubbles(renderTime);
                break;
            case GrottoForeground:
                scratch.grottoLayer(false);
                break;
            case ReefBackground:
                scratch.reefLayer(true);
                break;
            case ReefForeground:
                scratch.reefLayer(false);
                break;
            case CoralKind:
            case StaticCoral:
                scratch.coral(sim->corals[size_t(item.begin)]);
                break;
            case ForegroundChimney:
                scratch.chimney(sim->chimneys[size_t(item.begin)]);
                break;
            case Animal: {
                const auto &animal = sim->creatures[item.begin];
                if (animal.cooldown > 0)
                    break;
                auto &fish = posed[item.begin];
                size_t start = scratch.mesh.vertices.size();
                if (this->tickFraction < 1.f)
                    scratch.creature(sim->creaturePose(item.begin, this->tickFraction), fish);
                else
                    scratch.creature(animal, fish);
                // Birth and starvation fade the whole animal, including its
                // eyes and glow, before the lifecycle hides or respawns it.
                float birth = clamp(animal.age / 2);
                float vitality = clamp((animal.energy - .015f) / .08f);
                // Young creatures are protected from starvation until age 120.
                float maturity = clamp((animal.age - 115) / 5);
                vitality = mix(1, vitality * vitality * (3 - 2 * vitality),
                               maturity * maturity * (3 - 2 * maturity));
                float opacity = birth * birth * (3 - 2 * birth) * vitality;
                fish.tint.a = opacity;
                if (opacity < 1)
                    for (size_t k = start; k < scratch.mesh.vertices.size(); k++)
                        scratch.mesh.vertices[k].a *= opacity;
                if (mode == 0 && (sim->biome == 0 || sim->biome == 1) && animal.species != Species::Medusa &&
                    supportsDepthPreference(sim->biome, animal.species)) {
                    Color trans = waterTransmission(animal.depth, sim->biome);
                    fish.tint = throughWater(fish.tint, trans);
                    for (size_t k = start; k < scratch.mesh.vertices.size(); ++k) {
                        auto &v = scratch.mesh.vertices[k];
                        if (animal.species == Species::Snook && isSnookFlankVertex(v))
                            continue;
                        Color tint = throughWater({v.r, v.g, v.b}, trans);
                        v.r = tint.r;
                        v.g = tint.g;
                        v.b = tint.b;
                    }
                }
                // Keep the visible glow in step with the light cast onto the habitat,
                // while cold abyssal water absorbs warm channels across depth.
                if (sim->biome == 2 && mode == 0) {
                    float lum = hadalLuminescence(animal, renderTime, sim->seed);
                    bool ventShrimp = animal.species == Species::Shrimp;
                    float bodyLum = ventShrimp ? mix(.22f, .96f, lum) : mix(.18f, .96f, lum);
                    float glowLum = ventShrimp ? mix(.02f, .52f, lum) : mix(.04f, .98f, lum);
                    float glowTint = mix(.45f, 1.05f, lum);
                    Color trans = spireTransmission(animal.depth);
                    fish.tint = throughSpireWater(fish.tint * bodyLum, trans);
                    for (size_t k = start; k < scratch.mesh.vertices.size(); k++) {
                        auto &v = scratch.mesh.vertices[k];
                        if (v.u < 1.5f) {
                            v.r *= glowTint * trans.r;
                            v.g *= glowTint * trans.g;
                            v.b *= glowTint * trans.b;
                            v.a *= glowLum;
                        } else {
                            Color shaded = throughSpireWater({v.r * bodyLum, v.g * bodyLum, v.b * bodyLum}, trans);
                            v.r = shaded.r;
                            v.g = shaded.g;
                            v.b = shaded.b;
                        }
                    }
                } else if (sim->biome == 6 && mode == 0) {
                    float lum = animal.whaleGlow;
                    bool isEel = animal.species == Species::Eel;
                    float bodyLum = isEel ? mix(.13f, .46f, lum) : mix(.18f, .96f, lum);
                    float glowLum = mix(.04f, .98f, lum);
                    float glowTint = mix(.45f, 1.05f, lum);
                    Color trans = whaleTransmission(animal.depth);
                    fish.tint = throughWhaleWater(fish.tint * bodyLum, trans);
                    for (size_t k = start; k < scratch.mesh.vertices.size(); k++) {
                        auto &v = scratch.mesh.vertices[k];
                        if (v.u < 1.5f) {
                            v.r *= glowTint * trans.r;
                            v.g *= glowTint * trans.g;
                            v.b *= glowTint * trans.b;
                            v.a *= glowLum;
                        } else {
                            Color t = trans;
                            float fgDim = 1.f;
                            if ((isEel || animal.species == Species::Squid) && v.v > 256.f &&
                                (v.v - boneDepthBias) > -244.f) {
                                float vz = v.v - boneDepthBias;
                                t = whaleTransmission(.43f + vz / 430.f);
                                if (isEel)
                                    fgDim = mix(1.f, .72f, clamp((vz - 110.f) / 160.f));
                            }
                            float bMul = bodyLum * fgDim;
                            if (animal.species == Species::Snook && isSnookFlankVertex(v)) {
                                v.r *= bMul;
                                v.g *= bMul;
                                v.b *= bMul;
                            } else {
                                Color shaded = throughWhaleWater({v.r * bMul, v.g * bMul, v.b * bMul}, t);
                                v.r = shaded.r;
                                v.g = shaded.g;
                                v.b = shaded.b;
                            }
                        }
                    }
                }
                break;
            }
            case Snow:
                if (snowOrder.empty())
                    scratch.snow(item.begin, item.end);
                else
                    for (int k = item.begin; k < item.end; ++k)
                        scratch.snow(snowOrder[k], snowOrder[k] + 1);
                break;
            case Flow:
                scratch.flowVectors();
                break;
            case Overlay:
                scratch.overlay(item.begin);
                break;
            }
            if (sim->biome == 7 && mode == 0 && (item.kind == Animal || item.kind == NurseryFish)) {
                // Depth increases towards the camera. Snook (flank, fins, rays, eye)
                // are veiled in world.frag using the exact same local mangroveWater haze
                // curve as the roots at that depth; shoal fish use per-channel absorption here.
                bool snookItem = item.kind == NurseryFish ||
                                 sim->creatures[item.begin].species == Species::Snook;
                if (!snookItem) {
                    float depth = sim->creatures[item.begin].depth;
                    Color trans = mangroveTransmission(depth);
                    auto &tint = posed[item.begin].tint;
                    tint = throughMangroveWater(tint, trans);
                    for (auto &v : scratch.mesh.vertices) {
                        Color shaded = throughMangroveWater({v.r, v.g, v.b}, trans);
                        v.r = shaded.r;
                        v.g = shaded.g;
                        v.b = shaded.b;
                    }
                }
            }
            scratch.mesh.vertices.swap(parts[i]);
        }
    });
    // Coalesce only adjacent draws from the same stream, so a fish can
    // pass between two static colonies or behind a foreground plant.
    if (rebuildStatic) {
        staticCamera = *cam;
        cachedBiome = sim->biome;
        if (cacheIce) {
            cachedCorals.clear();
            iceSeed = sim->seed;
            iceWidth = sim->width;
            iceOpenings = sim->polynyaX;
            staticRanges.resize(VaultIce::bands);
        } else {
            cachedCorals = sim->corals;
            staticRanges.resize(cachedCorals.size());
        }
    }
    mesh.draws.clear();
    auto appendDraw = [&](Mesh::Draw draw) {
        if (!draw.count)
            return;
        if (!mesh.draws.empty() && mesh.draws.back().cached == draw.cached &&
            mesh.draws.back().school == draw.school && mesh.draws.back().layerPercent == draw.layerPercent)
            mesh.draws.back().count += draw.count;
        else
            mesh.draws.push_back(draw);
    };
    const bool stream = output == Output::Vulkan && sim->biome != silverTide;
    std::vector<uint32_t> offsets(stream && !rebuildStatic ? 0 : parts.size());
    uint32_t dynamicCount = 0, staticCount = 0;
    for (size_t i = 0; i < parts.size(); ++i) {
        Mesh::Draw draw;
        if (isStatic(items[i].kind)) {
            auto &range = staticRanges[items[i].begin];
            if (rebuildStatic) {
                range = {staticCount, uint32_t(parts[i].size()), true};
                staticCount += range.count;
            }
            draw = range;
        } else {
            draw = {dynamicCount, uint32_t(parts[i].size()), false, items[i].layerPercent};
            dynamicCount += draw.count;
        }
        if (!offsets.empty())
            offsets[i] = draw.first;
        appendDraw(draw);
        if (items[i].kind == Animal) {
            const auto &fish = posed[items[i].begin];
            if (fish.size > 0 && fish.tint.a > 0) {
                appendDraw({uint32_t(mesh.shoal.size()), 1, false, 0, true});
                mesh.shoal.push_back(fish);
            }
        }
    }
    mesh.streamedVertices = stream ? dynamicCount : 0;
    mesh.vertices.resize(stream ? 0 : dynamicCount);
    std::shared_ptr<std::vector<Vertex>> fixed;
    if (rebuildStatic)
        fixed = std::make_shared<std::vector<Vertex>>(staticCount);
    parallelFor(offsets.size(), 8, [&](size_t begin, size_t end) {
        for (size_t i = begin; i < end; i++) {
            bool rigid = isStatic(items[i].kind);
            if (parts[i].empty() || (!rigid && stream))
                continue;
            auto &dest = rigid ? *fixed : mesh.vertices;
            std::memcpy(dest.data() + offsets[i], parts[i].data(), parts[i].size() * sizeof(Vertex));
            if (rigid)
                std::vector<Vertex>().swap(parts[i]);
        }
    });
    previousVisitorSlot = visitorSlot;
    if (rebuildStatic)
        mesh.staticVertices = std::move(fixed);
    if (sim->biome == silverTide)
        schoolLayers();
}
} // namespace tank
