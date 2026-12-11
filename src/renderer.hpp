#pragma once
#include "scene.hpp"
#include <memory>
#include <string>
struct SDL_Window;
namespace tank {
class WaylandDesktop;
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
    float time{}, bloom{.35f};
    Camera camera;
    bool geometryChanged = true;
    int palette{};
    int biome{};
    int quality = 2;       // 0 = Low, 1 = Medium, 2 = High
    float renderScale = 1.f; // Internal HDR scene scale (0.5..1.0); UI always renders at 100% native pixels.
    std::array<float, 3> polynyaX{.21f, .53f, .81f};
    float massifX{1440.f}, massifHeight{460.f}, massifSeed{42.f};
    // Hydrothermal GPU smoke plume & dynamic bioluminescence lighting (active when biome == 2).
    float plumeDt{1.f / 60.f};
    float currentStrength{1.f};
    uint32_t plumeSeed{};
    bool paused = false;
    std::array<PlumeVent, 12> vents{};
    int ventCount{};
    float tapU{}, tapV{}, tapStrength{};
    std::array<BioLight, 16> bioLights{};
    int bioLightCount{};
    bool lowSmokeLighting = false;
};
class Renderer {
  public:
    Renderer();
    ~Renderer();
    Renderer(const Renderer &) = delete;
    Renderer &operator=(const Renderer &) = delete;
    void init(SDL_Window *window, int width, int height, const Atlas &atlas, bool validation = false);
    void init(WaylandDesktop &desktop, const Atlas &atlas, bool validation = false);
    bool draw(const Mesh &world, const Mesh &ui, const RenderSettings &settings);
    void capture(const std::string &path);
    void resize();
    std::string deviceName() const;
    std::string deviceTypeName() const;
    bool isIntegratedGpu() const;
    bool isIntelGpu() const;
    int recommendedQuality() const;
    uint32_t validationErrors() const;
    bool computeField(Simulation &simulation, float dt);
    double gpuMilliseconds() const;
    bool hasFieldCompute() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace tank
