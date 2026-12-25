#include "ui.hpp"
#include "whale_mesh.hpp"
#include <fstream>
#include <stdexcept>
namespace tank {
struct Pixel {
    float r{}, g{}, b{};
};
static Pixel operator+(Pixel a, Pixel b) {
    return {a.r + b.r, a.g + b.g, a.b + b.b};
}
static Pixel operator*(Pixel a, float b) {
    return {a.r * b, a.g * b, a.b * b};
}
static float edge(V2 a, V2 b, V2 c) {
    return (c.x - a.x) * (b.y - a.y) - (c.y - a.y) * (b.x - a.x);
}
static void previewBones(std::vector<Pixel> &image, const RenderSettings &settings, bool rear, float *depth);

static float reefNoise(float x, float y) {
    int ix = int(std::floor(x)), iy = int(std::floor(y));
    auto sample = [](int i, int j) { return random01(uint32_t(i) * 73856093u ^ uint32_t(j) * 19349663u); };
    float fx = x - ix, fy = y - iy;
    return mix(mix(sample(ix, iy), sample(ix + 1, iy), fx), mix(sample(ix, iy + 1), sample(ix + 1, iy + 1), fx), fy);
}

static void raster(std::vector<Pixel> &image, int w, int h, std::span<const Vertex> vertices,
                   const Atlas *atlas, const RenderSettings *settings = nullptr,
                   float *depthBuffer = nullptr, bool rear = false, float *boneDepth = nullptr) {
    for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
        auto a = vertices[i], b = vertices[i + 1], c = vertices[i + 2];
        bool reef = settings && settings->biome == 4;
        if (reef && a.a <= reefBranch) {
            a.a = reefBranch - a.a;
            b.a = reefBranch - b.a;
            c.a = reefBranch - c.a;
        }
        if (settings && settings->biome == 2 && (a.a == -260.f || a.a == -755.f))
            continue; // Distant volcanic formations and light-revealed rift seabed use Vulkan shaders.
        if (settings && settings->biome == 3 && a.a == -512.f)
            continue; // Rock contact shadows require the Vulkan coverage buffer.
        if (settings && settings->biome == 6 && (a.a == -540.f || a.a == -545.f)) {
            // Each consecutive run of coverage quads represents one depth layer.
            if (i == 0 || vertices[i - 1].a != a.a)
                previewBones(image, *settings, a.a == -540.f, boneDepth);
            continue;
        }
        V2 pa{a.x, a.y}, pb{b.x, b.y}, pc{c.x, c.y};
        float area = edge(pa, pb, pc);
        if (std::abs(area) < .001f)
            continue;
        int minX = int(clamp(std::floor(std::min({a.x, b.x, c.x})), 0, w - 1)),
            maxX = int(clamp(std::ceil(std::max({a.x, b.x, c.x})), 0, w - 1));
        int minY = int(clamp(std::floor(std::min({a.y, b.y, c.y})), 0, h - 1)),
            maxY = int(clamp(std::ceil(std::max({a.y, b.y, c.y})), 0, h - 1));
        for (int y = minY; y <= maxY; y++)
            for (int x = minX; x <= maxX; x++) {
                V2 p{x + .5f, y + .5f};
                float wa = edge(pb, pc, p) / area, wb = edge(pc, pa, p) / area, wc = 1 - wa - wb;
                if (wa < 0 || wb < 0 || wc < 0)
                    continue;
                float alpha = a.a * wa + b.a * wb + c.a * wc;
                float u = a.u * wa + b.u * wb + c.u * wc, v = a.v * wa + b.v * wb + c.v * wc;
                if (reef && (a.a == reefShelf || a.a == reefBackdrop)) {
                    // Approximate the two projected shelves without the GPU rock bake.
                    if (v < 595.f)
                        continue;
                    bool back = a.a == reefBackdrop;
                    float crest = back ? 630.f : reefFloorY(u, settings->camera.extent.x) - 125.f;
                    float relief = 1.8f * reefNoise(.022f * u, .027f * v) + reefNoise(.075f * u, .07f * v) +
                                   .45f * reefNoise(.28f * u, .28f * v) - 1.62f;
                    float below = v - crest + 11.f * relief;
                    if (below < 0.f)
                        continue;
                    float haze = back ? .85f : .74f * clamp(1.f - below / 116.f);
                    Pixel stone{.047f, .036f, .035f};
                    image[y * w + x] = stone * ((.78f + .48f * relief) * (1.f - haze)) +
                                       Pixel{.004f, .078f, .172f} * haze;
                    continue;
                }
                if (reef && a.a == reefFoot) {
                    // Soft contact patch in place of the textured rock lip.
                    float grain = reefNoise(u * 11.f, v * 6.f);
                    float cover = clamp((v + .6f - grain * .5f - .43f * u * u) * 5.f) * clamp(1.f - u * u - v * v);
                    auto &dst = image[y * w + x];
                    dst = dst * (1.f - cover) + (Pixel{a.r, a.g, a.b} * .09f + Pixel{.014f, .016f, .018f}) *
                                                  (cover * (.4f + grain));
                    continue;
                }
                if (boneDepth && alpha >= 0 && u > 1.5f && u < 2.5f && v > 256.f &&
                    boneDepth[y * w + x] > v - boneDepthBias)
                    continue;
                if (depthBuffer) {
                    // The projected bone triangles carry world Z in the unused V component.
                    auto &nearest = depthBuffer[y * w + x];
                    if ((v < 0) != rear || v <= nearest || u > whaleBed)
                        continue;
                    nearest = v;
                }
                bool mound = settings && settings->biome == 0 && alpha < -755.f;
                bool silt = settings && (settings->biome == 6 || settings->biome == 0) && alpha < -690.f && !mound;
                bool sedVol = settings && settings->biome == 6 && alpha < -520.f && alpha > -539.f;
                if (mound || sedVol)
                    continue;
                bool dust = settings && settings->biome == 6 && alpha < -500.f && alpha > -520.f;
                bool substrate = !atlas && alpha < 0;
                bool distant = substrate && !silt && alpha <= -600.f;
                float depth = substrate ? -alpha - (silt ? 700.f : distant ? 600.f : 1.f) : 0;
                if (substrate) {
                    alpha = 1;
                } else if (atlas && u < 1.5f) {
                    float px = clamp(u * atlas->width - .5f, 0, atlas->width - 1.001f);
                    float py = clamp(v * atlas->height - .5f, 0, atlas->height - 1.001f);
                    int tx = int(px), ty = int(py);
                    float fx = px - tx, fy = py - ty;
                    auto texel = [&](int xx, int yy) {
                        return atlas->pixels[yy * atlas->width + xx] / 255.f;
                    };
                    alpha *= mix(mix(texel(tx, ty), texel(tx + 1, ty), fx),
                                 mix(texel(tx, ty + 1), texel(tx + 1, ty + 1), fx), fy);
                } else if (!atlas && !depthBuffer && u < 1.5f) {
                    float r = u * u + v * v;
                    if (r > 1)
                        continue;
                    float f = clamp((r - .6f) / .4f);
                    alpha *= std::exp(-5 * r) * (1 - f * f * (3 - 2 * f));
                } else if (!atlas && !depthBuffer && u > 2.5f) {
                    float halfCore = std::max(0.f, u - 3.f);
                    float edge0 = std::max(0.f, halfCore - .45f), edge1 = halfCore + .85f;
                    float f = clamp((std::abs(v) - edge0) / std::max(.001f, edge1 - edge0));
                    alpha *= 1 - f * f * (3 - 2 * f);
                }
                Pixel color{a.r * wa + b.r * wb + c.r * wc, a.g * wa + b.g * wb + c.g * wc,
                            a.b * wa + b.b * wb + c.b * wc};
                if (settings && settings->biome == 1 && a.a == -100.f) {
                    // The ice mesh carries its baked lighting in RGB.
                    float fog = clamp((540.f - u) / 1600.f);
                    color = color * (1.f - fog) + image[y * w + x] * fog;
                } else if (dust) {
                    float r2 = u * u + v * v;
                    color = Pixel{.008f, .012f, .014f} * (1.f - .74f * a.g);
                    alpha = a.r * std::exp(-4.f * r2) * clamp((1.f - r2) / .46f);
                } else if (silt) {
                    float wRay = (whaleBed - whaleEyeY) / (v - whaleEyeY);
                    float z = whaleEyeZ * (1.f - wRay), bx = (u - settings->camera.extent.x * .5f) * wRay;
                    alpha = clamp((z + 1340.f) / 1040.f);
                    float relief = .92f + .16f * std::sin(.134f * z + 4 * std::sin(.012f * bx + .01f * z));
                    color = color * (relief * (1 - .79f * clamp((z - 160.f) / 320.f)));
                } else if (substrate) {
                    // The CPU fallback approximates the GPU relief material.
                    uint32_t cell = uint32_t(int(std::floor(u * .72f))) * 73856093u ^
                                    uint32_t(int(std::floor(v * .72f))) * 19349663u;
                    float grain = random01(cell), exposure = std::exp(-depth * .026f);
                    color = color * ((.55f + .65f * grain) * (.3f + .7f * exposure));
                    if (grain > .9f)
                        color = color + Pixel{.003f, .0035f, .0025f} * std::exp(-depth * .12f);
                    if (distant)
                        color = color * .28f + Pixel{.0006f, .011f, .013f};
                }
                auto &dst = image[y * w + x];
                dst = color * alpha + dst * (1 - alpha);
            }
    }
}
// The headless software preview uses the same instances and depth split as
// Vulkan, with lighting evaluated at the vertices instead of per fragment.
static void previewBones(std::vector<Pixel> &image, const RenderSettings &settings, bool rear, float *depth) {
    const auto &cam = settings.camera;
    auto &mesh = WhaleMeshBundle::get();
    std::vector<Vertex> projected, tris;
    for (const auto &bone : whaleLayout(cam.extent.x)) {
        auto &piece = mesh.pieces[bone.piece];
        projected.clear();
        for (uint32_t i = 0; i < piece.vertexCount; ++i) {
            const auto &vertex = mesh.vertices[piece.firstVertex + i];
            auto transform = [&](int row, const auto &v) {
                auto &r = bone.rows[row];
                return r[0] * v[0] + r[1] * v[1] + r[2] * v[2];
            };
            V2 pos = bone.project(vertex, cam.extent.x);
            float z = transform(2, vertex.position) + bone.rows[2][3];
            float nx = transform(0, vertex.normal), ny = transform(1, vertex.normal);
            float nz = transform(2, vertex.normal);
            float len = std::sqrt(nx * nx + ny * ny + nz * nz + .001f);
            Pixel lit = Pixel{.46f, .68f, .91f} * (.004f + .03f * clamp(-ny / len));
            for (int j = 0; j < settings.bioLightCount; ++j) {
                auto &l = settings.bioLights[j];
                float x = l.x - pos.x, y = l.y - pos.y, dz = l.z - z;
                float d2 = x * x + y * y + dz * dz + .01f;
                float q = d2 / (l.radius * l.radius);
                if (q >= 1)
                    continue;
                float diffuse = clamp(.2f + (nx * x + ny * y + nz * dz) / (len * std::sqrt(d2)));
                lit = lit +
                      Pixel{l.r, l.g, l.b} * (diffuse * .19f * l.intensity * (1 - q) * (1 - q) / (.048f + q));
            }
            lit = lit * (vertex.ao * (.16f + .34f * vertex.stain) * std::exp(.0044f * std::min(z, 0.f)));
            V2 p = cam.screen(pos);
            float y = transform(1, vertex.position) + bone.rows[1][3];
            projected.push_back({p.x, p.y, y, z, lit.r, lit.g, lit.b, 1.f});
        }
        tris.clear();
        for (uint32_t i = 0; i < piece.indexCount; ++i)
            tris.push_back(projected[mesh.indices[piece.firstIndex + i]]);
        raster(image, cam.width, cam.height, tris, nullptr, nullptr, depth, rear);
    }
}

// Software fallback for the instanced pass. Use the same projected spine,
// swimming phases and back-to-front order, with vertex-lit flanks.
static void previewShoal(std::vector<Pixel> &image, std::span<const ShoalInstance> fishList, const Camera &cam) {
    Mesh batch;
    for (const auto &fish : fishList) {
        bool reef = fish.model == float(FishModel::Reef);
        V2 p = cam.screen(fish.position);
        float size = fish.size * cam.scale();
        V2 axis = rotate({size, 0}, fish.pitch);
        V2 down{-axis.y, axis.x};
        float side = std::cos(fish.yaw);
        float radius = std::hypot(.4f * side, (reef ? .074f : .046f) * std::sin(fish.yaw));
        V2 tail = p - axis * (.35f * side);
        V2 tip = tail - axis * (.21f * std::cos(fish.yaw + .18f * fish.drive * std::sin(fish.beat)));
        Color tint = fish.tint;
        Color flank = reef ? tint : mix(tint, Color{.65f, .83f, .92f, tint.a}, .45f);
        for (float sign : {-1.f, 1.f}) {
            V2 edge = p + down * (sign * (reef ? .135f : .082f));
            Color rim = tint * (sign < 0 ? .29f : .73f);
            batch.triangle(tail, tip + down * (sign * (reef ? .17f : .105f)), tip + axis * (.11f * side),
                           tint * .55f);
            batch.triangle(p - axis * radius, p, edge, rim, flank, rim);
            batch.triangle(p, p + axis * radius, edge, flank, rim, rim);
        }
    }
    raster(image, cam.width, cam.height, batch.vertices, nullptr);
}

static void previewSchool(std::vector<Pixel> &image, std::span<const SardineInstance> fishList,
                          const RenderSettings &settings) {
    const auto &cam = settings.camera;
    Mesh batch;
    for (const auto &fish : fishList) {
        V2 p = cam.screen(schoolProjection(fish.position, cam.extent.x));
        V2 nose = cam.screen(schoolProjection(fish.position + fish.direction * fish.size, cam.extent.x));
        V2 axis = norm(nose - p);
        float size = schoolScale(fish.position.z) * fish.size * cam.scale();
        V2 down = V2{-axis.y, axis.x} * (axis.x < 0 ? -size : size);
        V2 forward = axis * std::max(length(nose - p), size * .11f);
        V2 tail = p - forward * .35f;
        V2 tip = tail - forward * .2f + down * (.06f * fish.direction.z * std::sin(fish.beat));
        float sun = std::exp(-2.5f * clamp(.5f + fish.position.y / worldH));
        float haze = clamp((550.f - fish.position.z) / 1300.f);
        float glint =
            .55f + .45f * std::cos(fish.position.x * .016f + fish.position.y * .024f - settings.time * 1.82f);
        Color blue = Color{.002f, .142f, .36f} * sun;
        auto lit = [&](float light) { return mix(fish.tint.alpha(1) * light, blue, haze * .8f); };
        Color back = lit(.007f);
        Color silver = lit(.02f + sun * (.33f + glint * glint) * (1 - .8f * fish.tint.a));
        V2 belly = p + forward * .12f;
        for (float sign : {-1.f, 1.f}) {
            V2 edge = belly + down * (sign * .079f);
            Color rim = sign < 0 ? back : lit(.02f + .3f * sun);
            batch.triangle(tail, belly, edge, back, silver, rim);
            batch.triangle(belly, p + forward * .43f, edge, silver, back, rim);
            batch.triangle(tail, tip + down * (sign * .105f), tip + forward * .11f, back.alpha(.8f));
        }
        if (batch.vertices.size() >= 8192) {
            raster(image, cam.width, cam.height, batch.vertices, nullptr);
            batch.vertices.clear();
        }
    }
    raster(image, cam.width, cam.height, batch.vertices, nullptr);
}

void preview(const std::string &path, const Mesh &world, const Mesh &ui, const Atlas &atlas,
             const RenderSettings &settings) {
    int w = settings.camera.width, h = settings.camera.height;
    std::vector<Pixel> image(size_t(w) * h);
    float t = settings.time;
    // CPU approximation of the water shader. Geometry and glyphs are the same
    // buffers sent to Vulkan; this path is for machines without a Vulkan device.
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            V2 p = settings.camera.world({x + .5f, y + .5f});
            V2 q{p.x / settings.camera.extent.x, p.y / settings.camera.extent.y};
            float depth = clamp(q.y), beam = 0;
            for (int i = 0; i < 5; i++) {
                float ray = q.x - (.12f + i * .23f + .018f * std::sin(t * .09f + i * 2)) -
                            depth * (.12f + .025f * std::sin(t * .07f + i));
                beam += std::exp(-ray * ray / (.0008f + depth * .003f)) * std::exp(-depth * 2.7f);
            }
            float haze = .5f + .2f * std::sin(q.x * 9 + q.y * 13 + t * .014f);
            Pixel col{mix(.0005f, .0001f, depth) + .0003f * haze, mix(.002f, .0003f, depth) + .0008f * haze,
                      mix(.004f, .001f, depth) + .0015f * haze};
            col = col + Pixel{.004f, .012f, .017f} * (beam * (.7f + .3f * haze));
            const auto &water = paletteAt(settings.palette).water;
            col.r *= water.r;
            col.g *= water.g;
            col.b *= water.b;
            if (settings.biome == 4) {
                col = Pixel{.003f, .078f, .17f} + Pixel{.016f, .18f, .19f} *
                      ((1.f - clamp(depth * 1.6f)) * (.72f + .32f * haze + beam * .24f));
            }
            if (settings.biome == 6) {
                float band = depth - .57f;
                col = Pixel{.00013f, .00032f, .0005f} +
                      Pixel{.0035f, .008f, .013f} * (std::exp(-depth * 6.f) * (.73f + .45f * haze)) +
                      Pixel{.0016f, .0044f, .0066f} * (std::exp(-19.f * band * band) * (.5f + haze));
            }
            if (settings.biome == silverTide || isDirected3dBiome(settings.biome)) {
                float x = q.x-.46f;
                float sun = std::exp(-27*x*x - 14*depth);
                col = Pixel{.0003f,.004f,.032f}+Pixel{.001f,.29f,.56f}*std::exp(-3.5f*depth)
                    + Pixel{.09f,.38f,.46f}*(beam*.7f) + Pixel{1.4f,1.6f,1.4f}*sun;
            }
            if (settings.biome == 7) {
                float x = q.x - .53f;
                float path = mangroveSunPath(p, settings.camera.extent.x, settings.polynyaX[1], t);
                float angle = path / (.39f + depth);
                float rays =
                    .58f + .27f * std::sin(angle * 81 + t * .24f) + .14f * std::sin(angle * 163 - t * .4f);
                float bank = clamp((p.y - 675.f + 488.f * x * x) / 218.f);
                float shafts = std::exp(-18 * angle * angle) * rays * mangroveSunBreath(t);
                col = Pixel{.003f, .011f, .006f} + Pixel{.016f, .079f, .039f} * std::exp(-14 * x * x) +
                      Pixel{.54f, .46f, .13f} * (shafts * std::exp(-3.2f * depth));
                col = col * (1 - bank) + Pixel{.009f, .006f, .002f} * (bank * (.28f + shafts));
            }
            if (settings.biome == 5) {
                float x = q.x - settings.polynyaX[1] - .115f - .012f * std::sin(.13f * t);
                float gap = std::exp(-16.f * (q.x - .5f) * (q.x - .5f));
                float ray = (x + .27f * depth) / (.115f + depth);
                float shafts = .5f + .27f * std::sin(ray * 48.f + .32f * t) +
                               .22f * std::cos(ray * 113.f - .41f * t);
                float light = std::exp(-ray * ray * .73f - 4.2f * depth);
                col = Pixel{.0003f, .005f, .007f} +
                      Pixel{.001f, .19f, .16f} * ((.08f + .92f * gap) * (1.f - depth)) +
                      Pixel{.11f, .43f, .009f} * std::exp(-17.f * (x + .26f) * (x + .26f) - 6.f * depth) +
                      Pixel{.03f, 1.2f, .84f} * (shafts * shafts * light) +
                      Pixel{1.f, 1.f, .66f} * std::exp(-x * x * 75.f - depth * 22.f);
            }
            V2 v{float(x) / w - .5f, float(y) / h - .5f};
            image[y * w + x] = col * clamp(1 - dot(v, v) * .85f, .3f, 1);
        }
    if (settings.journey) {
        const auto &s = settings.journey->swimmer;
        Mesh marker;
        V2 centre{w*.5f, h*.5f}, f{std::cos(s.yaw), -std::sin(s.yaw)}, side{-f.y, f.x};
        float size = std::min(w, h)*.14f;
        Color shell{.24f,.26f,.095f}, skin{.34f,.44f,.21f};
        for (float sign : {-1.f, 1.f}) {
            V2 tip = centre + (side*sign + f*.23f)*size;
            marker.triangle(centre + f*(size*.5f), tip, centre, skin);
            marker.disc(centre + (side*sign-f*1.5f)*(size*.39f),size*.19f,size*.1f,skin,shell,-s.yaw);
        }
        marker.disc(centre+f*(size*.8f),size*.22f,size*.13f,skin,shell,-s.yaw);
        marker.disc(centre,size*.71f,size*.49f,skin,shell,-s.yaw);
        raster(image,w,h,marker.vertices,nullptr);
    }
    std::vector<float> bones;
    if (settings.biome == 6)
        bones.assign(image.size(), -10000.f);
    world.forEachDraw([&](Mesh::Draw draw) {
        if (draw.school) {
            if (!world.shoal.empty())
                previewShoal(image, std::span(world.shoal).subspan(draw.first, draw.count), settings.camera);
            else
                previewSchool(image, std::span(world.school).subspan(draw.first, draw.count), settings);
            return;
        }
        raster(image, w, h, world.range(draw), nullptr, &settings, nullptr, false, bones.empty() ? nullptr : bones.data());
    });
    // Separable bloom approximation, deliberately kept independent of GPU code.
    std::vector<Pixel> blur;
    if (settings.bloom > 0.f) {
        blur.resize(image.size());
        for (size_t i = 0; i < image.size(); ++i) {
            Pixel p = image[i];
            float k = clamp((std::max({p.r, p.g, p.b}) - .20f) / .55f);
            blur[i] = p * (k * k * (3.f - 2.f * k));
        }
        std::vector<Pixel> horizontal(image.size());
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                Pixel p{};
                float sum = 0;
                for (int k = -10; k <= 10; k += 2) {
                    float weight = std::exp(-k * k / 30.f);
                    p = p + blur[y * w + std::clamp(x + k, 0, w - 1)] * weight;
                    sum += weight;
                }
                horizontal[y * w + x] = p * (1 / sum);
            }
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                Pixel p{};
                float sum = 0;
                for (int k = -10; k <= 10; k += 2) {
                    float weight = std::exp(-k * k / 30.f);
                    p = p + horizontal[std::clamp(y + k, 0, h - 1) * w + x] * weight;
                    sum += weight;
                }
                blur[y * w + x] = p * (1 / sum);
            }
    }
    for (size_t i = 0; i < image.size(); i++) {
        Pixel glow = blur.empty() ? Pixel{} : blur[i] * settings.bloom;
        auto p = image[i] + glow;
        if (settings.biome == 7) {
            float y = settings.camera.world({float(i % w), float(i / w)}).y;
            float fog = .37f * clamp((y - 365.f) / 430.f);
            float shade = clamp((y - 755.f) / 370.f);
            p = (p * (1 - fog) + Pixel{.052f, .029f, .008f} * (fog * (1 - .94f * shade))) * (1 - .38f * shade);
        }
        if (settings.biome == 6) {
            V2 q = settings.camera.world({float(i % w), float(i / w)});
            float y = (q.y - 775.f - 45.f * std::sin(.005f * q.x + .061f * t)) / 182.f;
            float fog = .04f + .15f * std::exp(-y * y);
            p = image[i] * (1 - fog) + Pixel{.0032f, .0078f, .0102f} * fog + glow;
            p = p * .83f;
        }
        image[i] = {std::pow(1 - std::exp(-p.r * 1.3f), 1 / 2.2f),
                    std::pow(1 - std::exp(-p.g * 1.3f), 1 / 2.2f),
                    std::pow(1 - std::exp(-p.b * 1.3f), 1 / 2.2f)};
    }
    raster(image, w, h, ui.vertices, &atlas);
    std::ofstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot write preview " + path);
    file << "P6\n" << w << ' ' << h << "\n255\n";
    for (auto p : image) {
        unsigned char rgb[3] = {static_cast<unsigned char>(clamp(p.r) * 255),
                                static_cast<unsigned char>(clamp(p.g) * 255),
                                static_cast<unsigned char>(clamp(p.b) * 255)};
        file.write(reinterpret_cast<char *>(rgb), 3);
    }
    if (!file)
        throw std::runtime_error("Preview write failed");
}
} // namespace tank
