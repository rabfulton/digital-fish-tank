#pragma once
#include <memory>
#include <string>
#include <vulkan/vulkan.h>

namespace tank {
// Owns one background-layer surface. The renderer must be destroyed before this object.
// The stub implementation keeps Wayland libraries optional for ordinary builds.
class WaylandDesktop {
  public:
    WaylandDesktop();
    ~WaylandDesktop();
    WaylandDesktop(const WaylandDesktop &) = delete;
    WaylandDesktop &operator=(const WaylandDesktop &) = delete;

    static bool supported();
    void open(const std::string &outputName, bool overlay = false);
    bool dispatch(); // Nonblocking; false when the compositor closes the surface/output.
    VkSurfaceKHR createVulkanSurface(VkInstance instance) const;
    int width() const;
    int height() const;
    int refreshRate() const;
    const std::string &outputName() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace tank
