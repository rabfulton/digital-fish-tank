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
    WaterBedPreview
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
    FeedDrop
};
inline constexpr int soundClassCount = 9;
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
};
inline constexpr std::array<SoundClassInfo, soundClassCount> soundClassCatalog{{
    {SoundClass::WaterBed, "water_bed", "Deep Ocean Bed", "Slow-evolving water wash, tide & sub-floor", true},
    {SoundClass::DeepDrone, "deep_drone", "Abyssal Drone", "Slow dark harmonic synth swell", true},
    {SoundClass::WhaleCall, "whale_call", "Whale Call", "Distant arching formant vocalization", true},
    {SoundClass::IceResonance, "ice_resonance", "Sub-Ice Resonance", "Antarctic descending harmonic sweep", true},
    {SoundClass::Shakuhachi, "shakuhachi", "Shakuhachi Whisper", "Physically modelled bamboo flute", true},
    {SoundClass::Echolocation, "echolocation", "Echolocation Clicks", "Rare distant sonar clicks in reverb", false},
    {SoundClass::MedusaGong, "medusa_gong", "Medusa Gong", "Soft bronze bloom on jellyfish pulse", false},
    {SoundClass::GlassTap, "glass_tap", "Glass Tap Ting", "Icy crystal ping on right-click tap", false},
    {SoundClass::FeedDrop, "feed_drop", "Feeding Shimmer", "Soft bubble chirp on left-click feed", false},
}};
inline constexpr SoundClass soundClassForCue(SoundCue cue) {
    switch (cue) {
    case SoundCue::GlassTap:
        return SoundClass::GlassTap;
    case SoundCue::FeedDrop:
        return SoundClass::FeedDrop;
    case SoundCue::MedusaGong:
        return SoundClass::MedusaGong;
    case SoundCue::Echolocation:
        return SoundClass::Echolocation;
    case SoundCue::DeepDrone:
        return SoundClass::DeepDrone;
    case SoundCue::WhaleCall:
        return SoundClass::WhaleCall;
    case SoundCue::IceResonance:
        return SoundClass::IceResonance;
    case SoundCue::Shakuhachi:
        return SoundClass::Shakuhachi;
    case SoundCue::WaterBedPreview:
        return SoundClass::WaterBed;
    }
    return SoundClass::WaterBed;
}
struct SoundEvent {
    SoundCue cue = SoundCue::GlassTap;
    float pan{};       // -1 (left) to +1 (right)
    float intensity{1};
    float size{1};     // Creature scale (e.g. medusa size pitches the gong)
    bool preview = false;
};
class SoundscapeEngine {
  public:
    explicit SoundscapeEngine(float sampleRate = 48000.f, uint32_t seed = 42);
    void setEnabled(bool enabled);
    void setPaused(bool paused);
    void setVolume(float volume);
    void setClassMask(uint32_t mask);
    uint32_t classMask() const { return enabledClasses.load(std::memory_order_relaxed); }
    void setStartupFadeSeconds(float seconds);
    void setEnvironment(float currentStrength, float calmness, int biome = 0);
    // Lock-free event submission from the main / simulation thread.
    void trigger(SoundCue cue, float pan = 0.f, float intensity = 1.f, float size = 1.f, bool preview = false);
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
                     float fb = .855f, float modDepth = 5.5f);
    };
    struct ShakuSegment {
        float tStart{}, tEnd{};
        float freqStart{}, freqEnd{};
        float tonePeak{.85f};
        float breathAmt{1.f};
        float graceRatio{0.f}; // >0 for delicate 'atari' finger-grace ornament
    };
    struct Voice {
        bool active = false;
        bool preview = false;
        int biome = 0;
        SoundCue cue = SoundCue::GlassTap;
        float age{}, duration{1}, pan{}, gain{}, freq{220}, paramA{}, paramB{}, paramC{};
        std::array<float, 6> phases{};
        Svf filterA, filterB, filterC;
        int clickCount{}, clicksLeft{};
        float clickTimer{}, clickInterval{};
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
    std::atomic<uint32_t> enabledClasses{allSoundClassesMask};
    std::atomic<float> startupFadeSec{8.0f};
    float smoothGain{};
    float smoothBedGain{1.f};
    float startupAge{0.f};
    float bedPreviewAge{-1.f};
    float smoothCurrent{1.f}, smoothCalm{1.f}, smoothGlacial{0.f};
    // Pink noise state (Paul Kellet) + slowly evolving deep ocean water bed filters.
    std::array<float, 7> pinkL{}, pinkR{};
    Svf bedLowL, bedLowR, bedMidL, bedMidR, bedHighL, bedHighR;
    float bedPhase1{}, bedPhase2{}, bedPhase3{}, bedPhase4{}, bedPhase5{}, bedPhase6{};
    float subPhase1{}, subPhase2{}, subPhase3{};
    float iceSubPhase1{}, iceSubPhase2{}, iceSubPhase3{};
    // Autonomous "never busy" director timers.
    float swellTimer{11.f}, snippetTimer{28.f}, gongCooldown{0.f};
    int lastSwellKind{-1}, lastShakuStyle{-1};
    std::array<Voice, maxVoices> voices{};
    UnderwaterReverb reverb;
    float dcInL{}, dcOutL{}, dcInR{}, dcOutR{};
    float nextRandom();
    float nextPink(std::array<float, 7> &b);
    void drainQueue();
    void spawnVoice(const SoundEvent &ev);
    void updateDirector(float dt);
};
// Writes an interleaved stereo 16-bit PCM WAV file for offline auditioning/testing.
bool writeWavStereo(const std::string &path, const float *interleavedStereo, size_t frames, int sampleRate);
} // namespace tank
