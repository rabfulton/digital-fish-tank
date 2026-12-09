#pragma once
#include "scene.hpp"
#include <memory>
#include <string>
struct SDL_Window;
namespace tank {
struct Atlas {
    int width{}, height{};
    std::vector<unsigned char> pixels;
};
struct RenderSettings {
    float time{}, bloom{.35f};
    Camera camera;
    bool geometryChanged = true;
    int palette{};
};
class Renderer {
  public:
    Renderer();
    ~Renderer();
    Renderer(const Renderer &) = delete;
    Renderer &operator=(const Renderer &) = delete;
    void init(SDL_Window *window, int width, int height, const Atlas &atlas, bool validation = false);
    bool draw(const Mesh &world, const Mesh &ui, const RenderSettings &settings);
    void capture(const std::string &path);
    void resize();
    std::string deviceName() const;
    uint32_t validationErrors() const;
    bool computeField(Simulation &simulation, float dt);
    double gpuMilliseconds() const;
    bool hasFieldCompute() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace tank
