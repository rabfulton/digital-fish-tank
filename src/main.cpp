#include "audio_output.hpp"
#include "control.hpp"
#include "whale_mesh.hpp"
#include "parallel.hpp"
#include "ui.hpp"
#include "wayland_desktop.hpp"
#include "x11_desktop.hpp"
#include <SDL.h>
#include <SDL_vulkan.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <random>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <vector>
using namespace tank;
#ifndef TANK_APP_VERSION
#define TANK_APP_VERSION "0.1.0"
#endif
struct Options {
    int width = 1440, height = 900, mode = 0, palette = 0, biome = 0, frames = 0, fps = 60, threads = 0,
        benchmark = 0, quality = -1, smokeLighting = -1, msaa = -1;
    uint32_t seed = 42;
    unsigned long windowId = 0;
    float seconds = 18, zoom = 1;
    V2 focus{-1, -1};
    bool bloom = false, noUI = false, fullscreen = false, validation = false, simulate = false,
         cpuField = false, gpuField = false,
         checkGpu = false, profile = false, root = false, waylandRoot = false, waylandOverlay = false,
         hasWindowId = false, screensaver = false, exitOnInput = false, noAudio = false, soundExplicit = false,
         noPersist = false, biomeRandom = false, noControl = false, controlAllowQuit = false,
         seedExplicit = false, paletteExplicit = false, biomeExplicit = false, modeExplicit = false,
         fpsExplicit = false, qualityExplicit = false, smokeLightingExplicit = false, msaaExplicit = false,
         secondsExplicit = false, widthExplicit = false, heightExplicit = false, audioDebug = false;
    std::optional<voyage::Shot> shot;
    std::string previewPath, renderPath, outputName, controlSocket, instanceName, audioDebugLogPath;
};
static void usage() {
    std::cout << R"(Digital Fish Tank - a living, luminous alien biosphere

Usage:
  digital-fish-tank [options]
)"
#ifndef _WIN32
              R"(  digital-fish-tank ctl [options] <command>   Control a running tank (use 'ctl --help')
)"
#endif
              R"(
Display & screensaver:
  --fullscreen             Start in desktop fullscreen
  --screensaver            Screensaver preset (fullscreen, no UI, muted, exit on input)
  --exit-on-input          Hide cursor and exit on keyboard or mouse activity
)"
#ifndef _WIN32
              R"(  --window-id XID          Render into an existing X11 window (also -window-id / XSCREENSAVER_WINDOW)
  --root                   X11 animated desktop across all monitors (no UI, click-through)
  --wayland-root           Wayland layer-shell wallpaper on one monitor (optional build)
  --wayland-overlay        Wayland layer-shell overlay on one monitor (for multi-monitor screensavers)
  --output NAME            Monitor for --wayland-root / --wayland-overlay, e.g. DP-1
)"
#endif
              R"(  --width N --height N     Window / capture dimensions (default 1440 x 900)
  --fps N                  Desktop frame limit (default 60; 0 follows display)
  --no-ui                  Start with the instruments hidden
  --no-audio               Disable audio output
  --sound                  Force audio output enabled (overrides --screensaver / saved mute)
  --no-persist             Do not update saved session preferences

Habitat & appearance:
  --seed N                 Reproducible habitat seed (default 42)
  --view habitat|density|regulation
  --palette abyssal|aurora|ember|pearl|violet|kelp
  --biome luminous_deep|subglacial_vault|sulphur_spires|krakens_lair|sunlit_reef|kelp_forest|whale_fall|mangrove_roots|silver_tide|open_voyage|shipwreck|random
  --voyage-shot high-chase|top-down|side-track|low-quarter|orbit|fly-by
  --quality auto|low|medium|high
  --smoke-lighting auto|low|high  Sulphur Spires smoke and lighting detail
  --msaa auto|off|2x|4x    Hardware MSAA for 3D biomes (default: 4x on High, off on Low/Medium)
  --bloom                  Enable soft glow around highlights

)"
#ifndef _WIN32
              R"(Remote control:
  --control-socket PATH    Explicit path for the local JSON control socket
  --instance NAME          Named control socket (control-NAME.sock) for multiple instances
  --no-control             Disable the local control server
  --control-allow-quit     Allow remote 'quit' commands over the control API
)"
#endif
              R"(
Diagnostics & offscreen capture:
  --validation             Enable Vulkan validation when installed
  --frames N               Exit after N displayed frames (smoke testing)
  --simulate SECONDS       Run the ecosystem without a display or GPU
  --preview FILE.ppm       CPU approximation using the actual scene geometry
  --render FILE.ppm        Offscreen Vulkan render, no display required
  --focus X Y ZOOM         Centre a capture at a world point (zoom 1 to 4)
  --seconds N              Advance capture simulation by N seconds (default 18)
  --threads N              CPU workers including main thread (default up to 4)
  --cpu-field              Force CPU nutrient transport
  --gpu-field              Force Vulkan nutrient transport when available
  --benchmark N            Measure N offscreen GPU frames, without a desktop window
  --check-gpu              Compare GPU nutrient transport against the CPU reference
  --profile                Print desktop frame timing on exit
  --audio-debug            Log audio callback timing, underruns, jitter, and PCM clicks
  --audio-debug-log FILE   Write --audio-debug diagnostics to FILE (also enables --audio-debug)
  --help                   Show this guide

LMB: inspect creature / feed water. RMB: tap glass. Wheel: zoom. MMB: pan.
Space: pause. 1/2/3: view. P / Shift+P: colour scheme. C: currents. B: biome. M: mute. T: cycle. L: bloom. -/+: speed.
Tab: hide UI. H: guide. R: reseed. F11: fullscreen. Escape: clear / exit.
)";
}
static unsigned long parseWindowIdValue(const std::string &raw) {
    if (raw.empty())
        throw std::runtime_error("Window ID must not be empty");
    size_t consumed = 0;
    unsigned long id = 0;
    try {
        id = std::stoul(raw, &consumed, 0);
    } catch (...) {
        throw std::runtime_error("Invalid X11 window ID: " + raw);
    }
    if (consumed != raw.size() || id == 0)
        throw std::runtime_error("Invalid X11 window ID: " + raw);
    return id;
}
static Options parse(int argc, char **argv) {
    Options o;
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        auto value = [&]() {
            if (i + 1 >= argc)
                throw std::runtime_error("Missing value for " + arg);
            return std::string(argv[++i]);
        };
        if (arg == "--help") {
            usage();
            std::exit(0);
        } else if (arg == "--fullscreen")
            o.fullscreen = true;
        else if (arg == "--screensaver")
            o.screensaver = true;
        else if (arg == "--exit-on-input")
            o.exitOnInput = true;
        else if (arg == "--window-id" || arg == "-window-id") {
            o.windowId = parseWindowIdValue(value());
            o.hasWindowId = true;
        } else if (arg == "--root")
            o.root = true;
        else if (arg == "--wayland-root")
            o.waylandRoot = true;
        else if (arg == "--wayland-overlay")
            o.waylandOverlay = true;
        else if (arg == "--output") {
            o.outputName = value();
            if (o.outputName.empty())
                throw std::runtime_error("Output name must not be empty");
        } else if (arg == "--no-ui")
            o.noUI = true;
        else if (arg == "--no-audio") {
            o.noAudio = true;
            o.soundExplicit = true;
        } else if (arg == "--sound") {
            o.noAudio = false;
            o.soundExplicit = true;
        } else if (arg == "--no-persist")
            o.noPersist = true;
        else if (arg == "--control-socket") {
            o.controlSocket = value();
            if (o.controlSocket.empty())
                throw std::runtime_error("Control socket path must not be empty");
        } else if (arg == "--instance") {
            o.instanceName = value();
            if (!validInstanceName(o.instanceName))
                throw std::runtime_error("Instance name must contain only letters, digits, '-' or '_'");
        } else if (arg == "--no-control")
            o.noControl = true;
        else if (arg == "--control-allow-quit")
            o.controlAllowQuit = true;
        else if (arg == "--validation")
            o.validation = true;
        else if (arg == "--width") {
            o.width = std::stoi(value());
            o.widthExplicit = true;
        } else if (arg == "--height") {
            o.height = std::stoi(value());
            o.heightExplicit = true;
        } else if (arg == "--fps") {
            o.fps = std::stoi(value());
            o.fpsExplicit = true;
        } else if (arg == "--quality") {
            auto q = value();
            if (q == "auto")
                o.quality = -1;
            else if (q == "low")
                o.quality = 0;
            else if (q == "medium")
                o.quality = 1;
            else if (q == "high")
                o.quality = 2;
            else
                throw std::runtime_error("Quality must be auto, low, medium, or high");
            o.qualityExplicit = true;
        } else if (arg == "--smoke-lighting") {
            auto level = value();
            if (level == "auto")
                o.smokeLighting = -1;
            else if (level == "low")
                o.smokeLighting = 0;
            else if (level == "high")
                o.smokeLighting = 1;
            else
                throw std::runtime_error("Smoke and lighting must be auto, low, or high");
            o.smokeLightingExplicit = true;
        } else if (arg == "--msaa") {
            auto level = value();
            if (level == "auto")
                o.msaa = -1;
            else if (level == "off" || level == "1" || level == "1x" || level == "0")
                o.msaa = 1;
            else if (level == "2" || level == "2x")
                o.msaa = 2;
            else if (level == "4" || level == "4x")
                o.msaa = 4;
            else
                throw std::runtime_error("MSAA must be auto, off, 2x, or 4x");
            o.msaaExplicit = true;
        } else if (arg == "--threads")
            o.threads = std::stoi(value());
        else if (arg == "--benchmark")
            o.benchmark = std::stoi(value());
        else if (arg == "--bloom")
            o.bloom = true;
        else if (arg == "--cpu-field")
            o.cpuField = true;
        else if (arg == "--gpu-field")
            o.gpuField = true;
        else if (arg == "--check-gpu")
            o.checkGpu = true;
        else if (arg == "--profile")
            o.profile = true;
        else if (arg == "--audio-debug")
            o.audioDebug = true;
        else if (arg == "--audio-debug-log") {
            o.audioDebug = true;
            o.audioDebugLogPath = value();
            if (o.audioDebugLogPath.empty())
                throw std::runtime_error("Audio debug log path must not be empty");
        } else if (arg == "--seed") {
            o.seed = uint32_t(std::stoul(value()));
            o.seedExplicit = true;
        } else if (arg == "--frames")
            o.frames = std::stoi(value());
        else if (arg == "--focus") {
            o.focus.x = std::stof(value());
            o.focus.y = std::stof(value());
            o.zoom = std::stof(value());
            if (!std::isfinite(o.focus.x) || !std::isfinite(o.focus.y) || !(o.zoom >= 1 && o.zoom <= 4))
                throw std::runtime_error("Expected finite focus coordinates and zoom in [1, 4]");
        } else if (arg == "--seconds") {
            o.seconds = std::stof(value());
            o.secondsExplicit = true;
        } else if (arg == "--simulate") {
            o.simulate = true;
            o.seconds = std::stof(value());
        } else if (arg == "--preview")
            o.previewPath = value();
        else if (arg == "--render")
            o.renderPath = value();
        else if (arg == "--palette") {
            auto name = value();
            int found = findPaletteByNameOrKey(name);
            if (found < 0)
                throw std::runtime_error("Unknown palette: " + name +
                                         " (built-ins: abyssal, aurora, ember, pearl, violet, kelp)");
            o.palette = found;
            o.paletteExplicit = true;
        } else if (arg == "--voyage-shot") {
            auto name = value();
            o.shot = voyage::parseShot(name);
            if (!o.shot)
                throw std::runtime_error("Unknown voyage shot: " + name);
        } else if (arg == "--biome") {
            auto name = value();
            if (name == "random") {
                o.biomeRandom = true;
                o.biomeExplicit = true;
            } else {
                auto found = std::find_if(biomes.begin(), biomes.end(),
                                          [&](const BiomeSpec &b) { return b.key == name; });
                if (found == biomes.end())
                    throw std::runtime_error(
                        "Biome must be luminous_deep, subglacial_vault, sulphur_spires, krakens_lair, sunlit_reef, kelp_forest, whale_fall, mangrove_roots, silver_tide, open_voyage, shipwreck, or random");
                o.biome = int(found - biomes.begin());
                o.biomeExplicit = true;
            }
        } else if (arg == "--view") {
            auto v = value();
            if (v == "habitat")
                o.mode = 0;
            else if (v == "density")
                o.mode = 1;
            else if (v == "regulation")
                o.mode = 2;
            else
                throw std::runtime_error("View must be habitat, density, or regulation");
            o.modeExplicit = true;
        } else
            throw std::runtime_error("Unknown option " + arg + ". Use --help.");
    }
    if (o.width < 640 || o.height < 480 || o.width > 7680 || o.height > 4320)
        throw std::runtime_error("Dimensions must be between 640 x 480 and 7680 x 4320");
    if (!std::isfinite(o.seconds) || o.seconds < 0 || o.seconds > 86400)
        throw std::runtime_error("Seconds must be finite and between 0 and 86400");
    if (o.frames < 0)
        throw std::runtime_error("Frames must be nonnegative");
    if (o.fps < 0 || o.fps > 1000)
        throw std::runtime_error("FPS must be 0 through 1000");
    if (o.threads < 0 || o.threads > 32)
        throw std::runtime_error("Threads must be 1 through 32");
    if (o.cpuField && o.gpuField)
        throw std::runtime_error("Choose either --cpu-field or --gpu-field");
    if (o.benchmark < 0)
        throw std::runtime_error("Benchmark frames must be positive");
    int outputs = int(o.benchmark > 0) + int(o.checkGpu) + int(o.simulate) + int(!o.previewPath.empty()) +
                  int(!o.renderPath.empty());
    if (outputs > 1)
        throw std::runtime_error("Choose one of --simulate, --preview, or --render");
    if (o.root && o.waylandRoot)
        throw std::runtime_error("Choose either --root (X11) or --wayland-root");
    if (o.screensaver && !o.hasWindowId && !o.root && !o.waylandRoot && !o.waylandOverlay) {
        if (const char *xwin = std::getenv("XSCREENSAVER_WINDOW"); xwin && *xwin && X11Embedded::supported()) {
            o.windowId = parseWindowIdValue(xwin);
            o.hasWindowId = true;
        }
    }
    int specialDisplays = int(o.root) + int(o.waylandRoot) + int(o.waylandOverlay) + int(o.hasWindowId);
    if (specialDisplays > 1)
        throw std::runtime_error(
            "Choose only one of --root, --wayland-root, --wayland-overlay, or --window-id");
    if (!o.outputName.empty() && !o.waylandRoot && !o.waylandOverlay)
        throw std::runtime_error("--output requires --wayland-root or --wayland-overlay");
    if ((o.root || o.waylandRoot || o.waylandOverlay || o.hasWindowId) && outputs)
        throw std::runtime_error(
            "Desktop background modes cannot be combined with capture or simulation output");
    if (o.screensaver && outputs)
        throw std::runtime_error("--screensaver cannot be combined with capture or simulation output");
#ifdef _WIN32
    if (specialDisplays)
        throw std::runtime_error("X11 and Wayland display modes are unavailable on Windows");
    if (!o.controlSocket.empty() || !o.instanceName.empty() || o.controlAllowQuit)
        throw std::runtime_error("Remote control is unavailable on Windows");
    o.noControl = true;
#endif
    if (o.shot) {
        if (o.biomeExplicit && (!isDirected3dBiome(o.biome) || o.biomeRandom))
            throw std::runtime_error("--voyage-shot requires open_voyage or shipwreck");
        if (!o.biomeExplicit)
            o.biome = openVoyage;
        o.biomeExplicit = true;
    }
    if (o.biomeRandom) {
        uint64_t t = uint64_t(std::chrono::high_resolution_clock::now().time_since_epoch().count());
        uint32_t rd = 0;
        try {
            std::random_device dev;
            rd = dev();
        } catch (...) {
        }
        uint32_t pick = hash(uint32_t(t) ^ uint32_t(t >> 32) ^ rd ^ 0x85ebca6bu);
        o.biome = int(pick % biomes.size());
    }
    if (o.biomeExplicit && !o.paletteExplicit)
        o.palette = biomes[size_t(o.biome)].defaultPalette;
    if (o.screensaver) {
        o.noUI = true;
        o.noPersist = true;
        if (!o.soundExplicit)
            o.noAudio = true;
        if (!o.hasWindowId && !o.root && !o.waylandRoot && !o.waylandOverlay) {
            o.fullscreen = true;
            o.exitOnInput = true;
        }
    }
    if (o.hasWindowId) {
        o.noUI = true;
        o.noPersist = true;
        if (!o.soundExplicit)
            o.noAudio = true;
    }
    if (o.root || o.waylandRoot || o.waylandOverlay)
        o.noUI = true;
    return o;
}
static void configureField(Simulation &sim, Renderer &renderer, const Options &options, int quality) {
    bool autoCpu = !options.gpuField && quality < 2 && workerCount() >= 4 && renderer.prefersCpuField();
    if (options.cpuField || autoCpu || !renderer.hasFieldCompute())
        sim.fieldAccelerator = {};
    else
        sim.fieldAccelerator = [&renderer](Simulation &s, float dt) { return renderer.computeField(s, dt); };
}

static void advance(Simulation &sim, float seconds) {
    int steps = int(std::ceil(seconds * 60));
    for (int i = 0; i < steps; i++)
        sim.step(std::min(1 / 60.f, seconds - i / 60.f));
}
static void report(const Simulation &sim) {
    std::cout << "Simulation: " << sim.time << " s, seed " << sim.seed << "\n";
    if (sim.biome == openVoyage) {
        std::cout << "GREEN SEA TURTLE: 1, shot: " << voyage::shotName(sim.journey.director.current()) << "\n";
        return;
    }
    if (sim.biome == shipwreckBiome) {
        std::cout << "REEF SHARKS: " << sim.wreck.sharks.size() << ", SHELTER FISH: " << sim.wreck.fish.size()
                  << ", shot: " << voyage::shotName(sim.wreck.director.current()) << "\n";
        return;
    }
    for (int i = 0; i < speciesCount; i++)
        std::cout << speciesNames[size_t(i)] << ": " << sim.stats.counts[size_t(i)] << "\n";
    std::cout << "Mean energy: " << sim.stats.meanEnergy << ", nutrients: " << sim.stats.food
              << ", captures: " << sim.stats.captures << ", hatches: " << sim.stats.hatches << "\n";
}
struct SDLQuit {
    ~SDLQuit() { SDL_Quit(); }
};
static volatile std::sig_atomic_t stopRequested = 0;
static void stopDesktop(int) {
    stopRequested = 1;
}
int main(int argc, char **argv) {
    try {
#ifdef _WIN32
        SDL_SetMainReady();
#endif
        if (argc >= 2 && std::string_view(argv[1]) == "ctl") {
#ifdef _WIN32
            std::cerr << "Remote control is unavailable on Windows.\n";
            return 2;
#else
            return runControlCli(argc, argv);
#endif
        }
        loadUserPalettesIntoRegistry();
        auto options = parse(argc, argv);
        const bool waylandLayerMode = options.waylandRoot || options.waylandOverlay;
        const bool nativeSurfaceMode = waylandLayerMode || options.hasWindowId;
        const bool desktopMode = options.root || nativeSurfaceMode;
        const bool lockedUiMode = desktopMode || options.screensaver;
        if (waylandLayerMode && !WaylandDesktop::supported())
            throw std::runtime_error(
                "Wayland desktop support was not built; configure with -DTANK_WAYLAND_DESKTOP=ON");
        if (options.hasWindowId && !X11Embedded::supported())
            throw std::runtime_error("--window-id requires X11 development libraries");
        if (options.threads)
            setWorkerCount(unsigned(options.threads));
        Simulation sim(options.seed);
        auto freshBehaviorSeed = []() -> uint32_t {
            uint64_t t = uint64_t(std::chrono::high_resolution_clock::now().time_since_epoch().count());
            uint32_t rd = 0;
            try {
                std::random_device dev;
                rd = dev();
            } catch (...) {
            }
            uint32_t s = hash(uint32_t(t) ^ uint32_t(t >> 32) ^ rd ^ 0x9e3779b9u);
            return s ? s : 1u;
        };
        const bool interactiveSession =
            !options.seedExplicit && !options.simulate && !options.benchmark && options.renderPath.empty() &&
            options.previewPath.empty();
        if (interactiveSession) {
            sim.behaviorSeed = freshBehaviorSeed();
            sim.reset(options.seed);
        }
        sim.resizeHabitat(worldH * options.width / options.height);
        sim.setBiome(options.biome);
        if (sim.biome == openVoyage && options.zoom > 1.f)
            sim.journey.distance = std::max(.72f, 1.f / options.zoom);
        if (sim.biome == shipwreckBiome && options.zoom > 1.f)
            sim.wreck.distance = std::max(.55f, 1.f / options.zoom);
        if (options.shot) {
            if (sim.biome == shipwreckBiome) {
                sim.wreck.director.tuning.autoDirect = false;
                sim.wreck.select(*options.shot, true);
            } else {
                sim.journey.director.tuning.autoDirect = false;
                sim.journey.select(*options.shot, true);
            }
        }
        if (options.biome != 0 && options.biome != silverTide && !isDirected3dBiome(options.biome))
            sim.loadGroups(Simulation::defaultBiomeGroups(options.biome));
        auto makeRenderSettings = [&](const Camera &cam, float time, bool bloom, bool geomChanged,
                                      int pal, bool pausedFlag, int qual = 2,
                                      float rScale = 1.f, bool lowSmokeLighting = false,
                                      float tickFraction = 1.f,
                                      const voyage::Journey *voyageView = nullptr,
                                      const shipwreck::World *wreckView = nullptr,
                                      int msaaSamples = 1) {
            RenderSettings rs{time, bloom ? .18f : 0.f, cam, geomChanged, pal};
            rs.biome = sim.biome;
            if (sim.biome == openVoyage)
                rs.journey = voyageView ? voyageView : &sim.journey;
            else if (sim.biome == shipwreckBiome)
                rs.wreck = wreckView ? wreckView : &sim.wreck;
            rs.quality = std::clamp(qual, 0, 2);
            rs.renderScale = clamp(rScale, .5f, 1.f);
            rs.msaa = msaaSamples;
            rs.lowSmokeLighting = lowSmokeLighting;
            rs.polynyaX = sim.polynyaX;
            rs.plumeWater = (sim.biome == 2 || sim.biome == 6) ? &sim : nullptr;
            rs.plumeSeed = sim.seed ^ uint32_t(sim.width);
            rs.paused = pausedFlag;
            int vc = 0;
            if (sim.biome == 0 || sim.biome == 2 || sim.biome == 3 || sim.biome == 4 || sim.biome == 6) {
                if (sim.biome == 2) {
                    for (const auto &ch : sim.chimneys) {
                        if (ch.background)
                            continue;
                        rs.massifX = ch.base.x;
                        rs.massifHeight = ch.height;
                        rs.massifSeed = float(sim.seed % 1024u);
                        for (int k = 0; k < ch.ventCount && vc < 12; k++) {
                            const auto &v = ch.vents[size_t(k)];
                            rs.vents[size_t(vc++)] = {clamp(v.p.x / std::max(1.f, sim.width)),
                                                      clamp(v.p.y / worldH),
                                                      std::max(.006f, v.radius / std::max(1.f, sim.width)),
                                                      v.intermittent ? -v.strength : v.strength};
                        }
                    }
                    if (!sim.taps.empty()) {
                        const auto &tap = sim.taps.back();
                        if (tap.age < .55f) {
                            rs.tapU = clamp(tap.p.x / std::max(1.f, sim.width));
                            rs.tapV = clamp(tap.p.y / worldH);
                            rs.tapStrength = (1.f - tap.age / .55f) * 1.4f;
                        }
                    }
                } else {
                    rs.massifSeed = float(sim.seed % 1024u);
                }
                // Gather the brightest bioluminescent creatures & blooms to cast dynamic bounce light
                // onto the 3D rock walls in The Sulphur Spires and dark alcoves of The Kraken's Lair.
                struct LightCand {
                    float score;
                    BioLight light;
                };
                std::vector<LightCand> cands;
                cands.reserve(sim.creatures.size() + sim.blooms.size());
                for (size_t ci = 0; ci < sim.creatures.size(); ++ci) {
                    if (sim.creatures[ci].cooldown > 0)
                        continue;
                    Creature posed =
                        tickFraction < 1.f ? sim.creaturePose(ci, tickFraction) : sim.creatures[ci];
                    const auto &c = posed;
                    float lum = sim.biome == 6 ? c.whaleGlow
                                : sim.biome == 0
                                    ? (c.species == Species::Medusa
                                           ? (.78f + .22f * c.swimDrive + .34f * c.flashEnergy)
                                       : c.species == Species::Shrimp ? (.48f + .25f * c.swimDrive)
                                       : c.species == Species::Hunter ? (.64f + .30f * c.activity)
                                                                      : (.42f + .32f * c.activity))
                                    : hadalLuminescence(c, time, sim.seed);
                    if (sim.biome != 6 && sim.biome != 0 && lum < .26f)
                        continue;
                    const CreatureGroup *grp = c.groupId ? sim.findGroup(c.groupId) : nullptr;
                    Color col = grp ? paletteSwatch(pal, grp->colorSlot)
                                    : paletteSwatch(pal, speciesSpec(c.species).defaultColorSlot);
                    if (c.species == Species::Octopus)
                        col = mix(paletteAt(pal).accent, col, octopusBaseWeight(c.camoBlend));
                    // Illumination at the bed, ribs, and spires depends on physical emitter size.
                    float sc = (sim.biome == 0 || sim.biome == 2 || sim.biome == 6) ? physicalScale(c)
                                                                                    : creatureScale(c);
                    // Whale Fall already folds flash responses into the slow glow.
                    float flash = sim.biome == 6 ? 0.f : c.flashEnergy;
                    float spBoost = c.species == Species::Medusa    ? (sim.biome == 0 ? 3.4f : 1.9f)
                                    : c.species == Species::Squid   ? (1.55f + .65f * flash)
                                    : c.species == Species::Octopus ? (1.1f + 1.15f * flash)
                                    : c.species == Species::Hunter  ? 1.25f
                                    : c.species == Species::Snook   ? .85f
                                    : c.species == Species::Shrimp
                                        ? (sim.biome == 0 ? 1.35f
                                           : sim.biome == 2
                                               ? (c.depthStage == 2   ? 1.55f
                                                  : c.depthStage == 3 ? 1.32f
                                                  : c.depthStage == 1 ? 1.15f
                                                                      : .64f)
                                               : .9f)
                                        : .9f;
                    float radScale = c.species == Species::Medusa    ? (sim.biome == 0 ? 2.55f : 1.4f)
                                     : c.species == Species::Squid   ? 1.28f
                                     : c.species == Species::Octopus ? (1.15f + .35f * flash)
                                     : c.species == Species::Snook   ? 1.05f
                                     : c.species == Species::Shrimp
                                         ? (sim.biome == 0 ? .95f
                                            : sim.biome == 2
                                                ? (c.depthStage == 2   ? .88f
                                                   : c.depthStage == 3 ? .84f
                                                   : c.depthStage == 1 ? .82f
                                                                       : .68f)
                                                : 1.f)
                                         : 1.f;
                    float radius = (175.f + 115.f * sc) * radScale;
                    float inten = lum * lum * spBoost * (.65f + .35f * sc);
                    float lightZ = mix(95.f, -125.f, clamp((c.depth - .3f) / .7f));
                    float lx = c.p.x, ly = c.p.y;
                    if (sim.biome == 6)
                        lightZ = whaleZ(c.depth);
                    else if (sim.biome == 0)
                        lightZ = deepZ(c.depth);
                    else if (sim.biome == 2) {
                        if (c.species == Species::Shrimp) {
                            lightZ = spireShrimpZ(c);
                            if (c.depthStage >= 1) {
                                // Unproject screen-plane shrimp coordinates onto the distant 3D spire face
                                // so pulsing shrimp illuminate the exact basalt ledge beneath them.
                                float invSc = 1.f + lightZ / spireEyeZ;
                                lx = sim.width * .5f + (c.p.x - sim.width * .5f) * invSc;
                                ly = worldH * .5f + (c.p.y - worldH * .5f) * invSc;
                            }
                        } else {
                            lightZ = spireZ(c.depth);
                        }
                    }
                    // Weight creatures by proximity to the seabed so lights sweeping near the floor shine brightest.
                    if (sim.biome == 0)
                        inten *= clamp(1.12f - (sim.surfaceFloor(c.p.x, c.depth) - c.p.y) / 680.f, .28f, 1.f);
                    cands.push_back({inten, {lx, ly, radius, inten, col.r, col.g, col.b, lightZ}});
                }
                for (const auto &b : sim.blooms) {
                    float fade = clamp(1.f - b.age / 7.f);
                    if (fade <= .05f)
                        continue;
                    Color col = paletteAt(pal).nutrients;
                    cands.push_back(
                        {fade * 1.4f, {b.p.x, b.p.y, 320.f, fade * 1.4f, col.r, col.g, col.b, -45.f}});
                }
                // Include the first unselected light so Whale Fall sources fade
                // to zero at the budget boundary, even as their ranks swap.
                size_t count = std::min(rs.bioLights.size(), cands.size());
                bool fadeEdge = (sim.biome == 0 || sim.biome == 2 || sim.biome == 6) && cands.size() > count;
                std::partial_sort(cands.begin(), cands.begin() + count + (fadeEdge ? 1 : 0),
                                  cands.end(), [](const LightCand &a, const LightCand &b) {
                                      return a.score > b.score;
                                  });
                rs.bioLightCount = int(count);
                for (size_t i = 0; i < count; i++) {
                    auto &light = rs.bioLights[i];
                    light = cands[i].light;
                    if (sim.biome == 2) {
                        // Soften the hue of reflected and scattered light without dulling the pulses.
                        float grey = .2126f * light.r + .7152f * light.g + .0722f * light.b;
                        light.r = mix(light.r, grey, .23f);
                        light.g = mix(light.g, grey, .23f);
                        light.b = mix(light.b, grey, .23f);
                    }
                    if (fadeEdge)
                        light.intensity -= cands[count].score;
                }
            }
            rs.ventCount = vc;
            return rs;
        };
        if (options.simulate) {
            advance(sim, options.seconds);
            report(sim);
            return 0;
        }
        bool capture = !options.previewPath.empty() || !options.renderPath.empty() || options.benchmark > 0 ||
                       options.checkGpu;
        if (options.root) {
            const char *session = SDL_getenv("XDG_SESSION_TYPE");
            if (session && std::string_view(session) == "wayland")
                throw std::runtime_error(
                    "--root requires an X11 desktop session; Xwayland has no visible desktop root");
            SDL_setenv("SDL_VIDEODRIVER", "x11", 1);
            SDL_SetHint(SDL_HINT_WINDOW_NO_ACTIVATION_WHEN_SHOWN, "1");
            SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");
        }
        if (SDL_Init((capture || nativeSurfaceMode) ? SDL_INIT_TIMER : SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0)
            throw std::runtime_error(std::string("SDL initialization: ") + SDL_GetError());
        SDLQuit quit;
        if (!capture && !nativeSurfaceMode)
            SDL_EnableScreenSaver();
        UI ui;
        Scene scene(options.previewPath.empty() ? Scene::Output::Vulkan : Scene::Output::Contiguous);
        Camera camera;
        camera.width = options.width;
        camera.height = options.height;
        camera.extent = {sim.width, worldH};
        camera.centre = camera.extent * .5f;
        if (capture && options.zoom > 1) {
            camera.centre = options.focus;
            camera.zoom = options.zoom;
            camera.clampToHabitat();
        }
        UiState state;
        state.mode = options.mode;
        state.palette = options.palette;
        state.biome = options.biome;
        bool visible = !options.noUI;
        if (capture) {
            ui.initialize(camera.width, camera.height);
            state.hiDpiAtlas = ui.atlas.width > 2048;
            std::unique_ptr<Renderer> renderer;
            if (!options.renderPath.empty() || options.benchmark > 0 || options.checkGpu) {
                renderer = std::make_unique<Renderer>();
                renderer->init(nullptr, camera.width, camera.height, ui.atlas, options.validation);
                state.device = renderer->deviceName();
                state.deviceType = renderer->deviceTypeName();
                state.recommendedQuality = renderer->recommendedQuality();
            }
            GraphicsConfig capGfx{};
            capGfx.bloom = options.bloom;
            if (options.qualityExplicit)
                capGfx.quality = options.quality;
            if (options.smokeLightingExplicit)
                capGfx.smokeLighting = options.smokeLighting;
            if (options.msaaExplicit)
                capGfx.msaa = options.msaa;
            auto capRes = resolveGraphics(capGfx, state.recommendedQuality);
            if (renderer)
                configureField(sim, *renderer, options, capRes.quality);
            if (options.checkGpu) {
                if (!renderer->hasFieldCompute())
                    throw std::runtime_error("The selected queue does not support compute");
                // Advance the selected biome, including thermal currents and glass taps.
                // Exclude feeding animals so tiny transport differences cannot change their routes.
                sim.creatures.clear();
                sim.fieldAccelerator = {};
                Simulation &reference = sim;
                Simulation gpu = sim;
                gpu.fieldAccelerator = [&](Simulation &s, float dt) { return renderer->computeField(s, dt); };
                float deviation = 0;
                for (int i = 0; i < 120; i++) {
                    reference.stirring = gpu.stirring = i % 40 < 25;
                    reference.stirAt = gpu.stirAt = {700.f + i * 2, 500};
                    if (i % 17 == 0) {
                        reference.feed({900, 500}, .4f);
                        gpu.feed({900, 500}, .4f);
                    }
                    if (i % 35 == 0) {
                        reference.tapGlass({sim.width * .6f, 550});
                        gpu.tapGlass({sim.width * .6f, 550});
                    }
                    reference.step(.05f);
                    gpu.step(.05f);
                    for (size_t k = 0; k < gpu.field.size(); k++) {
                        auto a = reference.field[k], b = gpu.field[k];
                        if (!std::isfinite(b.food) || !std::isfinite(b.scent) || b.food < 0 || b.food > 3 ||
                            b.scent < 0 || b.scent > 2)
                            throw std::runtime_error("GPU nutrient field has invalid state");
                        deviation =
                            std::max({deviation, std::abs(a.food - b.food), std::abs(a.scent - b.scent)});
                    }
                }
                std::cout << "GPU/CPU nutrient transport max deviation: " << deviation
                          << " over 120 updates\n";
                if (deviation > 2e-4f)
                    throw std::runtime_error("GPU field differs from CPU reference");
                return 0;
            }
            if (options.benchmark > 0) {
                using Clock = std::chrono::steady_clock;
                if (options.secondsExplicit && options.seconds > 0.f)
                    advance(sim, options.seconds);
                double simulationMs = 0, sceneMs = 0, submitMs = 0, gpuMs = 0;
                double bakeInitMs = 0;
                GpuPassTimings passSum{};
                size_t vertices = 0, drawCalls = 0, instances = 0;
                for (int i = 0; i < 30; i++) {
                    sim.step(1 / 60.f);
                    scene.build(sim, camera, state.mode, false, -1, state.palette);
                    renderer->draw(scene.mesh, ui.mesh,
                                   makeRenderSettings(camera, sim.time, capRes.bloom, true, state.palette,
                                                      false, capRes.quality, capRes.renderScale,
                                                      capRes.lowSmokeLighting, 1.f, nullptr, nullptr,
                                                      capRes.msaa));
                    if (i == 1)
                        bakeInitMs = renderer->gpuPassTimings().bakeMs;
                }
                std::vector<double> frameTimes;
                frameTimes.reserve(options.benchmark);
                auto start = Clock::now();
                auto cpuStart = std::clock();
                for (int i = 0; i < options.benchmark; i++) {
                    auto a = Clock::now();
                    sim.step(1 / 60.f);
                    auto b = Clock::now();
                    scene.build(sim, camera, state.mode, false, -1, state.palette);
                    auto c = Clock::now();
                    if (visible)
                        ui.build(sim, camera, state);
                    renderer->draw(scene.mesh, ui.mesh,
                                   makeRenderSettings(camera, sim.time, capRes.bloom, true, state.palette,
                                                      false, capRes.quality, capRes.renderScale,
                                                      capRes.lowSmokeLighting, 1.f, nullptr, nullptr,
                                                      capRes.msaa));
                    auto d = Clock::now();
                    frameTimes.push_back(std::chrono::duration<double, std::milli>(d - a).count());
                    simulationMs += std::chrono::duration<double, std::milli>(b - a).count();
                    sceneMs += std::chrono::duration<double, std::milli>(c - b).count();
                    submitMs += std::chrono::duration<double, std::milli>(d - c).count();
                    auto pt = renderer->gpuPassTimings();
                    gpuMs += pt.totalMs;
                    passSum.totalMs += pt.totalMs;
                    passSum.fieldMs += pt.fieldMs;
                    passSum.bakeMs += pt.bakeMs;
                    passSum.plumeMs += pt.plumeMs;
                    passSum.sedimentMs += pt.sedimentMs;
                    passSum.backgroundMs += pt.backgroundMs;
                    passSum.worldMs += pt.worldMs;
                    passSum.voyageMs += pt.voyageMs;
                    passSum.blurMs += pt.blurMs;
                    passSum.compositeMs += pt.compositeMs;
                    passSum.uiMs += pt.uiMs;
                    vertices += scene.mesh.vertexCount();
                    instances += scene.mesh.school.size() + scene.mesh.shoal.size();
                    if (sim.biome == shipwreckBiome)
                        // The hull shadow is cached during warmup. Only sharks draw twice.
                        drawCalls += 5 + (sim.wreck.sharks.empty() ? 0 : 2) + (sim.wreck.fish.empty() ? 0 : 1);
                    else if (isDirected3dBiome(sim.biome))
                        drawCalls += 6;
                    else
                        scene.mesh.forEachDraw([&](Mesh::Draw) { drawCalls++; });
                }
                double n = options.benchmark;
                double wallSeconds = std::chrono::duration<double>(Clock::now() - start).count();
                double cpuMs = 1000. * (std::clock() - cpuStart) / CLOCKS_PER_SEC / n;
                std::sort(frameTimes.begin(), frameTimes.end());
                auto percentile = [&](double fraction) {
                    return frameTimes[size_t(std::ceil(fraction * n)) - 1];
                };
                std::cout << std::fixed << std::setprecision(3) << "BENCHMARK workers=" << workerCount()
                          << " field=" << (isDirected3dBiome(sim.biome) ? "off" : sim.fieldAccelerator ? "Vulkan" : "CPU")
                          << " frames=" << options.benchmark << " sim_ms=" << simulationMs / n
                          << " geometry_ms=" << sceneMs / n << " submit_ms=" << submitMs / n
                          << " gpu_ms=" << gpuMs / n
                          << " cpu_ms=" << cpuMs << " p95_ms=" << percentile(.95)
                          << " p99_ms=" << percentile(.99)
                          << " vertices=" << vertices / options.benchmark
                          << " instances=" << instances / options.benchmark
                          << " cached_vertices=" << (scene.mesh.vertexCount() - scene.mesh.dynamicCount())
                          << " wall_s=" << wallSeconds
                          << "\n";
                std::cout << "GPU_PASSES total_ms=" << passSum.totalMs / n
                          << " field_ms=" << passSum.fieldMs / n << " bake_init_ms=" << bakeInitMs
                          << " bake_ms=" << passSum.bakeMs / n << " plume_ms=" << passSum.plumeMs / n
                          << " sediment_ms=" << passSum.sedimentMs / n
                          << " background_ms=" << passSum.backgroundMs / n
                          << " voyage_ms=" << passSum.voyageMs / n << " world_ms=" << passSum.worldMs / n << " blur_ms=" << passSum.blurMs / n
                          << " composite_ms=" << passSum.compositeMs / n << " ui_ms=" << passSum.uiMs / n
                          << " draws=" << (drawCalls / size_t(options.benchmark)) << "\n";
                return 0;
            }
            if (!options.previewPath.empty()) {
                advance(sim, options.seconds);
                scene.build(sim, camera, state.mode, false, -1, state.palette);
                if (visible)
                    ui.build(sim, camera, state);
                RenderSettings settings =
                    makeRenderSettings(camera, sim.time, capRes.bloom, true, state.palette, false,
                                       capRes.quality, capRes.renderScale, capRes.lowSmokeLighting, 1.f, nullptr,
                                       nullptr, capRes.msaa);
                preview(options.previewPath, scene.mesh, ui.mesh, ui.atlas, settings);
                std::cout << "CPU preview: " << options.previewPath << " (water / bloom approximated)\n";
            } else {
                if (sim.biome == shipwreckBiome) {
                    constexpr int taaWarmup = 16;
                    constexpr float warmSec = taaWarmup / 60.f;
                    if (options.seconds > warmSec) {
                        advance(sim, options.seconds - warmSec);
                        for (int i = 0; i < taaWarmup; ++i) {
                            sim.step(1.f / 60.f);
                            scene.build(sim, camera, state.mode, false, -1, state.palette);
                            if (visible && i + 1 == taaWarmup)
                                ui.build(sim, camera, state);
                            RenderSettings s = makeRenderSettings(
                                camera, sim.time, capRes.bloom, true, state.palette, false, capRes.quality,
                                capRes.renderScale, capRes.lowSmokeLighting, 1.f, nullptr, nullptr, capRes.msaa);
                            renderer->draw(scene.mesh, ui.mesh, s);
                        }
                    } else {
                        advance(sim, options.seconds);
                        scene.build(sim, camera, state.mode, false, -1, state.palette);
                        if (visible)
                            ui.build(sim, camera, state);
                        RenderSettings s = makeRenderSettings(
                            camera, sim.time, capRes.bloom, true, state.palette, false, capRes.quality,
                            capRes.renderScale, capRes.lowSmokeLighting, 1.f, nullptr, nullptr, capRes.msaa);
                        for (int i = 0; i < taaWarmup; ++i)
                            renderer->draw(scene.mesh, ui.mesh, s);
                    }
                } else {
                    advance(sim, options.seconds);
                    scene.build(sim, camera, state.mode, false, -1, state.palette);
                    if (visible)
                        ui.build(sim, camera, state);
                    RenderSettings settings = makeRenderSettings(
                        camera, sim.time, capRes.bloom, true, state.palette, false, capRes.quality,
                        capRes.renderScale, capRes.lowSmokeLighting, 1.f, nullptr, nullptr, capRes.msaa);
                    renderer->draw(scene.mesh, ui.mesh, settings);
                }
                renderer->capture(options.renderPath);
                if (renderer->validationErrors())
                    throw std::runtime_error("Vulkan validation errors were reported");
                std::cout << "Vulkan capture: " << options.renderPath << "\n";
            }
            report(sim);
            return 0;
        }
        // Restore session preferences (selected biome, saved tank, audio, and window bounds).
        // Unsaved biome edits are never persisted across restarts.
        SessionConfig session = loadSessionConfig();
        const bool explicitWindowSize = options.widthExplicit || options.heightExplicit;
        const bool manageWindowPlacement = !desktopMode && !options.screensaver;
        const char *videoDriver = SDL_GetCurrentVideoDriver();
        const bool canPlaceWindow = !videoDriver || std::string_view(videoDriver) != "wayland";
        Uint32 flags = SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
        if (options.root)
            flags |= SDL_WINDOW_HIDDEN | SDL_WINDOW_BORDERLESS | SDL_WINDOW_SKIP_TASKBAR;
        else if (options.fullscreen)
            flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
        int winX = SDL_WINDOWPOS_CENTERED, winY = SDL_WINDOWPOS_CENTERED;
        int winW = options.width, winH = options.height;
        if (manageWindowPlacement && !options.root) {
            std::vector<DisplayRect> displays;
            int numDisplays = SDL_GetNumVideoDisplays();
            for (int i = 0; i < numDisplays; ++i) {
                SDL_Rect r{};
                if (SDL_GetDisplayUsableBounds(i, &r) == 0 && r.w > 0 && r.h > 0)
                    displays.push_back({r.x, r.y, r.w, r.h});
            }
            auto placed = resolveWindowPlacement(session.window, displays, options.width, options.height, 960, 600,
                                                 canPlaceWindow && !options.fullscreen, !explicitWindowSize);
            winW = placed.width;
            winH = placed.height;
            if (placed.x && placed.y) {
                winX = *placed.x;
                winY = *placed.y;
            }
            if (!options.fullscreen && !explicitWindowSize && placed.maximized)
                flags |= SDL_WINDOW_MAXIMIZED;
        }
        WaylandDesktop waylandDesktop;
        X11Embedded x11Embedded;
        std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(nullptr, SDL_DestroyWindow);
        if (waylandLayerMode) {
            waylandDesktop.open(options.outputName, options.waylandOverlay);
            std::cout << (options.waylandOverlay ? "Wayland overlay: " : "Wayland desktop: ")
                      << waylandDesktop.outputName() << " (" << waylandDesktop.width() << "x"
                      << waylandDesktop.height() << " pixels)\n";
        } else if (options.hasWindowId) {
            x11Embedded.open(options.windowId);
            std::cout << "X11 embedded window: 0x" << std::hex << options.windowId << std::dec << " ("
                      << x11Embedded.width() << "x" << x11Embedded.height() << " pixels)\n";
        } else {
            window.reset(SDL_CreateWindow("Digital Fish Tank - The luminous deep", winX, winY, winW, winH, flags));
            if (!window)
                throw std::runtime_error(std::string("Cannot create SDL/Vulkan window: ") + SDL_GetError());
            if (options.exitOnInput)
                SDL_ShowCursor(SDL_DISABLE);
        }
        X11Desktop desktop;
        if (options.root)
            desktop.attach(window.get());
        else if (!nativeSurfaceMode)
            SDL_SetWindowMinimumSize(window.get(), 960, 600);
        auto syncHabitat = [&] {
            // Drawable pixels reflect fullscreen, monitor changes and HiDPI.
            // Keep vertical scale fixed and fit the habitat to the new aspect.
            int width, height;
            if (waylandLayerMode) {
                width = waylandDesktop.width();
                height = waylandDesktop.height();
            } else if (options.hasWindowId) {
                width = x11Embedded.width();
                height = x11Embedded.height();
            } else {
                SDL_Vulkan_GetDrawableSize(window.get(), &width, &height);
            }
            if (width <= 0 || height <= 0)
                return false;
            bool changed = width != camera.width || height != camera.height;
            float previousWidth = sim.width;
            sim.resizeHabitat(worldH * width / height);
            camera.centre.x *= sim.width / previousWidth;
            camera.extent = {sim.width, worldH};
            camera.width = width;
            camera.height = height;
            return changed;
        };
        syncHabitat();
        // Build the font atlas at 1x (standard DPI) or 2x (HiDPI / 2K-4K) to match the detected screen pixels.
        ui.initialize(camera.width, camera.height);
        state.hiDpiAtlas = ui.atlas.width > 2048;
        state.gfx = loadGraphicsConfig();
        if (options.bloom)
            state.gfx.bloom = true;
        if (options.qualityExplicit)
            state.gfx.quality = options.quality;
        if (options.smokeLightingExplicit)
            state.gfx.smokeLighting = options.smokeLighting;
        if (options.msaaExplicit)
            state.gfx.msaa = options.msaa;
        state.soundEnabled = options.noAudio ? false : (options.soundExplicit ? true : session.soundEnabled);
        state.soundVolume = clamp(session.soundVolume);
        state.systemClock = session.systemClock;
        state.keepClockHidden = session.keepClockHidden;
        state.keepTitleHidden = session.keepTitleHidden;
        state.cycle = session.cycle;
        state.cycleRemaining = float(state.cycle.intervalSeconds);
        state.savedTanks = listSavedTanks(configDirectory(), options.biomeExplicit ? options.biome : session.biome);
        if (options.biomeExplicit) {
            state.biome = std::clamp(options.biome, 0, int(biomes.size()) - 1);
            state.palette =
                options.paletteExplicit ? options.palette : biomes[size_t(state.biome)].defaultPalette;
            state.mode = options.mode;
            state.currents = false;
            state.soundMixes.theme = session.soundTheme.value_or(SoundTheme::Acoustic);
            state.activeTankId = "default";
        } else {
            TankConfig startup = resolveStartupTank(session, state.savedTanks, options.seed);
            if (options.seedExplicit)
                startup.seed = options.seed;
            applyTankConfig(sim, startup);
            state.biome = std::clamp(startup.biome, 0, int(biomes.size()) - 1);
            state.palette = options.paletteExplicit
                                ? options.palette
                                : std::clamp(startup.palette, 0, std::max(0, paletteCount() - 1));
            state.mode = options.modeExplicit ? options.mode : std::clamp(startup.mode, 0, 2);
            state.currents = startup.currents;
            state.soundMixes = startup.soundMixes;
            state.activeTankId = startup.builtin ? "default" : startup.id;
            state.savedTanks = listSavedTanks(configDirectory(), state.biome);
        }
        // Keep the remembered choice separate from temporary remote changes.
        session.soundTheme = state.soundMixes.theme;
        Renderer renderer;
        if (waylandLayerMode) {
            renderer.init(waylandDesktop, ui.atlas, options.validation);
        } else if (options.hasWindowId) {
            renderer.init(x11Embedded, ui.atlas, options.validation);
        } else {
            LoadingFrameFn loadingCallback;
            if (!options.root && !options.screensaver) {
                loadingCallback = [&](const InitProgress &progress, int w, int h) -> const Mesh & {
                    ui.buildLoading(w, h, state.gfx.uiScale, state.palette, progress.completed, progress.total,
                                    progress.elapsed, progress.stage);
                    return ui.mesh;
                };
            }
            if (!renderer.init(window.get(), camera.width, camera.height, ui.atlas, options.validation,
                               std::move(loadingCallback)))
                return 0;
            syncHabitat();
        }
        AudioOutput audio;
        audio.setDiagnosticsEnabled(options.audioDebug);
        std::ofstream audioLogFile;
        if (options.audioDebug && !options.audioDebugLogPath.empty()) {
            audioLogFile.open(options.audioDebugLogPath, std::ios::out | std::ios::trunc);
            if (!audioLogFile)
                std::cerr << "Warning: cannot open audio debug log file: " << options.audioDebugLogPath << "\n";
        }
        auto audioDiagEpoch = std::chrono::steady_clock::now();
        auto audioLogLine = [&](const std::string &line) {
            if (!options.audioDebug)
                return;
            std::cerr << line << "\n" << std::flush;
            if (audioLogFile) {
                audioLogFile << line << "\n";
                audioLogFile.flush();
            }
        };
        auto audioLogTagged = [&](double sec, const std::string &body) {
            if (!options.audioDebug)
                return;
            std::ostringstream oss;
            oss << "[audio +" << std::fixed << std::setprecision(3) << sec << "s] " << body;
            audioLogLine(oss.str());
        };
        auto audioContextTag = [&]() {
            std::ostringstream oss;
            oss << "biome=" << biomes[size_t(state.biome)].key
                << " theme=" << soundThemes[size_t(state.soundMixes.theme)].key
                << " enabled=" << (state.soundEnabled ? 1 : 0) << " paused=" << (state.paused ? 1 : 0);
            return oss.str();
        };
        auto logAudioOpen = [&](const char *reason, bool ok, const std::string &error) {
            if (!options.audioDebug)
                return;
            double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - audioDiagEpoch).count();
            std::ostringstream oss;
            if (ok) {
                float devMs = audio.sampleRate() > 0
                                  ? float(audio.deviceBufferFrames()) * 1000.f / float(audio.sampleRate())
                                  : 0.f;
                float tgtMs = audio.sampleRate() > 0
                                  ? float(audio.bufferFrames()) * 1000.f / float(audio.sampleRate())
                                  : 0.f;
                float capMs = audio.sampleRate() > 0
                                  ? float(audio.ringCapacityFrames()) * 1000.f / float(audio.sampleRate())
                                  : 0.f;
                oss << reason << " driver=" << audio.driverName() << " dev_id=" << audio.device()
                    << " rate=" << audio.sampleRate() << "Hz dev_buf=" << audio.deviceBufferFrames() << "("
                    << std::fixed << std::setprecision(1) << devMs << "ms) target=" << audio.bufferFrames() << "("
                    << tgtMs << "ms) ring_cap=" << audio.ringCapacityFrames() << "(" << capMs
                    << "ms) poll=" << audio.producerSleepMs() << "ms " << audioContextTag();
            } else {
                oss << reason << "_FAILED err=\"" << (error.empty() ? "unknown" : error) << "\"";
            }
            audioLogTagged(sec, oss.str());
        };
        // Capture only values for the worker. Apply the latest settings
        // again when the device becomes available in case the user edited them.
        auto audioSettings = [&] {
            return [enabled = state.soundEnabled, paused = state.paused, volume = state.soundVolume,
                    seed = sim.seed, theme = state.soundMixes.theme, mask = state.soundMixes.mask(state.biome),
                    current = sim.currentStrength, biome = state.biome, rush = sim.stats.schoolRush]
                   (SoundscapeEngine &eng) {
                eng.setEnabled(enabled);
                eng.setPaused(paused);
                eng.setVolume(volume);
                eng.setScoreSeed(seed);
                eng.setMix(theme, mask);
                eng.setEnvironment(current, 1.f, biome, rush);
            };
        };
        auto syncAudio = [&] {
            if (auto *eng = audio.engine())
                audioSettings()(*eng);
        };
        const char *audioOpenReason = "OPEN";
        float audioReconnectTimer = 0.f;
        auto reconnectAudio = [&](const char *reason) {
            if (options.noAudio || audio.connecting())
                return;
            audioOpenReason = reason;
            audio.connect(sim.seed, [settings = audioSettings()](SoundscapeEngine &eng) {
                settings(eng);
                eng.setStartupFadeSeconds(.5f);
            });
        };
        if (!options.noAudio)
            audio.connect(sim.seed, audioSettings());
        state.device = renderer.deviceName();
        state.deviceType = renderer.deviceTypeName();
        state.recommendedQuality = renderer.recommendedQuality();
        auto resolvedGfx = resolveGraphics(state.gfx, state.recommendedQuality);
        configureField(sim, renderer, options, resolvedGfx.quality);
        static constexpr std::array<const char *, 3> qNames = {"Low", "Medium", "High"};
        std::cout << "GPU tier: " << state.deviceType << " (recommended: "
                  << qNames[size_t(state.recommendedQuality)] << ", active: " << qNames[size_t(resolvedGfx.quality)]
                  << ", scale: " << resolvedGfx.renderScalePct << "%, font atlas: "
                  << (state.hiDpiAtlas ? "2x HiDPI" : "1x") << ")\n";
        std::cout << "CPU workers: " << workerCount()
                  << ", nutrient transport: " << (sim.fieldAccelerator ? "Vulkan compute" : "CPU")
                  << ", audio: " << (audio.connecting() ? "connecting" : "disabled") << ", frame limit: " << options.fps
                  << "\n";
        advance(sim, 3);
        bool running = true, panning = false;
        stopRequested = 0;
        std::signal(SIGINT, stopDesktop);
        std::signal(SIGTERM, stopDesktop);
#if !defined(_WIN32)
        std::signal(SIGPIPE, SIG_IGN);
#endif
        ControlServer control;
        if (!options.noControl) {
            auto sockPath = options.controlSocket.empty() ? defaultControlSocketPath(options.instanceName)
                                                          : std::filesystem::path(options.controlSocket);
            std::string ctrlErr;
            if (control.start(sockPath, ctrlErr))
                std::cout << "Control socket: " << control.socketPath().string() << "\n";
            else
                std::cerr << "Control server disabled: " << ctrlErr << "\n";
        }
        auto modeName = [&]() -> std::string_view {
            if (options.waylandRoot)
                return "wayland-root";
            if (options.waylandOverlay)
                return "wayland-overlay";
            if (options.hasWindowId)
                return "x11-embedded";
            if (options.root)
                return "x11-root";
            if (options.screensaver)
                return "screensaver";
            return "window";
        };
        V2 pointer{}, lastPointer{};
        auto inputReadyAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(750);
        bool hasMotionOrigin = false;
        V2 motionOrigin{};
        auto isWindowFullscreen = [&] {
            if (desktopMode || !window)
                return false;
            return (SDL_GetWindowFlags(window.get()) &
                    (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_FULLSCREEN_DESKTOP)) != 0;
        };
        constexpr auto fullscreenCursorIdle = std::chrono::seconds(5);
        bool cursorHidden = options.exitOnInput && !nativeSurfaceMode;
        bool wasFullscreen = isWindowFullscreen();
        auto lastPointerMove = std::chrono::steady_clock::now();
        int lastCursorX = 0, lastCursorY = 0;
        if (!desktopMode && window)
            SDL_GetMouseState(&lastCursorX, &lastCursorY);
        auto setCursorHidden = [&](bool hide) {
            if (desktopMode || !window || options.exitOnInput || cursorHidden == hide)
                return;
            SDL_ShowCursor(hide ? SDL_DISABLE : SDL_ENABLE);
            cursorHidden = hide;
        };
        struct CursorDeleter {
            void operator()(SDL_Cursor *c) const {
                if (c)
                    SDL_FreeCursor(c);
            }
        };
        std::unique_ptr<SDL_Cursor, CursorDeleter> arrowCursor, handCursor;
        if (!nativeSurfaceMode && window && !options.exitOnInput) {
            arrowCursor.reset(SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_ARROW));
            handCursor.reset(SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_HAND));
        }
        bool handCursorActive = false;
        auto updatePointerCursor = [&](bool wantHand) {
            if (!arrowCursor || !handCursor || cursorHidden || handCursorActive == wantHand)
                return;
            SDL_SetCursor(wantHand ? handCursor.get() : arrowCursor.get());
            handCursorActive = wantHand;
        };
        float accumulator = 0, noticeTime = 0, cycleElapsed = 0;
        int frames = 0;
        auto previous = std::chrono::steady_clock::now();
        auto fpsTime = previous;
        int fpsFrames = 0;
        int targetFps = options.fps;
        auto updateRefresh = [&] {
            int desiredFps = options.fpsExplicit ? options.fps : state.gfx.fpsLimit;
            if (desiredFps == 0 && waylandLayerMode) {
                targetFps = waylandDesktop.refreshRate();
            } else if (desiredFps == 0 && options.hasWindowId) {
                targetFps = 60;
            } else if (desiredFps == 0) {
                SDL_DisplayMode mode{};
                int display = SDL_GetWindowDisplayIndex(window.get());
                targetFps =
                    display >= 0 && SDL_GetCurrentDisplayMode(display, &mode) == 0 && mode.refresh_rate > 0
                        ? mode.refresh_rate
                        : 60;
            } else {
                targetFps = desiredFps;
            }
        };
        updateRefresh();
        bool sceneDirty = true, lastCurrents = false;
        float lastSceneTime = -1;
        uint32_t lastSeed = sim.seed;
        int lastMode = -1, lastSelected = -2, lastPalette = -1, lastBiome = -1;
        Camera lastCamera = camera;
        auto profileStart = std::chrono::steady_clock::now();
        auto cpuStart = std::clock();
        double simulationMs = 0, geometryMs = 0, submitMs = 0, gpuMs = 0;
        auto notify = [&](std::string text) {
            state.notice = std::move(text);
            noticeTime = 3;
        };
        auto changeSpeed = [&](bool faster) {
            state.speed = clamp(state.speed * (faster ? 2.f : .5f), .25f, 4);
        };
        auto syncSelectedGroup = [&] {
            if (sim.groups.empty()) {
                state.selectedGroup = 0;
                state.groupPage = 0;
                return;
            }
            if (!sim.findGroup(state.selectedGroup))
                state.selectedGroup = sim.groups.front().id;
            int totalPages = std::max(1, (int(sim.groups.size()) + 5) / 6);
            state.groupPage = std::clamp(state.groupPage, 0, totalPages - 1);
        };
        syncSelectedGroup();
        bool sessionDirty = false;
        float sessionSaveTimer = 0;
        auto activeTankName = [&]() -> std::string {
            for (const auto &tk : state.savedTanks)
                if (tk.id == state.activeTankId)
                    return tk.name;
            return "Saved Tank";
        };
        auto captureCurrent = [&](const std::string &id, const std::string &name) {
            return captureTankConfig(sim, name, state.biome, state.palette, state.mode, state.currents,
                                     resolvedGfx.bloom, state.soundEnabled, state.soundVolume, id, state.soundMixes);
        };
        auto refreshUnsaved = [&] {
            TankConfig baseline = defaultTankConfig(sim.seed, state.biome);
            baseline.soundMixes.theme = state.soundMixes.theme;
            if (!state.activeTankId.empty() && state.activeTankId != "default") {
                for (const auto &tk : state.savedTanks)
                    if (!tk.builtin && tk.id == state.activeTankId) {
                        baseline = tk;
                        break;
                    }
            }
            state.unsavedChanges =
                hasTankChanges(captureCurrent(state.activeTankId, activeTankName()), baseline);
        };
        refreshUnsaved();
        auto markSessionDirty = [&] {
            if (options.noPersist)
                return;
            sessionDirty = true;
            sessionSaveTimer = .6f;
        };
        auto persistSessionNow = [&] {
            if (options.noPersist) {
                sessionDirty = false;
                sessionSaveTimer = 0;
                return;
            }
            session.biome = state.biome;
            session.activeTankId = state.activeTankId;
            session.soundEnabled = state.soundEnabled;
            session.soundVolume = clamp(state.soundVolume);
            session.systemClock = state.systemClock;
            session.cycle = state.cycle;
            session.keepClockHidden = state.keepClockHidden;
            session.keepTitleHidden = state.keepTitleHidden;
            saveSessionConfig(session);
            sessionDirty = false;
            sessionSaveTimer = 0;
        };
        WindowPlacement trackedWindow = session.window;
        auto captureNormalWindow = [&] {
            if (!manageWindowPlacement || !window || explicitWindowSize)
                return;
            Uint32 wflags = SDL_GetWindowFlags(window.get());
            if (wflags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_MINIMIZED |
                          SDL_WINDOW_MAXIMIZED))
                return;
            int w = 0, h = 0;
            SDL_GetWindowSize(window.get(), &w, &h);
            if (w >= 640 && h >= 480) {
                trackedWindow.width = w;
                trackedWindow.height = h;
            }
            if (canPlaceWindow) {
                int x = 0, y = 0;
                SDL_GetWindowPosition(window.get(), &x, &y);
                trackedWindow.x = x;
                trackedWindow.y = y;
            }
        };
        auto persistSoundSettings = [&](bool theme, bool master) {
            if (options.noPersist)
                return;
            if (theme)
                session.soundTheme = state.soundMixes.theme;
            if (master)
                persistSessionNow();
            else
                // A theme-only request must not persist launch overrides like --no-audio.
                saveSessionConfig(session);
        };
        auto setPalette = [&](int target) {
            int count = std::max(1, paletteCount());
            state.palette = ((target % count) + count) % count;
            refreshUnsaved();
            notify("Colour scheme: " + std::string(paletteAt(state.palette).name));
        };
        auto switchBiome = [&](int target, bool persist) {
            int count = int(biomes.size());
            state.biome = ((target % count) + count) % count;
            state.palette = biomes[size_t(state.biome)].defaultPalette;
            state.activeTankId = "default";
            state.selected = -1;
            state.selectedGroup = 0;
            if (!options.seedExplicit)
                sim.behaviorSeed = freshBehaviorSeed();
            bool crossingTide = (sim.biome == silverTide) != (state.biome == silverTide);
            sim.setBiome(state.biome);
            if (!crossingTide)
                sim.loadGroups(Simulation::defaultBiomeGroups(state.biome));
            state.savedTanks = listSavedTanks(configDirectory(), state.biome);
            syncSelectedGroup();
            syncAudio();
            cycleElapsed = 0.f;
            sceneDirty = true;
            if (persist)
                persistSessionNow();
            refreshUnsaved();
            notify("Biome: " + std::string(biomes[size_t(state.biome)].name));
        };
        auto loadTankByIndex = [&](int index, bool persist) -> bool {
            if (index < 0 || index >= int(state.savedTanks.size()))
                return false;
            const auto tk = state.savedTanks[size_t(index)];
            if (!options.seedExplicit)
                sim.behaviorSeed = freshBehaviorSeed();
            applyTankConfig(sim, tk);
            state.biome = std::clamp(tk.biome, 0, int(biomes.size()) - 1);
            state.palette = std::clamp(tk.palette, 0, std::max(0, paletteCount() - 1));
            state.mode = std::clamp(tk.mode, 0, 2);
            state.currents = tk.currents;
            state.soundMixes.banks = tk.soundMixes.banks;
            if (!tk.builtin) {
                state.soundMixes.theme = tk.soundMixes.theme;
                if (persist)
                    session.soundTheme = tk.soundMixes.theme;
            }
            syncAudio();
            state.activeTankId = tk.builtin ? "default" : tk.id;
            state.savedTanks = listSavedTanks(configDirectory(), state.biome);
            state.selected = -1;
            state.selectedGroup = 0;
            syncSelectedGroup();
            cycleElapsed = 0.f;
            sceneDirty = true;
            if (persist)
                persistSessionNow();
            refreshUnsaved();
            notify("Loaded tank: " + tk.name);
            return true;
        };
        auto reseedHabitat = [&](uint32_t newSeed, bool persist) {
            sim.reset(newSeed);
            syncAudio();
            state.selected = -1;
            state.activeTankId = "default";
            syncSelectedGroup();
            sceneDirty = true;
            if (persist)
                persistSessionNow();
            refreshUnsaved();
            notify("A new habitat is waking.");
        };
        auto openWaterPoint = [&](std::optional<V2> normPos) -> V2 {
            if (normPos)
                return {clamp(normPos->x) * sim.width, clamp(normPos->y) * worldH};
            uint32_t r = freshBehaviorSeed();
            for (int attempt = 0; attempt < 24; attempt++) {
                r = hash(r + uint32_t(attempt) * 2654435761u);
                float u = 0.14f + 0.72f * (float(r & 0xFFFFu) / 65535.f);
                float v = 0.18f + 0.56f * (float((r >> 16) & 0xFFFFu) / 65535.f);
                V2 p{u * sim.width, v * worldH};
                V2 normal{};
                if (sim.clearance(p, normal) > 60.f)
                    return p;
            }
            return {sim.width * .5f, worldH * .4f};
        };
        UiAction activeSlider = UiAction::None;
        int activeSliderIndex = 0;
        float scrollGrab = 0.f;
        int cyclePressSlot = -1;
        int cyclePressBiome = -1;
        V2 cyclePressPos{};
        auto cancelCycleDrag = [&] {
            cyclePressSlot = -1;
            cyclePressBiome = -1;
            state.cycleDragSlot = -1;
            state.cycleDropSlot = -1;
        };
        auto closePopovers = [&] {
            state.biomeMenu = -1;
            state.paletteMenu = -1;
            state.themeMenu = -1;
        };
        auto startPaletteNameEdit = [&] {
            if (!state.paletteNameEditing) {
                state.paletteNameEditing = true;
                state.paletteCaretTime = 0.f;
                if (!nativeSurfaceMode)
                    SDL_StartTextInput();
            }
        };
        auto stopPaletteNameEdit = [&] {
            if (state.paletteNameEditing) {
                state.paletteNameEditing = false;
                if (!nativeSurfaceMode)
                    SDL_StopTextInput();
            }
        };
        auto syncPaletteDraftPreview = [&] {
            if (state.paletteEditor && (state.paletteDirty || state.paletteDraftIsNew))
                setPalettePreviewOverride(state.palette, &state.paletteDraft);
            else
                setPalettePreviewOverride(-1, nullptr);
            sceneDirty = true;
        };
        auto loadPaletteIntoEditor = [&](int idx) {
            stopPaletteNameEdit();
            int count = std::max(1, paletteCount());
            state.palette = ((idx % count) + count) % count;
            state.paletteDraft = copyPaletteData(state.palette);
            state.paletteDraftIsNew = false;
            state.paletteDirty = false;
            setPalettePreviewOverride(-1, nullptr);
            sceneDirty = true;
            refreshUnsaved();
        };
        auto ensureEditablePaletteDraft = [&] {
            if (isBuiltinPalette(state.palette) && !state.paletteDraftIsNew) {
                state.paletteDraft.id.clear();
                if (state.paletteDraft.name.size() < 22)
                    state.paletteDraft.name += " Copy";
                state.paletteDraftIsNew = true;
                state.paletteDirty = true;
            }
        };
        auto closePaletteEditor = [&] {
            stopPaletteNameEdit();
            state.paletteEditor = false;
            state.paletteDirty = false;
            state.paletteDraftIsNew = false;
            setPalettePreviewOverride(-1, nullptr);
            activeSlider = UiAction::None;
            sceneDirty = true;
        };
        auto closeOpenModal = [&]() -> bool {
            if (state.paletteEditor) {
                closePaletteEditor();
                return true;
            }
            if (state.customizer) {
                state.customizer = false;
                closePopovers();
                activeSlider = UiAction::None;
                return true;
            }
            if (state.acoustics) {
                state.acoustics = false;
                closePopovers();
                activeSlider = UiAction::None;
                if (sessionDirty)
                    persistSessionNow();
                return true;
            }
            if (state.graphics) {
                state.graphics = false;
                return true;
            }
            if (state.cyclePanel) {
                state.cyclePanel = false;
                cancelCycleDrag();
                return true;
            }
            if (state.help) {
                state.help = false;
                return true;
            }
            return false;
        };
        auto isSlider = [](UiAction a) {
            return a == UiAction::SetSoundVolume || a == UiAction::SetGroupCount ||
                   a == UiAction::SetGroupSize || a == UiAction::VoyageShotLength ||
                   a == UiAction::WreckSharkCount || a == UiAction::WreckSharkSize ||
                   a == UiAction::WreckFishCount || a == UiAction::WreckFishSize ||
                   a == UiAction::PaletteEditorHue || a == UiAction::PaletteEditorSat ||
                   a == UiAction::PaletteEditorLight;
        };
        auto applyHit = [&](UiHit h) {
            auto &mixes = state.soundMixes;
            auto rows = soundRows(mixes.theme);
            switch (h.action) {
            case UiAction::NextPalette:
            case UiAction::PreviousPalette: {
                state.paletteMenu = -1;
                if (state.paletteEditor)
                    loadPaletteIntoEditor(state.palette + (h.action == UiAction::NextPalette ? 1 : -1));
                else
                    setPalette(state.palette + (h.action == UiAction::NextPalette ? 1 : -1));
                break;
            }
            case UiAction::NextBiome:
            case UiAction::PreviousBiome: {
                state.biomeMenu = -1;
                if (state.paletteEditor)
                    closePaletteEditor();
                switchBiome(state.cycle.stepOrder(state.biome, h.action == UiAction::NextBiome ? 1 : -1), true);
                break;
            }
            case UiAction::ToggleBiomeMenu: {
                bool inStudio = h.index != 0;
                if (state.biomeMenu >= 0 && state.biomeMenuInStudio == inStudio) {
                    state.biomeMenu = -1;
                } else {
                    if (!inStudio)
                        closeOpenModal();
                    state.paletteMenu = -1;
                    state.themeMenu = -1;
                    state.biomeMenuInStudio = inStudio;
                    state.biomeMenu = state.cycle.orderPosition(state.biome);
                }
                break;
            }
            case UiAction::SelectBiome: {
                state.biomeMenu = -1;
                if (h.index >= 0 && h.index < int(biomes.size()))
                    switchBiome(h.index, true);
                break;
            }
            case UiAction::TogglePaletteMenu: {
                bool inStudio = h.index != 0;
                if (state.paletteMenu >= 0 && state.paletteMenuInStudio == inStudio) {
                    state.paletteMenu = -1;
                } else {
                    if (!inStudio)
                        closeOpenModal();
                    state.biomeMenu = -1;
                    state.themeMenu = -1;
                    state.paletteMenuInStudio = inStudio;
                    state.paletteMenu = std::clamp(state.palette, 0, std::max(0, paletteCount() - 1));
                }
                break;
            }
            case UiAction::SelectPalette: {
                state.paletteMenu = -1;
                if (h.index >= 0 && h.index < paletteCount())
                    setPalette(h.index);
                break;
            }
            case UiAction::OpenPaletteEditor: {
                closePopovers();
                closeOpenModal();
                state.paletteEditor = true;
                visible = true;
                loadPaletteIntoEditor(state.palette);
                break;
            }
            case UiAction::ClosePaletteEditor: {
                closePaletteEditor();
                break;
            }
            case UiAction::PaletteEditorPrev:
            case UiAction::PaletteEditorNext: {
                loadPaletteIntoEditor(state.palette + (h.action == UiAction::PaletteEditorNext ? 1 : -1));
                break;
            }
            case UiAction::PaletteEditorNew: {
                stopPaletteNameEdit();
                state.paletteDraft = copyPaletteData(state.palette);
                state.paletteDraft.id.clear();
                state.paletteDraft.name = "Custom " + std::to_string(customPalettes().size() + 1);
                state.paletteDraftIsNew = true;
                state.paletteDirty = true;
                syncPaletteDraftPreview();
                notify("Editing new palette draft.");
                break;
            }
            case UiAction::PaletteEditorEditName: {
                ensureEditablePaletteDraft();
                startPaletteNameEdit();
                syncPaletteDraftPreview();
                break;
            }
            case UiAction::PaletteEditorSelectRole: {
                stopPaletteNameEdit();
                state.paletteEditRole = std::clamp(h.index, 0, paletteRoleCount - 1);
                break;
            }
            case UiAction::PaletteEditorHue:
            case UiAction::PaletteEditorSat:
            case UiAction::PaletteEditorLight: {
                stopPaletteNameEdit();
                ensureEditablePaletteDraft();
                Hsl cur = paletteRoleToSliders(state.paletteDraft, state.paletteEditRole);
                if (h.action == UiAction::PaletteEditorHue)
                    cur.h = clamp(h.value);
                else if (h.action == UiAction::PaletteEditorSat)
                    cur.s = clamp(h.value);
                else
                    cur.l = clamp(h.value);
                applyPaletteRoleSliders(state.paletteDraft, state.paletteEditRole, cur);
                state.paletteDirty = true;
                syncPaletteDraftPreview();
                break;
            }
            case UiAction::PaletteEditorHarmonize: {
                stopPaletteNameEdit();
                ensureEditablePaletteDraft();
                harmonizePalette(state.paletteDraft);
                state.paletteDirty = true;
                syncPaletteDraftPreview();
                notify("Harmonized flora, water, accent & nutrients.");
                break;
            }
            case UiAction::PaletteEditorRandomize: {
                stopPaletteNameEdit();
                ensureEditablePaletteDraft();
                randomizePalette(state.paletteDraft, freshBehaviorSeed());
                state.paletteDirty = true;
                syncPaletteDraftPreview();
                notify("Generated harmonious palette.");
                break;
            }
            case UiAction::PaletteEditorSave:
            case UiAction::PaletteEditorSaveNew: {
                stopPaletteNameEdit();
                bool forceNew = (h.action == UiAction::PaletteEditorSaveNew) || state.paletteDraftIsNew ||
                                isBuiltinPalette(state.palette) || state.paletteDraft.id.empty();
                auto saved = saveUserPalette(state.paletteDraft, forceNew);
                if (saved) {
                    loadUserPalettesIntoRegistry();
                    int idx = findPaletteByKey(saved->id);
                    if (idx >= 0)
                        state.palette = idx;
                    state.paletteDraft = *saved;
                    state.paletteDraftIsNew = false;
                    state.paletteDirty = false;
                    setPalettePreviewOverride(-1, nullptr);
                    sceneDirty = true;
                    refreshUnsaved();
                    notify((forceNew ? "Saved new palette: " : "Saved palette: ") + saved->name);
                } else {
                    notify("Could not write palette file to config directory.");
                }
                break;
            }
            case UiAction::PaletteEditorDelete: {
                stopPaletteNameEdit();
                if (!state.paletteDraftIsNew && !isBuiltinPalette(state.palette) &&
                    !state.paletteDraft.id.empty()) {
                    std::string delName = state.paletteDraft.name;
                    if (deleteUserPalette(state.paletteDraft.id)) {
                        loadUserPalettesIntoRegistry();
                        int nextIdx = std::clamp(state.palette - 1, 0, std::max(0, paletteCount() - 1));
                        loadPaletteIntoEditor(nextIdx);
                        notify("Deleted palette: " + delName);
                    }
                }
                break;
            }
            case UiAction::PaletteEditorRevert: {
                loadPaletteIntoEditor(state.palette);
                notify("Reverted unsaved palette changes.");
                break;
            }
            case UiAction::ToggleSound:
                state.soundEnabled = !state.soundEnabled;
                syncAudio();
                persistSessionNow();
                notify(state.soundEnabled ? "Soundscape enabled." : "Soundscape muted.");
                break;
            case UiAction::SetSoundVolume:
                state.soundVolume = clamp(h.value);
                syncAudio();
                markSessionDirty();
                break;
            case UiAction::ToggleThemeMenu:
                state.themeMenu = state.themeMenu < 0 ? int(mixes.theme) : -1;
                break;
            case UiAction::SetSoundTheme:
                state.themeMenu = -1;
                mixes.theme = SoundTheme(h.index);
                persistSoundSettings(true, false);
                syncAudio();
                refreshUnsaved();
                break;
            case UiAction::ToggleSoundClass: {
                if (size_t(h.index) < rows.size()) {
                    auto bit = 1u << h.index;
                    mixes.active()[state.biome].toggleBit(bit, defaultSoundMask(state.biome, mixes.theme));
                    syncAudio();
                    refreshUnsaved();
                    bool nowOn = (mixes.mask(state.biome) & bit) != 0;
                    notify(std::string(rows[h.index].name) + (nowOn ? " enabled." : " disabled."));
                }
                break;
            }
            case UiAction::PreviewSoundClass: {
                if (size_t(h.index) < rows.size()) {
                    if (!state.soundEnabled) {
                        notify("Master audio is muted. Enable SOUND ON to preview.");
                    } else if (state.paused) {
                        notify("Resume simulation to audition sounds.");
                    } else if (auto *eng = audio.engine()) {
                        if (mixes.theme == SoundTheme::Synthesizer)
                            eng->previewPatch(SynthPatch(h.index));
                        else if (mixes.theme == SoundTheme::Sakura)
                            eng->previewSakura(SakuraVoice(h.index));
                        else
                            eng->previewClass(SoundClass(h.index));
                        notify("Previewing " + std::string(rows[h.index].name) + "...");
                    }
                }
                break;
            }
            case UiAction::UseBiomeMix:
                mixes.active()[state.biome] = {};
                syncAudio();
                refreshUnsaved();
                notify("Restored the default sounds for this biome.");
                break;
            case UiAction::EnableAllSoundClasses:
                mixes.active()[state.biome] = {allSounds(mixes.theme), 0};
                syncAudio();
                refreshUnsaved();
                notify("All soundscape classes enabled.");
                break;
            case UiAction::Customize:
                closePopovers();
                cancelCycleDrag();
                if (state.paletteEditor)
                    closePaletteEditor();
                state.customizer = !state.customizer;
                if (state.customizer) {
                    state.acoustics = false;
                    state.graphics = false;
                    state.cyclePanel = false;
                    state.help = false;
                    visible = true;
                    state.savedTanks = listSavedTanks(configDirectory(), state.biome);
                    syncSelectedGroup();
                    refreshUnsaved();
                }
                break;
            case UiAction::CloseCustomize:
                closePopovers();
                state.customizer = false;
                activeSlider = UiAction::None;
                break;
            case UiAction::Acoustics:
                closePopovers();
                cancelCycleDrag();
                if (state.paletteEditor)
                    closePaletteEditor();
                state.acoustics = !state.acoustics;
                if (state.acoustics) {
                    state.customizer = false;
                    state.graphics = false;
                    state.cyclePanel = false;
                    state.help = false;
                    visible = true;
                }
                break;
            case UiAction::CloseAcoustics:
                closePopovers();
                state.acoustics = false;
                activeSlider = UiAction::None;
                if (sessionDirty)
                    persistSessionNow();
                break;
            case UiAction::Graphics:
                closePopovers();
                cancelCycleDrag();
                if (state.paletteEditor)
                    closePaletteEditor();
                state.graphics = !state.graphics;
                if (state.graphics) {
                    state.customizer = false;
                    state.acoustics = false;
                    state.cyclePanel = false;
                    state.help = false;
                    visible = true;
                }
                break;
            case UiAction::CloseGraphics:
                state.graphics = false;
                break;
            case UiAction::SettingsTabPerformance:
                state.graphicsTab = 0;
                break;
            case UiAction::SettingsTabInterface:
                state.graphicsTab = 1;
                break;
            case UiAction::SetClockMode: {
                bool wantSystem = h.index != 0;
                if (state.systemClock != wantSystem) {
                    state.systemClock = wantSystem;
                    persistSessionNow();
                }
                notify(state.systemClock ? "Clock: local system time." : "Clock: simulation timer.");
                break;
            }
            case UiAction::SetKeepClockHidden:
                state.keepClockHidden = h.index != 0;
                persistSessionNow();
                notify(state.keepClockHidden ? "Clock will stay visible when HUD is hidden."
                                             : "Clock will hide with the interface.");
                break;
            case UiAction::SetKeepTitleHidden:
                state.keepTitleHidden = h.index != 0;
                persistSessionNow();
                notify(state.keepTitleHidden ? "Title will stay visible when HUD is hidden."
                                             : "Title will hide with the interface.");
                break;
            case UiAction::Cycle:
                closePopovers();
                cancelCycleDrag();
                if (state.paletteEditor)
                    closePaletteEditor();
                state.cyclePanel = !state.cyclePanel;
                if (state.cyclePanel) {
                    state.customizer = false;
                    state.acoustics = false;
                    state.graphics = false;
                    state.help = false;
                    visible = true;
                }
                break;
            case UiAction::CloseCycle:
                cancelCycleDrag();
                state.cyclePanel = false;
                break;
            case UiAction::CloseHelp:
                state.help = false;
                break;
            case UiAction::ResetCycleOrder:
                if (state.cycle.hasCustomOrder()) {
                    state.cycle.resetOrder();
                    persistSessionNow();
                    notify("Biome order reset to default.");
                }
                break;
            case UiAction::ToggleCycle:
                state.cycle.enabled = !state.cycle.enabled;
                cycleElapsed = 0.f;
                persistSessionNow();
                if (!state.cycle.enabled)
                    notify("Biome cycle disabled.");
                else if (state.cycle.enabledCount() == 0)
                    notify("Biome cycle enabled. Select biomes to rotate.");
                else
                    notify("Biome cycle enabled (" + formatCycleDuration(state.cycle.intervalSeconds) + ").");
                break;
            case UiAction::SetCycleInterval:
                state.cycle.intervalSeconds =
                    std::clamp(h.index, minCycleIntervalSeconds, maxCycleIntervalSeconds);
                cycleElapsed = 0.f;
                persistSessionNow();
                notify("Cycle interval: " + formatCycleDuration(state.cycle.intervalSeconds));
                break;
            case UiAction::CycleIntervalStep:
                state.cycle.intervalSeconds = stepCycleInterval(state.cycle.intervalSeconds, h.index);
                cycleElapsed = 0.f;
                persistSessionNow();
                notify("Cycle interval: " + formatCycleDuration(state.cycle.intervalSeconds));
                break;
            case UiAction::ToggleCycleBiome:
                if (h.index >= 0 && h.index < int(biomes.size())) {
                    uint32_t bit = 1u << h.index;
                    state.cycle.biomeMask ^= bit;
                    persistSessionNow();
                    bool on = (state.cycle.biomeMask & bit) != 0;
                    notify(std::string(biomes[size_t(h.index)].name) +
                           (on ? " added to cycle." : " removed from cycle."));
                }
                break;
            case UiAction::CycleAllBiomes:
                state.cycle.biomeMask = allBiomesMask;
                persistSessionNow();
                notify("All biomes enabled in cycle.");
                break;
            case UiAction::CycleNoBiomes:
                state.cycle.biomeMask = 0;
                persistSessionNow();
                notify("All biomes removed from cycle.");
                break;
            case UiAction::CycleNow:
                if (int next = state.cycle.nextBiome(state.biome); next >= 0 && next != state.biome) {
                    switchBiome(next, true);
                    notify("Cycle: " + std::string(biomes[size_t(state.biome)].name));
                }
                break;
            case UiAction::SetQuality: {
                state.gfx.quality = h.index < 0 ? -1 : std::clamp(h.index, 0, 2);
                resolvedGfx = resolveGraphics(state.gfx, state.recommendedQuality);
                configureField(sim, renderer, options, resolvedGfx.quality);
                saveGraphicsConfig(state.gfx);
                notify(std::string("Graphics quality: ") +
                       (state.gfx.quality < 0 ? "Auto (" : "") + qNames[size_t(resolvedGfx.quality)] +
                       (state.gfx.quality < 0 ? ")" : ""));
                break;
            }
            case UiAction::SetSmokeLighting: {
                state.gfx.smokeLighting = std::clamp(h.index, -1, 1);
                resolvedGfx = resolveGraphics(state.gfx, state.recommendedQuality);
                saveGraphicsConfig(state.gfx);
                notify(std::string("Smoke & lighting: ") + (resolvedGfx.lowSmokeLighting ? "Low" : "High"));
                break;
            }
            case UiAction::SetMsaa: {
                state.gfx.msaa = h.index < 0 ? -1 : (h.index >= 4 ? 4 : h.index >= 2 ? 2 : 1);
                resolvedGfx = resolveGraphics(state.gfx, state.recommendedQuality);
                saveGraphicsConfig(state.gfx);
                std::string lbl = resolvedGfx.msaa <= 1 ? "Off" : (std::to_string(resolvedGfx.msaa) + "x");
                notify(std::string("3D MSAA: ") + (state.gfx.msaa < 0 ? "Auto (" + lbl + ")" : lbl));
                break;
            }
            case UiAction::SetRenderScale: {
                state.gfx.renderScalePct = h.index <= 0 ? 0 : std::clamp(h.index, 50, 100);
                resolvedGfx = resolveGraphics(state.gfx, state.recommendedQuality);
                saveGraphicsConfig(state.gfx);
                notify("Render scale: " + std::to_string(resolvedGfx.renderScalePct) + "%");
                break;
            }
            case UiAction::SetBloomMode: {
                state.gfx.bloom = h.index != 0;
                resolvedGfx = resolveGraphics(state.gfx, state.recommendedQuality);
                saveGraphicsConfig(state.gfx);
                notify(resolvedGfx.bloom ? "HDR bloom enabled." : "HDR bloom disabled.");
                break;
            }
            case UiAction::SetFpsLimit: {
                state.gfx.fpsLimit = std::clamp(h.index, 0, 240);
                options.fpsExplicit = false;
                updateRefresh();
                saveGraphicsConfig(state.gfx);
                notify(state.gfx.fpsLimit == 0 ? "Frame limit: Auto (" + std::to_string(targetFps) + " FPS)"
                                               : "Frame limit: " + std::to_string(state.gfx.fpsLimit) + " FPS");
                break;
            }
            case UiAction::SetUiScale: {
                state.gfx.uiScale = clamp(h.index / 100.f, .85f, 1.30f);
                saveGraphicsConfig(state.gfx);
                notify("Interface scale: " + std::to_string(h.index) + "%");
                break;
            }
            case UiAction::StudioTabGroups:
                state.studioTab = 0;
                break;
            case UiAction::StudioTabTanks:
                state.studioTab = 1;
                state.savedTanks = listSavedTanks(configDirectory(), state.biome);
                refreshUnsaved();
                break;
            case UiAction::TankPagePrev:
                state.tankPage = std::max(0, state.tankPage - 1);
                break;
            case UiAction::TankPageNext: {
                int totalPages = std::max(1, (int(state.savedTanks.size()) + 5) / 6);
                state.tankPage = std::min(totalPages - 1, state.tankPage + 1);
                break;
            }
            case UiAction::LoadTank: {
                loadTankByIndex(h.index, true);
                break;
            }
            case UiAction::SaveTank:
            case UiAction::SaveNewTank: {
                bool forceNew = h.action == UiAction::SaveNewTank;
                std::string targetId = forceNew ? std::string{} : state.activeTankId;
                std::string targetName = forceNew ? std::string{} : activeTankName();
                if (targetId == "default") {
                    targetId.clear();
                    targetName.clear();
                }
                auto saved = saveUserTank(captureCurrent(targetId, targetName), forceNew);
                if (saved) {
                    state.savedTanks = listSavedTanks(configDirectory(), state.biome);
                    state.activeTankId = saved->id;
                    session.soundTheme = saved->soundMixes.theme;
                    for (size_t i = 0; i < state.savedTanks.size(); i++)
                        if (state.savedTanks[i].id == saved->id)
                            state.tankPage = int(i) / 6;
                    persistSessionNow();
                    refreshUnsaved();
                    notify((forceNew ? "Saved new tank: " : "Saved tank: ") + saved->name);
                } else {
                    notify("Could not write tank file to config directory.");
                }
                break;
            }
            case UiAction::DeleteTank: {
                if (h.index < 0 || h.index >= int(state.savedTanks.size()))
                    break;
                const auto tk = state.savedTanks[size_t(h.index)];
                if (tk.builtin)
                    break;
                if (deleteUserTank(tk.id)) {
                    state.savedTanks = listSavedTanks(configDirectory(), state.biome);
                    if (state.activeTankId == tk.id)
                        state.activeTankId = "default";
                    int totalPages = std::max(1, (int(state.savedTanks.size()) + 5) / 6);
                    state.tankPage = std::clamp(state.tankPage, 0, totalPages - 1);
                    persistSessionNow();
                    refreshUnsaved();
                    notify("Deleted tank: " + tk.name);
                }
                break;
            }
            case UiAction::VoyageShotLength: {
                int secs = voyage::minShotSeconds +
                    int(std::lround(clamp(h.value) * (voyage::maxShotSeconds - voyage::minShotSeconds)));
                if (state.biome == shipwreckBiome)
                    sim.wreck.director.tuning.shotSeconds = secs;
                else
                    sim.journey.director.tuning.shotSeconds = secs;
                refreshUnsaved();
                break;
            }
            case UiAction::VoyageViewToggle:
                if (state.biome == shipwreckBiome)
                    sim.wreck.director.tuning.toggleView(voyage::Shot(h.index));
                else
                    sim.journey.director.tuning.toggleView(voyage::Shot(h.index));
                refreshUnsaved();
                break;
            case UiAction::WreckSharkCount: {
                auto pop = sim.wreck.population;
                int nextCount = int(std::lround(clamp(h.value) * float(shipwreck::kMaxSharks)));
                if (nextCount != pop.sharkCount) {
                    pop.sharkCount = nextCount;
                    sim.wreck.applyPopulation(pop);
                    sceneDirty = true;
                    refreshUnsaved();
                }
                break;
            }
            case UiAction::WreckSharkSize: {
                auto pop = sim.wreck.population;
                float nextSize = std::round(mix(0.65f, 1.45f, clamp(h.value)) * 20.f) * .05f;
                if (std::abs(nextSize - pop.sharkSize) > .005f) {
                    pop.sharkSize = nextSize;
                    sim.wreck.applyPopulation(pop);
                    sceneDirty = true;
                    refreshUnsaved();
                }
                break;
            }
            case UiAction::WreckFishCount: {
                auto pop = sim.wreck.population;
                int raw = int(std::lround(clamp(h.value) * float(shipwreck::kMaxFishCount) / 10.f)) * 10;
                int nextCount = std::clamp(raw, 0, shipwreck::kMaxFishCount);
                if (nextCount != pop.fishCount) {
                    pop.fishCount = nextCount;
                    sim.wreck.applyPopulation(pop);
                    sceneDirty = true;
                    refreshUnsaved();
                }
                break;
            }
            case UiAction::WreckFishSize: {
                auto pop = sim.wreck.population;
                float nextSize = std::round(mix(0.70f, 1.50f, clamp(h.value)) * 20.f) * .05f;
                if (std::abs(nextSize - pop.fishSize) > .005f) {
                    pop.fishSize = nextSize;
                    sim.wreck.applyPopulation(pop);
                    sceneDirty = true;
                    refreshUnsaved();
                }
                break;
            }
            case UiAction::WreckFishMix: {
                auto pop = sim.wreck.population;
                auto nextMix = shipwreck::FishSpeciesMix(std::clamp(h.index, 0, 3));
                if (nextMix != pop.fishMix) {
                    pop.fishMix = nextMix;
                    sim.wreck.applyPopulation(pop);
                    sceneDirty = true;
                    refreshUnsaved();
                }
                break;
            }
            case UiAction::WreckFishBehavior: {
                auto pop = sim.wreck.population;
                auto nextBeh = shipwreck::FishBehavior(std::clamp(h.index, 0, 2));
                if (nextBeh != pop.fishBehavior) {
                    pop.fishBehavior = nextBeh;
                    sim.wreck.applyPopulation(pop);
                    sceneDirty = true;
                    refreshUnsaved();
                }
                break;
            }
            case UiAction::VoyageShot:
                if (state.biome == shipwreckBiome)
                    sim.wreck.select(voyage::Shot(h.index), state.paused);
                else
                    sim.journey.select(voyage::Shot(h.index), state.paused);
                refreshUnsaved();
                break;
            case UiAction::VoyageCinematic:
                if (state.biome == shipwreckBiome)
                    sim.wreck.cinematic(!sim.wreck.director.tuning.autoDirect, state.paused);
                else
                    sim.journey.cinematic(!sim.journey.director.tuning.autoDirect, state.paused);
                refreshUnsaved();
                break;
            case UiAction::ResetBiomeDefaults: {
                if (state.biome == openVoyage) {
                    if (!options.seedExplicit)
                        sim.behaviorSeed = freshBehaviorSeed();
                    sim.journey = voyage::Journey(sim.aiSeed());
                } else if (state.biome == shipwreckBiome) {
                    if (!options.seedExplicit)
                        sim.behaviorSeed = freshBehaviorSeed();
                    sim.wreck = shipwreck::World(sim.aiSeed());
                }
                state.palette = biomes[size_t(state.biome)].defaultPalette;
                state.mode = 0;
                state.currents = false;
                state.soundMixes.banks = {};
                state.activeTankId = "default";
                state.selected = -1;
                state.selectedGroup = 0;
                sim.loadGroups(Simulation::defaultBiomeGroups(state.biome));
                state.savedTanks = listSavedTanks(configDirectory(), state.biome);
                syncSelectedGroup();
                syncAudio();
                sceneDirty = true;
                persistSessionNow();
                refreshUnsaved();
                notify("Restored defaults for " + std::string(biomes[size_t(state.biome)].name) + ".");
                break;
            }
            case UiAction::SelectGroup:
                state.selectedGroup = uint32_t(h.index);
                syncSelectedGroup();
                break;
            case UiAction::GroupPagePrev:
                state.groupPage = std::max(0, state.groupPage - 1);
                break;
            case UiAction::GroupPageNext: {
                int totalPages = std::max(1, (int(sim.groups.size()) + 5) / 6);
                state.groupPage = std::min(totalPages - 1, state.groupPage + 1);
                break;
            }
            case UiAction::AddSpecies: {
                if (h.index < 0 || h.index >= speciesCount)
                    break;
                Species sp = Species(h.index);
                uint32_t newId = sim.addGroup(sp);
                if (newId) {
                    state.selectedGroup = newId;
                    state.groupPage = std::max(0, (int(sim.groups.size()) - 1) / 6);
                    sceneDirty = true;
                    refreshUnsaved();
                    notify("Added " + std::string(speciesSpec(sp).name) + " group.");
                } else {
                    notify("Habitat capacity reached. Remove or trim a group first.");
                }
                break;
            }
            case UiAction::RemoveGroup: {
                uint32_t gid = uint32_t(h.index);
                if (sim.removeGroup(gid)) {
                    state.selected = -1;
                    syncSelectedGroup();
                    sceneDirty = true;
                    refreshUnsaved();
                    notify("Removed species group from habitat.");
                }
                break;
            }
            case UiAction::SetGroupColor:
                sim.updateGroupColor(state.selectedGroup, h.index);
                sceneDirty = true;
                refreshUnsaved();
                break;
            case UiAction::SetGroupCount: {
                uint32_t gid = h.index ? uint32_t(h.index) : state.selectedGroup;
                if (const auto *g = sim.findGroup(gid)) {
                    const auto &spec = speciesSpec(g->species);
                    int nextCount = int(std::round(mix(float(spec.minCount), float(spec.maxCount), clamp(h.value))));
                    if (nextCount != g->count) {
                        sim.updateGroupCount(gid, nextCount);
                        state.selected = -1;
                        sceneDirty = true;
                        refreshUnsaved();
                    }
                }
                break;
            }
            case UiAction::SetGroupSize: {
                uint32_t gid = h.index ? uint32_t(h.index) : state.selectedGroup;
                if (const auto *g = sim.findGroup(gid)) {
                    const auto &spec = speciesSpec(g->species);
                    float nextSize = mix(spec.minSize, spec.maxSize, clamp(h.value));
                    if (std::abs(nextSize - g->sizeGuide) > .005f) {
                        sim.updateGroupSize(gid, nextSize);
                        sceneDirty = true;
                        refreshUnsaved();
                    }
                }
                break;
            }
            case UiAction::SetGroupFishModel:
                sim.updateGroupFishModel(state.selectedGroup, FishModel(h.index));
                sceneDirty = true;
                refreshUnsaved();
                break;
            case UiAction::SetGroupDepth:
                if (size_t(h.index) < depthNames.size()) {
                    sim.updateGroupDepth(state.selectedGroup, DepthPreference(h.index));
                    sceneDirty = true;
                    refreshUnsaved();
                }
                break;
            case UiAction::SetGroupSchooling:
                if (h.index >= 0 && h.index < 4) {
                    sim.updateGroupSchooling(state.selectedGroup, SchoolingProfile(h.index));
                    refreshUnsaved();
                    notify("Schooling profile: " + std::string(schoolingNames[size_t(h.index)]));
                }
                break;
            case UiAction::Beauty:
                state.mode = 0;
                refreshUnsaved();
                break;
            case UiAction::Density:
                state.mode = 1;
                refreshUnsaved();
                break;
            case UiAction::Regulation:
                state.mode = 2;
                refreshUnsaved();
                break;
            case UiAction::Currents:
                state.currents = !state.currents;
                refreshUnsaved();
                break;
            case UiAction::Pause:
                state.paused = !state.paused;
                syncAudio();
                break;
            case UiAction::ToggleClockMode:
                state.systemClock = !state.systemClock;
                persistSessionNow();
                notify(state.systemClock ? "Clock: local system time." : "Clock: simulation timer.");
                break;
            case UiAction::Faster:
                changeSpeed(true);
                break;
            case UiAction::Slower:
                changeSpeed(false);
                break;
            case UiAction::Reset:
                reseedHabitat(sim.seed + 1, true);
                break;
            case UiAction::Hide:
                if (!lockedUiMode)
                    visible = !visible;
                break;
            default:
                break;
            }
        };
        auto action = [&](UiAction a) { applyHit({a, 0, 0}); };
        auto viewModeName = [](int mode) -> const char * {
            return mode == 1 ? "density" : mode == 2 ? "regulation" : "habitat";
        };
        auto biomeJson = [](int idx) {
            const auto &b = biomes[size_t(std::clamp(idx, 0, int(biomes.size()) - 1))];
            return JsonValue::object(
                {{"index", idx}, {"key", std::string(b.key)}, {"name", std::string(b.name)}});
        };
        auto paletteJson = [](int idx) {
            const auto &p = paletteAt(idx);
            return JsonValue::object(
                {{"index", idx}, {"key", std::string(p.key)}, {"name", std::string(p.name)}});
        };
        auto soundState = [&]() {
            return SoundControl{state.soundEnabled && audio.active(), state.soundVolume, state.soundMixes.theme};
        };
        auto statusJson = [&]() {
            auto sound = soundState().json();
            sound.set("available", audio.active());
            return JsonValue::object({
                {"biome", biomeJson(state.biome)},
                {"palette", paletteJson(state.palette)},
                {"paused", state.paused},
                {"speed", double(state.speed)},
                {"view", viewModeName(state.mode)},
                {"currents", state.currents},
                {"uiVisible", visible},
                {"sound", std::move(sound)},
                {"tank", JsonValue::object({{"id", state.activeTankId}, {"name", activeTankName()}})},
                {"seed", double(sim.seed)},
                {"fps", double(state.fps)},
                {"mode", std::string(modeName())},
            });
        };
        auto equalsIgnoreCase = [](std::string_view a, std::string_view b) {
            if (a.size() != b.size())
                return false;
            for (size_t i = 0; i < a.size(); i++)
                if (std::tolower(static_cast<unsigned char>(a[i])) !=
                    std::tolower(static_cast<unsigned char>(b[i])))
                    return false;
            return true;
        };
        auto readPersist = [&](const JsonValue &params) -> bool {
            if (const auto *p = params.find("persist"); p && p->isBool())
                return p->asBool();
            return true;
        };
        auto dispatchControl = [&](const ControlRequest &req) {
            const auto &cmd = req.cmd;
            const auto &p = req.params;
            if (cmd == "hello") {
                JsonValue::Array caps = {"status", "biome", "palette", "tank", "sim", "view", "voyage",
                                         "currents", "ui", "sound", "feed", "tap", "notify", "events"};
                if (options.controlAllowQuit)
                    caps.emplace_back("quit");
                control.reply(req.client, req.id,
                              JsonValue::object({{"app", "digital-fish-tank"},
                                                 {"version", TANK_APP_VERSION},
                                                 {"protocol", 1},
                                                 {"instance", options.instanceName},
                                                 {"mode", std::string(modeName())},
                                                 {"capabilities", JsonValue(std::move(caps))}}));
                return;
            }
            if (cmd == "status") {
                control.reply(req.client, req.id, statusJson());
                return;
            }
            if (cmd == "biome.list") {
                JsonValue::Array list;
                for (size_t i = 0; i < biomes.size(); i++)
                    list.push_back(JsonValue::object({{"index", int(i)},
                                                      {"key", std::string(biomes[i].key)},
                                                      {"name", std::string(biomes[i].name)},
                                                      {"subtitle", std::string(biomes[i].subtitle)}}));
                control.reply(req.client, req.id, JsonValue(std::move(list)));
                return;
            }
            if (cmd == "biome.next" || cmd == "biome.prev") {
                switchBiome(state.cycle.stepOrder(state.biome, cmd == "biome.next" ? 1 : -1), readPersist(p));
                control.reply(req.client, req.id, JsonValue::object({{"biome", biomeJson(state.biome)}}));
                return;
            }
            if (cmd == "biome.set") {
                const auto *target = p.find("biome");
                int idx = -1;
                if (target && target->isNumber()) {
                    double n = target->asNumber();
                    if (std::isfinite(n) && n == std::trunc(n) && n >= 0 && n < double(biomes.size()))
                        idx = int(n);
                } else if (target && target->isString()) {
                    const auto &s = target->asString();
                    if (equalsIgnoreCase(s, "random")) {
                        uint32_t r = freshBehaviorSeed();
                        int n = int(biomes.size());
                        idx = n > 1 ? (state.biome + 1 + int(r % uint32_t(n - 1))) % n : 0;
                    } else {
                        for (size_t i = 0; i < biomes.size(); i++)
                            if (equalsIgnoreCase(s, biomes[i].key) || equalsIgnoreCase(s, biomes[i].name)) {
                                idx = int(i);
                                break;
                            }
                    }
                }
                if (idx < 0) {
                    control.fail(req.client, req.id, "bad_argument", "unknown biome");
                    return;
                }
                switchBiome(idx, readPersist(p));
                control.reply(req.client, req.id, JsonValue::object({{"biome", biomeJson(state.biome)}}));
                return;
            }
            if (cmd == "palette.list") {
                JsonValue::Array list;
                for (int i = 0; i < paletteCount(); i++) {
                    const auto &pal = paletteAt(i);
                    list.push_back(JsonValue::object({{"index", i},
                                                      {"key", std::string(pal.key)},
                                                      {"name", std::string(pal.name)},
                                                      {"builtin", isBuiltinPalette(i)}}));
                }
                control.reply(req.client, req.id, JsonValue(std::move(list)));
                return;
            }
            if (cmd == "palette.next" || cmd == "palette.prev") {
                setPalette(state.palette + (cmd == "palette.next" ? 1 : -1));
                control.reply(req.client, req.id, JsonValue::object({{"palette", paletteJson(state.palette)}}));
                return;
            }
            if (cmd == "palette.set") {
                const auto *target = p.find("palette");
                int idx = -1;
                if (target && target->isNumber()) {
                    double n = target->asNumber();
                    if (std::isfinite(n) && n == std::trunc(n) && n >= 0 && n < double(paletteCount()))
                        idx = int(n);
                } else if (target && target->isString()) {
                    idx = findPaletteByNameOrKey(target->asString());
                }
                if (idx < 0) {
                    control.fail(req.client, req.id, "bad_argument", "unknown palette");
                    return;
                }
                setPalette(idx);
                control.reply(req.client, req.id, JsonValue::object({{"palette", paletteJson(state.palette)}}));
                return;
            }
            if (cmd == "tank.list") {
                state.savedTanks = listSavedTanks(configDirectory(), state.biome);
                JsonValue::Array list;
                for (const auto &tk : state.savedTanks) {
                    int bIdx = std::clamp(tk.biome, 0, int(biomes.size()) - 1);
                    list.push_back(JsonValue::object({{"id", tk.builtin ? std::string("default") : tk.id},
                                                      {"name", tk.name},
                                                      {"builtin", tk.builtin},
                                                      {"biome", std::string(biomes[size_t(bIdx)].key)}}));
                }
                control.reply(req.client, req.id, JsonValue(std::move(list)));
                return;
            }
            if (cmd == "tank.load") {
                const auto *target = p.find("tank");
                if (!target || !target->isString() || target->asString().empty()) {
                    control.fail(req.client, req.id, "bad_argument", "'tank' must be a tank id or name");
                    return;
                }
                state.savedTanks = listSavedTanks(configDirectory(), state.biome);
                int idx = -1;
                for (size_t i = 0; i < state.savedTanks.size(); i++) {
                    const auto &tk = state.savedTanks[i];
                    std::string id = tk.builtin ? "default" : tk.id;
                    if (equalsIgnoreCase(target->asString(), id) ||
                        equalsIgnoreCase(target->asString(), tk.name)) {
                        idx = int(i);
                        break;
                    }
                }
                if (idx < 0) {
                    control.fail(req.client, req.id, "bad_argument", "unknown tank '" + target->asString() + "'");
                    return;
                }
                loadTankByIndex(idx, readPersist(p));
                control.reply(req.client, req.id,
                              JsonValue::object({{"tank", JsonValue::object({{"id", state.activeTankId},
                                                                             {"name", activeTankName()}})},
                                                 {"biome", biomeJson(state.biome)}}));
                return;
            }
            if (cmd == "sim.pause" || cmd == "sim.resume" || cmd == "sim.toggle") {
                state.paused = cmd == "sim.pause" ? true : cmd == "sim.resume" ? false : !state.paused;
                syncAudio();
                control.reply(req.client, req.id, JsonValue::object({{"paused", state.paused}}));
                return;
            }
            if (cmd == "sim.speed") {
                const auto *val = p.find("value");
                if (val && val->isString() && (val->asString() == "faster" || val->asString() == "slower")) {
                    changeSpeed(val->asString() == "faster");
                } else if (val && val->isNumber() && std::isfinite(val->asNumber())) {
                    double sp = val->asNumber();
                    if (sp < 0.25 || sp > 4.0) {
                        control.fail(req.client, req.id, "bad_argument", "speed must be between 0.25 and 4");
                        return;
                    }
                    state.speed = float(sp);
                } else {
                    control.fail(req.client, req.id, "bad_argument", "expected numeric speed or 'faster'/'slower'");
                    return;
                }
                control.reply(req.client, req.id, JsonValue::object({{"speed", double(state.speed)}}));
                return;
            }
            if (cmd == "sim.reseed") {
                uint32_t nextSeed = sim.seed + 1;
                if (const auto *s = p.find("seed")) {
                    if (!s->isNumber() || !std::isfinite(s->asNumber()) || s->asNumber() < 0) {
                        control.fail(req.client, req.id, "bad_argument", "seed must be a non-negative integer");
                        return;
                    }
                    nextSeed = uint32_t(s->asNumber());
                }
                reseedHabitat(nextSeed, readPersist(p));
                control.reply(req.client, req.id, JsonValue::object({{"seed", double(sim.seed)}}));
                return;
            }
            if (cmd == "view.set") {
                const auto *m = p.find("mode");
                if (!m || !m->isString()) {
                    control.fail(req.client, req.id, "bad_argument", "mode must be habitat, density, or regulation");
                    return;
                }
                if (m->asString() == "habitat")
                    state.mode = 0;
                else if (m->asString() == "density")
                    state.mode = 1;
                else if (m->asString() == "regulation")
                    state.mode = 2;
                else {
                    control.fail(req.client, req.id, "bad_argument", "mode must be habitat, density, or regulation");
                    return;
                }
                refreshUnsaved();
                control.reply(req.client, req.id, JsonValue::object({{"view", viewModeName(state.mode)}}));
                return;
            }
            if (cmd == "currents.set") {
                bool next = state.currents;
                if (!parseBoolOrToggle(p.find("on"), state.currents, next)) {
                    control.fail(req.client, req.id, "bad_argument", "'on' must be boolean or 'toggle'");
                    return;
                }
                state.currents = next;
                refreshUnsaved();
                control.reply(req.client, req.id, JsonValue::object({{"currents", state.currents}}));
                return;
            }
            if (cmd == "ui.set") {
                if (lockedUiMode) {
                    control.fail(req.client, req.id, "unavailable", "UI is disabled in this display mode");
                    return;
                }
                bool next = visible;
                if (!parseBoolOrToggle(p.find("visible"), visible, next)) {
                    control.fail(req.client, req.id, "bad_argument", "'visible' must be boolean or 'toggle'");
                    return;
                }
                visible = next;
                if (!visible)
                    activeSlider = UiAction::None;
                control.reply(req.client, req.id, JsonValue::object({{"uiVisible", visible}}));
                return;
            }
            if (cmd == "sound.set") {
                auto next = soundState();
                std::string error;
                if (!next.update(p, error)) {
                    control.fail(req.client, req.id, "bad_argument", error);
                    return;
                }
                bool master = p.find("enabled") || p.find("volume");
                if (master && !audio.active()) {
                    control.fail(req.client, req.id, "unavailable", "audio output is not active");
                    return;
                }
                if (master) {
                    state.soundEnabled = next.enabled;
                    state.soundVolume = next.volume;
                }
                if (state.soundMixes.theme != next.theme) {
                    state.soundMixes.theme = next.theme;
                    refreshUnsaved();
                }
                syncAudio();
                if (readPersist(p))
                    persistSoundSettings(p.find("theme") != nullptr, master);
                control.reply(req.client, req.id, next.json());
                return;
            }
            if (cmd == "voyage.shot" || cmd == "voyage.cinematic") {
                if (!isDirected3dBiome(state.biome)) {
                    control.fail(req.client, req.id, "bad_argument", "select open_voyage or shipwreck first");
                    return;
                }
                bool wreckMode = state.biome == shipwreckBiome;
                auto &autoDir = wreckMode ? sim.wreck.director.tuning.autoDirect : sim.journey.director.tuning.autoDirect;
                if (cmd == "voyage.shot") {
                    auto name = p.find("name"), cut = p.find("cut");
                    auto shot = name && name->isString() ? voyage::parseShot(name->asString()) : std::nullopt;
                    if (!shot || (cut && !cut->isBool())) {
                        control.fail(req.client, req.id, "bad_argument", "expected shot name and optional boolean cut");
                        return;
                    }
                    bool doCut = state.paused || (cut && cut->asBool());
                    if (wreckMode) sim.wreck.select(*shot, doCut);
                    else sim.journey.select(*shot, doCut);
                } else {
                    bool next;
                    if (!parseBoolOrToggle(p.find("on"), autoDir, next)) {
                        control.fail(req.client, req.id, "bad_argument", "expected on, off or toggle");
                        return;
                    }
                    if (wreckMode) sim.wreck.cinematic(next, state.paused);
                    else sim.journey.cinematic(next, state.paused);
                }
                refreshUnsaved();
                voyage::Shot cur = wreckMode ? sim.wreck.director.current() : sim.journey.director.current();
                control.reply(req.client, req.id, JsonValue::object({
                    {"shot", std::string(voyage::shotName(cur))},
                    {"cinematic", autoDir}}));
                return;
            }
            if (cmd == "feed" || cmd == "tap") {
                if (isDirected3dBiome(state.biome)) {
                    control.fail(req.client, req.id, "bad_argument", "3D directed biomes have no feeding or glass taps");
                    return;
                }
                std::optional<V2> normPos;
                const auto *xv = p.find("x");
                const auto *yv = p.find("y");
                if (xv || yv) {
                    if (!xv || !yv || !xv->isNumber() || !yv->isNumber() || !std::isfinite(xv->asNumber()) ||
                        !std::isfinite(yv->asNumber()) || xv->asNumber() < 0.0 || xv->asNumber() > 1.0 ||
                        yv->asNumber() < 0.0 || yv->asNumber() > 1.0) {
                        control.fail(req.client, req.id, "bad_argument", "'x' and 'y' must be numbers in [0, 1]");
                        return;
                    }
                    normPos = V2{float(xv->asNumber()), float(yv->asNumber())};
                }
                V2 wp = openWaterPoint(normPos);
                float pan = sim.width > 0 ? clamp(wp.x / sim.width) * 2.f - 1.f : 0.f;
                if (cmd == "feed") {
                    sim.releaseNutrients(wp);
                    if (auto *eng = audio.engine())
                        eng->trigger(SoundCue::FeedDrop, pan, .9f, 1.f);
                } else {
                    sim.tapGlass(wp);
                    if (auto *eng = audio.engine())
                        eng->trigger(SoundCue::GlassTap, pan, .95f, 1.f);
                }
                sceneDirty = true;
                control.reply(req.client, req.id,
                              JsonValue::object({{"x", double(wp.x / std::max(1.f, sim.width))},
                                                 {"y", double(wp.y / worldH)}}));
                return;
            }
            if (cmd == "notify") {
                const auto *txt = p.find("text");
                if (!txt || !txt->isString() || txt->asString().empty()) {
                    control.fail(req.client, req.id, "bad_argument", "'text' must be a non-empty string");
                    return;
                }
                std::string msg = txt->asString();
                if (msg.size() > 120)
                    msg.resize(120);
                notify(std::move(msg));
                control.reply(req.client, req.id, JsonValue::object({{"shown", visible}}));
                return;
            }
            if (cmd == "events.subscribe") {
                std::vector<std::string> topics;
                if (const auto *t = p.find("topics")) {
                    if (!t->isArray()) {
                        control.fail(req.client, req.id, "bad_argument", "'topics' must be an array of strings");
                        return;
                    }
                    for (const auto &item : t->asArray()) {
                        if (!item.isString()) {
                            control.fail(req.client, req.id, "bad_argument", "'topics' entries must be strings");
                            return;
                        }
                        topics.push_back(item.asString());
                    }
                }
                control.subscribe(req.client, topics);
                control.reply(req.client, req.id, JsonValue::object({{"subscribed", true}}));
                return;
            }
            if (cmd == "quit") {
                if (!options.controlAllowQuit) {
                    control.fail(req.client, req.id, "forbidden",
                                 "remote quit is disabled (start with --control-allow-quit)");
                    return;
                }
                running = false;
                control.reply(req.client, req.id, JsonValue::object({{"quitting", true}}));
                return;
            }
            control.fail(req.client, req.id, "unknown_command", "unknown command '" + cmd + "'");
        };
        struct ObservableState {
            int biome = -1, palette = -1, mode = -1;
            bool paused = false, currents = false, uiVisible = false;
            SoundControl sound{};
            float speed = 1.f;
            std::string tankId;
        };
        auto captureObservable = [&]() {
            return ObservableState{state.biome, state.palette, state.mode, state.paused, state.currents,
                                   visible, soundState(), state.speed, state.activeTankId};
        };
        ObservableState lastObserved = captureObservable();
        auto broadcastStateDiffs = [&] {
            if (!control.running())
                return;
            auto cur = captureObservable();
            bool any = false;
            if (cur.biome != lastObserved.biome) {
                control.broadcast("biome", JsonValue::object({{"biome", biomeJson(cur.biome)}}));
                any = true;
            }
            if (cur.palette != lastObserved.palette) {
                control.broadcast("palette", JsonValue::object({{"palette", paletteJson(cur.palette)}}));
                any = true;
            }
            if (cur.paused != lastObserved.paused) {
                control.broadcast("paused", JsonValue::object({{"paused", cur.paused}}));
                any = true;
            }
            if (std::abs(cur.speed - lastObserved.speed) > 1e-4f) {
                control.broadcast("speed", JsonValue::object({{"speed", double(cur.speed)}}));
                any = true;
            }
            if (cur.mode != lastObserved.mode) {
                control.broadcast("view", JsonValue::object({{"view", viewModeName(cur.mode)}}));
                any = true;
            }
            if (cur.currents != lastObserved.currents) {
                control.broadcast("currents", JsonValue::object({{"currents", cur.currents}}));
                any = true;
            }
            if (cur.uiVisible != lastObserved.uiVisible) {
                control.broadcast("ui", JsonValue::object({{"uiVisible", cur.uiVisible}}));
                any = true;
            }
            if (cur.sound.enabled != lastObserved.sound.enabled || cur.sound.theme != lastObserved.sound.theme ||
                std::abs(cur.sound.volume - lastObserved.sound.volume) > 1e-3f) {
                control.broadcast("sound", cur.sound.json());
                any = true;
            }
            if (cur.tankId != lastObserved.tankId) {
                control.broadcast("tank", JsonValue::object({{"id", cur.tankId}, {"name", activeTankName()}}));
                any = true;
            }
            if (any)
                control.flush();
            lastObserved = std::move(cur);
        };
        std::vector<ControlRequest> controlRequests;
        std::vector<AudioDiagEvent> audioDiagEvents;
        auto lastAudioSummary = std::chrono::steady_clock::now();
        auto flushAudioDiagnostics = [&](bool forceSummary) {
            if (!options.audioDebug || !audio.active())
                return;
            audioDiagEvents.clear();
            audio.drainDiagnostics(audioDiagEvents);
            for (const auto &ev : audioDiagEvents) {
                std::ostringstream oss;
                oss << std::fixed << std::setprecision(2);
                switch (ev.kind) {
                case AudioDiagKind::Underrun:
                    oss << "UNDERRUN got=" << ev.u0 << "/" << ev.u1 << " cb_gap=" << ev.a
                        << "ms last_render=" << int(ev.b) << "us last_prod_gap=" << ev.c << "ms "
                        << audioContextTag();
                    break;
                case AudioDiagKind::CallbackJitter:
                    oss << "CB_JITTER gap=" << ev.a << "ms expected=" << ev.b << "ms cb=" << int(ev.c)
                        << "us ring=" << ev.u0 << "->" << ev.u1 << "/" << audio.ringCapacityFrames() << " "
                        << audioContextTag();
                    break;
                case AudioDiagKind::CallbackSlow:
                    oss << "CB_SLOW cb=" << int(ev.a) << "us gap=" << ev.b << "ms frames=" << ev.u0
                        << " ring_before=" << ev.u1;
                    break;
                case AudioDiagKind::RenderSlow:
                    oss << "RENDER_SLOW render=" << int(ev.a) << "us budget=" << ev.b << "ms ring=" << ev.u0
                        << "/" << ev.u1 << " " << audioContextTag();
                    break;
                case AudioDiagKind::ProducerStall:
                    oss << "PRODUCER_STALL wakeup_gap=" << ev.a << "ms poll=" << int(ev.b)
                        << "ms ring=" << ev.u0 << "/" << ev.u1;
                    break;
                case AudioDiagKind::PcmDiscontinuity:
                    oss << "PCM_STEP delta=" << std::setprecision(3) << ev.a << " peak=" << ev.b
                        << " render=" << int(ev.c) << "us ring=" << ev.u0 << " " << audioContextTag();
                    break;
                case AudioDiagKind::PcmNonFinite:
                    oss << "PCM_NONFINITE count=" << ev.u0 << "/" << ev.u1 << " peak=" << std::setprecision(3)
                        << ev.a << " " << audioContextTag();
                    break;
                }
                audioLogTagged(ev.timeSec, oss.str());
            }
            auto nowDiag = std::chrono::steady_clock::now();
            if (forceSummary || nowDiag - lastAudioSummary >= std::chrono::seconds(5)) {
                lastAudioSummary = nowDiag;
                auto s = audio.takeDiagSummary();
                double sec = std::chrono::duration<double>(nowDiag - audioDiagEpoch).count();
                std::ostringstream oss;
                oss << "SUMMARY cb=" << s.cbCount << " gap=" << std::fixed << std::setprecision(1) << s.cbGapAvgMs
                    << "ms(" << s.cbGapMinMs << ".." << s.cbGapMaxMs << "/exp=" << s.cbExpectedMs
                    << ") cb_max=" << s.cbMaxUs << "us ring_min=" << s.ringMinFrames << "/" << s.ringCapFrames
                    << " underruns=" << s.underruns << " total_underruns=" << audio.underruns()
                    << " | prod=" << s.prodChunks << " render=" << int(s.renderAvgUs) << "us(max=" << s.renderMaxUs
                    << "us) pgap_max=" << s.prodGapMaxMs << "ms | peak=" << std::setprecision(3) << s.pcmPeak
                    << " step_max=" << s.pcmMaxDelta;
                if (s.nonFiniteSamples > 0)
                    oss << " nonfinite=" << s.nonFiniteSamples;
                if (s.droppedEvents > 0)
                    oss << " dropped_events=" << s.droppedEvents;
                oss << " " << audioContextTag();
                audioLogTagged(sec, oss.str());
            }
        };
        while (running && !stopRequested) {
            auto now = std::chrono::steady_clock::now();
            float rawElapsed = std::chrono::duration<float>(now - previous).count();
            float elapsed = std::min(.1f, rawElapsed);
            previous = now;
            if (options.audioDebug && audio.active() && rawElapsed > .10f && frames > 2) {
                double sec = std::chrono::duration<double>(now - audioDiagEpoch).count();
                std::ostringstream oss;
                oss << "FRAME_STALL dt=" << std::fixed << std::setprecision(1) << (rawElapsed * 1000.f)
                    << "ms ring=" << audio.ringAvailableFrames() << "/" << audio.ringCapacityFrames();
                audioLogTagged(sec, oss.str());
            }
            if (options.root)
                desktop.update();
            if (waylandLayerMode) {
                if (!waylandDesktop.dispatch())
                    break;
                updateRefresh();
            }
            if (options.hasWindowId) {
                if (!x11Embedded.dispatch())
                    break;
            }
            if (syncHabitat()) {
                renderer.resize();
                sceneDirty = true;
            }
            if (control.running()) {
                controlRequests.clear();
                control.poll(controlRequests);
                for (const auto &req : controlRequests)
                    dispatchControl(req);
                control.flush();
            }
            if (!running)
                break;
            int logicalW, logicalH;
            if (nativeSurfaceMode) {
                logicalW = camera.width;
                logicalH = camera.height;
            } else {
                SDL_GetWindowSize(window.get(), &logicalW, &logicalH);
            }
            float dpi = logicalW > 0 ? float(camera.width) / logicalW : 1;
            SDL_Event e;
            while (!nativeSurfaceMode && SDL_PollEvent(&e)) {
                if (e.type == SDL_QUIT)
                    running = false;
                if (!options.noAudio && e.type == SDL_AUDIODEVICEREMOVED && !e.adevice.iscapture &&
                    audio.active() && e.adevice.which == audio.device()) {
                    reconnectAudio("DEVICE_REMOVED_RECONNECT");
                    continue;
                }
                if (!options.noAudio && e.type == SDL_AUDIODEVICEADDED && !e.adevice.iscapture &&
                    !audio.active() && !audio.connecting()) {
                    reconnectAudio("DEVICE_ADDED_RECONNECT");
                    continue;
                }
                if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_DISPLAY_CHANGED)
                    updateRefresh();
                if (e.type == SDL_WINDOWEVENT && (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
                                                  e.window.event == SDL_WINDOWEVENT_RESTORED))
                    renderer.resize();
                if (e.type == SDL_WINDOWEVENT &&
                    (e.window.event == SDL_WINDOWEVENT_MOVED || e.window.event == SDL_WINDOWEVENT_RESIZED ||
                     e.window.event == SDL_WINDOWEVENT_RESTORED))
                    captureNormalWindow();
                if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                    panning = sim.journey.dragging = sim.wreck.dragging = false;
                    activeSlider = UiAction::None;
                    cancelCycleDrag();
                    stopPaletteNameEdit();
                    state.pointerValid = false;
                    updatePointerCursor(false);
                }
                if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_LEAVE) {
                    state.pointerValid = false;
                    updatePointerCursor(false);
                }
                if (options.exitOnInput) {
                    if (now >= inputReadyAt) {
                        if (e.type == SDL_KEYDOWN || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEWHEEL) {
                            running = false;
                            break;
                        }
                        if (e.type == SDL_MOUSEMOTION) {
                            V2 cur{float(e.motion.x), float(e.motion.y)};
                            if (!hasMotionOrigin) {
                                motionOrigin = cur;
                                hasMotionOrigin = true;
                            } else if (length(cur - motionOrigin) > 16.f) {
                                running = false;
                                break;
                            }
                        }
                    }
                    continue;
                }
                if (e.type == SDL_MOUSEMOTION &&
                    (e.motion.x != lastCursorX || e.motion.y != lastCursorY || e.motion.xrel != 0 ||
                     e.motion.yrel != 0)) {
                    lastCursorX = e.motion.x;
                    lastCursorY = e.motion.y;
                    lastPointerMove = now;
                    setCursorHidden(false);
                }
                if (e.type == SDL_MOUSEMOTION) {
                    state.pointerX = e.motion.x * dpi;
                    state.pointerY = e.motion.y * dpi;
                    state.pointerValid = true;
                } else if (e.type == SDL_MOUSEBUTTONDOWN) {
                    state.pointerX = e.button.x * dpi;
                    state.pointerY = e.button.y * dpi;
                    state.pointerValid = true;
                }
                if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_ENTER) {
                    if (!desktopMode && window)
                        SDL_GetMouseState(&lastCursorX, &lastCursorY);
                    lastPointerMove = now;
                    setCursorHidden(false);
                }
                if (visible && state.biomeMenu >= 0) {
                    if (e.type == SDL_MOUSEBUTTONDOWN) {
                        auto hit = ui.hit(e.button.x * dpi, e.button.y * dpi);
                        if (e.button.button != SDL_BUTTON_LEFT ||
                            (hit.action != UiAction::SelectBiome && hit.action != UiAction::ToggleBiomeMenu)) {
                            state.biomeMenu = -1;
                            continue;
                        }
                    } else if (e.type == SDL_MOUSEMOTION) {
                        auto hit = ui.hit(e.motion.x * dpi, e.motion.y * dpi);
                        if (hit.action == UiAction::SelectBiome)
                            state.biomeMenu = state.cycle.orderPosition(hit.index);
                    } else if (e.type == SDL_MOUSEWHEEL) {
                        continue;
                    } else if (e.type == SDL_KEYDOWN) {
                        auto key = e.key.keysym.sym;
                        if (key == SDLK_UP || key == SDLK_DOWN) {
                            int count = int(biomes.size());
                            state.biomeMenu = (state.biomeMenu + (key == SDLK_UP ? -1 : 1) + count) % count;
                            continue;
                        }
                        if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
                            int slot = std::clamp(state.biomeMenu, 0, int(biomes.size()) - 1);
                            applyHit({UiAction::SelectBiome, state.cycle.order[size_t(slot)]});
                            continue;
                        }
                        state.biomeMenu = -1;
                        if (key == SDLK_ESCAPE)
                            continue;
                    }
                }
                if (visible && state.paletteEditor && state.paletteNameEditing) {
                    if (e.type == SDL_TEXTINPUT) {
                        for (const char *ch = e.text.text; *ch; ++ch) {
                            unsigned char u = static_cast<unsigned char>(*ch);
                            if (u >= 32 && u <= 126 && state.paletteDraft.name.size() < 28) {
                                state.paletteDraft.name.push_back(char(u));
                                state.paletteDirty = true;
                                state.paletteCaretTime = 0.f;
                            }
                        }
                        syncPaletteDraftPreview();
                        continue;
                    }
                    if (e.type == SDL_KEYDOWN) {
                        auto key = e.key.keysym.sym;
                        if (key == SDLK_BACKSPACE) {
                            if (!state.paletteDraft.name.empty()) {
                                state.paletteDraft.name.pop_back();
                                state.paletteDirty = true;
                                state.paletteCaretTime = 0.f;
                                syncPaletteDraftPreview();
                            }
                            continue;
                        }
                        if (key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_ESCAPE) {
                            stopPaletteNameEdit();
                            continue;
                        }
                        continue; // Block single-key app shortcuts while typing a palette name.
                    }
                    if (e.type == SDL_MOUSEBUTTONDOWN) {
                        auto hit = ui.hit(e.button.x * dpi, e.button.y * dpi);
                        if (hit.action != UiAction::PaletteEditorEditName)
                            stopPaletteNameEdit();
                    }
                }
                if (visible && state.paletteMenu >= 0) {
                    if (e.type == SDL_MOUSEBUTTONDOWN) {
                        auto hit = ui.hit(e.button.x * dpi, e.button.y * dpi);
                        if (e.button.button != SDL_BUTTON_LEFT ||
                            (hit.action != UiAction::SelectPalette &&
                             hit.action != UiAction::TogglePaletteMenu &&
                             hit.action != UiAction::OpenPaletteEditor)) {
                            state.paletteMenu = -1;
                            continue;
                        }
                    } else if (e.type == SDL_MOUSEMOTION) {
                        auto hit = ui.hit(e.motion.x * dpi, e.motion.y * dpi);
                        if (hit.action == UiAction::SelectPalette)
                            state.paletteMenu = std::clamp(hit.index, 0, std::max(0, paletteCount() - 1));
                    } else if (e.type == SDL_MOUSEWHEEL) {
                        float scroll =
                            e.wheel.preciseY * (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1 : 1);
                        ui.scrollPalettes(-scroll);
                        continue;
                    } else if (e.type == SDL_KEYDOWN) {
                        auto key = e.key.keysym.sym;
                        if (key == SDLK_UP || key == SDLK_DOWN) {
                            int count = std::max(1, paletteCount());
                            state.paletteMenu =
                                (state.paletteMenu + (key == SDLK_UP ? -1 : 1) + count) % count;
                            continue;
                        }
                        if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
                            applyHit({UiAction::SelectPalette,
                                      std::clamp(state.paletteMenu, 0, std::max(0, paletteCount() - 1))});
                            continue;
                        }
                        state.paletteMenu = -1;
                        if (key == SDLK_ESCAPE)
                            continue;
                    }
                }
                if (visible && state.acoustics && state.themeMenu >= 0) {
                    if (e.type == SDL_MOUSEBUTTONDOWN) {
                        auto hit = ui.hit(e.button.x * dpi, e.button.y * dpi);
                        if (e.button.button != SDL_BUTTON_LEFT || (hit.action != UiAction::SetSoundTheme &&
                                                                   hit.action != UiAction::ToggleThemeMenu)) {
                            state.themeMenu = -1;
                            continue; // Dismissing the list must not feed the fish or toggle another control.
                        }
                    } else if (e.type == SDL_MOUSEMOTION) {
                        auto hit = ui.hit(e.motion.x * dpi, e.motion.y * dpi);
                        if (hit.action == UiAction::SetSoundTheme)
                            state.themeMenu = hit.index;
                    } else if (e.type == SDL_MOUSEWHEEL) {
                        continue;
                    } else if (e.type == SDL_KEYDOWN) {
                        auto key = e.key.keysym.sym;
                        if (key == SDLK_UP || key == SDLK_DOWN) {
                            int count = int(soundThemes.size());
                            state.themeMenu = (state.themeMenu + (key == SDLK_UP ? -1 : 1) + count) % count;
                            continue;
                        }
                        if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
                            applyHit({UiAction::SetSoundTheme, state.themeMenu});
                            continue;
                        }
                        state.themeMenu = -1;
                        if (key == SDLK_ESCAPE)
                            continue;
                    }
                }
                if (e.type == SDL_KEYDOWN && !e.key.repeat)
                    switch (e.key.keysym.sym) {
                    case SDLK_RETURN:
                    case SDLK_KP_ENTER:
                        if (visible && state.acoustics)
                            action(UiAction::ToggleThemeMenu);
                        break;
                    case SDLK_PAGEUP:
                    case SDLK_PAGEDOWN:
                        if (visible && state.acoustics)
                            ui.pageSounds(e.key.keysym.sym == SDLK_PAGEUP ? -1 : 1);
                        break;
                    case SDLK_ESCAPE:
                        if (closeOpenModal()) {
                        } else if (state.selected >= 0)
                            state.selected = -1;
                        else
                            running = false;
                        break;
                    case SDLK_SPACE:
                        // Leave modified Space combinations to desktop shortcuts.
                        if (!(e.key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)))
                            action(UiAction::Pause);
                        break;
                    case SDLK_1:
                        action(UiAction::Beauty);
                        break;
                    case SDLK_2:
                        action(UiAction::Density);
                        break;
                    case SDLK_3:
                        action(UiAction::Regulation);
                        break;
                    case SDLK_p:
                        action((e.key.keysym.mod & KMOD_SHIFT) ? UiAction::PreviousPalette
                                                               : UiAction::NextPalette);
                        break;
                    case SDLK_c:
                        action(isDirected3dBiome(state.biome) ? UiAction::VoyageCinematic : UiAction::Currents);
                        break;
                    case SDLK_k:
                        action(UiAction::Customize);
                        break;
                    case SDLK_a:
                        action(UiAction::Acoustics);
                        break;
                    case SDLK_m:
                        action(UiAction::ToggleSound);
                        break;
                    case SDLK_t:
                        action(UiAction::Cycle);
                        break;
                    case SDLK_r:
                        action(UiAction::Reset);
                        break;
                    case SDLK_TAB:
                        if (!lockedUiMode) {
                            visible = !visible;
                            if (!visible) {
                                closePopovers();
                                cancelCycleDrag();
                                if (state.paletteEditor)
                                    closePaletteEditor();
                                activeSlider = UiAction::None;
                            }
                        }
                        break;
                    case SDLK_h:
                        closePopovers();
                        cancelCycleDrag();
                        if (state.paletteEditor)
                            closePaletteEditor();
                        state.help = !state.help;
                        if (state.help) {
                            state.customizer = false;
                            state.acoustics = false;
                            state.graphics = false;
                            state.cyclePanel = false;
                        }
                        visible = true;
                        break;
                    case SDLK_b:
                        action((e.key.keysym.mod & KMOD_SHIFT) ? UiAction::PreviousBiome
                                                               : UiAction::NextBiome);
                        break;
                    case SDLK_l:
                        applyHit({UiAction::SetBloomMode, !state.gfx.bloom, 0});
                        break;
                    case SDLK_EQUALS:
                    case SDLK_PLUS:
                    case SDLK_KP_PLUS:
                        changeSpeed(true);
                        break;
                    case SDLK_MINUS:
                    case SDLK_KP_MINUS:
                        changeSpeed(false);
                        break;
                    case SDLK_F9:
                        // Unlisted development shortcut. Leave the normal controls and UI untouched.
                        if ((e.key.keysym.mod & KMOD_SHIFT) && sim.triggerEasterEgg())
                            sceneDirty = true;
                        break;
                    case SDLK_F11: {
                        if (desktopMode)
                            break;
                        bool wantFullscreen = !isWindowFullscreen();
                        if (wantFullscreen)
                            captureNormalWindow();
                        if (SDL_SetWindowFullscreen(window.get(),
                                                    wantFullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0) != 0)
                            notify(SDL_GetError());
                        renderer.resize();
                        break;
                    }
                    default:
                        break;
                    }
                if (e.type == SDL_MOUSEMOTION) {
                    lastPointer = pointer;
                    pointer = {e.motion.x * dpi, e.motion.y * dpi};
                    if (cyclePressSlot >= 0 && visible && state.cyclePanel) {
                        if (state.cycleDragSlot < 0 && length(pointer - cyclePressPos) >= 6.f * dpi) {
                            state.cycleDragSlot = cyclePressSlot;
                            state.cycleDropSlot = cyclePressSlot;
                        }
                        if (state.cycleDragSlot >= 0) {
                            int drop = ui.cycleDropSlotAt(pointer.x, pointer.y);
                            if (drop >= 0)
                                state.cycleDropSlot = drop;
                        }
                    } else if (activeSlider == UiAction::ScrollSounds && visible && state.acoustics) {
                        ui.dragSoundScroll(pointer.y, scrollGrab);
                    } else if (activeSlider != UiAction::None && visible) {
                        float val = 0;
                        if (ui.sliderValue(activeSlider, pointer.x, val))
                            applyHit({activeSlider, activeSliderIndex, val});
                    } else if (panning && state.biome == openVoyage) {
                        sim.journey.dragging = true;
                        sim.journey.orbit = clamp(sim.journey.orbit + (lastPointer.x-pointer.x)*.007f, -pi, pi);
                    } else if (panning && state.biome == shipwreckBiome) {
                        sim.wreck.dragging = true;
                        sim.wreck.orbit = clamp(sim.wreck.orbit + (lastPointer.x-pointer.x)*.007f, -pi, pi);
                    } else if (panning)
                        camera.centre += (lastPointer - pointer) / camera.scale();
                }
                if (e.type == SDL_MOUSEBUTTONDOWN) {
                    pointer = {e.button.x * dpi, e.button.y * dpi};
                    if (e.button.button == SDL_BUTTON_RIGHT) {
                        if (!visible || !ui.consumesPointer(pointer.x, pointer.y)) {
                            if (visible && closeOpenModal())
                                continue;
                            if (isDirected3dBiome(state.biome)) {
                                action(UiAction::VoyageCinematic);
                                continue;
                            }
                            sim.tapGlass(camera.world(pointer));
                            if (auto *eng = audio.engine()) {
                                float pan = camera.width > 0 ? (pointer.x / camera.width) * 2.f - 1.f : 0.f;
                                eng->trigger(SoundCue::GlassTap, pan, .95f, 1.f);
                            }
                            sceneDirty = true;
                        }
                    }
                    if (e.button.button == SDL_BUTTON_MIDDLE) {
                        if (!visible || !ui.consumesPointer(pointer.x, pointer.y))
                            panning = true;
                    }
                    if (e.button.button == SDL_BUTTON_LEFT) {
                        UiHit h = visible ? ui.hit(pointer.x, pointer.y) : UiHit{};
                        if (h.action == UiAction::ScrollSounds) {
                            activeSlider = h.action;
                            scrollGrab = h.value;
                            ui.dragSoundScroll(pointer.y, scrollGrab);
                        } else if (h.action == UiAction::ToggleCycleBiome && visible && state.cyclePanel) {
                            int slot = ui.cycleSlotAt(pointer.x, pointer.y);
                            if (slot >= 0) {
                                cyclePressSlot = slot;
                                cyclePressBiome = h.index;
                                cyclePressPos = pointer;
                            } else {
                                applyHit(h);
                            }
                        } else if (h.action != UiAction::None) {
                            if (isSlider(h.action)) {
                                activeSlider = h.action;
                                activeSliderIndex = h.index;
                            }
                            applyHit(h);
                        } else if (visible && ui.consumesPointer(pointer.x, pointer.y)) {
                            // Consume clicks on panel background without disturbing the habitat.
                        } else if (visible && closeOpenModal()) {
                            // Clicking outside an open modal dismisses it without disturbing the habitat.
                        } else if (state.biome == openVoyage) {
                            int next = (int(sim.journey.director.current()) + 1) % int(voyage::Shot::Count);
                            sim.journey.select(voyage::Shot(next), state.paused);
                            refreshUnsaved();
                        } else if (state.biome == shipwreckBiome) {
                            int next = (int(sim.wreck.director.current()) + 1) % int(voyage::Shot::Count);
                            sim.wreck.select(voyage::Shot(next), state.paused);
                            refreshUnsaved();
                        } else {
                            int nearest = -1;
                            float best = 30 * 30.f * dpi * dpi;
                            float bestDepth = -1.f;
                            V2 worldPointer = camera.world(pointer);
                            float iceDepth = sim.biome == 1 ? sim.iceOcclusionDepth(worldPointer) : -1.f;
                            WhaleBoneHit boneHit =
                                sim.biome == 6 ? whaleBoneAt(worldPointer, sim.width) : WhaleBoneHit{};
                            float boneDepth = boneHit.occlusionDepth();
                            for (size_t i = 0; i < sim.creatures.size(); i++) {
                                auto &c = sim.creatures[i];
                                if (c.cooldown > 0)
                                    continue;
                                if (c.depth < iceDepth)
                                    continue;
                                if (sim.biome == 6 && c.species != Species::Eel) {
                                    if (c.species == Species::Squid || c.species == Species::Shrimp) {
                                        float z = whaleZ(c.depth) + (c.species == Species::Shrimp &&
                                                                             c.bonePatch >= 0 && !c.swimming
                                                                         ? 3.f
                                                                         : 0.f);
                                        if ((boneHit.front() && z < boneHit.frontZ) ||
                                            (boneHit.rear() && z < boneHit.rearZ))
                                            continue;
                                    } else if (c.depth < boneDepth) {
                                        continue;
                                    }
                                }
                                // Do not select an elusive deep octopus hidden behind solid foreground cavern rock.
                                if (sim.biome == 3 && c.species == Species::Octopus && c.depth < .46f &&
                                    sim.grottoSDF(c.p) < 0.f)
                                    continue;
                                float d2 = 1e9f;
                                if (c.species == Species::Eel) {
                                    auto spine = sim.eelSpine(c);
                                    for (size_t k = 0; k < spine.size(); ++k) {
                                        if (sim.biome == 6) {
                                            float z = c.eelZ[k];
                                            if ((boneHit.front() && z < boneHit.frontZ) ||
                                                (boneHit.rear() && z < boneHit.rearZ))
                                                continue;
                                        }
                                        V2 offset = camera.screen(spine[k]) - pointer;
                                        d2 = std::min(d2, dot(offset, offset));
                                    }
                                } else {
                                    V2 d = camera.screen(c.p) - pointer;
                                    d2 = dot(d, d);
                                }
                                bool overlapPreferFront = nearest >= 0 && d2 < 144.f * dpi * dpi &&
                                                          best < 144.f * dpi * dpi && c.depth > bestDepth + .12f;
                                if (d2 < best || overlapPreferFront) {
                                    best = std::min(best, d2);
                                    bestDepth = c.depth;
                                    nearest = int(i);
                                }
                            }
                            state.selected = nearest;
                            if (nearest < 0) {
                                sim.releaseNutrients(camera.world(pointer));
                                if (auto *eng = audio.engine()) {
                                    float pan = camera.width > 0 ? (pointer.x / camera.width) * 2.f - 1.f : 0.f;
                                    eng->trigger(SoundCue::FeedDrop, pan, .9f, 1.f);
                                }
                                sceneDirty = true;
                                notify("Feeding bloom released. Nearby fish are coming.");
                            }
                        }
                    }
                }
                if (e.type == SDL_MOUSEBUTTONUP) {
                    if (e.button.button == SDL_BUTTON_MIDDLE)
                        panning = sim.journey.dragging = sim.wreck.dragging = false;
                    if (e.button.button == SDL_BUTTON_LEFT) {
                        if (cyclePressSlot >= 0) {
                            if (state.cycleDragSlot >= 0 && state.cyclePanel) {
                                int from = state.cycleDragSlot;
                                int to = std::clamp(state.cycleDropSlot, 0, int(biomes.size()) - 1);
                                if (to != from && from < int(biomes.size())) {
                                    int movedBiome = state.cycle.order[size_t(from)];
                                    state.cycle.moveOrder(from, to);
                                    persistSessionNow();
                                    notify("Moved " + std::string(biomes[size_t(movedBiome)].name) + " to #" +
                                           std::to_string(to + 1) + ".");
                                }
                            } else if (state.cyclePanel) {
                                applyHit({UiAction::ToggleCycleBiome, cyclePressBiome, 0});
                            }
                            cancelCycleDrag();
                        }
                        activeSlider = UiAction::None;
                    }
                }
                if (e.type == SDL_MOUSEWHEEL) {
                    float scroll = e.wheel.preciseY * (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1 : 1);
                    if (visible && (state.customizer || state.acoustics) && ui.consumesPointer(pointer.x, pointer.y)) {
                        if (state.acoustics)
                            ui.scrollSounds(-scroll);
                        else if (state.customizer) {
                            if (state.studioTab == 0)
                                action(scroll > 0 ? UiAction::GroupPagePrev : UiAction::GroupPageNext);
                            else
                                action(scroll > 0 ? UiAction::TankPagePrev : UiAction::TankPageNext);
                        }
                    } else if (state.biome == openVoyage) {
                        auto &j = sim.journey;
                        j.distance = clamp(j.distance * std::pow(1.12f,-scroll),.72f,1.65f);
                    } else if (state.biome == shipwreckBiome) {
                        auto &w = sim.wreck;
                        w.distance = clamp(w.distance * std::pow(1.12f,-scroll),.55f,1.75f);
                    } else {
                        camera.zoomAt(pointer, std::pow(1.12f, scroll));
                    }
                }
            }
            if (!desktopMode && window && !options.exitOnInput) {
                Uint32 wflags = SDL_GetWindowFlags(window.get());
                bool nowFullscreen =
                    (wflags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_FULLSCREEN_DESKTOP)) != 0 &&
                    !(wflags & SDL_WINDOW_MINIMIZED);
                if (!nowFullscreen) {
                    setCursorHidden(false);
                } else {
                    if (!wasFullscreen) {
                        SDL_GetMouseState(&lastCursorX, &lastCursorY);
                        lastPointerMove = now;
                        setCursorHidden(false);
                    } else if (panning || activeSlider != UiAction::None ||
                               SDL_GetMouseState(nullptr, nullptr) != 0) {
                        lastPointerMove = now;
                        setCursorHidden(false);
                    } else if (now - lastPointerMove >= fullscreenCursorIdle) {
                        setCursorHidden(true);
                    }
                }
                wasFullscreen = nowFullscreen;
            }
            if (!options.noAudio) {
                std::string error;
                if (audio.pollConnection(error)) {
                    logAudioOpen(audioOpenReason, audio.active(), error);
                    if (!audio.active() && std::string_view(audioOpenReason) == "OPEN")
                        std::cerr << "Audio unavailable, continuing silently and retrying: " << error << "\n";
                    audioReconnectTimer = 2.f;
                    syncAudio();
                } else if (audio.deviceLost()) {
                    reconnectAudio("DEVICE_LOST_RECONNECT");
                } else if (!audio.active() && !audio.connecting()) {
                    audioReconnectTimer -= elapsed;
                    if (audioReconnectTimer <= 0.f)
                        reconnectAudio("RETRY_RECONNECT");
                }
                flushAudioDiagnostics(false);
            }
            broadcastStateDiffs();
            if (!running)
                break;
            if (syncHabitat()) {
                renderer.resize();
                sceneDirty = true;
            }
            if (camera.width < 1 || camera.height < 1 ||
                (!nativeSurfaceMode && (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_MINIMIZED))) {
                SDL_Delay(40);
                continue;
            }
            camera.clampToHabitat();
            auto simulationStart = std::chrono::steady_clock::now();
            if (!state.paused) {
                accumulator = std::min(accumulator + elapsed * state.speed, .5f);
                while (accumulator >= 1 / 60.f) {
                    std::vector<float> medusaPrev;
                    if (audio.engine()) {
                        medusaPrev.reserve(8);
                        for (const auto &c : sim.creatures)
                            if (c.species == Species::Medusa)
                                medusaPrev.push_back(c.activity);
                    }
                    sim.step(1 / 60.f);
                    if (auto *eng = audio.engine()) {
                        size_t mIdx = 0;
                        float totalFear = 0;
                        int liveCount = 0;
                        for (const auto &c : sim.creatures) {
                            if (c.cooldown <= 0) {
                                totalFear += c.fear;
                                liveCount++;
                            }
                            if (c.species == Species::Medusa) {
                                float prevAct = mIdx < medusaPrev.size() ? medusaPrev[mIdx] : 1.f;
                                mIdx++;
                                if (c.cooldown <= 0 && prevAct <= .72f && c.activity > .72f) {
                                    V2 scr = camera.screen(c.p);
                                    float pan = camera.width > 0 ? (scr.x / camera.width) * 2.f - 1.f : 0.f;
                                    eng->trigger(SoundCue::MedusaGong, pan, .85f, creatureScale(c));
                                }
                            }
                        }
                        for (const auto &fish : sim.sardines)
                            totalFear += fish.alarm;
                        liveCount += int(sim.sardines.size());
                        float calm = liveCount > 0 ? clamp(1.f - (totalFear / liveCount) * 3.f) : 1.f;
                        eng->setEnvironment(sim.currentStrength, calm, state.biome, sim.stats.schoolRush);
                    }
                    accumulator -= 1 / 60.f;
                }
            }
            auto geometryStart = std::chrono::steady_clock::now();
            simulationMs +=
                std::chrono::duration<double, std::milli>(geometryStart - simulationStart).count();
            if (state.paletteNameEditing)
                state.paletteCaretTime += elapsed;
            noticeTime -= elapsed;
            if (noticeTime <= 0) {
                state.notice.clear();
                state.noticeAlpha = 0.f;
            } else {
                state.noticeAlpha = clamp(noticeTime / .7f);
            }
            if (sessionDirty) {
                sessionSaveTimer -= elapsed;
                if (sessionSaveTimer <= 0)
                    persistSessionNow();
            }
            {
                int nextCycleBiome = state.cycle.nextBiome(state.biome);
                bool canCycle = state.cycle.enabled && nextCycleBiome >= 0 && nextCycleBiome != state.biome;
                if (canCycle && !state.paused) {
                    cycleElapsed += elapsed;
                    if (cycleElapsed >= float(state.cycle.intervalSeconds)) {
                        cycleElapsed = 0.f;
                        switchBiome(nextCycleBiome, true);
                        notify("Cycle: " + std::string(biomes[size_t(state.biome)].name));
                        nextCycleBiome = state.cycle.nextBiome(state.biome);
                        canCycle =
                            state.cycle.enabled && nextCycleBiome >= 0 && nextCycleBiome != state.biome;
                    }
                } else if (!canCycle) {
                    cycleElapsed = 0.f;
                }
                state.cycleRemaining =
                    canCycle ? std::max(0.f, float(state.cycle.intervalSeconds) - cycleElapsed)
                             : float(state.cycle.intervalSeconds);
            }
            // At high refresh rates sample the motion between fixed 60 Hz physics ticks.
            // The accumulator stays fixed on pause, including during a zoom.
            float tickFraction = sim.time > 0.f ? clamp(accumulator * 60.f) : 1.f;
            float renderTime = std::max(0.f, sim.time + (tickFraction - 1.f) / 60.f);
            bool geometryChanged = sceneDirty || (!state.paused && !isDirected3dBiome(sim.biome)) ||
                                   sim.time != lastSceneTime || sim.seed != lastSeed ||
                                   state.mode != lastMode || state.currents != lastCurrents ||
                                   state.selected != lastSelected || state.palette != lastPalette ||
                                   state.biome != lastBiome || camera.width != lastCamera.width ||
                                   camera.height != lastCamera.height || camera.zoom != lastCamera.zoom ||
                                   camera.centre.x != lastCamera.centre.x ||
                                   camera.centre.y != lastCamera.centre.y;
            if (geometryChanged) {
                scene.build(sim, camera, state.mode, state.currents, state.selected, state.palette, tickFraction);
                sceneDirty = false;
                lastSceneTime = sim.time;
                lastSeed = sim.seed;
                lastMode = state.mode;
                lastPalette = state.palette;
                lastBiome = state.biome;
                lastCurrents = state.currents;
                lastSelected = state.selected;
                lastCamera = camera;
            }
            if (visible || state.keepClockHidden || state.keepTitleHidden)
                ui.build(sim, camera, state, visible);
            else
                ui.mesh.vertices.clear();
            bool wantHand = visible && state.pointerValid &&
                            (activeSlider != UiAction::None || state.cycleDragSlot >= 0 ||
                             ui.wantsHandCursor(state.pointerX, state.pointerY));
            updatePointerCursor(wantHand);
            auto submitStart = std::chrono::steady_clock::now();
            geometryMs += std::chrono::duration<double, std::milli>(submitStart - geometryStart).count();
            // Construct only the active view. A default World would spawn an
            // entire shark and reef fish population on every desktop frame.
            std::optional<voyage::Journey> displayJourney;
            std::optional<shipwreck::World> displayWreck;
            if (sim.biome == openVoyage)
                displayJourney.emplace(sim.journey.interpolated(tickFraction));
            else if (sim.biome == shipwreckBiome)
                displayWreck.emplace(sim.wreck.interpolated(tickFraction));
            if (renderer.draw(scene.mesh, ui.mesh,
                              makeRenderSettings(camera, renderTime, resolvedGfx.bloom, geometryChanged,
                                                 state.palette, state.paused, resolvedGfx.quality,
                                                 resolvedGfx.renderScale, resolvedGfx.lowSmokeLighting,
                                                 tickFraction, displayJourney ? &*displayJourney : nullptr,
                                                 displayWreck ? &*displayWreck : nullptr,
                                                 resolvedGfx.msaa))) {
                frames++;
                fpsFrames++;
            } else if (geometryChanged) {
                sceneDirty = true;
            }
            submitMs +=
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - submitStart)
                    .count();
            double frameGpu = renderer.gpuMilliseconds();
            gpuMs += frameGpu;
            state.gpuMs = state.gpuMs > 0.01 ? (state.gpuMs * .92 + frameGpu * .08) : frameGpu;
            float fpsElapsed = std::chrono::duration<float>(now - fpsTime).count();
            if (fpsElapsed > 1) {
                state.fps = fpsFrames / fpsElapsed;
                fpsFrames = 0;
                fpsTime = now;
            }
            if (options.frames > 0 && frames >= options.frames)
                running = false;
            if (running && targetFps > 0)
                std::this_thread::sleep_until(now +
                                              std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                                  std::chrono::duration<double>(1. / targetFps)));
        }
        flushAudioDiagnostics(true);
        control.stop();
        bool windowChanged = false;
        if (manageWindowPlacement && !options.noPersist && !explicitWindowSize && options.frames == 0 && window) {
            captureNormalWindow();
            Uint32 wflags = SDL_GetWindowFlags(window.get());
            if (!(wflags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_MINIMIZED)))
                trackedWindow.maximized = (wflags & SDL_WINDOW_MAXIMIZED) != 0;
            if (trackedWindow.hasSize() && trackedWindow != session.window) {
                session.window = trackedWindow;
                windowChanged = true;
            }
        }
        if (sessionDirty)
            persistSessionNow();
        else if (windowChanged)
            saveSessionConfig(session);
        if (options.profile && frames) {
            double wall =
                       std::chrono::duration<double>(std::chrono::steady_clock::now() - profileStart).count(),
                   cpu = double(std::clock() - cpuStart) / CLOCKS_PER_SEC;
            std::cout << "PROFILE frames=" << frames << " sim_ms=" << simulationMs / frames
                      << " geometry_ms=" << geometryMs / frames << " submit_ms=" << submitMs / frames
                      << " gpu_ms=" << gpuMs / frames << " CPU_percent=" << cpu / wall * 100
                      << " fps=" << frames / wall << "\n";
        }
        report(sim);
        if (renderer.validationErrors())
            return 2;
    } catch (const std::exception &e) {
        std::cerr << "Digital Fish Tank: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
