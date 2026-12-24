#pragma once
#include "math.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#if defined(__x86_64__) || defined(_M_X64) || defined(__SSE__) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
#include <xmmintrin.h>
#endif
namespace tank {
enum class SoundCue {
    GlassTap,
    FeedDrop,
    MedusaGong,
    Echolocation,
    DeepDrone,
    WhaleCall,
    IceResonance,
    Shakuhachi,
    WaterBedPreview,
    Trautonium,
    TrumpetMarine,
    GlassChoir,
    ReefCrackle,
    CaveDrops,
    IceFracture,
    VentBubbles,
    MarimbaRipple,
    TideChimes,
    FrondBrush,
    KelpFloats,
    BoneResonance,
    CanopyRain,
    CanopyWind,
    DistantBirds,
    LeafDrops,
    WindChimes,
    ContrabassFlute,
    Handpan,
    SilkHarmonics
};
enum class SoundClass {
    WaterBed = 0,
    DeepDrone,
    WhaleCall,
    IceResonance,
    Shakuhachi,
    Echolocation,
    MedusaGong,
    GlassTap,
    FeedDrop,
    Trautonium,
    TrumpetMarine,
    GlassChoir,
    ReefCrackle,
    CaveDrops,
    IceFracture,
    VentBubbles,
    MarimbaRipple,
    TideChimes,
    FrondBrush,
    KelpFloats,
    BoneResonance,
    CanopyRain,
    CanopyWind,
    DistantBirds,
    LeafDrops,
    WindChimes,
    ContrabassFlute,
    Handpan,
    SilkHarmonics,
    Count
};
inline constexpr int soundClassCount = int(SoundClass::Count);
inline constexpr uint32_t allSoundClassesMask = (1u << soundClassCount) - 1u;
inline constexpr uint32_t soundClassBit(SoundClass c) {
    return 1u << static_cast<unsigned>(c);
}
inline constexpr size_t soundBiomeCount = 11;
struct SoundClassInfo {
    SoundClass id;
    std::string_view key;
    std::string_view name;
    std::string_view subtitle;
    bool swellColumn;
    SoundCue cue;
    // Relative likelihood per biome. Zero omits the sound from that default mix.
    // User and medusa events use these entries only as enable flags.
    std::array<int, soundBiomeCount> weights;
};
inline constexpr std::array<SoundClassInfo, soundClassCount> soundClassCatalog{{
    {SoundClass::WaterBed,
     "water_bed",
     "Ocean Bed",
     "Water, pressure and drifting light",
     true,
     SoundCue::WaterBedPreview,
     {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}},
    {SoundClass::DeepDrone,
     "deep_drone",
     "Abyssal Drone",
     "A low swell in open fifths",
     true,
     SoundCue::DeepDrone,
     {22, 0, 26, 14, 0, 0, 24, 0, 0, 0, 28}},
    {SoundClass::WhaleCall,
     "whale_call",
     "Whale Call",
     "Six calls from across the water",
     true,
     SoundCue::WhaleCall,
     {30, 24, 18, 12, 0, 0, 32, 0, 0, 12, 24}},
    {SoundClass::IceResonance,
     "ice_resonance",
     "Sub-Ice Resonance",
     "Slow descending pressure sweep",
     true,
     SoundCue::IceResonance,
     {10, 32, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
    {SoundClass::Shakuhachi,
     "shakuhachi",
     "Shakuhachi Whisper",
     "Air across a bamboo bore",
     true,
     SoundCue::Shakuhachi,
     {23, 18, 18, 18, 0, 29, 8, 0, 10, 0, 12}},
    {SoundClass::Echolocation,
     "echolocation",
     "Echolocation Clicks",
     "Distant pulses drawing closer",
     false,
     SoundCue::Echolocation,
     {1, 21, 24, 20, 0, 12, 1, 0, 0, 0, 18}},
    {SoundClass::MedusaGong,
     "medusa_gong",
     "Medusa Gong",
     "Bronze bloom on a bell stroke",
     false,
     SoundCue::MedusaGong,
     {1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0}},
    {SoundClass::GlassTap,
     "glass_tap",
     "Glass Tap Ting",
     "A tap coloured by the habitat",
     false,
     SoundCue::GlassTap,
     {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}},
    {SoundClass::FeedDrop,
     "feed_drop",
     "Feeding Shimmer",
     "A bloom of sound as food falls",
     false,
     SoundCue::FeedDrop,
     {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}},
    {SoundClass::Trautonium,
     "trautonium",
     "Trautonium",
     "Sliding reed and low subharmonics",
     true,
     SoundCue::Trautonium,
     {15, 0, 44, 18, 0, 0, 15, 0, 0, 0, 22}},
    {SoundClass::TrumpetMarine,
     "trumpet_marine",
     "Trumpet Marine",
     "Bowed harmonics and a buzzing bridge",
     true,
     SoundCue::TrumpetMarine,
     {0, 0, 30, 38, 0, 0, 21, 0, 0, 0, 28}},
    {SoundClass::GlassChoir,
     "glass_choir",
     "Glass Armonica",
     "Spun crystal bowls in shifting phrases",
     true,
     SoundCue::GlassChoir,
     {0, 26, 0, 0, 30, 19, 0, 0, 48, 22, 18}},
    {SoundClass::ReefCrackle,
     "reef_crackle",
     "Reef Crackle",
     "Scattered snaps among the coral",
     false,
     SoundCue::ReefCrackle,
     {0, 0, 0, 0, 44, 0, 0, 0, 0, 0, 0}},
    {SoundClass::CaveDrops,
     "cave_drops",
     "Cavern Drops",
     "Hollow drops and their reflections",
     false,
     SoundCue::CaveDrops,
     {0, 0, 0, 80, 16, 24, 0, 0, 0, 0, 16}},
    {SoundClass::IceFracture,
     "ice_fracture",
     "Ice Fracture",
     "A fine crack trails into a creak",
     false,
     SoundCue::IceFracture,
     {0, 79, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
    {SoundClass::VentBubbles,
     "vent_bubbles",
     "Vent Bubbles",
     "Gas escaping a volcanic fissure",
     false,
     SoundCue::VentBubbles,
     {0, 0, 76, 0, 0, 0, 0, 0, 0, 0, 0}},
    {SoundClass::MarimbaRipple,
     "marimba_ripple",
     "Marimba Ripple",
     "Soft wooden bars in rippling phrases",
     true,
     SoundCue::MarimbaRipple,
     {0, 0, 0, 0, 70, 0, 0, 0, 0, 0, 0}},
    {SoundClass::TideChimes,
     "tide_chimes",
     "Tide Chimes",
     "A scattering of high glass notes",
     false,
     SoundCue::TideChimes,
     {0, 0, 0, 0, 40, 0, 0, 0, 0, 0, 0}},
    {SoundClass::FrondBrush,
     "frond_brush",
     "Frond Brush",
     "Blades brushing as the swell turns",
     true,
     SoundCue::FrondBrush,
     {0, 0, 0, 0, 0, 52, 0, 0, 0, 0, 0}},
    {SoundClass::KelpFloats,
     "kelp_floats",
     "Kelp Floats",
     "A hollow knock and a soft reply",
     false,
     SoundCue::KelpFloats,
     {0, 0, 0, 0, 0, 64, 0, 0, 0, 0, 0}},
    {SoundClass::BoneResonance,
     "bone_resonance",
     "Bone Resonance",
     "A low creak and a hollow answering tone",
     true,
     SoundCue::BoneResonance,
     {0, 0, 0, 0, 0, 0, 16, 0, 0, 0, 0}},
    {SoundClass::CanopyRain,
     "canopy_rain",
     "Canopy Rain",
     "Rain pattering on the surface",
     true,
     SoundCue::CanopyRain,
     {0, 0, 0, 0, 0, 0, 0, 58, 0, 0, 0}},
    {SoundClass::CanopyWind,
     "canopy_wind",
     "Canopy Wind",
     "Muted gusts in the branches",
     true,
     SoundCue::CanopyWind,
     {0, 0, 0, 0, 0, 0, 0, 42, 0, 0, 0}},
    {SoundClass::DistantBirds,
     "distant_birds",
     "Distant Birds",
     "Soft calls through the water",
     false,
     SoundCue::DistantBirds,
     {0, 0, 0, 0, 0, 0, 0, 38, 0, 0, 0}},
    {SoundClass::LeafDrops,
     "leaf_drops",
     "Leaf Drops",
     "Drops falling from the canopy",
     false,
     SoundCue::LeafDrops,
     {0, 0, 0, 0, 0, 0, 0, 62, 0, 0, 0}},
    {SoundClass::WindChimes,
     "wind_chimes",
     "Wind Chimes",
     "Bamboo, glass and bronze in the breeze",
     false,
     SoundCue::WindChimes,
     {0, 0, 0, 0, 0, 0, 0, 30, 0, 0, 0}},
    {SoundClass::ContrabassFlute,
     "contrabass_flute",
     "Contrabass Flute",
     "A distant harmonic whisper on the current",
     true,
     SoundCue::ContrabassFlute,
     {0, 0, 0, 0, 0, 0, 0, 0, 0, 54, 0}},
    {SoundClass::Handpan,
     "handpan",
     "Handpan Drift",
     "Brushed harmonic shells in open fifths",
     true,
     SoundCue::Handpan,
     {0, 0, 0, 0, 0, 0, 0, 0, 0, 24, 0}},
    {SoundClass::SilkHarmonics,
     "silk_harmonics",
     "Silk Harmonics",
     "Sparse string harmonics in the light",
     false,
     SoundCue::SilkHarmonics,
     {0, 0, 0, 0, 0, 0, 0, 0, 0, 56, 0}},
}};
inline constexpr SoundClass soundClassForCue(SoundCue cue) {
    for (const auto &sc : soundClassCatalog)
        if (sc.cue == cue)
            return sc.id;
    return SoundClass::WaterBed;
}
inline constexpr uint32_t defaultSoundMask(int biome) {
    uint32_t mask = 0;
    for (const auto &sc : soundClassCatalog)
        if (sc.weights[std::clamp(biome, 0, int(sc.weights.size()) - 1)] > 0)
            mask |= soundClassBit(sc.id);
    return mask;
}
inline constexpr std::array<float, 8> tideScaleHz = {329.63f, 392.f, 440.f, 493.88f,
                                                     587.33f, 659.25f, 783.99f, 880.f};

enum class SoundTheme { Acoustic, Synthesizer, Sakura };
struct ThemeInfo {
    SoundTheme id;
    const char *key, *label, *overrideKey;
};
inline constexpr std::array soundThemes{
    ThemeInfo{SoundTheme::Acoustic, "acoustic", "Acoustic", "sound_override"},
    ThemeInfo{SoundTheme::Synthesizer, "synthesizer", "Synthesizer", "synth_override"},
    ThemeInfo{SoundTheme::Sakura, "sakura", "Sakura", "sakura_override"},
};
inline constexpr std::optional<SoundTheme> parseSoundTheme(std::string_view key) {
    for (const auto &theme : soundThemes)
        if (key == theme.key)
            return theme.id;
    return {};
}

enum class SynthPatch {
    Horizon,
    Undertow,
    Haze,
    Solitude,
    Cathedral,
    Mirage,
    Elegy,
    Faultline,
    Vesper,
    Glint,
    Wayfarer,
    Starlight,
    Prism,
    Afterglow,
    Velvet,
    Rain,
    Pearls,
    Compass,
    GlassPulse,
    FeedingBloom,
    Halo,
    Count
};
inline constexpr uint32_t soundClassBit(SynthPatch patch) {
    return 1u << unsigned(patch);
}
struct SynthInfo {
    SynthPatch id;
    std::string_view key, name, subtitle;
    bool swellColumn;
    std::array<int, soundBiomeCount> weights;
};
// The beds and interactions use enable flags. Other weights choose a single
// foreground phrase or a detail in the space between phrases.
inline constexpr std::array<SynthInfo, size_t(SynthPatch::Count)> synthCatalog{{
    {SynthPatch::Horizon,
     "horizon",
     "Horizon",
     "Slow waves of detuned strings",
     true,
     {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}},
    {SynthPatch::Undertow,
     "undertow",
     "Undertow",
     "A shifting sub-bass and octave",
     true,
     {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}},
    {SynthPatch::Haze,
     "haze",
     "Haze",
     "Soft stereo air through moving filters",
     true,
     {1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1}},
    {SynthPatch::Solitude,
     "solitude",
     "Solitude",
     "Bending brass with a singing edge",
     true,
     {100, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
    {SynthPatch::Cathedral,
     "cathedral",
     "Cathedral",
     "Voices opening from oo to ah",
     true,
     {0, 0, 0, 100, 0, 0, 0, 0, 0, 0, 0}},
    {SynthPatch::Mirage, "mirage", "Mirage", "A breathy, wandering reed", true, {0, 0, 0, 0, 0, 100, 0, 0, 0, 0, 0}},
    {SynthPatch::Elegy,
     "elegy",
     "Elegy",
     "Low bowed tones and a faltering vibrato",
     true,
     {0, 0, 0, 0, 0, 0, 100, 0, 0, 0, 100}},
    {SynthPatch::Faultline,
     "faultline",
     "Faultline",
     "A growling sweep below the vents",
     true,
     {0, 0, 100, 0, 0, 0, 0, 0, 0, 0, 0}},
    {SynthPatch::Vesper,
     "vesper",
     "Vesper",
     "A soft lead with a floating octave",
     true,
     {0, 65, 0, 0, 40, 0, 0, 60, 0, 26, 0}},
    {SynthPatch::Glint,
     "glint",
     "Glint",
     "Overtones rising in shifting waves",
     true,
     {0, 0, 0, 0, 0, 0, 0, 0, 100, 0, 0}},
    {SynthPatch::Wayfarer,
     "wayfarer",
     "Wayfarer",
     "Warm breathy pipes over a fifth drone",
     true,
     {0, 0, 0, 0, 0, 0, 0, 0, 0, 100, 0}},
    {SynthPatch::Starlight,
     "starlight",
     "Starlight",
     "Distant pairs of silver bells",
     false,
     {55, 30, 45, 62, 35, 45, 65, 28, 50, 32, 52}},
    {SynthPatch::Prism,
     "prism",
     "Prism",
     "Split harmonics hanging under ice",
     false,
     {0, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
    {SynthPatch::Afterglow,
     "afterglow",
     "Afterglow",
     "A skipping analogue arpeggio",
     false,
     {0, 0, 0, 0, 100, 0, 0, 0, 0, 0, 0}},
    {SynthPatch::Velvet,
     "velvet",
     "Velvet",
     "Electric piano with a soft tine attack",
     false,
     {0, 0, 0, 0, 0, 0, 0, 100, 0, 0, 0}},
    {SynthPatch::Rain,
     "neon_rain",
     "Neon Rain",
     "Scattered pulses across the water",
     false,
     {18, 0, 30, 12, 30, 54, 0, 60, 0, 0, 22}},
    {SynthPatch::Pearls,
     "pearls",
     "Pearls",
     "Hollow plucks with a wooden attack",
     false,
     {0, 0, 0, 18, 38, 58, 0, 36, 0, 26, 0}},
    {SynthPatch::Compass,
     "compass",
     "Compass",
     "Muted tide pulses weaving through echo",
     false,
     {0, 0, 0, 0, 0, 0, 0, 0, 0, 88, 0}},
    {SynthPatch::GlassPulse,
     "glass_pulse",
     "Glass Pulse",
     "A tuned reply to a glass tap",
     false,
     {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}},
    {SynthPatch::FeedingBloom,
     "feeding_bloom",
     "Feeding Bloom",
     "A rising chord as food falls",
     false,
     {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}},
    {SynthPatch::Halo,
     "halo",
     "Medusa Halo",
     "A luminous ring on a bell stroke",
     false,
     {1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0}},
}};

enum class SakuraVoice {
    Matsukaze,
    ShoBed,
    KotoArpeggio,
    KotoMelody,
    ShakuOtsu,
    ShakuKan,
    ShakuDaikan,
    ShakuHonkyoku,
    KotoHarmonics,
    Suikinkutsu,
    OrinBell,
    ShishiOdoshi,
    TaikoPulse,
    KotoPlucks,
    FurinChime,
    GlassTap,
    FeedDrop,
    MedusaGong,
    Count
};
inline constexpr uint32_t soundClassBit(SakuraVoice voice) {
    return 1u << unsigned(voice);
}
struct SakuraInfo {
    SakuraVoice id;
    std::string_view key, name, subtitle;
    bool swellColumn;
    std::array<int, soundBiomeCount> weights;
};
// Beds (Matsukaze, ShoBed) and tank interactions use enable flags.
// Other positive weights balance foreground koto/shakuhachi hooks and sparse Zen accents per biome.
inline constexpr std::array<SakuraInfo, size_t(SakuraVoice::Count)> sakuraCatalog{{
    {SakuraVoice::Matsukaze,
     "matsukaze",
     "Matsukaze Air",
     "Subtle habitat water, trickle and bamboo breeze",
     true,
     {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}},
    {SakuraVoice::ShoBed,
     "sho_bed",
     "Sho Mist",
     "Distant bamboo mouth-organ fifths in the haze",
     true,
     {0, 1, 0, 1, 0, 0, 1, 0, 0, 1, 1}},
    {SakuraVoice::KotoArpeggio,
     "koto_arpeggio",
     "Koto Arpeggio",
     "Flowing silk arpeggios, sararin sweeps and kakite",
     true,
     {48, 34, 18, 32, 64, 50, 22, 46, 56, 50, 26}},
    {SakuraVoice::KotoMelody,
     "koto_melody",
     "Koto Melody",
     "Unhurried lyrical phrases with oshide bends",
     true,
     {34, 26, 36, 36, 40, 40, 34, 42, 30, 36, 36}},
    {SakuraVoice::ShakuOtsu,
     "shaku_otsu",
     "Shakuhachi Otsu",
     "Deep lower-register bamboo with meri, yuri and suri",
     true,
     {50, 0, 56, 48, 0, 44, 58, 32, 0, 34, 54}},
    {SakuraVoice::ShakuKan,
     "shaku_kan",
     "Shakuhachi Kan",
     "Singing middle-register melodies with suriage",
     true,
     {22, 48, 0, 30, 50, 36, 0, 44, 48, 42, 24}},
    {SakuraVoice::ShakuDaikan,
     "shaku_daikan",
     "Shakuhachi Daikan",
     "Soaring upper-register overblown crystal phrases",
     true,
     {0, 40, 0, 0, 28, 0, 0, 0, 34, 16, 0}},
    {SakuraVoice::ShakuHonkyoku,
     "shaku_honkyoku",
     "Honkyoku Breath",
     "Solo muraiki, korokoro, tamane and karakara hooks",
     true,
     {30, 22, 42, 34, 12, 28, 46, 22, 18, 24, 42}},
    {SakuraVoice::KotoHarmonics,
     "koto_harmonics",
     "Koto Harmonics",
     "Moonlit octave silk flageolets in the stillness",
     true,
     {18, 48, 0, 22, 32, 24, 30, 22, 42, 34, 28}},
    {SakuraVoice::Suikinkutsu,
     "suikinkutsu",
     "Suikinkutsu",
     "Subterranean water-harp drops in a buried jar",
     false,
     {54, 42, 0, 46, 34, 40, 0, 54, 34, 38, 34}},
    {SakuraVoice::OrinBell,
     "orin_bell",
     "Orin Temple Bell",
     "Hand-hammered bronze singing bell with soft tap",
     false,
     {28, 40, 26, 40, 14, 20, 48, 22, 26, 32, 44}},
    {SakuraVoice::ShishiOdoshi,
     "shishi_odoshi",
     "Shishi-odoshi",
     "Hollow bamboo water-rocker tipping onto stone",
     false,
     {0, 0, 0, 0, 0, 42, 0, 52, 0, 0, 0}},
    {SakuraVoice::TaikoPulse,
     "taiko_pulse",
     "Distant Taiko",
     "Deep ceremonial skin pulse echoing in the dark",
     false,
     {0, 0, 58, 36, 0, 0, 42, 0, 0, 0, 44}},
    {SakuraVoice::KotoPlucks,
     "koto_plucks",
     "Sparse Koto Drops",
     "Isolated silk plucks answering across the silence",
     false,
     {44, 38, 32, 36, 48, 42, 30, 40, 44, 42, 36}},
    {SakuraVoice::FurinChime,
     "furin_chime",
     "Furin Wind Bell",
     "Delicate Edo glass and iron chime in the breeze",
     false,
     {0, 46, 0, 0, 48, 0, 0, 34, 40, 0, 0}},
    {SakuraVoice::GlassTap,
     "sakura_tap",
     "Bamboo Tap",
     "Tuned bamboo and stone reply to a glass tap",
     false,
     {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}},
    {SakuraVoice::FeedDrop,
     "sakura_feed",
     "Koto Ripples",
     "Modal koto arpeggio ripples as food falls",
     false,
     {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}},
    {SakuraVoice::MedusaGong,
     "sakura_gong",
     "Temple Bonsho",
     "Solemn distant bronze temple bell",
     false,
     {0, 0, 22, 0, 0, 0, 26, 0, 0, 0, 0}},
}};

// Keep a spare tag for automatic acoustic selection. As more themes are
// added the spare bits come from the unused high end of the mixer mask.
inline constexpr unsigned themeShift = 32 - std::bit_width(unsigned(soundThemes.size()));
struct MixerRow {
    std::string_view key, name, subtitle;
    bool swellColumn;
};
template <class T, size_t N> constexpr auto mixerRows(const std::array<T, N> &catalog) {
    static_assert(N <= themeShift);
    std::array<MixerRow, N> rows{};
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto &c = catalog[i];
        rows[size_t(c.id)] = {c.key, c.name, c.subtitle, c.swellColumn};
    }
    return rows;
}
inline constexpr auto acousticRows = mixerRows(soundClassCatalog);
inline constexpr auto synthRows = mixerRows(synthCatalog);
inline constexpr auto sakuraRows = mixerRows(sakuraCatalog);
inline constexpr std::span<const MixerRow> soundRows(SoundTheme theme) {
    if (theme == SoundTheme::Synthesizer)
        return synthRows;
    if (theme == SoundTheme::Sakura)
        return sakuraRows;
    return acousticRows;
}
inline constexpr uint32_t allSounds(SoundTheme theme) {
    return (1u << soundRows(theme).size()) - 1;
}
inline constexpr uint32_t defaultSoundMask(int biome, SoundTheme theme) {
    if (theme == SoundTheme::Acoustic)
        return defaultSoundMask(biome);
    uint32_t mask = 0;
    int idx = std::clamp(biome, 0, int(soundBiomeCount) - 1);
    if (theme == SoundTheme::Sakura) {
        for (const auto &sc : sakuraCatalog)
            if (sc.weights[idx] > 0)
                mask |= soundClassBit(sc.id);
        return mask;
    }
    for (const auto &sc : synthCatalog)
        if (sc.weights[idx] > 0)
            mask |= soundClassBit(sc.id);
    return mask;
}
struct SoundEvent {
    SoundCue cue = SoundCue::GlassTap;
    float pan{}; // -1 (left) to +1 (right)
    float intensity{1};
    float size{1}; // Creature scale (e.g. medusa size pitches the gong)
    bool preview = false;
    SynthPatch patch = SynthPatch::Count;
    SakuraVoice sakuraVoice = SakuraVoice::Count;
};
class SoundscapeEngine {
  public:
    explicit SoundscapeEngine(float sampleRate = 48000.f, uint32_t seed = 42);
    ~SoundscapeEngine();
    void setMix(SoundTheme theme, uint32_t mask);
    void setScoreSeed(uint32_t seed);
    void previewPatch(SynthPatch patch);
    void previewSakura(SakuraVoice voice);
    void setEnabled(bool enabled);
    void setPaused(bool paused);
    void setVolume(float volume);
    void setClassMask(uint32_t mask);
    uint32_t classMask() const {
        uint32_t value = enabledClasses.load(std::memory_order_relaxed);
        return value == automaticMask ? defaultSoundMask(envBiome.load(std::memory_order_relaxed))
                                      : value & maskBits;
    }
    void setStartupFadeSeconds(float seconds);
    void setEnvironment(float currentStrength, float calmness, int biome = 0, V2 schoolRush = {});
    // Lock-free event submission from the main / simulation thread.
    void trigger(SoundCue cue, float pan = 0.f, float intensity = 1.f, float size = 1.f,
                 bool preview = false);
    // Auditions any sound class immediately (even if disabled in classMask).
    void previewClass(SoundClass cls);
    // Lock-free, allocation-free stereo float render for the audio callback or offline WAV export.
    void render(float *interleavedStereo, size_t frames);
    float sampleRate() const { return sr; }

  private:
    struct Svf {
        float ic1eq{}, ic2eq{};
        float cachedCutoff{-1.f}, cachedQ{-1.f}, cachedSr{-1.f};
        float k{1.f}, a1{1.f}, a2{}, a3{};
        void setParams(float cutoffHz, float q, float sampleRate);
        void stepPrepared(float v0, float &lp, float &bp, float &hp);
        void step(float v0, float cutoffHz, float q, float sampleRate, float &lp, float &bp, float &hp);
        void stepControl(float v0, float cutoffHz, float q, float sampleRate, bool update, float &lp, float &bp,
                         float &hp);
    };
    struct Allpass {
        std::array<float, 512> buf{};
        size_t delay = 149, idx = 0;
        float step(float x, float g);
    };
    struct UnderwaterReverb {
        Allpass apL1, apL2, apR1, apR2;
        std::array<std::array<float, 8192>, 4> lines{};
        std::array<size_t, 4> baseDelay{1777, 2357, 3209, 4271};
        std::array<size_t, 4> writeIdx{};
        std::array<float, 4> dampState{};
        std::array<float, 4> lfoPhase{0.f, 1.4f, 2.9f, 4.7f};
        std::array<float, 4> modVal{}, modStep{};
        uint32_t modTick{};
        void init(float sampleRate);
        void process(float inL, float inR, float &outL, float &outR, float sampleRate, float damp = .32f,
                     float fb = .855f, float modDepth = 5.5f, float cavern = 0.f);
    };
    struct ShakuSegment {
        float tStart{}, tEnd{};
        float freqStart{}, freqEnd{};
        float tonePeak{.85f};
        float breathAmt{1.f};
        float graceRatio{0.f}; // >0 for delicate 'atari' finger-grace ornament
    };
    struct Strike {
        float start{}, frequency{}, strength{}, hold{}, release{};
    };
    struct Voice {
        bool active = false;
        bool preview = false;
        int biome = 0;
        uint32_t classBit{};
        SoundCue cue = SoundCue::GlassTap;
        float age{}, duration{1}, pan{}, gain{}, freq{220}, paramA{}, paramB{}, paramC{};
        std::array<float, 8> phases{};
        int style{};
        float colour{}, breath{}, release{1.f};
        float oscillate(size_t index, float hz, float invSr);
        Svf filterA, filterB, filterC;
        int clickCount{}, clicksLeft{};
        float clickTimer{}, clickInterval{};
        std::array<Strike, 10> strikes{};
        int strikeCount{};
        // Waveguide bore + jet delay lines & multi-gesture phrase for shakuhachi.
        std::array<float, 1024> bore{};
        std::array<float, 512> jet{};
        size_t boreIdx = 0, jetIdx = 0;
        float boreLp{}, dcX{}, dcY{}, lastPitch{293.66f};
        std::array<ShakuSegment, 3> segments{};
        int segmentCount{};
    };
    static constexpr size_t queueSize = 64;
    static constexpr size_t maxVoices = 12;
    static constexpr uint32_t controlStride = 32;
    float sr = 48000.f;
    uint32_t rng = 0x9e3779b9u;
    std::array<SoundEvent, queueSize> queue{};
    std::atomic<size_t> qHead{0}, qTail{0};
    std::atomic<bool> enabled{true}, paused{false};
    std::atomic<float> targetVolume{.65f}, envCurrent{1.f}, envCalmness{1.f};
    std::atomic<int> envBiome{0};
    std::atomic<float> rushLeft{}, rushRight{};
    struct Synthesizer;
    std::unique_ptr<Synthesizer> synth;
    struct Sakura;
    std::unique_ptr<Sakura> sakura;
    std::atomic<uint32_t> scoreSeed{};
    // Publish theme and switches together so the audio thread never interprets
    // one catalogue's bits using the other catalogue.
    static constexpr uint32_t maskBits = (1u << themeShift) - 1;
    static constexpr uint32_t automaticMask = ~0u;
    std::atomic<uint32_t> enabledClasses{automaticMask};
    std::atomic<float> startupFadeSec{8.0f};
    uint32_t acousticMask{};
    SoundTheme selected = SoundTheme::Acoustic;
    struct ThemeFade {
        std::array<float, soundThemes.size()> levels{}, from{};
        uint32_t elapsed{};
        void start(SoundTheme theme, bool immediate);
        void advance(SoundTheme theme, uint32_t duration);
        float operator[](SoundTheme theme) const { return levels[size_t(theme)]; }
    } musicFade, eventFade;
    float smoothGain{};
    float smoothBedGain{1.f};
    float startupAge{0.f};
    float bedPreviewAge{-1.f};
    float smoothCurrent{1.f}, smoothCalm{1.f};
    V2 smoothRush{}, ctrlRush{};
    // Deviations from the Deep. Snapshot the audible mix when a morph is interrupted.
    std::array<float, soundBiomeCount - 1> room{}, fromRoom{};
    int activeBiome{-1};
    uint32_t morphFrame{}, directorFrames{}, controlFrame{};
    bool bedControlReady{false};
    float ctrlTideA{}, ctrlOceanTide{1.f}, ctrlSubShift{}, ctrlSubScale{1.f}, ctrlSubBlend{};
    float ctrlSway{}, ctrlLowWeight{}, ctrlMidWeight{}, ctrlSilkAmt{}, ctrlWash{1.f}, ctrlSilkRev{1.f};
    float ctrlRevDamp{.32f}, ctrlRevFb{.855f}, ctrlRevMod{5.5f}, ctrlWetMix{.88f};
    float drift{}, driftStart{}, driftTarget{}, driftAge{}, driftDuration{};
    std::array<int, 6> whaleBag{0, 1, 2, 3, 4, 5};
    int whaleLeft{}, lastWhale{-1};
    // Pink noise state (Paul Kellet) + slowly evolving deep ocean water bed filters.
    std::array<float, 7> pinkL{}, pinkR{};
    Svf bedLowL, bedLowR, bedMidL, bedMidR, bedHighL, bedHighR;
    // Open Voyage submerged hydrophone eddy filters and soft fin-sweep liquid-pocket gurgle state.
    struct GurgleGrain {
        float age{}, dur{.14f}, freq{240.f}, amp{}, phase{}, panL{.5f}, panR{.5f};
        Svf svf;
    };
    Svf voyageEddyL, voyageEddyR, voyageVeilL, voyageVeilR;
    std::array<GurgleGrain, 2> gurgleGrains{};
    V2 finBase{}, finSweep{};
    float eddyPhase1{}, eddyPhase2{.9f}, eddyPhase3{2.1f};
    float ctrlEddyCutL{180.f}, ctrlEddyCutR{190.f}, ctrlEddyQL{2.f}, ctrlEddyQR{2.f};
    float ctrlEddyBurbleL{.5f}, ctrlEddyBurbleR{.5f}, ctrlVeilCutL{430.f}, ctrlVeilCutR{430.f};
    float gurgleTimer{.08f};
    uint32_t gurgleSeq{};
    float bedPhase1{}, bedPhase2{}, bedPhase3{}, bedPhase4{}, bedPhase5{}, bedPhase6{};
    float subPhase1{}, subPhase2{}, subPhase3{};
    float iceSubPhase1{}, iceSubPhase2{}, iceSubPhase3{};
    // Autonomous "never busy" director timers.
    float swellTimer{11.f}, snippetTimer{28.f}, gongCooldown{0.f};
    int lastSwellKind{-1}, lastSnippetKind{-1}, lastShakuStyle{-1};
    int lastGlassPitch{-1}, lastGlassShape{-1}, lastChimeRoot{-1}, lastMarimbaRoot{-1};
    int lastWindMaterial{-1}, lastWindPattern{-1};
    int lastDroneFluteStyle{-1}, lastHandpanShape{-1}, lastSilkRoot{-1};
    std::array<Voice, maxVoices> voices{};
    UnderwaterReverb reverb;
    float dcInL{}, dcOutL{}, dcInR{}, dcOutR{};
    float nextRandom();
    float nextPink(std::array<float, 7> &b);
    void enqueue(SoundEvent event);
    void drainQueue(uint32_t mask);
    void spawnVoice(const SoundEvent &ev);
    void updateDirector(float dt, uint32_t mask);
    void changeBiome(int biome);
    void prepareWhale(Voice &v, float intensity);
    float singWhale(Voice &v, float u, float invSr, bool controlTick);
    void prepareRipple(Voice &v, float intensity);
    void prepareWindChimes(Voice &v, float intensity);
    void prepareTideFlute(Voice &v, int style, float pace);
    void prepareGlassArmonica(Voice &v, float intensity, bool preview);
    void prepareContrabassFlute(Voice &v, float intensity, bool preview);
    void prepareHandpan(Voice &v, float intensity, bool preview);
    void prepareSilkHarmonics(Voice &v, float intensity);
    float playRipple(const Voice &v) const;
    float playGlassArmonica(Voice &v, float invSr, bool controlTick);
    float playContrabassFlute(Voice &v, float invSr, bool controlTick);
    float playHandpan(Voice &v, float invSr);
    float playSilkHarmonics(Voice &v, float invSr);
    float playInstrument(Voice &v, float u, float invSr, bool controlTick);
};

// Flushes tiny values well above the IEEE-754 float subnormal threshold (~1.18e-38)
// so recursive filter/reverb states never drift into denormal arithmetic.
inline float flushDenormal(float x) {
    return std::abs(x) < 1e-24f ? 0.f : x;
}

// Fast exponential decay that avoids libm underflow/subnormal slow paths for large x.
inline float decayExp(float x) {
    return x >= 32.f ? 0.f : std::exp(-x);
}

// Enables hardware flush-to-zero (FTZ) and denormals-are-zero (DAZ) for the current scope,
// restoring the caller's floating-point control register on exit.
class ScopedFlushDenormals {
  public:
    ScopedFlushDenormals() {
#if defined(__x86_64__) || defined(_M_X64) || defined(__SSE3__)
        saved = _mm_getcsr();
        _mm_setcsr(saved | 0x8040u); // FTZ (bit 15) + DAZ (bit 6)
#elif defined(__SSE__) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
        saved = _mm_getcsr();
        _mm_setcsr(saved | 0x8000u); // FTZ (bit 15)
#elif defined(__aarch64__) && !defined(_MSC_VER)
        __asm__ __volatile__("mrs %0, fpcr" : "=r"(saved));
        uint64_t next = saved | (1ull << 24); // FZ (bit 24)
        __asm__ __volatile__("msr fpcr, %0" : : "r"(next));
#endif
    }
    ~ScopedFlushDenormals() {
#if defined(__x86_64__) || defined(_M_X64) || defined(__SSE3__) || defined(__SSE__) || \
    (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
        _mm_setcsr(saved);
#elif defined(__aarch64__) && !defined(_MSC_VER)
        __asm__ __volatile__("msr fpcr, %0" : : "r"(saved));
#endif
    }
    ScopedFlushDenormals(const ScopedFlushDenormals &) = delete;
    ScopedFlushDenormals &operator=(const ScopedFlushDenormals &) = delete;

  private:
#if defined(__x86_64__) || defined(_M_X64) || defined(__SSE3__) || defined(__SSE__) || \
    (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
    unsigned int saved{};
#elif defined(__aarch64__) && !defined(_MSC_VER)
    uint64_t saved{};
#endif
};

// Lock-free single-producer / single-consumer ring buffer for interleaved stereo float frames.
class AudioRingBuffer {
  public:
    AudioRingBuffer() = default;
    explicit AudioRingBuffer(size_t minFrames) { reset(minFrames); }
    AudioRingBuffer(const AudioRingBuffer &) = delete;
    AudioRingBuffer &operator=(const AudioRingBuffer &) = delete;

    void reset(size_t minFrames) {
        size_t cap = 64;
        while (cap < minFrames)
            cap <<= 1;
        capFrames = cap;
        mask = cap - 1;
        data.assign(cap * 2, 0.f);
        writeFrame.store(0, std::memory_order_relaxed);
        readFrame.store(0, std::memory_order_relaxed);
    }

    void clear() {
        capFrames = 0;
        mask = 0;
        data.clear();
        writeFrame.store(0, std::memory_order_relaxed);
        readFrame.store(0, std::memory_order_relaxed);
    }

    size_t capacity() const { return capFrames; }

    size_t availableRead() const {
        const size_t w = writeFrame.load(std::memory_order_acquire);
        const size_t r = readFrame.load(std::memory_order_acquire);
        return w - r;
    }

    size_t availableWrite() const {
        const size_t w = writeFrame.load(std::memory_order_acquire);
        const size_t r = readFrame.load(std::memory_order_acquire);
        return capFrames - (w - r);
    }

    // Producer-only: copies up to `frames` stereo frames into the buffer.
    size_t write(const float *interleavedStereo, size_t frames) {
        if (!interleavedStereo || frames == 0 || capFrames == 0)
            return 0;
        const size_t w = writeFrame.load(std::memory_order_relaxed);
        const size_t r = readFrame.load(std::memory_order_acquire);
        const size_t space = capFrames - (w - r);
        const size_t count = std::min(frames, space);
        if (count == 0)
            return 0;
        const size_t idx = w & mask;
        const size_t first = std::min(count, capFrames - idx);
        std::memcpy(data.data() + idx * 2, interleavedStereo, first * 2 * sizeof(float));
        if (count > first)
            std::memcpy(data.data(), interleavedStereo + first * 2, (count - first) * 2 * sizeof(float));
        writeFrame.store(w + count, std::memory_order_release);
        return count;
    }

    // Consumer-only: copies up to `frames` stereo frames out of the buffer.
    size_t read(float *interleavedStereo, size_t frames) {
        if (!interleavedStereo || frames == 0 || capFrames == 0)
            return 0;
        const size_t r = readFrame.load(std::memory_order_relaxed);
        const size_t w = writeFrame.load(std::memory_order_acquire);
        const size_t avail = w - r;
        const size_t count = std::min(frames, avail);
        if (count == 0)
            return 0;
        const size_t idx = r & mask;
        const size_t first = std::min(count, capFrames - idx);
        std::memcpy(interleavedStereo, data.data() + idx * 2, first * 2 * sizeof(float));
        if (count > first)
            std::memcpy(interleavedStereo + first * 2, data.data(), (count - first) * 2 * sizeof(float));
        readFrame.store(r + count, std::memory_order_release);
        return count;
    }

  private:
    size_t capFrames = 0;
    size_t mask = 0;
    std::vector<float> data;
    alignas(64) std::atomic<size_t> writeFrame{0};
    alignas(64) std::atomic<size_t> readFrame{0};
};

// Writes an interleaved stereo 16-bit PCM WAV file for offline auditioning/testing.
bool writeWavStereo(const std::string &path, const float *interleavedStereo, size_t frames, int sampleRate);
} // namespace tank
