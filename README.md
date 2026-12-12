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
```

For a desktop background:

```sh
./run.sh --root --fps 30                                    # X11
./build-wayland/digital-fish-tank --wayland-root --fps 30    # Wayland
```

X11 spans all monitors. Wayland uses one monitor; add `--output NAME` to select it.
Stop desktop mode with Ctrl+C.

Use `--help` for launch options. Press **H** for controls and click the gear button
for Graphics settings.

Press **B** to cycle through biomes, or **Shift+B** to go back. In **The Kelp
Forest**, try tapping the glass beside a tall stem. Watch the ripple travel
through the suspended particles and the shoals dart for cover.

### Soundscapes

Press **A** to preview sounds and adjust the mix. Each tank remembers your
choices separately for each biome. An asterisk marks a choice you've made.
The other switches follow the latest defaults when you update the application.
**BIOME MIX** restores the current biome's defaults, keeping the master volume,
mute setting and choices in other habitats.

Older custom mixes stay with the habitat recorded in the save. If you used to
carry one mix across habitats, choose **BIOME MIX** in that habitat to start
fresh.
