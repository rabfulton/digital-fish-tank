#pragma once
#include "audio.hpp"
#include "palette.hpp"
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
    bool empty() const { return !(on | off); }
    uint32_t apply(uint32_t defaults) const { return (defaults | on) & ~off; }
    void toggle(SoundClass cls, uint32_t defaults) {
        uint32_t bit = soundClassBit(cls);
        bool enable = !(apply(defaults) & bit);
        on &= ~bit;
        off &= ~bit;
        if (enable != bool(defaults & bit))
            (enable ? on : off) |= bit;
    }
};
struct SoundMixes {
    std::array<SoundOverrides, biomes.size()> changes{};
    uint32_t mask(int biome) const {
        int b = std::clamp(biome, 0, int(biomes.size()) - 1);
        return changes[b].apply(defaultSoundMask(b));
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
    bool bloom = true;
    bool soundEnabled = true;
    float soundVolume = .65f;
    SoundMixes soundMixes;
    std::vector<CreatureGroup> groups;
};
// Resolves the Linux XDG config directory:
//   1. $TANK_CONFIG_DIR (when set, e.g. for testing/portable overrides)
//   2. $XDG_CONFIG_HOME/digital-fish-tank (when absolute)
//   3. $HOME/.config/digital-fish-tank
std::filesystem::path configDirectory();
// Shareable plain-text tank format (key = value + group lines).
std::string serializeTankConfig(const TankConfig &cfg);
std::optional<TankConfig> parseTankConfig(const std::string &text);
TankConfig defaultTankConfig(uint32_t seed = 42, int biome = 0);
TankConfig captureTankConfig(const Simulation &sim, const std::string &name, int biome, int palette, int mode,
                             bool currents, bool bloom, bool soundEnabled, float soundVolume,
                             const std::string &id = {}, const SoundMixes &soundMixes = {});
void applyTankConfig(Simulation &sim, const TankConfig &cfg);
// Lists the built-in default tank followed by all user-saved tanks in <baseDir>/tanks/.
std::vector<TankConfig> listSavedTanks(const std::filesystem::path &baseDir = configDirectory());
std::optional<TankConfig> loadLastTank(const std::filesystem::path &baseDir = configDirectory());
bool saveLastTank(const TankConfig &cfg, const std::filesystem::path &baseDir = configDirectory());
// Updates an existing user tank (if cfg.id is non-empty and not builtin) or creates a new numbered slot.
std::optional<TankConfig> saveUserTank(TankConfig cfg, bool forceNew = false,
                                       const std::filesystem::path &baseDir = configDirectory());
bool deleteUserTank(const std::string &id, const std::filesystem::path &baseDir = configDirectory());

// Machine-local graphics & display preferences persisted in <baseDir>/graphics.cfg.
struct GraphicsConfig {
    int quality = -1;       // -1 = Auto (GPU-detected), 0 = Low, 1 = Medium, 2 = High
    int renderScalePct = 0; // 0 = Auto (from quality), else 65 / 80 / 100
    int bloom = -1;         // -1 = Auto (from quality), 0 = Off, 1 = On
    int fpsLimit = 0;       // 0 = Auto (display refresh), else 30 / 60 / 120
    float uiScale = 1.f;    // 0.85..1.30 user multiplier on HUD scale
    int smokeLighting = -1; // -1 = Auto (from quality), 0 = Low, 1 = High
};
struct ResolvedGraphics {
    int quality = 2;       // 0 = Low, 1 = Medium, 2 = High
    int renderScalePct = 100;
    float renderScale = 1.f;
    bool bloom = true;
    bool lowSmokeLighting = false;
};
ResolvedGraphics resolveGraphics(const GraphicsConfig &cfg, int recommendedQuality, bool isIntelGpu = false);
GraphicsConfig loadGraphicsConfig(const std::filesystem::path &baseDir = configDirectory());
bool saveGraphicsConfig(const GraphicsConfig &cfg, const std::filesystem::path &baseDir = configDirectory());
} // namespace tank
