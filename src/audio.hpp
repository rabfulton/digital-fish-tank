#pragma once
#include "math.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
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
    WindChimes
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
    Count
};
inline constexpr int soundClassCount = int(SoundClass::Count);
inline constexpr uint32_t allSoundClassesMask = (1u << soundClassCount) - 1u;
inline constexpr uint32_t soundClassBit(SoundClass c) {
    return 1u << static_cast<unsigned>(c);
}
struct SoundClassInfo {
    SoundClass id;
    std::string_view key;
    std::string_view name;
    std::string_view subtitle;
    bool swellColumn;
    SoundCue cue;
    // Relative likelihood per biome. Zero omits the sound from that default mix.
    // User and medusa events use these entries only as enable flags.
    std::array<int, 8> weights;
};
inline constexpr std::array<SoundClassInfo, soundClassCount> soundClassCatalog{{
    {SoundClass::WaterBed,
     "water_bed",
     "Ocean Bed",
     "Water, pressure and drifting light",
     true,
     SoundCue::WaterBedPreview,
     {1, 1, 1, 1, 1, 1, 1, 1}},
    {SoundClass::DeepDrone,
     "deep_drone",
     "Abyssal Drone",
     "A low swell in open fifths",
     true,
     SoundCue::DeepDrone,
     {22, 0, 26, 14, 0, 0, 24, 0}},
    {SoundClass::WhaleCall,
     "whale_call",
     "Whale Call",
     "Six calls from across the water",
     true,
     SoundCue::WhaleCall,
     {30, 24, 18, 12, 0, 0, 32, 0}},
    {SoundClass::IceResonance,
     "ice_resonance",
     "Sub-Ice Resonance",
     "Slow descending pressure sweep",
     true,
     SoundCue::IceResonance,
     {10, 32, 0, 0, 0, 0, 0, 0}},
    {SoundClass::Shakuhachi,
     "shakuhachi",
     "Shakuhachi Whisper",
     "Air across a bamboo bore",
     true,
     SoundCue::Shakuhachi,
     {23, 18, 18, 18, 0, 29, 8, 0}},
    {SoundClass::Echolocation,
     "echolocation",
     "Echolocation Clicks",
     "Distant pulses drawing closer",
     false,
     SoundCue::Echolocation,
     {1, 21, 24, 20, 0, 12, 1, 0}},
    {SoundClass::MedusaGong,
     "medusa_gong",
     "Medusa Gong",
     "Bronze bloom on a bell stroke",
     false,
     SoundCue::MedusaGong,
     {1, 1, 1, 0, 0, 0, 0, 0}},
    {SoundClass::GlassTap,
     "glass_tap",
     "Glass Tap Ting",
     "A tap coloured by the habitat",
     false,
     SoundCue::GlassTap,
     {1, 1, 1, 1, 1, 1, 1, 1}},
    {SoundClass::FeedDrop,
     "feed_drop",
     "Feeding Shimmer",
     "A bloom of sound as food falls",
     false,
     SoundCue::FeedDrop,
     {1, 1, 1, 1, 1, 1, 1, 1}},
    {SoundClass::Trautonium,
     "trautonium",
     "Trautonium",
     "Sliding reed and low subharmonics",
     true,
     SoundCue::Trautonium,
     {15, 0, 44, 18, 0, 0, 15, 0}},
    {SoundClass::TrumpetMarine,
     "trumpet_marine",
     "Trumpet Marine",
     "Bowed harmonics and a buzzing bridge",
     true,
     SoundCue::TrumpetMarine,
     {0, 0, 30, 38, 0, 0, 21, 0}},
    {SoundClass::GlassChoir,
     "glass_choir",
     "Singing Glass",
     "A wet finger circling a water-filled glass",
     true,
     SoundCue::GlassChoir,
     {0, 26, 0, 0, 30, 19, 0, 0}},
    {SoundClass::ReefCrackle,
     "reef_crackle",
     "Reef Crackle",
     "Scattered snaps among the coral",
     false,
     SoundCue::ReefCrackle,
     {0, 0, 0, 0, 44, 0, 0, 0}},
    {SoundClass::CaveDrops,
     "cave_drops",
     "Cavern Drops",
     "Hollow drops and their reflections",
     false,
     SoundCue::CaveDrops,
     {0, 0, 0, 80, 16, 24, 0, 0}},
    {SoundClass::IceFracture,
     "ice_fracture",
     "Ice Fracture",
     "A fine crack trails into a creak",
     false,
     SoundCue::IceFracture,
     {0, 79, 0, 0, 0, 0, 0, 0}},
    {SoundClass::VentBubbles,
     "vent_bubbles",
     "Vent Bubbles",
     "Gas escaping a volcanic fissure",
     false,
     SoundCue::VentBubbles,
     {0, 0, 76, 0, 0, 0, 0, 0}},
    {SoundClass::MarimbaRipple,
     "marimba_ripple",
     "Marimba Ripple",
     "Soft wooden bars in rippling phrases",
     true,
     SoundCue::MarimbaRipple,
     {0, 0, 0, 0, 70, 0, 0, 0}},
    {SoundClass::TideChimes,
     "tide_chimes",
     "Tide Chimes",
     "A scattering of high glass notes",
     false,
     SoundCue::TideChimes,
     {0, 0, 0, 0, 40, 0, 0, 0}},
    {SoundClass::FrondBrush,
     "frond_brush",
     "Frond Brush",
     "Blades brushing as the swell turns",
     true,
     SoundCue::FrondBrush,
     {0, 0, 0, 0, 0, 52, 0, 0}},
    {SoundClass::KelpFloats,
     "kelp_floats",
     "Kelp Floats",
     "A hollow knock and a soft reply",
     false,
     SoundCue::KelpFloats,
     {0, 0, 0, 0, 0, 64, 0, 0}},
    {SoundClass::BoneResonance,
     "bone_resonance",
     "Bone Resonance",
     "A low creak and a hollow answering tone",
     true,
     SoundCue::BoneResonance,
     {0, 0, 0, 0, 0, 0, 16, 0}},
    {SoundClass::CanopyRain,
     "canopy_rain",
     "Canopy Rain",
     "Rain pattering on the surface",
     true,
     SoundCue::CanopyRain,
     {0, 0, 0, 0, 0, 0, 0, 58}},
    {SoundClass::CanopyWind,
     "canopy_wind",
     "Canopy Wind",
     "Muted gusts in the branches",
     true,
     SoundCue::CanopyWind,
     {0, 0, 0, 0, 0, 0, 0, 42}},
    {SoundClass::DistantBirds,
     "distant_birds",
     "Distant Birds",
     "Soft calls through the water",
     false,
     SoundCue::DistantBirds,
     {0, 0, 0, 0, 0, 0, 0, 38}},
    {SoundClass::LeafDrops,
     "leaf_drops",
     "Leaf Drops",
     "Drops falling from the canopy",
     false,
     SoundCue::LeafDrops,
     {0, 0, 0, 0, 0, 0, 0, 62}},
    {SoundClass::WindChimes,
     "wind_chimes",
     "Wind Chimes",
     "Bamboo, glass and bronze in the breeze",
     false,
     SoundCue::WindChimes,
     {0, 0, 0, 0, 0, 0, 0, 30}},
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
struct SoundEvent {
    SoundCue cue = SoundCue::GlassTap;
    float pan{}; // -1 (left) to +1 (right)
    float intensity{1};
    float size{1}; // Creature scale (e.g. medusa size pitches the gong)
    bool preview = false;
};
class SoundscapeEngine {
  public:
    explicit SoundscapeEngine(float sampleRate = 48000.f, uint32_t seed = 42);
    void setEnabled(bool enabled);
    void setPaused(bool paused);
    void setVolume(float volume);
    void setClassMask(uint32_t mask);
    uint32_t classMask() const {
        uint32_t value = enabledClasses.load(std::memory_order_relaxed);
        return value == automaticMask ? defaultSoundMask(envBiome.load(std::memory_order_relaxed)) : value;
    }
    void setStartupFadeSeconds(float seconds);
    void setEnvironment(float currentStrength, float calmness, int biome = 0);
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
        void step(float v0, float cutoffHz, float q, float sampleRate, float &lp, float &bp, float &hp);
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
        float start{}, frequency{}, strength{};
    };
    struct Voice {
        bool active = false;
        bool preview = false;
        int biome = 0;
        uint32_t classBit{};
        SoundCue cue = SoundCue::GlassTap;
        float age{}, duration{1}, pan{}, gain{}, freq{220}, paramA{}, paramB{}, paramC{};
        std::array<float, 6> phases{};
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
    float sr = 48000.f;
    uint32_t rng = 0x9e3779b9u;
    std::array<SoundEvent, queueSize> queue{};
    std::atomic<size_t> qHead{0}, qTail{0};
    std::atomic<bool> enabled{true}, paused{false};
    std::atomic<float> targetVolume{.65f}, envCurrent{1.f}, envCalmness{1.f};
    std::atomic<int> envBiome{0};
    static constexpr uint32_t automaticMask = ~0u;
    std::atomic<uint32_t> enabledClasses{automaticMask};
    std::atomic<float> startupFadeSec{8.0f};
    float smoothGain{};
    float smoothBedGain{1.f};
    float startupAge{0.f};
    float bedPreviewAge{-1.f};
    float smoothCurrent{1.f}, smoothCalm{1.f};
    // Deviations from the Deep. Snapshot the audible mix when a morph is interrupted.
    std::array<float, soundClassCatalog[0].weights.size() - 1> room{}, fromRoom{};
    int activeBiome{-1};
    uint32_t morphFrame{}, directorFrames{};
    float drift{}, driftStart{}, driftTarget{}, driftAge{}, driftDuration{};
    std::array<int, 6> whaleBag{0, 1, 2, 3, 4, 5};
    int whaleLeft{}, lastWhale{-1};
    // Pink noise state (Paul Kellet) + slowly evolving deep ocean water bed filters.
    std::array<float, 7> pinkL{}, pinkR{};
    Svf bedLowL, bedLowR, bedMidL, bedMidR, bedHighL, bedHighR;
    float bedPhase1{}, bedPhase2{}, bedPhase3{}, bedPhase4{}, bedPhase5{}, bedPhase6{};
    float subPhase1{}, subPhase2{}, subPhase3{};
    float iceSubPhase1{}, iceSubPhase2{}, iceSubPhase3{};
    // Autonomous "never busy" director timers.
    float swellTimer{11.f}, snippetTimer{28.f}, gongCooldown{0.f};
    int lastSwellKind{-1}, lastSnippetKind{-1}, lastShakuStyle{-1};
    int lastGlassPitch{-1}, lastChimeRoot{-1}, lastMarimbaRoot{-1};
    int lastWindMaterial{-1}, lastWindPattern{-1};
    std::array<Voice, maxVoices> voices{};
    UnderwaterReverb reverb;
    float dcInL{}, dcOutL{}, dcInR{}, dcOutR{};
    float nextRandom();
    float nextPink(std::array<float, 7> &b);
    void drainQueue();
    void spawnVoice(const SoundEvent &ev);
    void updateDirector(float dt, uint32_t mask);
    void changeBiome(int biome);
    void prepareWhale(Voice &v, float intensity);
    float singWhale(Voice &v, float u, float invSr);
    void prepareRipple(Voice &v, float intensity);
    void prepareWindChimes(Voice &v, float intensity);
    float playRipple(const Voice &v) const;
    float playInstrument(Voice &v, float u, float invSr);
};
// Writes an interleaved stereo 16-bit PCM WAV file for offline auditioning/testing.
bool writeWavStereo(const std::string &path, const float *interleavedStereo, size_t frames, int sampleRate);
} // namespace tank
