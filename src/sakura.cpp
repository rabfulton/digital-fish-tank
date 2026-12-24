#include "sakura.hpp"
#include <algorithm>
#include <cmath>

namespace tank {
namespace {
using SV = SakuraVoice;

// Authentic traditional Japanese pentatonic scales (semitones above tonic).
// Miyako (Miyako-bushi / classic Rokudan Hirajoshi): D, Eb, G, A, Bb.
// InSen: D, Eb, G, A, C.
enum class Mode { Miyako, InSen, HirajoshiB, Yo, Ritsu, Iwato };

constexpr std::array<std::array<int, 5>, 6> modeSemitones{{
    {0, 1, 5, 7, 8},  // Miyako / Rokudan Hirajoshi: D Eb G A Bb
    {0, 1, 5, 7, 10}, // In-sen:                     D Eb G A C
    {0, 2, 3, 7, 8},  // Hirajoshi-B / Kumoi-minor:  D E  F A Bb
    {0, 2, 5, 7, 9},  // Yo (bright folk):           D E  G A B
    {0, 2, 5, 7, 10}, // Ritsu (open pelagic):       D E  G A C
    {0, 1, 5, 6, 10}, // Iwato (dark shadow):        D Eb G Ab C
}};

// Twelve concise traditional Japanese melodic ideas shared by Koto & Shakuhachi.
// Each biome selects a curated 5-motif subset matching its modal colour and mood.
struct SharedMotif {
    int count;
    std::array<int, 6> deg;       // Scale degrees
    std::array<float, 6> beats;   // Natural rhythmic durations (in beats)
    int focalIdx;                 // Emotionally pivotal note (candidate for subtle yuri / oshide)
    int answerTailDeg;            // Optional consequent landing degree for variation
};
constexpr std::array<SharedMotif, 12> sharedMotifs{{
    // 0: Tender Miyako-bushi sigh (A - Bb - A - G - D) — Luminous Deep / Roots / Lair
    {5, {3, 4, 3, 2, 0, 0}, {1.0f, 1.15f, .65f, .85f, 1.75f, 0.f}, 1, 0},
    // 1: Rokudan stately opening (D' - Bb - A - G) — Deep / Lair / Spires / Fall
    {4, {5, 4, 3, 2, 0, 0}, {1.2f, .85f, .75f, 1.65f, 0.f, 0.f}, 3, 0},
    // 2: Quiet rising lantern (D - G - A - Bb - A) — Deep / Kelp / Roots / Reef / Voyage
    {5, {0, 2, 3, 4, 3, 0}, {.95f, .75f, .85f, 1.25f, 1.65f, 0.f}, 3, 2},
    // 3: Evening pond arch (G - A - D' - Bb - A) — Deep / Vault / Kelp / Tide / Voyage
    {5, {2, 3, 5, 4, 3, 0}, {.85f, .75f, 1.35f, .80f, 1.65f, 0.f}, 2, 0},
    // 4: Descending sakura petal (Bb - A - G - Eb - D) — Deep / Spires / Lair / Fall
    {5, {4, 3, 2, 1, 0, 0}, {1.1f, .75f, .85f, .95f, 1.85f, 0.f}, 0, 0},
    // 5: Still water question (D - Eb - G - A) — Spires / Reef / Kelp
    {4, {0, 1, 2, 3, 0, 0}, {1.05f, .75f, .85f, 1.85f, 0.f, 0.f}, 3, 0},
    // 6: Spring sea breeze (D - E/Eb - G - A - D') — Vault / Reef / Roots / Tide / Voyage
    {5, {0, 1, 2, 3, 5, 0}, {.75f, .65f, .75f, .90f, 1.70f, 0.f}, 4, 3},
    // 7: Chidori plovers turn (A - B/Bb - D' - A - G) — Vault / Reef / Kelp / Roots / Tide
    {5, {3, 4, 5, 3, 2, 0}, {.70f, .60f, 1.15f, .70f, 1.55f, 0.f}, 2, 0},
    // 8: Sunlit wave ripple (G - A - B/C - A - G - D) — Reef / Roots / Tide / Voyage
    {6, {2, 3, 4, 3, 2, 0}, {.65f, .60f, 1.05f, .65f, .75f, 1.50f}, 2, 0},
    // 9: Ice crystal constellation (D' - A - G - D' - E') — Vault / Tide / Voyage
    {5, {5, 3, 2, 5, 6, 0}, {1.15f, .80f, .95f, .90f, 1.80f, 0.f}, 4, 3},
    // 10: Ancient temple toll (D - G - Eb - D) — Vault / Spires / Fall
    {4, {0, 2, 1, 0, 0, 0}, {1.40f, 1.15f, 1.05f, 2.05f, 0.f, 0.f}, 1, 0},
    // 11: Abyssal shadow descent (A - G - Eb - D) — Spires / Lair / Fall
    {4, {3, 2, 1, 0, 0, 0}, {1.35f, .95f, 1.10f, 2.10f, 0.f, 0.f}, 2, 0},
}};

struct BiomeProfile {
    float bpm;                        // Tempo feel per biome (42..78 BPM)
    int rootMidi;                     // Koto tonic anchor (e.g., 50 = D3)
    int shakuRoMidi;                  // Lowest Otsu bamboo note
    std::array<Mode, 4> modes;        // Modal palette rotated gently during long ma
    std::array<int, 5> motifs;        // Curated shared conversational motifs for this habitat
    std::array<int, 4> arpPool;       // Curated koto arpeggio archetypes for this habitat
    std::array<int, 4> honkyokuPool;  // Curated honkyoku articulations (0:Muraiki 1:Korokoro 2:Tamane 3:Karakara)
    float maScale;                    // Stillness / silence multiplier
    float convChance;                 // Probability of Koto <-> Shakuhachi call-and-response
    float roomDamp;                   // Shared reverb loop damping (higher = brighter)
    float roomFb;                     // Shared reverb feedback (higher = longer tail)
    float roomWet;                    // Shared reverb wet return
    float roomMod;                    // Reverb modulation depth
    float warmth;                     // Brightness / warmth scaling
    float airLevel;                   // Matsukaze garden layer prominence
    float echoFb;                     // Subtle stereo reflection feedback
    // Biome-specific Matsukaze environmental mix (morphed over 8 s across biomes!)
    float trickleLevel;               // Mossy-stone water-runnel trickle (0 for abyssal/arctic/volcanic)
    float dropLevel;                  // Occasional solitary pond/cavern/meltwater droplets
    float bambooLevel;                // Distant bamboo grove movement & leaf sigh
    float waterBedMix;                // Subtle shared Ocean Bed blend level
};

constexpr std::array<BiomeProfile, soundBiomeCount> profiles{{
    // 0: The Luminous Deep — secluded twilight koi pond (52 BPM, warm D Miyako-bushi / In-sen, Otsu + gentle Kan)
    {52.f, 50, 60, {Mode::Miyako, Mode::InSen, Mode::HirajoshiB, Mode::Ritsu},
     {0, 1, 2, 3, 4}, {0, 1, 2, 4}, {1, 0, 2, 3}, 1.15f, .54f,
     .34f, .872f, .90f, 3.6f, .94f, .86f, .18f, .85f, .90f, .70f, .46f},
    // 1: Subglacial Vault — frozen Kyoto shrine under clear ice (56 BPM, Ritsu/Kumoi, Kan + crystal Daikan, Koto Harmonics)
    {56.f, 50, 62, {Mode::Ritsu, Mode::HirajoshiB, Mode::Yo, Mode::Miyako},
     {6, 7, 9, 10, 3}, {2, 3, 4, 0}, {2, 3, 0, 2}, 1.24f, .44f,
     .58f, .896f, .95f, 2.9f, 1.15f, .62f, .24f, 0.f, .45f, 0.f, .44f},
    // 2: Sulphur Spires — volcanic mountain monastery in mist (46 BPM, C Iwato/In-sen, deep 2.4-shaku Otsu & Taiko)
    {46.f, 48, 57, {Mode::Iwato, Mode::InSen, Mode::Miyako, Mode::Iwato},
     {4, 10, 11, 1, 5}, {1, 4, 5, 1}, {0, 3, 1, 0}, 1.30f, .38f,
     .24f, .840f, .86f, 4.8f, .76f, .55f, .15f, 0.f, 0.f, 0.f, .48f},
    // 3: Kraken's Lair — sunken stone temple grotto (50 BPM, D In-sen/Miyako, deep Otsu + hollow Kan, vaulted echo)
    {50.f, 50, 60, {Mode::InSen, Mode::Miyako, Mode::Iwato, Mode::HirajoshiB},
     {1, 4, 11, 0, 3}, {1, 4, 2, 5}, {0, 1, 3, 2}, 1.22f, .48f,
     .39f, .890f, .94f, 4.2f, .88f, .66f, .25f, 0.f, .95f, 0.f, .48f},
    // 4: Sunlit Reef — spring sunshine over coral terraces (78 BPM, bright E Yo/Ritsu, sparkling Kan + Daikan & Furin)
    {78.f, 52, 62, {Mode::Yo, Mode::Ritsu, Mode::HirajoshiB, Mode::Yo},
     {6, 7, 8, 2, 5}, {0, 3, 2, 5}, {2, 3, 2, 0}, .80f, .52f,
     .60f, .745f, .72f, 2.8f, 1.16f, .70f, .14f, .40f, .55f, .35f, .50f},
    // 5: Kelp Forest — swaying emerald bamboo grove (62 BPM, D Kumoi/Ritsu, Otsu + Kan, Shishi-odoshi & bamboo sway)
    {62.f, 50, 60, {Mode::HirajoshiB, Mode::Ritsu, Mode::Miyako, Mode::Yo},
     {2, 3, 5, 7, 0}, {0, 1, 4, 5}, {1, 2, 0, 3}, .98f, .50f,
     .36f, .810f, .82f, 3.8f, .96f, .88f, .16f, .35f, .55f, 1.25f, .48f},
    // 6: Whale Fall — solemn midnight shrine elegy (42 BPM, B In-sen/Iwato, deepest 2.6-shaku Otsu, vast ma & Orin/Taiko)
    {42.f, 47, 55, {Mode::InSen, Mode::Iwato, Mode::Miyako, Mode::InSen},
     {4, 10, 11, 1, 0}, {1, 4, 2, 1}, {0, 1, 0, 2}, 1.48f, .34f,
     .26f, .904f, .97f, 4.4f, .78f, .52f, .22f, 0.f, 0.f, 0.f, .46f},
    // 7: Mangrove Roots — Kyoto tea-house garden after rain (64 BPM, D Yo/Miyako, Kan + Otsu, Shishi-odoshi & Suikinkutsu)
    {64.f, 50, 62, {Mode::Yo, Mode::Miyako, Mode::Ritsu, Mode::HirajoshiB},
     {0, 2, 6, 7, 8}, {0, 3, 5, 2}, {1, 3, 2, 0}, .92f, .54f,
     .43f, .768f, .76f, 3.2f, 1.04f, .94f, .14f, 1.15f, 1.10f, 1.05f, .44f},
    // 8: Silver Tide — shimmering coastal currents & Chidori plovers (74 BPM, E Ritsu/Yo, agile Kan + Daikan & Sararin)
    {74.f, 52, 62, {Mode::Ritsu, Mode::Yo, Mode::HirajoshiB, Mode::Miyako},
     {6, 7, 8, 9, 3}, {2, 3, 0, 4}, {2, 3, 2, 1}, .86f, .50f,
     .54f, .828f, .84f, 3.5f, 1.12f, .66f, .19f, .25f, .35f, .20f, .50f},
    // 9: Open Voyage — endless blue sea horizon (56 BPM, D Ritsu/In-sen, Haru no Umi rolling waves, Sho Mist & wide breath)
    {56.f, 50, 60, {Mode::Ritsu, Mode::InSen, Mode::Yo, Mode::Miyako},
     {3, 6, 8, 9, 2}, {0, 4, 2, 3}, {2, 0, 1, 2}, 1.18f, .50f,
     .45f, .878f, .92f, 3.6f, 1.00f, .60f, .22f, 0.f, .25f, 0.f, .52f},
    // 10: The Shipwreck — submerged iron sanctuary (46 BPM, C# In-sen/Miyako, deep Otsu, Orin bell & distant taiko)
    {46.f, 49, 57, {Mode::InSen, Mode::Miyako, Mode::Iwato, Mode::HirajoshiB},
     {4, 10, 11, 1, 3}, {1, 4, 2, 5}, {0, 1, 3, 2}, 1.34f, .42f,
     .30f, .898f, .95f, 4.1f, .84f, .56f, .24f, 0.f, .40f, 0.f, .50f},
}};
static_assert(profiles.size() == sakuraCatalog.front().weights.size());

float smooth01(float x) {
    x = clamp(x);
    return x * x * (3.f - 2.f * x);
}
float smoother01(float x) {
    x = clamp(x);
    return x * x * x * (x * (x * 6.f - 15.f) + 10.f);
}
float midiToHz(float midi) {
    return 440.f * std::exp2((midi - 69.f) / 12.f);
}
V2 equalPowerPan(float s, float pan) {
    float a = (clamp(pan, -.92f, .92f) + 1.f) * .25f * pi;
    return {s * std::cos(a), s * std::sin(a)};
}
float onePoleCoeff(float cutoffHz, float sr) {
    return 1.f - std::exp(-2.f * pi * std::clamp(cutoffHz, 5.f, sr * .42f) / sr);
}

// Move the middle of a phrase forward slightly, then give that time back
// on the approach to the landing. Both endpoints stay fixed.
float phraseTime(float t, float length, float amount) {
    if (length <= 0.f)
        return t;
    float u = t / length;
    return t - amount * t * u * (1.f - u);
}
} // namespace

void SoundscapeEngine::Sakura::KotoPhrase::shapeTiming(float amount) {
    if (count < 3)
        return;
    // Keep close double plucks together, including rolled octaves at the end.
    int last = count - 1;
    while (last > 0 && notes[size_t(last)].time - notes[size_t(last - 1)].time <= .08f)
        --last;
    float end = notes[size_t(last)].time;
    float shift = 0.f, previous = 0.f;
    for (int i = 0; i < count; ++i) {
        auto &note = notes[size_t(i)];
        if (note.time - previous > .08f)
            shift = phraseTime(note.time, end, amount) - note.time;
        previous = note.time;
        note.time += shift;
    }
}

void SoundscapeEngine::Sakura::ShakuVoice::shapeBreaths(float amount) {
    // Move shared boundaries once. Legato stays continuous and the written
    // rests between breaths keep their full length.
    for (int first = 0; first < noteCount;) {
        int next = first + 1;
        while (next < noteCount && !notes[size_t(next)].breathBreak)
            ++next;
        float start = notes[size_t(first)].tStart;
        float span = notes[size_t(next - 1)].tStart - start;
        for (int i = first + 1; i < next - 1; ++i) {
            auto &note = notes[size_t(i)];
            note.tStart = start + phraseTime(note.tStart - start, span, amount);
            notes[size_t(i - 1)].tEnd = note.tStart;
        }
        first = next;
    }
}

float SoundscapeEngine::Sakura::KotoString::nextNoise() {
    noiseState = noiseState * 1664525u + 1013904223u;
    return float(noiseState >> 8) * (1.f / 16777216.f) * 2.f - 1.f;
}
float SoundscapeEngine::Sakura::ShakuVoice::nextNoise() {
    noiseState = noiseState * 1664525u + 1013904223u;
    return float(noiseState >> 8) * (1.f / 16777216.f) * 2.f - 1.f;
}
float SoundscapeEngine::Sakura::AccentVoice::nextNoise() {
    noiseState = noiseState * 1664525u + 1013904223u;
    return float(noiseState >> 8) * (1.f / 16777216.f) * 2.f - 1.f;
}
float SoundscapeEngine::Sakura::EarlyRef::step(float x, float g) {
    float d = buf[idx];
    float y = -g * x + d;
    buf[idx] = flushDenormal(x + g * y);
    if (++idx >= buf.size())
        idx = 0;
    return y;
}
void SoundscapeEngine::Sakura::EarlyRef::clear() {
    std::fill(buf.begin(), buf.end(), 0.f);
    idx = 0;
}

SoundscapeEngine::Sakura::Sakura(float sampleRate)
    : sr(std::max(16000.f, sampleRate)),
      kiriBoxL(std::max<size_t>(64, size_t(.012f * sampleRate) + 16), 0.f),
      kiriBoxR(std::max<size_t>(64, size_t(.012f * sampleRate) + 16), 0.f),
      kiriBoxLagA(std::max<size_t>(16, size_t(.0038f * sampleRate))),
      kiriBoxLagB(std::max<size_t>(24, size_t(.0067f * sampleRate))),
      echoBuf(size_t(sampleRate * 1.15f) + 64),
      echoLagL(size_t(.395f * sampleRate)),
      echoLagR(size_t(.545f * sampleRate)),
      echoLpAlpha(onePoleCoeff(2300.f, sampleRate)),
      echoHpAlpha(onePoleCoeff(220.f, sampleRate)) {
    constexpr std::array<float, 2> refLMs = {6.8f, 16.7f};
    constexpr std::array<float, 2> refRMs = {8.4f, 20.3f};
    for (size_t i = 0; i < 2; ++i) {
        templeDiffL[i].buf.assign(std::max<size_t>(16, size_t(refLMs[i] * .001f * sr)), 0.f);
        templeDiffR[i].buf.assign(std::max<size_t>(16, size_t(refRMs[i] * .001f * sr)), 0.f);
    }
    const auto &p0 = profiles[0];
    colour = {p0.roomDamp, p0.roomFb, p0.roomWet, p0.roomMod, p0.warmth, p0.airLevel,
              p0.trickleLevel, p0.dropLevel, p0.bambooLevel, p0.waterBedMix};
}

float SoundscapeEngine::Sakura::random() {
    rng = rng * 1664525u + 1013904223u;
    return float(rng >> 8) * (1.f / 16777216.f);
}

float SoundscapeEngine::Sakura::randomSigned() {
    return random() * 2.f - 1.f;
}

float SoundscapeEngine::Sakura::gardenRand() {
    gardenRng = gardenRng * 1664525u + 1013904223u;
    return float(gardenRng >> 8) * (1.f / 16777216.f);
}

float SoundscapeEngine::Sakura::shoRand() {
    shoRng = shoRng * 1664525u + 1013904223u;
    return float(shoRng >> 8) * (1.f / 16777216.f);
}

void SoundscapeEngine::Sakura::applyShoVoicing(int voicing, bool staggered, bool preview) {
    // Four traditional aitake-inspired voicings over the 8 high bamboo pipes:
    // pipe degrees (octave +1): {2 (4th), 3 (5th), 4 (color), 5 (Tonic'), 7 (4th'), 8 (5th'), 9 (color'), 10 (Tonic'')}
    static constexpr std::array<std::array<float, shoPipeCount>, 4> standardVoicings{{
        // 0: Home (open fifths & octaves stillness)
        {0.00f, .24f, 0.00f, .28f, .14f, .21f, 0.00f, .13f},
        // 1: Horizon (4th-rooted mist cloud with high modal shimmer)
        {.22f, 0.00f, 0.00f, .26f, .18f, 0.00f, .20f, .14f},
        // 2: Drift (5th suspension with modal color)
        {0.00f, .23f, .18f, .24f, 0.00f, .21f, .14f, 0.00f},
        // 3: High Mist (weightless upper halo, lowest pipes resting)
        {0.00f, 0.00f, 0.00f, .24f, .20f, .19f, .18f, .17f},
    }};
    // In Iwato (0, 1, 5, 6, 10), degree 3 is a tritone; voice using pure stacked fourths/fifths (0, 5, 10) instead.
    static constexpr std::array<std::array<float, shoPipeCount>, 4> iwatoVoicings{{
        {.20f, 0.00f, .18f, .28f, .18f, 0.00f, 0.00f, .16f},
        {.22f, 0.00f, 0.00f, .26f, .18f, 0.00f, .20f, .14f},
        {.16f, 0.00f, .24f, .24f, .16f, 0.00f, .20f, 0.00f},
        {0.00f, 0.00f, .16f, .26f, .22f, 0.00f, .20f, .16f},
    }};
    const auto &prof = profiles[std::clamp(biome, 0, int(profiles.size()) - 1)];
    const bool iwato = prof.modes[size_t(modeIdx % 4)] == Mode::Iwato;
    shoVoicing = std::clamp(voicing, 0, 3);
    const auto &weights = (iwato ? iwatoVoicings : standardVoicings)[size_t(shoVoicing)];

    // Te-utsuri staggering: departing pipes begin easing out immediately while entering pipes
    // blossom gently one by one (~0.2-1.1 s stagger) so chords melt into one another organically.
    float enterRank = 0.f;
    for (size_t i = 0; i < shoPipeCount; ++i) {
        float prevTarget = shoPipeTarget[i];
        shoPipeTarget[i] = weights[i];
        if (!staggered) {
            shoPipeDelay[i] = (weights[i] > 0.f) ? (preview ? .06f * enterRank : .14f * enterRank) : 0.f;
            if (weights[i] > 0.f)
                enterRank += 1.f;
        } else if (weights[i] > prevTarget + .01f && prevTarget < .01f) {
            shoPipeDelay[i] = (preview ? .12f : .35f) + (preview ? .18f : .42f) * enterRank +
                              (preview ? .05f : .22f) * shoRand();
            enterRank += 1.f;
        } else if (weights[i] < .01f && prevTarget > .01f) {
            shoPipeDelay[i] = (preview ? .05f : .18f) * shoRand();
        } else {
            shoPipeDelay[i] = 0.f;
        }
    }
}

float SoundscapeEngine::Sakura::nextPink(std::array<float, 7> &b) {
    // The noise generator runs twice per frame. Keep it off the phrase RNG
    // so the device sample rate and the air switch don't reshuffle the music.
    float white = 2.f * gardenRand() - 1.f;
    b[0] = .99886f * b[0] + white * .0555179f;
    b[1] = .99332f * b[1] + white * .0750759f;
    b[2] = .96900f * b[2] + white * .1538520f;
    b[3] = .86650f * b[3] + white * .3104856f;
    b[4] = .55000f * b[4] + white * .5329522f;
    b[5] = -.7616f * b[5] - white * .0168980f;
    float pink = (b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + white * .5362f) * .11f;
    b[6] = white * .115926f;
    return pink;
}

float SoundscapeEngine::Sakura::currentBeatSec() const {
    const auto &p = profiles[std::clamp(biome, 0, int(profiles.size()) - 1)];
    float breath = 1.04f - .08f * macroLevel;
    return (60.f / p.bpm) * breath;
}

float SoundscapeEngine::Sakura::scaleHz(int degree, int octaveShift) const {
    const auto &p = profiles[std::clamp(biome, 0, int(profiles.size()) - 1)];
    const auto &semi = modeSemitones[size_t(p.modes[size_t(modeIdx % 4)])];
    int oct = octaveShift;
    int d = degree;
    while (d < 0) {
        d += 5;
        --oct;
    }
    while (d >= 5) {
        d -= 5;
        ++oct;
    }
    return midiToHz(float(p.rootMidi + oct * 12 + semi[size_t(d)]));
}

void SoundscapeEngine::Sakura::tune(std::span<const float, soundBiomeCount - 1> room, V2 rush) {
    schoolRush = rush;
    const auto &b0 = profiles[0];
    colour = {b0.roomDamp, b0.roomFb, b0.roomWet, b0.roomMod, b0.warmth, b0.airLevel,
              b0.trickleLevel, b0.dropLevel, b0.bambooLevel, b0.waterBedMix};
    for (size_t i = 0; i < room.size(); ++i) {
        const auto &p = profiles[i + 1];
        colour.damp += room[i] * (p.roomDamp - b0.roomDamp);
        colour.feedback += room[i] * (p.roomFb - b0.roomFb);
        colour.wetMix += room[i] * (p.roomWet - b0.roomWet);
        colour.modDepth += room[i] * (p.roomMod - b0.roomMod);
        colour.warmth += room[i] * (p.warmth - b0.warmth);
        colour.airLevel += room[i] * (p.airLevel - b0.airLevel);
        colour.trickleLevel += room[i] * (p.trickleLevel - b0.trickleLevel);
        colour.dropLevel += room[i] * (p.dropLevel - b0.dropLevel);
        colour.bambooLevel += room[i] * (p.bambooLevel - b0.bambooLevel);
        colour.waterBedMix += room[i] * (p.waterBedMix - b0.waterBedMix);
    }
}

void SoundscapeEngine::Sakura::select(int habitat, uint32_t seed, uint32_t mask) {
    switches = mask;
    if (biome == habitat && tankSeed == seed)
        return;
    tankSeed = seed;
    rng = hash(seed ^ (0x517cc1b7u * (habitat + 3)));
    gardenRng = hash(seed ^ 0x9e3779b9u ^ uint32_t(habitat + 11));
    shoRng = hash(seed ^ 0x85ebca6bu ^ uint32_t(habitat + 29));
    biome = std::clamp(habitat, 0, int(profiles.size()) - 1);
    modeIdx = 0;
    modeTimer = 82.f + 48.f * random();
    macroAge = 0.f;
    macroDuration = 110.f + 65.f * random();
    macroStart = .68f;
    macroTarget = .86f;
    macroLevel = .68f;
    lastKotoArp = lastKotoMel = lastShakuHook = lastHonkyokuArtic = lastDetail = lastLeadVoice = lastMotif = -1;
    convState = ConvState::Idle;
    convTimer = 0.f;
    gardenRest = false;
    consecutiveExchanges = 0;
    gongTimer = 0.f;
    bedPreviewTime.fill(0.f);
    bedPhase1 = random() * 2.f * pi;
    bedPhase2 = random() * 2.f * pi;
    bedPhase3 = random() * 2.f * pi;
    bedPhase4 = random() * 2.f * pi;
    if (bedLevels[1] <= 1e-5f) {
        shoBreathPhase = 0.f;
        shoInitialized = false;
        shoResting = false;
        shoShiftsSinceRest = 0;
        shoPipeAmp.fill(0.f);
        shoPipeTarget.fill(0.f);
        shoPipeDelay.fill(0.f);
    }
    // Start gently after a brief 2.4-3.6 s garden breath so the tank greets the listener peacefully.
    quietSinceEnd = 0.f;
    nextRestSec = 2.4f + 1.2f * random();
    detailTimer = 8.0f + 5.0f * random();
    trickleTimer = .15f;
    dropTimer = 2.2f + 2.5f * gardenRand();
    bambooTimer = 6.5f + 6.0f * gardenRand();
}

void SoundscapeEngine::Sakura::trigger(const SoundEvent &event, uint32_t mask) {
    SV voice = event.sakuraVoice;
    if (!event.preview) {
        switch (event.cue) {
        case SoundCue::GlassTap:
            voice = SV::GlassTap;
            break;
        case SoundCue::FeedDrop:
            voice = SV::FeedDrop;
            break;
        case SoundCue::MedusaGong:
            voice = SV::MedusaGong;
            break;
        default:
            return;
        }
        if (!(mask & soundClassBit(voice)))
            return;
        if (voice == SV::MedusaGong) {
            if (gongTimer > 0.f)
                return;
            gongTimer = 20.f + random() * 14.f;
        }
    }
    if (voice == SV::Matsukaze || voice == SV::ShoBed) {
        bedPreviewTime[size_t(voice)] = (voice == SV::ShoBed) ? 6.5f : 6.0f;
        if (voice == SV::ShoBed) {
            shoResting = false;
            shoInitialized = true;
            shoBreathPhase = 0.f;
            shoShiftsSinceRest = 0;
            applyShoVoicing(0, false, true);
            shoChordTimer = 2.4f;
        }
        return;
    }
    switch (voice) {
    case SV::KotoArpeggio:
        spawnKotoArpeggio(event.pan, event.intensity, event.preview, false);
        break;
    case SV::KotoMelody:
        spawnKotoMelody(event.pan, event.intensity, event.preview);
        break;
    case SV::KotoHarmonics:
        spawnKotoHarmonics(event.pan, event.intensity, event.preview);
        break;
    case SV::KotoPlucks:
        spawnKotoPlucks(event.pan, event.intensity, event.preview);
        break;
    case SV::ShakuOtsu:
        spawnShakuhachi(SV::ShakuOtsu, ShakuOctave::Otsu, event.pan, event.intensity, event.preview);
        break;
    case SV::ShakuKan:
        spawnShakuhachi(SV::ShakuKan, ShakuOctave::Kan, event.pan, event.intensity, event.preview);
        break;
    case SV::ShakuDaikan:
        spawnShakuhachi(SV::ShakuDaikan, ShakuOctave::Daikan, event.pan, event.intensity, event.preview);
        break;
    case SV::ShakuHonkyoku: {
        // Match the habitat's octave register (Kan in arctic/reef/tide biomes where Otsu is off).
        bool useKan = sakuraCatalog[size_t(SV::ShakuOtsu)].weights[biome] == 0;
        spawnShakuhachi(SV::ShakuHonkyoku, useKan ? ShakuOctave::Kan : ShakuOctave::Otsu,
                        event.pan, event.intensity, event.preview);
        break;
    }
    case SV::FeedDrop:
        spawnFeedRipples(event.pan, event.intensity, event.preview);
        break;
    case SV::Suikinkutsu:
    case SV::OrinBell:
    case SV::ShishiOdoshi:
    case SV::TaikoPulse:
    case SV::FurinChime:
    case SV::GlassTap:
    case SV::MedusaGong:
        spawnAccent(voice, event.pan, event.intensity, event.preview, event.size);
        break;
    default:
        break;
    }
}

void SoundscapeEngine::Sakura::pluckKotoString(const KotoNoteEvent &ev, uint32_t classBit, bool preview) {
    KotoString *slot = nullptr;
    for (auto &s : kotoStrings) {
        if (!s.active) {
            slot = &s;
            break;
        }
    }
    if (!slot) {
        float bestAge = -1.f;
        for (auto &s : kotoStrings) {
            if (s.age > bestAge) {
                bestAge = s.age;
                slot = &s;
            }
        }
    }
    if (!slot)
        return;

    *slot = {};
    slot->active = true;
    slot->preview = preview;
    slot->harmonic = ev.harmonic;
    slot->oshiHanashi = ev.oshiHanashi;
    slot->biome = biome;
    slot->classBit = classBit;
    slot->age = 0.f;
    slot->pan = clamp(ev.pan, -.88f, .88f);
    slot->gain = clamp(ev.velocity, .15f, 1.4f);
    slot->release = 1.f;
    slot->baseHz = std::clamp(ev.hz, 70.f, 2200.f);

    if (ev.bendSemi < -0.01f) {
        slot->bendStart = -ev.bendSemi;
        slot->bendEnd = 0.f;
    } else {
        slot->bendStart = 0.f;
        slot->bendEnd = ev.bendSemi;
    }
    slot->bendDelay = std::max(0.f, ev.bendDelay);
    slot->bendDur = std::max(.12f, ev.bendDur);
    slot->currentHz = slot->baseHz * std::exp2(slot->bendStart / 12.f);
    slot->vibAmt = ev.vibAmt;
    slot->vibRate = 3.6f + 1.1f * random();
    slot->noiseState = rng ^ uint32_t(slot->baseHz * 29.f) ^ 0x9e3779b9u;

    // Acoustic 13-string silk koto:
    // - Clean, tactile ivory tsume snap near the fixed ryukaku bridge (beta ~ 0.105)
    // - Strong hollow paulownia (kiri) mid-wood projection (NO electric guitar overdrive!)
    // - Stretched silk-string stiffness partials (7..14) creating a delicate metallic shimmer after the pluck!
    float regT = clamp((std::log2(slot->baseHz) - 7.f) / 3.4f);
    slot->stiffness = .00028f * (1.12f - .44f * regT);
    slot->tsumeBright = ev.harmonic ? .20f : (ev.sukuizume ? .70f : 1.18f);
    slot->shimmerAmt = ev.harmonic ? .18f : (ev.sukuizume ? .14f : .34f);

    float beta = ev.harmonic ? .50f : (ev.sukuizume ? .19f : .105f);
    float bright = slot->tsumeBright * clamp(colour.warmth, .78f, 1.24f);
    float maxHz = sr * .36f;
    int count = 0;

    for (size_t k = 0; k < KotoString::maxPartials; ++k) {
        float n = float(k + 1);
        float stretch = std::sqrt(1.f + slot->stiffness * n * n);
        float ratio = n * stretch;
        float pHz = slot->baseHz * ratio;
        if (pHz >= maxHz)
            break;
        float nyqTaper = smooth01((maxHz - pHz) / (sr * .08f));

        float comb = std::abs(std::sin(pi * n * beta));
        if (ev.harmonic) {
            if (k == 1)
                comb = 1.0f;
            else if (k == 3)
                comb = .26f;
            else if (k == 0)
                comb = .07f;
            else
                comb = 0.f;
        } else {
            if (k == 0)
                comb = mix(.34f, .56f, regT); // Open hollow acoustic low-end (not electric-guitar fundamental)
            else if (k == 1)
                comb = std::max(comb, .92f);
            else if (k == 2)
                comb = std::max(comb, .84f);
            else if (k == 3)
                comb = std::max(comb, .64f);
            else if (k >= 6)
                comb = std::max(comb, .32f); // Delicate metallic upper-partial halo!
        }

        float spectral = comb / std::pow(n, ev.sukuizume ? 1.05f : .80f);
        if (k >= 2)
            spectral *= bright;

        // Emphasize hollow wood midrange (~1.35 kHz) and delicate post-pluck metallic shimmer (~3.2-5.5 kHz).
        float woodFormant = 1.f + .36f * std::exp(-std::pow(std::log2(pHz / 1380.f) / .72f, 2.f));
        float metalHalo = (k >= 6 && !ev.harmonic)
                              ? (1.f + .65f * slot->shimmerAmt *
                                           std::exp(-std::pow(std::log2(pHz / 3800.f) / .85f, 2.f)))
                              : 1.f;
        spectral *= woodFormant * metalHalo * nyqTaper;

        slot->ratio[size_t(count)] = ratio;
        // Fast crisp acoustic soundboard burst (faster initial drop than electric guitar!).
        slot->ampV[size_t(count)] = spectral * (ev.harmonic ? .22f : .84f);
        slot->decV[size_t(count)] = (3.8f + 1.6f * regT) + .58f * std::pow(n, 1.38f);
        // Transparent singing silk sustain + lingering delicate metallic overtone shimmer on partials 6..13.
        float shimmerSustain = (k >= 6 && !ev.harmonic) ? 1.35f : 1.f;
        slot->ampH[size_t(count)] = spectral * (ev.harmonic ? .78f : .34f) * shimmerSustain / std::pow(n, .26f);
        slot->decH[size_t(count)] =
            (ev.harmonic ? .62f : (.64f + .48f * regT)) +
            (k >= 6 ? (.10f * std::pow(n, 1.15f)) : (.18f * std::pow(n, 1.28f)));
        slot->beatRate[size_t(count)] = .65f + .42f * n * (.65f + .7f * random());
        slot->phase[size_t(count)] = (k == 0 ? 0.f : random() * .16f);
        ++count;
    }
    slot->partialCount = std::max(1, count);
    slot->duration = ev.harmonic ? (4.3f - .8f * regT) : (5.4f - 2.0f * regT);
}

void SoundscapeEngine::Sakura::spawnKotoMotifCall(int motifIdx, float pan, float level) {
    auto slot = std::find_if(kotoPhrases.begin(), kotoPhrases.end(), [](const auto &p) { return !p.active; });
    if (slot == kotoPhrases.end())
        slot = kotoPhrases.begin();
    auto &p = *slot;
    p = {};
    p.active = true;
    p.preview = false;
    p.biome = biome;
    p.classBit = soundClassBit(SV::KotoMelody);

    const auto &m = sharedMotifs[size_t(motifIdx % int(sharedMotifs.size()))];
    convBeat = currentBeatSec() * (.96f + .08f * random());
    // One performance clock for both players. Shape the path to the last
    // attack separately from its written sustain, which also cues the flute.
    motifTimes[0] = 0.f;
    for (int i = 0; i < m.count; ++i)
        motifTimes[size_t(i + 1)] = motifTimes[size_t(i)] + convBeat * m.beats[size_t(i)];
    float landing = motifTimes[size_t(m.count - 1)];
    float amount = .17f + .12f * random();
    for (int i = 1; i < m.count - 1; ++i) {
        float &time = motifTimes[size_t(i)];
        time = phraseTime(time, landing, amount);
    }
    convTimer = motifTimes[size_t(m.count)] + convBeat * (.08f + .30f * random());
    // Choose sparingly whether the focal note receives an expressive oshide bend (~55% of calls).
    bool useBend = random() < .55f;
    bool useOshiHanashi = useBend && random() < .40f;

    for (int i = 0; i < m.count && p.count < int(p.notes.size()); ++i) {
        float t = motifTimes[size_t(i)];
        bool focal = (i == m.focalIdx);
        bool first = (i == 0);
        bool last = (i == m.count - 1);
        float vel = (first ? .92f : focal ? .98f : last ? .86f : (.72f + .12f * random())) * level;
        bool sukui = !first && !focal && !last && (random() < .55f);
        float bend = (focal && useBend) ? (random() < .75f ? 1.f : -1.f) : 0.f;
        float bDelay = .12f + .26f * random();
        float bDur = .30f + .35f * random();

        // Optional resonant octave bass anchor on opening or closing tone (classic koto punctuation).
        bool paired = (first || last) && random() < .55f;
        if (paired) {
            p.notes[size_t(p.count++)] = {
                t, scaleHz(m.deg[size_t(i)], -1), vel * .82f, clamp(pan - .10f, -.84f, .84f),
                0.f, 0.f, .35f, 0.f, false, false, false};
        }
        p.notes[size_t(p.count++)] = {
            t + (paired ? .020f : 0.f), scaleHz(m.deg[size_t(i)], 0), vel,
            clamp(pan + .05f * float(i - 2), -.84f, .84f), bend, bDelay, bDur,
            (focal && useBend && random() < .45f) ? (.0035f + .0025f * random()) : 0.f,
            sukui, false, focal && useOshiHanashi};
    }
}

void SoundscapeEngine::Sakura::spawnKotoMotifReply(int motifIdx, float pan, float level) {
    // Whispered 2-3 note poetic koto postlude answering the shakuhachi before deep garden ma.
    auto slot = std::find_if(kotoPhrases.begin(), kotoPhrases.end(), [](const auto &p) { return !p.active; });
    if (slot == kotoPhrases.end())
        slot = kotoPhrases.begin();
    auto &p = *slot;
    p = {};
    p.active = true;
    p.preview = false;
    p.biome = biome;
    const auto &m = sharedMotifs[size_t(motifIdx % int(sharedMotifs.size()))];
    bool useHarm = (switches & soundClassBit(SV::KotoHarmonics)) &&
                   (!(switches & soundClassBit(SV::KotoPlucks)) || random() < .50f);
    p.classBit = soundClassBit(useHarm ? SV::KotoHarmonics : SV::KotoPlucks);
    float t = 0.f;
    int d0 = m.deg[size_t(std::max(0, m.count - 2))];
    int d1 = m.answerTailDeg;

    p.notes[size_t(p.count++)] = {
        t, scaleHz(d0, 0), .74f * level, clamp(pan - .06f, -.84f, .84f),
        0.f, 0.f, .35f, 0.f, true, useHarm, false};
    t += convBeat * (.94f + .12f * random());
    p.notes[size_t(p.count++)] = {
        t, scaleHz(d1, useHarm ? 0 : -1), .80f * level, clamp(pan + .06f, -.84f, .84f),
        0.f, 0.f, .35f, 0.f, false, useHarm, false};
    if (!useHarm && random() < .65f) {
        p.notes[size_t(p.count++)] = {
            t + .024f, scaleHz(d1, 0), .66f * level, clamp(pan + .14f, -.84f, .84f),
            0.f, 0.f, .35f, 0.f, true, true, false}; // Soft octave harmonic ghost
    }
}

void SoundscapeEngine::Sakura::spawnKotoArpeggio(float pan, float level, bool preview, bool duetCompanion,
                                                 int forcedHook) {
    auto slot = std::find_if(kotoPhrases.begin(), kotoPhrases.end(), [](const auto &p) { return !p.active; });
    if (slot == kotoPhrases.end())
        slot = kotoPhrases.begin();
    auto &p = *slot;
    p = {};
    p.active = true;
    p.preview = preview;
    p.biome = biome;
    p.classBit = soundClassBit(SV::KotoArpeggio);

    float beat = currentBeatSec() * (preview ? .78f : (.94f + .12f * random()));
    const auto &arpPool = profiles[biome].arpPool;
    int hook = forcedHook >= 0 ? (forcedHook % 6) : arpPool[size_t(int(random() * 4.f) % 4)];
    if (forcedHook < 0 && hook == lastKotoArp)
        hook = arpPool[size_t((int(random() * 3.f) + 1) % 4)];
    lastKotoArp = hook;

    float baseVel = (duetCompanion ? .78f : .96f) * level;
    float spreadDir = random() < .5f ? 1.f : -1.f;
    bool allowBend = random() < .52f; // Reserve oshide bends selectively rather than on every arpeggio!

    auto add = [&](float t, int deg, int oct, float vel, float panOff, float bendSemi = 0.f,
                   float bendDelay = .16f, float bendDur = .46f, bool sukui = false, bool harm = false) {
        if (p.count >= int(p.notes.size()))
            return;
        float actualBend = allowBend ? bendSemi : 0.f;
        p.notes[size_t(p.count++)] = {
            t, scaleHz(deg, oct), vel * baseVel * (.90f + .18f * random()),
            clamp(pan + panOff * spreadDir, -.84f, .84f), actualBend,
            bendDelay * (.75f + .55f * random()), bendDur * (.80f + .45f * random()),
            0.f, sukui, harm, actualBend > 0.f && random() < .35f};
    };

    switch (hook) {
    case 0: { // Haru no Umi gentle rolling sea waves
        static constexpr int wave1[8] = {0, 2, 3, 5, 6, 5, 3, 2};
        static constexpr int wave2[8] = {0, 2, 3, 4, 5, 4, 3, 0};
        float t = 0.f;
        for (int i = 0; i < 8; ++i) {
            float vel = i == 0 ? .96f : (i == 4 ? .86f : .68f);
            add(t, wave1[i], i == 0 ? -1 : 0, vel, -.28f + .08f * i, 0.f, 0.f, .35f, (i & 1) != 0);
            t += beat * (i == 7 ? .78f : (.32f + .04f * std::abs(i - 4))) * (.94f + .12f * random());
        }
        for (int i = 0; i < 8; ++i) {
            float vel = i == 0 ? .90f : (i == 4 ? .84f : .66f);
            add(t, wave2[i], i == 0 ? -1 : 0, vel, -.24f + .07f * i, i == 5 ? 1.f : 0.f, .16f, .46f,
                (i & 1) != 0);
            t += beat * (i < 5 ? .34f : (.46f + .11f * (i - 5))) * (.94f + .12f * random());
        }
        break;
    }
    case 1: { // Rokudan stately opening cascade & bass anchor
        float t = 0.f;
        add(t, 5, 0, .94f, .14f);
        t += beat * (.86f + .08f * random());
        add(t, 4, 0, .86f, .06f);
        t += beat * .64f;
        add(t, 3, 0, .78f, -.02f, 0.f, 0.f, .35f, true);
        t += beat * .66f;
        add(t, 2, 0, .90f, -.10f);
        add(t + .022f, 0, -1, .86f, -.22f);
        t += beat * 1.18f;
        add(t, 1, 0, .76f, -.08f);
        t += beat * .46f;
        add(t, 2, 0, .80f, -.02f, 0.f, 0.f, .35f, true);
        t += beat * .46f;
        add(t, 3, 0, .90f, .06f, 1.f, .18f, .48f);
        t += beat * 1.15f;
        add(t, 5, 0, .90f, .18f);
        add(t + .020f, 0, 0, .80f, -.14f);
        break;
    }
    case 2: { // Sararin pentatonic silk sweep -> quiet bass resolution
        float t = 0.f;
        float step = std::clamp(beat * .085f, .055f, .105f);
        for (int i = 0; i < 8; ++i) {
            add(t, i, 0, .54f + .06f * i, -.34f + .10f * i, 0.f, 0.f, .3f, i < 3);
            t += step * (1.f + .11f * i);
        }
        t += beat * .95f;
        add(t, 4, 0, .86f, .16f, -1.f, .10f, .44f);
        t += beat * 1.05f;
        add(t, 3, 0, .78f, .04f, 0.f, 0.f, .35f, true);
        t += beat * .72f;
        add(t, 0, -1, .94f, -.20f);
        add(t + .022f, 0, 0, .82f, -.08f);
        break;
    }
    case 3: { // Chidori delicate broken waves
        float t = 0.f;
        static constexpr int pat[9] = {0, 3, 5, 6, 5, 3, 4, 3, 0};
        for (int i = 0; i < 9; ++i) {
            bool bass = (i == 0 || i == 8);
            add(t, pat[i], bass ? -1 : 0, bass ? .94f : (.74f + .12f * (i == 3 || i == 6)),
                -.22f + .06f * i, i == 6 ? 1.f : 0.f, .16f, .44f, (i & 1) != 0);
            t += beat * (i == 5 ? .82f : (i >= 6 ? .56f : .38f)) * (.94f + .12f * random());
        }
        break;
    }
    case 4: { // Awasezume octaves & floating silk fifths
        float t = 0.f;
        add(t, 0, -1, .94f, -.22f);
        add(t + .020f, 0, 0, .86f, -.12f);
        t += beat * .80f;
        static constexpr int mid[5] = {2, 3, 5, 4, 3};
        for (int i = 0; i < 5; ++i) {
            add(t, mid[i], 0, .72f + .10f * (i == 2), -.08f + .08f * i, i == 3 ? 1.f : 0.f, .14f, .40f,
                (i & 1) != 0);
            t += beat * (.40f + .06f * (i == 2));
        }
        t += beat * .55f;
        add(t, 0, -1, .90f, -.16f);
        add(t + .022f, 5, 0, .72f, .20f, 0.f, 0.f, .3f, false, true);
        break;
    }
    default: { // Kakite double-pluck & serene cadence
        float t = 0.f;
        add(t, 0, 0, .86f, -.22f);
        add(t + .068f, 1, 0, .76f, -.16f);
        t += beat * .74f;
        add(t, 2, 0, .80f, -.06f);
        t += beat * .44f;
        add(t, 3, 0, .88f, .04f);
        t += beat * .48f;
        add(t, 5, 0, .92f, .18f, 1.f, .18f, .50f);
        t += beat * 1.05f;
        add(t, 3, 0, .76f, .04f, 0.f, 0.f, .35f, true);
        t += beat * .62f;
        add(t, 0, -1, .94f, -.18f);
        break;
    }
    }
    if (!preview)
        p.shapeTiming(.10f + .08f * random());
}

void SoundscapeEngine::Sakura::spawnKotoMelody(float pan, float level, bool preview, int forcedHook) {
    auto slot = std::find_if(kotoPhrases.begin(), kotoPhrases.end(), [](const auto &p) { return !p.active; });
    if (slot == kotoPhrases.end())
        slot = kotoPhrases.begin();
    auto &p = *slot;
    p = {};
    p.active = true;
    p.preview = preview;
    p.biome = biome;
    p.classBit = soundClassBit(SV::KotoMelody);

    float beat = currentBeatSec() * (preview ? .78f : (.94f + .12f * random()));
    int hook = forcedHook >= 0 ? (forcedHook % 5) : int(random() * 5.f) % 5;
    if (forcedHook < 0 && hook == lastKotoMel)
        hook = (hook + 1) % 5;
    lastKotoMel = hook;

    float baseVel = .96f * level;
    auto add = [&](float t, int deg, int oct, float vel, float panOff, float bendSemi = 0.f,
                   bool sukui = false) {
        if (p.count >= int(p.notes.size()))
            return;
        // Selective, varied oshide bends (not every phrase bends the same way!).
        float actualBend = (std::abs(bendSemi) > 0.f && random() < .68f) ? bendSemi : 0.f;
        p.notes[size_t(p.count++)] = {
            t, scaleHz(deg, oct), vel * baseVel * (.90f + .16f * random()),
            clamp(pan + panOff, -.84f, .84f), actualBend,
            .10f + .26f * random(), .28f + .38f * random(),
            (std::abs(actualBend) > 0.f && random() < .40f) ? (.0035f + .0025f * random()) : 0.f,
            sukui, false, actualBend > 0.f && random() < .35f};
    };

    switch (hook) {
    case 0: {
        float t = 0.f;
        add(t, 3, 0, .90f, -.08f);
        t += beat * .90f;
        add(t, 3, 0, .74f, -.04f, 0.f, true);
        t += beat * .90f;
        add(t, 4, 0, .96f, .08f, 1.f);
        t += beat * 1.55f;
        add(t, 3, 0, .84f, .02f);
        t += beat * .68f;
        add(t, 2, 0, .80f, -.08f, 0.f, true);
        t += beat * .82f;
        add(t, 0, 0, .94f, -.12f);
        add(t + .022f, 0, -1, .82f, -.20f);
        break;
    }
    case 1: {
        float t = 0.f;
        add(t, 5, 0, .94f, .14f);
        t += beat * .80f;
        add(t, 4, 0, .84f, .08f);
        t += beat * .48f;
        add(t, 3, 0, .80f, .02f, 0.f, true);
        t += beat * .52f;
        add(t, 2, 0, .90f, -.06f);
        t += beat * 1.05f;
        add(t, 3, 0, .86f, .02f, 1.f);
        t += beat * 1.15f;
        add(t, 1, 0, .78f, -.10f, 0.f, true);
        t += beat * .72f;
        add(t, 0, 0, .94f, -.14f);
        break;
    }
    case 2: {
        float t = 0.f;
        add(t, 0, -1, .98f, -.20f);
        t += beat * 1.05f;
        add(t, 3, 0, .86f, .02f);
        t += beat * .58f;
        add(t, 5, 0, .94f, .16f, 1.f);
        t += beat * 1.38f;
        add(t, 4, 0, .80f, .10f, 0.f, true);
        t += beat * .62f;
        add(t, 3, 0, .88f, .02f);
        t += beat * .95f;
        add(t, 0, 0, .92f, -.12f);
        break;
    }
    case 3: {
        float t = 0.f;
        add(t, 0, 0, .88f, -.14f);
        t += beat * .66f;
        add(t, 2, 0, .80f, -.06f, 0.f, true);
        t += beat * .68f;
        add(t, 3, 0, .94f, .04f, 1.f);
        t += beat * 1.75f;
        add(t, 5, 0, .90f, .16f);
        t += beat * .62f;
        add(t, 3, 0, .84f, .02f, 0.f, true);
        t += beat * .86f;
        add(t, 0, -1, .94f, -.16f);
        break;
    }
    default: {
        float t = 0.f;
        add(t, 6, 0, .92f, .18f, -1.f);
        t += beat * 1.05f;
        add(t, 5, 0, .86f, .12f);
        t += beat * .54f;
        add(t, 3, 0, .90f, -.02f, 0.f, true);
        t += beat * 1.10f;
        add(t, 2, 0, .82f, -.08f);
        t += beat * .68f;
        add(t, 0, 0, .94f, -.16f);
        break;
    }
    }
    if (!preview)
        p.shapeTiming(.18f + .12f * random());
}

void SoundscapeEngine::Sakura::spawnKotoHarmonics(float pan, float level, bool preview) {
    auto slot = std::find_if(kotoPhrases.begin(), kotoPhrases.end(), [](const auto &p) { return !p.active; });
    if (slot == kotoPhrases.end())
        slot = kotoPhrases.begin();
    auto &p = *slot;
    p = {};
    p.active = true;
    p.preview = preview;
    p.biome = biome;
    p.classBit = soundClassBit(SV::KotoHarmonics);

    float beat = currentBeatSec() * (preview ? .76f : 1.f);
    static constexpr int pats[3][4] = {{0, 2, 3, 5}, {5, 4, 3, 0}, {0, 3, 5, 3}};
    const auto &pat = pats[int(random() * 3.f) % 3];
    float t = 0.f;
    for (int i = 0; i < 4; ++i) {
        p.notes[size_t(p.count++)] = {
            t, scaleHz(pat[i], 0), (.76f - .06f * i) * level,
            clamp(pan + (-.20f + .14f * i), -.84f, .84f), 0.f, 0.f, .35f, 0.f, false, true, false};
        t += beat * (.85f + .32f * random());
    }
}

void SoundscapeEngine::Sakura::spawnKotoPlucks(float pan, float level, bool preview) {
    auto slot = std::find_if(kotoPhrases.begin(), kotoPhrases.end(), [](const auto &p) { return !p.active; });
    if (slot == kotoPhrases.end())
        slot = kotoPhrases.begin();
    auto &p = *slot;
    p = {};
    p.active = true;
    p.preview = preview;
    p.biome = biome;
    p.classBit = soundClassBit(SV::KotoPlucks);

    float beat = currentBeatSec() * (preview ? .76f : 1.f);
    int count = preview ? 3 : (1 + int(random() * 3.f));
    static constexpr int figs[3][3] = {{3, 4, 3}, {0, 2, 3}, {5, 3, 0}};
    const auto &fig = figs[int(random() * 3.f) % 3];
    float t = 0.f;
    for (int i = 0; i < count; ++i) {
        bool bend = (i == count - 1) && (random() < .42f);
        p.notes[size_t(p.count++)] = {
            t, scaleHz(fig[i % 3], i == 0 && random() < .35f ? -1 : 0),
            (.86f - .10f * i) * level, clamp(pan + .16f * (i - 1), -.84f, .84f),
            bend ? (random() < .65f ? 1.f : -1.f) : 0.f, .14f + .20f * random(), .36f + .26f * random(),
            0.f, i == 1, false, false};
        t += beat * (.76f + .52f * random());
    }
}

void SoundscapeEngine::Sakura::spawnFeedRipples(float pan, float level, bool preview) {
    // Keep the immediate feeding response underneath an ongoing phrase.
    auto playing = [](const auto &v) { return v.active && v.classBit != soundClassBit(SV::FeedDrop); };
    if (!preview && (convState != ConvState::Idle ||
                     std::any_of(shakuVoices.begin(), shakuVoices.end(), playing) ||
                     std::any_of(kotoPhrases.begin(), kotoPhrases.end(), playing)))
        level *= .72f;
    spawnAccent(SV::FeedDrop, pan, level, preview, 1.f);

    auto slot = std::find_if(kotoPhrases.begin(), kotoPhrases.end(), [](const auto &p) { return !p.active; });
    if (slot == kotoPhrases.end())
        slot = kotoPhrases.begin();
    auto &p = *slot;
    p = {};
    p.active = true;
    p.preview = preview;
    p.biome = biome;
    p.classBit = soundClassBit(SV::FeedDrop);

    static constexpr int steps[4] = {0, 2, 3, 5};
    for (int i = 0; i < 4; ++i) {
        p.notes[size_t(p.count++)] = {
            .035f + .095f * float(i), scaleHz(steps[i], 0), (1.00f - .08f * i) * level,
            clamp(pan + .12f * float(i - 1), -.86f, .86f), i == 3 ? 1.f : 0.f, .10f, .32f, 0.f, false, false, false};
    }
}

void SoundscapeEngine::Sakura::spawnShakuMotifAnswer(SakuraVoice voice, ShakuOctave oct, int motifIdx,
                                                     float pan, float level) {
    // The shakuhachi answers the EXACT melodic idea the koto just stated, with human breath,
    // occasional gentle ornamentation or consequent resolution, and restrained expression!
    ShakuVoice *slot = nullptr;
    for (auto &v : shakuVoices) {
        if (!v.active) {
            slot = &v;
            break;
        }
    }
    if (!slot)
        slot = (shakuVoices[0].age >= shakuVoices[1].age) ? &shakuVoices[0] : &shakuVoices[1];

    *slot = {};
    slot->active = true;
    slot->preview = false;
    slot->biome = biome;
    slot->classBit = soundClassBit(voice);
    slot->octave = oct;
    slot->age = 0.f;
    slot->pan = clamp(pan, -.78f, .78f);
    slot->panDrift = randomSigned() * .10f;
    // Balanced 2.5-3.5 dB softer than v2, with focused Kan/Daikan core (not washed out by breath!).
    slot->gain = level * (oct == ShakuOctave::Daikan ? .46f : oct == ShakuOctave::Kan ? .54f : .64f);
    slot->release = 1.f;
    slot->lastNoteIdx = -1;
    slot->noiseState = rng ^ 0x6c8e9cf5u;

    const auto &m = sharedMotifs[size_t(motifIdx % int(sharedMotifs.size()))];
    // A shared motif uses the koto's tuning. The solo flute's low note
    // can be several semitones away, even in the same habitat.
    int octave = 1 + int(oct);
    int highest = std::max(m.answerTailDeg, *std::max_element(m.deg.begin(), m.deg.begin() + m.count));
    while (scaleHz(highest, octave) > midiToHz(91.f))
        --octave;
    auto hzOf = [&](int deg) { return scaleHz(deg, octave); };

    // Let the answer take slightly more time, retaining the call's inflections.
    float stretch = 1.01f + .06f * random();
    float beat = convBeat * stretch;
    float cursor = 0.f;
    // Choose at most ONE meaningful expressive moment per answer (sometimes pure stillness!).
    bool addSuriStart = random() < .32f;
    bool addYuriFocal = random() < .58f;
    bool addConsequent = random() < .55f && m.deg[size_t(m.count - 1)] != m.answerTailDeg;
    float phraseAttack = .16f + .11f * random(); // Soft breath-first entry

    for (int i = 0; i < m.count && slot->noteCount < int(slot->notes.size()); ++i) {
        int deg = m.deg[size_t(i)];
        float end = motifTimes[size_t(i + 1)] * stretch;
        bool first = (i == 0);
        bool focal = (i == m.focalIdx);
        bool last = (i == m.count - 1) && !addConsequent;

        ShakuArtic artic = ShakuArtic::Pure;
        float hz0 = hzOf(deg);
        float hz1 = hz0;
        if (first && addSuriStart) {
            artic = ShakuArtic::Suriage;
            hz0 = hzOf(deg - 1);
            if (hz0 < hz1 * .84f)
                hz0 = hz1 * .90f;
        } else if (focal && addYuriFocal) {
            artic = ShakuArtic::Yuri;
        } else if (last && random() < .32f) {
            artic = ShakuArtic::Meri;
        }

        // Dynamic human blowing pressure arc: soft whisper entry -> swell on focal note -> gentle taper!
        float pArc = first ? (.66f + .12f * random())
                     : focal ? (.86f + .16f * random())
                     : last  ? (.60f + .12f * random())
                             : (.72f + .14f * random());
        float atari = (!first && !focal && random() < .26f) ? hzOf(deg + 1) : 0.f;
        // Varied finger transition: mostly crisp 5-8 ms finger step, occasional gentle 22-30 ms connection.
        float tau = (artic == ShakuArtic::Suriage || artic == ShakuArtic::Surisage)
                        ? .026f
                        : (random() < .72f ? (.0045f + .0030f * random()) : (.018f + .014f * random()));
        // Subtle human intonation imperfection (+/- 8 cents).
        float into = std::exp2(randomSigned() * .08f / 12.f);
        float bRich = (oct == ShakuOctave::Daikan ? .78f : oct == ShakuOctave::Kan ? .86f : 1.00f) *
                      (.90f + .20f * random());

        slot->notes[size_t(slot->noteCount++)] = {
            cursor, end, hz0, hz1, pArc, bRich, atari, .82f + .30f * random(),
            3.3f + 1.4f * random(), .35f + .65f * random(), .006f + .008f * random(), into, tau,
            phraseAttack, first, artic};
        cursor = end;
    }

    if (addConsequent && slot->noteCount < int(slot->notes.size())) {
        cursor += beat * (.50f + .35f * random()); // Tender natural inhalation before resolving home
        float dur = beat * (1.75f + .65f * random());
        float hzT = hzOf(m.answerTailDeg);
        bool meriEnd = random() < .45f;
        slot->notes[size_t(slot->noteCount++)] = {
            cursor, cursor + dur, hzT, hzT, .64f + .10f * random(), 1.12f, 0.f, .85f,
            3.4f + .9f * random(), .55f + .55f * random(), .006f + .006f * random(),
            std::exp2(randomSigned() * .07f / 12.f), .006f, .18f + .09f * random(), true,
            meriEnd ? ShakuArtic::Meri : ShakuArtic::Pure};
        cursor += dur;
    }

    if (slot->noteCount > 0) {
        slot->currentHz = slot->notes[0].hzStart;
        slot->duration = cursor + .50f;
    } else {
        slot->active = false;
    }
}

void SoundscapeEngine::Sakura::spawnShakuhachi(SakuraVoice voice, ShakuOctave oct, float pan, float level,
                                               bool preview, int forcedHook) {
    ShakuVoice *slot = nullptr;
    for (auto &v : shakuVoices) {
        if (!v.active) {
            slot = &v;
            break;
        }
    }
    if (!slot)
        slot = (shakuVoices[0].age >= shakuVoices[1].age) ? &shakuVoices[0] : &shakuVoices[1];

    *slot = {};
    slot->active = true;
    slot->preview = preview;
    slot->biome = biome;
    slot->classBit = soundClassBit(voice);
    slot->octave = oct;
    slot->age = 0.f;
    slot->pan = clamp(pan, -.78f, .78f);
    slot->panDrift = randomSigned() * .10f;
    // Bring flute down 2.5-3.5 dB overall while keeping Kan & Daikan focused rather than breath-washed.
    slot->gain = level * (oct == ShakuOctave::Daikan ? .46f : oct == ShakuOctave::Kan ? .54f : .64f);
    slot->release = 1.f;
    slot->lastNoteIdx = -1;
    slot->noiseState = rng ^ 0x6c8e9cf5u;

    const auto &prof = profiles[biome];
    const auto &semi = modeSemitones[size_t(prof.modes[size_t(modeIdx % 4)])];

    auto rawMidi = [&](int degree, int extraOct = 0) {
        int baseOct = (oct == ShakuOctave::Otsu) ? 0 : (oct == ShakuOctave::Kan) ? 1 : 2;
        int d = degree;
        int o = baseOct + extraOct;
        while (d < 0) {
            d += 5;
            --o;
        }
        while (d >= 5) {
            d -= 5;
            ++o;
        }
        return prof.shakuRoMidi + o * 12 + semi[size_t(d)];
    };

    // Temporary phrase specification so we can transpose the ENTIRE phrase cleanly as a unit
    // whenever any note would exceed MIDI 91 (prevents awkward single-note octave jumps on Sunlit Reef!).
    struct Spec {
        bool isRest{};
        float durBeats{};
        int deg{};
        float pressure{};
        bool breathBreak{};
        ShakuArtic artic{ShakuArtic::Pure};
        int glideFromDeg{-99};
        int atariDeg{-99};
        float breathAmt{1.f};
        float articDepth{1.f};
    };
    std::array<Spec, 16> specs{};
    int specCount = 0;
    auto addN = [&](float durBeats, int deg, float pressure, bool breathBreak,
                    ShakuArtic artic = ShakuArtic::Pure, int glideFromDeg = -99, int atariDeg = -99,
                    float breathAmt = 1.0f, float articDepth = 1.f) {
        if (specCount < int(specs.size()))
            specs[size_t(specCount++)] = {false, durBeats, deg, pressure, breathBreak, artic, glideFromDeg,
                                          atariDeg, breathAmt, articDepth};
    };
    auto addR = [&](float restBeats) {
        if (specCount < int(specs.size()))
            specs[size_t(specCount++)] = {true, restBeats};
    };

    // Selective expression rolls: prevent predictable vibrato or slides on every single phrase!
    bool allowSlide = random() < .42f;
    bool allowYuri = random() < .62f;

    if (voice == SV::ShakuHonkyoku) {
        const auto &hPool = prof.honkyokuPool;
        int art = forcedHook >= 0 ? (forcedHook % 4) : hPool[size_t(int(random() * 4.f) % 4)];
        if (forcedHook < 0 && art == lastHonkyokuArtic)
            art = hPool[size_t((int(random() * 3.f) + 1) % 4)];
        lastHonkyokuArtic = art;

        if (art == 0) {
            addN(2.3f, 0, .88f, true, ShakuArtic::Muraiki, -99, -99, 1.45f, 1.0f);
            addN(1.0f, 2, .74f, false, ShakuArtic::Pure, -99, 3, 1.00f);
            addN(1.8f, 3, .82f, false, allowYuri ? ShakuArtic::Yuri : ShakuArtic::Pure, -99, -99, .95f);
            addR(.65f);
            addN(2.2f, 0, .62f, true, ShakuArtic::Meri, -99, -99, 1.15f, .90f);
        } else if (art == 1) {
            addN(1.4f, 2, .72f, true, ShakuArtic::Pure, -99, -99, 1.02f);
            addN(3.4f, 0, .82f, false, ShakuArtic::Korokoro, -99, -99, 1.10f, 1.0f);
            addN(1.6f, 0, .60f, false, ShakuArtic::Pure, -99, -99, 1.05f);
        } else if (art == 2) {
            addN(1.3f, 3, .76f, true, allowSlide ? ShakuArtic::Suriage : ShakuArtic::Pure, 2, -99, 1.00f);
            addN(3.2f, 3, .84f, false, ShakuArtic::Tamane, -99, -99, 1.06f, 1.0f);
            addN(1.8f, 2, .64f, false, ShakuArtic::Meri, -99, -99, 1.12f, .80f);
        } else {
            addN(2.7f, 3, .84f, true, ShakuArtic::Karakara, -99, 4, 1.00f, 1.0f);
            addR(.50f);
            addN(1.0f, 2, .72f, true, ShakuArtic::Pure, -99, -99, 1.02f);
            addN(2.0f, 0, .64f, false, ShakuArtic::Surisage, -99, -99, 1.12f, .82f);
        }
    } else if (oct == ShakuOctave::Otsu) {
        int hook = forcedHook >= 0 ? (forcedHook % 5) : int(random() * 5.f) % 5;
        if (forcedHook < 0 && hook == lastShakuHook)
            hook = (hook + 1) % 5;
        lastShakuHook = hook;

        if (hook == 0) {
            // Haru no Umi Dawn Melody — lyrical, restrained, human dynamics
            addN(1.5f, 3, .72f, true, allowSlide ? ShakuArtic::Suriage : ShakuArtic::Pure, 2, -99, 1.02f);
            addN(.75f, 4, .82f, false, ShakuArtic::Pure, -99, -99, .96f);
            addN(.75f, 3, .78f, false, ShakuArtic::Pure, -99, 4, .96f);
            addN(1.7f, 2, .68f, false, ShakuArtic::Pure, -99, -99, 1.04f);
            addR(.75f);
            addN(.80f, 3, .80f, true, ShakuArtic::Pure, -99, -99, .98f);
            addN(2.0f, 5, .92f, false, allowYuri ? ShakuArtic::Yuri : ShakuArtic::Kari, -99, 4, .96f);
            addN(.72f, 4, .78f, false, ShakuArtic::Pure, -99, -99, 1.00f);
            addN(.82f, 3, .72f, false, ShakuArtic::Pure, -99, -99, 1.02f);
            addN(2.1f, 0, .62f, false, ShakuArtic::Pure, -99, -99, 1.10f);
        } else if (hook == 1) {
            // Rokudan Heterophonic Aria
            addN(1.5f, 5, .86f, true, ShakuArtic::Pure, -99, 4, .98f);
            addN(.85f, 4, .80f, false, ShakuArtic::Meri, -99, -99, 1.06f, .65f);
            addN(.85f, 3, .76f, false, ShakuArtic::Pure, -99, -99, .98f);
            addN(1.6f, 2, .70f, false, allowYuri ? ShakuArtic::Yuri : ShakuArtic::Pure, -99, -99, 1.04f);
            addR(.65f);
            addN(.68f, 1, .68f, true, ShakuArtic::Pure, -99, -99, 1.06f);
            addN(.70f, 2, .78f, false, ShakuArtic::Pure, -99, -99, 1.00f);
            addN(1.7f, 3, .88f, false, ShakuArtic::Pure, -99, 4, .96f);
            addN(.80f, 2, .72f, false, ShakuArtic::Pure, -99, -99, 1.04f);
            addN(2.1f, 0, .62f, false, ShakuArtic::Pure, -99, -99, 1.12f);
        } else if (hook == 2) {
            // Moonlit Bridge Lament
            addN(1.2f, 0, .68f, true, ShakuArtic::Pure, -99, -99, 1.08f);
            addN(.72f, 2, .78f, false, ShakuArtic::Pure, -99, -99, 1.00f);
            addN(1.3f, 3, .86f, false, ShakuArtic::Pure, -99, 4, .96f);
            addN(1.8f, 4, .90f, false, allowYuri ? ShakuArtic::Yuri : ShakuArtic::Pure, -99, -99, .98f);
            addR(.62f);
            addN(.68f, 3, .76f, true, ShakuArtic::Pure, -99, -99, 1.00f);
            addN(.68f, 2, .72f, false, ShakuArtic::Pure, -99, -99, 1.04f);
            addN(.85f, 1, .66f, false, ShakuArtic::Meri, -99, -99, 1.10f, .70f);
            addN(2.2f, 0, .60f, false, ShakuArtic::Pure, -99, -99, 1.14f);
        } else if (hook == 3) {
            // River Lanterns (Antecedent -> ma -> Consequent)
            addN(.95f, 0, .68f, true, ShakuArtic::Pure, -99, -99, 1.06f);
            addN(.68f, 1, .74f, false, ShakuArtic::Pure, -99, -99, 1.04f);
            addN(.78f, 2, .80f, false, ShakuArtic::Pure, -99, -99, 1.00f);
            addN(1.9f, 3, .88f, false, ShakuArtic::Kari, -99, 4, .96f, .75f);
            addR(.95f);
            addN(1.1f, 5, .86f, true, ShakuArtic::Pure, -99, -99, .98f);
            addN(.68f, 4, .80f, false, ShakuArtic::Pure, -99, -99, 1.00f);
            addN(.78f, 3, .76f, false, ShakuArtic::Pure, -99, 4, 1.00f);
            addN(.88f, 2, .70f, false, ShakuArtic::Pure, -99, -99, 1.04f);
            addN(2.0f, 0, .60f, false, allowYuri ? ShakuArtic::Yuri : ShakuArtic::Pure, -99, -99, 1.12f);
        } else {
            // Night Temple Song
            addN(1.5f, 2, .74f, true, allowSlide ? ShakuArtic::Suriage : ShakuArtic::Pure, 0, -99, 1.04f);
            addN(.82f, 3, .82f, false, ShakuArtic::Pure, -99, -99, .98f);
            addN(1.5f, 4, .76f, false, ShakuArtic::Meri, -99, -99, 1.08f, .80f);
            addR(.60f);
            addN(.78f, 3, .80f, true, ShakuArtic::Pure, -99, -99, 1.00f);
            addN(1.8f, 5, .90f, false, allowYuri ? ShakuArtic::Yuri : ShakuArtic::Pure, -99, 4, .96f);
            addN(.78f, 3, .74f, false, ShakuArtic::Pure, -99, -99, 1.02f);
            addN(1.9f, 2, .64f, false, allowSlide ? ShakuArtic::Surisage : ShakuArtic::Pure, -99, -99, 1.12f, .80f);
        }
    } else if (oct == ShakuOctave::Kan) {
        int hook = forcedHook >= 0 ? (forcedHook % 4) : int(random() * 4.f) % 4;
        if (forcedHook < 0 && hook == lastShakuHook)
            hook = (hook + 1) % 4;
        lastShakuHook = hook;

        // Refined Kan register breath (0.82..0.92): warm bamboo air halo without overpowering hiss!
        if (hook == 0) {
            addN(1.4f, 0, .74f, true, allowSlide ? ShakuArtic::Suriage : ShakuArtic::Pure, -1, -99, .88f);
            addN(.72f, 2, .82f, false, ShakuArtic::Pure, -99, -99, .84f);
            addN(1.8f, 3, .90f, false, allowYuri ? ShakuArtic::Yuri : ShakuArtic::Pure, -99, 4, .82f);
            addR(.62f);
            addN(.68f, 4, .84f, true, ShakuArtic::Kari, -99, -99, .82f, .70f);
            addN(.68f, 3, .78f, false, ShakuArtic::Pure, -99, -99, .84f);
            addN(.78f, 2, .74f, false, ShakuArtic::Pure, -99, -99, .86f);
            addN(1.9f, 0, .64f, false, ShakuArtic::Pure, -99, -99, .92f);
        } else if (hook == 1) {
            addN(.75f, 3, .80f, true, ShakuArtic::Pure, -99, 4, .84f);
            addN(.58f, 4, .86f, false, ShakuArtic::Pure, -99, -99, .82f);
            addN(.62f, 3, .78f, false, ShakuArtic::Pure, -99, -99, .84f);
            addN(1.5f, 2, .72f, false, ShakuArtic::Pure, -99, -99, .88f);
            addR(.58f);
            addN(.68f, 3, .80f, true, ShakuArtic::Pure, -99, -99, .84f);
            addN(.70f, 5, .90f, false, ShakuArtic::Kari, -99, 4, .80f, .70f);
            addN(.78f, 4, .78f, false, ShakuArtic::Pure, -99, -99, .84f);
            addN(.82f, 3, .74f, false, ShakuArtic::Pure, -99, -99, .86f);
            addN(1.8f, 0, .64f, false, allowYuri ? ShakuArtic::Yuri : ShakuArtic::Pure, -99, -99, .92f);
        } else if (hook == 2) {
            addN(1.2f, 2, .76f, true, allowSlide ? ShakuArtic::Suriage : ShakuArtic::Pure, 0, -99, .86f);
            addN(.72f, 3, .84f, false, ShakuArtic::Pure, -99, -99, .84f);
            addN(1.6f, 4, .86f, false, allowYuri ? ShakuArtic::Yuri : ShakuArtic::Pure, -99, -99, .82f);
            addR(.88f);
            addN(.78f, 3, .78f, true, ShakuArtic::Pure, -99, 4, .84f);
            addN(.78f, 2, .72f, false, ShakuArtic::Pure, -99, -99, .88f);
            addN(1.9f, 0, .64f, false, allowSlide ? ShakuArtic::Surisage : ShakuArtic::Pure, -99, -99, .94f, .72f);
        } else {
            addN(.95f, 0, .74f, true, ShakuArtic::Pure, -99, -99, .88f);
            addN(.72f, 2, .80f, false, ShakuArtic::Pure, -99, -99, .84f);
            addN(2.2f, 3, .86f, false, ShakuArtic::Karakara, -99, 4, .84f, .78f);
            addN(.78f, 2, .74f, false, ShakuArtic::Pure, -99, -99, .88f);
            addN(1.8f, 0, .64f, false, ShakuArtic::Pure, -99, -99, .92f);
        }
    } else {
        // Daikan / Taikan: focused overblown crystal bamboo with delicate (not breathy/hissy) air halo!
        addN(1.3f, 0, .78f, true, allowSlide ? ShakuArtic::Suriage : ShakuArtic::Pure, -1, -99, .80f);
        addN(.78f, 2, .84f, false, ShakuArtic::Pure, -99, -99, .76f);
        addN(1.9f, 3, .88f, false, allowYuri ? ShakuArtic::Yuri : ShakuArtic::Kari, -99, 4, .74f, .72f);
        addN(.82f, 2, .74f, false, ShakuArtic::Pure, -99, -99, .78f);
        addN(1.8f, 0, .64f, false, ShakuArtic::Pure, -99, -99, .84f);
    }

    // Whole-phrase octave transpose if ANY note in the phrase exceeds MIDI 91 (no jarring individual drops!).
    int phraseShift = 0;
    int maxMidi = 0;
    for (int i = 0; i < specCount; ++i) {
        if (specs[size_t(i)].isRest)
            continue;
        maxMidi = std::max(maxMidi, rawMidi(specs[size_t(i)].deg));
        if (specs[size_t(i)].atariDeg != -99)
            maxMidi = std::max(maxMidi, rawMidi(specs[size_t(i)].atariDeg));
    }
    while (maxMidi + phraseShift > 91)
        phraseShift -= 12;

    auto hzOf = [&](int deg) { return midiToHz(float(rawMidi(deg) + phraseShift)); };

    float beat = currentBeatSec() * (preview ? .78f : (.94f + .12f * random()));
    float cursor = 0.f;
    float phraseAttack = .15f + .11f * random(); // Soft, breath-first human attack

    for (int i = 0; i < specCount; ++i) {
        const auto &sp = specs[size_t(i)];
        if (sp.isRest) {
            cursor += sp.durBeats * beat * (.90f + .20f * random());
            continue;
        }
        if (slot->noteCount >= int(slot->notes.size()))
            break;
        float jitter = preview ? .07f : .02f;
        float dur = std::max(.22f, sp.durBeats * beat * (1.f + jitter * randomSigned()));
        float hzTarget = hzOf(sp.deg);
        float hzStart = (sp.glideFromDeg != -99 && sp.artic == ShakuArtic::Suriage) ? hzOf(sp.glideFromDeg) : hzTarget;
        float hzEnd = hzTarget;
        if (sp.artic == ShakuArtic::Surisage) {
            hzStart = hzTarget;
            hzEnd = hzTarget * (.925f + .025f * random()); // Varied tender 0.9-1.4 semitone sigh
        }
        float atari = (sp.atariDeg != -99) ? hzOf(sp.atariDeg) : 0.f;
        // Varied finger transition: crisp 4.5-8 ms step most of the time, occasional soft 20-32 ms settle!
        float tau = (sp.artic == ShakuArtic::Suriage || sp.artic == ShakuArtic::Surisage)
                        ? (.022f + .012f * random())
                        : (random() < .74f ? (.0045f + .0035f * random()) : (.018f + .014f * random()));
        // Subtle human intonation imperfection (+/- 8 cents) and blowing-pressure variation.
        float into = std::exp2(randomSigned() * .08f / 12.f);
        float pHuman = sp.pressure * (.88f + .24f * random());
        float yRate = 3.2f + 1.5f * random();
        float yDelay = .30f + .75f * random();
        float yDepth = .006f + .0085f * random();

        slot->notes[size_t(slot->noteCount++)] = {
            cursor, cursor + dur, hzStart, hzEnd, pHuman, sp.breathAmt * (.90f + .20f * random()),
            atari, sp.articDepth * (.85f + .30f * random()), yRate, yDelay, yDepth, into, tau,
            phraseAttack * (.85f + .30f * random()), sp.breathBreak, sp.artic};
        cursor += dur;
    }

    if (slot->noteCount > 0) {
        if (!preview)
            slot->shapeBreaths(.16f + .14f * random());
        slot->currentHz = slot->notes[0].hzStart * slot->notes[0].intonationRatio;
        slot->duration = cursor + .50f;
    } else {
        slot->active = false;
    }
}

void SoundscapeEngine::Sakura::spawnAccent(SakuraVoice kind, float pan, float level, bool preview, float size) {
    AccentVoice *slot = nullptr;
    for (auto &a : accents) {
        if (!a.active) {
            slot = &a;
            break;
        }
    }
    if (!slot) {
        float oldest = -1.f;
        for (auto &a : accents) {
            if (a.age > oldest) {
                oldest = a.age;
                slot = &a;
            }
        }
    }
    if (!slot)
        return;

    *slot = {};
    slot->active = true;
    slot->preview = preview;
    slot->biome = biome;
    slot->kind = kind;
    slot->classBit = soundClassBit(kind);
    slot->pan = clamp(pan, -.86f, .86f);
    slot->gain = level;
    slot->release = 1.f;
    slot->noiseState = rng ^ uint32_t(kind) * 2654435761u;

    switch (kind) {
    case SV::Suikinkutsu: {
        int count = preview ? 4 : (2 + int(random() * 4.f));
        float t = .02f;
        int deg = int(random() * 5.f) % 5;
        for (int i = 0; i < count && slot->hitCount < int(slot->hits.size()); ++i) {
            float hz = scaleHz(deg + (i % 3) * 2, 1 + (random() < .35f ? 1 : 0));
            slot->hits[size_t(slot->hitCount++)] = {
                t, hz * (.998f + .004f * random()), .84f - .10f * i,
                1.25f + .45f * random(), (.22f * randomSigned())};
            t += (.42f + .62f * random()) * (preview ? .72f : 1.f);
        }
        slot->duration = t + 3.4f;
        break;
    }
    case SV::OrinBell: {
        int deg = int(random() * 3.f) % 3;
        slot->freq = scaleHz(deg == 0 ? 0 : deg == 1 ? 3 : 2, 1);
        slot->paramA = 1.05f + .65f * random();
        slot->duration = preview ? 6.2f : (7.8f + 2.2f * random());
        break;
    }
    case SV::ShishiOdoshi: {
        slot->freq = 285.f + 55.f * random();
        slot->paramA = preview ? .18f : (.32f + .18f * random());
        slot->paramB = .135f + .035f * random();
        slot->duration = slot->paramA + 2.4f;
        break;
    }
    case SV::TaikoPulse: {
        slot->freq = 64.f + 14.f * random();
        slot->hits[0] = {.02f, slot->freq, 1.0f, 1.65f, 0.f};
        slot->hitCount = 1;
        if (preview || random() < .42f) {
            float gap = currentBeatSec() * (preview ? .75f : 1.0f);
            slot->hits[1] = {gap, slot->freq * 1.03f, .64f, 1.85f, .08f * randomSigned()};
            slot->hitCount = 2;
            slot->duration = gap + 3.2f;
        } else {
            slot->duration = 3.2f;
        }
        break;
    }
    case SV::FurinChime: {
        int count = preview ? 3 : (2 + int(random() * 3.f));
        float t = .02f;
        int deg = int(random() * 5.f) % 5;
        for (int i = 0; i < count && slot->hitCount < int(slot->hits.size()); ++i) {
            float hz = scaleHz(deg + i, 2);
            slot->hits[size_t(slot->hitCount++)] = {
                t, hz * (1.f + .002f * randomSigned()), .82f - .14f * i,
                1.15f + .35f * random(), .18f * randomSigned()};
            t += .34f + .46f * random();
        }
        slot->duration = t + 3.2f;
        break;
    }
    case SV::GlassTap: {
        int deg = int(random() * 5.f) % 5;
        slot->freq = scaleHz(deg, 1);
        slot->paramA = 320.f + 90.f * random();
        slot->duration = 1.9f;
        break;
    }
    case SV::FeedDrop: {
        slot->freq = 420.f + 90.f * random();
        slot->duration = .65f;
        break;
    }
    case SV::MedusaGong: {
        float pitchScale = 1.f / std::sqrt(std::max(.5f, size));
        int deg = random() < .6f ? 0 : 3;
        slot->freq = scaleHz(deg, -1) * 1.38f * pitchScale;
        slot->paramA = .75f + .45f * random();
        slot->duration = preview ? 7.0f : 8.8f;
        break;
    }
    default:
        slot->active = false;
        break;
    }
}

void SoundscapeEngine::Sakura::conduct() {
    constexpr float block = 128.f;
    float dt = block / sr;
    gongTimer = std::max(0.f, gongTimer - dt);

    // Advance slow multi-minute jo-ha-kyu macro arc.
    macroAge += dt;
    if (macroAge >= macroDuration) {
        macroStart = macroTarget;
        float r = random();
        macroTarget = r < .34f ? (.42f + .16f * random())
                               : (r < .78f ? (.68f + .16f * random()) : (.86f + .14f * random()));
        macroDuration = 95.f + 75.f * random();
        macroAge = 0.f;
    }
    macroLevel = mix(macroStart, macroTarget, smooth01(macroAge / macroDuration));

    bool shakuBusy = std::any_of(shakuVoices.begin(), shakuVoices.end(), [](const auto &v) { return v.active; });
    bool kotoPhraseBusy =
        std::any_of(kotoPhrases.begin(), kotoPhrases.end(), [](const auto &p) { return p.active; });
    bool kotoRingingFresh = std::any_of(kotoStrings.begin(), kotoStrings.end(),
                                        [](const auto &s) { return s.active && s.age < 1.8f; });

    // Leave a beat after the last strike of a multi-hit detail. Its reverb
    // can carry into the next entrance without a new attack underneath it.
    const float beat = currentBeatSec();
    bool detailBusy = std::any_of(accents.begin(), accents.end(), [beat](const auto &a) {
        if (!a.active || a.preview || a.kind == SV::GlassTap || a.kind == SV::FeedDrop)
            return false;
        float lastHit = a.hitCount ? a.hits[size_t(a.hitCount - 1)].time : 0.f;
        return a.age < lastHit + beat;
    });
    bool busy = shakuBusy || kotoPhraseBusy || kotoRingingFresh || detailBusy;
    detailTimer -= dt;

    // Gentle modal pivot only during genuine silence.
    modeTimer -= dt;
    if (modeTimer <= 0.f && !busy && convState == ConvState::Idle) {
        modeIdx = (modeIdx + 1 + int(random() * 3.f)) % 4;
        modeTimer = 80.f + 60.f * random();
        if (shoInitialized && !shoResting)
            applyShoVoicing(shoVoicing, true, false);
    }

    const auto &prof = profiles[biome];

    // Helper: pick an enabled shakuhachi octave weighted by the biome's octave palette.
    auto pickShakuOct = [&]() -> int {
        float wO = (switches & soundClassBit(SV::ShakuOtsu))
                       ? float(sakuraCatalog[size_t(SV::ShakuOtsu)].weights[biome])
                       : 0.f;
        float wK = (switches & soundClassBit(SV::ShakuKan))
                       ? float(sakuraCatalog[size_t(SV::ShakuKan)].weights[biome])
                       : 0.f;
        float wD = (switches & soundClassBit(SV::ShakuDaikan))
                       ? float(sakuraCatalog[size_t(SV::ShakuDaikan)].weights[biome])
                       : 0.f;
        float sum = wO + wK + wD;
        if (sum <= 0.f)
            return -1;
        float r = random() * sum;
        return r < wO ? 0 : (r < wO + wK ? 1 : 2);
    };

    // Short solos leave room for a follow-up. A complete exchange gets
    // a longer pause. Occasionally keep the whole pause free of accents.
    auto chooseNextMa = [&](bool exchange) {
        consecutiveExchanges = exchange ? consecutiveExchanges + 1 : 0;
        gardenRest = !gardenRest && random() < (macroLevel < .58f ? .38f : .22f);
        if (gardenRest) {
            nextRestSec = (11.f + 9.f * random()) * prof.maScale;
        } else {
            float beats = (exchange ? 5.f : 3.f) + 3.f * random();
            nextRestSec = beats * beat;
        }
        quietSinceEnd = 0.f;
        convState = ConvState::Idle;
    };

    // The call's timer includes its final sustain. The reply timer starts
    // after the flute's release. Reserve both gaps for the answering player.
    constexpr auto replies = soundClassBit(SV::KotoPlucks) | soundClassBit(SV::KotoHarmonics);
    if (convState == ConvState::WaitShakuAnswer) {
        SV voice = convOctave == 0 ? SV::ShakuOtsu : convOctave == 1 ? SV::ShakuKan : SV::ShakuDaikan;
        if (!(switches & soundClassBit(SV::KotoMelody)) || !(switches & soundClassBit(voice))) {
            chooseNextMa(false);
            return;
        }
        convTimer -= dt;
        if (convTimer <= 0.f && !kotoPhraseBusy && !shakuBusy) {
            spawnShakuMotifAnswer(voice, ShakuOctave(convOctave), convMotifIdx, convPan,
                                  .84f + .14f * random());
            if ((switches & replies) && random() < .42f) {
                convState = ConvState::WaitKotoReply;
                convTimer = convBeat * (.45f + .55f * random());
            } else {
                chooseNextMa(true);
            }
        }
        return;
    }
    if (convState == ConvState::WaitKotoReply) {
        if (!shakuBusy && !kotoPhraseBusy) {
            convTimer -= dt;
            if (convTimer <= 0.f) {
                if (switches & replies)
                    spawnKotoMotifReply(convMotifIdx, -convPan * .85f, .80f + .12f * random());
                chooseNextMa(true);
            }
        }
        return;
    }

    if (busy)
        return;
    quietSinceEnd += dt;

    auto pickWeighted = [&](bool swell, int &last) -> SV {
        float total = 0.f;
        SV winner = SV::Count;
        int choices = 0;
        for (const auto &info : sakuraCatalog) {
            if (info.id == SV::Matsukaze || info.id == SV::ShoBed || info.id == SV::GlassTap ||
                info.id == SV::FeedDrop || info.swellColumn != swell || !(switches & soundClassBit(info.id)))
                continue;
            if (info.id == SV::MedusaGong && gongTimer > 0.f)
                continue;
            ++choices;
            float w = float(std::max(14, info.weights[biome]));
            if (int(info.id) == last)
                w *= .22f;
            total += w;
            if (random() * total < w)
                winner = info.id;
        }
        if (winner != SV::Count && choices > 1)
            last = int(winner);
        return winner;
    };

    // A mix with only accents enabled has no lead to wait for.
    static constexpr uint32_t leads = [] {
        uint32_t bits = 0;
        for (const auto &info : sakuraCatalog)
            if (info.swellColumn && info.id != SV::Matsukaze && info.id != SV::ShoBed)
                bits |= soundClassBit(info.id);
        return bits;
    }();
    if ((switches & leads) && quietSinceEnd >= nextRestSec) {
        int shakuOct = pickShakuOct();
        // Favour a change of texture without forcing strict alternation.
        float chance = prof.convChance;
        if (consecutiveExchanges >= 2)
            chance = 0.f;
        else if (consecutiveExchanges == 1)
            chance *= .60f;
        else if (lastLeadVoice >= 0)
            chance += .30f * (1.f - chance);
        if ((switches & soundClassBit(SV::KotoMelody)) && shakuOct >= 0 && random() < chance) {
            const auto &mPool = prof.motifs;
            int idx = int(random() * float(mPool.size())) % int(mPool.size());
            int motif = mPool[size_t(idx)];
            if (motif == lastMotif)
                motif = mPool[size_t((idx + 1 + int(random() * 2.f)) % int(mPool.size()))];
            lastMotif = motif;

            float side = random() < .5f ? -1.f : 1.f;
            float kPan = side * (.22f + .18f * random());
            spawnKotoMotifCall(motif, kPan, .86f + .14f * random());
            convMotifIdx = motif;
            convOctave = shakuOct;
            convPan = -kPan * (.90f + .20f * random());
            convState = ConvState::WaitShakuAnswer;
            quietSinceEnd = 0.f;
        } else {
            SV v = pickWeighted(true, lastLeadVoice);
            float pan = randomSigned() * .38f;
            float vel = .84f + .16f * random();
            if (v == SV::KotoArpeggio)
                spawnKotoArpeggio(pan, vel, false, false);
            else if (v == SV::KotoMelody)
                spawnKotoMelody(pan, vel, false);
            else if (v == SV::KotoHarmonics)
                spawnKotoHarmonics(pan, vel, false);
            else if (v == SV::ShakuOtsu)
                spawnShakuhachi(v, ShakuOctave::Otsu, pan, vel, false);
            else if (v == SV::ShakuKan)
                spawnShakuhachi(v, ShakuOctave::Kan, pan, vel, false);
            else if (v == SV::ShakuDaikan)
                spawnShakuhachi(v, ShakuOctave::Daikan, pan, vel, false);
            else if (v == SV::ShakuHonkyoku) {
                bool useKan = sakuraCatalog[size_t(SV::ShakuOtsu)].weights[biome] == 0;
                spawnShakuhachi(v, useKan ? ShakuOctave::Kan : ShakuOctave::Otsu, pan, vel, false);
            }
            chooseNextMa(false);
        }
        return;
    }

    // An overdue detail can wait for a suitable gap. Never slip a pluck or
    // a bell into a breath, a handoff, or just before the next phrase.
    bool roomForDetail = !gardenRest && quietSinceEnd >= beat && nextRestSec - quietSinceEnd >= 2.f * beat;
    if (detailTimer > 0.f || ((switches & leads) && !roomForDetail))
        return;
    SV d = pickWeighted(false, lastDetail);
    if (d == SV::Count) {
        detailTimer = 4.5f;
        return;
    }
    float pan = randomSigned() * .66f;
    float vel = .74f + .22f * random();
    if (d == SV::KotoPlucks) {
        spawnKotoPlucks(pan, vel, false);
    } else {
        if (d == SV::MedusaGong)
            gongTimer = 34.f + 22.f * random();
        spawnAccent(d, pan, vel, false);
    }
    detailTimer = (12.f + 11.f * random()) * prof.maScale;
}

V2 SoundscapeEngine::Sakura::renderBeds(bool control, float current, float calm, V2 &shoOut) {
    float invSr = 1.f / sr;
    shoOut = {};
    if (control) {
        float dtCtrl = float(controlStride) * invSr;
        bedPhase1 += 2.f * pi * (1.f / 37.f) * dtCtrl;
        bedPhase2 += 2.f * pi * (1.f / 59.f) * dtCtrl;
        bedPhase3 += 2.f * pi * (1.f / 83.f) * dtCtrl;
        bedPhase4 += 2.f * pi * (1.f / 131.f) * dtCtrl;
        if (bedPhase1 > 2.f * pi)
            bedPhase1 -= 2.f * pi;
        if (bedPhase2 > 2.f * pi)
            bedPhase2 -= 2.f * pi;
        if (bedPhase3 > 2.f * pi)
            bedPhase3 -= 2.f * pi;
        if (bedPhase4 > 2.f * pi)
            bedPhase4 -= 2.f * pi;
        if (bedLevels[1] > 1e-5f) {
            shoBreathPhase += 2.f * pi * (1.f / 20.f) * dtCtrl;
            if (shoBreathPhase > 2.f * pi)
                shoBreathPhase -= 2.f * pi;
        } else {
            shoBreathPhase = 0.f;
        }
    }

    V2 out{};
    // 1) Matsukaze Koi-Pond Garden Atmosphere:
    // Very quiet open air + discernible mossy-stone trickling stream + occasional solitary water drops
    // + rare distant bamboo movement (never constant filtered static!).
    if (bedLevels[0] > 1e-5f) {
        float lvl = bedLevels[0] * colour.airLevel;
        float nL = nextPink(pinkL);
        float nR = nextPink(pinkR);
        float breeze = std::pow(.5f + .5f * std::sin(bedPhase1 + .7f * std::sin(bedPhase3)), 1.8f);
        float rush = .5f * (schoolRush.x + schoolRush.y);

        // Whisper-light upper pine breeze (low submerged water body is carried seamlessly by the shared biome Ocean Bed).
        float windCut = (320.f + 240.f * breeze + 180.f * rush) * colour.warmth *
                        (.82f + .18f * current) * (1.06f - .12f * calm);
        float lpWL, bpWL, hpWL, lpWR, bpWR, hpWR;
        windL.stepControl(nL, windCut, 1.45f, sr, control, lpWL, bpWL, hpWL);
        windR.stepControl(nR, windCut * 1.07f, 1.45f, sr, control, lpWR, bpWR, hpWR);

        float airFloor = .40f + .60f * breeze;
        out.x += bpWL * (.014f + .026f * breeze) * airFloor * lvl;
        out.y += bpWR * (.014f + .026f * breeze) * airFloor * lvl;

        // Discernible trickling garden water-runnel (morphed per biome: rich in Roots/Deep, 0 under ice/vents/abyss).
        if (colour.trickleLevel > .01f) {
            trickleTimer -= invSr;
            if (trickleTimer <= 0.f) {
                float u = gardenRand();
                trickleTimer = (u < .64f) ? (.055f + .115f * gardenRand()) : (.32f + .58f * gardenRand());
                for (auto &g : trickleGrains) {
                    if (!g.active) {
                        g.active = true;
                        g.age = 0.f;
                        g.dur = .024f + .038f * gardenRand();
                        float r = gardenRand();
                        g.startHz = 440.f + 780.f * (r * r);
                        g.endHz = g.startHz * (1.18f + .34f * gardenRand());
                        g.amp = (.011f + .016f * gardenRand()) * (.72f + .28f * current) * colour.trickleLevel;
                        g.phase = 0.f;
                        g.pan = -.42f + .26f * (gardenRand() * 2.f - 1.f);
                        break;
                    }
                }
            }
        }
        for (auto &g : trickleGrains) {
            if (!g.active)
                continue;
            g.age += invSr;
            if (g.age >= g.dur) {
                g.active = false;
                continue;
            }
            float u = g.age / g.dur;
            float env = std::sin(pi * u) * decayExp(2.8f * u);
            float f = g.startHz * std::pow(g.endHz / g.startHz, u);
            g.phase += 2.f * pi * f * invSr;
            if (g.phase >= 2.f * pi)
                g.phase -= 2.f * pi;
            float splash = (bpWL + bpWR) * 1.6f;
            float s = (std::sin(g.phase) * .58f + splash * .42f) * env * g.amp * lvl;
            out += equalPowerPan(s, g.pan);
        }

        // Occasional solitary water droplet (koi pond, cavern echo, or rare polar meltwater drip).
        if (colour.dropLevel > .01f) {
            dropTimer -= invSr;
            if (dropTimer <= 0.f && !pondDrop.active) {
                dropTimer = (3.2f + 5.6f * gardenRand()) / std::max(.35f, colour.dropLevel);
                pondDrop.active = true;
                pondDrop.age = 0.f;
                pondDrop.dur = .034f + .022f * gardenRand();
                pondDrop.startHz = 620.f + 380.f * gardenRand();
                pondDrop.endHz = pondDrop.startHz * (1.75f + .45f * gardenRand());
                pondDrop.amp = (.028f + .020f * gardenRand()) * colour.dropLevel;
                pondDrop.phase = 0.f;
                pondDrop.pan = (gardenRand() * 2.f - 1.f) * .72f;
            }
        }
        if (pondDrop.active) {
            pondDrop.age += invSr;
            if (pondDrop.age >= pondDrop.dur) {
                pondDrop.active = false;
            } else {
                float u = pondDrop.age / pondDrop.dur;
                float env = smoother01(u / .12f) * std::sin(pi * u) * decayExp(2.6f * u);
                float f = pondDrop.startHz * std::pow(pondDrop.endHz / pondDrop.startHz, std::pow(u, .85f));
                pondDrop.phase += 2.f * pi * f * invSr;
                if (pondDrop.phase >= 2.f * pi)
                    pondDrop.phase -= 2.f * pi;
                out += equalPowerPan(std::sin(pondDrop.phase) * env * pondDrop.amp * lvl, pondDrop.pan);
            }
        }

        // Distant bamboo movement (prominent in Kelp Forest & Mangrove Roots, gentle in Luminous Deep, off in Vault/Abyss).
        if (colour.bambooLevel > .01f) {
            bambooTimer -= invSr;
            if (bambooTimer <= 0.f && !bambooSway.active) {
                bambooTimer = (8.5f + 10.5f * gardenRand()) / std::max(.4f, colour.bambooLevel);
                bambooSway.active = true;
                bambooSway.age = 0.f;
                bambooSway.dur = 1.6f + 1.8f * gardenRand();
                bambooSway.freq = 360.f + 190.f * gardenRand();
                bambooSway.amp = (.034f + .020f * gardenRand()) * colour.bambooLevel;
                bambooSway.pan = .28f + .44f * (gardenRand() * 2.f - 1.f);
                bambooSway.woodFilter = {};
                bambooSway.leafFilter = {};
            }
        }
        if (bambooSway.active) {
            bambooSway.age += invSr;
            if (bambooSway.age >= bambooSway.dur) {
                bambooSway.active = false;
            } else {
                float u = bambooSway.age / bambooSway.dur;
                float env = smoother01(u / .30f) * smoother01((1.f - u) / .42f);
                float n = .5f * (nL - nR);
                float lpW, bpW, hpW, lpLf, bpLf, hpLf;
                // Gentle hollow bamboo culm rub + airy leaf sigh
                float swayHz = bambooSway.freq * (1.f + .08f * std::sin(2.f * pi * 1.4f * u));
                bambooSway.woodFilter.stepControl(n, swayHz, 9.5f, sr, control, lpW, bpW, hpW);
                bambooSway.leafFilter.stepControl(n, 2400.f * colour.warmth, 1.2f, sr, control, lpLf, bpLf, hpLf);
                float sig = (bpW * .55f + bpLf * .45f) * env * bambooSway.amp * lvl;
                out += equalPowerPan(sig, bambooSway.pan);
            }
        }
    }

    // 2) Optional Sho Mist bed: ethereal high bamboo mouth-organ (sho) shifting between modal aitake clouds
    // via common-tone te-utsuri pipe crossfades, with natural ma rests between phrases.
    if (bedLevels[1] > 1e-5f) {
        static constexpr std::array<int, shoPipeCount> pipeDegrees = {2, 3, 4, 5, 7, 8, 9, 10};
        static constexpr std::array<float, shoPipeCount> pipePans = {-.48f, -.28f, .46f, .04f,
                                                                     -.56f, .36f, -.18f, .22f};
        static constexpr std::array<float, shoPipeCount> pipeDetune = {-.0009f, -.0005f, .0008f, .0002f,
                                                                       .0010f, -.0006f, .0009f, .0004f};
        const auto &prof = profiles[std::clamp(biome, 0, int(profiles.size()) - 1)];
        const bool previewing = bedPreviewTime[1] > 0.f;

        if (control) {
            const float dtCtrl = float(controlStride) * invSr;
            if (!shoInitialized) {
                shoInitialized = true;
                shoResting = false;
                shoShiftsSinceRest = 0;
                applyShoVoicing(0, false, previewing);
                shoChordTimer = previewing ? 2.4f : (10.5f + 5.5f * shoRand());
            } else {
                shoChordTimer -= dtCtrl;
                if (shoChordTimer <= 0.f) {
                    if (shoResting) {
                        // Inhale gently back out of ma stillness on a fresh voicing.
                        shoResting = false;
                        shoShiftsSinceRest = 0;
                        int next = (shoVoicing + 1 + int(shoRand() * 3.f)) % 4;
                        applyShoVoicing(next, false, previewing);
                        shoChordTimer = (11.f + 7.f * shoRand()) * std::clamp(prof.maScale, .85f, 1.25f);
                    } else if (!previewing &&
                               (shoShiftsSinceRest >= 3 || (shoShiftsSinceRest >= 2 && shoRand() < .62f))) {
                        // Exhale softly into a peaceful ma rest so the sho breathes rather than droning nonstop.
                        shoResting = true;
                        for (size_t i = 0; i < shoPipeCount; ++i) {
                            shoPipeTarget[i] = 0.f;
                            shoPipeDelay[i] = .25f * shoRand();
                        }
                        shoChordTimer = (8.5f + 6.5f * shoRand()) * std::clamp(prof.maScale, .85f, 1.30f);
                    } else {
                        // Te-utsuri shift: hold common tones steady while other pipes crossfade smoothly.
                        ++shoShiftsSinceRest;
                        int next = (shoVoicing + 1 + int(shoRand() * 3.f)) % 4;
                        applyShoVoicing(next, true, previewing);
                        shoChordTimer = previewing
                                            ? 4.0f
                                            : (11.f + 7.5f * shoRand()) * std::clamp(prof.maScale, .85f, 1.25f);
                    }
                }
            }

            const float pitchGlide = 1.f - std::exp(-dtCtrl / .45f);
            const float fadeInAlpha = 1.f - std::exp(-dtCtrl / (previewing ? .75f : 1.45f));
            const float fadeOutAlpha = 1.f - std::exp(-dtCtrl / (shoResting ? 2.2f : (previewing ? .95f : 1.85f)));
            for (size_t i = 0; i < shoPipeCount; ++i) {
                float targetHz = scaleHz(pipeDegrees[i], 1) * (1.f + pipeDetune[i]);
                if (shoPipeHz[i] <= 0.f || shoPipeAmp[i] < 1e-4f)
                    shoPipeHz[i] = targetHz;
                else
                    shoPipeHz[i] += (targetHz - shoPipeHz[i]) * pitchGlide;

                if (shoPipeDelay[i] > 0.f) {
                    shoPipeDelay[i] = std::max(0.f, shoPipeDelay[i] - dtCtrl);
                } else {
                    float target = shoPipeTarget[i];
                    float alpha = target > shoPipeAmp[i] ? fadeInAlpha : fadeOutAlpha;
                    shoPipeAmp[i] = flushDenormal(shoPipeAmp[i] + (target - shoPipeAmp[i]) * alpha);
                    if (target == 0.f && shoPipeAmp[i] < 1e-5f)
                        shoPipeAmp[i] = 0.f;
                }
            }
        }

        float sumL = 0.f, sumR = 0.f;
        float breath = .74f + .26f * std::sin(shoBreathPhase);
        for (size_t i = 0; i < shoPipeCount; ++i) {
            float amp = shoPipeAmp[i];
            if (amp <= 1e-5f)
                continue;
            float f = shoPipeHz[i] > 0.f ? shoPipeHz[i] : scaleHz(pipeDegrees[i], 1) * (1.f + pipeDetune[i]);
            shoPhases[i] += 2.f * pi * f * invSr;
            if (shoPhases[i] >= 2.f * pi)
                shoPhases[i] -= 2.f * pi;
            float pipeSwell = .74f + .26f * std::sin(bedPhase1 * (1.f + .13f * float(i)) + float(i) * 1.15f);
            float bloom = .36f + .64f * (breath * pipeSwell);
            float ph = shoPhases[i];
            float reed = std::sin(ph) * .72f + std::sin(2.f * ph) * (.20f * bloom);
            if (3.f * f < sr * .40f)
                reed += std::sin(3.f * ph) * (.085f * bloom);
            if (4.f * f < sr * .40f)
                reed += std::sin(4.f * ph) * (.035f * bloom * bloom);
            V2 st = equalPowerPan(reed * amp * pipeSwell, pipePans[i]);
            sumL += st.x;
            sumR += st.y;
        }
        float lpL, bpL, hpL, lpR, bpR, hpR;
        float cut = std::clamp((1850.f + 1150.f * breath) * colour.warmth, 900.f, sr * .36f);
        shoFilterL.stepControl(sumL, cut, .68f, sr, control, lpL, bpL, hpL);
        shoFilterR.stepControl(sumR, cut, .68f, sr, control, lpR, bpR, hpR);
        float lvl = smooth01(bedLevels[1]) * .054f * breath;
        shoOut.x = lpL * lvl;
        shoOut.y = lpR * lvl;
    } else if (shoInitialized || shoFilterL.ic1eq != 0.f || shoFilterR.ic1eq != 0.f) {
        shoInitialized = false;
        shoResting = false;
        shoShiftsSinceRest = 0;
        shoPipeAmp.fill(0.f);
        shoPipeTarget.fill(0.f);
        shoPipeDelay.fill(0.f);
        shoPipeHz.fill(0.f);
        shoFilterL = {};
        shoFilterR = {};
    }
    return out;
}

V2 SoundscapeEngine::Sakura::renderKoto(float invSr, bool control, float gain, float quick, float startup,
                                        bool selected) {
    for (auto &p : kotoPhrases) {
        if (!p.active)
            continue;
        if (!p.preview && (!selected || !(switches & p.classBit) || p.biome != biome)) {
            p.active = false;
            continue;
        }
        p.age += invSr;
        while (p.nextIdx < p.count && p.age >= p.notes[size_t(p.nextIdx)].time) {
            pluckKotoString(p.notes[size_t(p.nextIdx)], p.classBit, p.preview);
            ++p.nextIdx;
        }
        if (p.nextIdx >= p.count)
            p.active = false;
    }

    V2 stringsSum{};
    for (auto &s : kotoStrings) {
        if (!s.active)
            continue;
        s.age += invSr;
        if (s.age >= s.duration) {
            s.active = false;
            continue;
        }
        bool immediate = s.preview || s.classBit == soundClassBit(SV::FeedDrop);
        if (!s.preview && (!(switches & s.classBit) || s.biome != biome)) {
            s.release = std::max(0.f, s.release - invSr * (s.biome == biome ? 2.2f : .35f));
            if (s.release <= 0.f) {
                s.active = false;
                continue;
            }
        }

        // Expressive oshide, optional oshi-hanashi (press & release), hikiiro, yuri-iro & tension snap.
        if (control || s.age < .002f) {
            float semi = s.bendStart;
            if (s.age > s.bendDelay && std::abs(s.bendEnd - s.bendStart) > 1e-4f) {
                float u = (s.age - s.bendDelay) / s.bendDur;
                if (s.oshiHanashi && u > 1.f) {
                    float back = smooth01((u - 1.f) / 1.35f);
                    semi = mix(s.bendEnd, s.bendStart, back);
                } else {
                    semi = mix(s.bendStart, s.bendEnd, smooth01(u));
                }
            }
            float vib = 0.f;
            if (s.vibAmt > 0.f && s.age > s.bendDelay + .18f) {
                s.vibPhase += 2.f * pi * s.vibRate * float(controlStride) * invSr;
                if (s.vibPhase > 2.f * pi)
                    s.vibPhase -= 2.f * pi;
                vib = s.vibAmt * std::sin(s.vibPhase) * smooth01((s.age - s.bendDelay - .18f) / .35f);
            }
            // Crisp plucked silk-tension drop (~16 cents settling in ~30 ms).
            float tensionDrop = 1.f + (s.harmonic ? 0.f : .0095f * s.gain * decayExp(s.age * 34.f));
            s.currentHz = std::clamp(s.baseHz * std::exp2(semi / 12.f) * (1.f + vib) * tensionDrop, 65.f, 3400.f);
        }

        // Sum 14 stretched acoustic partials:
        // - Lower/mid partials (0..5): crisp soundboard burst + transparent silk sustain
        // - Upper stretched partials (6..13): delicate metallic shimmer blooming ~18 ms after the snap!
        float dPhase = 2.f * pi * s.currentHz * invSr;
        float bodySig = 0.f;
        float t = s.age;
        float att = s.harmonic ? smoother01(t / .014f) : smoother01(t / .0024f);
        float shimmerBloom = smoother01((t - .008f) / .042f);
        for (int k = 0; k < s.partialCount; ++k) {
            float &ph = s.phase[size_t(k)];
            ph += dPhase * s.ratio[size_t(k)];
            if (ph >= 2.f * pi)
                ph -= 2.f * pi;
            float envV = s.ampV[size_t(k)] * decayExp(t * s.decV[size_t(k)]);
            float beatMod = .84f + .16f * std::cos(2.f * pi * s.beatRate[size_t(k)] * t);
            float envH = s.ampH[size_t(k)] * decayExp(t * s.decH[size_t(k)]) * beatMod;
            if (k >= 6 && !s.harmonic)
                envH *= (.45f + .95f * shimmerBloom);
            bodySig += std::sin(ph) * (envV + envH);
        }

        // Tactile acoustic string snap (zero electric-guitar overdrive!):
        // 1) Crisp ivory-on-silk release snap (3.6-4.8 kHz)
        // 2) Hollow wooden ji-bridge impact knock (~940 Hz)
        float pluckSnap = 0.f;
        if (t < .026f && !s.harmonic) {
            float n = s.nextNoise();
            float lpS, bpS, hpS, lpK, bpK, hpK;
            float sCut = std::min(3900.f * s.tsumeBright * colour.warmth, sr * .36f);
            s.snapFilter.stepControl(n, sCut, 1.55f, sr, control, lpS, bpS, hpS);
            s.knockFilter.stepControl(n, 940.f, 2.8f, sr, control, lpK, bpK, hpK);
            float snapEnv = smoother01(t / .0016f) * decayExp(t * 250.f);
            float knockEnv = smoother01(t / .0022f) * decayExp(t * 145.f);
            pluckSnap = (bpS * .54f * snapEnv + bpK * .42f * knockEnv) * s.tsumeBright;
        }

        float tailFade = smoother01((s.duration - t) / .35f);
        float voiceFade = (immediate ? quick : gain * startup) * smooth01(s.release) * tailFade;
        float sig = (bodySig * att + pluckSnap) * s.gain * voiceFade;
        stringsSum += equalPowerPan(sig, s.pan);
    }

    // Hollow Paulownia (Kiri) wooden soundbox:
    // Short internal hollow-wood cavity reflections (3.8 ms & 6.7 ms) + 4 resonant wood-box modes!
    size_t bSz = kiriBoxL.size();
    float boxRefL = .55f * kiriBoxL[(kiriBoxIdx + bSz - kiriBoxLagA) % bSz] -
                    .38f * kiriBoxL[(kiriBoxIdx + bSz - kiriBoxLagB) % bSz];
    float boxRefR = .55f * kiriBoxR[(kiriBoxIdx + bSz - kiriBoxLagB) % bSz] -
                    .38f * kiriBoxR[(kiriBoxIdx + bSz - kiriBoxLagA) % bSz];
    kiriBoxL[kiriBoxIdx] = flushDenormal(stringsSum.x);
    kiriBoxR[kiriBoxIdx] = flushDenormal(stringsSum.y);
    if (++kiriBoxIdx >= bSz)
        kiriBoxIdx = 0;

    float boxInL = stringsSum.x + .24f * boxRefL;
    float boxInR = stringsSum.y + .24f * boxRefR;

    float lp1L, bp1L, hp1L, lp1R, bp1R, hp1R;
    float lp2L, bp2L, hp2L, lp2R, bp2R, hp2R;
    float lp3L, bp3L, hp3L, lp3R, bp3R, hp3R;
    float lp4L, bp4L, hp4L, lp4R, bp4R, hp4R;
    // Hollow wood cavity (275 Hz), hollow kiri chamber (630 Hz), woody top plate (1450 Hz), delicate metallic sheen (3850 Hz)
    kiriAirL.stepControl(boxInL, 275.f, 2.8f, sr, control, lp1L, bp1L, hp1L);
    kiriAirR.stepControl(boxInR, 275.f, 2.8f, sr, control, lp1R, bp1R, hp1R);
    kiriWoodL.stepControl(boxInL, 630.f, 2.6f, sr, control, lp2L, bp2L, hp2L);
    kiriWoodR.stepControl(boxInR, 630.f, 2.6f, sr, control, lp2R, bp2R, hp2R);
    kiriMidL.stepControl(boxInL, 1450.f, 2.1f, sr, control, lp3L, bp3L, hp3L);
    kiriMidR.stepControl(boxInR, 1450.f, 2.1f, sr, control, lp3R, bp3R, hp3R);
    kiriSheenL.stepControl(boxInL, std::min(3850.f, sr * .36f), 1.4f, sr, control, lp4L, bp4L, hp4L);
    kiriSheenR.stepControl(boxInR, std::min(3850.f, sr * .36f), 1.4f, sr, control, lp4R, bp4R, hp4R);

    float resL = stringsSum.x * .44f + bp1L * .22f + bp2L * .30f + bp3L * .42f + bp4L * .28f;
    float resR = stringsSum.y * .44f + bp1R * .22f + bp2R * .30f + bp3R * .42f + bp4R * .28f;
    return {resL * .190f, resR * .190f};
}

V2 SoundscapeEngine::Sakura::renderShakuhachi(float invSr, bool control, float gain, float quick,
                                              float startup, bool selected) {
    (void)selected;
    V2 out{};
    for (auto &v : shakuVoices) {
        if (!v.active)
            continue;
        v.age += invSr;
        if (v.age >= v.duration) {
            v.active = false;
            continue;
        }
        if (!v.preview && (!(switches & v.classBit) || v.biome != biome)) {
            v.release = std::max(0.f, v.release - invSr * (v.biome == biome ? 1.8f : .26f));
            if (v.release <= 0.f) {
                v.active = false;
                continue;
            }
        }

        // Update slow non-periodic human lung-pressure and micro-intonation drift at control rate.
        if (control) {
            float dtCtrl = float(controlStride) * invSr;
            v.driftTimer -= dtCtrl;
            if (v.driftTimer <= 0.f) {
                v.driftTimer = .35f + .75f * (v.nextNoise() * .5f + .5f);
                v.driftTargetP = v.nextNoise() * .13f;   // +/- 13% natural blowing-pressure undulation
                v.driftTargetF = v.nextNoise() * .0038f; // +/- 6.5 cents living human pitch drift
            }
            v.driftValP += (v.driftTargetP - v.driftValP) * (2.2f * dtCtrl);
            v.driftValF += (v.driftTargetF - v.driftValF) * (2.6f * dtCtrl);
            v.breathRoughPhase += 2.f * pi * 23.f * dtCtrl;
            if (v.breathRoughPhase >= 2.f * pi)
                v.breathRoughPhase -= 2.f * pi;
        }

        int activeIdx = -1;
        for (int i = 0; i < v.noteCount; ++i) {
            const auto &n = v.notes[size_t(i)];
            if (v.age >= n.tStart && v.age < n.tEnd) {
                activeIdx = i;
                break;
            }
        }

        bool isOtsu = (v.octave == ShakuOctave::Otsu);
        bool isDaikan = (v.octave == ShakuOctave::Daikan);

        float targetPressure = 0.f;
        float targetBreath = 0.f;
        float targetMeri = 0.f;
        float targetKari = 0.f;
        float targetHz = v.currentHz;
        float muraikiBoost = 0.f;
        float karakaraPop = 0.f;
        float pitchTau = .008f;

        if (activeIdx >= 0) {
            const auto &n = v.notes[size_t(activeIdx)];
            bool nextIsLegato = (activeIdx + 1 < v.noteCount) && !v.notes[size_t(activeIdx + 1)].breathBreak &&
                                (v.notes[size_t(activeIdx + 1)].tStart - n.tEnd < .04f);

            if (activeIdx != v.lastNoteIdx) {
                v.lastNoteIdx = activeIdx;
                if (n.breathBreak) {
                    v.chiffEnv = 1.f;
                    v.currentHz = (n.atariHz > 0.f ? n.atariHz : n.hzStart) * n.intonationRatio;
                } else {
                    // Brief tactile finger-hole turbulence blip when changing notes (natural bamboo articulation!).
                    v.fingerBlip = 1.f;
                    v.chiffEnv = std::max(v.chiffEnv, .30f);
                }
            }

            float noteAge = v.age - n.tStart;
            float noteDur = std::max(.14f, n.tEnd - n.tStart);
            float nu = noteAge / noteDur;
            pitchTau = n.transitionTau;

            // Softer, breath-first human attack: textured bamboo air arrives ~60 ms BEFORE pitch coalesces!
            float breathLead = n.attackSec * .34f;
            float attEnv = n.breathBreak ? smoother01((noteAge - breathLead) / n.attackSec) : 1.f;
            float relEnv = nextIsLegato ? 1.f : smoother01((n.tEnd - v.age) / std::min(.34f, noteDur * .40f));
            // Organic blowing-pressure swell + human lung drift (never mechanical flat sustain).
            float arch = noteDur > .85f ? (.80f + .24f * std::sin(pi * std::pow(nu, .74f))) : 1.f;
            float fingerDip = 1.f - .12f * v.fingerBlip;

            targetPressure = n.pressure * attEnv * relEnv * arch * (1.f + v.driftValP) * fingerDip;
            targetBreath = n.breathAmt * (n.breathBreak ? smoother01(noteAge / .055f) : 1.f) *
                           (nextIsLegato ? 1.f : smoother01((n.tEnd - v.age) / std::min(.44f, noteDur * .48f)));

            // Apply subtle per-note human intonation + soft breath-taper pitch sag (~-6 cents as air fades).
            float taperSag = nextIsLegato ? 0.f : (-.0035f * (1.f - relEnv));
            targetHz = n.hzStart * n.intonationRatio * (1.f + v.driftValF + taperSag);

            if (n.atariHz > 0.f && noteAge < .028f) {
                float gr = 1.f - smoother01(noteAge / .022f);
                targetHz = mix(targetHz, n.atariHz * n.intonationRatio, gr);
            }

            // NOTE: Pure notes stay straight and still (no predictable automatic vibrato!).
            switch (n.artic) {
            case ShakuArtic::Pure:
                break;
            case ShakuArtic::Muraiki: {
                float gust = smoother01(noteAge / .09f) * smoother01((.54f - nu) / .38f);
                muraikiBoost = gust * n.articDepth;
                targetBreath *= 1.f + 1.20f * muraikiBoost;
                targetHz *= 1.f - .022f * muraikiBoost;
                targetPressure *= (.42f + .58f * smoother01((nu - .18f) / .34f));
                break;
            }
            case ShakuArtic::Yuri: {
                // Reserved for meaningful arrival notes: varied onset delay, rate, and depth!
                float yEnv = smoother01((noteAge - n.yuriDelay) / .42f) *
                             smoother01((n.tEnd - v.age) / .28f) * n.articDepth;
                float w = std::sin(2.f * pi * n.yuriRate * noteAge);
                targetHz *= 1.f + n.yuriDepth * yEnv * w;
                targetPressure *= 1.f + .09f * yEnv * w;
                break;
            }
            case ShakuArtic::Meri: {
                float mEnv = smoother01(nu / .44f) * n.articDepth;
                targetHz *= 1.f - .026f * mEnv;
                targetMeri = mEnv;
                targetBreath *= 1.f + .42f * mEnv;
                break;
            }
            case ShakuArtic::Kari: {
                float kEnv = smoother01(nu / .34f) * smoother01((1.f - nu) / .30f) * n.articDepth;
                targetHz *= 1.f + .011f * kEnv;
                targetKari = kEnv;
                targetBreath *= 1.f - .10f * kEnv;
                break;
            }
            case ShakuArtic::Suriage: {
                float gl = smoother01(nu / (.38f + .16f * n.articDepth));
                targetHz = mix(n.hzStart, n.hzEnd, gl) * n.intonationRatio * (1.f + v.driftValF);
                targetMeri = (1.f - gl) * .62f;
                break;
            }
            case ShakuArtic::Surisage: {
                float gl = smoother01((nu - .20f) / .70f);
                targetHz = mix(n.hzStart, n.hzEnd, gl) * n.intonationRatio * (1.f + v.driftValF);
                targetMeri = gl * .84f;
                targetBreath *= 1.f + .40f * gl;
                break;
            }
            case ShakuArtic::Korokoro: {
                float kEnv = smoother01((nu - .14f) / .14f) * smoother01((.86f - nu) / .16f) * n.articDepth;
                float rollHz = 6.7f + .55f * std::sin(2.f * pi * .35f * noteAge);
                float roll = .5f + .5f * std::sin(2.f * pi * rollHz * noteAge);
                float shaped = roll * roll * (3.f - 2.f * roll);
                targetHz *= 1.f - .062f * kEnv * shaped;
                targetPressure *= 1.f - .28f * kEnv * shaped;
                targetMeri = .78f * kEnv * shaped;
                targetBreath *= 1.f + .34f * kEnv * shaped;
                break;
            }
            case ShakuArtic::Tamane: {
                float tm = smoother01((nu - .18f) / .18f) * smoother01((.84f - nu) / .20f) * n.articDepth;
                float fl = std::sin(2.f * pi * 14.8f * noteAge);
                targetPressure *= 1.f + .22f * tm * fl;
                targetHz *= 1.f + .0045f * tm * fl;
                targetBreath *= 1.f + .28f * tm * (.5f + .5f * fl);
                break;
            }
            case ShakuArtic::Karakara: {
                float tapStart = noteDur * .44f;
                float dip = 0.f;
                for (int k = 0; k < 3; ++k) {
                    float dtTap = noteAge - (tapStart + float(k) * .095f);
                    if (dtTap >= 0.f && dtTap < .068f) {
                        float e = std::sin(pi * dtTap / .068f);
                        dip = std::max(dip, e * (1.f - .14f * k));
                        float pop = std::sin(pi * std::min(1.f, dtTap / .018f)) * decayExp(dtTap * 62.f);
                        karakaraPop = std::max(karakaraPop, pop * n.articDepth);
                    }
                }
                targetHz *= 1.f - .055f * dip * n.articDepth;
                targetPressure *= 1.f - .25f * dip * n.articDepth;
                break;
            }
            }
        }

        v.currentHz += (targetHz - v.currentHz) * (1.f - std::exp(-invSr / pitchTau));
        v.smoothPressure += (targetPressure - v.smoothPressure) * (1.f - std::exp(-invSr / .034f));
        v.smoothBreath += (targetBreath - v.smoothBreath) * (1.f - std::exp(-invSr / .038f));
        v.smoothMeri += (targetMeri - v.smoothMeri) * (1.f - std::exp(-invSr / .045f));
        v.smoothKari += (targetKari - v.smoothKari) * (1.f - std::exp(-invSr / .045f));
        v.chiffEnv = flushDenormal(v.chiffEnv * std::exp(-invSr / .115f));
        v.fingerBlip = flushDenormal(v.fingerBlip * std::exp(-invSr / .022f));

        float pitch = std::clamp(v.currentHz, 155.f, 1800.f);
        float p = clamp(v.smoothPressure, 0.f, 1.35f);

        // Textured, breathy bamboo woodwind core (never a pure sine whistle, even in Kan & Daikan!):
        float rawAir = v.nextNoise();
        float lpC1, bpC1, hpC1, lpC2, bpC2, hpC2;
        float lpAirM, bpAirM, hpAirM, lpAirH, bpAirH, hpAirH;
        // Hollow bamboo bore cavity noise (at f0 and 2*f0)
        v.cavFilter.stepControl(rawAir, pitch, isOtsu ? 7.2f : 8.2f, sr, control, lpC1, bpC1, hpC1);
        v.cav2Filter.stepControl(rawAir, std::min(pitch * 2.f, sr * .38f), 5.6f, sr, control, lpC2, bpC2, hpC2);
        // Two-band textured utaguchi blowing-edge breath (warm woody mid-air + silky edge-air, never hissy!)
        float midAirHz = std::clamp((isOtsu ? 1580.f : 2050.f) + 380.f * v.chiffEnv - 360.f * v.smoothMeri,
                                    1050.f, sr * .34f);
        float highAirHz = std::clamp(2850.f + 580.f * v.chiffEnv + 420.f * muraikiBoost - 620.f * v.smoothMeri,
                                     1650.f, sr * .36f);
        v.airMidFilter.stepControl(rawAir, midAirHz, 1.45f, sr, control, lpAirM, bpAirM, hpAirM);
        v.airHighFilter.stepControl(rawAir, highAirHz, 1.40f, sr, control, lpAirH, bpAirH, hpAirH);

        // Subtle air-turbulence micro-jitter woven into the harmonic phase gives genuine organic breath grain!
        v.fundamentalPhase += 2.f * pi * pitch * (1.f + .0014f * bpAirM * v.smoothBreath) * invSr;
        if (v.fundamentalPhase >= 2.f * pi)
            v.fundamentalPhase -= 2.f * pi;
        float s1 = std::sin(v.fundamentalPhase);
        float s2 = std::sin(2.f * v.fundamentalPhase);
        float s3 = std::sin(3.f * v.fundamentalPhase);
        float s4 = std::sin(4.f * v.fundamentalPhase);

        float edgeDrive = clamp(p * (1.f + .26f * v.smoothKari - .50f * v.smoothMeri), 0.f, 1.2f);
        float toneCore;
        if (isDaikan) {
            // Focused overblown Daikan bamboo core (warm, clear, delicate breath halo rather than hissy wind).
            toneCore = s1 * .80f + s2 * (.20f * edgeDrive) + s3 * (.06f * edgeDrive);
        } else if (!isOtsu) {
            toneCore = s1 * .77f + s2 * (.26f * edgeDrive) + s3 * (.09f * edgeDrive * edgeDrive);
        } else {
            toneCore = s1 * .74f + s2 * (.32f * edgeDrive) + s3 * (.10f * edgeDrive * edgeDrive) +
                       s4 * (.03f * edgeDrive * edgeDrive);
        }
        // Subtle embouchure nonlinearity couples breath turbulence directly into the vibrating bamboo column!
        float coupledTone = std::tanh((toneCore * p + bpC1 * (isOtsu ? .16f : .10f) * v.smoothBreath) * 1.15f) * .88f;

        float lpFA, bpFA, hpFA, lpFB, bpFB, hpFB;
        float formA = isOtsu ? 640.f : (isDaikan ? 1380.f : 960.f);
        float formB = std::min((isOtsu ? 1720.f : 2250.f) * (1.f + .16f * v.smoothKari - .20f * v.smoothMeri),
                               sr * .36f);
        v.boreFormantA.stepControl(coupledTone, formA, 1.35f, sr, control, lpFA, bpFA, hpFA);
        v.boreFormantB.stepControl(coupledTone, formB, 1.55f, sr, control, lpFB, bpFB, hpFB);
        float shapedBamboo = coupledTone * .74f + bpFA * .17f + bpFB * .11f;

        // Refined iki breath: warm and hollow in Otsu, silky & restrained in Kan/Daikan (opens on attack chiff & muraiki!).
        float roughGrain = .88f + .12f * std::sin(v.breathRoughPhase);
        float jetLock = .72f + .28f * s1;
        float upperAirBoost = isDaikan ? .70f : (!isOtsu ? .82f : 1.00f);
        float hollowWind = (bpC1 * .32f + bpC2 * .13f) * v.smoothBreath * upperAirBoost *
                           (.58f + .52f * v.smoothMeri + .82f * muraikiBoost + .46f * v.chiffEnv);
        float utaguchiAir = (bpAirM * .15f + bpAirH * .11f) * jetLock * roughGrain * v.smoothBreath * upperAirBoost *
                            (.44f + 1.05f * v.chiffEnv + 1.35f * muraikiBoost + .55f * v.fingerBlip);
        float slapPop = karakaraPop * bpC1 * .52f;

        float sig = shapedBamboo + hollowWind + utaguchiAir + slapPop;

        float baseCut = isOtsu ? 2550.f : (isDaikan ? 3850.f : 3150.f);
        float outCut = std::clamp(
            (baseCut + 780.f * p + 480.f * v.smoothKari - 960.f * v.smoothMeri + 550.f * muraikiBoost) *
                colour.warmth,
            680.f, sr * .38f);
        float lpOut, bpOut, hpOut;
        v.outFilter.stepControl(sig, outCut, .70f, sr, control, lpOut, bpOut, hpOut);

        float tailFade = smoother01((v.duration - v.age) / .32f);
        float voiceFade = (v.preview ? quick : gain * startup) * smooth01(v.release) * tailFade;
        float pan = clamp(v.pan + v.panDrift * (v.age / v.duration), -.84f, .84f);
        out += equalPowerPan(lpOut * v.gain * voiceFade * .185f, pan);
    }
    return out;
}

V2 SoundscapeEngine::Sakura::renderAccents(float invSr, bool control, float gain, float quick, float startup,
                                           bool selected) {
    (void)selected;
    V2 out{};
    for (auto &a : accents) {
        if (!a.active)
            continue;
        a.age += invSr;
        if (a.age >= a.duration) {
            a.active = false;
            continue;
        }
        bool immediate = a.preview || a.kind == SV::GlassTap || a.kind == SV::FeedDrop;
        if (!a.preview && (!(switches & a.classBit) || a.biome != biome)) {
            a.release = std::max(0.f, a.release - invSr * (a.biome == biome ? 2.2f : .35f));
            if (a.release <= 0.f) {
                a.active = false;
                continue;
            }
        }

        V2 voiceOut{};
        switch (a.kind) {
        case SV::Suikinkutsu: {
            for (int i = 0; i < a.hitCount; ++i) {
                const auto &h = a.hits[size_t(i)];
                float t = a.age - h.time;
                if (t < 0.f)
                    break;
                if (t > 3.2f)
                    continue;
                float drop = std::sin(2.f * pi * (h.hz * (1.25f + .95f * t)) * t) *
                             smoother01(t / .005f) * decayExp(t * 58.f) * .35f;
                float ang = 2.f * pi * h.hz * t;
                float ring = (.68f * std::sin(ang) + .26f * std::sin(ang * 1.002f) +
                              .14f * std::sin(ang * 2.41f) * decayExp(t * 2.8f)) *
                             smoother01(t / .018f) * decayExp(t * h.decay);
                voiceOut += equalPowerPan((drop + ring) * h.amp * .14f, a.pan + h.panOffset);
            }
            break;
        }
        case SV::OrinBell: {
            float t = a.age;
            float tap = std::sin(2.f * pi * a.freq * 3.1f * t) * decayExp(t * 95.f) * .16f;
            float ang = 2.f * pi * a.freq * t;
            float env = smoother01(t / .018f) * smoother01((a.duration - t) / .55f);
            float m1 = (.60f * std::sin(ang) + .36f * std::sin(ang + 2.f * pi * a.paramA * t)) * decayExp(t * .42f);
            float m2 = .22f * std::sin(ang * 2.756f) * decayExp(t * 1.15f);
            float m3 = .09f * std::sin(ang * 5.18f) * decayExp(t * 2.35f);
            voiceOut = equalPowerPan((tap + (m1 + m2 + m3) * env) * .12f, a.pan);
            break;
        }
        case SV::ShishiOdoshi: {
            float t = a.age;
            float sig = 0.f;
            if (t < a.paramA) {
                float lp, bp, hp;
                a.filterA.stepControl(a.nextNoise(), 1150.f, 3.2f, sr, control, lp, bp, hp);
                sig += bp * .035f * std::sin(pi * t / a.paramA);
            }
            auto knock = [&](float dt, float amp) {
                if (dt < 0.f || dt > 1.4f)
                    return 0.f;
                float att = smoother01(dt / .0035f);
                float body = .68f * std::sin(2.f * pi * a.freq * dt) * decayExp(dt * 12.f) +
                             .42f * std::sin(2.f * pi * a.freq * 2.68f * dt) * decayExp(dt * 24.f) +
                             .22f * std::sin(2.f * pi * a.freq * 4.42f * dt) * decayExp(dt * 48.f);
                return body * att * amp;
            };
            sig += knock(t - a.paramA, .26f) + knock(t - a.paramA - a.paramB, .10f);
            voiceOut = equalPowerPan(sig, a.pan);
            break;
        }
        case SV::TaikoPulse: {
            for (int i = 0; i < a.hitCount; ++i) {
                const auto &h = a.hits[size_t(i)];
                float t = a.age - h.time;
                if (t < 0.f || t > 3.0f)
                    continue;
                float sag = 1.f + .26f * decayExp(t * 19.f);
                float att = smoother01(t / .008f);
                float skin = std::sin(2.f * pi * h.hz * sag * t) * decayExp(t * h.decay);
                float rim = .26f * std::sin(2.f * pi * h.hz * 1.59f * t) * decayExp(t * (h.decay * 2.4f));
                float body = .14f * std::sin(2.f * pi * h.hz * 2.28f * t) * decayExp(t * 7.5f);
                voiceOut += equalPowerPan((skin + rim + body) * att * h.amp * .28f, a.pan + h.panOffset);
            }
            break;
        }
        case SV::FurinChime: {
            for (int i = 0; i < a.hitCount; ++i) {
                const auto &h = a.hits[size_t(i)];
                float t = a.age - h.time;
                if (t < 0.f || t > 3.0f)
                    continue;
                float ang = 2.f * pi * h.hz * t;
                float ring = (.66f * std::sin(ang) + .26f * std::sin(ang * 1.003f) +
                              .14f * std::sin(ang * 2.68f) * decayExp(t * 3.4f)) *
                             smoother01(t / .006f) * decayExp(t * h.decay);
                voiceOut += equalPowerPan(ring * h.amp * .13f, a.pan + h.panOffset);
            }
            break;
        }
        case SV::GlassTap: {
            float t = a.age;
            float att = smoother01(t / .003f);
            float bamboo = .52f * std::sin(2.f * pi * a.paramA * t) * decayExp(t * 16.f) +
                           .24f * std::sin(2.f * pi * a.paramA * 2.71f * t) * decayExp(t * 32.f);
            float stone = (.56f * std::sin(2.f * pi * a.freq * t) +
                           .22f * std::sin(2.f * pi * a.freq * 2.42f * t) * decayExp(t * 4.5f)) *
                          decayExp(t * 2.6f);
            voiceOut = equalPowerPan((bamboo + stone) * att * .26f, a.pan);
            break;
        }
        case SV::FeedDrop: {
            float t = a.age;
            float u = t / .15f;
            if (u < 1.f) {
                float env = std::sin(pi * u) * decayExp(1.8f * u);
                float f = a.freq * std::exp(u * .85f);
                voiceOut = equalPowerPan(std::sin(2.f * pi * f * t) * env * .24f, a.pan);
            }
            break;
        }
        case SV::MedusaGong: {
            float t = a.age;
            float att = smoother01(t / .38f) * smoother01((a.duration - t) / .85f);
            float sag = 1.f + .018f * decayExp(t * 1.8f);
            float ang = 2.f * pi * a.freq * t;
            float m0 = (.54f * std::sin(ang * sag) + .32f * std::sin(ang * sag + 2.f * pi * a.paramA * t)) *
                       decayExp(t * .36f);
            float m1 = .26f * std::sin(ang * 1.98f) * decayExp(t * .68f);
            float m2 = .16f * std::sin(ang * 2.74f) * decayExp(t * 1.12f);
            float m3 = .09f * std::sin(ang * 3.89f) * decayExp(t * 1.65f);
            voiceOut = equalPowerPan((m0 + m1 + m2 + m3) * att * .24f, a.pan);
            break;
        }
        default:
            break;
        }

        float fade = (immediate ? quick : gain * startup) * smooth01(a.release);
        out += voiceOut * (a.gain * fade);
    }
    return out;
}

void SoundscapeEngine::Sakura::render(float &left, float &right, float &sendL, float &sendR, float gain,
                                      float quick, float startup, float current, float calm, bool selected) {
    if (frame % 128 == 0 && selected)
        conduct();
    bool control = (frame % controlStride) == 0;
    float invSr = 1.f / sr;

    for (size_t i = 0; i < bedLevels.size(); ++i) {
        float target = (switches & (1u << i)) ? startup * gain : 0.f;
        if (bedPreviewTime[i] > 0.f) {
            target = std::max(target, quick * 1.25f * smooth01(bedPreviewTime[i]));
            bedPreviewTime[i] = std::max(0.f, bedPreviewTime[i] - invSr);
        }
        float slew = (i == 1) ? 1.2f * invSr : 2.f * invSr;
        bedLevels[i] += clamp(target - bedLevels[i], -slew, slew);
    }

    V2 sho{};
    V2 bed = renderBeds(control, current, calm, sho);
    V2 koto = renderKoto(invSr, control, gain, quick, startup, selected);
    V2 shaku = renderShakuhachi(invSr, control, gain, quick, startup, selected);
    V2 acc = renderAccents(invSr, control, gain, quick, startup, selected);

    // Subtle temple-garden early wood/stone reflections & warm stereo echo.
    float roomGain = std::max(gain, quick);
    V2 echoIn = (koto * .38f + shaku * .44f + acc * .30f);
    auto readEcho = [&](size_t lag) -> V2 {
        if (echoValid <= lag + 1)
            return {};
        size_t sz = echoBuf.size();
        return echoBuf[(echoWrite + sz - lag) % sz];
    };
    V2 tapL = readEcho(echoLagL);
    V2 tapR = readEcho(echoLagR);
    V2 tap{tapL.y, tapR.x};
    echoValid = std::min(echoValid + 1, echoBuf.size());
    echoLp.x = flushDenormal(echoLp.x + (tap.x - echoLp.x) * echoLpAlpha);
    echoLp.y = flushDenormal(echoLp.y + (tap.y - echoLp.y) * echoLpAlpha);
    echoHp.x = flushDenormal(echoHp.x + (echoLp.x - echoHp.x) * echoHpAlpha);
    echoHp.y = flushDenormal(echoHp.y + (echoLp.y - echoHp.y) * echoHpAlpha);
    V2 cleanEcho{echoLp.x - echoHp.x, echoLp.y - echoHp.y};

    float fb = profiles[std::clamp(biome, 0, int(profiles.size()) - 1)].echoFb;
    echoBuf[echoWrite] = {std::tanh(echoIn.x + cleanEcho.x * fb), std::tanh(echoIn.y + cleanEcho.y * fb)};
    if (++echoWrite >= echoBuf.size())
        echoWrite = 0;

    // Intimate dry presence for tactile koto plucks, softer breath-blended shakuhachi, distant airy sho mist.
    V2 dry = bed * .76f + sho * .38f + koto * .86f + shaku * .54f + acc * .72f + cleanEcho * (.10f * roomGain);
    V2 wetRaw = bed * .54f + sho * .92f + koto * .68f + shaku * .86f + acc * .80f + cleanEcho * (.24f * roomGain);

    float diffL = templeDiffL[1].step(templeDiffL[0].step(wetRaw.x, .40f), .36f);
    float diffR = templeDiffR[1].step(templeDiffR[0].step(wetRaw.y, .40f), .36f);

    left += dry.x;
    right += dry.y;
    sendL += diffL;
    sendR += diffR;

    if (!selected && gain == 0.f && quick == 0.f) {
        for (auto &k : kotoStrings)
            k.active = false;
        for (auto &p : kotoPhrases)
            p.active = false;
        for (auto &s : shakuVoices)
            s.active = false;
        for (auto &a : accents)
            a.active = false;
        for (auto &g : trickleGrains)
            g.active = false;
        pondDrop.active = false;
        bambooSway.active = false;
        std::fill(kiriBoxL.begin(), kiriBoxL.end(), 0.f);
        std::fill(kiriBoxR.begin(), kiriBoxR.end(), 0.f);
        bedPreviewTime.fill(0.f);
        bedLevels.fill(0.f);
        shoBreathPhase = 0.f;
        shoInitialized = false;
        shoResting = false;
        shoShiftsSinceRest = 0;
        shoPipeAmp.fill(0.f);
        shoPipeTarget.fill(0.f);
        shoPipeDelay.fill(0.f);
        shoPipeHz.fill(0.f);
        shoFilterL = {};
        shoFilterR = {};
        echoValid = 0;
        echoLp = {};
        echoHp = {};
        convState = ConvState::Idle;
        for (size_t i = 0; i < 2; ++i) {
            templeDiffL[i].clear();
            templeDiffR[i].clear();
        }
    }
    ++frame;
}
} // namespace tank
