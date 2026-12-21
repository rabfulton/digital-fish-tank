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

**The Open Voyage** follows a single green sea turtle with six camera angles.
Left-click to change shots or choose an angle on the camera bar. Either keeps
the current **Cinematic** setting. The camera glides to the new angle during
playback and switches immediately while paused. With Cinematic on, **Avg Shot** sets the
approximate time between changes (8–40 simulation seconds, default 16).
Fly-bys stay short. Right-click or press **C** to switch between automatic
shots and a chase view. With Cinematic off, your chosen shot stays active.
Scroll to zoom, or drag with the middle button to swing around the turtle.
Open **K → Cinematic Views** to choose which angles the director uses. All six
remain available on the camera bar. Save a tank to remember the enabled views,
mode and pacing. Use `--render` for a full Vulkan capture. The CPU preview
shows a simple overhead silhouette.

**The Silver Tide** starts with 9,600 sardines. Right-click to scatter nearby
fish, left-click to feed them, or scroll to zoom into the school. Press **K**
to change the population (2,000–16,000), size, colour and schooling behaviour.
The fish steer in three dimensions, matching nearby headings and keeping
their distance as a Lorenz attractor changes the shape of the current.

For desktop wallpaper, use the matching command and press Ctrl+C to stop.

```sh
./run.sh --root --fps 30                                    # X11
./build-wayland/digital-fish-tank --wayland-root --fps 30    # Wayland
```

X11 spans all monitors. Wayland uses one monitor. Add `--output NAME` to select it.

Use `--help` for launch options. In the tank, press **H** for controls, **A** for
Acoustics or click the gear for graphics settings.
