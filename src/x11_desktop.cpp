#include "x11_desktop.hpp"
#include <SDL.h>
#include <stdexcept>
#if defined(TANK_HAVE_X11) && defined(SDL_VIDEO_DRIVER_X11)
#include <SDL_syswm.h>
#include <X11/Xutil.h>
#include <X11/extensions/shape.h>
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

    // Own a drawable child, never the actual root window. Closing the tank
    // therefore leaves the desktop and its root properties untouched.
    XSetWindowAttributes attributes{};
    attributes.override_redirect = True;
    XChangeWindowAttributes(display, native, CWOverrideRedirect, &attributes);
    XReparentWindow(display, native, root.root, 0, 0);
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
    XLowerWindow(display, native);
    SDL_ShowWindow(window);
    XLowerWindow(display, native);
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
} // namespace tank
