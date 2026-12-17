#include "wayland_desktop.hpp"
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cstring>
#include <stdexcept>
#include <vector>

#if defined(TANK_HAVE_WAYLAND_DESKTOP)
#include "fractional-scale-v1-client-protocol.h"
#include "viewporter-client-protocol.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include <poll.h>
#include <vulkan/vulkan_wayland.h>
#include <wayland-client.h>
#endif

namespace tank {
struct WaylandDesktop::Impl {
    int width{}, height{}, logicalWidth{}, logicalHeight{}, refresh = 60;
    std::string outputName, error;
    bool closed = false, configured = false;
#if defined(TANK_HAVE_WAYLAND_DESKTOP)
    struct Output {
        Impl *owner{};
        uint32_t global{};
        wl_output *handle{};
        std::string name;
        int scale = 1, refresh = 60000;
    };
    wl_display *display{};
    wl_registry *registry{};
    wl_compositor *compositor{};
    zwlr_layer_shell_v1 *shell{};
    wl_surface *surface{};
    zwlr_layer_surface_v1 *layer{};
    wp_viewporter *viewporter{};
    wp_viewport *viewport{};
    wp_fractional_scale_manager_v1 *scaleManager{};
    wp_fractional_scale_v1 *fractionalScale{};
    uint32_t scale120 = 120;
    std::vector<std::unique_ptr<Output>> outputs;
    Output *selected{};

    ~Impl() {
        if (layer)
            zwlr_layer_surface_v1_destroy(layer);
        if (fractionalScale)
            wp_fractional_scale_v1_destroy(fractionalScale);
        if (viewport)
            wp_viewport_destroy(viewport);
        if (surface)
            wl_surface_destroy(surface);
        for (auto &output : outputs)
            if (output->handle)
                wl_output_release(output->handle);
        if (scaleManager)
            wp_fractional_scale_manager_v1_destroy(scaleManager);
        if (viewporter)
            wp_viewporter_destroy(viewporter);
        if (shell)
            zwlr_layer_shell_v1_destroy(shell);
        if (compositor)
            wl_compositor_destroy(compositor);
        if (registry)
            wl_registry_destroy(registry);
        if (display)
            wl_display_disconnect(display);
    }

    void updateSize() {
        if (!configured || !surface || !selected)
            return;
        uint32_t factor = viewport ? scale120 : uint32_t(selected->scale) * 120;
        int64_t pixelW = (int64_t(logicalWidth) * factor + 119) / 120;
        int64_t pixelH = (int64_t(logicalHeight) * factor + 119) / 120;
        if (pixelW < 1 || pixelH < 1 || pixelW > INT_MAX || pixelH > INT_MAX) {
            error = "Wayland supplied an invalid background size or scale";
            return;
        }
        width = int(pixelW);
        height = int(pixelH);
        if (viewport) {
            wl_surface_set_buffer_scale(surface, 1);
            wp_viewport_set_destination(viewport, logicalWidth, logicalHeight);
        } else {
            wl_surface_set_buffer_scale(surface, selected->scale);
        }
    }

    static void global(void *data, wl_registry *registry, uint32_t id, const char *interface,
                       uint32_t version) {
        auto &self = *static_cast<Impl *>(data);
        if (std::strcmp(interface, wl_compositor_interface.name) == 0 && version >= 3) {
            self.compositor = static_cast<wl_compositor *>(
                wl_registry_bind(registry, id, &wl_compositor_interface, std::min(version, 4u)));
        } else if (std::strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0 && version >= 3) {
            self.shell = static_cast<zwlr_layer_shell_v1 *>(
                wl_registry_bind(registry, id, &zwlr_layer_shell_v1_interface, 3));
        } else if (std::strcmp(interface, wp_viewporter_interface.name) == 0) {
            self.viewporter =
                static_cast<wp_viewporter *>(wl_registry_bind(registry, id, &wp_viewporter_interface, 1));
        } else if (std::strcmp(interface, wp_fractional_scale_manager_v1_interface.name) == 0) {
            self.scaleManager = static_cast<wp_fractional_scale_manager_v1 *>(
                wl_registry_bind(registry, id, &wp_fractional_scale_manager_v1_interface, 1));
        } else if (std::strcmp(interface, wl_output_interface.name) == 0 && version >= 4) {
            // Version 4 supplies connector names such as DP-1, matching `hyprctl monitors`.
            auto output = std::make_unique<Output>();
            output->owner = &self;
            output->global = id;
            output->handle =
                static_cast<wl_output *>(wl_registry_bind(registry, id, &wl_output_interface, 4));
            static const wl_output_listener listener = {
                .geometry = [](void *, wl_output *, int32_t, int32_t, int32_t, int32_t, int32_t, const char *,
                               const char *, int32_t) {},
                .mode =
                    [](void *data, wl_output *, uint32_t flags, int32_t, int32_t, int32_t refresh) {
                        auto &output = *static_cast<Output *>(data);
                        if ((flags & WL_OUTPUT_MODE_CURRENT) && refresh > 0) {
                            output.refresh = refresh;
                            if (output.owner->selected == &output)
                                output.owner->refresh = std::max(1, (refresh + 500) / 1000);
                        }
                    },
                .done =
                    [](void *data, wl_output *) {
                        auto &output = *static_cast<Output *>(data);
                        if (output.owner->selected == &output)
                            output.owner->updateSize();
                    },
                .scale = [](void *data, wl_output *,
                            int32_t scale) { static_cast<Output *>(data)->scale = std::max(1, scale); },
                .name = [](void *data, wl_output *,
                           const char *name) { static_cast<Output *>(data)->name = name; },
                .description = [](void *, wl_output *, const char *) {}};
            wl_output_add_listener(output->handle, &listener, output.get());
            self.outputs.push_back(std::move(output));
        }
    }

    static void globalRemove(void *data, wl_registry *, uint32_t id) {
        auto &self = *static_cast<Impl *>(data);
        for (auto &output : self.outputs)
            if (output->global == id && output->handle) {
                if (self.selected == output.get())
                    self.closed = true;
                wl_output_release(output->handle);
                output->handle = nullptr;
            }
    }

    bool pump(int timeoutMs) {
        // Use prepare/read/cancel so this queue can share the display with Vulkan's WSI queue.
        while (wl_display_prepare_read(display) != 0)
            if (wl_display_dispatch_pending(display) < 0)
                throw std::runtime_error("Cannot dispatch Wayland desktop events");
        if (closed || !error.empty()) {
            wl_display_cancel_read(display);
            return false;
        }
        int flushed = wl_display_flush(display);
        if (flushed < 0 && errno != EAGAIN) {
            wl_display_cancel_read(display);
            throw std::runtime_error("Cannot flush the Wayland desktop connection");
        }
        pollfd fd{wl_display_get_fd(display), short(POLLIN | (flushed < 0 ? POLLOUT : 0)), 0};
        int ready = poll(&fd, 1, timeoutMs);
        if (ready > 0 && (fd.revents & POLLIN)) {
            if (wl_display_read_events(display) < 0)
                throw std::runtime_error("Wayland desktop connection was lost");
        } else {
            wl_display_cancel_read(display);
        }
        if ((ready < 0 && errno != EINTR) || (ready > 0 && (fd.revents & (POLLERR | POLLHUP | POLLNVAL))))
            throw std::runtime_error("Wayland desktop connection was lost");
        if (wl_display_dispatch_pending(display) < 0)
            throw std::runtime_error("Cannot dispatch Wayland desktop events");
        return !closed;
    }

    void open(const std::string &requested, bool overlay) {
        display = wl_display_connect(nullptr);
        if (!display)
            throw std::runtime_error(
                "Cannot connect to Wayland; run Wayland layer-shell modes inside your compositor session");
        registry = wl_display_get_registry(display);
        static const wl_registry_listener registryListener = {global, globalRemove};
        wl_registry_add_listener(registry, &registryListener, this);
        // First discover globals, then receive the names/modes of newly bound outputs.
        if (wl_display_roundtrip(display) < 0 || wl_display_roundtrip(display) < 0)
            throw std::runtime_error("Cannot enumerate Wayland desktop outputs");
        if (!compositor || !shell)
            throw std::runtime_error(
                "--wayland-root requires a compositor with layer-shell v3 (such as Hyprland)");
        for (auto &output : outputs)
            if (output->handle && (requested.empty() || output->name == requested)) {
                selected = output.get();
                break;
            }
        if (!selected) {
            std::string message = requested.empty() ? "No named Wayland output is available"
                                                    : "Wayland output not found: " + requested;
            message += ". Available outputs:";
            for (auto &output : outputs)
                if (output->handle)
                    message += " " + output->name;
            throw std::runtime_error(message);
        }
        outputName = selected->name;
        refresh = std::max(1, (selected->refresh + 500) / 1000);
        scale120 = uint32_t(selected->scale) * 120;
        surface = wl_compositor_create_surface(compositor);
        static const wl_surface_listener surfaceListener = {
            .enter = [](void *, wl_surface *, wl_output *) {},
            .leave = [](void *, wl_surface *, wl_output *) {}};
        wl_surface_add_listener(surface, &surfaceListener, this);
        if (viewporter && scaleManager) {
            viewport = wp_viewporter_get_viewport(viewporter, surface);
            fractionalScale = wp_fractional_scale_manager_v1_get_fractional_scale(scaleManager, surface);
            static const wp_fractional_scale_v1_listener listener = {
                .preferred_scale = [](void *data, wp_fractional_scale_v1 *, uint32_t scale) {
                    auto &self = *static_cast<Impl *>(data);
                    if (scale > 0) {
                        self.scale120 = scale;
                        self.updateSize();
                    }
                }};
            wp_fractional_scale_v1_add_listener(fractionalScale, &listener, this);
        }
        layer = zwlr_layer_shell_v1_get_layer_surface(
            shell, surface, selected->handle,
            overlay ? ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY : ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND,
            "digital-fish-tank");
        static const zwlr_layer_surface_v1_listener layerListener = {
            .configure =
                [](void *data, zwlr_layer_surface_v1 *layer, uint32_t serial, uint32_t w, uint32_t h) {
                    auto &self = *static_cast<Impl *>(data);
                    zwlr_layer_surface_v1_ack_configure(layer, serial);
                    if (!w || !h || w > INT_MAX || h > INT_MAX) {
                        self.error = "Wayland supplied an invalid background size";
                        return;
                    }
                    self.logicalWidth = int(w);
                    self.logicalHeight = int(h);
                    self.configured = true;
                    self.updateSize();
                },
            .closed = [](void *data, zwlr_layer_surface_v1 *) { static_cast<Impl *>(data)->closed = true; }};
        zwlr_layer_surface_v1_add_listener(layer, &layerListener, this);
        zwlr_layer_surface_v1_set_anchor(
            layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                       ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_set_size(layer, 0, 0);
        zwlr_layer_surface_v1_set_exclusive_zone(layer, -1);
        zwlr_layer_surface_v1_set_keyboard_interactivity(layer,
                                                         ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
        if (!overlay) {
            wl_region *input = wl_compositor_create_region(compositor);
            wl_surface_set_input_region(surface, input);
            wl_region_destroy(input);
        }
        // Layer-shell requires an empty commit/configure handshake before Vulkan attaches a buffer.
        wl_surface_commit(surface);
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!configured && !closed && error.empty()) {
            int remaining = int(std::chrono::duration_cast<std::chrono::milliseconds>(
                                    deadline - std::chrono::steady_clock::now())
                                    .count());
            if (remaining <= 0)
                throw std::runtime_error("Timed out waiting for the Wayland background configuration");
            pump(remaining);
        }
        if (!error.empty())
            throw std::runtime_error(error);
        if (closed)
            throw std::runtime_error("Wayland closed the background before it could be shown");
    }
#endif
};

WaylandDesktop::WaylandDesktop() : impl(std::make_unique<Impl>()) {}
WaylandDesktop::~WaylandDesktop() = default;
bool WaylandDesktop::supported() {
#if defined(TANK_HAVE_WAYLAND_DESKTOP)
    return true;
#else
    return false;
#endif
}
void WaylandDesktop::open(const std::string &outputName, bool overlay) {
#if defined(TANK_HAVE_WAYLAND_DESKTOP)
    impl->open(outputName, overlay);
#else
    (void)outputName;
    (void)overlay;
    throw std::runtime_error(
        "Wayland desktop support was not built; configure with -DTANK_WAYLAND_DESKTOP=ON");
#endif
}
bool WaylandDesktop::dispatch() {
#if defined(TANK_HAVE_WAYLAND_DESKTOP)
    bool active = impl->pump(0);
    if (!impl->error.empty())
        throw std::runtime_error(impl->error);
    return active;
#else
    return false;
#endif
}
VkSurfaceKHR WaylandDesktop::createVulkanSurface(VkInstance instance) const {
#if defined(TANK_HAVE_WAYLAND_DESKTOP)
    auto create = reinterpret_cast<PFN_vkCreateWaylandSurfaceKHR>(
        vkGetInstanceProcAddr(instance, "vkCreateWaylandSurfaceKHR"));
    if (!create)
        throw std::runtime_error("The Vulkan driver does not support Wayland surfaces");
    VkWaylandSurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR};
    info.display = impl->display;
    info.surface = impl->surface;
    VkSurfaceKHR result{};
    VkResult status = create(instance, &info, nullptr, &result);
    if (status != VK_SUCCESS)
        throw std::runtime_error("Cannot create a Wayland Vulkan surface: " + std::to_string(status));
    return result;
#else
    (void)instance;
    throw std::runtime_error("Wayland desktop support was not built");
#endif
}
int WaylandDesktop::width() const {
    return impl->width;
}
int WaylandDesktop::height() const {
    return impl->height;
}
int WaylandDesktop::refreshRate() const {
    return impl->refresh;
}
const std::string &WaylandDesktop::outputName() const {
    return impl->outputName;
}
} // namespace tank
