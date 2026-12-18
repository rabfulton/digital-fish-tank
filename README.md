# Digital Fish Tank

[![Watch Digital Fish Tank on YouTube](video/showcase.jpg)](https://youtu.be/H1ZKDxxBVUc)

A simulated underwater biosphere for the Linux desktop: schooling fish, pulsing jellyfish, swimming shrimp, nutrient trails, and flowing currents. Written in C++20 with SDL2 and Vulkan graphics and compute. Can be run as an application, desktop wallpaper or screensaver.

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
first half-minute. Nearby juveniles dart into the roots and slip back out
as it moves past them. Press **A** to preview or mute the rain, wind, distant birds,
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

## Soundscapes

Press **A** and choose **Acoustic** or **Synthesizer**. The two themes crossfade
over four seconds. Each has its own instrument list and mix for every biome.
Scroll the list with the wheel, drag the scrollbar or use **Page Up** and
**Page Down**. **Preview** plays a sound even if its switch is off. **Biome Mix** restores
the current theme's defaults in this habitat. Save a tank in Ecosystem Studio
to keep your theme and both sets of mixes. Older tanks open in Acoustic.

The synthesizer plays a live score seeded by the tank. Horizon holds notes
across chord changes, Undertow follows the bass, and the lead returns to a
short melody in different harmonies. Try tapping the glass or feeding the fish
as the chords change. A rising droplet marks each feed, followed by three
notes from the current harmony. Filters and echoes shift over eight seconds
when you move between biomes. Listen for the low resonance of the Sulphur
Spires giving way to the clearer lead on the Sunlit Reef.

To switch a running tank remotely, use `./run.sh ctl sound theme synthesizer`
or `./run.sh ctl sound theme acoustic`.

| Biome | Signature sound in Synthesizer |
| --- | --- |
| Luminous Deep | Solitude bends a brass melody over slow strings |
| Subglacial Vault | Prism leaves high, beating harmonics under the ice |
| Sulphur Spires | Faultline opens a resonant filter on a low growl |
| Kraken's Lair | Cathedral shifts between vowels in a long stone echo |
| Sunlit Reef | Afterglow skips through a softly filtered arpeggio |
| Kelp Forest | Mirage plays a breathy reed with a late vibrato |
| Whale Fall | Elegy draws a low, bowed line through the dark |
| Mangrove Roots | Velvet plays electric piano among scattered pulses |
