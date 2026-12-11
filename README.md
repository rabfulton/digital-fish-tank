# Digital Fish Tank

[![Watch Digital Fish Tank on YouTube](video/showcase.jpg)](https://youtu.be/hJV2qDZkpfw)

**[Watch the showcase video with soundscape on YouTube](https://youtu.be/hJV2qDZkpfw)**

A luminous alien biosphere for the Linux desktop: schooling fish, pulsing jellyfish, swimming shrimp, nutrient trails, and flowing currents. Written in C++20 with SDL2 and Vulkan graphics and compute.

## Gallery

| The Luminous Deep | The Subglacial Vault |
| :---: | :---: |
| ![The Luminous Deep](screenshots/Luminous_Deep.png) | ![The Subglacial Vault](screenshots/Subglacial_Vault.png) |
| **The Sulphur Spires** | **Biome Studio** |
| ![The Sulphur Spires](screenshots/Sulphur_Spires.png) | ![Biome Studio](screenshots/Settings.png) |

## Build and run

Requires a C++20 compiler, CMake, Ninja, pkg-config, Vulkan headers/loader and a working graphics driver, `glslc`, SDL2, SDL2_ttf, and DejaVu fonts.

```sh
make
./run.sh
```

For fullscreen without the interface:

```sh
./run.sh --fullscreen --no-ui
```

For an X11 animated desktop spanning all monitors:

```sh
./run.sh --root --fps 30
```

This mode hides the interface, stays beneath other windows, and passes clicks through to the desktop. Stop it with Ctrl+C in the launching terminal. It needs X11/Xext development headers when building. The tank covers the desktop wallpaper and icons; application windows and panels remain above it.

For a native Wayland desktop on **one Hyprland monitor**, enable the optional backend:

```sh
cmake -S . -B build-wayland -G Ninja -DCMAKE_BUILD_TYPE=Release -DTANK_WAYLAND_DESKTOP=ON
cmake --build build-wayland
./build-wayland/digital-fish-tank --wayland-root --output DP-1 --fps 30
```

Replace `DP-1` with a monitor name from `hyprctl monitors`. Omit `--output` to use
the first advertised monitor. Each launch uses one output; there is no spanning.
The compositor determines the size, so `--width` and `--height` do not set the
wallpaper dimensions. The background has no interface, takes no keyboard focus,
and passes pointer input through. Stop it with Ctrl+C or SIGTERM. If the selected
output is disconnected or the compositor closes the background, the app exits.
Integer scaling is supported, with fractional scaling when the compositor
provides the fractional-scale and viewporter protocols.

Wayland desktop support is **off by default**. Enabling it additionally requires
a C compiler, Wayland client development files (1.20+), `wayland-scanner`, and
`wayland-protocols` (1.31+). The layer-shell protocol definition is included in the repository; the
build does not download protocols. Normal builds and X11 mode do not require these
additional dependencies. GNOME integration is not provided.

Run this command inside your Hyprland session. Configure your other wallpaper
renderer so that it does not also draw on the selected output. Existing options
such as `--biome sulphur_spires --quality high --smoke-lighting low`, `--frames N`,
and `--profile` also work in Wayland desktop mode. Captures and simulation-only
options cannot be combined with desktop mode. This backend has been compile-checked;
live compositor, scaling, and monitor-change behavior still need testing on Wayland.

Press **H** for controls. **P** cycles the named colour schemes. Click open water to release nutrients and attract nearby fish. Right-click to tap the glass and scatter them. NVIDIA GPUs are preferred automatically. Use the normal `build/` executable for desktop use; `build-sanitize/` is a slower diagnostic build.

Click the gear button to open Graphics settings. **Smoke & lighting → Low** uses softer,
texture-based smoke and disables rock self-shadows in The Sulphur Spires while
retaining creature lights.
