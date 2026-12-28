#pragma once
#include "palette.hpp"
#include "simulation.hpp"
#include "whale_mesh.hpp"
#include <memory>
#include <span>
namespace tank {
// Solid Whale Fall triangles use the spare V coordinate for view depth.
// Leave ordinary 2D triangles (UV 2,2) and line/glow coverage untouched.
constexpr float boneDepthBias = 512.f;
// Sunlit Reef material codes shared by the software preview and world.frag.
// Branch opacity is subtracted from the material code to leave UVs for AA.
constexpr float reefBackdrop = -521.f, reefShelf = -525.f, reefFoot = -530.f, reefBranch = -540.f;
struct Vertex {
    float x, y, u, v, r, g, b, a;
};
static_assert(sizeof(Vertex) == 32);
struct Camera {
    V2 centre{worldW * .5f, worldH * .5f};
    V2 extent{worldW, worldH};
    float zoom = 1;
    int width = 1440, height = 900;
    float scale() const { return std::min(width / extent.x, height / extent.y) * zoom; }
    V2 screen(V2 p) const { return (p - centre) * scale() + V2{width * .5f, height * .5f}; }
    V2 world(V2 p) const { return (p - V2{width * .5f, height * .5f}) / scale() + centre; }
    void clampToHabitat() {
        zoom = clamp(zoom, 1.f, 4.f);
        float s = scale();
        if (s <= 0.f)
            return;
        float halfW = width * .5f / s;
        float halfH = height * .5f / s;
        centre.x = halfW * 2.f >= extent.x ? extent.x * .5f : clamp(centre.x, halfW, extent.x - halfW);
        centre.y = halfH * 2.f >= extent.y ? extent.y * .5f : clamp(centre.y, halfH, extent.y - halfH);
    }
    void zoomAt(V2 pointer, float factor) {
        float prevZoom = zoom;
        V2 before = world(pointer);
        zoom = clamp(zoom * factor, 1.f, 4.f);
        if (zoom > prevZoom) {
            centre += before - world(pointer);
        } else if (zoom < prevZoom) {
            V2 home = extent * .5f;
            float t = prevZoom > 1.0001f ? clamp((prevZoom - zoom) / (prevZoom - 1.f)) : 1.f;
            centre = mix(centre, home, t);
        }
        clampToHabitat();
    }
};
// One instance per visible fish. The vertex shader builds the same eight-sided
// cross sections for all instances, then bends them along the swimming axis.
struct SardineInstance {
    V3 position;
    float size;
    V3 direction;
    float beat;
    Color tint;
};
static_assert(sizeof(SardineInstance) == 48);
// Regular shoals share the index buffer and three vec4 input slots with
// Silver Tide, but use the simulated turn and the tank's planar camera.
struct ShoalInstance {
    V2 position;
    float size{}, model{};
    float yaw{}, pitch{}, drive{}, beat{};
    Color tint;
};
static_assert(sizeof(ShoalInstance) == sizeof(SardineInstance));
struct Mesh {
    std::vector<SardineInstance> school;
    std::vector<ShoalInstance> shoal;
    struct Draw {
        uint32_t first, count;
        bool cached;
        uint8_t layerPercent{}; // Vent plume coverage or Luminous Deep plant depth + 1 (zero for unlit draws).
        bool school{}; // first and count address instances instead of vertices.
    };
    std::vector<Vertex> vertices;
    // Vulkan can gather the worker outputs directly into its mapped buffer.
    // CPU consumers and Silver Tide (which appends a shark) use vertices.
    std::vector<std::vector<Vertex>> parts;
    size_t streamedVertices{};
    size_t dynamicCount() const { return streamedVertices + vertices.size(); }
    void copyDynamicVertices(Vertex *destination) const;
    // Immutable storage also identifies the upload across frames and different scenes.
    std::shared_ptr<const std::vector<Vertex>> staticVertices;
    std::vector<Draw> draws;
    size_t vertexCount() const { return dynamicCount() + (staticVertices ? staticVertices->size() : 0); }
    template <typename F> void forEachDraw(F emit) const {
        if (draws.empty() && !vertices.empty())
            emit(Draw{0, uint32_t(vertices.size()), false});
        for (Draw draw : draws)
            emit(draw);
    }
    std::span<const Vertex> range(Draw draw) const {
        if (draw.school || (streamedVertices && !draw.cached))
            return {};
        return std::span<const Vertex>(draw.cached ? *staticVertices : vertices).subspan(draw.first, draw.count);
    }
    void triangle(V2 a, V2 b, V2 c, Color ca, Color cb, Color cc);
    void triangle(V2 a, V2 b, V2 c, Color col) { triangle(a, b, c, col, col, col); }
    void line(V2 a, V2 b, float width, Color ca, Color cb);
    void line(V2 a, V2 b, float width, Color c) { line(a, b, width, c, c); }
    void disc(V2 p, float rx, float ry, Color centre, Color edge, float angle = 0, int segments = 24);
    void glow(V2 p, float radius, Color c);
    void rect(float x, float y, float w, float h, Color c);
};
struct Scene {
    enum class Output { Contiguous, Vulkan };
    explicit Scene(Output output = Output::Contiguous) : output(output) {}
    Mesh mesh;
    void build(const Simulation &sim, const Camera &cam, int mode, bool currents, int selected = -1,
               int palette = 0, float tickFraction = 1.f);

  private:
    const Simulation *sim{};
    const Camera *cam{};
    int mode{};
    int palette{};
    float tickFraction{1.f};
    float renderTime{};
    float subTickOffset() const { return (tickFraction - 1.f) / 60.f; }
    Output output;
    size_t previousVisitorSlot{};
    std::vector<Vertex> visitorVertices;
    Camera staticCamera;
    int cachedBiome{-1};
    uint32_t iceSeed{};
    float iceWidth{};
    std::array<float, 3> iceOpenings{};
    std::vector<CoralColony> cachedCorals;
    std::vector<Mesh::Draw> staticRanges;
    bool staticCacheMatches() const;
    void line(V2 a, V2 b, float width, Color c);
    void glow(V2 p, float r, Color c);
    void disc(V2 p, float rx, float ry, Color c, Color edge, float angle = 0, int n = 24);
    void creature(const Creature &c, ShoalInstance &fish);
    float sealDepth() const;
    void seal();
    void turtle();
    void eel(const Creature &c, Color col);
    void shoalFish(const Creature &c, Color col);
    void plant(const Plant &p, bool background = false);
    void deepMound(V2 centre, float rx, float ry, float depth, float rockiness, float opacity = 1.f);
    void kelpFrond(const Kelp &plant);
    void kelpUnderstory();
    void propRoot(const PropRoot &root);
    void mangroveLeaf(const MangroveLeaf &leaf, float size, float rest, float opacity);
    void leafLitter();
    void nurseryFish();
    void snook(const Creature &c, Color col);
    void backgroundTerrain();
    void terrain();
    void iceCeiling(int band);
    void chimney(const Chimney &ch);
    void grottoLayer(bool background);
    void grottoBubbles(float time);
    void octopusShadow(const Creature &c, float gap, float depthFade);
    void denShell(const LairDen &den, int i);
    float boneWidth{};
    BoneCoverage boneCoverage;
    void distantVisitor();
    void schoolLayers();
    void whaleLayer(bool rear, const BoneCoverage &coverage);
    void osedax();
    void reefLayer(bool background);
    void coral(const CoralColony &colony);
    void smokePlume(float opacity);
    void inkCloud(const InkCloud &cloud);
    void siltCloud(const SiltPuff &puff);
    void siltVolume(float zMin, float zMax);
    void nutrients(int begin, int end);
    void snow(int begin, int end);
    void flowVectors();
    void overlay(int selected);
};
} // namespace tank
