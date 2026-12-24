#include "scene.hpp"

namespace tank {
namespace {
// True 3D camera-aligned fish coordinates: +X right, +Y down, +Z towards camera.
struct Point {
    float x, y, z;
    Point operator+(Point b) const { return {x + b.x, y + b.y, z + b.z}; }
    Point operator-(Point b) const { return {x - b.x, y - b.y, z - b.z}; }
    Point operator*(float k) const { return {x * k, y * k, z * k}; }
};
struct Section {
    float s, top, belly, halfWidth;
};
// A snook's projecting mandible, sloping forehead, deep shoulder and long,
// narrow caudal peduncle. Interpolate in arc length along the spine.
constexpr Section shape[] = {
    {0, 1, 1, 0},        {2, -.5f, 6, 3},   {6, -3, 10, 6},    {14, -6, 14, 8},      {23, -10, 18, 10},
    {36, -16, 22, 12},   {51, -22, 25, 14}, {70, -27, 27, 16}, {92, -30, 27, 16.5f}, {116, -28, 25, 15},
    {146, -23, 19, 12},  {173, -18, 13, 9}, {196, -12, 8, 6},  {213, -9, 6, 4},      {227, -9, 7, 3},
    {235, -10, 8, 1.2f}, {239, -6, 4, 0}};
Section section(float s) {
    auto next = std::lower_bound(std::begin(shape) + 1, std::end(shape) - 1, s,
                                 [](Section a, float x) { return a.s < x; });
    const auto &a = next[-1], &b = *next;
    float u = clamp((s - a.s) / (b.s - a.s));
    return {s, mix(a.top, b.top, u), mix(a.belly, b.belly, u), mix(a.halfWidth, b.halfWidth, u)};
}
struct SnookPose {
    // theta: continuous 360-degree heading in the (X, Z) plane (0 = +X right,
    // +pi/2 = towards camera, pi = -X left, -pi/2 = away from camera).
    // turnCurv: signed muscular C-bend curvature into an active turn.
    float phase{}, drive{}, theta{}, pitch{}, bank{}, turnCurv{}, flare{};
    float wave(float s) const { return std::sin(phase - (5.3f / 240.f) * s); }
    float bend(float s) const {
        float flex = clamp((s - 56.f) / 210.f);
        return (.052f + .90f * flex * flex) * (.14f + .87f * drive) * wave(s);
    }
};
struct Frame {
    Point p, forward, down, rightSide;
    Point offset(float y, float sideZ) const { return p + down * y + rightSide * sideZ; }
};
struct Spine {
    static constexpr int step = NurseryVisitor::spineStep;
    std::array<Frame, 104> frames{};
    explicit Spine(const SnookPose &fish) {
        // Integrate unit tangents in true 3D across all 360 degrees of heading.
        // The head leads into turns while the body curves along the turning arc.
        Point centre{};
        for (size_t i = 0; i < frames.size(); ++i) {
            float s = float(i * step), u = s / 240.f;
            float bend = fish.bend(s);
            float curve = -fish.turnCurv * std::pow(u, 1.22f);
            float yaw = fish.theta + bend + curve - fish.bank * .85f * u;
            float pitch = fish.pitch * (1.f - .21f * u) + bend * (.085f + std::abs(fish.bank));
            float roll = fish.bank + .105f * fish.wave(s) * (.34f + fish.drive);
            float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
            Point forward{cp * cy, sp, cp * sy};
            Point down{-sp * cy, cp, -sp * sy};
            Point lateral{-sy, 0, cy}; // Out of the fish's right flank.
            frames[i] = {centre, forward, down * std::cos(roll) + lateral * std::sin(roll),
                         lateral * std::cos(roll) - down * std::sin(roll)};
            centre = centre - forward * step;
        }
        Point pivot = frames[NurseryVisitor::pivot / step].p;
        for (auto &frame : frames)
            frame.p = frame.p - pivot;
    }
    Point at(float s, float y, float sideZ = 0) const {
        float i = clamp(s / step, 0.f, float(frames.size() - 1) - .001f);
        float t = i - int(i);
        return frames[int(i)].offset(y, sideZ) * (1 - t) + frames[int(i) + 1].offset(y, sideZ) * t;
    }
    Point skin(float s, float y, float side = 1.f) const {
        auto r = section(s);
        float h = (2 * y - r.top - r.belly) / std::max(1.f, r.belly - r.top);
        return at(s, y, side * r.halfWidth * std::sqrt(clamp(1 - h * h)));
    }
};
} // namespace

static void drawSnookMesh(Scene &scene, Mesh &mesh, const Camera &cam, const SnookPose &fish, V2 centre,
                          float scale, float light, Color accent, float accentStrength) {
    Spine spine(fish);
    auto project = [&](Point p) {
        float k = scale / (1.f - p.z / 1580.f);
        return centre + V2{p.x, p.y} * k;
    };
    auto screen = [&](Point p) { return cam.screen(project(p)); };
    auto skin = [&](float s, float y, float side) { return project(spine.skin(s, y, side)); };
    auto line = [&](V2 a, V2 b, float width, Color c) {
        mesh.line(cam.screen(a), cam.screen(b), width * cam.scale(), c);
    };
    auto disc = [&](V2 p, float rx, float ry, Color c, Color edge, float angle, int n) {
        mesh.disc(cam.screen(p), rx * cam.scale(), ry * cam.scale(), c, edge, angle, n);
    };
    (void)scene;

    Color black{.0006f, .0013f, .0008f};
    // Keep the snook's natural olive-silver-bronze colouring intact; use the
    // user's selected swatch strictly as a subtle iridescent accent.
    Color bronze = mix(Color{.15f, .115f, .038f}, accent * .20f, accentStrength * .26f) * light;
    Color silver = Color{.31f, .34f, .22f} * light;
    // Each fin is a set of flexible rays carrying a continuous, thinner
    // membrane at the trailing edge. The paired fins flare to brake and turn.
    auto fin = [&](int rays, Color tint, auto base, auto edge) {
        V2 a{}, b{};
        Color edgeTint = mix(tint, accent * .14f * light, accentStrength * .38f);
        for (int i = 0; i <= rays; ++i) {
            float u = float(i) / rays;
            Point root = base(u), tip = edge(u);
            V2 c = screen(root), d = screen(tip);
            Color rim = edgeTint.alpha(.24f + .22f * std::sin(pi * u));
            if (i) {
                mesh.triangle(a, b, c, tint, rim, tint);
                mesh.triangle(c, b, d, tint, rim, rim);
            }
            line(project(root), project(tip), .70f * scale, black.alpha(.40f));
            a = c;
            b = d;
        }
    };
    Color olive = Color{.033f, .034f, .007f, .95f} * light;
    float spread = .78f + .22f * fish.drive;
    // Upper and lower tail lobes share the base and sweep in depth together.
    for (float side : {-1.f, 1.f}) {
        fin(
            21, olive, [&](float u) { return spine.at(228 + 4 * u, -1 + side * u * 8); },
            [&](float u) {
                float lobe = std::pow(u, 1.35f);
                float s = 269 + 29 * lobe - 10 * std::pow(u, 16.f);
                float z = 4.f * lobe * fish.drive * fish.wave(s + 21.f);
                return spine.at(s, -1 + side * spread * 34 * u, z);
            });
    }
    // Two separated dorsal fins and a swept anal fin.
    auto medianFin = [&](float start, float length, float height, float sweep, int rays) {
        float sign = height < 0 ? -1.f : 1.f;
        auto base = [&](float s) {
            auto r = section(s);
            return height < 0 ? r.top : r.belly;
        };
        fin(
            rays, olive,
            [&](float u) {
                float s = start + u * length;
                return spine.at(s, base(s) - sign * 4);
            },
            [&](float u) {
                float open = .64f + .32f * (1 - fish.drive);
                float h = height * open * std::pow(std::max(0.f, std::sin(pi * std::pow(u, .45f))), 1.25f);
                float s = start + u * length;
                return spine.at(s + sweep * std::sqrt(u), base(s + sweep * std::sqrt(u)) + h - sign,
                                1.7f * u * fish.wave(s + sweep * std::sqrt(u)));
            });
    };
    medianFin(75, 44, -23, 16, 12);
    medianFin(135, 35, -20, 22, 14);
    medianFin(147, 29, 18, 20, 11);

    // Depth-sort paired pelvic and pectoral fins against the torso so turning
    // through 360 degrees reveals both flanks smoothly with zero pop.
    float fan = clamp((1 - fish.drive) * (.56f + .44f * fish.wave(65.f)) + .45f * fish.flare);
    float rightCamZ = spine.frames[22].rightSide.z;
    auto drawPairedFins = [&](bool nearPass) {
        for (float side : {-1.f, 1.f}) {
            bool isNear = side * rightCamZ >= 0.f;
            if (isNear != nearPass)
                continue;
            float sideDim = isNear ? 1.f : .82f;
            // Pelvic fin beneath the belly.
            fin(
                9, olive * sideDim, [&](float u) { return spine.at(76 + 11 * u, 19, side * 2.f); },
                [&](float u) { return spine.at(111 + 13 * u, 39 - 14 * u, side * (6.f + 3.f * fish.flare)); });
            // Pectoral fin flaring smoothly to brake and pivot into turns.
            fin(
                16, olive * sideDim, [&](float u) { return spine.skin(65 + 4 * u, 4 + 9 * u, side); },
                [&](float u) {
                    return spine.at(113 - 21 * u - 14 * fan, 7 + 11 * fan + 12 * std::sin(u * pi * .66f),
                                    side * (17.f + 14.f * fan));
                });
        }
    };
    drawPairedFins(false);

    // Sweep elliptical sections about the articulated 3D centreline.
    // Single consistent winding (area < 0) works seamlessly across all 360 degrees.
    Color backTone{.004f, .011f, .007f};
    Color midTone{.079f, .10f, .068f};
    Color bellyTone{.18f, .20f, .15f};
    constexpr int sides = 32;
    std::array<Vertex, sides + 1> prev{}, ring{};
    auto triangle = [&](Vertex a, Vertex b, Vertex c) {
        float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (area < 0)
            mesh.vertices.insert(mesh.vertices.end(), {a, b, c});
    };
    for (int i = 0; i <= 80; ++i) {
        float s = std::min(float(i * Spine::step), 239.f);
        auto r = section(s);
        const auto &frame = spine.frames[i];
        float flankSpan = clamp((s - 48.f) / 22.f) * clamp((228.f - s) / 18.f);
        for (int j = 0; j <= sides; ++j) {
            float a = 2 * pi * j / sides, h = std::sin(a), z = std::cos(a);
            float y = mix(r.top, r.belly, .5f + .5f * h);
            Point pos = spine.at(s, y, z * r.halfWidth);
            V2 p = screen(pos);
            Point normal = frame.rightSide * z + frame.down * (h * .68f);
            float sheen = std::exp(-55.f * (normal.y + .12f) * (normal.y + .12f));
            float highlight = std::pow(clamp(.85f * normal.z - .53f * normal.y), 12.f);
            Color c = mix(backTone, midTone, clamp((h + .78f) * 1.68f));
            c = mix(c, bellyTone, clamp((h - .04f) * 1.9f));
            c = c * ((.19f + .81f * clamp(normal.z)) * (.66f + .83f * sheen + .92f * highlight) * light);
            if (accentStrength > .001f && flankSpan > 0.f) {
                // Subtle iridescent accent shimmer stripe along the upper lateral flank,
                // catching light as the body rolls and flexes without re-colouring the fish.
                float stripeBand = std::exp(-std::pow((y + 3.2f) / 4.2f, 2.f));
                float shimmer = .58f + .42f * std::sin(s * .055f - fish.phase * 1.35f + normal.z * 2.1f);
                float irid = flankSpan * stripeBand * clamp(normal.z) * (.48f + .52f * sheen) * shimmer *
                             accentStrength;
                float k = .42f * irid * light;
                c.r += accent.r * k;
                c.g += accent.g * k;
                c.b += accent.b * k;
            }
            ring[j] = {p.x, p.y, 1.6f + .8f * s / 239.f, 48.f + y / 40.f, c.r, c.g, c.b, 1};
            if (i && j) {
                triangle(prev[j - 1], ring[j - 1], ring[j]);
                triangle(prev[j - 1], ring[j], prev[j]);
            }
        }
        prev = ring;
    }
    drawPairedFins(true);

    // Eyes and nostrils on both sides of the tapered snout, smoothly culling
    // whichever cheek rotates behind the head.
    const auto &headFrame = spine.frames[11]; // s = 33
    for (float side : {-1.f, 1.f}) {
        Point cheekN = headFrame.rightSide * side + headFrame.forward * .38f + headFrame.down * (-.14f);
        float vis = clamp((cheekN.z - .04f) / .30f);
        if (vis <= .02f)
            continue;
        V2 eye = skin(33, -5, side);
        float xFwd = headFrame.forward.x;
        float size = .90f * scale * (.78f + .22f * vis);
        float rxScale = .58f + .42f * vis;
        disc(eye, 8 * size * rxScale, 7.5f * size, black.alpha(vis), black.alpha(0), 0, 20);
        disc(eye, 5.3f * size * rxScale, 5.4f * size, bronze.alpha(vis), black.alpha(vis), 0, 24);
        disc(eye, 4.5f * size * rxScale, 4.6f * size, black.alpha(vis), (bronze * 1.25f).alpha(vis), 0, 24);
        disc(eye + V2{xFwd * .6f, 0} * size, 3.3f * size * rxScale, 3.5f * size, black.alpha(vis),
             black.alpha(vis), 0, 20);
        disc(eye + V2{xFwd * 1.7f, -1.7f} * size, 1.4f * size * rxScale, 1.1f * size, (silver * 2.2f).alpha(vis),
             black.alpha(0), 0, 10);
        if (vis > .22f)
            disc(skin(17, -2, side), 1.3f * .90f * scale * rxScale, .85f * .90f * scale, black.alpha(vis),
                 black.alpha(.18f * vis), 0, 8);
    }
}

void Scene::nurseryFish() {
    NurseryVisitor fish = sim->nurseryVisitorPose(tickFraction);
    float theta = fish.facing() > 0.f ? fish.yaw : (pi - fish.yaw);
    SnookPose pose{fish.phase, fish.drive, theta, fish.pitch, fish.bank * fish.facing(), 0.f, 0.f};
    V2 centre = sim->nurseryVisitorPosition(fish);
    float path = mangroveSunPath(centre, sim->width, sim->polynyaX[1], renderTime);
    float sun = mangroveSunBreath(renderTime);
    float light = (.28f + .79f * sun * std::exp(-34.f * path * path)) * (.56f + .52f * fish.depth);
    drawSnookMesh(*this, mesh, *cam, pose, centre, fish.scale(), light, Color{.74f, .78f, .50f}, 0.f);
}

void Scene::snook(const Creature &c, Color col) {
    // True continuous 360-degree 3D heading with muscular C-bend curvature into turns.
    float turnCurv = clamp(c.yawVelocity * .34f, -.72f, .72f);
    float flare = clamp(std::abs(c.yawVelocity) * .45f, 0.f, 1.f);
    float theta = c.bodyYaw;
    // Gently point the nose slightly into depth climbs/dives when cruising straight.
    float straightness = std::abs(std::cos(theta));
    float zYaw = clamp(c.depthVel * 6.5f, -.32f, .32f) * straightness;
    theta += std::cos(theta) >= 0.f ? zYaw : -zYaw;
    float pitch = clamp(c.bodyPitch, -.42f, .42f);
    SnookPose pose{c.phase, clamp(c.swimDrive, 0.f, 1.15f), theta, pitch, c.snookBank, turnCurv, flare};
    float scale = NurseryVisitor::bodyScale * creatureScale(c);
    float light = 1.05f;
    if (sim->biome == 7) {
        float path = mangroveSunPath(c.p, sim->width, sim->polynyaX[1], renderTime);
        float sun = mangroveSunBreath(renderTime);
        light = (.28f + .79f * sun * std::exp(-34.f * path * path)) * (.56f + .52f * c.depth);
    } else if (sim->biome == 3) {
        light = .36f + 1.08f * sim->lairLight(c.p, c.depth);
    } else if (sim->biome == 4 || sim->biome == 5) {
        light = 1.22f;
    } else if (sim->biome == 0 || sim->biome == 1) {
        light = 1.15f;
    } else if (sim->biome == 6) {
        light = 1.05f;
    } else if (sim->biome == 2) {
        light = 1.0f;
    }
    drawSnookMesh(*this, mesh, *cam, pose, c.p, scale, light, col, 1.f);
}
} // namespace tank
