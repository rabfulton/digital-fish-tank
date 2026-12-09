# Digital Fish Tank

[![Watch Digital Fish Tank](video/fishtank.gif)](video/fishtank.mp4)

**[Watch the full video](video/fishtank.mp4)**

A luminous alien biosphere for the Linux desktop: schooling fish, pulsing jellyfish, swimming shrimp, nutrient trails, and flowing currents. Written in C++20 with SDL2 and Vulkan graphics and compute.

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

Press **H** for controls. **P** cycles the named colour schemes; **Shift+P** cycles backwards. Click open water to release nutrients and attract nearby fish. Right-click to tap the glass and scatter them. NVIDIA GPUs are preferred automatically. Use the normal `build/` executable for desktop use; `build-sanitize/` is a slower diagnostic build.
