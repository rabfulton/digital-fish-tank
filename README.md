# Digital Fish Tank

[![Watch Digital Fish Tank on YouTube](video/showcase.jpg)](https://youtu.be/H1ZKDxxBVUc)

A living aquarium for Linux, built with C++20, SDL2 and Vulkan. Watch schools of
fish and pulsing jellyfish in a window, as desktop wallpaper or as a screensaver.

[Soundscapes](docs/SOUNDSCAPES.md) · [CLI, Remote Control API & Screensavers](docs/CLI_AND_API.md)

## Gallery

| The Kelp Forest | The Subglacial Vault |
| :---: | :---: |
| ![The Kelp Forest](screenshots/Kelp_forest.png) | ![The Subglacial Vault](screenshots/Subglacial_Vault.png) |
| **The Whale Fall** | **Biome Studio** |
| ![The Whale Fall](screenshots/Whale_fall.png) | ![Biome Studio](screenshots/Settings.png) |

## Packages

GitHub releases provide DEB and RPM packages with both X11 and Wayland support,
while Arch-based distributions can install [digital-fish-tank-git from the AUR](https://aur.archlinux.org/packages/digital-fish-tank-git).
See [packaging](packaging/README.md) for release and build details.

## Build

Requires a C++20 compiler, CMake, Ninja, pkg-config, Vulkan headers/loader and a
working Vulkan driver, `glslc`, SDL2, SDL2_ttf, and DejaVu fonts.

### X11

Also requires X11/Xext development libraries for desktop background mode.

```sh
make
```

### Wayland

Also requires a C compiler, Wayland client development files (1.20+),
`wayland-scanner`, and `wayland-protocols` (1.31+).

```sh
make wayland
```

Desktop background mode requires layer-shell support. It works on Hyprland.
GNOME is unsupported. Wayland dependencies are optional for the X11 build.

## Run

Launch in a window with an optional starting biome.

```sh
./run.sh                              # X11
./build-wayland/digital-fish-tank      # Wayland
./run.sh --biome mangrove_roots        # Start under the mangrove canopy
```

For desktop wallpaper, use the matching command and press Ctrl+C to stop.

```sh
./run.sh --root --fps 30                                    # X11
./build-wayland/digital-fish-tank --wayland-root --fps 30    # Wayland
```

X11 spans all monitors. Wayland uses one monitor. Add `--output NAME` to select it.

Use `--help` for launch options. In the tank, press **H** for controls, **A** for
Acoustics or click the gear for graphics settings.
