# Digital Fish Tank

| [![Watch Digital Fish Tank on YouTube](video/showcase.jpg)](https://youtu.be/H1ZKDxxBVUc) | [![Watch The Silver Tide on YouTube](video/showcase2.png)](https://www.youtube.com/watch?v=FC4wMhVEv6Y) |
| :---: | :---: |

A living aquarium for Linux and Windows, built with C++20, SDL2 and Vulkan. Watch
schools of fish and pulsing jellyfish in a window or fullscreen. Linux also
supports desktop wallpaper.

[Soundscapes](docs/SOUNDSCAPES.md) · [CLI, Remote Control API & Screensavers](docs/CLI_AND_API.md)

## Gallery

| The Kelp Forest | The Subglacial Vault |
| :---: | :---: |
| ![The Kelp Forest](screenshots/Kelp_forest.png) | ![The Subglacial Vault](screenshots/Subglacial_Vault.png) |
| **The Whale Fall** | **Biome Studio** |
| ![The Whale Fall](screenshots/Whale_fall.png) | ![Biome Studio](screenshots/Settings.png) |

## Packages

[GitHub releases](https://github.com/rabfulton/digital-fish-tank/releases) provide a
Windows x86_64 ZIP and Linux DEB and RPM packages with both X11 and Wayland support.
Arch-based distributions can install [digital-fish-tank-git from the AUR](https://aur.archlinux.org/packages/digital-fish-tank-git).
See [packaging](packaging/README.md) for release and build details.

## Windows

Extract the entire ZIP and launch `digital-fish-tank.exe`. Keep the DLLs and asset
folders beside it. You need a working Vulkan graphics driver. Press **F11** for
fullscreen or launch with `--screensaver` for muted fullscreen that exits on input.
Desktop wallpaper, X11 embedding and the `ctl` remote control API are Linux-only.

Settings and saved tanks live in `%APPDATA%\digital-fish-tank`. The Vulkan pipeline
cache lives in `%LOCALAPPDATA%\digital-fish-tank\cache`.

## Build on Linux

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

## Run on Linux

Launch in a window with an optional starting biome.

```sh
./run.sh                              # X11
./build-wayland/digital-fish-tank      # Wayland
./run.sh --biome mangrove_roots        # Start under the mangrove canopy
./run.sh --biome silver_tide --no-ui  # Watch the sardines in open water
./run.sh --biome open_voyage          # Follow a green sea turtle over the reef
```

For desktop wallpaper, use the matching command and press Ctrl+C to stop.

```sh
./run.sh --root --fps 30                                    # X11
./build-wayland/digital-fish-tank --wayland-root --fps 30    # Wayland
```

X11 spans all monitors. Wayland uses one monitor. Add `--output NAME` to select it.

Use `--help` for launch options. In the tank, press **H** for controls, **K** for
Ecosystem Studio, **A** for Acoustics or click the gear for graphics settings.

### Composing a tank in depth

In The Luminous Deep or Subglacial Vault, select a shoal, medusa, needle hunter
or glass shrimp group in Ecosystem Studio. **Depth preference** controls how
far the group swims from the glass. **Natural** keeps the usual distribution.
**Near**, **Mid** and **Far** give the group a preferred range. **Roaming**
lets it travel between ranges. Shrimp change depth while swimming.

For a layered view, try a small group of medusae set to **Near** and a second
group set to **Far**. The animals swim into place over time. Choose **Save**
to keep the arrangement. Older tanks open with **Natural** selected.
