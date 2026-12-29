#pragma once
#include "scene.hpp"
#include <functional>
#include <memory>
#include <string>
#include <string_view>
struct SDL_Window;
namespace tank {
class WaylandDesktop;
class X11Embedded;
struct Atlas {
    int width{}, height{};
    std::vector<unsigned char> pixels;
};
struct PlumeVent {
    float u{}, v{}, radiusU{.015f}, strength{1.f};
};
struct BioLight {
    float x{}, y{}, radius{240.f}, intensity{};
    float r{}, g{}, b{}, z{};
};
struct RenderSettings {
    float time{}, bloom{};
    Camera camera;
    bool geometryChanged = true;
    int palette{};
    int biome{};
    int quality = 2;       // 0 = Low, 1 = Medium, 2 = High
    float renderScale = 1.f; // Internal HDR scene scale (0.5..1.0); UI always renders at 100% native pixels.
    int msaa = 1;          // 3D hardware MSAA samples: 1 (Off), 2, or 4
    std::array<float, 3> polynyaX{.21f, .53f, .81f};
    float massifX{1440.f}, massifHeight{460.f}, massifSeed{42.f};
    // Hydrothermal GPU smoke uses the water field. Several biomes share the creature lights.
    const Simulation *plumeWater{};
    uint32_t plumeSeed{};
    bool paused = false;
    std::array<PlumeVent, 12> vents{};
    int ventCount{};
    float tapU{}, tapV{}, tapStrength{};
    std::array<BioLight, 16> bioLights{};
    int bioLightCount{};
    bool lowSmokeLighting = false;
    const voyage::Journey *journey{};
    const shipwreck::World *wreck{};
};
struct GpuPassTimings {
    double totalMs{};
    double fieldMs{};
    double bakeMs{};
    double plumeMs{};
    double sedimentMs{};
    double backgroundMs{};
    double worldMs{};
    double voyageMs{};
    double blurMs{};
    double compositeMs{};
    double uiMs{};
};
struct InitProgress {
    int completed{};
    int total{};
    float elapsed{};
    std::string_view stage;
};
using LoadingFrameFn = std::function<const Mesh &(const InitProgress &, int width, int height)>;
class Renderer {
  public:
    Renderer();
    ~Renderer();
    Renderer(const Renderer &) = delete;
    Renderer &operator=(const Renderer &) = delete;
    bool init(SDL_Window *window, int width, int height, const Atlas &atlas, bool validation = false,
              LoadingFrameFn onLoading = {});
    void init(WaylandDesktop &desktop, const Atlas &atlas, bool validation = false);
    void init(X11Embedded &embedded, const Atlas &atlas, bool validation = false);
    bool draw(const Mesh &world, const Mesh &ui, const RenderSettings &settings);
    void capture(const std::string &path);
    void resize();
    std::string deviceName() const;
    std::string deviceTypeName() const;
    bool isIntegratedGpu() const;
    int recommendedQuality() const;
    uint32_t validationErrors() const;
    bool computeField(Simulation &simulation, float dt);
    double gpuMilliseconds() const;
    GpuPassTimings gpuPassTimings() const;
    bool hasFieldCompute() const;
    bool prefersCpuField() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace tank
