# Command-Line Reference, Remote Control API & Screensaver Guide

This document covers Digital Fish Tank's command-line flags, the `ctl` remote control CLI, the local JSON control API (v1), scripting recipes, and desktop screensaver setup for XFCE and Hyprland.

On Windows, use `digital-fish-tank.exe`. Windowed mode, `--fullscreen`, the standalone
`--screensaver` preset and capture commands are available. X11, Wayland, `--output`
and all remote control commands and options are Linux-only.

---

## 1. Command-Line Options

```sh
digital-fish-tank [options]
digital-fish-tank ctl [options] <command> [args...]
```

### Display & screensaver modes

| Flag | Description |
|---|---|
| `--fullscreen` | Start in desktop fullscreen mode |
| `--screensaver` | Screensaver preset: hides UI, mutes audio (unless `--sound`), disables session persistence, and either embeds into `XSCREENSAVER_WINDOW` (if set on X11) or starts fullscreen with `--exit-on-input` |
| `--exit-on-input` | Hide the mouse cursor and exit cleanly on keyboard, mouse button, wheel, or pointer movement (> 16 px after a 0.75 s startup grace period) |
| `--window-id XID` / `-window-id XID` | Render directly into an existing X11 window via Vulkan (`0x...` or decimal). Used by XScreenSaver, `xfce4-screensaver`, and MATE Screensaver. Hides UI, mutes audio by default, and leaves input handling to the host |
| `--root` | X11 animated desktop background spanning all monitors (no UI, click-through) |
| `--wayland-root` | Wayland `wlr-layer-shell` background wallpaper on one monitor (requires Wayland build) |
| `--wayland-overlay` | Wayland `wlr-layer-shell` overlay on one monitor (covers panels; useful for multi-monitor `hypridle`/`swayidle` screensavers) |
| `--output NAME` | Target monitor connector name for `--wayland-root` or `--wayland-overlay`, e.g. `DP-1` |
| `--width N --height N` | Initial window or capture size in pixels (default `1440 x 900`) |
| `--fps N` | Desktop frame limit (default `60`; `0` follows display refresh) |
| `--no-ui` | Start with the instruments HUD hidden |
| `--no-audio` | Disable audio output completely (does not open an audio stream) |
| `--sound` | Force audio enabled (overrides `--screensaver`, `--window-id`, or a muted saved session) |
| `--no-persist` | Do not write changes back to `session.cfg` |

### Habitat & appearance

| Flag | Description |
|---|---|
| `--biome NAME` | Start in `luminous_deep`, `subglacial_vault`, `sulphur_spires`, `krakens_lair`, `sunlit_reef`, `kelp_forest`, `whale_fall`, `mangrove_roots`, `silver_tide`, `open_voyage`, or `random` |
| `--voyage-shot NAME` | Start Open Voyage and hold `high-chase`, `top-down`, `side-track`, `low-quarter`, `orbit`, or `fly-by`. A held fly-by repositions the camera for successive passes. |
| `--palette NAME` | Start with `abyssal`, `aurora`, `ember`, `pearl`, `violet`, or `kelp` |
| `--view MODE` | Start in `habitat`, `density`, or `regulation` view |
| `--seed N` | Reproducible habitat seed (default `42`) |
| `--quality LEVEL` | Graphics quality override: `auto`, `low`, `medium`, or `high` |
| `--smoke-lighting LEVEL` | Sulphur Spires smoke & lighting detail: `auto`, `low`, or `high` |
| `--bloom` | Enable HDR bloom glow |

Open Voyage uses a separate 3D camera. The numbered ecosystem views and
current overlay have no effect here. Feeding and glass taps are disabled.
Picking a shot starts a fresh interval and leaves Cinematic on or off as set.
The **Avg Shot** slider sets a pacing target of 8–40 simulation seconds
(default 16, saved as `voyage_shot_seconds`). Individual shots vary in length.
Fly-bys stay at 8–12 seconds, and glides have time to finish.
**Cinematic Views** in Ecosystem Studio limits automatic choices. The saved
`voyage_views` bitmask uses bits 0–5 for chase, top down, side, low angle,
orbit and fly-by. The default is 63 (all six). Manual choices still work.
Automatic changes and live angle selections glide between views. Selecting a
shot while paused or explicitly requesting a cut via the control API switches
immediately. To capture the turtle from the side, run
`digital-fish-tank --voyage-shot side-track --seconds 3 --no-ui --render turtle.ppm`.

### Remote control server

| Flag | Description |
|---|---|
| `--control-socket PATH` | Bind the local JSON control socket to an explicit path |
| `--instance NAME` | Bind to `control-NAME.sock` so multiple tanks can run side by side |
| `--no-control` | Disable the local control server |
| `--control-allow-quit` | Allow remote clients to shut down the tank with `quit` |

### Diagnostics & offscreen capture

| Flag | Description |
|---|---|
| `--simulate SECONDS` | Run the ecosystem headless without a display or GPU |
| `--preview FILE.ppm` | Render a CPU approximation to a PPM image |
| `--render FILE.ppm` | Render an offscreen Vulkan frame to a PPM image |
| `--seconds N` | Advance capture simulation by `N` seconds (default `18`) |
| `--focus X Y ZOOM` | Centre a capture at world point `(X, Y)` with zoom `1..4` |
| `--frames N` | Exit after displaying `N` desktop frames |
| `--threads N` | CPU worker count including main thread (1..32) |
| `--cpu-field` | Force CPU nutrient transport |
| `--gpu-field` | Use Vulkan nutrient transport when available, overriding automatic CPU selection |
| `--benchmark N` | Measure `N` offscreen frames after 30 warm-up frames |
| `--check-gpu` | Validate GPU nutrient transport against the CPU reference |
| `--profile` | Print frame timing statistics on exit |
| `--validation` | Enable Vulkan validation layers when installed |

In the `BENCHMARK` line, `p95_ms` and `p99_ms` show the 95th and 99th percentiles of elapsed frame time. They include simulation, geometry, submission and waits for earlier frames. Use `gpu_ms` to isolate graphics work. The `cpu_ms` figure adds up processor time across all threads, which can exceed elapsed frame time.

Low and Medium use CPU nutrient transport on Intel integrated graphics when compute and graphics share one queue and at least four CPU workers are enabled. This avoids waiting for rendering every third simulation tick. Auto follows the selected tier. Other configurations use Vulkan when available. The two backends can round differently, so use the same explicit backend to compare seeded runs. Open Voyage and Shipwreck skip nutrient transport.

### Intel graphics benchmarks on Linux

With one i915 GPU and the Intel Vulkan ICD installed, run `python3 tools/benchmark_intel.py` from the project root to record 1080p frame timings and sampled frequencies as CSV. By default this reads the existing clocks. Use `--field cpu` or `--field gpu` to compare backends.

For a controlled sweep on the P630, run the following from a local terminal as a regular user. The script invokes `sudo` for the frequency controls and the optional energy counter. These changes affect the GPU system-wide. Close other GPU-heavy applications before starting.

```sh
python3 tools/benchmark_intel.py --clocks 1200 1000 800 600 --energy > intel-sweep.csv
```

The script saves the current minimum, maximum and boost limits, requests each frequency within the existing range and restores the limits after each group, including on Ctrl+C. Check the sampled frequencies against the requested value. Hardware limits can still reduce actual clocks. The optional `package_w` column measures the entire CPU package over the benchmark process, including warm-up and startup. Omit `--energy` on machines without Intel package RAPL counters.

To capture a close-up of the Whale Fall skull and ribcage at the default window size, run

```sh
digital-fish-tank --biome whale_fall --no-ui --seconds 15 --focus 795 660 2.1 --render bones.ppm
```

The skeleton comes from `data/whale_fall.mesh`. Set `TANK_DATA_DIR` to load it from another directory.

---

## 2. Remote Control CLI (`ctl`)

Any running interactive, wallpaper, or screensaver instance exposes a local control socket by default (unless `--no-control` is set). The built-in `ctl` subcommand talks to it without initializing SDL or Vulkan, so it starts in milliseconds and works over SSH.

```sh
digital-fish-tank ctl [options] <command> [args...]
```

### Global `ctl` options
- `--instance NAME` — target `control-NAME.sock`
- `--socket PATH` — connect to a specific socket path
- `--json` — print the raw JSON result (handy with `jq`)
- `--no-persist` — apply the change without updating `session.cfg`
- `--timeout MS` — connect/reply timeout in milliseconds (default `2000`)

### Common commands

```sh
digital-fish-tank ctl status
digital-fish-tank ctl status --json

digital-fish-tank ctl biome list
digital-fish-tank ctl biome next
digital-fish-tank ctl biome set kelp_forest --no-persist
digital-fish-tank ctl biome set random --no-persist

digital-fish-tank ctl palette next
digital-fish-tank ctl palette set aurora

digital-fish-tank ctl tank list
digital-fish-tank ctl tank load "Saved Tank"

digital-fish-tank ctl pause
digital-fish-tank ctl resume
digital-fish-tank ctl toggle
digital-fish-tank ctl speed 2.0
digital-fish-tank ctl reseed

digital-fish-tank ctl biome set open_voyage
digital-fish-tank ctl voyage cinematic off   # Lock the chase camera
digital-fish-tank ctl voyage shot side-track cut
digital-fish-tank ctl voyage cinematic on    # Resume automatic shot changes

digital-fish-tank ctl view habitat          # habitat | density | regulation
digital-fish-tank ctl currents toggle       # on | off | toggle
digital-fish-tank ctl ui off                # on | off | toggle

digital-fish-tank ctl sound off             # on | off | toggle
digital-fish-tank ctl sound theme sakura       # acoustic | synthesizer | sakura
digital-fish-tank ctl sound volume 0.35     # 0.0 .. 1.0 (or: ctl volume 0.35)

digital-fish-tank ctl feed                  # random open water
digital-fish-tank ctl feed 0.5 0.3          # normalised 0..1 coordinates
digital-fish-tank ctl tap 0.7 0.5
digital-fish-tank ctl notify "Switching to Whale Fall"

digital-fish-tank ctl watch                 # stream live JSON events until Ctrl+C
digital-fish-tank ctl raw '{"id":1,"cmd":"status"}'
digital-fish-tank ctl quit                  # requires --control-allow-quit
```

### Exit codes
- `0` — command succeeded
- `1` — invalid arguments or command rejected by the server
- `2` — no running instance / connection failed
- `3` — timeout

---

## 3. JSON Control API (v1)

### Transport & portability
- **Wire format**: UTF-8 **newline-delimited JSON** (one JSON object per `\n`-terminated line, max 16 KiB).
- **Linux transport**: local Unix domain stream socket (`AF_UNIX`), default path:
  - `$XDG_RUNTIME_DIR/digital-fish-tank/control.sock` (or `control-<instance>.sock`),
  - falling back to `/tmp/digital-fish-tank-<uid>/control.sock`.
- **Security defaults**:
  - Socket directory is created `0700`, socket is `0600`, and Linux connections verify `SO_PEERCRED` UID ownership.
  - Nothing listens on TCP/network interfaces. Remote control across machines uses SSH or external bridges.
  - `quit` is disabled unless started with `--control-allow-quit`.
  - Per-client rate limiting (20 commands/s; 5/s for `feed` and `tap`).
- **Portability**: the JSON wire protocol and `ctl` command vocabulary are OS-independent so future Windows builds can expose the exact same protocol over Windows `AF_UNIX` sockets or Named Pipes without breaking scripts.

### Request & reply format

Request:
```json
{"id": 1, "cmd": "biome.set", "biome": "kelp_forest", "persist": false}
```

Success reply:
```json
{"id": 1, "ok": true, "result": {"biome": {"index": 5, "key": "kelp_forest", "name": "The Kelp Forest"}}}
```

Error reply:
```json
{"id": 1, "ok": false, "error": {"code": "bad_argument", "message": "unknown biome"}}
```

Error codes: `bad_request`, `unknown_command`, `bad_argument`, `unavailable`, `busy`, `forbidden`, `internal`.

### Command reference

| `cmd` | Parameters | Result |
|---|---|---|
| `hello` | — | `{app, version, protocol: 1, instance, mode, capabilities}` |
| `status` | — | `{biome, palette, paused, speed, view, currents, uiVisible, sound, tank, seed, fps, mode}` |
| `biome.list` | — | `[{index, key, name, subtitle}, ...]` |
| `biome.set` | `biome` (key, name, index, or `"random"`), `persist?` | `{biome}` |
| `biome.next` / `biome.prev` | `persist?` | `{biome}` |
| `voyage.shot` | `name` (a `--voyage-shot` name), `cut?` (bool). Keeps the current cinematic setting. | `{shot, cinematic}` |
| `voyage.cinematic` | `on` (bool or `"toggle"`). Turning it off selects high chase. | `{shot, cinematic}` |
| `palette.list` | — | `[{index, key, name}, ...]` |
| `palette.set` / `palette.next` / `palette.prev` | `palette` (key, name, or index) | `{palette}` |
| `tank.list` | — | `[{id, name, builtin, biome}, ...]` |
| `tank.load` | `tank` (id or name), `persist?` | `{tank, biome}` |
| `sim.pause` / `sim.resume` / `sim.toggle` | — | `{paused}` |
| `sim.speed` | `value` (`0.25..4.0`, `"faster"`, or `"slower"`) | `{speed}` |
| `sim.reseed` | `seed?`, `persist?` | `{seed}` |
| `view.set` | `mode` (`"habitat"` \| `"density"` \| `"regulation"`) | `{view}` |
| `currents.set` | `on` (bool or `"toggle"`) | `{currents}` |
| `ui.set` | `visible` (bool or `"toggle"`) | `{uiVisible}` (returns `unavailable` in wallpaper/screensaver modes) |
| `sound.set` | `enabled?` (bool or `"toggle"`), `volume?` (`0..1`), `theme?` (`"acoustic"` \| `"synthesizer"` \| `"sakura"`), `persist?` | `{enabled, volume, theme}` |
| `feed` | `x?`, `y?` (normalised `0..1`) | `{x, y}` |
| `tap` | `x?`, `y?` (normalised `0..1`) | `{x, y}` |
| `notify` | `text` (max 120 chars) | `{shown}` |
| `events.subscribe` | `topics?` (string array; omit for all) | `{subscribed: true}`, then pushes event lines |
| `quit` | — | `{quitting: true}` (requires `--control-allow-quit`) |

### Switching soundscapes

See [Soundscapes](SOUNDSCAPES.md) for the instruments, biome mixes and Acoustics controls.

Send `{"id":2,"cmd":"sound.set","theme":"synthesizer"}` to crossfade to the synthesizer.
Use `"acoustic"` to return. The selected key appears in `status.sound.theme` and every
`sound` event, including changes made in the Acoustics panel.

The window can run while the audio device is opening. Check
`status.sound.available` before setting volume or mute. If the device fails
to open, the app retries after two seconds unless launched with `--no-audio`.

A theme-only request works even when audio output is unavailable. Changing the theme
leaves mute, volume and each theme's instrument switches intact. By default,
`sound.set` remembers the selected theme across restarts, including launches
with `--biome`. Send `{"id":3,"cmd":"sound.set","theme":"acoustic","persist":false}`
for a temporary switch. An invalid field rejects the entire update.

Saving a tank in Ecosystem Studio stores the theme and custom mixes in that
tank. Loading it explicitly recalls them. Changing the session theme does
not rewrite a saved tank.

### Push events

After sending `{"id":1,"cmd":"events.subscribe"}`, keep the socket open to receive one JSON object per line whenever state changes (from the UI, keyboard shortcuts, or another client):

```json
{"event":"biome","biome":{"index":6,"key":"whale_fall","name":"The Whale Fall"}}
{"event":"sound","enabled":true,"volume":0.4,"theme":"synthesizer"}
{"event":"paused","paused":true}
{"event":"bye"}
```

Available topics: `biome`, `palette`, `paused`, `speed`, `view`, `currents`, `ui`, `sound`, `tank`, and `bye` (emitted on shutdown).

---

## 4. Scripting Examples

### Rotate biomes every 30 minutes (bash)

```sh
#!/usr/bin/env bash
biomes=(luminous_deep sunlit_reef kelp_forest krakens_lair subglacial_vault sulphur_spires whale_fall mangrove_roots silver_tide open_voyage)
i=0
while true; do
    digital-fish-tank ctl biome set "${biomes[$i]}" --no-persist || true
    i=$(( (i + 1) % ${#biomes[@]} ))
    sleep 1800
done
```

### Day / night schedule with `systemd --user`

`~/.config/systemd/user/tank-night.service`:
```ini
[Unit]
Description=Switch Digital Fish Tank to Whale Fall at night

[Service]
Type=oneshot
ExecStart=/usr/bin/digital-fish-tank ctl biome set whale_fall --no-persist
ExecStart=/usr/bin/digital-fish-tank ctl volume 0.25 --no-persist
```

`~/.config/systemd/user/tank-night.timer`:
```ini
[Unit]
Description=Nightly tank biome switch

[Timer]
OnCalendar=*-*-* 21:00:00

[Install]
WantedBy=timers.target
```

Enable with `systemctl --user enable --now tank-night.timer`.

### Python JSON client

```python
import json
import os
import socket


def tank_cmd(cmd, **params):
    sock_path = os.path.join(
        os.environ.get("XDG_RUNTIME_DIR", f"/tmp/digital-fish-tank-{os.getuid()}"),
        "digital-fish-tank",
        "control.sock",
    )
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as s:
        s.connect(sock_path)
        payload = {"id": 1, "cmd": cmd, **params}
        s.sendall((json.dumps(payload) + "\n").encode("utf-8"))
        line = s.makefile("r", encoding="utf-8").readline()
        return json.loads(line)


print(tank_cmd("status"))
print(tank_cmd("biome.set", biome="kelp_forest", persist=False))
print(tank_cmd("feed", x=0.5, y=0.35))
```

### Controlling a tank on another machine over SSH

```sh
# One-off command
ssh livingroom-pc digital-fish-tank ctl biome next

# Forward the Unix socket locally for Python scripts or `ctl watch`
ssh -N -L /tmp/remote-tank.sock:/run/user/1000/digital-fish-tank/control.sock livingroom-pc &
digital-fish-tank ctl --socket /tmp/remote-tank.sock status
```

---

## 5. Screensaver Setup

Digital Fish Tank avoids desktop-specific screensaver daemons and instead provides composable flags that plug directly into existing idle managers and screensaver hosts.

### XFCE (`xscreensaver` / `xfce4-screensaver`)

#### With XScreenSaver
Add an entry to the `programs:` list in `~/.xscreensaver`:

```text
programs: \
  "Digital Fish Tank"  digital-fish-tank --screensaver --biome random --fps 30 \n\
```

When launched by XScreenSaver, `XSCREENSAVER_WINDOW` is set automatically in the environment, so `--screensaver` embeds directly into XScreenSaver's window (including the settings preview box), mutes audio, hides the UI, and leaves keyboard/mouse wake-up to XScreenSaver.

You can also pass the window ID explicitly if preferred:

```sh
digital-fish-tank -window-id "$XSCREENSAVER_WINDOW" --biome random --fps 30
```

#### With `xfce4-screensaver`
`xfce4-screensaver` discovers XScreenSaver-compatible hacks from `.desktop` files in `/usr/share/applications/screensavers/` (or `~/.local/share/applications/screensavers/`):

```ini
[Desktop Entry]
Name=Digital Fish Tank
Comment=Living bioluminescent alien aquarium
Exec=digital-fish-tank --screensaver --biome random --fps 30
TryExec=digital-fish-tank
StartupNotify=false
Terminal=false
Type=Application
Categories=Screensaver;
OnlyShowIn=XFCE;MATE;
```

Then open **Settings → Screensaver** in XFCE and select **Digital Fish Tank**.

### Hyprland (`hypridle`)

#### Single monitor (simplest)
Add a listener to `~/.config/hypr/hypridle.conf`:

```ini
listener {
    timeout = 300
    on-timeout = digital-fish-tank --screensaver --biome random --fps 30
    on-resume = pkill -TERM -x digital-fish-tank
}
```

`--screensaver` launches fullscreen with the cursor hidden, UI off, audio muted, and exits immediately on any key press, click, or mouse movement. Including `on-resume = pkill -TERM -x digital-fish-tank` ensures clean dismissal even if another event wakes the session.

*(Add `--sound` if you want the underwater soundscape to play while idle.)*

#### Multi-monitor (using Wayland overlay surfaces)
Requires the Wayland build (`make wayland`, or the DEB/RPM/AUR package). Because a standard fullscreen window only covers one monitor, use `--wayland-overlay` per output and let `hypridle`'s `on-resume` dismiss all instances cleanly:

```ini
listener {
    timeout = 300
    on-timeout = sh -c 'digital-fish-tank --wayland-overlay --output DP-1 --biome random --no-audio --no-persist --instance ss1 --fps 30 & digital-fish-tank --wayland-overlay --output HDMI-A-1 --biome random --no-audio --no-persist --instance ss2 --fps 30 &'
    on-resume = pkill -TERM -x digital-fish-tank
}
```

Use `hyprctl monitors` to list your output names (`DP-1`, `HDMI-A-1`, etc.). The same pattern works with `swayidle` on Sway:

```sh
swayidle -w \
  timeout 300 'digital-fish-tank --screensaver --biome random --fps 30' \
  resume 'pkill -TERM -x digital-fish-tank'
```
