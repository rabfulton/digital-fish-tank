#include "x11_desktop.hpp"
#include <SDL.h>
#include <algorithm>
#include <cerrno>
#include <sstream>
#include <stdexcept>
#if defined(TANK_HAVE_X11)
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/shape.h>
#include <poll.h>
#include <vulkan/vulkan_xlib.h>
#endif
#if defined(TANK_HAVE_X11) && defined(SDL_VIDEO_DRIVER_X11)
#include <SDL_syswm.h>
namespace {
SDL_SysWMinfo nativeWindow(SDL_Window *window) {
    SDL_SysWMinfo info{};
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_X11)
        throw std::runtime_error("--root requires SDL's X11 video backend");
    return info;
}
XWindowAttributes rootAttributes(const SDL_SysWMinfo &info) {
    XWindowAttributes attributes{};
    if (!XGetWindowAttributes(info.info.x11.display, info.info.x11.window, &attributes) ||
        !XGetWindowAttributes(info.info.x11.display, attributes.root, &attributes))
        throw std::runtime_error("Cannot read X11 root window geometry");
    return attributes;
}
} // namespace
#endif

#if defined(TANK_HAVE_X11)
namespace {
thread_local bool x11ErrorOccurred = false;
int catchX11Error(Display *, XErrorEvent *) {
    x11ErrorOccurred = true;
    return 0;
}
} // namespace
#endif

namespace tank {
void X11Desktop::attach(SDL_Window *target) {
#if defined(TANK_HAVE_X11) && defined(SDL_VIDEO_DRIVER_X11)
    auto info = nativeWindow(target);
    auto root = rootAttributes(info);
    Display *display = info.info.x11.display;
    Window native = info.info.x11.window;
    int event, error, major, minor;
    if (!XShapeQueryExtension(display, &event, &error) || !XShapeQueryVersion(display, &major, &minor) ||
        (major == 1 && minor < 1))
        throw std::runtime_error("--root requires X11 SHAPE 1.1 for desktop input passthrough");

    // Let the window manager stack this desktop window above an existing
    // desktop background (such as xfdesktop) and below ordinary applications.
    // Bypassing the manager and lowering to the root hides it behind XFCE.
    auto atom = [&](const char *name) { return XInternAtom(display, name, False); };
    Atom desktop = atom("_NET_WM_WINDOW_TYPE_DESKTOP");
    XChangeProperty(display, native, atom("_NET_WM_WINDOW_TYPE"), XA_ATOM, 32, PropModeReplace,
                    reinterpret_cast<unsigned char *>(&desktop), 1);
    Atom states[] = {atom("_NET_WM_STATE_BELOW"), atom("_NET_WM_STATE_STICKY"),
                     atom("_NET_WM_STATE_SKIP_TASKBAR"), atom("_NET_WM_STATE_SKIP_PAGER")};
    XChangeProperty(display, native, atom("_NET_WM_STATE"), XA_ATOM, 32, PropModeReplace,
                    reinterpret_cast<unsigned char *>(states), 4);
    unsigned long allDesktops = 0xffffffffUL;
    XChangeProperty(display, native, atom("_NET_WM_DESKTOP"), XA_CARDINAL, 32, PropModeReplace,
                    reinterpret_cast<unsigned char *>(&allDesktops), 1);
    XWMHints hints{};
    hints.flags = InputHint;
    hints.input = False;
    XSetWMHints(display, native, &hints);
    XShapeCombineRectangles(display, native, ShapeInput, 0, 0, nullptr, 0, ShapeSet, Unsorted);

    window = target;
    width = root.width;
    height = root.height;
    SDL_SetWindowPosition(window, 0, 0);
    SDL_SetWindowSize(window, width, height);
    SDL_ShowWindow(window);
    XSync(display, False);
    lastCheck = SDL_GetTicks();
#else
    (void)target;
    throw std::runtime_error("--root needs an SDL X11 build and X11/Xext development libraries");
#endif
}
void X11Desktop::update() {
#if defined(TANK_HAVE_X11) && defined(SDL_VIDEO_DRIVER_X11)
    uint32_t now = SDL_GetTicks();
    if (!window || now - lastCheck < 1000)
        return;
    lastCheck = now;
    auto root = rootAttributes(nativeWindow(window));
    if (root.width != width || root.height != height) {
        width = root.width;
        height = root.height;
        SDL_SetWindowPosition(window, 0, 0);
        SDL_SetWindowSize(window, width, height);
    }
#endif
}

struct X11Embedded::Impl {
    int width{}, height{};
    bool closed = false;
#if defined(TANK_HAVE_X11)
    Display *display{};
    Window window{};

    ~Impl() {
        if (display)
            XCloseDisplay(display);
    }

    void open(unsigned long windowId) {
        if (windowId == 0)
            throw std::runtime_error("Invalid X11 window ID 0");
        display = XOpenDisplay(nullptr);
        if (!display)
            throw std::runtime_error("Cannot open X11 display for --window-id");
        window = Window(windowId);

        x11ErrorOccurred = false;
        auto prevHandler = XSetErrorHandler(catchX11Error);
        XWindowAttributes attrs{};
        Status ok = XGetWindowAttributes(display, window, &attrs);
        // Only listen for resize/destroy events; leave keyboard/pointer events to the host screensaver.
        if (ok && !x11ErrorOccurred)
            XSelectInput(display, window, StructureNotifyMask);
        XSync(display, False);
        XSetErrorHandler(prevHandler);

        if (!ok || x11ErrorOccurred || attrs.width <= 0 || attrs.height <= 0) {
            XCloseDisplay(display);
            display = nullptr;
            window = 0;
            std::ostringstream oss;
            oss << "Cannot attach to X11 window 0x" << std::hex << windowId;
            throw std::runtime_error(oss.str());
        }
        width = attrs.width;
        height = attrs.height;
        closed = false;
    }

    bool dispatch() {
        if (!display || closed)
            return false;
        pollfd pfd{ConnectionNumber(display), POLLIN, 0};
        if (::poll(&pfd, 1, 0) > 0 && (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) {
            closed = true;
            return false;
        }
        while (XPending(display) > 0) {
            XEvent ev{};
            XNextEvent(display, &ev);
            if (ev.type == ConfigureNotify && ev.xconfigure.window == window) {
                if (ev.xconfigure.width > 0 && ev.xconfigure.height > 0) {
                    width = ev.xconfigure.width;
                    height = ev.xconfigure.height;
                }
            } else if (ev.type == DestroyNotify && ev.xdestroywindow.window == window) {
                closed = true;
                return false;
            }
        }
        return !closed;
    }
#endif
};

X11Embedded::X11Embedded() : impl(std::make_unique<Impl>()) {}
X11Embedded::~X11Embedded() = default;

bool X11Embedded::supported() {
#if defined(TANK_HAVE_X11)
    return true;
#else
    return false;
#endif
}

void X11Embedded::open(unsigned long windowId) {
#if defined(TANK_HAVE_X11)
    impl->open(windowId);
#else
    (void)windowId;
    throw std::runtime_error("--window-id requires X11 development libraries");
#endif
}

bool X11Embedded::dispatch() {
#if defined(TANK_HAVE_X11)
    return impl->dispatch();
#else
    return false;
#endif
}

VkSurfaceKHR X11Embedded::createVulkanSurface(VkInstance instance) const {
#if defined(TANK_HAVE_X11)
    auto create = reinterpret_cast<PFN_vkCreateXlibSurfaceKHR>(
        vkGetInstanceProcAddr(instance, "vkCreateXlibSurfaceKHR"));
    if (!create)
        throw std::runtime_error("The Vulkan driver does not support Xlib surfaces");
    VkXlibSurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR};
    info.dpy = impl->display;
    info.window = impl->window;
    VkSurfaceKHR surface{};
    VkResult status = create(instance, &info, nullptr, &surface);
    if (status != VK_SUCCESS)
        throw std::runtime_error("Cannot create an X11 Vulkan surface: " + std::to_string(status));
    return surface;
#else
    (void)instance;
    throw std::runtime_error("--window-id requires X11 development libraries");
#endif
}

int X11Embedded::width() const {
    return impl->width;
}

int X11Embedded::height() const {
    return impl->height;
}

} // namespace tank
