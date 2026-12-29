#include "storage.hpp"
#include <algorithm>
#include <bit>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>
namespace tank {
static std::string trim(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a])))
        a++;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])))
        b--;
    return std::string(s.substr(a, b - a));
}
static std::string lower(std::string s) {
    for (char &ch : s)
        ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}
static std::string sanitizeId(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (char ch : raw) {
        unsigned char u = static_cast<unsigned char>(ch);
        if (std::isalnum(u) || ch == '-' || ch == '_')
            out.push_back(char(std::tolower(u)));
    }
    return out;
}
static std::string sanitizeName(std::string_view raw) {
    std::string out;
    for (char ch : raw)
        if (ch >= 32 && ch <= 126)
            out.push_back(ch);
    out = trim(out);
    if (out.size() > 36)
        out.resize(36);
    return out;
}
static bool writeFileAtomic(const std::filesystem::path &path, const std::string &content) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec)
            return false;
    }
    auto tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out)
            return false;
        out.write(content.data(), std::streamsize(content.size()));
        out.flush();
        if (!out.good())
            return false;
    }
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}
static std::optional<std::string> readFileText(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return std::nullopt;
    std::ostringstream ss;
    ss << in.rdbuf();
    if (!in.good() && !in.eof())
        return std::nullopt;
    return ss.str();
}
TankConfig defaultTankConfig(uint32_t seed, int biome) {
    int b = std::clamp(biome, 0, int(biomes.size()) - 1);
    TankConfig cfg;
    cfg.id = "default";
    cfg.name = "Default (" + std::string(biomes[size_t(b)].name) + ")";
    cfg.builtin = true;
    cfg.seed = seed;
    cfg.biome = b;
    cfg.palette = biomes[size_t(b)].defaultPalette;
    cfg.mode = 0;
    cfg.currents = false;
    cfg.soundEnabled = true;
    cfg.soundVolume = .65f;
    cfg.groups = Simulation::defaultBiomeGroups(b);
    return cfg;
}
TankConfig captureTankConfig(const Simulation &sim, const std::string &name, int biome, int palette, int mode,
                             bool currents, bool bloom, bool soundEnabled, float soundVolume,
                             const std::string &id, const SoundMixes &soundMixes) {
    TankConfig cfg;
    cfg.id = sanitizeId(id);
    cfg.name = sanitizeName(name);
    if (cfg.name.empty())
        cfg.name = "Saved Tank";
    cfg.builtin = false;
    cfg.seed = sim.seed;
    cfg.biome = std::clamp(biome, 0, int(biomes.size()) - 1);
    cfg.palette = std::clamp(palette, 0, std::max(0, paletteCount() - 1));
    cfg.mode = std::clamp(mode, 0, 2);
    cfg.currents = currents;
    if (cfg.biome == openVoyage) {
        cfg.cinematic = sim.journey.director.tuning.autoDirect;
        cfg.shotSeconds = sim.journey.director.tuning.shotSeconds;
        cfg.viewMask = sim.journey.director.tuning.viewMask;
        cfg.shot = sim.journey.director.tuning.forced;
    } else if (cfg.biome == shipwreckBiome) {
        cfg.cinematic = sim.wreck.director.tuning.autoDirect;
        cfg.shotSeconds = sim.wreck.director.tuning.shotSeconds;
        cfg.viewMask = sim.wreck.director.tuning.viewMask;
        cfg.shot = sim.wreck.director.tuning.forced;
        cfg.wreckPopulation = sim.wreck.population;
    }
    cfg.bloom = bloom;
    cfg.soundEnabled = soundEnabled;
    cfg.soundVolume = clamp(soundVolume);
    cfg.soundMixes = soundMixes;
    cfg.groups = sim.groups;
    return cfg;
}
void applyTankConfig(Simulation &sim, const TankConfig &cfg) {
    sim.setBiome(cfg.biome);
    sim.reset(cfg.seed);
    sim.loadGroups(cfg.groups);
    if (cfg.biome == openVoyage) {
        auto &tuning = sim.journey.director.tuning;
        tuning.shotSeconds = cfg.shotSeconds;
        tuning.viewMask = cfg.viewMask & voyage::allViews;
        if (!tuning.viewMask)
            tuning.viewMask = voyage::allViews;
        tuning.autoDirect = cfg.cinematic;
        if (!cfg.cinematic)
            sim.journey.select(cfg.shot, true);
        else if (!tuning.viewEnabled(sim.journey.camera.shot))
            sim.journey.select(voyage::Shot(std::countr_zero(tuning.viewMask)), true);
    } else if (cfg.biome == shipwreckBiome) {
        sim.wreck.applyPopulation(cfg.wreckPopulation);
        auto &tuning = sim.wreck.director.tuning;
        tuning.shotSeconds = cfg.shotSeconds;
        tuning.viewMask = cfg.viewMask & voyage::allViews;
        if (!tuning.viewMask)
            tuning.viewMask = voyage::allViews;
        tuning.autoDirect = cfg.cinematic;
        if (!cfg.cinematic)
            sim.wreck.select(cfg.shot, true);
        else if (!tuning.viewEnabled(sim.wreck.camera.shot))
            sim.wreck.select(voyage::Shot(std::countr_zero(tuning.viewMask)), true);
    }
}
std::string serializeTankConfig(const TankConfig &cfg) {
    constexpr std::array<std::string_view, 3> viewKeys = {"habitat", "density", "regulation"};
    int biomeIdx = std::clamp(cfg.biome, 0, int(biomes.size()) - 1);
    int paletteIdx = std::clamp(cfg.palette, 0, std::max(0, paletteCount() - 1));
    int viewIdx = std::clamp(cfg.mode, 0, 2);
    std::ostringstream out;
    out << "# Digital Fish Tank configuration\n";
    out << "version = 1\n";
    if (!cfg.id.empty())
        out << "slot = " << sanitizeId(cfg.id) << "\n";
    out << "name = " << (cfg.name.empty() ? "Saved Tank" : sanitizeName(cfg.name)) << "\n";
    out << "seed = " << cfg.seed << "\n";
    out << "biome = " << biomes[size_t(biomeIdx)].key << "\n";
    if (isDirected3dBiome(biomeIdx)) {
        out << "voyage_cinematic = " << (cfg.cinematic ? "true" : "false") << "\n";
        out << "voyage_shot_seconds = " << cfg.shotSeconds << "\n";
        out << "voyage_views = " << cfg.viewMask << "\n";
        out << "voyage_shot = " << voyage::shotName(cfg.shot) << "\n";
    }
    if (biomeIdx == shipwreckBiome) {
        constexpr std::array<std::string_view, 4> mixKeys = {"mixed", "anthias", "sweepers", "chromis"};
        constexpr std::array<std::string_view, 3> behKeys = {"natural", "bold", "sheltered"};
        const auto &wp = cfg.wreckPopulation;
        out << "wreck_sharks = " << std::clamp(wp.sharkCount, 0, shipwreck::kMaxSharks) << "\n";
        out << "wreck_shark_size = " << std::fixed << std::setprecision(2) << clamp(wp.sharkSize, .65f, 1.45f) << "\n";
        out << "wreck_fish = " << std::clamp(wp.fishCount, 0, shipwreck::kMaxFishCount) << "\n";
        out << "wreck_fish_size = " << std::fixed << std::setprecision(2) << clamp(wp.fishSize, .70f, 1.50f) << "\n";
        out << "wreck_fish_species = " << mixKeys[size_t(std::clamp(int(wp.fishMix), 0, 3))] << "\n";
        out << "wreck_fish_behavior = " << behKeys[size_t(std::clamp(int(wp.fishBehavior), 0, 2))] << "\n";
    }
    out << "palette = " << paletteAt(paletteIdx).key << "\n";
    out << "view = " << viewKeys[size_t(viewIdx)] << "\n";
    out << "currents = " << (cfg.currents ? "true" : "false") << "\n";
    out << "bloom = " << (cfg.bloom ? "true" : "false") << "\n";
    out << "sound = " << (cfg.soundEnabled ? "true" : "false") << "\n";
    out << "volume = " << std::fixed << std::setprecision(2) << clamp(cfg.soundVolume) << "\n";
    // Older versions can still read the active habitat's resolved selection.
    out << "sound_theme = " << soundThemes[size_t(cfg.soundMixes.theme)].key << "\n";
    uint32_t sMask = cfg.soundMixes.mask(biomeIdx, SoundTheme::Acoustic);
    bool followsBiome = cfg.soundMixes.bank(SoundTheme::Acoustic)[biomeIdx].empty();
    out << "sound_mix = " << (followsBiome ? "biome" : "custom") << "\n";
    out << "sound_classes =";
    if (sMask == 0) {
        out << " none";
    } else {
        for (const auto &sc : soundClassCatalog)
            if (sMask & soundClassBit(sc.id))
                out << ' ' << sc.key;
    }
    out << "\n";
    for (const auto &info : soundThemes) {
        auto theme = info.id;
        auto rows = soundRows(theme);
        for (size_t i = 0; i < biomes.size(); ++i) {
            const auto &changes = cfg.soundMixes.bank(theme)[i];
            if (changes.empty())
                continue;
            out << info.overrideKey << " = " << biomes[i].key;
            if (changes.on == allSounds(theme) || changes.off == allSounds(theme)) {
                out << (changes.on ? " +all\n" : " -all\n");
                continue;
            }
            for (size_t j = 0; j < rows.size(); ++j) {
                auto bit = 1u << j;
                if ((changes.on | changes.off) & bit)
                    out << ((changes.on & bit) ? " +" : " -") << rows[j].key;
            }
            out << "\n";
        }
    }
    out << "\n# group = species count color_slot size_guide schooling [fish_model] [depth=preference]\n";
    for (const auto &g : cfg.groups) {
        const auto &spec = speciesSpec(g.species);
        int slot = std::clamp(g.colorSlot, 0, paletteSwatchCount - 1);
        float guide = clamp(g.sizeGuide, spec.minSize, spec.maxSize);
        int prof = std::clamp(int(g.schooling), 0, int(schoolingKeys.size()) - 1);
        out << "group = " << spec.key << ' ' << std::clamp(g.count, spec.minCount, spec.maxCount) << ' '
            << slot << ' ' << std::fixed << std::setprecision(2) << guide << ' '
            << schoolingKeys[size_t(prof)];
        if (g.species == Species::Shoal && g.fishModel != FishModel::Lantern && size_t(g.fishModel) < fishModelKeys.size())
            out << ' ' << fishModelKeys[size_t(g.fishModel)];
        if (supportsDepthPreference(cfg.biome, g.species) && g.depthPreference != DepthPreference::Natural &&
            size_t(g.depthPreference) < depthKeys.size())
            out << " depth=" << depthKeys[size_t(g.depthPreference)];
        out << "\n";
    }
    return out.str();
}
std::optional<TankConfig> parseTankConfig(const std::string &text) {
    TankConfig cfg = defaultTankConfig(42);
    cfg.builtin = false;
    cfg.id.clear();
    cfg.name = "Saved Tank";
    cfg.groups.clear();
    bool sawVersion = false;
    bool sawMix = false, sawClasses = false, followsBiome = true;
    uint32_t legacyMask = 0;
    std::array<bool, biomes.size()> sawOverrides{};
    bool sawAnyGroupKey = false;
    std::istringstream in(text);
    std::string line;
    uint32_t nextId = 1;
    auto parseBool = [](const std::string &v, bool fallback) {
        std::string l = lower(v);
        if (l == "true" || l == "1" || l == "yes" || l == "on")
            return true;
        if (l == "false" || l == "0" || l == "no" || l == "off")
            return false;
        return fallback;
    };
    while (std::getline(in, line)) {
        size_t hashPos = line.find('#');
        if (hashPos != std::string::npos)
            line.resize(hashPos);
        line = trim(line);
        if (line.empty())
            continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        std::string key = lower(trim(std::string_view(line).substr(0, eq)));
        std::string val = trim(std::string_view(line).substr(eq + 1));
        if (key == "version") {
            sawVersion = true;
        } else if (key == "slot") {
            cfg.id = sanitizeId(val);
        } else if (key == "name") {
            std::string clean = sanitizeName(val);
            if (!clean.empty())
                cfg.name = clean;
        } else if (key == "seed") {
            try {
                cfg.seed = uint32_t(std::stoul(val));
            } catch (...) {
            }
        } else if (key == "biome") {
            std::string l = lower(val);
            for (size_t i = 0; i < biomes.size(); i++)
                if (biomes[i].key == l)
                    cfg.biome = int(i);
        } else if (key == "palette") {
            if (int found = findPaletteByKey(lower(val)); found >= 0)
                cfg.palette = found;
        } else if (key == "view") {
            std::string l = lower(val);
            if (l == "habitat")
                cfg.mode = 0;
            else if (l == "density")
                cfg.mode = 1;
            else if (l == "regulation")
                cfg.mode = 2;
        } else if (key == "voyage_cinematic") {
            cfg.cinematic = parseBool(val, true);
        } else if (key == "voyage_views") {
            try {
                cfg.viewMask = uint32_t(std::stoul(val)) & voyage::allViews;
                if (!cfg.viewMask)
                    cfg.viewMask = voyage::allViews;
            } catch (...) {
            }
        } else if (key == "voyage_shot_seconds") {
            try {
                cfg.shotSeconds = std::clamp(std::stoi(val), voyage::minShotSeconds, voyage::maxShotSeconds);
            } catch (...) {
            }
        } else if (key == "voyage_shot") {
            cfg.shot = voyage::parseShot(val).value_or(voyage::Shot::HighChase);
        } else if (key == "wreck_sharks") {
            try {
                cfg.wreckPopulation.sharkCount = std::clamp(std::stoi(val), 0, shipwreck::kMaxSharks);
            } catch (...) {
            }
        } else if (key == "wreck_shark_size") {
            try {
                float v = std::stof(val);
                if (std::isfinite(v))
                    cfg.wreckPopulation.sharkSize = clamp(v, .65f, 1.45f);
            } catch (...) {
            }
        } else if (key == "wreck_fish") {
            try {
                cfg.wreckPopulation.fishCount = std::clamp(std::stoi(val), 0, shipwreck::kMaxFishCount);
            } catch (...) {
            }
        } else if (key == "wreck_fish_size") {
            try {
                float v = std::stof(val);
                if (std::isfinite(v))
                    cfg.wreckPopulation.fishSize = clamp(v, .70f, 1.50f);
            } catch (...) {
            }
        } else if (key == "wreck_fish_species") {
            std::string l = lower(val);
            if (l == "anthias")
                cfg.wreckPopulation.fishMix = shipwreck::FishSpeciesMix::Anthias;
            else if (l == "sweepers")
                cfg.wreckPopulation.fishMix = shipwreck::FishSpeciesMix::Sweepers;
            else if (l == "chromis")
                cfg.wreckPopulation.fishMix = shipwreck::FishSpeciesMix::Chromis;
            else
                cfg.wreckPopulation.fishMix = shipwreck::FishSpeciesMix::Mixed;
        } else if (key == "wreck_fish_behavior") {
            std::string l = lower(val);
            if (l == "bold")
                cfg.wreckPopulation.fishBehavior = shipwreck::FishBehavior::Bold;
            else if (l == "sheltered")
                cfg.wreckPopulation.fishBehavior = shipwreck::FishBehavior::Sheltered;
            else
                cfg.wreckPopulation.fishBehavior = shipwreck::FishBehavior::Natural;
        } else if (key == "currents") {
            cfg.currents = parseBool(val, cfg.currents);
        } else if (key == "bloom") {
            cfg.bloom = parseBool(val, cfg.bloom);
        } else if (key == "sound") {
            cfg.soundEnabled = parseBool(val, cfg.soundEnabled);
        } else if (key == "volume") {
            try {
                float v = std::stof(val);
                if (std::isfinite(v))
                    cfg.soundVolume = clamp(v);
            } catch (...) {
            }
        } else if (key == "sound_mix") {
            sawMix = val == "custom" || val == "biome";
            followsBiome = val == "biome";
        } else if (key == "sound_theme") {
            cfg.soundMixes.theme = parseSoundTheme(val).value_or(SoundTheme::Acoustic);
        } else if (auto info = std::find_if(soundThemes.begin(), soundThemes.end(),
                                            [&](const auto &entry) { return entry.overrideKey == key; });
                   info != soundThemes.end()) {
            auto theme = info->id;
            auto rows = soundRows(theme);
            std::istringstream row(val);
            std::string habitat, token;
            row >> habitat;
            for (size_t i = 0; i < biomes.size(); ++i) {
                if (habitat != biomes[i].key)
                    continue;
                if (theme == SoundTheme::Acoustic)
                    sawOverrides[i] = true;
                auto &changes = cfg.soundMixes.bank(theme)[i];
                while (row >> token) {
                    if (token.front() != '+' && token.front() != '-')
                        continue;
                    auto name = std::string_view(token).substr(1);
                    uint32_t bits = name == "all" ? allSounds(theme) : 0;
                    for (size_t j = 0; j < rows.size(); ++j)
                        if (name == rows[j].key)
                            bits = 1u << j;
                    changes.on &= ~bits;
                    changes.off &= ~bits;
                    (token.front() == '+' ? changes.on : changes.off) |= bits;
                }
                break;
            }
        } else if (key == "sound_classes") {
            std::istringstream cs(val);
            std::string tok;
            uint32_t parsedMask = 0;
            bool sawNone = false;
            while (cs >> tok) {
                tok = lower(tok);
                if (tok == "none") {
                    sawNone = true;
                    parsedMask = 0;
                    break;
                }
                if (tok == "all") {
                    parsedMask = allSoundClassesMask;
                    break;
                }
                for (const auto &sc : soundClassCatalog)
                    if (sc.key == tok)
                        parsedMask |= soundClassBit(sc.id);
            }
            if (sawNone || parsedMask != 0) {
                sawClasses = true;
                legacyMask = parsedMask;
            }
        } else if (key == "group") {
            sawAnyGroupKey = true;
            std::istringstream gs(val);
            std::string spKey, profKey;
            int count = 0, slot = 0;
            float guide = 1.f;
            if (!(gs >> spKey >> count >> slot >> guide))
                continue;
            gs >> profKey;
            spKey = lower(spKey);
            profKey = lower(profKey);
            if (profKey == "vortex")
                profKey = "ripple";
            std::optional<Species> foundSpecies;
            for (const auto &spec : speciesCatalog)
                if (spec.key == spKey) {
                    foundSpecies = spec.species;
                    break;
                }
            if (!foundSpecies)
                continue;
            const auto &spec = speciesSpec(*foundSpecies);
            SchoolingProfile profile = SchoolingProfile::Natural;
            for (size_t i = 0; i < schoolingKeys.size(); i++)
                if (schoolingKeys[i] == profKey)
                    profile = SchoolingProfile(i);
            FishModel model = FishModel::Lantern;
            DepthPreference preference = DepthPreference::Natural;
            for (std::string option; gs >> option;) {
                option = lower(option);
                if (option.starts_with("depth=")) {
                    auto key = std::string_view(option).substr(6);
                    for (size_t i = 0; i < depthKeys.size(); ++i)
                        if (depthKeys[i] == key)
                            preference = DepthPreference(i);
                } else if (*foundSpecies == Species::Shoal) {
                    for (size_t i = 0; i < fishModelKeys.size(); ++i)
                        if (fishModelKeys[i] == option)
                            model = FishModel(i);
                }
            }
            if (!std::isfinite(guide))
                guide = spec.defaultSize;
            cfg.groups.push_back({nextId++, *foundSpecies, std::clamp(count, spec.minCount, spec.maxCount),
                                  std::clamp(slot, 0, paletteSwatchCount - 1),
                                  clamp(guide, spec.minSize, spec.maxSize),
                                  spec.supportsSchooling ? profile : SchoolingProfile::Natural, model, preference});
        }
    }
    if (!sawVersion && !sawAnyGroupKey)
        return std::nullopt;
    // The biome key may follow the groups in a hand-edited tank.
    for (auto &group : cfg.groups)
        if (!supportsDepthPreference(cfg.biome, group.species))
            group.depthPreference = DepthPreference::Natural;
    // Older versions always wrote all nine keys for an untouched mixer.
    constexpr uint32_t oldDefault = soundClassBit(SoundClass::Trautonium) - 1u;
    if (!sawMix)
        followsBiome = !sawClasses || legacyMask == oldDefault;
    if (!sawOverrides[cfg.biome] && !followsBiome && sawClasses) {
        // A legacy custom list only names one habitat. Keep that selection
        // here and let every other habitat use its own defaults.
        uint32_t defaults = defaultSoundMask(cfg.biome);
        uint32_t edits = legacyMask ^ defaults;
        if (legacyMask == 0 || legacyMask == allSoundClassesMask)
            edits = allSoundClassesMask;
        cfg.soundMixes.bank(SoundTheme::Acoustic)[cfg.biome] = {legacyMask & edits, ~legacyMask & edits};
    }
    return cfg;
}
std::vector<TankConfig> listSavedTanks(const std::filesystem::path &baseDir, int currentBiome) {
    std::vector<TankConfig> list;
    list.push_back(defaultTankConfig(42, currentBiome));
    std::error_code ec;
    auto tanksDir = baseDir / "tanks";
    if (!std::filesystem::exists(tanksDir, ec))
        return list;
    std::vector<std::filesystem::path> files;
    for (const auto &entry : std::filesystem::directory_iterator(tanksDir, ec)) {
        if (ec)
            break;
        if (entry.is_regular_file() && entry.path().extension() == ".tank")
            files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    for (const auto &file : files) {
        auto text = readFileText(file);
        if (!text)
            continue;
        auto parsed = parseTankConfig(*text);
        if (!parsed)
            continue;
        parsed->id = sanitizeId(file.stem().string());
        if (parsed->id.empty() || parsed->id == "default")
            continue;
        parsed->builtin = false;
        list.push_back(std::move(*parsed));
    }
    return list;
}
bool hasTankChanges(const TankConfig &current, const TankConfig &baseline) {
    if (current.biome != baseline.biome || current.palette != baseline.palette ||
        current.mode != baseline.mode || current.currents != baseline.currents)
        return true;
    if (isDirected3dBiome(current.biome) &&
        (current.cinematic != baseline.cinematic || current.shotSeconds != baseline.shotSeconds ||
         current.viewMask != baseline.viewMask || (!current.cinematic && current.shot != baseline.shot)))
        return true;
    if (current.biome == shipwreckBiome) {
        const auto &a = current.wreckPopulation;
        const auto &b = baseline.wreckPopulation;
        if (a.sharkCount != b.sharkCount || std::abs(a.sharkSize - b.sharkSize) > .015f ||
            a.fishCount != b.fishCount || std::abs(a.fishSize - b.fishSize) > .015f ||
            a.fishMix != b.fishMix || a.fishBehavior != b.fishBehavior)
            return true;
    }
    if (current.soundMixes.theme != baseline.soundMixes.theme)
        return true;
    for (const auto &info : soundThemes)
        for (int i = 0; i < int(biomes.size()); ++i)
            if (current.soundMixes.mask(i, info.id) != baseline.soundMixes.mask(i, info.id))
                return true;
    if (current.groups.size() != baseline.groups.size())
        return true;
    for (size_t i = 0; i < current.groups.size(); ++i) {
        const auto &a = current.groups[i];
        const auto &b = baseline.groups[i];
        if (a.species != b.species || a.count != b.count || a.colorSlot != b.colorSlot ||
            std::abs(a.sizeGuide - b.sizeGuide) > .015f || a.schooling != b.schooling ||
            a.fishModel != b.fishModel || a.depthPreference != b.depthPreference)
            return true;
    }
    return false;
}
int stepCycleInterval(int currentSeconds, int direction) {
    int cur = std::clamp(currentSeconds, minCycleIntervalSeconds, maxCycleIntervalSeconds);
    if (direction > 0) {
        int step = cur < 60 ? 15 : cur < 600 ? 60 : cur < 3600 ? 300 : 900;
        return std::clamp(cur + step, minCycleIntervalSeconds, maxCycleIntervalSeconds);
    }
    if (direction < 0) {
        int step = cur > 3600 ? 900 : cur > 600 ? 300 : cur > 60 ? 60 : 15;
        return std::clamp(cur - step, minCycleIntervalSeconds, maxCycleIntervalSeconds);
    }
    return cur;
}
std::string formatCycleDuration(int seconds) {
    int s = std::max(0, seconds);
    if (s < 60)
        return std::to_string(s) + " sec";
    if (s >= 3600) {
        int h = s / 3600;
        int m = (s % 3600) / 60;
        if (m == 0)
            return std::to_string(h) + (h == 1 ? " hour" : " hours");
        return std::to_string(h) + "h " + std::to_string(m) + "m";
    }
    if (s % 60 == 0)
        return std::to_string(s / 60) + " min";
    return std::to_string(s / 60) + "m " + std::to_string(s % 60) + "s";
}
SessionConfig loadSessionConfig(const std::filesystem::path &baseDir) {
    SessionConfig cfg{};
    if (auto text = readFileText(baseDir / "session.cfg"); text.has_value()) {
        auto parseBool = [](const std::string &v, bool fallback) {
            std::string l = lower(v);
            if (l == "true" || l == "1" || l == "yes" || l == "on")
                return true;
            if (l == "false" || l == "0" || l == "no" || l == "off")
                return false;
            return fallback;
        };
        std::istringstream in(*text);
        std::string line;
        while (std::getline(in, line)) {
            auto hashPos = line.find('#');
            if (hashPos != std::string::npos)
                line.resize(hashPos);
            auto eq = line.find('=');
            if (eq == std::string::npos)
                continue;
            std::string key = lower(trim(line.substr(0, eq)));
            std::string val = trim(line.substr(eq + 1));
            if (key == "biome") {
                std::string l = lower(val);
                for (size_t i = 0; i < biomes.size(); ++i)
                    if (biomes[i].key == l)
                        cfg.biome = int(i);
            } else if (key == "tank" || key == "slot") {
                std::string id = sanitizeId(val);
                cfg.activeTankId = id.empty() ? "default" : id;
            } else if (key == "sound") {
                cfg.soundEnabled = parseBool(val, cfg.soundEnabled);
            } else if (key == "sound_theme") {
                cfg.soundTheme = parseSoundTheme(lower(val));
            } else if (key == "volume") {
                try {
                    float v = std::stof(val);
                    if (std::isfinite(v))
                        cfg.soundVolume = clamp(v);
                } catch (...) {
                }
            } else if (key == "clock") {
                std::string l = lower(val);
                if (l == "system" || l == "local" || l == "wall" || l == "true" || l == "1")
                    cfg.systemClock = true;
                else if (l == "simulation" || l == "sim" || l == "elapsed" || l == "false" || l == "0")
                    cfg.systemClock = false;
            } else if (key == "cycle") {
                cfg.cycle.enabled = parseBool(val, cfg.cycle.enabled);
            } else if (key == "cycle_interval") {
                try {
                    cfg.cycle.intervalSeconds =
                        std::clamp(std::stoi(val), minCycleIntervalSeconds, maxCycleIntervalSeconds);
                } catch (...) {
                }
            } else if (key == "cycle_biomes") {
                std::istringstream bs(val);
                std::string tok;
                uint32_t parsedMask = 0;
                bool sawToken = false, sawNone = false;
                while (bs >> tok) {
                    tok = lower(tok);
                    if (tok == "all") {
                        parsedMask = allBiomesMask;
                        sawToken = true;
                        break;
                    }
                    if (tok == "none") {
                        parsedMask = 0;
                        sawNone = true;
                        break;
                    }
                    for (size_t i = 0; i < biomes.size(); ++i)
                        if (biomes[i].key == tok) {
                            parsedMask |= 1u << i;
                            sawToken = true;
                        }
                }
                if (sawNone || sawToken)
                    cfg.cycle.biomeMask = parsedMask & allBiomesMask;
            } else if (key == "cycle_order" || key == "biome_order") {
                std::istringstream os(val);
                std::string tok;
                std::array<int, biomes.size()> parsed{};
                parsed.fill(-1);
                size_t pos = 0;
                while (os >> tok && pos < parsed.size()) {
                    tok = lower(tok);
                    for (size_t i = 0; i < biomes.size(); ++i)
                        if (biomes[i].key == tok) {
                            parsed[pos++] = int(i);
                            break;
                        }
                }
                if (pos > 0) {
                    cfg.cycle.order = parsed;
                    cfg.cycle.normalizeOrder();
                }
            } else if (key == "clock_when_hidden") {
                cfg.keepClockHidden = parseBool(val, cfg.keepClockHidden);
            } else if (key == "title_when_hidden") {
                cfg.keepTitleHidden = parseBool(val, cfg.keepTitleHidden);
            } else if (key == "window_x") {
                try {
                    int v = std::stoi(val);
                    if (v >= -32768 && v <= 32768)
                        cfg.window.x = v;
                } catch (...) {
                }
            } else if (key == "window_y") {
                try {
                    int v = std::stoi(val);
                    if (v >= -32768 && v <= 32768)
                        cfg.window.y = v;
                } catch (...) {
                }
            } else if (key == "window_width") {
                try {
                    int v = std::stoi(val);
                    if (v >= 640 && v <= 7680)
                        cfg.window.width = v;
                } catch (...) {
                }
            } else if (key == "window_height") {
                try {
                    int v = std::stoi(val);
                    if (v >= 480 && v <= 4320)
                        cfg.window.height = v;
                } catch (...) {
                }
            } else if (key == "window_maximized") {
                cfg.window.maximized = parseBool(val, cfg.window.maximized);
            }
        }
        if (!cfg.window.hasPosition()) {
            cfg.window.x.reset();
            cfg.window.y.reset();
        }
        if (!cfg.window.hasSize()) {
            cfg.window.width = 0;
            cfg.window.height = 0;
        }
        return cfg;
    }
    // One-time migration from legacy last.tank: carry over only the selected biome,
    // explicit user tank slot id (if any), and master audio preferences, discarding
    // any unsaved biome edits that older builds auto-wrote into last.tank.
    if (auto legacyText = readFileText(baseDir / "last.tank"); legacyText.has_value()) {
        if (auto legacy = parseTankConfig(*legacyText); legacy.has_value()) {
            cfg.biome = std::clamp(legacy->biome, 0, int(biomes.size()) - 1);
            cfg.activeTankId = legacy->id.empty() ? "default" : sanitizeId(legacy->id);
            if (cfg.activeTankId.empty())
                cfg.activeTankId = "default";
            cfg.soundEnabled = legacy->soundEnabled;
            cfg.soundVolume = clamp(legacy->soundVolume);
            cfg.soundTheme = legacy->soundMixes.theme;
        }
    }
    return cfg;
}
bool saveSessionConfig(const SessionConfig &cfg, const std::filesystem::path &baseDir) {
    int biomeIdx = std::clamp(cfg.biome, 0, int(biomes.size()) - 1);
    std::string tankId = sanitizeId(cfg.activeTankId);
    if (tankId.empty())
        tankId = "default";
    std::ostringstream out;
    out << "# Digital Fish Tank session preferences\n";
    out << "biome = " << biomes[size_t(biomeIdx)].key << "\n";
    out << "tank = " << tankId << "\n";
    out << "sound = " << (cfg.soundEnabled ? "true" : "false") << "\n";
    out << "volume = " << std::fixed << std::setprecision(2) << clamp(cfg.soundVolume) << "\n";
    if (cfg.soundTheme)
        out << "sound_theme = " << soundThemes[size_t(*cfg.soundTheme)].key << "\n";
    out << "clock = " << (cfg.systemClock ? "system" : "simulation") << "\n";
    out << "cycle = " << (cfg.cycle.enabled ? "true" : "false") << "\n";
    out << "cycle_interval = "
        << std::clamp(cfg.cycle.intervalSeconds, minCycleIntervalSeconds, maxCycleIntervalSeconds) << "\n";
    uint32_t cMask = cfg.cycle.biomeMask & allBiomesMask;
    out << "cycle_biomes =";
    if (cMask == allBiomesMask) {
        out << " all";
    } else if (cMask == 0) {
        out << " none";
    } else {
        for (size_t i = 0; i < biomes.size(); ++i)
            if (cMask & (1u << i))
                out << ' ' << biomes[i].key;
    }
    out << "\n";
    if (cfg.cycle.hasCustomOrder()) {
        BiomeCycleConfig clean = cfg.cycle;
        clean.normalizeOrder();
        out << "cycle_order =";
        for (int b : clean.order)
            out << ' ' << biomes[size_t(b)].key;
        out << "\n";
    }
    out << "clock_when_hidden = " << (cfg.keepClockHidden ? "true" : "false") << "\n";
    out << "title_when_hidden = " << (cfg.keepTitleHidden ? "true" : "false") << "\n";
    if (cfg.window.hasPosition()) {
        out << "window_x = " << *cfg.window.x << "\n";
        out << "window_y = " << *cfg.window.y << "\n";
    }
    if (cfg.window.hasSize()) {
        out << "window_width = " << cfg.window.width << "\n";
        out << "window_height = " << cfg.window.height << "\n";
    }
    if (cfg.window.hasSize() || cfg.window.maximized)
        out << "window_maximized = " << (cfg.window.maximized ? "true" : "false") << "\n";
    return writeFileAtomic(baseDir / "session.cfg", out.str());
}

ResolvedWindowPlacement resolveWindowPlacement(const WindowPlacement &saved,
                                               const std::vector<DisplayRect> &displays,
                                               int fallbackWidth, int fallbackHeight,
                                               int minWidth, int minHeight,
                                               bool restorePosition, bool restoreSize) {
    ResolvedWindowPlacement out{};
    out.width = std::clamp(restoreSize && saved.hasSize() ? saved.width : fallbackWidth, minWidth, 7680);
    out.height = std::clamp(restoreSize && saved.hasSize() ? saved.height : fallbackHeight, minHeight, 4320);
    out.maximized = restoreSize && saved.maximized;

    std::vector<DisplayRect> validDisplays;
    for (const auto &d : displays)
        if (d.width > 0 && d.height > 0)
            validDisplays.push_back(d);
    if (validDisplays.empty())
        return out;

    const DisplayRect *target = &validDisplays.front();
    bool positionOk = false;
    if (restorePosition && saved.hasPosition()) {
        int sx = *saved.x;
        int sy = *saved.y;
        int64_t bestArea = 0;
        const DisplayRect *bestDisplay = nullptr;
        for (const auto &d : validDisplays) {
            int ox = std::min(sx + out.width, d.x + d.width) - std::max(sx, d.x);
            int oy = std::min(sy + out.height, d.y + d.height) - std::max(sy, d.y);
            if (ox <= 0 || oy <= 0)
                continue;
            int minVisX = std::min(160, out.width / 2);
            int minVisY = std::min(120, out.height / 2);
            if (ox < minVisX || oy < minVisY)
                continue;
            if (sy < d.y - 40 || sy > d.y + d.height - 80)
                continue;
            int64_t area = int64_t(ox) * int64_t(oy);
            if (area > bestArea) {
                bestArea = area;
                bestDisplay = &d;
            }
        }
        if (bestDisplay) {
            target = bestDisplay;
            positionOk = true;
        }
    }

    int maxW = std::max(minWidth, target->width);
    int maxH = std::max(minHeight, target->height);
    if (restoreSize) {
        out.width = std::clamp(out.width, minWidth, maxW);
        out.height = std::clamp(out.height, minHeight, maxH);
    }

    if (positionOk) {
        int minX = target->x - out.width + std::min(160, out.width);
        int maxX = target->x + target->width - std::min(160, out.width);
        int minY = target->y;
        int maxY = std::max(target->y, target->y + target->height - 80);
        out.x = std::clamp(*saved.x, minX, maxX);
        out.y = std::clamp(*saved.y, minY, maxY);
    }
    return out;
}
TankConfig resolveStartupTank(const SessionConfig &session, const std::vector<TankConfig> &savedTanks,
                              uint32_t defaultSeed) {
    std::string targetId = sanitizeId(session.activeTankId);
    auto restoreTheme = [&](TankConfig tank) {
        if (session.soundTheme)
            tank.soundMixes.theme = *session.soundTheme;
        return tank;
    };
    if (!targetId.empty() && targetId != "default") {
        for (const auto &tk : savedTanks)
            if (!tk.builtin && tk.id == targetId)
                return restoreTheme(tk);
    }
    return restoreTheme(defaultTankConfig(defaultSeed, session.biome));
}
std::optional<TankConfig> saveUserTank(TankConfig cfg, bool forceNew, const std::filesystem::path &baseDir) {
    auto tanksDir = baseDir / "tanks";
    std::string id = forceNew ? std::string{} : sanitizeId(cfg.id);
    if (id.empty() || id == "default" || cfg.builtin) {
        int nextNum = 1;
        auto existing = listSavedTanks(baseDir);
        for (const auto &t : existing) {
            if (t.builtin)
                continue;
            // Parse leading digits from slot ids like "001-abyssal" to never collide.
            int num = 0;
            for (char ch : t.id) {
                if (!std::isdigit(static_cast<unsigned char>(ch)))
                    break;
                num = num * 10 + (ch - '0');
            }
            nextNum = std::max(nextNum, num + 1);
        }
        std::ostringstream idStream;
        idStream << std::setfill('0') << std::setw(3) << nextNum << "-"
                 << paletteAt(std::clamp(cfg.palette, 0, std::max(0, paletteCount() - 1))).key;
        id = idStream.str();
        if (forceNew || cfg.name.empty() || cfg.name.rfind("Default (", 0) == 0 || cfg.name == "Saved Tank") {
            std::string palName =
                std::string(paletteAt(std::clamp(cfg.palette, 0, std::max(0, paletteCount() - 1))).name);
            auto space = palName.find(' ');
            std::string shortPal = space == std::string::npos ? palName : palName.substr(0, space);
            cfg.name = shortPal + " Tank " + std::to_string(nextNum);
        }
    }
    cfg.id = id;
    cfg.builtin = false;
    if (!writeFileAtomic(tanksDir / (id + ".tank"), serializeTankConfig(cfg)))
        return std::nullopt;
    return cfg;
}
bool deleteUserTank(const std::string &id, const std::filesystem::path &baseDir) {
    std::string clean = sanitizeId(id);
    if (clean.empty() || clean == "default")
        return false;
    std::error_code ec;
    return std::filesystem::remove(baseDir / "tanks" / (clean + ".tank"), ec) && !ec;
}
static std::optional<Color> parseHexColorToken(std::string_view tok) {
    if (tok.size() != 7 || tok[0] != '#')
        return std::nullopt;
    auto hexVal = [](char c) -> int {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F')
            return 10 + (c - 'A');
        return -1;
    };
    int vals[6];
    for (int i = 0; i < 6; ++i) {
        vals[i] = hexVal(tok[size_t(i + 1)]);
        if (vals[i] < 0)
            return std::nullopt;
    }
    return Color{(vals[0] * 16 + vals[1]) / 255.f, (vals[2] * 16 + vals[3]) / 255.f,
                 (vals[4] * 16 + vals[5]) / 255.f, 1.f};
}
static bool parseColorTokenOrTriplet(std::istringstream &in, Color &out, float maxChan = 1.6f) {
    std::string first;
    if (!(in >> first))
        return false;
    if (auto hex = parseHexColorToken(first)) {
        out = *hex;
        return true;
    }
    std::string s2, s3;
    if (!(in >> s2 >> s3))
        return false;
    try {
        float r = std::stof(first), g = std::stof(s2), b = std::stof(s3);
        if (!std::isfinite(r) || !std::isfinite(g) || !std::isfinite(b))
            return false;
        out = {clamp(r, 0.f, maxChan), clamp(g, 0.f, maxChan), clamp(b, 0.f, maxChan), 1.f};
        return true;
    } catch (...) {
        return false;
    }
}
static bool isBuiltinPaletteKey(std::string_view key) {
    for (const auto &p : palettes)
        if (p.key == key)
            return true;
    return false;
}
std::string serializeCustomPalette(const CustomPalette &pal) {
    std::ostringstream out;
    out << "# Digital Fish Tank colour palette\n";
    out << "version = 1\n";
    if (!pal.id.empty())
        out << "id = " << sanitizeId(pal.id) << "\n";
    std::string cleanName = sanitizeName(pal.name);
    out << "name = " << (cleanName.empty() ? "Custom Palette" : cleanName) << "\n";
    out << "animals =";
    for (const auto &c : pal.animals)
        out << ' ' << formatColorHex(c);
    out << "\n";
    out << "plants =";
    for (const auto &c : pal.plants)
        out << ' ' << formatColorHex(c);
    out << "\n";
    out << "nutrients = " << formatColorHex(pal.nutrients) << "\n";
    out << "accent = " << formatColorHex(pal.accent) << "\n";
    out << "water = " << std::fixed << std::setprecision(3) << clamp(pal.water.r, .35f, 1.55f) << ' '
        << clamp(pal.water.g, .35f, 1.55f) << ' ' << clamp(pal.water.b, .35f, 1.55f) << "\n";
    return out.str();
}
std::optional<CustomPalette> parseCustomPalette(const std::string &text) {
    CustomPalette pal = copyPaletteData(0);
    pal.id.clear();
    pal.name = "Custom Palette";
    bool sawAny = false;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        // Strip comments only when '#' is at line start or preceded by whitespace, preserving '#RRGGBB'.
        for (size_t pos = 0; pos < line.size(); ++pos) {
            if (line[pos] == '#') {
                bool hexFollows = pos + 6 < line.size();
                if (hexFollows) {
                    for (size_t k = 1; k <= 6; ++k)
                        if (!std::isxdigit(static_cast<unsigned char>(line[pos + k]))) {
                            hexFollows = false;
                            break;
                        }
                }
                if (!hexFollows) {
                    line.resize(pos);
                    break;
                }
            }
        }
        line = trim(line);
        if (line.empty())
            continue;
        auto eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        std::string key = lower(trim(std::string_view(line).substr(0, eq)));
        std::string val = trim(std::string_view(line).substr(eq + 1));
        if (key == "version") {
            sawAny = true;
        } else if (key == "id") {
            pal.id = sanitizeId(val);
        } else if (key == "name") {
            std::string clean = sanitizeName(val);
            if (!clean.empty())
                pal.name = clean;
            sawAny = true;
        } else if (key == "animals") {
            std::istringstream cs(val);
            for (size_t i = 0; i < pal.animals.size(); ++i)
                if (parseColorTokenOrTriplet(cs, pal.animals[i]))
                    sawAny = true;
        } else if (key == "plants") {
            std::istringstream cs(val);
            for (size_t i = 0; i < pal.plants.size(); ++i)
                if (parseColorTokenOrTriplet(cs, pal.plants[i]))
                    sawAny = true;
        } else if (key == "nutrients") {
            std::istringstream cs(val);
            if (parseColorTokenOrTriplet(cs, pal.nutrients))
                sawAny = true;
        } else if (key == "accent") {
            std::istringstream cs(val);
            if (parseColorTokenOrTriplet(cs, pal.accent))
                sawAny = true;
        } else if (key == "water") {
            std::istringstream cs(val);
            Color w{};
            if (parseColorTokenOrTriplet(cs, w, 1.55f)) {
                pal.water = {clamp(w.r, .35f, 1.55f), clamp(w.g, .35f, 1.55f), clamp(w.b, .35f, 1.55f), 1.f};
                sawAny = true;
            }
        }
    }
    if (!sawAny)
        return std::nullopt;
    return pal;
}
std::vector<CustomPalette> listUserPalettes(const std::filesystem::path &baseDir) {
    std::vector<CustomPalette> list;
    std::error_code ec;
    auto dir = baseDir / "palettes";
    if (!std::filesystem::exists(dir, ec))
        return list;
    std::vector<std::filesystem::path> files;
    for (const auto &entry : std::filesystem::directory_iterator(dir, ec)) {
        if (ec)
            break;
        if (entry.is_regular_file() && entry.path().extension() == ".palette")
            files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    for (const auto &file : files) {
        auto text = readFileText(file);
        if (!text)
            continue;
        auto parsed = parseCustomPalette(*text);
        if (!parsed)
            continue;
        parsed->id = sanitizeId(file.stem().string());
        if (parsed->id.empty() || isBuiltinPaletteKey(parsed->id))
            continue;
        list.push_back(std::move(*parsed));
    }
    return list;
}
static std::string slugifyPaletteName(std::string_view name) {
    std::string out;
    bool prevDash = false;
    for (char ch : name) {
        unsigned char u = static_cast<unsigned char>(ch);
        if (std::isalnum(u)) {
            out.push_back(char(std::tolower(u)));
            prevDash = false;
        } else if (!out.empty() && !prevDash) {
            out.push_back('_');
            prevDash = true;
        }
        if (out.size() >= 28)
            break;
    }
    while (!out.empty() && out.back() == '_')
        out.pop_back();
    return out;
}
std::optional<CustomPalette> saveUserPalette(CustomPalette pal, bool forceNew,
                                             const std::filesystem::path &baseDir) {
    auto dir = baseDir / "palettes";
    pal.name = sanitizeName(pal.name);
    if (pal.name.empty())
        pal.name = "Custom Palette";
    std::string id = forceNew ? std::string{} : sanitizeId(pal.id);
    if (id.empty() || isBuiltinPaletteKey(id)) {
        auto existing = listUserPalettes(baseDir);
        auto idTaken = [&](const std::string &cand) {
            if (cand.empty() || isBuiltinPaletteKey(cand))
                return true;
            for (const auto &p : existing)
                if (p.id == cand)
                    return true;
            return false;
        };
        std::string slug = slugifyPaletteName(pal.name);
        if (slug.empty())
            slug = "custom";
        std::string cand = slug;
        int suffix = 2;
        while (idTaken(cand))
            cand = slug + "_" + std::to_string(suffix++);
        id = cand;
    }
    pal.id = id;
    if (!writeFileAtomic(dir / (id + ".palette"), serializeCustomPalette(pal)))
        return std::nullopt;
    return pal;
}
bool deleteUserPalette(const std::string &id, const std::filesystem::path &baseDir) {
    std::string clean = sanitizeId(id);
    if (clean.empty() || isBuiltinPaletteKey(clean))
        return false;
    std::error_code ec;
    return std::filesystem::remove(baseDir / "palettes" / (clean + ".palette"), ec) && !ec;
}
void loadUserPalettesIntoRegistry(const std::filesystem::path &baseDir) {
    setCustomPalettes(listUserPalettes(baseDir));
}
ResolvedGraphics resolveGraphics(const GraphicsConfig &cfg, int recommendedQuality) {
    int q = cfg.quality >= 0 ? std::clamp(cfg.quality, 0, 2) : std::clamp(recommendedQuality, 0, 2);
    int pct = cfg.renderScalePct > 0 ? std::clamp(cfg.renderScalePct, 50, 100) : (q == 0 ? 65 : q == 1 ? 80 : 100);
    bool lowSmokeLighting = cfg.smokeLighting < 0 ? q < 2 : cfg.smokeLighting == 0;
    int msaa = cfg.msaa < 0 ? (q >= 2 ? 4 : 1) : (cfg.msaa >= 4 ? 4 : cfg.msaa >= 2 ? 2 : 1);
    return {q, pct, pct / 100.f, cfg.bloom, lowSmokeLighting, msaa};
}
GraphicsConfig loadGraphicsConfig(const std::filesystem::path &baseDir) {
    GraphicsConfig cfg{};
    auto text = readFileText(baseDir / "graphics.cfg");
    if (!text)
        return cfg;
    std::istringstream in(*text);
    std::string line;
    while (std::getline(in, line)) {
        auto hashPos = line.find('#');
        if (hashPos != std::string::npos)
            line.resize(hashPos);
        auto eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        std::string key = lower(trim(line.substr(0, eq)));
        std::string val = lower(trim(line.substr(eq + 1)));
        if (key == "quality") {
            if (val == "auto")
                cfg.quality = -1;
            else if (val == "low")
                cfg.quality = 0;
            else if (val == "medium")
                cfg.quality = 1;
            else if (val == "high")
                cfg.quality = 2;
        } else if (key == "smoke_lighting") {
            if (val == "auto")
                cfg.smokeLighting = -1;
            else if (val == "low")
                cfg.smokeLighting = 0;
            else if (val == "high")
                cfg.smokeLighting = 1;
        } else if (key == "msaa") {
            if (val == "auto")
                cfg.msaa = -1;
            else if (val == "off" || val == "1" || val == "1x" || val == "0")
                cfg.msaa = 1;
            else if (val == "2" || val == "2x")
                cfg.msaa = 2;
            else if (val == "4" || val == "4x")
                cfg.msaa = 4;
        } else if (key == "render_scale") {
            if (val == "auto")
                cfg.renderScalePct = 0;
            else {
                try {
                    cfg.renderScalePct = std::clamp(std::stoi(val), 50, 100);
                } catch (...) {
                }
            }
        } else if (key == "bloom") {
            // Legacy Auto follows the new opt-in default.
            cfg.bloom = val == "on" || val == "true" || val == "1";
        } else if (key == "fps_limit") {
            if (val == "auto")
                cfg.fpsLimit = 0;
            else {
                try {
                    cfg.fpsLimit = std::clamp(std::stoi(val), 0, 240);
                } catch (...) {
                }
            }
        } else if (key == "ui_scale") {
            try {
                float s = std::stof(val);
                if (std::isfinite(s))
                    cfg.uiScale = clamp(s, .85f, 1.30f);
            } catch (...) {
            }
        }
    }
    return cfg;
}
bool saveGraphicsConfig(const GraphicsConfig &cfg, const std::filesystem::path &baseDir) {
    static constexpr std::array<const char *, 3> qNames{"low", "medium", "high"};
    std::ostringstream out;
    out << "# Digital Fish Tank graphics configuration (machine-local)\n";
    out << "quality = " << (cfg.quality < 0 ? "auto" : qNames[size_t(std::clamp(cfg.quality, 0, 2))]) << "\n";
    out << "smoke_lighting = "
        << (cfg.smokeLighting < 0    ? "auto"
            : cfg.smokeLighting == 0 ? "low"
                                     : "high")
        << "\n";
    out << "msaa = "
        << (cfg.msaa < 0    ? "auto"
            : cfg.msaa >= 4 ? "4x"
            : cfg.msaa >= 2 ? "2x"
                            : "off")
        << "\n";
    if (cfg.renderScalePct <= 0)
        out << "render_scale = auto\n";
    else
        out << "render_scale = " << std::clamp(cfg.renderScalePct, 50, 100) << "\n";
    out << "bloom = " << (cfg.bloom ? "on" : "off") << "\n";
    if (cfg.fpsLimit <= 0)
        out << "fps_limit = auto\n";
    else
        out << "fps_limit = " << std::clamp(cfg.fpsLimit, 15, 240) << "\n";
    out << "ui_scale = " << std::fixed << std::setprecision(2) << clamp(cfg.uiScale, .85f, 1.30f) << "\n";
    return writeFileAtomic(baseDir / "graphics.cfg", out.str());
}
} // namespace tank
