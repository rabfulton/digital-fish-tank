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

This mode hides the interface, stays beneath other windows, and passes clicks through to the desktop. Stop it with Ctrl+C in the launching terminal. It needs X11/Xext development headers when building; Wayland is unsupported. The tank covers the desktop wallpaper and icons; application windows and panels remain above it.

Press **H** for controls. **P** cycles the named colour schemes. Click open water to release nutrients and attract nearby fish. Right-click to tap the glass and scatter them. NVIDIA GPUs are preferred automatically. Use the normal `build/` executable for desktop use; `build-sanitize/` is a slower diagnostic build.

Click the gear button to open Graphics settings. **Smoke & lighting → Low** uses softer,
texture-based smoke and disables rock self-shadows in The Sulphur Spires while
retaining creature lights.
