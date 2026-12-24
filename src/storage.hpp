#pragma once
#include "audio.hpp"
#include "palette.hpp"
#include "paths.hpp"
#include "simulation.hpp"
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
namespace tank {
// The catalogue owns the defaults. Store a direction for each user choice so
// that a later change to the preset can never invert an existing preference.
struct SoundOverrides {
    uint32_t on{}, off{};
    bool operator==(const SoundOverrides &) const = default;
    bool empty() const { return !(on | off); }
    uint32_t apply(uint32_t defaults) const { return (defaults | on) & ~off; }
    void toggle(SoundClass cls, uint32_t defaults) {
        toggleBit(soundClassBit(cls), defaults);
    }
    void toggleBit(uint32_t bit, uint32_t defaults) {
        bool enable = !(apply(defaults) & bit);
        on &= ~bit;
        off &= ~bit;
        if (enable != bool(defaults & bit))
            (enable ? on : off) |= bit;
    }
};
static_assert(soundBiomeCount == biomes.size());
struct SoundMixes {
    using Bank = std::array<SoundOverrides, biomes.size()>;
    std::array<Bank, soundThemes.size()> banks{};
    SoundTheme theme = SoundTheme::Acoustic;
    auto &bank(SoundTheme selected) { return banks[size_t(selected)]; }
    const auto &bank(SoundTheme selected) const { return banks[size_t(selected)]; }
    auto &active() { return bank(theme); }
    const auto &active() const { return bank(theme); }
    bool operator==(const SoundMixes &) const = default;
    uint32_t mask(int biome) const { return mask(biome, theme); }
    uint32_t mask(int biome, SoundTheme selected) const {
        int b = std::clamp(biome, 0, int(biomes.size()) - 1);
        return bank(selected)[b].apply(defaultSoundMask(b, selected));
    }
};
struct TankConfig {
    std::string id;
    std::string name;
    bool builtin = false;
    uint32_t seed = 42;
    int biome = 0;
    int palette = 0;
    int mode = 0;
    bool currents = false;
    bool cinematic = true;
    int shotSeconds = voyage::defaultShotSeconds;
    uint32_t viewMask = voyage::allViews;
    voyage::Shot shot = voyage::Shot::HighChase;
    shipwreck::PopulationConfig wreckPopulation{};
    bool bloom = false;
    bool soundEnabled = true;
    float soundVolume = .65f;
    SoundMixes soundMixes;
    std::vector<CreatureGroup> groups;
};
// Shareable plain-text tank format (key = value + group lines).
std::string serializeTankConfig(const TankConfig &cfg);
std::optional<TankConfig> parseTankConfig(const std::string &text);
TankConfig defaultTankConfig(uint32_t seed = 42, int biome = 0);
TankConfig captureTankConfig(const Simulation &sim, const std::string &name, int biome, int palette, int mode,
                             bool currents, bool bloom, bool soundEnabled, float soundVolume,
                             const std::string &id = {}, const SoundMixes &soundMixes = {});
void applyTankConfig(Simulation &sim, const TankConfig &cfg);
// Lists the built-in default tank for currentBiome followed by all user-saved tanks in <baseDir>/tanks/.
std::vector<TankConfig> listSavedTanks(const std::filesystem::path &baseDir = configDirectory(),
                                       int currentBiome = 0);
// Compares tank-level settings (biome, palette, view mode, currents, sound mixes, and species groups),
// ignoring runtime group ids, seed, and machine/app preferences (bloom, master mute/volume).
bool hasTankChanges(const TankConfig &current, const TankConfig &baseline);
// Updates an existing user tank (if cfg.id is non-empty and not builtin) or creates a new numbered slot.
std::optional<TankConfig> saveUserTank(TankConfig cfg, bool forceNew = false,
                                       const std::filesystem::path &baseDir = configDirectory());
bool deleteUserTank(const std::string &id, const std::filesystem::path &baseDir = configDirectory());

// Automatic biome cycling preferences persisted in <baseDir>/session.cfg.
inline constexpr uint32_t allBiomesMask = (1u << biomes.size()) - 1u;
inline constexpr int minCycleIntervalSeconds = 15;
inline constexpr int maxCycleIntervalSeconds = 7200;
struct BiomeCycleConfig {
    bool enabled = false;
    int intervalSeconds = 300; // default 5 minutes
    uint32_t biomeMask = allBiomesMask;
    bool operator==(const BiomeCycleConfig &) const = default;
    bool hasBiome(int biome) const {
        return biome >= 0 && biome < int(biomes.size()) && ((biomeMask & (1u << biome)) != 0);
    }
    int enabledCount() const {
        uint32_t m = biomeMask & allBiomesMask;
        int n = 0;
        for (size_t i = 0; i < biomes.size(); ++i)
            if (m & (1u << i))
                ++n;
        return n;
    }
    int nextBiome(int currentBiome) const {
        uint32_t m = biomeMask & allBiomesMask;
        if (!m)
            return -1;
        int count = int(biomes.size());
        int cur = ((currentBiome % count) + count) % count;
        for (int step = 1; step <= count; ++step) {
            int candidate = (cur + step) % count;
            if (m & (1u << candidate))
                return candidate;
        }
        return -1;
    }
};
int stepCycleInterval(int currentSeconds, int direction);
std::string formatCycleDuration(int seconds);

struct DisplayRect {
    int x{}, y{}, width{}, height{};
};
struct WindowPlacement {
    std::optional<int> x{};
    std::optional<int> y{};
    int width{};
    int height{};
    bool maximized = false;
    bool hasSize() const { return width > 0 && height > 0; }
    bool hasPosition() const { return x.has_value() && y.has_value(); }
    bool operator==(const WindowPlacement &) const = default;
};
struct ResolvedWindowPlacement {
    std::optional<int> x{};
    std::optional<int> y{};
    int width{};
    int height{};
    bool maximized = false;
};
ResolvedWindowPlacement resolveWindowPlacement(const WindowPlacement &saved,
                                               const std::vector<DisplayRect> &displays,
                                               int fallbackWidth, int fallbackHeight,
                                               int minWidth = 960, int minHeight = 600,
                                               bool restorePosition = true,
                                               bool restoreSize = true);

// App-level session and master audio preferences persisted in <baseDir>/session.cfg.
// Never stores unsaved biome edits (species, palette, view, currents, or sound-class mixes).
struct SessionConfig {
    int biome = 0;
    std::string activeTankId = "default";
    bool soundEnabled = true;
    float soundVolume = .65f;
    bool systemClock = false;
    // Older sessions defer to the active tank's own theme.
    std::optional<SoundTheme> soundTheme{};
    BiomeCycleConfig cycle{};
    bool keepClockHidden = false;
    bool keepTitleHidden = false;
    WindowPlacement window{};
};
SessionConfig loadSessionConfig(const std::filesystem::path &baseDir = configDirectory());
bool saveSessionConfig(const SessionConfig &cfg, const std::filesystem::path &baseDir = configDirectory());
// Resolves the startup tank: the saved user tank if activeTankId refers to one on disk,
// otherwise the clean built-in default for session.biome.
TankConfig resolveStartupTank(const SessionConfig &session, const std::vector<TankConfig> &savedTanks,
                              uint32_t defaultSeed = 42);

// Machine-local graphics & display preferences persisted in <baseDir>/graphics.cfg.
struct GraphicsConfig {
    int quality = -1;       // -1 = Auto (GPU-detected), 0 = Low, 1 = Medium, 2 = High
    int renderScalePct = 0; // 0 = Auto (from quality), else 50 / 65 / 80 / 100
    bool bloom = false;
    int fpsLimit = 0;       // 0 = Auto (display refresh), else 30 / 60 / 120
    float uiScale = 1.f;    // 0.85..1.30 user multiplier on HUD scale
    int smokeLighting = -1; // -1 = Auto (from quality), 0 = Low, 1 = High
};
struct ResolvedGraphics {
    int quality = 2;       // 0 = Low, 1 = Medium, 2 = High
    int renderScalePct = 100;
    float renderScale = 1.f;
    bool bloom = false;
    bool lowSmokeLighting = false;
};
ResolvedGraphics resolveGraphics(const GraphicsConfig &cfg, int recommendedQuality);
GraphicsConfig loadGraphicsConfig(const std::filesystem::path &baseDir = configDirectory());
bool saveGraphicsConfig(const GraphicsConfig &cfg, const std::filesystem::path &baseDir = configDirectory());
} // namespace tank
