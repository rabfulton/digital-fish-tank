#include "ui.hpp"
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
static void raster(std::vector<Pixel> &image, int w, int h, std::span<const Vertex> vertices,
                   const Atlas *atlas) {
    for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
        auto a = vertices[i], b = vertices[i + 1], c = vertices[i + 2];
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
                bool substrate = !atlas && alpha < 0;
                bool distant = substrate && alpha <= -600.f;
                float depth = substrate ? -alpha - (distant ? 600.f : 1.f) : 0;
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
                } else if (!atlas && u < 1.5f) {
                    float r = u * u + v * v;
                    if (r > 1)
                        continue;
                    float f = clamp((r - .6f) / .4f);
                    alpha *= std::exp(-5 * r) * (1 - f * f * (3 - 2 * f));
                } else if (!atlas && u > 2.5f) {
                    float halfCore = std::max(0.f, u - 3.f);
                    float edge0 = std::max(0.f, halfCore - .45f), edge1 = halfCore + .85f;
                    float f = clamp((std::abs(v) - edge0) / std::max(.001f, edge1 - edge0));
                    alpha *= 1 - f * f * (3 - 2 * f);
                }
                Pixel color{a.r * wa + b.r * wb + c.r * wc, a.g * wa + b.g * wb + c.g * wc,
                            a.b * wa + b.b * wb + c.b * wc};
                if (substrate) {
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
    world.forEachDraw([&](Mesh::Draw draw) { raster(image, w, h, world.range(draw), nullptr); });
    // Separable bloom approximation, deliberately kept independent of GPU code.
    auto blur = image;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            Pixel p{};
            float sum = 0;
            for (int k = -10; k <= 10; k += 2) {
                float weight = std::exp(-k * k / 30.f);
                p = p + image[y * w + std::clamp(x + k, 0, w - 1)] * weight;
                sum += weight;
            }
            blur[y * w + x] = p * (1 / sum);
        }
    auto horizontal = blur;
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
    for (size_t i = 0; i < image.size(); i++) {
        auto p = image[i] + blur[i] * settings.bloom;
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
