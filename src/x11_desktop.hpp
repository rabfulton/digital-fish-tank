#pragma once
#include <cstdint>
#include <memory>
#include <vulkan/vulkan.h>

struct SDL_Window;
namespace tank {
class X11Desktop {
  public:
    void attach(SDL_Window *window);
    void update();

  private:
    SDL_Window *window{};
    uint32_t lastCheck{};
    int width{}, height{};
};

// Attaches Vulkan rendering directly to an existing X11 window (e.g. XScreenSaver / xfce4-screensaver).
// The renderer must be destroyed before this object.
class X11Embedded {
  public:
    X11Embedded();
    ~X11Embedded();
    X11Embedded(const X11Embedded &) = delete;
    X11Embedded &operator=(const X11Embedded &) = delete;

    static bool supported();
    void open(unsigned long windowId);
    bool dispatch(); // Non-blocking; false when the host window is destroyed or display closes.
    VkSurfaceKHR createVulkanSurface(VkInstance instance) const;
    int width() const;
    int height() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace tank
