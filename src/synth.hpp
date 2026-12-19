#pragma once
#include "audio.hpp"

namespace tank {
// Private, preallocated audio-thread state. One Vangelis-inspired score drives
// the CS-80 pads, hauntingly expressive soloists, synced sequences, and tank cues.
struct SoundscapeEngine::Synthesizer {
    explicit Synthesizer(float sampleRate);
    void tune(std::span<const float, soundBiomeCount - 1> room, V2 rush);
    void select(int habitat, uint32_t seed, uint32_t mask);
    void trigger(const SoundEvent &event, uint32_t mask);
    void render(float &left, float &right, float &sendL, float &sendR, float gain, float quick, float startup,
                float current, float calm, bool selected);

  private:
    struct Osc {
        float phase{};
        float saw(float increment);
        float pulse(float increment, float width);
    };
    struct String {
        Osc a, b;
        Svf low, high;
        float pan{}, offset{}, speed{}, pwmSpeed{}, step{}, pwm{.5f}, level{}, detuneSign{1.f};
    };
    struct Tone {
        int midi{};
        float freq{}, gain{}, attack{}, bloomAge{}, phaseOffset{}, basePan{};
        bool held{}, upperHalo{};
        std::array<String, 3> strings{};
    };
    struct Note {
        float start{}, end{}, midi{}, strength{}, slide{}, bendFrom{}, frequency{}, panOffset{};
        float overshoot{}, bloomTime{1.15f};
    };
    struct Timbre {
        float cutoff{}, resonance{}, purity{}, echo{}, shimmer{};
    } timbre;
    struct Diffuser {
        std::vector<float> buf;
        size_t idx{};
        float step(float x, float g);
        void clear();
    };
    struct Gesture {
        SynthPatch patch = SynthPatch::Count;
        bool preview{};
        int biome{}, count{}, index{};
        std::array<Note, 16> notes{};
        std::array<Osc, 6> osc{};
        Svf filter, filter2, formant, formant3, colourL, colourR, breathFilter, hpFilter;
        uint32_t age{}, noiseState{1337};
        float pan{}, velocity{}, duration{}, release{};
        float phase{}, phaseB{}, organumPhase{}, haloPhase{}, vibPhase{};
        float frequency{}, organumMidi{}, organumFreq{};
        float brightness{}, brightnessLag{}, pressure{}, swellEnv{}, breathEnv{}, afterimageEnv{};
        float vibratoRate{4.5f}, arpPeak{1.f}, leadPresence{};
        float nextNoise();
        V2 play(float sr, bool control, const Timbre &tone);
    };
    V2 schoolRush{};
    float sr;
    uint32_t rng{}, tankSeed{}, switches{};
    int biome{-1}, chord{}, lastChord{-1}, chordCount{}, motif{}, lastLead{-1}, lastDetail{-1};
    uint64_t frame{};
    float chordTimer{}, phraseTimer{}, detailTimer{}, haloTimer{};
    // Slow multi-minute macro arc (intimate troughs <-> golden swells).
    float macroAge{}, macroDuration{90.f}, macroStart{.85f}, macroTarget{.92f}, macroLevel{.85f};
    // Subtle dynamic spotlighting: Horizon gently yields (~1.8 dB) while a soloist sings.
    float leadDuck{1.f};
    std::array<Tone, 14> tones{};
    std::array<Gesture, 12> gestures{};
    std::array<float, 3> levels{}, previewTime{};
    Osc sub, octave, subPulse;
    float bassStep{}, bassTarget{}, bassGlideGlow{}, swell{}, glow{}, hazeGain{}, space{1.f}, targetSpace{1.f};
    Svf bassFilter, airL, airR;
    // Sample-rate-scaled stereo tape ping-pong delay + chorus taps.
    std::vector<V2> delay;
    size_t write{}, leftLag{}, rightLag{}, validDelay{};
    V2 echoes{}, echoHpState{};
    float echoLpAlpha{.25f}, echoHpAlpha{.02f}, chorusPhase{}, tapeWowPhase{};
    // Dedicated ensemble chorus for Horizon strings.
    std::vector<V2> padChorusBuf;
    size_t padChorusWrite{}, padChorusValid{};
    float padChorusPhaseA{}, padChorusPhaseB{};
    // Synth-only Lexicon-style pre-delay, 4-stage allpass diffuser & subtle octave shimmer veil.
    std::vector<V2> preDelayBuf;
    size_t preDelayWrite{}, preDelayValid{};
    std::array<Diffuser, 4> diffL{}, diffR{};
    std::vector<V2> shimmerBuf;
    size_t shimmerWrite{}, shimmerValid{};
    float shimmerReadPhase{}, shimmerLpAlpha{.25f};
    V2 shimmerLpState{}, shimmerHpState{};
    uint32_t noiseState{42};
    float random();
    void changeChord(int next, bool holdPedal = false);
    void conduct();
    void play(SynthPatch patch, float pan, float level, bool preview, float size = 1.f);
    V2 pad(bool control, float current, float calm, V2 &stringsOut);
    V2 chorus();
    V2 processPadEnsemble(V2 stringsIn, float current);
    V2 processLexiconStage(V2 wetIn, float shimmerAmount);
};
} // namespace tank
