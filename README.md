# Digital Fish Tank

[![Watch Digital Fish Tank on YouTube](video/showcase.jpg)](https://youtu.be/MsXusVDc0FQ)

**[Watch the showcase video with soundscape on YouTube](https://youtu.be/MsXusVDc0FQ)**

A luminous alien biosphere for the Linux desktop: schooling fish, pulsing jellyfish, swimming shrimp, nutrient trails, and flowing currents. Written in C++20 with SDL2 and Vulkan graphics and compute.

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

Desktop background mode requires layer-shell support. Tested on Hyprland;
GNOME is unsupported. Wayland dependencies are optional for the X11 build.

## Run

For a normal window, launch the matching build:

```sh
./run.sh                              # X11 build
./build-wayland/digital-fish-tank      # Wayland build
./run.sh --biome kelp_forest           # Start among the giant kelp
./run.sh --biome mangrove_roots        # Watch the nursery under the canopy
./run.sh --biome whale_fall            # Explore the abyssal bone garden
```

In **The Mangrove Roots**, watch for a larger fish crossing the clearing in the
first half-minute. The two juvenile shoals scatter into the roots and regroup
after it passes. Press **A** to preview or mute the rain, wind, distant birds,
falling drops and wind chimes individually. Each breeze swings a simulated
clapper among four to seven tuned bamboo, glass or bronze chimes.

For a close-up of the skull and ribcage at the default window size, run
`./run.sh --biome whale_fall --no-ui --seconds 15 --focus 795 660 2.1 --render bones.ppm`.
The skeleton comes from `data/whale_fall.mesh`. Set `TANK_DATA_DIR` to load it from another directory.

For a desktop background:

```sh
./run.sh --root --fps 30                                    # X11
./build-wayland/digital-fish-tank --wayland-root --fps 30    # Wayland
```

X11 spans all monitors. Wayland uses one monitor; add `--output NAME` to select it.
Stop desktop mode with Ctrl+C.

Use `--help` for launch options. Press **H** for controls and click the gear button
for Graphics settings.

For the full command-line reference, local JSON remote control API (`ctl`), scripting
examples, and XFCE/Hyprland screensaver guides, see
[CLI, Remote Control API & Screensaver Guide](docs/CLI_AND_API.md).
