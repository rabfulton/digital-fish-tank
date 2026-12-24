#pragma once
#include "audio.hpp"

namespace tank {
// Private, preallocated audio-thread state for the Sakura soundscape:
// - 13-string silk koto with tactile ivory tsume snap, hollow paulownia (kiri) box cavity,
//   and delicate post-pluck metallic silk shimmer;
// - Vocal multi-octave shakuhachi with textured iki breath, human intonation & pressure drift,
//   varied finger transitions, and restrained, meaningful yuri/suri expression;
// - Conversational call-and-response motifs & true end-of-phrase ma silence;
// - Living koi-pond garden bed (trickling water, individual droplets, distant bamboo movement).
struct SoundscapeEngine::Sakura {
    explicit Sakura(float sampleRate);
    void tune(std::span<const float, soundBiomeCount - 1> room, V2 rush);
    void select(int habitat, uint32_t seed, uint32_t mask);
    void trigger(const SoundEvent &event, uint32_t mask);
    void render(float &left, float &right, float &sendL, float &sendR, float gain, float quick, float startup,
                float current, float calm, bool selected);

    // Room acoustics & Matsukaze environmental mix morphed over 8 seconds across biomes.
    struct RoomColour {
        float damp{}, feedback{}, wetMix{}, modDepth{}, warmth{}, airLevel{};
        float trickleLevel{}, dropLevel{}, bambooLevel{}, waterBedMix{.46f};
    };
    const RoomColour &roomColour() const { return colour; }
    // Current smoothed habitat water-bed blend gated by Matsukaze Air.
    float waterBedWeight() const { return colour.waterBedMix * bedLevels[0]; }

  private:
    enum class ShakuOctave { Otsu, Kan, Daikan };
    enum class ShakuArtic {
        Pure,     // Straight, still bamboo tone (no automatic vibrato)
        Muraiki,  // Expressive Zen breath surge across utaguchi edge
        Yuri,     // Meaningful vocal vibrato with varied onset, rate & depth
        Meri,     // Chin-down darker, breathier microtonal shade
        Kari,     // Chin-up focused, brighter lift
        Suriage,  // Deliberate vocal half-hole glide upward into target note
        Surisage, // Deliberate vocal half-hole glide downward into meri sigh
        Korokoro, // Rolling low-hole liquid warble (korokoro / bokoboko)
        Tamane,   // Delicate flutter-tongue / throat-roll shimmer
        Karakara, // Brief crisp finger-slap ornament
    };

    // Physical-model 13-string silk koto voice:
    // 14 inharmonic stretched partials (vertical soundboard snap + horizontal silk sustain
    // + delicate post-pluck metallic overtone shimmer) + tactile silk-scrape/tsume transient.
    struct KotoString {
        static constexpr size_t maxPartials = 14;
        bool active{};
        bool preview{};
        bool harmonic{};
        bool oshiHanashi{}; // Press up and gently release back down
        int biome{};
        uint32_t classBit{};
        float age{}, duration{5.5f}, pan{}, gain{}, release{1.f};
        float baseHz{146.83f}, currentHz{146.83f};
        float bendStart{0.f}, bendEnd{0.f}, bendDelay{0.f}, bendDur{.40f};
        float vibAmt{0.f}, vibRate{4.0f}, vibPhase{0.f};
        float stiffness{0.00024f}, tsumeBright{1.f}, shimmerAmt{0.f};
        int partialCount{12};
        std::array<float, maxPartials> phase{};
        std::array<float, maxPartials> ratio{};
        std::array<float, maxPartials> ampV{}; // Crisp initial soundboard excitation
        std::array<float, maxPartials> decV{};
        std::array<float, maxPartials> ampH{}; // Singing silk & delicate metallic afterglow
        std::array<float, maxPartials> decH{};
        std::array<float, maxPartials> beatRate{};
        Svf snapFilter, knockFilter;
        uint32_t noiseState{101};
        float nextNoise();
    };

    struct KotoNoteEvent {
        float time{};
        float hz{};
        float velocity{};
        float pan{};
        float bendSemi{};    // >0 oshide press up, <0 hikiiro release down
        float bendDelay{};   // delay after pluck before oshide press begins
        float bendDur{.40f};
        float vibAmt{};
        bool sukuizume{};    // softer back-pluck upstroke
        bool harmonic{};     // octave silk flageolet
        bool oshiHanashi{};  // press up then relax back down
    };

    struct KotoPhrase {
        bool active{};
        bool preview{};
        int biome{};
        uint32_t classBit{};
        float age{};
        int count{}, nextIdx{};
        std::array<KotoNoteEvent, 24> notes{};
        void shapeTiming(float amount);
    };

    struct ShakuNote {
        float tStart{}, tEnd{};
        float hzStart{}, hzEnd{};
        float pressure{.82f};      // Dynamic blowing pressure (varied per note & phrase)
        float breathAmt{1.0f};     // Textured iki breath richness
        float atariHz{0.f};        // >0 for crisp grace-finger tap at onset
        float articDepth{1.f};
        float yuriRate{4.1f};      // Varied per meaningful note
        float yuriDelay{.45f};     // Varied onset delay so vibrato is never predictable
        float yuriDepth{.010f};    // Varied depth (6..16 cents)
        float intonationRatio{1.f};// Subtle human pitch imperfection (+/- cents)
        float transitionTau{.006f};// Varied per note: crisp 5 ms finger lift vs lazy 28 ms vs glide
        float attackSec{.18f};     // Soft breath-first onset on fresh breaths
        bool breathBreak{true};    // True starts a fresh breath; false connects legato on same breath
        ShakuArtic artic = ShakuArtic::Pure;
    };

    struct ShakuVoice {
        bool active{};
        bool preview{};
        int biome{};
        uint32_t classBit{};
        ShakuOctave octave = ShakuOctave::Otsu;
        float age{}, duration{}, pan{}, panDrift{}, gain{}, release{1.f};
        float currentHz{293.66f}, smoothPressure{0.f}, smoothBreath{0.f};
        float smoothMeri{0.f}, smoothKari{0.f}, chiffEnv{0.f}, fingerBlip{0.f};
        float fundamentalPhase{};
        // Slow non-periodic human lung-pressure and intonation micro-drift.
        float driftTargetP{0.f}, driftValP{0.f}, driftTargetF{0.f}, driftValF{0.f}, driftTimer{0.f};
        float breathRoughPhase{0.f};
        int lastNoteIdx{-1};
        Svf cavFilter, cav2Filter, airMidFilter, airHighFilter, boreFormantA, boreFormantB, outFilter;
        std::array<ShakuNote, 12> notes{};
        int noteCount{};
        void shapeBreaths(float amount);
        uint32_t noiseState{303};
        float nextNoise();
    };

    struct AccentHit {
        float time{}, hz{}, amp{}, decay{}, panOffset{};
    };

    struct AccentVoice {
        bool active{};
        bool preview{};
        int biome{};
        SakuraVoice kind = SakuraVoice::Count;
        uint32_t classBit{};
        float age{}, duration{}, pan{}, gain{}, release{1.f};
        float freq{}, paramA{}, paramB{};
        std::array<float, 6> phases{};
        std::array<AccentHit, 8> hits{};
        int hitCount{};
        Svf filterA, filterB;
        uint32_t noiseState{707};
        float nextNoise();
    };

    struct EarlyRef {
        std::vector<float> buf;
        size_t idx{};
        float step(float x, float g);
        void clear();
    };

    // Living koi-pond Matsukaze micro-elements (zero allocations on audio thread).
    struct WaterGrain {
        bool active{};
        float age{}, dur{.04f}, startHz{650.f}, endHz{980.f}, amp{}, phase{}, pan{};
    };
    struct BambooSway {
        bool active{};
        float age{}, dur{1.8f}, freq{420.f}, amp{}, pan{};
        Svf woodFilter, leafFilter;
    };

    enum class ConvState { Idle, WaitShakuAnswer, WaitKotoReply };

    float sr;
    uint32_t rng{}, tankSeed{}, switches{};
    int biome{-1};
    uint64_t frame{};
    V2 schoolRush{};
    RoomColour colour{};

    // Generative composer, conversational motif & true end-of-phrase ma state.
    int modeIdx{0};
    float modeTimer{82.f};
    float macroAge{0.f}, macroDuration{130.f}, macroStart{.68f}, macroTarget{.86f}, macroLevel{.68f};
    float quietSinceEnd{0.f}, nextRestSec{2.8f}, detailTimer{9.5f}, gongTimer{0.f};
    bool gardenRest{};
    int consecutiveExchanges{};
    ConvState convState = ConvState::Idle;
    float convTimer{}, convBeat{};
    std::array<float, 7> motifTimes{}; // Shared onset times plus the end of the last note.
    int convMotifIdx{0}, convOctave{0};
    float convPan{0.f};
    int lastKotoArp{-1}, lastKotoMel{-1}, lastShakuHook{-1}, lastHonkyokuArtic{-1}, lastDetail{-1};
    int lastLeadVoice{-1}, lastMotif{-1};

    // Bed levels & preview timers (0: Matsukaze, 1: ShoBed).
    static constexpr size_t shoPipeCount = 8;
    std::array<float, 2> bedLevels{}, bedPreviewTime{};
    std::array<float, 7> pinkL{}, pinkR{};
    float bedPhase1{}, bedPhase2{}, bedPhase3{}, bedPhase4{}, shoBreathPhase{};
    std::array<float, shoPipeCount> shoPhases{}, shoPipeHz{}, shoPipeAmp{}, shoPipeTarget{}, shoPipeDelay{};
    int shoVoicing{0}, shoShiftsSinceRest{0};
    float shoChordTimer{12.f};
    bool shoResting{}, shoInitialized{};
    uint32_t shoRng{24681u};
    Svf windL, windR, streamL, streamR, shoFilterL, shoFilterR;
    // Living koi-pond trickle, solitary droplets & distant bamboo sway.
    std::array<WaterGrain, 4> trickleGrains{};
    WaterGrain pondDrop{};
    BambooSway bambooSway{};
    float trickleTimer{.12f}, dropTimer{2.4f}, bambooTimer{7.5f};
    uint32_t gardenRng{13579u};

    // Hollow Paulownia (Kiri) soundboard: 4 resonant wood modes + short internal wooden-box cavity reflection.
    Svf kiriAirL, kiriAirR, kiriWoodL, kiriWoodR, kiriMidL, kiriMidR, kiriSheenL, kiriSheenR;
    std::vector<float> kiriBoxL, kiriBoxR;
    size_t kiriBoxIdx{}, kiriBoxLagA{}, kiriBoxLagB{};

    // Preallocated voice pools (zero audio-thread allocations).
    std::array<KotoString, 18> kotoStrings{};
    std::array<KotoPhrase, 4> kotoPhrases{};
    std::array<ShakuVoice, 2> shakuVoices{};
    std::array<AccentVoice, 6> accents{};

    // Subtle temple-garden early wood/stone diffuser & warm stereo reflection echo.
    std::array<EarlyRef, 2> templeDiffL{}, templeDiffR{};
    std::vector<V2> echoBuf;
    size_t echoWrite{}, echoLagL{}, echoLagR{}, echoValid{};
    V2 echoLp{}, echoHp{};
    float echoLpAlpha{.2f}, echoHpAlpha{.02f};

    float random();
    float randomSigned();
    float gardenRand();
    float shoRand();
    void applyShoVoicing(int voicing, bool staggered, bool preview);
    float nextPink(std::array<float, 7> &b);
    float currentBeatSec() const;
    float scaleHz(int degree, int octaveShift) const;
    void conduct();

    // Koto spawning & rendering.
    void pluckKotoString(const KotoNoteEvent &ev, uint32_t classBit, bool preview);
    void spawnKotoArpeggio(float pan, float level, bool preview, bool duetCompanion = false, int forcedHook = -1);
    void spawnKotoMelody(float pan, float level, bool preview, int forcedHook = -1);
    void spawnKotoMotifCall(int motifIdx, float pan, float level);
    void spawnKotoMotifReply(int motifIdx, float pan, float level);
    void spawnKotoHarmonics(float pan, float level, bool preview);
    void spawnKotoPlucks(float pan, float level, bool preview);
    void spawnFeedRipples(float pan, float level, bool preview);

    // Shakuhachi spawning & rendering.
    void spawnShakuhachi(SakuraVoice voice, ShakuOctave oct, float pan, float level, bool preview,
                         int forcedHook = -1);
    void spawnShakuMotifAnswer(SakuraVoice voice, ShakuOctave oct, int motifIdx, float pan, float level);

    // Traditional Zen accents & tank interactions.
    void spawnAccent(SakuraVoice kind, float pan, float level, bool preview, float size = 1.f);

    // Per-sample DSP step helpers.
    V2 renderBeds(bool control, float current, float calm, V2 &shoOut);
    V2 renderKoto(float invSr, bool control, float gain, float quick, float startup, bool selected);
    V2 renderShakuhachi(float invSr, bool control, float gain, float quick, float startup, bool selected);
    V2 renderAccents(float invSr, bool control, float gain, float quick, float startup, bool selected);
};
} // namespace tank
