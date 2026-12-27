#include "synth.hpp"

namespace tank {
namespace {
using Patch = SynthPatch;
struct Voicing {
    int bass;
    std::array<int, 5> strings;
    // A five-note melodic window. The middle voices include passing tones.
    std::array<int, 5> melody;
    bool suspended;
};
// Core modal voicings (preserving each biome's opening identity & smooth cross-biome morphs)
constexpr Voicing minor{26, {45, 50, 53, 60, 64}, {57, 62, 64, 65, 69}, false};       // Dm9
constexpr Voicing amber{34, {41, 50, 57, 62, 65}, {58, 62, 65, 69, 72}, false};       // Bbmaj7
constexpr Voicing minorIV{31, {46, 53, 57, 62, 65}, {58, 62, 65, 67, 69}, false};     // Gm9
constexpr Voicing suspended{33, {45, 52, 57, 62, 64}, {57, 62, 64, 69, 74}, true};    // Asus4
constexpr Voicing major{26, {45, 54, 57, 61, 64}, {57, 62, 64, 66, 69}, false};       // Dmaj9
constexpr Voicing relative{35, {42, 50, 57, 61, 66}, {59, 62, 64, 66, 69}, false};    // Bm9
constexpr Voicing forest{31, {50, 54, 57, 59, 62}, {59, 62, 66, 67, 69}, false};      // Gmaj9
constexpr Voicing ice{38, {50, 57, 61, 64, 68}, {62, 66, 68, 69, 76}, false};         // Dmaj9#11
constexpr Voicing ash{27, {46, 51, 55, 58, 62}, {58, 62, 63, 67, 70}, false};         // Ebmaj7
constexpr Voicing dusk{29, {48, 52, 57, 60, 67}, {57, 60, 64, 67, 69}, false};        // Fmaj9
constexpr Voicing sea{36, {48, 52, 55, 59, 62}, {60, 62, 64, 67, 71}, false};         // Cmaj9
constexpr Voicing hollow{26, {45, 50, 57, 62, 64}, {57, 62, 64, 69, 74}, false};      // Dsus2/add9
// Horizon-shift Vangelis colour voicings (pedal points, Lydian lifts, cinematic mediants)
constexpr Voicing bbLydian{34, {41, 48, 50, 57, 64}, {58, 62, 64, 69, 72}, false};    // Bbmaj9#11
constexpr Voicing pedalDm11{26, {45, 48, 53, 60, 67}, {57, 60, 62, 65, 69}, false};   // Dm11 / D pedal
constexpr Voicing aurora{38, {52, 56, 59, 64, 66}, {62, 64, 66, 68, 71}, false};      // E/D polar Lydian
constexpr Voicing glacier{30, {45, 52, 57, 59, 61}, {61, 64, 66, 69, 73}, false};     // F#m11
constexpr Voicing ember{36, {43, 50, 51, 58, 62}, {58, 62, 63, 67, 70}, false};       // Cm9
constexpr Voicing tectonic{26, {45, 51, 55, 58, 62}, {57, 58, 62, 63, 67}, true};     // Eb/D Phrygian pedal
constexpr Voicing coral{28, {47, 50, 54, 59, 64}, {59, 62, 64, 66, 71}, false};       // Em9
constexpr Voicing sunbeam{33, {45, 52, 59, 61, 66}, {57, 61, 64, 66, 69}, true};      // A6/9 sunlit V
constexpr Voicing abyssPedal{26, {46, 53, 57, 62, 67}, {58, 62, 65, 67, 69}, false};  // Gm9 / D pedal
constexpr Voicing pelagic{26, {45, 50, 55, 60, 64}, {57, 60, 62, 64, 69}, false};     // D9sus4 quartal sea
constexpr Voicing sunlitPedal{26, {47, 50, 55, 59, 66}, {59, 62, 64, 67, 69}, false}; // Gmaj7 / D horizon pedal

struct Habitat {
    // 0..3: core progression; 4..5: occasional "horizon shift" colour chords.
    std::array<Voicing, 6> harmony;
    Patch signature;
    float pace;
};
constexpr std::array<Habitat, soundBiomeCount> habitats{{
    {{minor, amber, minorIV, hollow, dusk, bbLydian}, Patch::Solitude, 1.f},
    {{ice, major, relative, suspended, aurora, glacier}, Patch::Prism, 1.1f},
    {{hollow, ash, minor, amber, ember, tectonic}, Patch::Faultline, .97f},
    {{minor, minorIV, dusk, suspended, sea, bbLydian}, Patch::Cathedral, 1.16f},
    {{major, forest, relative, suspended, coral, sunbeam}, Patch::Afterglow, .77f},
    {{forest, minor, sea, suspended, coral, dusk}, Patch::Mirage, .94f},
    {{minor, amber, hollow, dusk, abyssPedal, ash}, Patch::Elegy, 1.32f},
    {{relative, forest, suspended, major, coral, dusk}, Patch::Velvet, .88f},
    {{sea, suspended, minor, forest, dusk, major}, Patch::Glint, .86f},
    {{pelagic, sea, forest, suspended, dusk, sunlitPedal}, Patch::Wayfarer, 1.08f},
    {{minor, hollow, dusk, amber, abyssPedal, sea}, Patch::Elegy, 1.24f},
}};
static_assert(habitats.size() == synthCatalog.front().weights.size());

float wave(float cycles) {
    return std::sin(2.f * pi * cycles);
}
float rise(float x) {
    x = clamp(x);
    return x * x * (3.f - 2.f * x);
}
float hz(float midi) {
    return 440.f * std::exp2((midi - 69.f) / 12.f);
}
V2 panStereo(float x, float pan) {
    pan = clamp(pan, -.95f, .95f);
    return {x * std::sqrt(1.f - pan), x * std::sqrt(1.f + pan)};
}
float onePoleAlpha(float cutoffHz, float sr) {
    return 1.f - std::exp(-2.f * pi * std::clamp(cutoffHz, 5.f, sr * .42f) / sr);
}
float blepDown(float t, float dt) {
    if (t < dt) {
        float d = 1.f - t / dt;
        return d * d;
    }
    if (t > 1.f - dt) {
        float d = 1.f + (t - 1.f) / dt;
        return -d * d;
    }
    return 0.f;
}
} // namespace

SoundscapeEngine::Synthesizer::Synthesizer(float rate)
    : sr(rate),
      // 3:4 musical ping-pong ratio (562.5 ms dotted-eighth L, 750 ms quarter R at 80 BPM).
      delay(size_t(rate) + 64),
      leftLag(size_t(.5625f * rate)),
      rightLag(size_t(.750f * rate)),
      echoLpAlpha(onePoleAlpha(2100.f, rate)),
      echoHpAlpha(onePoleAlpha(175.f, rate)),
      padChorusBuf(size_t(.045f * rate) + 16),
      preDelayBuf(size_t(.036f * rate) + 8),
      shimmerBuf(size_t(.072f * rate) + 16),
      shimmerLpAlpha(onePoleAlpha(2450.f, rate)) {
    constexpr std::array<float, 4> leftMs = {5.3f, 11.7f, 19.3f, 29.1f};
    constexpr std::array<float, 4> rightMs = {6.7f, 13.9f, 22.7f, 33.1f};
    for (size_t i = 0; i < 4; ++i) {
        diffL[i].buf.assign(std::max<size_t>(16, size_t(leftMs[i] * .001f * rate)), 0.f);
        diffR[i].buf.assign(std::max<size_t>(16, size_t(rightMs[i] * .001f * rate)), 0.f);
    }
}

float SoundscapeEngine::Synthesizer::Diffuser::step(float x, float g) {
    float delayed = buf[idx];
    float y = -g * x + delayed;
    buf[idx] = flushDenormal(x + g * y);
    if (++idx >= buf.size())
        idx = 0;
    return y;
}

void SoundscapeEngine::Synthesizer::Diffuser::clear() {
    std::fill(buf.begin(), buf.end(), 0.f);
    idx = 0;
}

float SoundscapeEngine::Synthesizer::random() {
    rng = rng * 1664525u + 1013904223u;
    return float(rng >> 8) * (1.f / 16777216.f);
}

float SoundscapeEngine::Synthesizer::Gesture::nextNoise() {
    noiseState = noiseState * 1664525u + 1013904223u;
    return float(noiseState >> 8) * (1.f / 16777216.f) * 2.f - 1.f;
}

// Polynomial band-limited sawtooth.
float SoundscapeEngine::Synthesizer::Osc::saw(float increment) {
    phase += increment;
    if (phase >= 1.f)
        phase -= 1.f;
    return 2.f * phase - 1.f + blepDown(phase, increment);
}

// Polynomial band-limited, DC-balanced variable pulse width oscillator (CS-80 / Solina warmth).
float SoundscapeEngine::Synthesizer::Osc::pulse(float increment, float width) {
    width = clamp(width, .12f, .88f);
    phase += increment;
    if (phase >= 1.f)
        phase -= 1.f;
    float x = (phase < width ? 1.f : -1.f) - (2.f * width - 1.f);
    x -= blepDown(phase, increment);
    float fall = phase - width;
    if (fall < 0.f)
        fall += 1.f;
    x += blepDown(fall, increment);
    return x;
}

// Eight-second, interruptible morph synchronized with the room reverb.
void SoundscapeEngine::Synthesizer::tune(std::span<const float, soundBiomeCount - 1> room, V2 rush) {
    schoolRush = rush;
    static constexpr std::array<Timbre, habitats.size()> colours{{
        // cutoff ratio, filter Q, purity/softening, delay feedback, Lexicon shimmer veil
        {.92f, .80f, .12f, .40f, .090f}, // Deep
        {1.18f, .78f, .24f, .45f, .115f}, // Vault
        {.45f, 1.24f, .04f, .31f, .015f}, // Spires
        {.75f, .96f, .10f, .50f, .095f}, // Lair
        {1.34f, .64f, .36f, .28f, .065f}, // Reef
        {1.05f, .72f, .24f, .34f, .055f}, // Kelp
        {.65f, .90f, .12f, .47f, .070f}, // Whale Fall
        {1.18f, .67f, .30f, .30f, .050f}, // Roots
        {1.24f, .72f, .26f, .38f, .085f}, // Tide
        {1.08f, .68f, .28f, .46f, .095f}, // Voyage
        {.72f, .92f, .14f, .48f, .085f},  // Shipwreck
    }};
    const auto &base = colours.front();
    timbre = base;
    for (size_t i = 0; i < room.size(); ++i) {
        const auto &c = colours[i + 1];
        timbre.cutoff += room[i] * (c.cutoff - base.cutoff);
        timbre.resonance += room[i] * (c.resonance - base.resonance);
        timbre.purity += room[i] * (c.purity - base.purity);
        timbre.echo += room[i] * (c.echo - base.echo);
        timbre.shimmer += room[i] * (c.shimmer - base.shimmer);
    }
}

void SoundscapeEngine::Synthesizer::select(int habitat, uint32_t seed, uint32_t mask) {
    switches = mask;
    if (biome == habitat && tankSeed == seed)
        return;
    tankSeed = seed;
    rng = hash(seed ^ (0x9e3779b9u * (habitat + 1)));
    biome = habitat;
    motif = 0;
    chordCount = 0;
    lastDetail = lastLead = -1;
    // Begin on a balanced, luminous horizon so startup feels present immediately.
    macroAge = 0.f;
    macroDuration = 75.f + 45.f * random();
    macroStart = .86f;
    macroTarget = .94f;
    macroLevel = .86f;
    leadDuck = 1.f;
    changeChord(0, false);
    lastChord = -1;
    chordTimer = std::max(chordTimer, 22.f);
    targetSpace = .96f;
    phraseTimer = 8.5f + random() * 3.f;
    detailTimer = 4.2f + random() * 1.5f;
    haloTimer = 0;
    previewTime.fill(0);
}

void SoundscapeEngine::Synthesizer::changeChord(int next, bool holdPedal) {
    lastChord = chord;
    chord = next;
    ++chordCount;
    const auto &place = habitats[biome];
    const auto &voicing = place.harmony[chord];
    chordTimer = (17.f + random() * 13.f) * place.pace;
    if (random() < .18f)
        chordTimer *= 1.65f; // Let the water occasionally stand still in a long suspended glow.
    // Combine macro arc with per-chord breathing so intimate troughs and grand swells unfold naturally.
    bool trough = macroLevel < .62f;
    targetSpace = trough ? (.38f + .18f * random())
                         : (random() < .20f ? .52f + .18f * random() : .86f + .16f * random());
    // Optional Vangelis pedal point: occasionally hold the bass drone while upper strings shift.
    if (!holdPedal || !bassStep) {
        float nextBass = hz(voicing.bass) / sr;
        if (bassStep > 0.f && std::abs(nextBass - bassTarget) > 1e-6f)
            bassGlideGlow = 1.f;
        bassTarget = nextBass;
        if (!bassStep)
            bassStep = bassTarget;
    }

    // Decide whether a golden swell adds a soft shimmering upper-octave string halo.
    bool addHalo = macroLevel > .88f && (chord >= 4 || random() < .35f);
    int haloMidi = addHalo ? voicing.strings[4] + 12 : 0;

    auto isDesired = [&](int midi) {
        if (midi == haloMidi && haloMidi != 0)
            return true;
        return std::find(voicing.strings.begin(), voicing.strings.end(), midi) != voicing.strings.end();
    };
    for (auto &tone : tones)
        tone.held = tone.midi != 0 && isDesired(tone.midi);

    auto spawnTone = [&](int midi, int voiceIdx, bool isHalo) {
        Tone *slot = nullptr;
        for (auto &tone : tones) {
            if (tone.midi == midi) {
                tone.upperHalo = isHalo;
                return; // Keep common tones and their oscillator/filter history seamlessly.
            }
            if (!tone.held && (!slot || tone.gain < slot->gain))
                slot = &tone;
        }
        if (!slot)
            return;
        *slot = {};
        slot->held = true;
        slot->upperHalo = isHalo;
        slot->midi = midi;
        slot->freq = hz(midi);
        slot->attack = isHalo ? (4.5f + random() * 3.5f) : (2.6f + random() * 3.2f);
        slot->phaseOffset = random();
        // Orchestrate chord tones subtly across the stereo stage (low nearer centre, extensions wider).
        static constexpr float stagePos[6] = {-.16f, .14f, -.26f, .28f, -.34f, .34f};
        slot->basePan = stagePos[voiceIdx % 6] + (random() - .5f) * .12f;
        float polarity = (voiceIdx & 1) ? 1.f : -1.f;
        for (int k = -1; k <= 1; ++k) {
            auto &s = slot->strings[k + 1];
            s.a.phase = random();
            s.b.phase = random();
            s.offset = random();
            s.speed = .028f + .052f * random();
            s.pwmSpeed = .045f + .065f * random();
            s.detuneSign = polarity * float(k);
            s.pan = clamp(slot->basePan + .54f * float(k), -.86f, .86f);
        }
    };
    for (int i = 0; i < 5; ++i)
        spawnTone(voicing.strings[i], i, false);
    if (haloMidi != 0)
        spawnTone(haloMidi, 5, true);
}

void SoundscapeEngine::Synthesizer::conduct() {
    constexpr float block = 128.f;
    float dt = block / sr;
    haloTimer = std::max(0.f, haloTimer - dt);

    // Advance slow multi-minute macro arc between intimate troughs and golden swells.
    macroAge += dt;
    if (macroAge >= macroDuration) {
        macroStart = macroTarget;
        float r = random();
        // ~25% intimate trough, ~50% flowing middle, ~25% golden climax.
        macroTarget = r < .25f ? (.42f + .16f * random())
                               : (r < .75f ? (.72f + .16f * random()) : (.90f + .10f * random()));
        macroDuration = 60.f + 75.f * random();
        macroAge = 0.f;
    }
    macroLevel = mix(macroStart, macroTarget, rise(macroAge / macroDuration));

    if ((chordTimer -= dt) <= 0.f) {
        const auto &place = habitats[biome];
        int next = (chord + 1) % 4;
        if (place.harmony[chord].suspended) {
            // Suspended harmonies resolve home (~70%) or step gently to a colour chord.
            next = random() < .70f ? 0 : (random() < .55f ? 4 : 1);
        } else if (chord >= 4) {
            // Return from a horizon-shift colour chord smoothly back into the core cycle.
            next = random() < .62f ? 0 : (random() < .5f ? 2 : 3);
        } else if (chordCount >= 4 && (chordCount % 5 == 0 || random() < .22f)) {
            // Enter one of the biome's two Vangelis horizon-shift chords.
            next = random() < .55f ? 4 : 5;
        } else if (random() < .42f) {
            int candidate = int(4 * random());
            if (candidate != chord && candidate != lastChord)
                next = candidate;
        }
        bool pedal = (next != chord) && !place.harmony[chord].suspended && random() < .20f;
        changeChord(next, pedal);
    }

    auto choose = [&](bool lead, int &last) {
        auto signature = habitats[biome].signature;
        float total = 0;
        Patch winner = Patch::Count;
        for (const auto &info : synthCatalog) {
            if (info.id <= Patch::Haze || info.id >= Patch::GlassPulse || info.swellColumn != lead ||
                !(switches & soundClassBit(info.id)))
                continue;
            if (last < 0 && info.id == signature) {
                winner = info.id;
                break;
            }
            float w = float(std::max(18, info.weights[biome]));
            if (int(info.id) == last)
                w *= .28f;
            total += w;
            if (random() * total < w)
                winner = info.id;
        }
        if (winner == Patch::Count)
            return false;
        last = int(winner);
        play(winner, (random() - .5f) * (lead ? .52f : 1.05f), .84f + .16f * random(), false);
        return true;
    };
    phraseTimer -= dt;
    detailTimer -= dt;
    float pace = habitats[biome].pace;
    // Breathe slightly wider during intimate troughs.
    float troughStretch = macroLevel < .60f ? 1.18f : 1.f;
    if (phraseTimer <= 0.f) {
        if (chordTimer < 10.f)
            phraseTimer = chordTimer + 1.4f;
        else if (choose(true, lastLead)) {
            phraseTimer = (21.f + random() * 16.f) * pace * troughStretch;
            detailTimer = std::max(detailTimer, 11.5f);
        } else
            phraseTimer = 3.f;
    }
    if (detailTimer <= 0.f) {
        if (chordTimer < 5.5f)
            detailTimer = chordTimer + 2.2f;
        else if (choose(false, lastDetail)) {
            detailTimer = (11.5f + random() * 9.5f) * pace * troughStretch;
            phraseTimer = std::max(phraseTimer, 4.5f);
        } else
            detailTimer = 3.f;
    }
}

void SoundscapeEngine::Synthesizer::trigger(const SoundEvent &event, uint32_t mask) {
    Patch patch = event.patch;
    if (!event.preview) {
        switch (event.cue) {
        case SoundCue::GlassTap:
            patch = Patch::GlassPulse;
            break;
        case SoundCue::FeedDrop:
            patch = Patch::FeedingBloom;
            break;
        case SoundCue::MedusaGong:
            patch = Patch::Halo;
            break;
        default:
            return;
        }
        if (!(mask & soundClassBit(patch)))
            return;
        if (patch == Patch::Halo) {
            if (haloTimer > 0.f)
                return;
            haloTimer = 22.f + random() * 12.f;
        }
    }
    if (patch <= Patch::Haze)
        previewTime[size_t(patch)] = 6.f;
    else
        play(patch, event.pan, event.intensity, event.preview, event.size);
}

void SoundscapeEngine::Synthesizer::play(SynthPatch patch, float pan, float level, bool preview, float size) {
    auto slot =
        std::find_if(gestures.begin(), gestures.end(), [](auto &g) { return g.patch == Patch::Count; });
    if (slot == gestures.end()) {
        for (auto it = gestures.begin(); it != gestures.end(); ++it)
            if (!synthCatalog[size_t(it->patch)].swellColumn && it->age > .5f * sr &&
                (slot == gestures.end() || it->age > slot->age))
                slot = it;
        if (slot == gestures.end())
            return;
    }
    auto &g = *slot;
    g = {};
    g.biome = biome;
    g.patch = patch;
    g.preview = preview;
    g.pan = pan;
    g.velocity = level * (patch == Patch::Cathedral ? .68f : 1.f);
    g.release = 1.f;
    g.noiseState = rng ^ 0x517cc1b7u;
    const auto &v = habitats[biome].harmony[chord];
    float rate = .88f + .24f * random();

    auto addNote = [&](float onset, float hold, float midi, float strength, float slide, float bendFrom,
                       float panOffset = 0.f, float overshoot = 0.f, float bloomTime = 1.15f) {
        if (g.count >= int(g.notes.size()))
            return;
        g.notes[g.count++] = {onset,   onset + hold, midi,      strength,  slide,
                              bendFrom, hz(midi),    panOffset, overshoot, bloomTime};
    };

    if (synthCatalog[size_t(patch)].swellColumn) {
        int shape = preview ? int(random() * 5) : motif;
        if (!preview)
            motif = motif == 0 ? 1 + int(random() * 4) : (random() < .52f ? 0 : 1 + int(random() * 4));
        // Anchor organum/drone harmony to a stable chord tone (root/5th in vocal register).
        g.organumMidi = float(v.melody[0] - 12);

        switch (patch) {
        case Patch::Solitude: {
            // Iconic Vangelis CS-80 horn: rubato pickup -> soaring summit bloom -> hall breath -> aching sigh.
            g.vibratoRate = 4.55f + .35f * (random() - .5f);
            float t = 0.f;
            switch (shape % 5) {
            case 0: { // "Blade Runner Leap": tender pickup -> soaring 5th summit -> breath -> 9->8 sigh
                float d0 = (.78f + .18f * random()) * rate;
                float d1 = (3.85f + .55f * random()) * rate;
                float gap = (.78f + .38f * random()) * rate;
                float d2 = (1.35f + .25f * random()) * rate;
                float d3 = (3.70f + .55f * random()) * rate;
                addNote(t, d0, float(v.melody[1]), .68f, .18f, -.75f, 0.f, 0.f, .45f);
                t += d0;
                addNote(t, d1, float(v.melody[4]), 1.0f, .42f, 0.f, 0.f, .09f, 1.55f);
                t += d1 + gap;
                addNote(t, d2, float(v.melody[3]), .86f, .24f, -.35f, 0.f, 0.f, .65f);
                t += d2;
                addNote(t, d3, float(v.melody[1]), .78f, .48f, 0.f, 0.f, 0.f, 1.35f);
                break;
            }
            case 1: { // "Lonely Horizon": high crystalline entry -> breath -> weeping stepwise descent
                float d0 = (3.45f + .45f * random()) * rate;
                float gap = (.70f + .35f * random()) * rate;
                float d1 = (1.45f + .25f * random()) * rate;
                float d2 = (1.35f + .25f * random()) * rate;
                float d3 = (3.65f + .55f * random()) * rate;
                addNote(t, d0, float(v.melody[4]), .92f, .36f, -1.25f, 0.f, .06f, 1.50f);
                t += d0 + gap;
                addNote(t, d1, float(v.melody[3]), .82f, .26f, 0.f, 0.f, 0.f, .70f);
                t += d1;
                addNote(t, d2, float(v.melody[2]), .76f, .30f, 0.f, 0.f, 0.f, .65f);
                t += d2;
                addNote(t, d3, float(v.melody[0]), .80f, .52f, 0.f, 0.f, 0.f, 1.40f);
                break;
            }
            case 2: { // "Nocturne Arch": intimate low call -> soaring octave-lifted peak -> breath -> sigh
                float d0 = (2.15f + .35f * random()) * rate;
                float d1 = (3.65f + .55f * random()) * rate;
                float gap = (.88f + .40f * random()) * rate;
                float d2 = (1.45f + .25f * random()) * rate;
                float d3 = (3.45f + .50f * random()) * rate;
                addNote(t, d0, float(v.melody[0]), .74f, .28f, -.65f, 0.f, 0.f, 1.05f);
                t += d0;
                addNote(t, d1, float(v.melody[2] + 12), .98f, .52f, 0.f, 0.f, .10f, 1.65f);
                t += d1 + gap;
                addNote(t, d2, float(v.melody[4]), .84f, .28f, .45f, 0.f, 0.f, .70f);
                t += d2;
                addNote(t, d3, float(v.melody[2]), .76f, .46f, 0.f, 0.f, 0.f, 1.35f);
                break;
            }
            case 3: { // "Distant Horn": three monumental, unhurried cinematic calls
                float d0 = (3.25f + .45f * random()) * rate;
                float gap = (.82f + .38f * random()) * rate;
                float d1 = (3.90f + .55f * random()) * rate;
                float d2 = (3.60f + .50f * random()) * rate;
                addNote(t, d0, float(v.melody[2]), .84f, .38f, -1.5f, 0.f, 0.f, 1.45f);
                t += d0 + gap;
                addNote(t, d1, float(v.melody[4]), .98f, .46f, -.5f, 0.f, .08f, 1.70f);
                t += d1;
                addNote(t, d2, float(v.melody[1]), .78f, .58f, 0.f, 0.f, 0.f, 1.45f);
                break;
            }
            default: { // "Tears in Rain": grace pickup -> blooming crest -> aching step -> fading memory
                float d0 = (.68f + .16f * random()) * rate;
                float d1 = (3.35f + .45f * random()) * rate;
                float d2 = (1.50f + .25f * random()) * rate;
                float gap = (.65f + .32f * random()) * rate;
                float d3 = (3.95f + .55f * random()) * rate;
                addNote(t, d0, float(v.melody[2]), .66f, .16f, -.5f, 0.f, 0.f, .40f);
                t += d0;
                addNote(t, d1, float(v.melody[4]), .96f, .38f, 0.f, 0.f, .08f, 1.50f);
                t += d1;
                addNote(t, d2, float(v.melody[3]), .84f, .34f, 0.f, 0.f, 0.f, .75f);
                t += d2 + gap;
                addNote(t, d3, float(v.melody[1]), .76f, .38f, -.4f, 0.f, 0.f, 1.55f);
                break;
            }
            }
            g.duration = g.notes[g.count - 1].end + 3.4f;
            break;
        }
        case Patch::Cathedral: {
            // Sacred 3-voice wordless choir: solemn liturgical swells over a held organum pedal.
            g.vibratoRate = 3.25f + .25f * (random() - .5f);
            constexpr int phrases[][4] = {
                {2, 4, 3, -1}, {4, 3, 1, -1}, {1, 3, 4, 2}, {0, 2, 4, -1}, {3, 4, 2, 1}};
            const auto &p = phrases[shape % 5];
            float t = 0.f;
            for (int i = 0; i < 4 && p[i] >= 0; ++i) {
                // Keep melody in luminous alto/soprano register above the held organum voice.
                float midi = float(v.melody[p[i]] - 12 + (p[i] == 0 ? 12 : 0));
                float hold = (i == 1 ? 4.1f : 3.3f + .75f * random()) * rate;
                float gap = (i == 0) ? (.58f + .40f * random()) : 0.f;
                addNote(t, hold, midi, (i == 1 ? .96f : .80f) + .10f * random(), .62f + .35f * random(),
                        i == 0 ? -.20f : 0.f, 0.f, 0.f, 1.85f);
                t += hold + gap;
            }
            g.duration = g.notes[g.count - 1].end + 3.8f;
            break;
        }
        case Patch::Mirage: {
            // Haunting Armenian duduk / CS-80 woodwind: breath-led ornament -> plangent sustained cry -> lament.
            // Spans ~11.5–13.5s so slow biome colour transitions stay rich and singing across the full morph.
            g.vibratoRate = 4.35f + .30f * (random() - .5f);
            constexpr int phrases[][5] = {
                {1, 2, 4, 3, 1}, {2, 3, 4, 2, 1}, {0, 2, 3, 2, 1}, {3, 4, 2, 3, 1}, {4, 3, 2, 1, 2}};
            const auto &p = phrases[shape % 5];
            float t = 0.f;
            // Quick graceful pickup ornament (0.72s) melting into a long weeping center note (3.2s)
            float d0 = (.72f + .16f * random()) * rate;
            float d1 = (3.10f + .45f * random()) * rate;
            float gap = (.48f + .26f * random()) * rate;
            float d2 = (1.95f + .35f * random()) * rate;
            float d3 = (1.65f + .30f * random()) * rate;
            float d4 = (3.45f + .55f * random()) * rate;
            addNote(t, d0, float(v.melody[p[0]]), .70f, .18f, -1.0f, 0.f, 0.f, .42f);
            t += d0;
            addNote(t, d1, float(v.melody[p[1]]), .94f, .28f, 0.f, 0.f, .07f, 1.25f);
            t += d1 + gap;
            addNote(t, d2, float(v.melody[p[2]]), .88f, .24f, -.65f, 0.f, .05f, .95f);
            t += d2;
            addNote(t, d3, float(v.melody[p[3]]), .80f, .26f, 0.f, 0.f, 0.f, .80f);
            t += d3;
            addNote(t, d4, float(v.melody[p[4]]), .86f, .36f, 0.f, 0.f, 0.f, 1.30f);
            g.duration = g.notes[g.count - 1].end + 3.2f;
            break;
        }
        case Patch::Elegy: {
            // Heartbreaking solo cello lament: slow aching upward leap -> trembling summit -> weeping descent.
            g.vibratoRate = 4.95f + .38f * (random() - .5f);
            constexpr int phrases[][4] = {
                {1, 4, 3, 1}, {0, 3, 2, 0}, {2, 4, 1, 0}, {4, 3, 1, -1}, {1, 3, 2, 0}};
            const auto &p = phrases[shape % 5];
            float t = 0.f;
            float d0 = (1.65f + .35f * random()) * rate;
            float d1 = (3.85f + .55f * random()) * rate;
            float gap = (.62f + .35f * random()) * rate;
            float d2 = (1.85f + .35f * random()) * rate;
            float d3 = (3.95f + .55f * random()) * rate;
            addNote(t, d0, float(v.melody[p[0]] - 12), .76f, .36f, -.45f, 0.f, 0.f, .85f);
            t += d0;
            addNote(t, d1, float(v.melody[p[1]] - 12), .98f, .62f, 0.f, 0.f, .08f, 1.65f);
            t += d1 + gap;
            addNote(t, d2, float(v.melody[p[2]] - 12), .84f, .38f, .35f, 0.f, 0.f, .90f);
            t += d2;
            if (p[3] >= 0)
                addNote(t, d3, float(v.melody[p[3]] - 12), .78f, .55f, 0.f, 0.f, 0.f, 1.50f);
            g.duration = g.notes[g.count - 1].end + 3.6f;
            break;
        }
        case Patch::Faultline: {
            // Monumental abyssal Leviathan brass-horn: slow tectonic upward swell + dark resolving weight.
            g.vibratoRate = 2.45f + .25f * random();
            int n0 = v.melody[shape % 3] - 24;
            int n1 = v.melody[(shape + 2) % 4] - 24;
            float d0 = (3.8f + random() * 1.1f) * rate;
            float gap = (.55f + .35f * random()) * rate;
            float d1 = (4.2f + random() * 1.2f) * rate;
            addNote(0.f, d0, float(n0), .92f, .95f + .40f * random(), -2.0f, 0.f, 0.f, 1.85f);
            addNote(d0 + gap, d1, float(n1), .82f, 1.05f + .45f * random(), -.65f, 0.f, 0.f, 1.95f);
            if (random() < .42f)
                addNote(d0 + gap + d1, 3.4f * rate, float(v.bass + 12), .72f, .90f, 0.f, 0.f, 0.f, 1.60f);
            g.duration = g.notes[g.count - 1].end + 3.6f;
            break;
        }
        case Patch::Vesper: {
            // Ethereal glass-sine / theremin-like constellation with lingering crystalline octave afterimage.
            g.vibratoRate = 3.55f + .22f * (random() - .5f);
            constexpr int phrases[][4] = {
                {4, 2, 3, -1}, {1, 4, 2, 0}, {0, 3, 4, 2}, {2, 4, 1, -1}, {3, 4, 2, 1}};
            const auto &p = phrases[shape % 5];
            float t = 0.f;
            for (int i = 0; i < 4 && p[i] >= 0; ++i) {
                float midi = float(v.melody[p[i]]);
                float hold = (i == 1 ? 3.25f : 2.15f + .55f * random()) * rate;
                float gap = (i == 1) ? (.68f + .42f * random()) : 0.f;
                addNote(t, hold, midi, (i == 1 ? .92f : .76f) + .12f * random(), .28f + .22f * random(),
                        i == 0 ? -.35f : 0.f, 0.f, i == 1 ? .04f : 0.f, 1.15f);
                t += hold + gap;
            }
            g.duration = g.notes[g.count - 1].end + 3.6f;
            break;
        }
        case Patch::Wayfarer: {
            // Oceanic horizon woodwind / CS-80 poly-horn over a sustained low drone pipe:
            // wide fourth and fifth calls, unhurried glides, and a mid-phrase breath pause into tape echo.
            g.vibratoRate = 3.85f + .28f * (random() - .5f);
            float t = 0.f;
            switch (shape % 5) {
            case 0: { // "Open Horizon": anchored call -> wide rising fifth -> breath into echo -> calm glide home
                float d0 = (1.75f + .30f * random()) * rate;
                float d1 = (3.45f + .50f * random()) * rate;
                float gap = (.82f + .36f * random()) * rate;
                float d2 = (1.65f + .28f * random()) * rate;
                float d3 = (3.35f + .45f * random()) * rate;
                addNote(t, d0, float(v.melody[0]), .78f, .26f, -.45f, -.08f, 0.f, .85f);
                t += d0;
                addNote(t, d1, float(v.melody[4]), .98f, .44f, 0.f, .10f, .06f, 1.45f);
                t += d1 + gap;
                addNote(t, d2, float(v.melody[3]), .84f, .30f, -.25f, .04f, 0.f, .75f);
                t += d2;
                addNote(t, d3, float(v.melody[2]), .82f, .48f, 0.f, -.04f, 0.f, 1.35f);
                break;
            }
            case 1: { // "Two Breaths at Sea": stepwise climb -> breath -> warm high arch returning to fifth
                float d0 = (1.35f + .25f * random()) * rate;
                float d1 = (2.85f + .40f * random()) * rate;
                float gap = (.88f + .38f * random()) * rate;
                float d2 = (2.15f + .35f * random()) * rate;
                float d3 = (3.45f + .50f * random()) * rate;
                addNote(t, d0, float(v.melody[1]), .76f, .22f, -.50f, -.06f, 0.f, .70f);
                t += d0;
                addNote(t, d1, float(v.melody[2]), .92f, .34f, 0.f, .04f, .04f, 1.20f);
                t += d1 + gap;
                addNote(t, d2, float(v.melody[4]), .96f, .40f, -.40f, .12f, .05f, 1.30f);
                t += d2;
                addNote(t, d3, float(v.melody[2]), .80f, .50f, 0.f, 0.f, 0.f, 1.40f);
                break;
            }
            case 2: { // "Tradewind Glide": high luminous entry drifting peacefully down to the drone octave
                float d0 = (3.15f + .45f * random()) * rate;
                float d1 = (1.75f + .30f * random()) * rate;
                float gap = (.72f + .34f * random()) * rate;
                float d2 = (1.55f + .25f * random()) * rate;
                float d3 = (3.40f + .50f * random()) * rate;
                addNote(t, d0, float(v.melody[4]), .92f, .36f, -.65f, .10f, .05f, 1.40f);
                t += d0;
                addNote(t, d1, float(v.melody[3]), .82f, .30f, 0.f, .02f, 0.f, .80f);
                t += d1 + gap;
                addNote(t, d2, float(v.melody[1]), .78f, .32f, .30f, -.06f, 0.f, .75f);
                t += d2;
                addNote(t, d3, float(v.melody[0]), .84f, .46f, 0.f, -.10f, 0.f, 1.35f);
                break;
            }
            case 3: { // "Pelagic Swell": low contrabass pickup -> octave-lifted crest -> unhurried resolution
                float d0 = (2.10f + .35f * random()) * rate;
                float d1 = (3.55f + .50f * random()) * rate;
                float gap = (.85f + .38f * random()) * rate;
                float d2 = (3.40f + .50f * random()) * rate;
                addNote(t, d0, float(v.melody[0] - 12), .80f, .30f, -.40f, -.08f, 0.f, 1.05f);
                t += d0;
                addNote(t, d1, float(v.melody[2]), .98f, .54f, 0.f, .08f, .08f, 1.55f);
                t += d1 + gap;
                addNote(t, d2, float(v.melody[1]), .82f, .44f, .35f, 0.f, 0.f, 1.35f);
                break;
            }
            default: { // "Navigator's Star": graceful pickup -> held fourth -> rising summit -> long horizon fade
                float d0 = (.88f + .18f * random()) * rate;
                float d1 = (2.65f + .40f * random()) * rate;
                float d2 = (3.20f + .45f * random()) * rate;
                float d3 = (3.15f + .45f * random()) * rate;
                addNote(t, d0, float(v.melody[1]), .72f, .20f, -.45f, -.06f, 0.f, .55f);
                t += d0;
                addNote(t, d1, float(v.melody[3]), .90f, .36f, 0.f, .04f, 0.f, 1.15f);
                t += d1;
                addNote(t, d2, float(v.melody[4]), .96f, .38f, 0.f, .10f, .05f, 1.35f);
                t += d2;
                addNote(t, d3, float(v.melody[2]), .80f, .50f, 0.f, -.02f, 0.f, 1.40f);
                break;
            }
            }
            g.duration = g.notes[g.count - 1].end + 3.6f;
            break;
        }
        case Patch::Glint:
        default: {
            // Signature 7-note luminous turn with graceful rubato lingering on the shimmering apex.
            g.vibratoRate = 4.05f;
            constexpr int arcs[][7] = {
                {0, 1, 2, 4, 3, 2, 0}, {4, 2, 1, 0, 1, 3, 4}, {1, 2, 4, 3, 1, 0, 2}};
            constexpr float times[] = {0.f, 1.50f, 2.38f, 2.96f, 4.10f, 5.25f, 6.85f};
            for (int i = 0; i < 7; ++i) {
                float start = times[i] * rate;
                float nextStart = (i + 1 < 7 ? times[i + 1] : 9.8f) * rate;
                float panOff = .16f * wave(float(i) / 6.f);
                addNote(start, nextStart - start, float(v.melody[arcs[shape % 3][i]]),
                        .90f - .06f * std::abs(i - 3), .18f + .16f * random(), i == 0 ? -.45f : 0.f, panOff,
                        i == 3 ? .05f : 0.f, i == 3 ? .75f : .55f);
            }
            g.duration = g.notes[g.count - 1].end + 3.5f;
            break;
        }
        }
        g.frequency = hz(g.notes[0].midi + g.notes[0].bendFrom);
        g.organumFreq = hz(g.organumMidi);
        // Align primary saw with sine phase to eliminate random fundamental cancellation.
        g.osc[0].phase = .25f;
        g.osc[1].phase = 0.f;
        g.osc[2].phase = .75f;
        g.osc[3].phase = .13f;
        g.osc[4].phase = .61f;
        g.osc[5].phase = .37f;
        return;
    }

    int k = int(random() * 3);
    auto keyNote = [&](float onset, int index, float strength, int transpose = 0, float panOff = 0.f) {
        addNote(onset, 4.f, float(v.melody[index] + transpose), strength, 0.f, 0.f, panOff);
    };
    switch (patch) {
    case Patch::Prism:
        // Polar crystal constellations hanging in wide stereo under the ice.
        keyNote(0.f, 1, .28f, 12, -.30f);
        keyNote(1.85f * rate, k + 1, .22f, 12, .32f);
        keyNote(3.45f * rate, 4, .21f, 0, -.12f);
        if (random() < .55f)
            keyNote(5.2f * rate, 2, .16f, 12, .22f);
        break;
    case Patch::Afterglow: {
        // Delay-synced 12- or 16-step Vangelis / Berlin-school pulse:
        // step = 0.375s -> leftLag (0.5625s) is an exact dotted-eighth, rightLag (0.750s) an exact quarter!
        constexpr int patterns[][8] = {
            {0, 2, 4, 3, 1, 2, 4, 2}, {4, 1, 2, 0, 3, 4, 2, 1}, {1, 3, 4, 2, 3, 1, 0, 2}};
        int steps = preview ? 10 : (random() < .55f ? 16 : 12);
        float stepDur = .375f * (biome == 4 ? 1.f : (.96f + .08f * random()));
        float swing = .022f;
        g.arpPeak = float(steps - 1);
        for (int i = 0; i < steps; ++i) {
            float onset = stepDur * float(i) + (i % 2 ? swing : 0.f);
            float arch = .45f + .55f * std::sin(pi * (float(i) + .5f) / float(steps));
            int oct = (i >= 8 && i % 4 == 2) ? 12 : 0;
            float panOff = (i % 2 ? .24f : -.24f);
            keyNote(onset, patterns[k][i % 8], .36f * arch * (i % 2 ? .78f : 1.f), oct, panOff);
        }
        break;
    }
    case Patch::Pearls:
        keyNote(0.f, k, .39f, 0, -.22f);
        keyNote((.68f + random() * .42f) * rate, 4, .29f, 0, .24f);
        if (random() < .72f)
            keyNote(2.15f * rate, 1, .22f, 0, -.08f);
        break;
    case Patch::Compass: {
        // Tide-paced pelagic pulse: 6 to 8 unhurried muted notes at quarter (0.750s) or dotted-quarter
        // (1.125s = 2 * leftLag) spacing, weaving a 3:4 rolling ocean current through the stereo tape delay.
        constexpr int patterns[][8] = {
            {0, 2, 4, 1, 3, 2, 4, 0}, {0, 3, 2, 4, 1, 2, 3, 0}, {2, 0, 3, 4, 2, 1, 4, 2}};
        int steps = preview ? 6 : (6 + int(random() * 3));
        float stepDur = (preview || random() < .58f ? .750f : 1.125f) * (.98f + .04f * random());
        for (int i = 0; i < steps; ++i) {
            float onset = stepDur * float(i) + (i % 2 ? .018f : 0.f);
            float arch = .38f + .62f * std::sin(pi * (float(i) + .5f) / float(steps));
            int oct = (i == 0 || i == 4) ? -12 : ((i == 3 && random() < .45f) ? 12 : 0);
            float panOff = (i % 2 ? .26f : -.26f);
            keyNote(onset, patterns[k][i % 8], .40f * arch * (i % 2 ? .86f : 1.f), oct, panOff);
        }
        break;
    }
    case Patch::Velvet: {
        // Rolled electric-piano (Rhodes) chords with natural pianist spread and a delicate upper answer.
        float roll = .034f + .022f * random();
        keyNote(0.f, 0, .37f, 0, -.14f);
        keyNote(roll, k == 0 ? 2 : 1, .31f, 0, 0.f);
        keyNote(roll * 2.1f, k == 0 ? 4 : 3, .27f, 0, .16f);
        // Gentle melodic answer
        keyNote(1.58f * rate, 4, .30f, 0, .22f);
        keyNote(2.38f * rate, k + 1, .22f, 0, -.10f);
        if (k != 1) {
            float t2 = 4.45f * rate;
            keyNote(t2, 1, .33f, 0, -.12f);
            keyNote(t2 + roll * 1.15f, k == 0 ? 3 : 2, .25f, 0, .06f);
            keyNote(t2 + roll * 2.3f, 4, .20f, 0, .18f);
        }
        break;
    }
    case Patch::Rain: {
        // Truly scattered neon droplets across the stereo water.
        float onset = 0.f;
        int drops = 6 + int(random() * 3);
        for (int i = 0; i < drops; ++i) {
            float panOff = (random() * 2.f - 1.f) * .82f;
            keyNote(onset, int(random() * 5), .10f + .16f * random(), i % 2 ? 12 : 0, panOff);
            onset += .16f + random() * .66f;
        }
        break;
    }
    case Patch::GlassPulse:
        keyNote(0.f, k + 1, .74f, 12, 0.f);
        break;
    case Patch::FeedingBloom: {
        // Luminous rolled harp-chord drawn directly from the live Horizon voicing,
        // sitting clearly above the pad while avoiding close-interval or tritone clashes.
        std::array<int, 4> chordNotes{};
        if (v.strings[2] - v.strings[1] <= 1)
            chordNotes = {v.strings[0], v.strings[2], v.strings[3], v.strings[4]};
        else if (v.strings[4] - v.strings[0] == 18)
            chordNotes = {v.strings[0], v.strings[1], v.strings[2], v.strings[3]};
        else
            chordNotes = {v.strings[1], v.strings[2], v.strings[3], v.strings[4]};
        static constexpr int contours[3][4] = {{0, 1, 2, 3}, {0, 2, 1, 3}, {0, 1, 3, 2}};
        const auto &order = contours[preview ? 0 : k];
        static constexpr float onsets[4] = {0.f, .068f, .158f, .276f};
        static constexpr float strengths[4] = {.84f, .64f, .50f, .38f};
        static constexpr float spread[4] = {-.12f, -.04f, .05f, .14f};
        float pace = preview ? 1.f : (.94f + .14f * random());
        for (int i = 0; i < 4; ++i) {
            float midi = float(chordNotes[order[i]] + 12);
            addNote(onsets[i] * pace, 4.8f, midi, strengths[i], 0.f, 0.f, spread[i]);
        }
        break;
    }
    case Patch::Halo:
        keyNote(0.f, size > 1.f ? 0 : 2, .54f, -12, 0.f);
        keyNote(.28f, 4, .25f, 0, 0.f);
        keyNote(.62f, 2, .16f, 12, 0.f);
        break;
    default: {
        // Starlight: crystalline celesta/bell constellation in wide stereo.
        int oct = biome == 6 ? 0 : 12;
        keyNote(0.f, k + 2, .31f, oct, -.26f);
        keyNote((1.48f + random() * .64f) * rate, 1, .22f, oct, .28f);
        if (random() < .52f)
            keyNote((3.10f + random() * .55f) * rate, 4, .16f, oct, -.08f);
        break;
    }
    }
    float tail = 9.5f;
    if (patch == Patch::GlassPulse)
        tail = 1.8f;
    else if (patch == Patch::Rain || patch == Patch::Afterglow)
        tail = 3.2f;
    else if (patch == Patch::Compass)
        tail = 4.6f;
    else if (patch == Patch::FeedingBloom)
        tail = 4.8f;
    g.duration = g.notes[g.count - 1].start + tail;
}

// Dedicated warm Rhodes / tine model for Velvet, and refined damped FM bells/plucks for other details.
static float keyTone(Patch patch, float t, float freq) {
    if (patch == Patch::Velvet) {
        // Warm Suitcase Rhodes: pure bell fundamental + fast crystalline tine strike + subtle soft bark.
        float p = freq * t + .005f * wave(t * 2.2f);
        float tine = .52f * decayExp(t * 17.5f) * wave(p * 7.008f) +
                     .34f * decayExp(t * 8.5f) * wave(p * 2.006f);
        float body = std::sin(2.f * pi * p + .78f * decayExp(t * 9.f) * wave(p * 2.004f)) +
                     .16f * wave(p * 1.0018f);
        float warm = std::tanh((body * .92f + tine * .55f) * (1.05f + .35f * decayExp(t * 12.f)));
        return warm * rise(t / .016f) * decayExp(t * .68f);
    }
    if (patch == Patch::Compass) {
        // Warm, felt-muted analog tide pulse: sub-cushioned body + pure fifth harmonic blooming into tape echo.
        float p = freq * t + .004f * wave(t * 1.9f) + .022f * (1.f - decayExp(t * 42.f));
        float fifth = .34f * decayExp(t * 3.6f) * wave(p * 1.4992f);
        float octave = .18f * decayExp(t * 6.2f) * wave(p * 2.002f);
        float sub = .24f * wave(p * .5f);
        float body = std::sin(2.f * pi * p + .42f * decayExp(t * 7.5f) * wave(p * 1.5f)) +
                     .18f * wave(p * 1.0014f);
        float warm = std::tanh((body * .86f + fifth + octave + sub) * 1.08f);
        return warm * rise(t / .024f) * decayExp(t * 1.32f);
    }
    if (patch == Patch::FeedingBloom) {
        // Silky CS-80 bell-harp / celesta bloom: clean felt-plucked onset, warm analog doublet,
        // and a gentle octave-fifth shimmer that dissolves seamlessly into the Lexicon reverb.
        float p = freq * t + .0035f * wave(t * 2.0f);
        float warmFm = .42f * decayExp(t * 6.5f) * wave(p * 2.0015f);
        float body = .76f * std::sin(2.f * pi * p + warmFm) + .24f * wave(p * 1.0016f);
        float sheen = .18f * decayExp(t * 5.2f) * wave(p * 2.003f) +
                      .07f * decayExp(t * 9.5f) * wave(p * 3.004f);
        float warm = std::tanh((body + sheen) * 1.04f);
        return warm * rise(t / .012f) * decayExp(t * 1.02f);
    }
    float attack = .065f, decay = .44f, index = 1.f, speed = 1.82f, ratio = 2.007f, split = .0025f;
    switch (patch) {
    case Patch::Pearls:
        attack = .007f;
        decay = 2.5f;
        speed = 19.f;
        ratio = 3.98f;
        index = 1.44f;
        break;
    case Patch::Prism:
        attack = .28f;
        decay = .32f;
        speed = .65f;
        ratio = 3.004f;
        index = .62f;
        split = .0038f;
        break;
    case Patch::GlassPulse:
        attack = .003f;
        decay = 4.2f;
        speed = 22.f;
        ratio = 2.71f;
        index = .82f;
        break;
    case Patch::Halo:
        attack = .24f;
        decay = .45f;
        speed = .82f;
        ratio = 1.5005f;
        index = 1.65f;
        split = .003f;
        break;
    case Patch::Rain:
        attack = .005f;
        decay = 3.55f;
        speed = 21.f;
        ratio = 1.985f;
        index = 1.38f;
        break;
    default: // Starlight
        attack = .038f;
        decay = .48f;
        speed = 2.4f;
        ratio = 2.004f;
        index = .95f;
        split = .0028f;
        break;
    }
    float p = freq * t + .007f * wave(t * 2.4f) + .045f * (1.f - decayExp(t * 60.f));
    float mod = index * decayExp(t * speed) * wave(p * ratio);
    float tone = .76f * std::sin(2.f * pi * p + mod) + .24f * wave(p * (1.f + split)) +
                 .18f * decayExp(t * 3.6f) * wave(3.008f * p);
    return tone * rise(t / attack) * decayExp(t * decay);
}

V2 SoundscapeEngine::Synthesizer::Gesture::play(float sr, bool control, const Timbre &tone) {
    float t = float(age++) / sr;
    if (t >= duration || release <= 0.f) {
        patch = Patch::Count;
        return {};
    }
    float level = velocity * rise(release);
    bool tick = control || age == 1;

    if (patch == Patch::Afterglow) {
        // Synced monophonic analog arpeggio with arch filter sweep and PWM warmth.
        if (index + 1 < count && t >= notes[index + 1].start)
            ++index;
        const Note &key = notes[index];
        float dt = t - key.start;
        float remaining = index + 1 < count ? notes[index + 1].start - t : 1.f;
        float step = key.frequency / sr;
        float arch = .35f + .65f * std::sin(pi * (float(index) + .5f) / std::max(1.f, arpPeak + 1.f));
        float pwm = .50f + .22f * wave(.31f * t);
        float source = .85f * osc[0].saw(step) + .55f * osc[1].pulse(step * 1.0028f, pwm) +
                       .36f * osc[2].saw(step * .5f);
        float lp, bp, hp;
        float fc = (340.f + (1350.f + 1650.f * arch) * decayExp(dt * 6.5f)) * tone.cutoff;
        filter.stepControl(source, fc, tone.resonance + .18f, sr, tick, lp, bp, hp);
        float sig = level * key.strength * lp * rise(dt / .014f) * rise(remaining / .065f) * decayExp(2.8f * dt);
        return panStereo(sig, pan + key.panOffset);
    }

    if (!synthCatalog[size_t(patch)].swellColumn) {
        V2 sum{};
        bool interaction = patch >= Patch::GlassPulse;
        for (int i = 0; i < count && notes[i].start <= t; ++i) {
            float nt = t - notes[i].start;
            float s = notes[i].strength * keyTone(patch, nt, notes[i].frequency);
            float notePan = (interaction && patch != Patch::FeedingBloom)
                                ? pan
                                : clamp(pan + notes[i].panOffset, -.92f, .92f);
            if (patch == Patch::Velvet) {
                // Classic Suitcase Rhodes stereo autopan tremolo gently rocking L <-> R.
                float autopan = .28f * wave(3.15f * t) * rise(nt * 3.5f);
                notePan = clamp(notePan + autopan, -.90f, .90f);
            }
            sum += panStereo(s, notePan);
        }
        float lpL, bpL, hpL, lpR, bpR, hpR;
        float cutoff = patch == Patch::FeedingBloom ? 2650.f
                       : patch == Patch::Velvet     ? 2900.f
                       : patch == Patch::Compass    ? 2150.f
                                                    : 3500.f;
        colourL.stepControl(sum.x, cutoff * tone.cutoff, .71f, sr, tick, lpL, bpL, hpL);
        colourR.stepControl(sum.y, cutoff * tone.cutoff, .71f, sr, tick, lpR, bpR, hpR);
        float fade = level * rise((duration - t) * 2.f);
        return {lpL * fade, lpR * fade};
    }

    // Haunting, deeply expressive soloists:
    // - Per-note messa di voce dynamic + timbral swells (pp -> crest -> exhale)
    // - Asymmetric vocal/ribbon portamento with emotional overshoot on soaring leaps
    // - Senza-vibrato entry waking into organically accelerating human vibrato
    if (index + 1 < count && t >= notes[index + 1].start)
        ++index;
    const Note &n = notes[index];
    float dt = t - n.start;
    float noteLen = std::max(.35f, n.end - n.start);
    float noteFrac = clamp(dt / noteLen);
    float phraseEnv = rise(t / (patch == Patch::Cathedral ? 1.55f : .38f)) * rise((duration - t) / 3.0f);

    float gapAfter = (index + 1 < count) ? (notes[index + 1].start - n.end) : 0.f;
    float gapBefore = (index > 0) ? (n.start - notes[index - 1].end) : 1.f;
    float noteAtt = (gapBefore > .08f) ? rise(dt / (patch == Patch::Cathedral ? .90f : .24f)) : 1.f;
    float noteRel = (gapAfter > .08f) ? rise((n.end - t) / .52f + .10f) : 1.f;
    // Messa di voce: tender entry, emotional bloom into the crest, gentle exhale before the next phrase.
    float bloomRise = rise(dt / std::max(.28f, n.bloomTime));
    float exhaleDip = (gapAfter > .08f) ? 1.f : (1.f - .18f * rise((noteFrac - .72f) / .28f));
    float messa = (.36f + .64f * bloomRise) * exhaleDip;
    float env = phraseEnv * noteAtt * noteRel;
    float dynEnv = env * messa;
    leadPresence = dynEnv * level;

    // Sample-accurate integrated vibrato phase so speed can gently accelerate with emotional intensity.
    float vibRateNow = vibratoRate * (.88f + .20f * brightness);
    vibPhase += vibRateNow / sr;
    if (vibPhase >= 1.f)
        vibPhase -= 1.f;

    if (tick) {
        float previous = (index > 0 && gapBefore <= .08f) ? notes[index - 1].midi : (n.midi + n.bendFrom);
        float slideU = clamp(dt / std::max(.06f, n.slide));
        // Asymmetric vocal/ribbon glide: fast emotional departure, lingering tender arrival.
        float vocalGlide = 1.f - std::pow(1.f - slideU, 2.35f);
        float overshootBump = n.overshoot * std::sin(pi * slideU) * decayExp(dt * 1.7f);
        float pitch = mix(previous, n.midi, vocalGlide) + overshootBump;

        // Senza-vibrato stillness on onset -> warm trembling cantabile vibrato -> melting stillness on exhale.
        float vibDelay = (patch == Patch::Cathedral) ? .85f : (patch == Patch::Vesper ? .62f : .44f);
        float vibWake = rise((dt - vibDelay) / (patch == Patch::Cathedral ? 1.45f : 1.05f));
        float vibSettle = 1.f - .35f * rise((noteFrac - .76f) / .24f);
        float vibOrganic = .78f + .22f * wave(.41f * t + .28f * wave(.17f * t));
        float vibDepth = (patch == Patch::Elegy     ? .20f
                          : patch == Patch::Solitude ? .135f
                          : patch == Patch::Mirage   ? .125f
                          : patch == Patch::Wayfarer ? .105f
                          : patch == Patch::Vesper   ? .065f
                                                     : .090f) *
                         (1.f - .28f * tone.purity);
        pitch += vibDepth * vibWake * vibSettle * vibOrganic * wave(vibPhase) + .022f * wave(.71f * t);
        if (patch == Patch::Solitude || patch == Patch::Elegy || patch == Patch::Mirage)
            pitch -= .11f * rise((t - duration + 2.6f) * .42f);
        frequency = hz(pitch);
        // Subtle human pitch drift on Cathedral's held organum pedal voice.
        organumFreq = hz(organumMidi + .025f * wave(.34f * t + .4f));

        pressure = mix((index > 0 && gapBefore <= .08f) ? notes[index - 1].strength : .22f, n.strength,
                       rise(dt / .42f));
        float holdBloom = rise(dt / std::max(.32f, n.bloomTime)) *
                          (1.f - .24f * rise((noteFrac - .78f) / .22f));
        float aftertouch = .26f + .74f * holdBloom;
        brightness = clamp(env * pressure * aftertouch * (.86f + .14f * wave(.22f * t - .15f)));

        // Smooth lagging aftertouch (~0.40s) for CS-80 Voice II & lingering crystalline afterimages.
        float ctrlDt = float(controlStride) / sr;
        float lagAlpha = 1.f - std::exp(-ctrlDt / .40f);
        brightnessLag = flushDenormal(brightnessLag + (brightness - brightnessLag) * lagAlpha);

        // Vesper's ghostly harmonic afterimage rises slowly and lingers longer than the fundamental.
        float aftTarget = brightness * rise((dt - .32f) / 1.05f);
        float aftAlpha = aftTarget > afterimageEnv ? (1.f - std::exp(-ctrlDt / .55f))
                                                   : (1.f - std::exp(-ctrlDt / 1.35f));
        afterimageEnv = flushDenormal(afterimageEnv + (aftTarget - afterimageEnv) * aftAlpha);

        // Breath-first air onset (leads tone slightly on Mirage/Elegy/Cathedral and lingers softly).
        float breathLead = rise(dt / .12f) * decayExp(dt * 1.9f) * .95f;
        float breathHold = .36f * brightness * messa;
        breathEnv = phraseEnv * noteRel * (breathLead + breathHold);
    }

    float step = frequency / sr;
    phase += step;
    if (phase >= 1.f)
        phase -= 1.f;
    // Slight glassy split-doublet oscillator phase (for Vesper shimmer & Solitude Voice II).
    phaseB += step * 1.0016f;
    if (phaseB >= 1.f)
        phaseB -= 1.f;
    float core = wave(phase);
    float pwmWidth = .44f + .17f * wave(.26f * t) + .12f * brightness;
    float saw = .50f * osc[0].saw(step * .9978f) + .66f * osc[1].saw(step) + .50f * osc[2].saw(step * 1.0022f);
    float pwm = osc[3].pulse(step * .9992f, pwmWidth);

    float lp, bp, hp, l2, b2, h2, l3, b3, h3;
    V2 out{};
    switch (patch) {
    case Patch::Wayfarer: {
        // Oceanic overblown hollow woodwind + warm CS-80 horn over a stereo-drifting low pedal drone pipe.
        float oStep = organumFreq / sr;
        organumPhase += oStep;
        if (organumPhase >= 1.f)
            organumPhase -= 1.f;
        float dronePipe = .52f * osc[4].pulse(oStep * .9986f, .48f + .06f * brightnessLag) +
                          .38f * osc[5].saw(oStep * 1.0014f) + .42f * wave(organumPhase);
        filter2.stepControl(dronePipe, 260.f + 440.f * brightnessLag, 1.08f, sr, tick, l2, b2, h2);

        float hollowSrc = std::tanh((.64f * pwm + .36f * saw) * (.82f + .38f * brightness));
        filter.stepControl(hollowSrc, 380.f + frequency * 1.35f + 1680.f * brightness, 1.42f, sr, tick, lp, bp, hp);
        formant.stepControl(hollowSrc, 560.f + 340.f * brightness, 2.35f, sr, tick, l3, b3, h3);

        float air = nextNoise();
        float airLp, airBp, airHp;
        breathFilter.stepControl(air, std::min(frequency * 2.25f + 320.f, sr * .36f), 2.1f, sr, tick, airLp,
                                 airBp, airHp);
        float chiff = .22f * airBp * breathEnv;

        float overblow = (.16f + .32f * brightnessLag) * wave(2.f * phaseB) +
                         (.06f + .20f * brightness * brightness) * wave(3.f * phase);
        float leadVoice = .36f * core + .42f * lp + .24f * bp + .18f * b3 + overblow + chiff;
        float droneVoice = (.34f * l2 + .14f * wave(organumPhase)) * (.55f + .45f * brightnessLag);
        float notePan = clamp(pan + n.panOffset + .14f * wave(.19f * t), -.92f, .92f);
        out = panStereo(leadVoice * .88f, notePan) +
              panStereo(droneVoice * .52f, clamp(pan - .22f, -.9f, .9f)) +
              panStereo(droneVoice * .52f, clamp(pan + .22f, -.9f, .9f));
        break;
    }
    case Patch::Glint: {
        // Luminous 7-note overtone arc with crystalline apex bloom and fluid stereo sweep.
        float noteSpark = rise(dt / .14f) * (.52f + .48f * decayExp(dt * 1.45f));
        float apexHalo = (index == 3) ? (.24f * rise(dt / .35f)) : 0.f;
        float swell = .5f + .5f * wave(.36f * t);
        float x = .42f * core + .26f * wave(2.f * phase + .15f * swell * wave(3.f * phase)) +
                  (.08f + .24f * brightness * noteSpark + apexHalo) * wave(4.f * phase + .26f * swell) +
                  .14f * apexHalo * wave(phaseB * 2.f);
        out = panStereo(x, clamp(pan + .22f * wave(.27f * t), -.92f, .92f));
        break;
    }
    case Patch::Vesper: {
        // Fragile glass-sine / theremin-meets-CS-80 lead: split-doublet core + lingering stereo crystal halo.
        float glassCore = .56f * core + .20f * wave(phaseB) + .08f * wave(osc[0].phase);
        float octaveGhost = (.12f + .36f * afterimageEnv) * wave(2.f * phase + .06f * wave(t * .34f));
        float twelfthGhost = (.05f + .16f * afterimageEnv) * wave(3.f * phaseB);
        float haloSig = octaveGhost + twelfthGhost;
        out = panStereo(glassCore, clamp(pan - .10f, -.9f, .9f)) +
              panStereo(haloSig, clamp(pan + .14f, -.9f, .9f));
        break;
    }
    case Patch::Mirage: {
        // Haunting Armenian duduk / Mediterranean CS-80 woodwind:
        // Hollow narrow double-reed pulse + plangent singing bore formant (~780 Hz) + breath-first air.
        float air = nextNoise();
        breathFilter.stepControl(air, frequency * 2.15f + 380.f, 2.5f, sr, tick, l3, b3, h3);
        float reedPulse = osc[4].pulse(step * 1.0005f, .31f + .08f * brightness);
        float reedSrc = std::tanh((.60f * reedPulse + .42f * saw) * (.85f + .35f * brightness));
        // Primary melancholic duduk bore formant + warm upper woody cavity.
        filter.stepControl(reedSrc, 660.f + 290.f * brightness, 2.7f, sr, tick, lp, bp, hp);
        formant.stepControl(reedSrc, 1460.f + 280.f * brightness, 3.2f, sr, tick, l2, b2, h2);
        float x = .34f * std::sin(2.f * pi * phase + (.14f + .44f * brightness) * wave(2.f * phase)) +
                  .44f * bp + .20f * lp + .18f * b2 + .30f * b3 * breathEnv;
        out = panStereo(x, pan);
        break;
    }
    case Patch::Cathedral: {
        // Sacred 3-voice wordless choir:
        // Voice 1 (soprano/alto melody) + Voice 2 (held organum pedal) + Voice 3 (cresting angelic octave).
        float oStep = organumFreq / sr;
        organumPhase += oStep;
        if (organumPhase >= 1.f)
            organumPhase -= 1.f;
        float orgSaw = .58f * osc[3].saw(oStep * .9983f) + .58f * osc[4].saw(oStep * 1.0018f);
        float haloSaw = osc[5].saw(step * 2.0012f);
        float angelAmt = .28f * brightness * brightness;
        float choirSrc = .56f * saw + .44f * orgSaw + angelAmt * haloSaw;
        // Mouth opens from hushed 'oo' to radiant 'ah' with BOTH slow LFO and crescendo swell.
        float vowel = clamp(rise(.36f + .38f * wave(.095f * t - .18f) + .36f * brightness));
        filter.stepControl(choirSrc, 320.f + 410.f * vowel, 4.4f, sr, tick, lp, bp, hp);
        formant.stepControl(choirSrc, 780.f + 460.f * vowel, 5.9f, sr, tick, l2, b2, h2);
        formant3.stepControl(choirSrc, 2400.f + 360.f * vowel, 7.6f, sr, tick, l3, b3, h3);
        // Subtle human choral breath whisper blooming with the crescendo.
        float air = nextNoise();
        float airLp, airBp, airHp;
        breathFilter.stepControl(air, 2550.f + 500.f * vowel, 2.4f, sr, tick, airLp, airBp, airHp);
        float choralAir = .14f * airBp * brightness * (.5f + .5f * vowel);
        float v1 = .24f * core + .50f * bp + .36f * b2 + .18f * b3 + .10f * lp + choralAir;
        float v2 = .24f * wave(organumPhase) + .46f * bp + .32f * b2 + .18f * b3 +
                   .20f * angelAmt * wave(2.f * phaseB) + choralAir;
        out = panStereo(v1, clamp(pan - .16f, -.9f, .9f)) + panStereo(v2 * .92f, clamp(pan + .16f, -.9f, .9f));
        break;
    }
    case Patch::Faultline: {
        // Monumental abyssal Leviathan brass-horn: deep sub-brass + emerging resonant fifth harmonic.
        float subStep = step * .5f;
        osc[4].saw(subStep);
        float subWave = .44f * wave(osc[4].phase);
        float fifthWave = osc[5].saw(step * 1.5008f);
        float fc = (150.f + 720.f * brightness) * (.55f + .45f * tone.cutoff);
        filter.stepControl(saw + .38f * pwm, fc, 1.38f + .85f * tone.resonance, sr, tick, lp, bp, hp);
        formant.stepControl(fifthWave, 240.f + 580.f * brightness * brightness, 2.2f, sr, tick, l2, b2, h2);
        float x = .68f * std::tanh(.88f * lp + 1.15f * bp) + .34f * core + .22f * subWave +
                  .30f * brightness * l2;
        out = panStereo(x, pan);
        break;
    }
    case Patch::Elegy: {
        // Heartbreaking solo bowed cello: 3 authentic body resonances + tactile bow-hair whisper.
        float rosin = nextNoise();
        float rLp, rBp, rHp;
        breathFilter.stepControl(rosin, 960.f + 440.f * brightness, 2.0f, sr, tick, rLp, rBp, rHp);
        // Bow position colour: flutier sul tasto when hushed, richer sul ponticello saw at crest.
        float bowSrc = std::tanh(((.62f + .26f * brightness) * saw + (.38f - .16f * brightness) * pwm) * .92f);
        filter.stepControl(bowSrc, 240.f + 860.f * brightness, .94f, sr, tick, lp, bp, hp);
        formant.stepControl(bowSrc, 275.f + 30.f * brightness, 2.8f, sr, tick, l2, b2, h2);
        formant3.stepControl(bowSrc, 635.f + 65.f * brightness, 3.2f, sr, tick, l3, b3, h3);
        float x = .22f * core + .42f * lp + .22f * b2 + .24f * b3 + .06f * wave(3.f * phase) + .11f * rBp * breathEnv;
        out = panStereo(x, clamp(pan - .06f, -.9f, .9f)) +
              panStereo(.26f * b3 + .18f * lp, clamp(pan + .10f, -.9f, .9f));
        break;
    }
    default: {
        // Solitude — authentic dual-layer stereo Yamaha CS-80 brass:
        // Voice I: velvet saw + PWM -> CS-80 resonant HPF -> aftertouch-driven 2-pole resonant LPF.
        // Voice II: slightly detuned singing horn with lagging aftertouch bloom for huge stereo life.
        float brassI = std::tanh((.66f * saw + .38f * pwm) * (.82f + .44f * brightness));
        float hLp, hBp, hHp;
        hpFilter.stepControl(brassI, std::max(85.f, frequency * 1.12f), 1.05f, sr, tick, hLp, hBp, hHp);
        float fc1 = 330.f + frequency * .75f + 3350.f * brightness * brightness;
        filter.stepControl(hHp + .24f * hBp, fc1, 1.05f + .65f * brightness, sr, tick, lp, bp, hp);

        float sawII = .55f * osc[4].saw(step * 1.0028f) + .45f * osc[5].pulse(step * .9974f, .40f + .16f * brightnessLag);
        float brassII = std::tanh(sawII * (.80f + .38f * brightnessLag));
        float fc2 = 300.f + frequency * .68f + 2650.f * brightnessLag * brightnessLag;
        filter2.stepControl(brassII, fc2, .94f + .50f * brightnessLag, sr, tick, l2, b2, h2);

        float air = nextNoise();
        breathFilter.stepControl(air, 1450.f + 650.f * brightness, 1.8f, sr, tick, l3, b3, h3);
        float lipAir = .060f * b3 * breathEnv;

        float voiceI = .22f * core + .52f * lp * (.44f + .82f * brightness) + .14f * bp * brightness + lipAir;
        float voiceII = .20f * wave(phaseB) + .50f * l2 * (.42f + .76f * brightnessLag) +
                        .12f * brightnessLag * wave(2.f * phaseB) + .08f * b2 * brightnessLag + lipAir;
        out = panStereo(voiceI * .86f, clamp(pan - .15f, -.9f, .9f)) +
              panStereo(voiceII * .84f, clamp(pan + .15f, -.9f, .9f));
        break;
    }
    }

    // Independent stereo biome colour filtering (preserves dual-layer CS-80, choir & crystal stereo width).
    float cutoff = (1060.f + 1.35f * frequency + 1950.f * brightness) * tone.cutoff * tone.cutoff;
    cutoff = std::max(1.26f * frequency, cutoff);
    float pureMix = .14f * tone.purity;
    float q = std::max(.62f, tone.resonance - .12f * tone.purity);
    float leadPan = patch == Patch::Glint ? clamp(pan + .22f * wave(.27f * t), -.92f, .92f) : clamp(pan, -.95f, .95f);
    V2 pure = panStereo(.50f * core, leadPan);
    float outL, outR;
    colourL.stepControl(mix(out.x, pure.x, pureMix), cutoff, q, sr, tick, outL, bp, hp);
    colourR.stepControl(mix(out.y, pure.y, pureMix), cutoff, q, sr, tick, outR, bp, hp);
    float gainOut = dynEnv * level;
    return {outL * gainOut, outR * gainOut};
}

V2 SoundscapeEngine::Synthesizer::pad(bool control, float current, float calm, V2 &stringsOut) {
    V2 result{};
    stringsOut = {};
    if (control) {
        double t = double(frame) / sr;
        // Ecosystem coupling: calm deepens peace; current animates shimmer & motion.
        float curDrift = 1.f + .24f * (current - 1.f);
        float agitation = 1.f - calm;
        swell = .76f + .20f * std::sin(2. * pi * .043 * t - 1.) + .10f * std::sin(2. * pi * .079 * t);
        glow = (.70f + .24f * calm + .12f * current) * (.76f + .24f * macroLevel);
        float breathe = .5f + .5f * std::sin(2. * pi * .051 * t - 1.);
        glow *= .24f + .76f * breathe * breathe;
        float passing = .5f * (schoolRush.x + schoolRush.y);
        swell *= 1.f + .32f * passing;
        glow += .64f * passing;
        hazeGain = (.37f + .18f * std::sin(2. * pi * .087 * t)) * (1.f + .16f * (current - 1.f));
        airL.setParams((610.f + 360.f * std::sin(.31 * curDrift * t) + 175.f * std::sin(1.23 * t)),
                       1.18f + .22f * agitation, sr);
        airR.setParams((655.f + 320.f * std::sin(.36 * curDrift * t + .75) + 165.f * std::sin(1.11 * t)),
                       1.18f + .22f * agitation, sr);
        // Smart floor on bassFilter so dark biomes keep warm octave weight without vanishing on small speakers.
        bassGlideGlow = flushDenormal(bassGlideGlow * .965f);
        float bassCut =
            std::max(92.f, 70.f + (125.f + 78.f * float(std::sin(.79 * t)) + 95.f * bassGlideGlow) * timbre.cutoff);
        bassFilter.setParams(bassCut, timbre.resonance + .12f * agitation, sr);
        for (auto &tone : tones) {
            if (!tone.midi)
                continue;
            // CS-80 brass bloom envelope: opens to a warm golden peak ~2.6s after entry, then settles to velvet.
            float bloomPeak = rise(tone.bloomAge / 2.2f) * (1.f - .38f * rise((tone.bloomAge - 2.6f) / 4.2f));
            float voiceBreathe = .5f + .5f * std::sin(2. * pi * (.038 * t + tone.phaseOffset));
            for (int k = 0; k < 3; ++k) {
                auto &s = tone.strings[k];
                float movement = .5f + .5f * std::sin(2. * pi * (s.speed * curDrift * t + s.offset));
                float drift = .0013f * std::sin(2. * pi * (.17 * t + s.offset)) +
                              .0008f * std::sin(2. * pi * (.53 * t + 3. * s.offset));
                s.step = tone.freq / sr * (1.f + .0045f * s.detuneSign + drift);
                s.pwm = .50f + .24f * std::sin(2. * pi * (s.pwmSpeed * curDrift * t + s.offset * 1.7));
                s.level = (.68f + .32f * movement) * (.82f + .18f * voiceBreathe);
                float fc = 250.f + tone.freq * .56f +
                           rise(tone.gain) * (440.f * movement + 1120.f * glow + 460.f * bloomPeak);
                // Gently warm Horizon's filter while a soloist sings so the lead floats in 3D space.
                fc *= (.86f + .14f * leadDuck);
                if (tone.upperHalo)
                    fc *= 1.15f;
                s.low.setParams(std::max(1.24f * tone.freq, fc * timbre.cutoff),
                                timbre.resonance + .15f * agitation, sr);
                s.high.setParams(std::max(110.f, tone.freq * .45f), .71f, sr);
            }
        }
    }
    space += (targetSpace - space) * (.32f / sr);
    float lp, bp, hp;
    for (auto &tone : tones) {
        if (!tone.midi)
            continue;
        tone.gain = clamp(tone.gain + (tone.held ? 1.f / tone.attack : -.18f) / sr);
        if (tone.held)
            tone.bloomAge += 1.f / sr;
        if (tone.gain == 0.f) {
            tone.midi = 0;
            continue;
        }
        float haloScale = tone.upperHalo ? .38f : 1.f;
        float amplitude = .166f * haloScale * space * swell * rise(tone.gain) * levels[0] * leadDuck;
        for (int k = 0; k < 3; ++k) {
            auto &s = tone.strings[k];
            if (s.step == 0.f)
                continue;
            // Side strings blend saw + unison PWM pulse for CS-80 hollow warmth;
            // center string adds a subtle octave-up PWM pulse for silky upper air.
            float secondOsc = (k == 1) ? (.30f * s.b.pulse(s.step * 2.001f, s.pwm))
                                       : (.46f * s.b.pulse(s.step * .9994f, s.pwm));
            float x = std::tanh((.82f * s.a.saw(s.step) + secondOsc) * .88f);
            s.low.stepPrepared(x, lp, bp, hp);
            float y = lp;
            s.high.stepPrepared(y, lp, bp, hp);
            // Use clean HPF output `hp` (fixing the +2.5 dB 120 Hz resonant mud from `y - lp`).
            stringsOut += panStereo(hp * amplitude * s.level, s.pan);
        }
    }
    // Move the string section as a whole when Silver Tide's shoal sweeps past.
    float balance = .34f * (schoolRush.y - schoolRush.x);
    stringsOut.x *= 1.f - balance;
    stringsOut.y *= 1.f + balance;
    result += stringsOut;

    // Undertow: smooth gliding sub-bass + octave saw & subtle warm sub-pulse.
    bassStep += (bassTarget - bassStep) * (3.6f / sr);
    sub.saw(bassStep);
    float bassRaw = .76f * octave.saw(bassStep * 2.0007f) + .32f * subPulse.pulse(bassStep * 1.9993f, .42f);
    bassFilter.stepPrepared(bassRaw, lp, bp, hp);
    float calmWeight = 1.f + .14f * (1.f - calm);
    float bottom = .35f * calmWeight * (.36f + .64f * space) * levels[1] *
                   (.54f * wave(sub.phase) + .34f * wave(sub.phase * 2.f) + .54f * lp);
    result += V2{bottom, bottom};

    auto noise = [&] {
        noiseState = noiseState * 1664525u + 1013904223u;
        return float(noiseState >> 8) / 16777216.f - .5f;
    };
    airL.stepPrepared(noise(), lp, bp, hp);
    result.x += levels[2] * bp * (hazeGain + .64f * schoolRush.x);
    airR.stepPrepared(noise(), lp, bp, hp);
    result.y += levels[2] * bp * (hazeGain + .64f * schoolRush.y);
    return result;
}

V2 SoundscapeEngine::Synthesizer::chorus() {
    chorusPhase += .217f / sr;
    if (chorusPhase >= 1.f)
        chorusPhase -= 1.f;
    float sweep = .0019f * wave(chorusPhase);
    auto tap = [&](float seconds) {
        float offset = seconds * sr;
        size_t whole = size_t(offset);
        if (validDelay <= whole)
            return V2{};
        size_t i = (write + delay.size() - whole) % delay.size();
        return mix(delay[i], delay[i == 0 ? delay.size() - 1 : i - 1], offset - whole);
    };
    return {tap(.017f + sweep).x, tap(.023f - sweep).y};
}

// Vintage stereo ensemble micro-modulator dedicated to Horizon strings.
V2 SoundscapeEngine::Synthesizer::processPadEnsemble(V2 stringsIn, float current) {
    float rateScale = .85f + .25f * current;
    padChorusPhaseA += (.34f * rateScale) / sr;
    if (padChorusPhaseA >= 1.f)
        padChorusPhaseA -= 1.f;
    padChorusPhaseB += (.26f * rateScale) / sr;
    if (padChorusPhaseB >= 1.f)
        padChorusPhaseB -= 1.f;

    padChorusBuf[padChorusWrite] = stringsIn;
    padChorusValid = std::min(padChorusValid + 1, padChorusBuf.size());

    auto readTap = [&](float seconds) {
        float offset = seconds * sr;
        size_t whole = size_t(offset);
        if (padChorusValid <= whole + 1)
            return V2{};
        size_t sz = padChorusBuf.size();
        size_t i0 = (padChorusWrite + sz - whole) % sz;
        size_t i1 = (i0 == 0 ? sz - 1 : i0 - 1);
        return mix(padChorusBuf[i0], padChorusBuf[i1], offset - float(whole));
    };
    float modA = .0022f * wave(padChorusPhaseA);
    float modB = .0025f * wave(padChorusPhaseB);
    V2 tL = readTap(.014f + modA);
    V2 tR = readTap(.019f - modB);
    padChorusWrite = (padChorusWrite + 1) % padChorusBuf.size();
    return {tL.x * .72f + tR.y * .28f, tR.y * .72f + tL.x * .28f};
}

// Synth-only Lexicon-224-style spatial stage: 34ms pre-delay, 4-stage allpass diffusion,
// and an ultra-silky low-passed octave shimmer veil before feeding the shared reverb.
V2 SoundscapeEngine::Synthesizer::processLexiconStage(V2 wetIn, float shimmerAmount) {
    // 1. Pre-delay (~34ms) separates the intimate dry CS-80/Rhodes from the huge hall bloom.
    V2 pre = preDelayValid >= preDelayBuf.size() ? preDelayBuf[preDelayWrite] : V2{};
    preDelayBuf[preDelayWrite] = wetIn;
    preDelayWrite = (preDelayWrite + 1) % preDelayBuf.size();
    preDelayValid = std::min(preDelayValid + 1, preDelayBuf.size());

    // 2. 4-stage cascaded allpass diffusion turns the wet send into liquid velvet.
    constexpr std::array<float, 4> gains = {.54f, .50f, .46f, .42f};
    float dL = pre.x, dR = pre.y;
    for (size_t i = 0; i < 4; ++i) {
        dL = diffL[i].step(dL, gains[i]);
        dR = diffR[i].step(dR, gains[i]);
    }
    V2 diffused{dL, dR};

    // 3. Subtle dual-window Hann octave-up shimmer veil (strictly band-limited so it feels like cosmic air).
    shimmerHpState.x = flushDenormal(shimmerHpState.x + (diffused.x - shimmerHpState.x) * echoHpAlpha);
    shimmerHpState.y = flushDenormal(shimmerHpState.y + (diffused.y - shimmerHpState.y) * echoHpAlpha);
    V2 bandIn{diffused.x - shimmerHpState.x, diffused.y - shimmerHpState.y};
    shimmerLpState.x = flushDenormal(shimmerLpState.x + (bandIn.x - shimmerLpState.x) * shimmerLpAlpha);
    shimmerLpState.y = flushDenormal(shimmerLpState.y + (bandIn.y - shimmerLpState.y) * shimmerLpAlpha);

    shimmerBuf[shimmerWrite] = shimmerLpState;
    shimmerValid = std::min(shimmerValid + 1, shimmerBuf.size());
    size_t sz = shimmerBuf.size();
    float span = float(sz - 6);
    shimmerReadPhase += 1.f / span; // Decreases lag by 1.0 sample/frame => exact 2.0x (+1 octave).
    if (shimmerReadPhase >= 1.f)
        shimmerReadPhase -= 1.f;

    auto readShimmer = [&](float phase01) {
        float offset = 2.f + (1.f - phase01) * span;
        size_t whole = size_t(offset);
        if (shimmerValid <= whole + 1)
            return V2{};
        size_t i0 = (shimmerWrite + sz - whole) % sz;
        size_t i1 = (i0 == 0 ? sz - 1 : i0 - 1);
        float w = .5f - .5f * std::cos(2.f * pi * phase01);
        return mix(shimmerBuf[i0], shimmerBuf[i1], offset - float(whole)) * w;
    };
    float phaseB = shimmerReadPhase + .5f;
    if (phaseB >= 1.f)
        phaseB -= 1.f;
    V2 octaveHalo = readShimmer(shimmerReadPhase) + readShimmer(phaseB);
    shimmerWrite = (shimmerWrite + 1) % sz;

    // Cross-pan the shimmer halo slightly for huge stereo bloom.
    return {diffused.x + shimmerAmount * (.7f * octaveHalo.y + .3f * octaveHalo.x),
            diffused.y + shimmerAmount * (.7f * octaveHalo.x + .3f * octaveHalo.y)};
}

void SoundscapeEngine::Synthesizer::render(float &left, float &right, float &sendL, float &sendR, float gain,
                                           float quick, float startup, float current, float calm,
                                           bool selected) {
    if (frame % 128 == 0 && selected)
        conduct();
    bool control = frame % controlStride == 0;
    for (size_t i = 0; i < levels.size(); i++) {
        float target = (switches & (1u << i)) ? startup * gain : 0.f;
        if (previewTime[i] > 0.f) {
            target = std::max(target, quick * 1.24f * rise(previewTime[i]));
            previewTime[i] -= 1.f / sr;
        }
        levels[i] += clamp(target - levels[i], -2.f / sr, 2.f / sr);
    }
    V2 stringsOut{};
    V2 dry = pad(control, current, calm, stringsOut);
    V2 ensemble = processPadEnsemble(stringsOut, current);
    dry += ensemble * .16f;
    V2 wet = dry * .66f, feedback{};

    float maxLead = 0.f;
    for (auto &g : gestures) {
        if (g.patch == Patch::Count)
            continue;
        bool lead = synthCatalog[size_t(g.patch)].swellColumn;
        bool immediate = g.preview || g.patch >= Patch::GlassPulse;
        if (!g.preview && (!(switches & soundClassBit(g.patch)) || g.biome != biome))
            g.release -= (g.biome == biome ? 2.f : .28f) / sr;
        float savedPan = g.pan;
        if (!immediate && (g.patch == Patch::Glint || g.patch == Patch::Wayfarer))
            g.pan = clamp(g.pan + .42f * (schoolRush.y - schoolRush.x), -.92f, .92f);
        if (!immediate && !lead && g.patch != Patch::Velvet && g.patch != Patch::Rain)
            g.pan = clamp(g.pan + .24f * wave(.15f * float(g.age) / sr), -.92f, .92f);
        bool feed = g.patch == Patch::FeedingBloom;
        V2 voice = g.play(sr, control, timbre) * (immediate ? quick : gain * startup);
        g.pan = savedPan;
        if (lead && g.patch != Patch::Count)
            maxLead = std::max(maxLead, g.leadPresence * (immediate ? quick : gain * startup));
        dry += voice * (feed ? .80f : lead ? .72f : .72f);
        wet += voice * (feed ? .96f : lead ? .82f : .80f);
        feedback += voice * (feed ? .72f : lead ? .64f : .96f);
    }
    // Smooth dynamic spotlighting: Horizon yields softly (~1.8 dB) under a soloist, then blooms back.
    float targetDuck = 1.f - .19f * clamp(maxLead * 1.15f);
    float duckRate = targetDuck < leadDuck ? (1.8f / sr) : (.55f / sr);
    leadDuck = flushDenormal(leadDuck + (targetDuck - leadDuck) * duckRate);

    float echoGain = std::max(gain, quick);
    dry += chorus() * (.18f * echoGain);

    // Sample-rate-independent stereo tape ping-pong delay with gentle wow and bandpass warmth.
    tapeWowPhase += .23f / sr;
    if (tapeWowPhase >= 1.f)
        tapeWowPhase -= 1.f;
    float wow = .00085f * sr * wave(tapeWowPhase);
    auto readTape = [&](size_t lag, float mod) {
        float offset = std::max(1.f, float(lag) + mod);
        size_t whole = size_t(offset);
        if (validDelay <= whole + 1)
            return V2{};
        size_t sz = delay.size();
        size_t i0 = (write + sz - whole) % sz;
        size_t i1 = (i0 == 0 ? sz - 1 : i0 - 1);
        return mix(delay[i0], delay[i1], offset - float(whole));
    };
    V2 tapL = readTape(leftLag, wow);
    V2 tapR = readTape(rightLag, -wow);
    V2 tap{tapL.y, tapR.x};
    validDelay = std::min(validDelay + 1, delay.size());

    // Sample-rate-scaled tape low-pass (~2.1 kHz) + high-pass (~175 Hz) clears bass mud from echoes.
    echoes.x = flushDenormal(echoes.x + (tap.x - echoes.x) * echoLpAlpha);
    echoes.y = flushDenormal(echoes.y + (tap.y - echoes.y) * echoLpAlpha);
    echoHpState.x = flushDenormal(echoHpState.x + (echoes.x - echoHpState.x) * echoHpAlpha);
    echoHpState.y = flushDenormal(echoHpState.y + (echoes.y - echoHpState.y) * echoHpAlpha);
    V2 cleanEcho{echoes.x - echoHpState.x, echoes.y - echoHpState.y};

    delay[write] = {std::tanh(feedback.x + cleanEcho.x * timbre.echo),
                    std::tanh(feedback.y + cleanEcho.y * timbre.echo)};
    write = (write + 1) % delay.size();

    dry += cleanEcho * (.28f * echoGain);
    wet += cleanEcho * (.46f * echoGain);

    // Route the synth's wet send through the Lexicon-224 pre-delay, 4-stage diffuser & shimmer veil.
    V2 hallWet = processLexiconStage(wet, timbre.shimmer);

    constexpr float trim = .065f;
    left += trim * dry.x;
    right += trim * dry.y;
    sendL += trim * hallWet.x;
    sendR += trim * hallWet.y;

    if (!selected && gain == 0.f) {
        for (auto &g : gestures)
            g.patch = Patch::Count;
        previewTime.fill(0);
        levels.fill(0);
        validDelay = 0;
        echoes = {};
        echoHpState = {};
        leadDuck = 1.f;
        padChorusValid = 0;
        preDelayValid = 0;
        shimmerValid = 0;
        shimmerLpState = {};
        shimmerHpState = {};
        for (size_t i = 0; i < 4; ++i) {
            diffL[i].clear();
            diffR[i].clear();
        }
    }
    ++frame;
}
} // namespace tank
