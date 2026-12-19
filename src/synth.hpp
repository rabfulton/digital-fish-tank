#pragma once
#include "audio.hpp"

namespace tank {
// Private, preallocated audio-thread state. One score drives the pad, soloists,
// short figures and simulation cues, including when the pad itself is muted.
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
    };
    struct String {
        Osc a, b;
        Svf low, high;
        float pan{}, offset{}, speed{}, step{}, level{};
    };
    struct Tone {
        int midi{};
        float freq{}, gain{}, attack{};
        bool held{};
        std::array<String, 3> strings{};
    };
    struct Note {
        float start{}, midi{}, strength{}, slide{}, frequency{};
    };
    struct Timbre {
        float cutoff{}, resonance{}, purity{}, echo{};
    } timbre;
    struct Gesture {
        SynthPatch patch = SynthPatch::Count;
        bool preview{};
        int biome{}, count{}, index{};
        std::array<Note, 8> notes{};
        std::array<Osc, 3> osc{};
        Svf filter, formant, colour;
        uint32_t age{};
        float pan{}, velocity{}, duration{}, release{}, phase{}, frequency{}, brightness{}, pressure{};
        float play(float sr, bool control, const Timbre &tone);
    };
    V2 schoolRush{};
    float sr;
    uint32_t rng{}, tankSeed{}, switches{};
    int biome{-1}, chord{}, lastChord{-1}, motif{}, lastLead{-1}, lastDetail{-1};
    uint64_t frame{};
    float chordTimer{}, phraseTimer{}, detailTimer{}, haloTimer{};
    std::array<Tone, 12> tones{};
    std::array<Gesture, 12> gestures{};
    std::array<float, 3> levels{}, previewTime{};
    Osc sub, octave;
    float bassStep{}, bassTarget{}, swell{}, glow{}, hazeGain{}, space{1.f}, targetSpace{1.f};
    Svf bassFilter, airL, airR;
    std::vector<V2> delay;
    size_t write{}, leftLag{}, rightLag{};
    V2 echoes{};
    float chorusPhase{};
    V2 chorus();
    size_t validDelay{};
    uint32_t noiseState{42};
    float random();
    void changeChord(int next);
    void conduct();
    void play(SynthPatch patch, float pan, float level, bool preview, float size = 1.f);
    V2 pad(bool control, float current, float calm);
};
} // namespace tank
